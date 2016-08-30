/**
 * Copyright (c) 2016 Fingerprint Cards AB <tech@fingerprints.com>
 *
 * All rights are reserved.
 * Proprietary and confidential.
 * Unauthorized copying of this file, via any medium is strictly prohibited.
 * Any use is subject to an appropriate license granted by Fingerprint Cards AB.
 *
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/fs.h>
#include <linux/errno.h>
#include <linux/types.h>
#include <linux/fcntl.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/fs.h>
#include <linux/module.h>
#include <linux/spi/spi.h>
#include <linux/irq.h>
#include <linux/interrupt.h>
#include <linux/gpio.h>
#include <linux/poll.h>
#include <linux/wait.h>
#include <linux/delay.h>
#include <linux/fdtable.h>
#include <linux/eventfd.h>

#include <linux/gpio/consumer.h>
#include <linux/regulator/consumer.h>
#include <linux/cdev.h>

#include "fpc_ioctl.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Fingerprint Cards AB <tech@fingerprints.com>");
MODULE_DESCRIPTION("FPC1000 touch sensor driver.");

#define FPC_NUM_SUPPLIES	2

struct fpc_data {
	struct device dev;
	struct cdev cdev;

	struct spi_device *spi;

	struct regulator_bulk_data supplies[FPC_NUM_SUPPLIES];
	struct gpio_desc *reset_gpio;

	bool exist;
};

static long fpc1000_ioctl(struct file *filp, unsigned int ioctl_num, unsigned long ioctl_param);

static struct spi_device *spi_device = NULL;

static struct task_struct * userspace_task = NULL;
static struct file * eventfd_file = NULL;
static struct eventfd_ctx * eventfd_context = NULL;

static struct class *fpc_class;

static int fpc_major;

static int setup_event_fd(int userspace_eventfd, int userspace_pid) {
	int result = -1;
	struct pid *vpid_user = NULL;
	vpid_user = find_vpid(userspace_pid);
	if(vpid_user != NULL)  {
		userspace_task = pid_task(vpid_user, PIDTYPE_PID);
		if(userspace_task != NULL) {
			rcu_read_lock();
			eventfd_file = fcheck_files(userspace_task->files, userspace_eventfd);
			rcu_read_unlock();
			if(eventfd_file != NULL) {
				if(eventfd_context != NULL) {
					eventfd_ctx_put(eventfd_context);
				}
				eventfd_context = eventfd_ctx_fileget(eventfd_file);
				if (eventfd_context != NULL) {
					result = 0;
				}
			}
		}
	}
	return result;
}

static void notify_userspace_irq_event(void) {
	if(eventfd_context != NULL) {
		eventfd_signal(eventfd_context, 1);
	}
}

#if 0
static int request_gpio_irq(struct spi_device *spi) {
	int result = -1;
	/*struct device *dev = &spi->dev;

	const void *irq_property = of_get_property(dev->of_node, "fpc,gpio_irq",   NULL);
	if(irq_property == NULL) {
		printk(KERN_ERR "f:%s, l:%d\n", __FUNCTION__, __LINE__);
	} else {
		irq_gpio = be32_to_cpup(irq_property);*/
		result = gpio_request(32, "fpc,gpio_irq");
		if(result == 0) {
			result = gpio_direction_input(irq_gpio);
		}
	//}

	if(result != 0) {
		irq_gpio = -1;
	}
	return result;
}
#endif

static irqreturn_t fpc1000_irq_handler(int irq, void *_dev)
{
	printk(KERN_ERR "f:%s, l:%d\n", __FUNCTION__, __LINE__);
	notify_userspace_irq_event();

	return IRQ_HANDLED;
}

