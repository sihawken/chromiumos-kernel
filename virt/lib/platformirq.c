#include <linux/cdev.h>
#include <linux/compat.h>
#include <linux/device.h>
#include <linux/file.h>
#include <linux/anon_inodes.h>
#include <linux/fs.h>
#include <linux/idr.h>
#include <linux/iommu.h>
#include <linux/list.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/pci.h>
#include <linux/rwsem.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/stat.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <linux/vfio.h>
#include <linux/wait.h>
#include <linux/sched/signal.h>

#include <linux/platformirq.h>
#include <uapi/linux/platformirq.h>
#include <linux/eventfd.h>
#include <linux/delay.h>

#define VERSION	"0.1"
#define AUTHOR	"Micah Morton <micah.morton@chromium.org>"
#define DESC	"Platform IRQ"

MODULE_VERSION(VERSION);
MODULE_LICENSE("GPL v2");
MODULE_AUTHOR(AUTHOR);
MODULE_DESCRIPTION(DESC);
MODULE_ALIAS_MISCDEV(PLATFORM_IRQ_MINOR);
MODULE_ALIAS("devname:platform-irq");

/*
struct platform_irq_level_triggered {
        struct eventfd_ctx *trigger;
        struct virqfd *unmask;
        bool is_masked;
        spinlock_t spinlock; // needs to be initialized with spin_lock_init()
	uint32_t irq_num;
}
struct platform_irq_edge_triggered {
        struct eventfd_ctx *trigger;
        uint32_t irq_num;
};
*/

static struct workqueue_struct *vfio_irqfd_cleanup_wq;
static DEFINE_SPINLOCK(virqfd_lock);

struct platform_irq_level_triggered touchpad_irq = { .trigger = NULL, .unmask = NULL, .is_masked = true, .irq_num = 51};
struct platform_irq_level_triggered touchscreen_irq = { .trigger = NULL, .unmask = NULL, .is_masked = true, .irq_num = 31};
struct platform_irq_edge_triggered ps2k_irq = { .trigger = NULL, .irq_num = 1};


static void virqfd_deactivate(struct virqfd *virqfd)
{
        queue_work(vfio_irqfd_cleanup_wq, &virqfd->shutdown);
}

static int virqfd_wakeup(wait_queue_entry_t *wait, unsigned mode, int sync, void *key)
{
        struct virqfd *virqfd = container_of(wait, struct virqfd, wait);
        __poll_t flags = key_to_poll(key);

        if (flags & EPOLLIN) {
                /* An event has been signaled, call function */
                if ((!virqfd->handler ||
                     virqfd->handler(virqfd->opaque, virqfd->data)) &&
                    virqfd->thread)
                        schedule_work(&virqfd->inject);
        }

        if (flags & EPOLLHUP) {
                unsigned long flags;
                spin_lock_irqsave(&virqfd_lock, flags);

                /*
                 * The eventfd is closing, if the virqfd has not yet been
                 * queued for release, as determined by testing whether the
                 * virqfd pointer to it is still valid, queue it now.  As
                 * with kvm irqfds, we know we won't race against the virqfd
                 * going away because we hold the lock to get here.
                 */
                if (*(virqfd->pvirqfd) == virqfd) {
                        *(virqfd->pvirqfd) = NULL;
                        virqfd_deactivate(virqfd);
                }

                spin_unlock_irqrestore(&virqfd_lock, flags);
        }

        return 0;
}


static void virqfd_ptable_queue_proc(struct file *file,
                                     wait_queue_head_t *wqh, poll_table *pt)
{
        struct virqfd *virqfd = container_of(pt, struct virqfd, pt);
        add_wait_queue(wqh, &virqfd->wait);
}

static void virqfd_shutdown(struct work_struct *work)
{
        struct virqfd *virqfd = container_of(work, struct virqfd, shutdown);
        u64 cnt;

        eventfd_ctx_remove_wait_queue(virqfd->eventfd, &virqfd->wait, &cnt);
        flush_work(&virqfd->inject);
        eventfd_ctx_put(virqfd->eventfd);

        kfree(virqfd);
}

