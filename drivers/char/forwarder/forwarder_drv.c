#include <drm/drmP.h>
#include <drm/i915_drm.h>
#include <linux/anon_inodes.h>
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
	printk(KERN_ERR "err:%d %s:%d\n", (int)k, __func__, __LINE__); \
	return k; \
} while(0)

static int vsock_send(struct socket *vsock, void *buf, size_t size)
{
	struct msghdr msg = { };
	struct kvec iov[1];
	iov[0].iov_base = buf;
	iov[0].iov_len = size;
	return kernel_sendmsg(vsock, &msg, iov, 1, size);
}

static int vsock_recv(struct socket *vsock, void *buf, size_t size)
{
	struct msghdr msg = { };
	struct kvec iov[1];
	iov[0].iov_base = buf;
	iov[0].iov_len = size;
	return kernel_recvmsg(vsock, &msg, iov, 1, size, 0);
}

static int forwarder_open(struct inode *, struct file *);
static long forwarder_ioctl(struct file *, unsigned int, unsigned long);
static int forwarder_mmap(struct file *, struct vm_area_struct *);
static int forwarder_release(struct inode *, struct file *);
static int quick_mmap(struct file *, struct vm_area_struct *);
static int quick_release(struct inode *, struct file *);
static long wayland_ioctl(struct file *, unsigned int, unsigned long);

static const struct file_operations mmap_fops = {
	.owner = THIS_MODULE,
	.mmap = quick_mmap,
	.release = quick_release,
};

static const struct file_operations forwarder_fops = {
	.owner = THIS_MODULE,
	.open = forwarder_open,
	.unlocked_ioctl = forwarder_ioctl,
	.mmap = forwarder_mmap,
	.release = forwarder_release,
};

static const struct file_operations wayland_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = wayland_ioctl,
	.release = forwarder_release,
};