static int fpc1000_get_hwid(struct spi_device *spi)
{
	struct spi_transfer xfer;
	u8 *buf;
	int retval;

	buf = kzalloc(3, GFP_KERNEL);
	if (!buf)
		return -ENOMEM;

	buf[0] = 0xfc; /* Get HW ID */

	xfer.tx_buf = xfer.rx_buf = buf;
	xfer.len = 3;

	retval = spi_sync_transfer(spi_device, &xfer, 1);
	if (retval)
		dev_err(&spi->dev, "failed to read HWID: %d\n", retval);
	else
		dev_info(&spi->dev, "HWID: %*ph\n", 3, buf);

	return retval;
}

static int fpc1000_spi_writeread(uint8_t *buf, int len) {
	if(spi_device == NULL) {
		printk(KERN_ERR "f:%s, l:%d\n", __FUNCTION__, __LINE__);
		return -1;
	} else {
		struct spi_transfer transfer = {
			.rx_buf = buf,
			.tx_buf = buf,
			.len = len,
		};
		spi_sync_transfer(spi_device, &transfer,1);
	}
	return 0;
}

static fpc_result_t fpc1000_ioctl_spi_writeread (fpc_ioctl_buffer_t* buffer) {
	fpc_result_t result = FPC_ERROR;
	int missing = 0;
	uint8_t* accessbytes = kmalloc(sizeof(uint8_t)*buffer->len, GFP_KERNEL);
	if(accessbytes != NULL) {
		missing = copy_from_user(accessbytes, buffer->data, buffer->len);
		if (missing == 0) {
			if(fpc1000_spi_writeread(accessbytes, buffer->len) == 0) {
				missing = copy_to_user(buffer->data, accessbytes, buffer->len);
				if (missing == 0) {
					result = FPC_OK;
				} else {
					result = FPC_COPY_TO_USER_FAILED;
				}
			} else {
				result = FPC_SPI_ERROR;
			}
		} else {
			result = FPC_COPY_FROM_USER_FAILED;
		}
		kfree(accessbytes);
	} else {
		result = FPC_OUT_OF_MEM;
	}
	return result;
}

static fpc_result_t fpc1000_ioctl_set_irq_handler (fpc_user_info_t* fpc_user_info) {
	fpc_result_t result = FPC_SET_EVENT_HANDLER_FAILED;
	if(setup_event_fd(fpc_user_info->eventfd, fpc_user_info->pid) == 0) {
//		enable_irq(irq_number); FIXME
		result = FPC_OK;
	}
	return result;
}

static void fpc1000_ioctl_remove_irq_handler (void) {
//	disable_irq(irq_number); FIXME
	if(eventfd_context != NULL) {
		eventfd_ctx_put(eventfd_context);
		eventfd_context = NULL;
	}
	userspace_task = NULL;
	eventfd_file = NULL;
}


static long fpc1000_ioctl(struct file *filp, unsigned int ioctl_num, unsigned long ioctl_param) {
	fpc_result_t result = FPC_ERROR;
	if(ioctl_num == IOCTL_FPC_SPI_WRITEREAD) {
		result = fpc1000_ioctl_spi_writeread ((fpc_ioctl_buffer_t*)ioctl_param);
	} else if(ioctl_num == IOCTL_FPC_SET_IRQ_HANDLER) {
		result = fpc1000_ioctl_set_irq_handler ((fpc_user_info_t*)ioctl_param);
	} else if (ioctl_num == IOCTL_FPC_REMOVE_IRQ_HANDLER) {
		fpc1000_ioctl_remove_irq_handler();
		result = FPC_OK;
	} else if(ioctl_num == IOCTL_FPC_SLEEP) {
		//@TODO handle sensor power here
	} else {
		result = FPC_UNKOWN_IOCTL_NBR;
	}
	return result;
}

#if 0
static int fpc1000_create_chardev(void) {
	int version = register_chrdev(0, DEVICE_NAME, &fpc_device_file_operations);
	if (version >= 0) {
		class = class_create(THIS_MODULE, DEVICE_CLASS);
		if (class == NULL) {
			unregister_chrdev(version, DEVICE_NAME);
			printk(KERN_ERR "f:%s, l:%d\n", __FUNCTION__, __LINE__);
		} else {
			device = device_create(class, NULL, MKDEV(version, 0), NULL, DEVICE_NAME);
			if (device == NULL) {
				class_destroy(class);
				unregister_chrdev(version, DEVICE_NAME);
				printk(KERN_ERR "f:%s, l:%d\n", __FUNCTION__, __LINE__);
			}
		}
	}
	return version;
}
#endif