static void virqfd_inject(struct work_struct *work)
{
        struct virqfd *virqfd = container_of(work, struct virqfd, inject);
        if (virqfd->thread)
                virqfd->thread(virqfd->opaque, virqfd->data);
}

int platform_irq_virqfd_enable(int (*handler)(void *, void *),
                             void (*thread)(void *, void *),
                              void *data, struct virqfd **pvirqfd, int fd)
{
        struct fd irqfd;
        struct eventfd_ctx *ctx;
        struct virqfd *virqfd;
        int ret = 0;
        unsigned int events;

        virqfd = kzalloc(sizeof(*virqfd), GFP_KERNEL);
        if (!virqfd)
                return -ENOMEM;

        virqfd->pvirqfd = pvirqfd;
        virqfd->opaque = NULL;
        virqfd->handler = handler;
        virqfd->thread = thread;
        virqfd->data = data;

        INIT_WORK(&virqfd->shutdown, virqfd_shutdown);
        INIT_WORK(&virqfd->inject, virqfd_inject);

        irqfd = fdget(fd);
        if (!irqfd.file) {
                ret = -EBADF;
                goto err_fd;
        }

        ctx = eventfd_ctx_fileget(irqfd.file);
        if (IS_ERR(ctx)) {
                ret = PTR_ERR(ctx);
                goto err_ctx;
        }

        virqfd->eventfd = ctx;

         // virqfds can be released by closing the eventfd or directly
         // through ioctl.  These are both done through a workqueue, so
         // we update the pointer to the virqfd under lock to avoid
         // pushing multiple jobs to release the same virqfd.
        spin_lock_irq(&virqfd_lock);

        if (*pvirqfd) {
                printk(KERN_EMERG "pvirqfd should be NULL. BUG!\n");
                spin_unlock_irq(&virqfd_lock);
                ret = -EBUSY;
                goto err_busy;
        }
        *pvirqfd = virqfd;

        spin_unlock_irq(&virqfd_lock);

         // Install our own custom wake-up handling so we are notified via
         // a callback whenever someone signals the underlying eventfd.
        init_waitqueue_func_entry(&virqfd->wait, virqfd_wakeup);
        init_poll_funcptr(&virqfd->pt, virqfd_ptable_queue_proc);

        events = irqfd.file->f_op->poll(irqfd.file, &virqfd->pt);

         // Check if there was an event already pending on the eventfd
         // before we registered and trigger it as if we didn't miss it.
        if (events & POLLIN) {
                if ((!handler || handler(NULL, data)) && thread)
                        schedule_work(&virqfd->inject);
        }

         // Do not drop the file until the irqfd is fully initialized,
         // otherwise we might race against the POLLHUP.
        fdput(irqfd);

        return 0;
err_busy:
        eventfd_ctx_put(ctx);
err_ctx:
        fdput(irqfd);
err_fd:
        kfree(virqfd);

        return ret;
}
//EXPORT_SYMBOL_GPL(platform_irq_virqfd_enable);



static void dummy(void *opaque, void *unused)
{
	// This should not get called.
        printk(KERN_EMERG "MICAH this should not be happening\n");
}

// IS LEVEL GONNA BE SET CORRECTLY HERE?
static int platform_irq_unmask_handler_level(void *opaque, void *level)
{
	unsigned long flags;
	struct platform_irq_level_triggered *l = (struct platform_irq_level_triggered *) level;

	spin_lock_irqsave(&(touchpad_irq.spinlock), flags);
	if (touchpad_irq.is_masked) {
		enable_irq(touchpad_irq.irq_num);
		touchpad_irq.is_masked = false;
	}
	spin_unlock_irqrestore(&(touchpad_irq.spinlock), flags);
	return 0;
}


static irqreturn_t platform_irq_handler_level(int irq, void *level)
{
	unsigned long flags;
	int ret = IRQ_NONE;
	struct platform_irq_level_triggered *l = (struct platform_irq_level_triggered *) level;
	spin_lock_irqsave(&(l->spinlock), flags);

	disable_irq_nosync(irq);
	l->is_masked = true;
	ret = IRQ_HANDLED;

	spin_unlock_irqrestore(&(l->spinlock), flags);

	if (ret == IRQ_HANDLED)
	        eventfd_signal(l->trigger, 1);

	return ret;
}

