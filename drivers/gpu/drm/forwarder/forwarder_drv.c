#include <drm/drmP.h>
#include <drm/i915_drm.h>
#include <linux/net.h>
#include <linux/nsproxy.h>
#include <linux/socket.h>
#include <linux/vm_sockets.h>

static const int vsock_port = 30000;

static int forwarder_open(struct drm_device *dev, struct drm_file *file)
{
	int err;
	struct socket *vsock;
	struct sockaddr_vm address = {};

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
	file->driver_priv = vsock;
	return 0;
}

static void forwarder_postclose(struct drm_device *dev, struct drm_file *file)
{
	sock_release((struct socket *)file->driver_priv);
	file->driver_priv = NULL;
}

static int forward_ioctl(unsigned long ioctl_num, size_t size,
			 struct drm_device *dev, void *data,
			 struct drm_file *file_priv)
{
	struct msghdr msg;
	struct kvec iov[2];
	size_t txsize;
	int ret;
	int header[2];
	drm_i915_getparam_t* old_data, tmp;
	if (ioctl_num == DRM_IOCTL_I915_GETPARAM) {
		printk(KERN_WARNING "keep old data\n");
		old_data = data;
		tmp = *old_data;
		data = &tmp;
	}

	header[0]=ioctl_num;
	header[1]=size;

	memset(&msg, 0, sizeof(msg));
	iov[0].iov_base = &header;
	iov[0].iov_len = sizeof(header);
	iov[1].iov_base = data;
	iov[1].iov_len = size;
	txsize =  iov[0].iov_len + iov[1].iov_len;

	ret = kernel_sendmsg((struct socket *)file_priv->driver_priv,
			     &msg, iov, 2, txsize);
	if (ret != txsize) {
		printk(KERN_WARNING "send msg failure %d\n", ret);
		return -EIO;
	}
	ret = kernel_recvmsg((struct socket *)file_priv->driver_priv,
			     &msg, iov, 2, txsize, 0);
	if (ret != txsize) {
		printk(KERN_WARNING "recv msg failure %d\n", ret);
		return -EIO;
	}
	ret = header[0];
	if (ret == 0 && ioctl_num == DRM_IOCTL_I915_GETPARAM) {
	   int v = (long)tmp.value;
	   if (put_user(v, old_data->value)) {
		printk(KERN_WARNING "can't put user");
		return -EFAULT;
	   }
	}
	return ret;
}

#define STUB(IOCTL, func) \
static int func(struct drm_device *dev, void *data, \
	        struct drm_file *file_priv) \
{ \
	return forward_ioctl(DRM_IOCTL_ ## IOCTL, sizeof(struct drm_ ## func), \
			     dev, data, file_priv); \
}

STUB(I915_GETPARAM, i915_getparam)
STUB(I915_GEM_GET_APERTURE, i915_gem_get_aperture)
STUB(I915_GEM_CREATE, i915_gem_create)
STUB(I915_GEM_SET_TILING, i915_gem_set_tiling)

#define DRM_IOCTL_ENTRY(a, b) DRM_IOCTL_DEF_DRV(a, b, DRM_RENDER_ALLOW)

static const struct drm_ioctl_desc i915_ioctls[] = {
	DRM_IOCTL_ENTRY(I915_GETPARAM, i915_getparam),
	DRM_IOCTL_ENTRY(I915_GEM_GET_APERTURE, i915_gem_get_aperture),
	DRM_IOCTL_ENTRY(I915_GEM_CREATE, i915_gem_create),
	DRM_IOCTL_ENTRY(I915_GEM_SET_TILING, i915_gem_set_tiling),
};

#define DRIVER_NAME         "i915"
#define DRIVER_DESC         "Render Node Forwarder"
#define DRIVER_DATE         "20181023"

#define DRIVER_MAJOR        1
#define DRIVER_MINOR        0
#define DRIVER_PATCHLEVEL   0

static const struct file_operations forwarder_fops = {
	.owner = THIS_MODULE,
	.open = drm_open,
	.poll = drm_poll,
	.read = drm_read,
	.unlocked_ioctl	= drm_ioctl,
	.release = drm_release,
	.compat_ioctl = drm_compat_ioctl,
	.llseek = noop_llseek,
};

static struct drm_driver driver = {
	.driver_features = DRIVER_RENDER,

	.open = forwarder_open,
	.postclose = forwarder_postclose,
	.ioctls = i915_ioctls,
	.num_ioctls = ARRAY_SIZE(i915_ioctls),
	.fops = &forwarder_fops,

	.name = DRIVER_NAME,
	.desc = DRIVER_DESC,
	.date = DRIVER_DATE,
	.major = DRIVER_MAJOR,
	.minor = DRIVER_MINOR,
	.patchlevel = DRIVER_PATCHLEVEL,
};

static int __init forwarder_init(void)
{
	struct drm_device *dev;
	int ret;
	dev = drm_dev_alloc(&driver, NULL);
	if (IS_ERR(dev))
		return PTR_ERR(dev);

	ret = drm_dev_register(dev, 0);
	if (ret)
		goto err_free;
	return 0;
err_free:
	drm_dev_unref(dev);
	return ret;
}

static void __exit forwarder_exit(void)
{
	// FIXME
}

module_init(forwarder_init);
module_exit(forwarder_exit);