static int fpc1000_power_on(struct fpc_data *fpc)
{
	int error;

	if (fpc->reset_gpio)
		gpiod_set_value_cansleep(fpc->reset_gpio, 1);

	error = regulator_bulk_enable(ARRAY_SIZE(fpc->supplies), fpc->supplies);
	if (error) {
		dev_err(&fpc->spi->dev,
			"failed to enable regulators: %d\n", error);
		return error;
	}

	if (fpc->reset_gpio) {
		usleep_range(100, 200);
		gpiod_set_value_cansleep(fpc->reset_gpio, 0);
	}

	// 5000 is not enough
	usleep_range(10000, 20000);

	return 0;
}

static int fpc1000_open(struct inode *inode, struct file *file)
{
	struct fpc_data *fpc = container_of(inode->i_cdev, struct fpc_data, cdev);

	(void) fpc;
	return 0;
}

static int fpc1000_release(struct inode *inode, struct file *file)
{
	// struct fpc_client *client = file->private_data;
	// struct fpc_data *fpc = client->fpc;
	// unsigned int i;

	return 0;
}

static const struct file_operations fpc_fops = {
	.owner		= THIS_MODULE,
	//.poll		= fpc1000_poll,
	.open		= fpc1000_open,
	.release	= fpc1000_release,
	.unlocked_ioctl	= fpc1000_ioctl,
	.llseek		= no_llseek,
};

static void fpc1000_free(struct device *dev)
{
	struct fpc_data *fpc = container_of(dev, struct fpc_data, dev);

	kfree(fpc);
}

static int fpc1000_spi_probe(struct spi_device *spi)
{
	struct fpc_data *fpc;
	int minor;
	int error;

dev_err(&spi->dev, "XXX %s\n", __func__);

	minor = 1;

	fpc = devm_kzalloc(&spi->dev, sizeof(*fpc), GFP_KERNEL);
	if (!fpc)
		goto err_free_minor;

	dev_set_name(&fpc->dev, "fpc_sensor%d", minor);
	fpc->dev.devt = MKDEV(fpc_major, minor);
	fpc->dev.class = fpc_class;
	fpc->dev.parent = &spi->dev;
	fpc->dev.release = fpc1000_free;
	device_initialize(&fpc->dev);

	fpc->spi = spi;

	spi_device = spi; // FIXME

	fpc->supplies[0].supply = "vdd";
	fpc->supplies[1].supply = "vddio";

	error = regulator_bulk_get(&spi->dev,
				   ARRAY_SIZE(fpc->supplies), fpc->supplies);
	if (error) {
		dev_err(&spi->dev, "couldn't get regulators: %d\n", error);
		goto err_free_fpc;
	}

	fpc->reset_gpio = gpiod_get_optional(&spi->dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(fpc->reset_gpio)) {
		error = PTR_ERR(fpc->reset_gpio);
		dev_err(&spi->dev, "Failed to acquire reset gpio: %d\n", error);
		goto err_free_regulators;
	}

	error = fpc1000_power_on(fpc);
	if (error) {
		dev_err(&spi->dev, "failed to power on chip: %d\n", error);
		goto err_free_gpio;
	}

	spi->mode = SPI_MODE_0;
	spi->bits_per_word = 8;
	error = spi_setup(spi);
	if (error) {
		dev_err(&spi->dev, "failed to set up SPI device: %d\n", error);
		goto err_power_off;
	}

	error = fpc1000_get_hwid(spi);
	if (error)
		goto err_power_off;

	cdev_init(&fpc->cdev, &fpc_fops);
	fpc->cdev.kobj.parent = &fpc->dev.kobj;
	error = cdev_add(&fpc->cdev, fpc->dev.devt, 1);
	if (error)
		goto err_power_off;

	error = device_add(&fpc->dev);
	if (error)
		goto err_remove_cdev;

	error = request_irq(spi->irq, fpc1000_irq_handler, 0, "fpc1000", fpc);
	if (error) {
		dev_err(&spi->dev, "failed to request irq %d: %d",
			spi->irq, error);
		goto err_device_del;
	}

	disable_irq(spi->irq);

	spi_set_drvdata(spi, fpc);

	return 0;

err_device_del:
	device_del(&fpc->dev);
err_remove_cdev:
	cdev_del(&fpc->cdev);
err_power_off:
	regulator_bulk_disable(ARRAY_SIZE(fpc->supplies), fpc->supplies);
err_free_regulators:
	regulator_bulk_free(ARRAY_SIZE(fpc->supplies), fpc->supplies);
err_free_gpio:
	if (fpc->reset_gpio)
		gpiod_put(fpc->reset_gpio);
err_free_fpc:
	put_device(&fpc->dev);
err_free_minor:
	;
	return error;
}