static int forwarder_open(struct inode *inode, struct file *filp)
{
	int err, fd = -1;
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
	printk(KERN_WARNING "begin connect\n");
	err = vsock->ops->connect(vsock, (struct sockaddr *)&address,
				  sizeof(address), 0);
	if (err < 0) {
		printk(KERN_WARNING "fail connect\n");
		printk(KERN_ERR "connect vsock %d\n", err);
		goto release;
	}
	if (!inode) {
		fd = *(int *)filp->private_data;
	}
	err = vsock_send(vsock, &fd, sizeof(fd));
	if (err != sizeof(fd)) {
		if (err >= 0)
			err = -EIO;
		goto release;
	}
	err = vsock_recv(vsock, buf, sizeof(buf));
	if (err != sizeof(buf) || memcmp(buf, "OK", 3)) {
		if (err >= 0)
			err = -EIO;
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
	DRM_IOCTL_I915_GEM_EXECBUFFER2,
	DRM_IOCTL_PRIME_HANDLE_TO_FD,
	DRM_IOCTL_PRIME_FD_TO_HANDLE,
	DRM_IOCTL_I915_GEM_MMAP,
	WL_IOCTL_NEW_FD,
};

#if 0
static int special_ioctl_cmd[] = {
	DRM_IOCTL_MODE_GETPLANE,
	DRM_IOCTL_MODE_GETPLANERESOURCES,
	DRM_IOCTL_MODE_GETPROPERTY,
	DRM_IOCTL_MODE_OBJ_GETPROPERTIES,
};
#endif

static int get_next_ptr(char *buf, int len, char **ptr, size_t * size)
{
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

static void *append_arg(uint64_t usr, size_t usr_len,
			char *begin, size_t len, char **end)
{
	void *ret;
	if (*end + sizeof(unsigned int) + usr_len > begin + len) {
		return NULL;
	}
	*(unsigned int *)*end = usr_len;
	(*end) += sizeof(unsigned int);
	if (copy_from_user(*end, (void __user *)usr, usr_len))
		return NULL;
	ret = *end;
	(*end) += usr_len;
	return ret;
}

static int call_hostfd(struct socket *vsock)
{
	unsigned int call = HOSTFD;
	int fd;
	int ret = vsock_send(vsock, &call, sizeof(call));
	if (ret != sizeof(call))
		return -EIO;
	ret = vsock_recv(vsock, &fd, sizeof(fd));
	if (ret != sizeof(fd))
		return -EIO;
	return fd;
}

static int get_host_fd(int fd) {
	struct file * file = fget(fd);
	int ret;
	if (!file)
		ERROR(-EBADF);
	if (file->f_op != &forwarder_fops) {
		fput(file);
		ERROR(-EINVAL);
	}
	ret  = call_hostfd(file->private_data);
	fput(file);
	return ret;
}

static int pre_deep_copy(struct ioctl *ioctl)
{
	struct drm_i915_gem_execbuffer2 *eb;
	char *end;
	struct drm_i915_gem_exec_object2 *eo;
	struct drm_i915_gem_relocation_entry *re;
	struct drm_i915_gem_exec_fence *ef;
	struct drm_prime_handle *h;
	int i, fd;
	switch (ioctl->cmd) {
	case DRM_IOCTL_PRIME_FD_TO_HANDLE:
		h = (struct drm_prime_handle *)ioctl->arg;
		fd = get_host_fd(h->fd);
		if (fd < 0)
			ERROR(fd);
		h->handle = fd;
		return 0;
	case DRM_IOCTL_I915_GEM_EXECBUFFER2:
		eb = (struct drm_i915_gem_execbuffer2 *)ioctl->arg;
		end = ioctl->arg + sizeof(*eb);
		if (eb->buffer_count) {
			eo = append_arg(eb->buffers_ptr,
					sizeof(*eo) * eb->buffer_count,
					ioctl->arg, sizeof(ioctl->arg), &end);
			if (eo == NULL)
				ERROR(-EFAULT);
			for (i = 0; i < eb->buffer_count; ++i, ++eo) {
				if (!append_arg
				    (eo->relocs_ptr,
				     sizeof(*re) * eo->relocation_count,
				     ioctl->arg, sizeof(ioctl->arg), &end))
					ERROR(-EFAULT);
			}
		}
		if (eb->num_cliprects) {
			if (!append_arg
			    (eb->cliprects_ptr, sizeof(*ef) * eb->num_cliprects,
			     ioctl->arg, sizeof(ioctl->arg), &end))
				ERROR(-EFAULT);
		}
		ioctl->len = end - ioctl->arg;
		break;
	}
	return 0;
}

static int setup_fd(int *host_fd, const char* name,
		    const struct file_operations* fops)
{
	struct file *file;
	int ret;
	int flags = O_RDWR;
	unsigned int call;
	struct socket* vsock;

	pr_warn("get host fd %d\n", *host_fd);
	file = anon_inode_getfile(name, fops, host_fd, flags);
	if (IS_ERR(file))
		ERROR(PTR_ERR(file));
	ret = forwarder_open(NULL, file);
	if (ret)
		goto error;
	if (!strcmp(name, "wayland")) {
		vsock = (struct socket *)file->private_data;
		call = WAYLAND;
		ret = vsock_send(vsock, &call, sizeof(call));
		if (ret != sizeof(call))
			goto error;
	}

	ret = get_unused_fd_flags(flags);
	if (ret < 0)
		goto error;

	pr_warning("install fd at %d\n", ret);
	fd_install(ret, file);
	*host_fd = ret;
	return 0;
error:
	fput(file);
	return ret;
}

static void *mmap_phy_addr(uint64_t phy_addr, size_t size, struct file *dev)
{
	void *ptr;
	struct file *filp = anon_inode_getfile("forwarder GEM_MMAP",
					       &mmap_fops, dev,
					       O_RDWR);
	if (IS_ERR(filp))
		return filp;
	get_file(dev);
	ptr = (void *)vm_mmap(filp, 0, size, PROT_READ | PROT_WRITE, MAP_SHARED,
			      phy_addr);
	fput(filp);
	return ptr;
}

static int deep_copy(struct file *filp, unsigned int cmd, char *buf, int len)
{
	char *ptr;
	size_t size;
	struct drm_version *v;
	struct drm_i915_getparam *g;
	struct drm_i915_gem_execbuffer2 *eb;
	struct drm_i915_gem_exec_object2 *eo;
	struct drm_i915_gem_relocation_entry *re;
	struct drm_i915_gem_mmap *mp;
	struct drm_prime_handle *h;
	struct wl_fd * wl;
	int i;
	switch (cmd) {
	case DRM_IOCTL_VERSION:
		v = (struct drm_version *)buf;
		ptr = buf + sizeof(*v);
		if (get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if (copy_to_user
		    ((void __user *)v->name, ptr, min(size, v->name_len)))
			return -EFAULT;
		ptr += size;
		if (get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if (copy_to_user
		    ((void __user *)v->date, ptr, min(size, v->date_len)))
			return -EFAULT;
		ptr += size;
		if (get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if (copy_to_user
		    ((void __user *)v->desc, ptr, min(size, v->desc_len)))
			return -EFAULT;
		return 0;
	case DRM_IOCTL_I915_GETPARAM:
		g = (struct drm_i915_getparam *)buf;
		ptr = buf + sizeof(*g);
		if (get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if (copy_to_user
		    ((void __user *)g->value, ptr, min(size, sizeof(int))))
			return -EFAULT;
		return 0;
	case DRM_IOCTL_I915_GEM_EXECBUFFER2:
		eb = (struct drm_i915_gem_execbuffer2 *)buf;
		ptr = buf + sizeof(*eb);
		if (get_next_ptr(buf, len, &ptr, &size))
			ERROR(-EFAULT);
		eo = (struct drm_i915_gem_exec_object2 *)ptr;
		if (copy_to_user
		    ((void __user *)eb->buffers_ptr, ptr,
		     min(size, sizeof(*eo) * eb->buffer_count)))
			ERROR(-EFAULT);
		for (i = 0; i < eb->buffer_count; ++i, ++eo) {
			ptr += size;
			if (get_next_ptr(buf, len, &ptr, &size))
				ERROR(-EFAULT);
			if (copy_to_user((void __user *)eo->relocs_ptr,
					 ptr, min(size, sizeof(*re) *
						  eo->relocation_count)))
				ERROR(-EFAULT);
		}
		return 0;
	case DRM_IOCTL_I915_GEM_MMAP:
		mp = (struct drm_i915_gem_mmap *)buf;
		ptr = mmap_phy_addr(mp->addr_ptr, mp->size, filp);
		if (IS_ERR(ptr))
			ERROR(PTR_ERR(ptr));
		mp->addr_ptr = (uint64_t) ptr;
		return 0;
	case DRM_IOCTL_PRIME_HANDLE_TO_FD:
		h = (struct drm_prime_handle *)buf;
		if (setup_fd(&h->fd, "forwarder", &forwarder_fops))
			ERROR(-ENOMEM);
		return 0;
	case WL_IOCTL_NEW_FD:
		wl = (struct wl_fd *)buf;
		if (setup_fd(&wl->fd, "wayland", &wayland_fops))
			ERROR(-ENOMEM);
		return 0;
	}
	return 0;
}

static int wayland_recvmsg(struct socket* vsock, unsigned long arg, size_t size)
{
	struct user_msghdr msg = {};
	struct iovec iov;
	char stack[1536];
	int ret, read;
	if (copy_from_user(&msg, (void __user *)arg, size))
		ERROR(-EFAULT);
	// FIXME
	if (msg.msg_namelen||msg.msg_name)
		ERROR(-EINVAL);
	// FIXME
	if (msg.msg_iovlen != 1)
		ERROR(-EINVAL);
	if (copy_from_user(&iov, (void __user *)msg.msg_iov, sizeof(iov)))
		ERROR(-EFAULT);
	if (put_user(0,  &((struct user_msghdr *)arg)->msg_controllen))
		ERROR(-EFAULT);
	read = min(sizeof(stack), iov.iov_len);
	ret = vsock_recv(vsock, stack, read);
	if (ret < 0)
		ERROR(ret);
	if (copy_to_user((void __user *)iov.iov_base, stack, ret))
		ERROR(-EFAULT);
	if (put_user(ret,  &((struct user_msghdr *)arg)->msg_iovlen))
		ERROR(-EFAULT);
	return ret;
}

static int wayland_sendmsg(struct socket* vsock, unsigned long arg, size_t size)
{
	struct user_msghdr msg = {};
	struct iovec iov;
	char stack[1536];
	struct cmsghdr* cmsg = (struct cmsghdr *)stack;
	int ret;
        char *data, *end;
	int *fd;
	size_t outlen;
	if (copy_from_user(&msg, (void __user *)arg, size))
		ERROR(-EFAULT);
	// FIXME
	if (msg.msg_namelen||msg.msg_name)
		ERROR(-EINVAL);
	// FIXME
	if (msg.msg_iovlen != 1)
		ERROR(-EINVAL);
	if (copy_from_user(&iov, (void __user *)msg.msg_iov, sizeof(iov)))
		ERROR(-EFAULT);
	if (msg.msg_controllen) {
		if (copy_from_user(stack, (void __user *)msg.msg_control,
				   msg.msg_controllen))
			ERROR(-EFAULT);
		if (cmsg->cmsg_level != SOL_SOCKET ||
		    cmsg->cmsg_type != SCM_RIGHTS)
			ERROR(-EINVAL);
		msg.msg_control = cmsg;
		//FIXME
		if (CMSG_ALIGN(msg.msg_controllen) !=
		    CMSG_ALIGN(cmsg->cmsg_len))
			ERROR(-EINVAL);
		data = CMSG_DATA(cmsg);
                end = data + cmsg->cmsg_len - CMSG_LEN(0);
		for (fd = (int *)data; fd < (int *)end; ++fd) {
			ret = get_host_fd(*fd);
			if (ret < 0)
				ERROR(-EINVAL);
			*fd = ret;
		}
	} else {
		memset(stack, 0, sizeof(*cmsg));
		end = stack + sizeof(*cmsg);
	}
	outlen = end - stack;
	outlen += sizeof(int);
	outlen += iov.iov_len;
	*(int *)end = iov.iov_len;
	if (outlen > sizeof(stack))
		ERROR(-ENOMEM);
	if (copy_from_user(end + sizeof(int), (void __user *)iov.iov_base, iov.iov_len))
		ERROR(-EFAULT);
	ret = vsock_send(vsock, stack, outlen);
	if (ret != outlen)
		ERROR(-EIO);
	return 0;
}

static long wayland_ioctl(struct file *filp, unsigned int cmd,
			    unsigned long arg)
{
	struct socket* vsock = (struct socket *)filp->private_data;
	switch (cmd) {
	case WL_IOCTL_RECVMSG:
		return wayland_recvmsg(vsock, arg, _IOC_SIZE(cmd));
	case WL_IOCTL_SENDMSG:
		return wayland_sendmsg(vsock, arg, _IOC_SIZE(cmd));
	default:
		return -ENOSYS;
	}
}

static unsigned int ioctl_cmd(unsigned int cmd)
{
	return  _IOC_NR(cmd) | (_IOC_TYPE(cmd) << 8);

}

static long forwarder_ioctl(struct file *filp, unsigned int cmd,
			    unsigned long arg)
{
	int ret;
	int i = 0;
	unsigned int nr = ioctl_cmd(cmd);
	unsigned int drv_cmd;
	struct syscall_data data;
	unsigned int in_size, out_size, ksize;

	data.call = IOCTL;
	for (i = 0; i < ARRAY_SIZE(simple_ioctl_cmd); ++i) {
		if (ioctl_cmd(simple_ioctl_cmd[i]) != nr)
			continue;
		drv_cmd = simple_ioctl_cmd[i];
		printk(KERN_WARNING "call ioctl %x %x\n", cmd, drv_cmd);
		out_size = in_size = _IOC_SIZE(cmd);
		if ((cmd & drv_cmd & IOC_IN) == 0)
			in_size = 0;
		if ((cmd & drv_cmd & IOC_OUT) == 0)
			out_size = 0;
		ksize = max(in_size, out_size);
		if (ksize > sizeof(data.ioctl.arg)) {
			printk(KERN_WARNING "Too much data\n");
			ERROR(-ENOMEM);
		}
		if (copy_from_user(&data.ioctl.arg, (void __user *)arg, in_size)
		    != 0)
			ERROR(-EFAULT);
		data.ioctl.cmd = cmd;
		data.ioctl.len = in_size;
		if (pre_deep_copy(&data.ioctl))
			ERROR(-EFAULT);
		in_size = data.ioctl.len;
		ret = vsock_send((struct socket *)filp->private_data, &data,
				 offsetof(struct syscall_data,
					  ioctl.arg) + in_size);
		if (ret != offsetof(struct syscall_data, ioctl.arg) + in_size)
			 ERROR(-EIO);

		ret = vsock_recv((struct socket *)filp->private_data, &data,
				 sizeof(data));
		if (ret < offsetof(struct syscall_data, ioctl)) {
			printk(KERN_ERR "received:%d\n", ret);
			ERROR(-EIO);
		}
		if (data.ret)
			ERROR(-data.ret);
		if (ret < offsetof(struct syscall_data, ioctl.arg) ||
		    ret != offsetof(struct syscall_data, ioctl.arg) +
		    data.ioctl.len)
			 ERROR(-EIO);
		if (deep_copy(filp, drv_cmd, data.ioctl.arg, data.ioctl.len))
			ERROR(-EFAULT);
		out_size = min(out_size, data.ioctl.len);
		if (copy_to_user((void __user *)arg, data.ioctl.arg, out_size)
		    != 0)
			ERROR(-EFAULT);
		return 0;
	}
	return -ENOSYS;
}

//FIXME  host need to verify address/size etc.
void munmap_host(struct vm_area_struct *vma)
{
	struct syscall_data data;
	struct file *dev = (struct file *)vma->vm_file->private_data;
	struct socket *vsock = (struct socket *)dev->private_data;
	int size, ret;
	data.call = MUNMAP;
	data.munmap.addr = (unsigned long)vma->vm_private_data;
	data.munmap.size = vma->vm_end - vma->vm_start;
	size = offsetof(struct syscall_data, munmap) + sizeof(data.munmap);
	ret = vsock_send(vsock, &data, size);
	if (ret != size) {
		printk(KERN_ERR "Can't send out munmap request\n");
		return;
	}
	size = offsetof(struct syscall_data, munmap);
	ret = vsock_recv(vsock, &data, size);
	if (ret != size) {
		printk(KERN_ERR "Can't receive munmap reply\n");
		return;
	}
	if (data.ret) {
		printk(KERN_ERR "host munmap report error %d\n", data.ret);
	}
	return;
}

static const struct vm_operations_struct vm_ops = {
	.close = munmap_host,
};

static int quick_mmap(struct file *filp, struct vm_area_struct *vma)
{
	int ret;
	unsigned long size = vma->vm_end - vma->vm_start;
	ret = io_remap_pfn_range(vma, vma->vm_start, vma->vm_pgoff,
				 size, vma->vm_page_prot);
	printk(KERN_WARNING "%p quick mmap done %d\n", vma->vm_ops, ret);
	vma->vm_private_data = (void *)(vma->vm_pgoff << PAGE_SHIFT);
	if (ret)
		vm_ops.close(vma);
	else
		vma->vm_ops = &vm_ops;
	return ret;
}

static int forwarder_mmap(struct file *filp, struct vm_area_struct *vma)
{
	struct socket *vsock = filp->private_data;
	struct syscall_data data;
	int ret, size;
	data.call = MMAP;
	data.mmap.off = vma->vm_pgoff * PAGE_SIZE;
	data.mmap.size = vma->vm_end - vma->vm_start;
	size = offsetof(struct syscall_data, mmap) + sizeof(data.mmap);
	ret = vsock_send(vsock, &data, size);
	if (ret != size) {
		printk(KERN_WARNING "send msg failure %d\n", ret);
		ERROR(-EIO);
	}
	ret = vsock_recv(vsock, &data, sizeof(data));
	if (ret != size) {
		printk(KERN_WARNING "recv msg failure %d\n", ret);
		ERROR(-EIO);
	}
	if (data.ret)
		ERROR(-data.ret);
	printk(KERN_WARNING "%lx %ld\n", data.mmap.pfn, data.mmap.size);
	ret = io_remap_pfn_range(vma, vma->vm_start, data.mmap.pfn,
				 data.mmap.size, vma->vm_page_prot);
	//FIXME hook for vm_ops.close
	printk(KERN_WARNING "forwarder mmap done %d\n", ret);
	return ret;
}

static int forwarder_release(struct inode *inode, struct file *filp)
{
	sock_release((struct socket *)filp->private_data);
	filp->private_data = NULL;
	return 0;
}

static int quick_release(struct inode *inode, struct file *filp)
{
	fput((struct file *)filp->private_data);
	filp->private_data = NULL;
	return 0;
}

#define DEV_NAME "lepton"

struct forwarder_dev {
	dev_t dev_num;
	struct device *dev;
	struct class *class;
	struct cdev cdev;
};

static int __init forwarder_init(void)
{
	struct forwarder_dev *dev = NULL;
	int ret;

	dev = kzalloc(sizeof(*dev), GFP_KERNEL);
	if (!dev)
		return -ENOMEM;

	ret = alloc_chrdev_region(&dev->dev_num, 0, 1, DEV_NAME);
	if (ret) {
		ret = -ENOMEM;
		pr_warn("can't alloc region\n");
		goto free_dev;
	}
	dev->class = class_create(THIS_MODULE, DEV_NAME);
	if (IS_ERR(dev->class)) {
		ret = PTR_ERR(dev->class);
		pr_warn("can't create class\n");
		goto unregister_region;
	}
	dev->dev =
	    device_create(dev->class, NULL, dev->dev_num, dev, DEV_NAME "%d",
			  0);
	if (IS_ERR(dev->dev)) {
		ret = PTR_ERR(dev->dev);
		pr_warn(DEV_NAME ": failed to create device: %d\n", ret);
		goto destroy_class;
	}
	cdev_init(&dev->cdev, &forwarder_fops);
	dev->cdev.owner = THIS_MODULE;
	ret = cdev_add(&dev->cdev, dev->dev_num, 1);
	if (ret) {
		pr_warn("can't add char device %d", ret);
		goto destroy_device;
	}
	return 0;

destroy_device:
	put_device(dev->dev);
destroy_class:
	class_destroy(dev->class);
unregister_region:
	unregister_chrdev_region(dev->dev_num, 0);
free_dev:
	kfree(dev);
	return ret;
}

static void __exit forwarder_exit(void)
{
	// FIXME
}

module_init(forwarder_init);
module_exit(forwarder_exit);