static irqreturn_t platform_irq_handler_edge(int irq, void *edge)
{
        // should be doing disable_irq_nosync here or no??

        eventfd_signal(((struct platform_irq_edge_triggered*)edge)->trigger, 1);

        return IRQ_HANDLED;
}

static int platform_irq_set_level_trigger(void *data, uint32_t irq_number_host, struct platform_irq_level_triggered *level)
{
	int32_t fd;
	struct eventfd_ctx *trigger;
	int ret;

	fd = *(int32_t *)data;

	if (fd < 0) /* Disable only */
	        return 0;

	trigger = eventfd_ctx_fdget(fd);
	if (IS_ERR(trigger)) {
	        return PTR_ERR(trigger);
	}

	level->trigger = trigger;
	spin_lock_init(&(level->spinlock));

	printk(KERN_EMERG "MICAH requesting irq %u\n", irq_number_host);
	ret = request_irq(irq_number_host, platform_irq_handler_level, 0, "level-triggered-irq", level);
	if (ret) {
	        level->trigger = NULL;
	        eventfd_ctx_put(trigger);
	        return ret;
	}
	printk(KERN_EMERG "MICAH got %u\n", irq_number_host);

	return 0;

}

static int platform_irq_set_level_unmask(void *data, struct platform_irq_level_triggered *level)
{
	int32_t fd;
	fd = *(int32_t *)data;

	if (fd >= 0)
	        return platform_irq_virqfd_enable(platform_irq_unmask_handler_level,
	                                  dummy, NULL,
	                                  &(level->unmask),
	                                  fd);
	return -1;
}

static int platform_irq_set_edge_trigger(void *data, uint32_t irq_number_host, struct platform_irq_edge_triggered *edge)
{
	struct eventfd_ctx *trigger;
        int ret;
	int32_t fd;
	fd = *(int32_t *)data;

	if (fd < 0) /* Disable only */
                return 0;

        trigger = eventfd_ctx_fdget(fd);
        if (IS_ERR(trigger)) {
                return PTR_ERR(trigger);
        }

        edge->trigger = trigger;

        // now that we pass "edge" here, dynamic allocation is simple for edge at least
        ret = request_irq(irq_number_host, platform_irq_handler_edge, IRQF_SHARED, "edge-triggered-irq", edge);
        if (ret) {
	        printk(KERN_EMERG "MICAH request_irq failed!\n");
                edge->trigger = NULL;
                eventfd_ctx_put(trigger);
                return ret;
        }

        printk(KERN_EMERG "MICAH got irq %u\n", irq_number_host);

        return 0;
}

// todo dynamically allocate the structures that go with the irq
int platform_set_irqs_ioctl_level_trigger(uint32_t irq_number_host, void *data) {
	if (irq_number_host == 51) {
                return platform_irq_set_level_trigger(data, irq_number_host, &touchpad_irq);
        } else if (irq_number_host == 31) {
                return platform_irq_set_level_trigger(data, irq_number_host, &touchscreen_irq);
        }

        return -1;
}
// todo dynamically allocate the structures that go with the irq
int platform_set_irqs_ioctl_level_unmask(uint32_t irq_number_host, void *data) {
        if (irq_number_host == 51) {
                return platform_irq_set_level_unmask(data, &touchpad_irq);
        } else if (irq_number_host == 31) {
                return platform_irq_set_level_unmask(data, &touchscreen_irq);
        }

        return -1;
}
// todo dynamically allocate the structures that go with the irq
int platform_set_irqs_ioctl_edge_trigger(uint32_t irq_number_host, void *data) {
        // assume were dealing with irq 1
        if (irq_number_host == 1) {
                return platform_irq_set_edge_trigger(data, irq_number_host, &ps2k_irq);
        }
        printk(KERN_EMERG "MICAH irq_number_host is wrong\n");
        return -1;
}

