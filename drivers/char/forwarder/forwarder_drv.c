#include <linux/cdev.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/net.h>
#include <linux/nsproxy.h>
#include <linux/socket.h>
#include <linux/vm_sockets.h>

static const int vsock_port = 30000;

static int forwarder_open(struct inode *inode, struct file *filp)
{
	int err;
	struct socket *vsock;
	struct sockaddr_vm address = { };

	err = __sock_create(current->nsproxy->net_ns, PF_VSOCK, SOCK_STREAM, 0,
			    &vsock, 1);
	if (err) {
		printk(KERN_ERR "creat vsock %d\n", err);
		return err;
	}
	address.svm_family = AF_VSOCK;
	address.svm_port = vsock_port;
	address.svm_cid = VMADDR_CID_HOST;
	err = vsock->ops->connect(vsock, (struct sockaddr *)&address,
				  sizeof(address), 0);
	if (err < 0) {
		printk(KERN_ERR "connect vsock %d\n", err);
		return err;
	}
	filp->private_data = vsock;
	return 0;
}

static int forwarder_mmap(struct file *filp, struct vm_area_struct *vma)
{
	unsigned long size = vma->vm_end - vma->vm_start;
	unsigned long off = vma->vm_pgoff * PAGE_SIZE;

	struct socket *vsock = filp->private_data;

	struct msghdr msg;
	struct kvec iov[1];
	size_t txsize;
	int ret;
	unsigned long header[3];
	header[0] = 0;
	header[1] = size;
	header[2] = off;

	memset(&msg, 0, sizeof(msg));
	iov[0].iov_base = &header;
	iov[0].iov_len = sizeof(header);
	txsize = iov[0].iov_len;

	ret = kernel_sendmsg(vsock, &msg, iov, 1, txsize);
	if (ret != txsize) {
		printk(KERN_WARNING "send msg failure %d\n", ret);
		return -EIO;
	}
	ret = kernel_recvmsg(vsock, &msg, iov, 1, 8, 0);
	if (ret != 8) {
		printk(KERN_WARNING "recv msg failure %d\n", ret);
		return -EIO;
	}
	ret = io_remap_pfn_range(vma, vma->vm_start, 0x2UL << 20, size,
                                 vma->vm_page_prot);
	vma->vm_flags |= VM_PFNMAP | VM_IO | VM_DONTEXPAND | VM_DONTDUMP;
	printk(KERN_WARNING "recv mmap %d\n", ret);
	return ret;
}

static int forwarder_release(struct inode *inode, struct file *filp)
{
	sock_release((struct socket *)filp->private_data);
	filp->private_data = NULL;
	return 0;
}

static const struct file_operations forwarder_fops = {
	.owner = THIS_MODULE,
	.open = forwarder_open,
	.mmap = forwarder_mmap,
	.release = forwarder_release,
};

static dev_t devt;
static struct cdev cdev;
static int major_number;

static int __init forwarder_init(void)
{
	int ret;

	devt = MKDEV(0, 0);

	ret = alloc_chrdev_region(&devt, 0, 1, "lepton");
	if (ret)
		return ret;
	major_number = MAJOR(devt);

	cdev_init(&cdev, &forwarder_fops);
	cdev.owner = THIS_MODULE;
	ret = cdev_add(&cdev, devt, 1);
	if (ret) {
		printk(KERN_ERR "can't add lepton");
		cdev_del(&cdev);
		unregister_chrdev_region(devt, 1);
		return ret;
	}
	return 0;
}

static void __exit forwarder_exit(void)
{
	// FIXME
}

module_init(forwarder_init);
module_exit(forwarder_exit);