static int fpc1000_spi_remove(struct spi_device *spi)
{
	struct fpc_data *fpc = spi_get_drvdata(spi);

	device_del(&fpc->dev);
	cdev_del(&fpc->cdev);
	regulator_bulk_disable(ARRAY_SIZE(fpc->supplies), fpc->supplies);
	regulator_bulk_free(ARRAY_SIZE(fpc->supplies), fpc->supplies);
	if (fpc->reset_gpio)
		gpiod_put(fpc->reset_gpio);
	put_device(&fpc->dev);
	/* free minor */;

	spi_device = NULL;
	return 0;
}

static int __maybe_unused fpc1000_suspend(struct device *dev)
{
	//@TODO handle sensor power here
	return 0;
}

static int __maybe_unused fpc1000_resume(struct device *dev) {
	//@TODO handle sensor power here
	return 0;
}

static SIMPLE_DEV_PM_OPS(fpc1000_pm_ops, fpc1000_suspend, fpc1000_resume);


#ifdef CONFIG_OF
static const struct of_device_id fpc_of_match[] = {
	{ .compatible = "fpc,fpc1000" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, fpc_of_match);
#endif

static struct spi_driver fpc1000_spi_driver = {
	.driver = {
		.name = "fpc1000",
		.pm = &fpc1000_pm_ops,
		.of_match_table = of_match_ptr(fpc_of_match),
	},
	.probe =    fpc1000_spi_probe,
	.remove =   fpc1000_spi_remove
};

static int __init fpc1000_init(void)
{
	int error;

	fpc_class = class_create(THIS_MODULE, "fpc_sensor");
	if (IS_ERR(fpc_class)) {
		error = PTR_ERR(fpc_class);
		pr_err("failed to create fpc_sensor class: %d\n", error);
		return error;
	}

	fpc_major = register_chrdev(0, "fpc_sensor", &fpc_fops);
	if (fpc_major < 0) {
		error = fpc_major;
		pr_err("failed to register char device: %d\n", error);
		goto err_destroy_class;
	}

	error = spi_register_driver(&fpc1000_spi_driver);
	if (error) {
		pr_err("failed to register FPC SPI driver: %d\n", error);
		goto err_unregister_chrdev;
	}

	return 0;

err_unregister_chrdev:
	unregister_chrdev(fpc_major, DEVICE_NAME);
err_destroy_class:
	class_destroy(fpc_class);
	return error;
}
module_init(fpc1000_init);

void __exit fpc1000_exit(void)
{

	if(eventfd_context != NULL) {
		eventfd_ctx_put(eventfd_context);
		eventfd_context = NULL;
		userspace_task = NULL;
		eventfd_file = NULL;
	}

	spi_unregister_driver(&fpc1000_spi_driver);
	unregister_chrdev(fpc_major, DEVICE_NAME);
	class_destroy(fpc_class);
}
module_exit(fpc1000_exit);