int platform_irq_ioctl(void *device_data, unsigned long arg)
{
	u8 *data = NULL;
	unsigned long minsz;
	struct platform_irq_set hdr;

	printk(KERN_EMERG "MICAHH in platform_irq_ioctl\n");


	minsz = offsetofend(struct platform_irq_set, count);

	if (copy_from_user(&hdr, (void __user *)arg, minsz)) {
                printk(KERN_EMERG "MICAH returning -EFAULT\n");
                return -EFAULT;
        }

	data = memdup_user((void __user *)(arg + minsz), sizeof(int32_t));
	if (IS_ERR(data)) {
                printk(KERN_EMERG "MICAH returning PTR_ERR\n");
	        return PTR_ERR(data);
        }

	// todo: call level vs edge here
	if (hdr.action_flags == PLATFORM_IRQ_SET_LEVEL_TRIGGER_EVENTFD) {
                printk(KERN_EMERG "MICAH calling platform_set_irqs_ioctl_level_trigger\n");
		return platform_set_irqs_ioctl_level_trigger(hdr.irq_number_host, data);
	} else if (hdr.action_flags == PLATFORM_IRQ_SET_LEVEL_UNMASK_EVENTFD) {
                // todo sanity check that things have been initialized by a set trigger call
                printk(KERN_EMERG "MICAH calling platform_set_irqs_ioctl_level_unmask\n");
		return platform_set_irqs_ioctl_level_unmask(hdr.irq_number_host, data);
	} else if (hdr.action_flags == PLATFORM_IRQ_SET_EDGE_TRIGGER) {
                printk(KERN_EMERG "MICAH calling platform_set_irqs_ioctl_edge_trigger\n");
		return platform_set_irqs_ioctl_edge_trigger(hdr.irq_number_host, data);
	} else {
                printk(KERN_EMERG "MICAH flags are wrong\n");
		return -EINVAL;
	}

	kfree(data);
	return 0;
}

/**
 * Platform-IRQ base fd, /dev/platform-irq
 */
static long platform_irq_fops_unl_ioctl(struct file *filep,
				unsigned int cmd, unsigned long arg)
{
	//void *data;
	long ret = -EINVAL;

	switch (cmd) {
	//case PLATFORM_IRQ_SET_IRQS:
	case 123321:
		ret = (long) platform_irq_ioctl(filep, arg);
		break;
	default:
		ret = -EINVAL;
	}

	return ret;
}

#ifdef CONFIG_COMPAT
static long platform_irq_fops_compat_ioctl(struct file *filep,
				   unsigned int cmd, unsigned long arg)
{
	arg = (unsigned long)compat_ptr(arg);
	return platform_irq_fops_unl_ioctl(filep, cmd, arg);
}
#endif	/* CONFIG_COMPAT */

static int platform_irq_fops_open(struct inode *inode, struct file *filep)
{
	return 0;
}

static int platform_irq_fops_release(struct inode *inode, struct file *filep)
{
	return 0;
}

static const struct file_operations platform_irq_fops = {
	.owner		= THIS_MODULE,
	.open		= platform_irq_fops_open,
	.release	= platform_irq_fops_release,
	.unlocked_ioctl	= platform_irq_fops_unl_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl	= platform_irq_fops_compat_ioctl,
#endif
};

static struct miscdevice platform_irq_dev = {
	.minor = PLATFORM_IRQ_MINOR,
	.name = "platform-irq",
	.fops = &platform_irq_fops,
	.nodename = "platform-irq",
	.mode = S_IRUGO | S_IWUGO,
};

static int __init platform_irq_init(void)
{
	int ret;

	ret = misc_register(&platform_irq_dev);
	if (ret) {
		pr_err("platform-irq: misc device register failed\n");
		return ret;
	}

	pr_info("Platform IRQ version: 0.1\n");

	return 0;
}

static void __exit platform_irq_cleanup(void)
{
	misc_deregister(&platform_irq_dev);
}

module_init(platform_irq_init);
module_exit(platform_irq_cleanup);
