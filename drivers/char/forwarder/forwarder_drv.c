#include <drm/drmP.h>
#include <drm/i915_drm.h>
#include <linux/cdev.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/net.h>
#include <linux/nsproxy.h>
#include <linux/socket.h>
#include <linux/vm_sockets.h>

#include "forwarder.h"

static const int vsock_port = 30000;

#define ERROR(k) do { \
	printk(KERN_ERR "%s:%d\n", __func__, __LINE__); \
	return k; \
} while(0)

static int vsock_send(struct socket *vsock, void* buf, size_t size) {
	struct msghdr msg = {};
	struct kvec iov[1];
	iov[0].iov_base = buf;
	iov[0].iov_len = size;
	return kernel_sendmsg(vsock, &msg, iov, 1, size);
}

static int vsock_recv(struct socket *vsock, void* buf, size_t size) {
	struct msghdr msg = {};
	struct kvec iov[1];
	iov[0].iov_base = buf;
	iov[0].iov_len = size;
	return kernel_recvmsg(vsock, &msg, iov, 1, size, 0);
}

static int forwarder_open(struct inode *inode, struct file *filp)
{
	int err;
	struct socket *vsock;
	struct sockaddr_vm address = { };
	char buf[3];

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
		goto release;
	}
	err = vsock_recv(vsock, buf, sizeof(buf));
	if (err != sizeof(buf) || memcmp(buf, "OK", 3)) {
		if (err >= 0) err = -EIO;
		goto release;
	}
	filp->private_data = vsock;
	return 0;
release:
	sock_release(vsock);
	return err;
}

static int simple_ioctl_cmd[] = {
 DRM_IOCTL_GEM_CLOSE,
 DRM_IOCTL_I915_GEM_BUSY,
 DRM_IOCTL_I915_GEM_CONTEXT_CREATE,
 DRM_IOCTL_I915_GEM_CONTEXT_GETPARAM,
 DRM_IOCTL_I915_GEM_CONTEXT_SETPARAM,
 DRM_IOCTL_I915_GEM_CREATE,
 DRM_IOCTL_I915_GEM_GET_APERTURE,
 DRM_IOCTL_I915_GEM_GET_TILING,
 DRM_IOCTL_I915_GEM_MADVISE,
 DRM_IOCTL_I915_GEM_MMAP_GTT,
 DRM_IOCTL_I915_GEM_SET_DOMAIN,
 DRM_IOCTL_I915_GEM_SET_TILING,
 DRM_IOCTL_I915_GEM_WAIT,
 DRM_IOCTL_I915_GET_RESET_STATS,
 DRM_IOCTL_I915_REG_READ,
 DRM_IOCTL_SET_CLIENT_CAP,
 DRM_IOCTL_VERSION,
 DRM_IOCTL_I915_GETPARAM,
};

#if 0
static int special_ioctl_cmd[] = {
 DRM_IOCTL_I915_GEM_EXECBUFFER2,
 DRM_IOCTL_I915_GEM_MMAP,
 DRM_IOCTL_MODE_GETPLANE,
 DRM_IOCTL_MODE_GETPLANERESOURCES,
 DRM_IOCTL_MODE_GETPROPERTY,
 DRM_IOCTL_MODE_OBJ_GETPROPERTIES,
 DRM_IOCTL_PRIME_FD_TO_HANDLE,
 DRM_IOCTL_PRIME_HANDLE_TO_FD,
};
#endif

static int get_next_ptr(char* buf, int len, char** ptr, size_t* size) {
	unsigned int s;
	if (*ptr > buf + len - sizeof(unsigned int)) {
		printk(KERN_ERR "small buf 1 %p %p %d\n", buf, *ptr, len);
		return -1;
	}
	s = *(unsigned int *)*ptr;
	printk(KERN_ERR "extra buf len is %d\n", s);
	if (*ptr + sizeof(s) + s > buf + len) {
		printk(KERN_ERR "small buf 2 %p %p %d %d\n", buf, *ptr, len, s);
		return -1;
	}
	(*ptr) += sizeof(s);
	*size = s;
	return 0;
}

static int deep_copy(unsigned int cmd, char* buf, int len)
{
	char* ptr;
	size_t size;
	struct drm_version* v;
	struct drm_i915_getparam* g;
	switch (cmd) {
	case DRM_IOCTL_VERSION:
		v = (struct drm_version *) buf;
		ptr = buf + sizeof(*v);
		if(get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if (copy_to_user((void __user *)v->name, ptr, min(size, v->name_len)))
		        return -EFAULT;
		ptr += size;
		if(get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if(copy_to_user((void __user *)v->date, ptr, min(size, v->date_len)))
			return -EFAULT;
		ptr += size;
		if(get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if(copy_to_user((void __user *)v->desc, ptr, min(size, v->desc_len)))
			return -EFAULT;
		return 0;
	case DRM_IOCTL_I915_GETPARAM:
		g = (struct drm_i915_getparam *) buf;
		ptr = buf + sizeof(*g);
		if(get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if (copy_to_user((void __user *)g->value, ptr, min(size, sizeof(int))))
		        return -EFAULT;
		return 0;
	}
	return 0;
}

static long forwarder_ioctl(struct file *filp, unsigned int cmd,
			    unsigned long arg)
{
	int ret;
	int i = 0;
	unsigned int nr = DRM_IOCTL_NR(cmd);
	unsigned int drv_cmd;
	struct syscall_data data;
	unsigned int in_size, out_size, ksize;

	data.call = IOCTL;
	for(i = 0; i < ARRAY_SIZE(simple_ioctl_cmd); ++i) {
		if (DRM_IOCTL_NR(simple_ioctl_cmd[i]) != nr)
			continue;
		drv_cmd = simple_ioctl_cmd[i];
		printk(KERN_WARNING "call ioctl %x %x\n", cmd, drv_cmd);
		out_size = in_size = _IOC_SIZE(cmd);
		if ((cmd & drv_cmd & IOC_IN) == 0)
		    in_size = 0;
		if ((cmd & drv_cmd & IOC_OUT) == 0)
		    out_size = 0;
	        ksize = max(in_size, out_size);
		if (ksize > sizeof(data.ioctl.arg)){
		    printk(KERN_WARNING "Too much data\n");
		    return -ENOMEM;
		}
		if (copy_from_user(&data.ioctl.arg, (void __user *)arg, in_size) != 0) {
		    return -EFAULT;
		}
		data.ioctl.cmd = cmd;
		data.ioctl.len = in_size;
		ret = vsock_send((struct socket *)filp->private_data, &data,
				  offsetof(struct syscall_data, ioctl.arg) + in_size);
		if (ret != offsetof(struct syscall_data, ioctl.arg)  + in_size) 
			ERROR(-EIO);

		ret =vsock_recv((struct socket *)filp->private_data, &data,
				 sizeof(data));
		if (ret < sizeof(data.ret)) {
			printk(KERN_ERR "received:%d\n", ret);
			ERROR(-EIO);
		}
		if (data.ret)
			ERROR(-data.ret);
		if (ret < offsetof(struct syscall_data, ioctl.arg) ||
		    ret != offsetof(struct syscall_data, ioctl.arg) +
		    data.ioctl.len)
			ERROR(-EIO);
                if (deep_copy(drv_cmd, data.ioctl.arg, data.ioctl.len))
			ERROR(-EFAULT);
		out_size = min(out_size, data.ioctl.len);
		if (copy_to_user((void __user *)arg, data.ioctl.arg, out_size) !=
			0)
			ERROR(-EFAULT);
		return 0;
	}
	return -ENOSYS;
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
	.unlocked_ioctl = forwarder_ioctl,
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
