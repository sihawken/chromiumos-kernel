#include <drm/drmP.h>
#include <drm/i915_drm.h>
#include <linux/atomic.h>
#include <linux/anon_inodes.h>
#include <linux/cdev.h>
#include <linux/compat.h>
#include <linux/kthread.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/net.h>
#include <linux/nsproxy.h>
#include <linux/socket.h>
#include <linux/syscalls.h>
#include <linux/virtio_wl.h>
#include <linux/vm_sockets.h>
#include <uapi/drm/virtgpu_drm.h>
#include <uapi/linux/dma-buf.h>
#include <uapi/linux/kvm_para.h>
#include <uapi/linux/sync_file.h>

#include "forwarder.h"

static const int vsock_port = 30000;

#define SYS_DATA_SIZE (2 << 20)

#define MAX_IOCTL_DATA_SIZE (SYS_DATA_SIZE - offsetof(struct syscall_data, ioctl.data))

#define MAX_IPC_DATA_SIZE (IPC_PAGE_SIZE - offsetof(struct ipc, data))


#define ERROR(k) do { \
	pr_err("ERR:%d %s:%d\n", (int)k, __func__, __LINE__); \
	return k; \
} while(0)

#define ERROR_RELEASE(k) do { \
	kfree(data); \
	if (k) pr_err("ERR:%d %s:%d\n", (int)k, __func__, __LINE__); \
	return k; \
} while(0)

#define bug(fmt, ...) do { \
	printk(KERN_ERR "ERR: %s:%d " fmt, __func__, __LINE__ , ##__VA_ARGS__); \
	BUG(); \
} while(0)

struct forward {
	wait_queue_head_t wq;
	int host_fd;
	atomic_t in_wait;
	char signaled;
};

struct wait_poll {
	void* data;
	int fd;
};

#define POOL_SIZE 4

struct vsock_pool {
	struct socket* socks[POOL_SIZE];
	DECLARE_BITMAP(map, POOL_SIZE);
	struct mutex lock;
	struct semaphore free;
};

static struct vsock_pool stream_pool;
//static struct vsock_pool ipc_pool;

static struct socket* event_sock;

static int enable = 1;
static int crostini = 1;
static ushort major = 226;
static int hyper_ipc = 1;
static int cursor_hack;
static int stream_bar = 65536;
static int hyper_ipc_working;

//FIXME, we should get these from host.
static ushort vendor = 0x8086;
static ushort device = 0x591e;
static ushort subsystem_vendor;
static ushort subsystem_device;
static char config[64];

enum {
	RENDER_MINOR = (DRM_MINOR_RENDER << 6),
	SYNC_MINOR,
	WL_MINOR,
};

#define MINOR_NUM 3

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
static loff_t forwarder_lseek(struct file *file, loff_t offset, int whence);
static long sync_ioctl(struct file *, unsigned int, unsigned long);
static unsigned int sync_poll(struct file *file, poll_table *wait);
static long sw_sync_ioctl(struct file *, unsigned int, unsigned long);

static long wl_ioctl(struct file *, unsigned int, unsigned long);

ssize_t no_read(struct file * f, char __user * tr, size_t l, loff_t * off)
{
	BUG();
}

ssize_t no_write(struct file *f, const char __user * tr, size_t l, loff_t *off)
{
	BUG();
}

static unsigned int no_poll(struct file *file, poll_table *wait)
{
	BUG();
}

static const struct file_operations entry_fops = {
	.owner = THIS_MODULE,
	.open = forwarder_open,
};

static const struct file_operations mmap_fops = {
	.owner = THIS_MODULE,
	.mmap = quick_mmap,
	.release = quick_release,
	.read = no_read,
	.write = no_write,
	.poll = no_poll,
};

static const struct file_operations forwarder_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = forwarder_ioctl,
	.compat_ioctl = forwarder_ioctl,
	.mmap = forwarder_mmap,
	.llseek = forwarder_lseek,
	.release = forwarder_release,
	.read = no_read,
	.write = no_write,
	.poll = no_poll,
};

static const struct file_operations wl_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = wl_ioctl,
	.read = no_read,
	.write = no_write,
	.poll = no_poll,
};

static const struct file_operations wayland_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = wayland_ioctl,
	.release = forwarder_release,
	.read = no_read,
	.write = no_write,
	.poll = sync_poll,
};

static const struct file_operations sync_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = sync_ioctl,
	.compat_ioctl = sync_ioctl,
	.poll = sync_poll,
	.release = forwarder_release,
	.read = no_read,
	.write = no_write,
};

static const struct file_operations sw_sync_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = sw_sync_ioctl,
	.compat_ioctl = sw_sync_ioctl,
	.release = forwarder_release,
	.read = no_read,
	.write = no_write,
	.poll = no_poll,
};

static const struct file_operations mem_fd_fops = {
	.owner = THIS_MODULE,
	.mmap = forwarder_mmap,
	.release = forwarder_release,
	.llseek = forwarder_lseek,
	.read = no_read,
	.write = no_write,
	.poll = no_poll,
};

struct host_mmap {
	uint32_t pn_off;
	uint32_t pn_count;
	uint64_t count;
};

static struct mutex ipc_mutex;
static struct mutex ipc_cmd_mutex;
static struct ipc* ipc;
static char* ipcq[IPC_COUNT];

static struct mutex stream_mutex;
static struct semaphore free_stream_socks;

uint64_t host_addr[2];

#define ADDR_4G (1UL << 32)
#define ADDR_12G (3UL << 32)

static uint64_t phy_host_addr(uint64_t addr)
{
	if (addr < ADDR_4G)
		return addr + host_addr[0];
	return addr + host_addr[1] - ADDR_4G;
}

static uint64_t get_host_addr(void * addr)
{
	uint64_t guest_phy = virt_to_phys(addr);
	return phy_host_addr(guest_phy);
}

static void * get_guest_addr(uint64_t addr)
{
	if (addr >= host_addr[0] && addr < host_addr[0] + ADDR_4G)
		return phys_to_virt(addr - host_addr[0]);
	if (addr >= host_addr[1] && addr < host_addr[1] + ADDR_12G)
		return phys_to_virt(addr - host_addr[1] + ADDR_4G);
	bug("strange host addr %llx\n", addr);
	return NULL;
}

static inline int64_t host_cmd(unsigned int cmd, int arg1, int arg2, int arg3,
			       unsigned long host_arg)
{
	static unsigned int ipc_seq;
	char type = _IOC_TYPE(cmd);
	int64_t ret;

	if (hyper_ipc && hyper_ipc_working && type != 'w' &&
	    cmd != DRM_IOCTL_I915_GEM_MMAP)
		return kvm_hypercall3(KVM_HC_FORWARDING, arg1, cmd, host_arg);
	mutex_lock(&ipc_cmd_mutex);
	ipc->cmd = cmd;
	ipc->arg1 = arg1;
	ipc->arg2 = arg2;
	ipc->arg3 = arg3;
	ipc->seq = (++ipc_seq);
	++ipc_seq;
	do {} while(ipc->seq != ipc_seq);
	ret = ipc->ret;
	mutex_unlock(&ipc_cmd_mutex);
	return ret;
}

static unsigned int sync_poll(struct file *file, poll_table *wait)
{
	struct forward* fwd = (struct forward *)file->private_data;
	int host_fd;
	int ret;
	struct wait_poll wp;
	poll_wait(file, &fwd->wq, wait);
	host_fd = fwd->host_fd;
	if (host_fd < 0) {
		BUG();
	}
	if (fwd->signaled)
		return POLLIN;
	if (!atomic_cmpxchg(&fwd->in_wait, 0, 1)) {
		get_file(file);
		wp.data = file;
		wp.fd = host_fd;
		ret = vsock_send(event_sock, &wp, sizeof(wp));
		if (ret != sizeof(wp))
			BUG();
	}
	return 0;
}

static int connect_vsock(struct socket** sock) {
	int err;
	struct socket *vsock;
	struct sockaddr_vm address = { };
	int i;

	err = __sock_create(current->nsproxy->net_ns, PF_VSOCK, SOCK_STREAM, 0,
			    &vsock, 1);
	if (err) {
		printk(KERN_ERR "creat vsock %d\n", err);
		BUG();
	}
	address.svm_family = AF_VSOCK;
	address.svm_port = vsock_port;
	address.svm_cid = VMADDR_CID_HOST;
	for (i = 0; i < 3; ++i) {
		err = vsock->ops->connect(vsock, (struct sockaddr *)&address,
				  sizeof(address), 0);
		if (err == -EINTR) {
			msleep(10);
			continue;
		}
		break;
	}
	if (err < 0) {
		printk(KERN_WARNING "fail connect\n");
		printk(KERN_ERR "connect vsock %d\n", err);
		sock_release(vsock);
		return err;
	}
	*sock = vsock;
	return 0;
}

struct task_struct * wait_wake;

static int quick_forwarder_open(struct file *filp)
{
	int fd = -1;
	struct forward * fwd = kzalloc(sizeof(*fwd), GFP_KERNEL);

	if (fwd == NULL)
		ERROR(-ENOMEM);
	init_waitqueue_head(&fwd->wq);

	if (event_sock == NULL)bug("why no event sock");
	fd = *(int *)filp->private_data;
	if (fd < 0) {
		bug("new dev fd %d\n", fd);
	}
	fwd->host_fd = fd;
	filp->private_data = fwd;
	return 0;
}

static int forwarder_open(struct inode* inode, struct file *filp)
{
	unsigned long host_fd_cmd = 0;
	const struct file_operations *ops, *new_ops;
	int ret = -1;
	unsigned short minor = iminor(inode);
	struct forward * fwd;

	if (event_sock == NULL) {
		wake_up_process(wait_wake);
		while(event_sock == NULL) {
			pr_warn("wait socket\n");
			msleep(1000);
		}
	}

	switch (minor) {
		case RENDER_MINOR:
			host_fd_cmd = WL_CMD_NEW_RENDER_FD;
			ops = &forwarder_fops;
			break;
		case SYNC_MINOR:
			host_fd_cmd = WL_CMD_NEW_SYNC_FD;
			ops = &sw_sync_fops;
			break;
		case WL_MINOR:
			ops = &wl_fops;
			break;
		default:
			return -ENODEV;
	}

	new_ops = fops_get(ops);
	if (new_ops == NULL)
		return -ENODEV;

	if (host_fd_cmd) {
		ret = host_cmd(host_fd_cmd, 0, 0, 0, 0);
		if (ret < 0)
			goto err;
	}
	if (ret >=0) {
		fwd = kzalloc(sizeof(*fwd), GFP_KERNEL);
		if (fwd == NULL) {
			ret = -ENOMEM;
			goto err;
		}
		init_waitqueue_head(&fwd->wq);
		fwd->host_fd = ret;
		filp->private_data = fwd;
	}
	replace_fops(filp, new_ops);
	return 0;
err:
	fops_put(new_ops);
	return ret;
}

#define SYNC_IOC_LEGACY_MERGE 0xc0283e01
#define SYNC_IOC_LEGACY_FENCE_INFO 0xc0283e02

static void *copy_ptr(uint64_t* usr_ptr, size_t usr_len, int write_only,
			  uint64_t keep[], uint32_t c, uint32_t maxc,
			  int need_keep,
			  char *begin, char **end, int line)
{
	void *ret;
	uint64_t usr = (*usr_ptr);
	static uint32_t max, ct;

	if (need_keep && c >= maxc) {
		pr_warn("Too many pointers to keep %d %d\n",c, maxc);
		return NULL;
	}
	ct = * end - begin + usr_len;
	if (ct > max) {
		max =  ct;
		pr_warn("max data size: %d\n", ct);
	}
	if (ct > MAX_IPC_DATA_SIZE) {
		bug("too much data %ld %d\n", usr_len, line);
		return NULL;
	}
	if (usr_len && !write_only && copy_from_user(*end, (void __user *)usr, usr_len)) {
		bug("can't copy %llx %p %d %ld\n", usr, *end, line, usr_len);
		return NULL;
	}
	ret = *end;
	if (need_keep) keep[c] = usr;
	if (usr_len)
		*usr_ptr = get_host_addr(ret);
	else
		*usr_ptr = 0;
	(*end) += usr_len;
	return ret;
}

static int get_host_fd(int fd, const struct file_operations* op, struct file**
		       fp, int line) {
	struct file * file = fget(fd);
	struct forward * fwd;
	int ret;
	if (!file)
		ERROR(-EBADF);
	if ((op && file->f_op != op) ||
	    (file->f_op != &forwarder_fops &&
	    file->f_op != &sync_fops &&
	    file->f_op != &mem_fd_fops &&
	    file->f_op != &sw_sync_fops)) {
		fput(file);
		pr_warn("from %s %d %d\n", file->f_path.dentry->d_name.name, fd, line);
		if (cursor_hack &&
		    strstr(file->f_path.dentry->d_name.name, "cursor")) {
			*fp = NULL;
			return 200;
		}
		BUG();
		ERROR(-EINVAL);
	}
	fwd = (struct forward *)file->private_data;
	if (fwd->host_fd < 0) {
		pr_warn("unexpected");
		BUG();
	}
	ret  = fwd->host_fd;
	*fp = file;
	return ret;
}

static inline void to_keep(uint64_t v, uint64_t keep[], uint32_t c,
			   uint32_t maxc)
{
	if (c >= maxc) {
		pr_warn("Too much too keep %d\n", c);
		BUG();
	}
	keep[c] = v;
}

#define DRM_IOCTL_MODE_GETPLANERESOURCES32 0xc00c64b5
#define DRM_IOCTL_MODE_OBJ_GETPROPERTIES32 0xc01c64b9

static int pre_deep_copy(unsigned int cmd, char *data, int *guest_fd,
			     struct file** hold_fp, uint64_t keep_ptr[],
			     uint32_t *count)
{
	char *end;
	struct drm_i915_gem_execbuffer2 *eb;
	struct drm_i915_gem_exec_object2 *eo;
	struct drm_i915_gem_relocation_entry *re;
	struct drm_i915_gem_exec_fence *ef;
	struct drm_prime_handle *h;
	struct sync_merge_data* md;
	struct sync_file_info* fi;
	struct sync_fence_info* sf;
	struct drm_mode_get_property *gp;
	struct drm_mode_get_plane_res *pr;
	struct drm_mode_get_plane* mgp;
	struct drm_mode_obj_get_properties * opr;
	struct drm_i915_getparam *g;
	struct drm_version *v;
	int i, fd;
	uint32_t c = 0;

	switch (cmd) {
	case SYNC_IOC_FILE_INFO:
		fi = (struct sync_file_info*) data;
		if (fi->num_fences && fi->sync_fence_info) {
			if (fi->num_fences * sizeof(*sf) + sizeof(*fi) >
			    MAX_IPC_DATA_SIZE) {
				pr_warn("too many fences %d\n", fi->num_fences);
				BUG();
			}
			to_keep(fi->sync_fence_info, keep_ptr, c++, *count);
			fi->sync_fence_info = get_host_addr(fi + 1);
		}
		break;
	case SYNC_IOC_MERGE:
		md = (struct sync_merge_data *)data;
		*guest_fd = md->fd2;
		fd = get_host_fd(md->fd2, &sync_fops, hold_fp, __LINE__);
		if (fd<0) {
			BUG();
			ERROR(-EINVAL);
		}
		md->fd2 = fd;
		break;
	case DRM_IOCTL_PRIME_FD_TO_HANDLE:
		h = (struct drm_prime_handle *)data;
		*guest_fd = h->fd;
		fd = get_host_fd(h->fd, NULL, hold_fp, __LINE__);
		if (fd < 0)
			ERROR(fd);
		h->fd = fd;
		break;
	case DRM_IOCTL_I915_GEM_EXECBUFFER2_WR:
	case DRM_IOCTL_I915_GEM_EXECBUFFER2:
		eb = (struct drm_i915_gem_execbuffer2 *)data;
		end = data + sizeof(*eb);
		if (eb->flags & I915_EXEC_FENCE_ARRAY)BUG();
		if (eb->flags & I915_EXEC_FENCE_IN) {
			*guest_fd = lower_32_bits(eb->rsvd2);
			fd = get_host_fd(*guest_fd, &sync_fops, hold_fp, __LINE__);
			if (fd < 0) {
				BUG();
				ERROR(-EINVAL);
			}
			eb->rsvd2 = fd;
		}
		if (eb->buffer_count) {
			eo = copy_ptr(&eb->buffers_ptr,
					  sizeof(*eo) * eb->buffer_count,
					  0, keep_ptr, c++, *count, 1,
					  data, &end, __LINE__);
			if (eo == NULL)
				ERROR(-EFAULT);
			for (i = 0; i < eb->buffer_count; ++i, ++eo) {
				to_keep(eo->offset, keep_ptr, c++, *count);
				if (eo->relocation_count==0)
					continue;
				if(copy_ptr(&eo->relocs_ptr,
				     sizeof(*re) * eo->relocation_count,
				     0, NULL, 0, 0, 0,
				     data, &end,  __LINE__) == NULL)
					ERROR(-EFAULT);
			}
		}
		if (eb->num_cliprects) {
			if (copy_ptr(&eb->cliprects_ptr,
					 sizeof(*ef) * eb->num_cliprects,
					 0, NULL, 0, 0, 0,
					 data, &end, __LINE__) == NULL)
				ERROR(-EFAULT);
		}
		break;
	case DRM_IOCTL_MODE_GETPROPERTY:
		gp = (struct drm_mode_get_property *)data;
		end = data + sizeof(*gp);
		to_keep(gp->count_values, keep_ptr, c++, *count);
		to_keep(gp->count_enum_blobs, keep_ptr, c++, *count);
		if (copy_ptr(&gp->values_ptr, gp->count_values * sizeof(uint64_t),
				 1, keep_ptr, c++, *count, 1, data, &end,
				 __LINE__)==NULL)
			ERROR(-EFAULT);
		if (copy_ptr(&gp->enum_blob_ptr,
				 gp->count_enum_blobs *
				   sizeof(struct drm_mode_property_enum),
				 1, keep_ptr, c++, *count, 1, data, &end,
				 __LINE__)==NULL)
			ERROR(-EFAULT);
		break;
	case DRM_IOCTL_MODE_GETPLANERESOURCES:
	case DRM_IOCTL_MODE_GETPLANERESOURCES32:
		pr = (struct drm_mode_get_plane_res *)data;
		end = data + sizeof(*pr);
		to_keep(pr->count_planes, keep_ptr, c++, *count);
		if (copy_ptr(&pr->plane_id_ptr, pr->count_planes * sizeof(int),
				 1, keep_ptr, c++, *count, 1, data, &end,
				 __LINE__)==NULL)
			return -EFAULT;
		break;
	case DRM_IOCTL_MODE_GETPLANE:
		mgp = (struct drm_mode_get_plane *)data;
		end = data + sizeof(*mgp);
		to_keep(mgp->count_format_types, keep_ptr, c++, *count);
		if (copy_ptr(&mgp->format_type_ptr,
				 mgp->count_format_types * sizeof(int),
				 1, keep_ptr, c++, *count, 1, data, &end,
				 __LINE__)==NULL)
			return -EFAULT;
		break;
	case DRM_IOCTL_MODE_OBJ_GETPROPERTIES:
	case DRM_IOCTL_MODE_OBJ_GETPROPERTIES32:
		opr = (struct drm_mode_obj_get_properties *)data;
		end = data + sizeof(*opr);
		to_keep(opr->count_props, keep_ptr, c++, *count);
		if (copy_ptr(&opr->props_ptr,
				 opr->count_props * sizeof(int),
				 1, keep_ptr, c++, *count, 1, data, &end,
				 __LINE__)==NULL)
			ERROR(-EFAULT);
		if (copy_ptr(&opr->prop_values_ptr,
				 opr->count_props * sizeof(uint64_t),
				 1, keep_ptr, c++, *count, 1, data, &end,
				 __LINE__)==NULL)
			ERROR(-EFAULT);
		break;
	case DRM_IOCTL_I915_GETPARAM:
		g = (struct drm_i915_getparam *)data;
		end = data + sizeof(*g);
		if (copy_ptr((uint64_t *)&g->value, sizeof(int),
			1, keep_ptr, c++, *count, 1, data, &end,
			__LINE__)==NULL)
			ERROR(-EFAULT);
		break;
	case DRM_IOCTL_VERSION:
		v = (struct drm_version *)data;
		end = data + sizeof(*v);
		to_keep(v->name_len, keep_ptr, c++, *count);
		to_keep(v->date_len, keep_ptr, c++, *count);
		to_keep(v->desc_len, keep_ptr, c++, *count);
		if (copy_ptr((uint64_t *)&v->name, v->name_len,
			1, keep_ptr, c++, *count, 1, data, &end,
			__LINE__)==NULL)
			ERROR(-EFAULT);
		if (copy_ptr((uint64_t *)&v->date, v->date_len,
			1, keep_ptr, c++, *count, 1, data, &end,
			__LINE__)==NULL)
			ERROR(-EFAULT);
		if (copy_ptr((uint64_t *)&v->desc, v->desc_len,
			1, keep_ptr, c++, *count, 1, data, &end,
			__LINE__)==NULL)
			ERROR(-EFAULT);
		break;
	}
	*count = c;
	return 0;
}

static int setup_fd(int *host_fd, const char* name,
		    const struct file_operations* fops)
{
	struct file *file;
	int ret;
	int flags = O_RDWR | O_CLOEXEC;

	file = anon_inode_getfile(name, fops, host_fd, flags);
	//FIXME host fd leaked at host
	if (IS_ERR(file))
		ERROR(PTR_ERR(file));
	if (fops->llseek) {
		file->f_mode |= FMODE_LSEEK;
	}
	ret = quick_forwarder_open(file);
	if (ret)
		goto error;

	ret = get_unused_fd_flags(flags);
	if (ret < 0)
		goto error;

	fd_install(ret, file);
	//pr_warn("setup %s fd host %d guest %d\n", name, *host_fd, ret);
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

static int deep_copy(struct file *filp, unsigned int cmd, char *buf,
		     int guest_fd, struct file *hold_fp, uint64_t keep[],
		     uint32_t c, int *fd)
{
	char *ptr;
	struct drm_version *v;
	struct drm_i915_getparam *g;
	struct drm_i915_gem_execbuffer2 *eb;
	struct drm_i915_gem_exec_object2 *eo;
	struct drm_i915_gem_mmap *mp;
	struct drm_prime_handle *h;
	struct drm_mode_get_plane_res* pr;
	struct drm_mode_get_plane* mgp;
	struct drm_mode_obj_get_properties* opr;
	struct drm_mode_get_property* gp;
	struct sync_merge_data* md;
	struct sync_file_info* fi;
	struct sw_sync_create_fence_data* ss;
	int i, hostfd;
	int zc;

	if(hold_fp)fput(hold_fp);

	switch (cmd) {
	case SW_SYNC_IOC_CREATE_FENCE:
		ss = (struct sw_sync_create_fence_data *) buf;
		if (setup_fd(&ss->fence, "host sw fence", &sync_fops))
			ERROR(-ENOMEM);
		return 0;
	case SYNC_IOC_FILE_INFO:
		fi = (struct sync_file_info*) buf;
		ptr = buf + sizeof(*fi);
		if (fi->num_fences && fi->sync_fence_info) {
			if (c!=1) {
				pr_warn("c is:%d\n", c);
				BUG();
			}
			if(copy_to_user((void __user *)keep[0], fi+1,
					fi->num_fences * sizeof(struct sync_fence_info)))
				return -EFAULT;
			fi->sync_fence_info = keep[0];
		}
		return 0;
	case SYNC_IOC_MERGE:
		md = (struct sync_merge_data*) buf;
		md->fd2 = guest_fd;
		if (setup_fd(&md->fence, "host merge sync", &sync_fops))
			ERROR(-ENOMEM);
		return 0;
	case DRM_IOCTL_MODE_GETPLANE:
		mgp = (struct drm_mode_get_plane *)buf;
		if (c!=2)bug("unexpected %d\n", c);
		if (keep[0] && keep[1] &&
		    copy_to_user ((void __user *)keep[1],
				  get_guest_addr(mgp->format_type_ptr),
				  min_t(uint32_t, keep[0], mgp->count_format_types) * sizeof(int)))
			return -EFAULT;
		mgp->format_type_ptr = keep[1];
		return 0;
	case DRM_IOCTL_MODE_GETPLANERESOURCES:
	case DRM_IOCTL_MODE_GETPLANERESOURCES32:
		pr = (struct drm_mode_get_plane_res *)buf;
		if (c!=2)bug("unexpected %d\n", c);
		if (keep[0] && keep[1] &&
		    copy_to_user ((void __user *)keep[1],
				  get_guest_addr(pr->plane_id_ptr),
				  min_t(uint32_t, keep[0], pr->count_planes) * sizeof(int)))
			return -EFAULT;
		pr->plane_id_ptr = keep[1];
		return 0;
	case DRM_IOCTL_MODE_OBJ_GETPROPERTIES:
	case DRM_IOCTL_MODE_OBJ_GETPROPERTIES32:
		opr = (struct drm_mode_obj_get_properties *)buf;
		if (c!=3)bug("unexpected %d\n", c);
		if (keep[0]  &&
		    (copy_to_user((void __user *)keep[1],
				   get_guest_addr(opr->props_ptr),
				   min_t(uint32_t, keep[0], opr->count_props) * sizeof(int)) ||
		     copy_to_user((void __user *)keep[2],
				  get_guest_addr(opr->prop_values_ptr),
				  min_t(uint32_t, keep[0], opr->count_props) *
				  sizeof(uint64_t))))
			ERROR(-EFAULT);
		opr->props_ptr = keep[1];
		opr->prop_values_ptr = keep[2];
		return 0;
	case DRM_IOCTL_MODE_GETPROPERTY:
		gp = (struct drm_mode_get_property *)buf;
		if (c!=4)bug("not expected c %d\n", c);
		if (keep[0] && keep[2] &&
		    copy_to_user((void __user *)keep[2],
				  get_guest_addr(gp->values_ptr),
				  min_t(uint32_t, keep[0], gp->count_values) * sizeof(uint64_t)))
			return -EFAULT;
		gp->values_ptr = keep[2];
		if (keep[1] && keep[3] &&
		    copy_to_user((void __user *)keep[3],
				  get_guest_addr(gp->enum_blob_ptr),
		                  min_t(uint32_t, keep[1], gp->count_enum_blobs) *
				  sizeof(struct drm_mode_property_enum)))
			return -EFAULT;
		gp->enum_blob_ptr = keep[3];
		return 0;
	case DRM_IOCTL_VERSION:
		v = (struct drm_version *)buf;
		if (c!=6)bug("not expected c %d\n", c);
		if (keep[0] && copy_to_user((void __user *)keep[3],
					    get_guest_addr((uint64_t)v->name),
					    min_t(uint32_t, keep[0], v->name_len)))
			return -EFAULT;
		if (keep[1] && copy_to_user((void __user *)keep[4],
					    get_guest_addr((uint64_t)v->date),
					    min_t(uint32_t, keep[1], v->date_len)))
			return -EFAULT;
		if (keep[2] && copy_to_user((void __user *)keep[5],
					    get_guest_addr((uint64_t)v->desc),
					    min_t(uint32_t, keep[2], v->desc_len)))
			return -EFAULT;
		v->name = (char *)keep[3];
		v->date = (char *)keep[4];
		v->desc = (char *)keep[5];
		return 0;
	case DRM_IOCTL_I915_GETPARAM:
		g = (struct drm_i915_getparam *)buf;
		if (c!=1)bug("unexpected %d\n", c);
		if (copy_to_user ((void __user *)keep[0],
				  get_guest_addr((uint64_t)g->value),
				  sizeof(int)))
			ERROR(-EFAULT);
		g->value = (int *)keep[0];
		return 0;
	case DRM_IOCTL_I915_GEM_EXECBUFFER2:
	case DRM_IOCTL_I915_GEM_EXECBUFFER2_WR:
		eb = (struct drm_i915_gem_execbuffer2 *)buf;
		if (eb->flags & I915_EXEC_FENCE_IN) {
			eb->rsvd2 = ((u64)upper_32_bits(eb->rsvd2) << 32)
				| guest_fd;
		}
		if (eb->flags & I915_EXEC_FENCE_OUT) {
			hostfd = upper_32_bits(eb->rsvd2);
			if (setup_fd(&hostfd, "host out sync", &sync_fops))
				ERROR(-ENOMEM);
			eb->rsvd2 &= GENMASK_ULL(0, 31);
			eb->rsvd2 |= (u64)hostfd << 32;
		}
		ptr = buf + sizeof(*eb);
		if (!eb->buffers_ptr || !eb->buffer_count)
			return 0;
		eo = get_guest_addr(eb->buffers_ptr);
		if (c != eb->buffer_count + 1) {
			pr_warn("wrong buffer count: %d %d\n",
				c, eb->buffer_count);
			BUG();
		}
		eb->buffers_ptr = keep[0] & S64_MAX;
		zc = keep[0] & S64_MIN;
		for (i = 0; i < eb->buffer_count; ++i, ++eo) {
			if (zc) {
			    if (eo->relocation_count)
			        eo->relocs_ptr = keep[i + 1] & S64_MAX;
			} else {
			    if (eo->offset != keep[i +1]) {
				if(put_user(eo->offset, (u64 __user
							 *)(eb->buffers_ptr
					    + i * sizeof(*eo)
					    + offsetof(struct
						       drm_i915_gem_exec_object2
						       , offset))))
				   ERROR(-EFAULT);
			}
			}
		}
		return 0;
	case DRM_IOCTL_I915_GEM_MMAP:
		mp = (struct drm_i915_gem_mmap *)buf;
		ptr = mmap_phy_addr(mp->addr_ptr, mp->size, filp);
		if (IS_ERR(ptr))
			ERROR(PTR_ERR(ptr));
		mp->addr_ptr = (uint64_t) ptr;
		return 0;
	case DRM_IOCTL_PRIME_FD_TO_HANDLE:
		h = (struct drm_prime_handle *)buf;
		h->fd = guest_fd;
		return 0;
	case DRM_IOCTL_PRIME_HANDLE_TO_FD:
		h = (struct drm_prime_handle *)buf;
		*fd = h->fd;
		h->fd = -1;
		return 0;
	}
	return 0;
}

union addr64 {
	struct {
		unsigned int low;
		unsigned int high;
	};
	uint64_t addr;
};

static long wl_ioctl(struct file *filp, unsigned int cmd,
		     unsigned long arg)
{
	struct virtwl_ioctl_new wl, *tmp;
	unsigned int pc = 0;
	int ret;
	const struct file_operations *fop;
	const char* name;
	union addr64 addr;

	if (cmd != VIRTWL_IOCTL_NEW) {
		pr_warn("unsupported ioctl %d\n", cmd);
		return -ENOTTY;
	}
	if (copy_from_user(&wl, (void __user *)arg, sizeof(wl)))
		return -EFAULT;
	if (wl.flags) {
		pr_warn("unsupported flags %d\n", wl.flags);
		return -EINVAL;
	}

	switch (wl.type) {
	case VIRTWL_IOCTL_NEW_CTX:
		fop = &wayland_fops;
		name = "host wayland";
		wl.fd = host_cmd(WL_CMD_NEW_WL_FD, 0, 0, 0, 0);
		break;
	case VIRTWL_IOCTL_NEW_ALLOC:
		fop = &mem_fd_fops;
		name = "host mem";
		pc = PAGE_ALIGN(wl.size) >> PAGE_SHIFT;
		wl.fd = host_cmd(WL_CMD_NEW_MEM_FD, pc, 0, 0, 0);
		break;
	case VIRTWL_IOCTL_NEW_DMABUF:
		fop = &forwarder_fops;
		name = "host dmabuf";
		tmp = kmalloc(sizeof(*tmp), GFP_KERNEL);
		if (tmp == NULL)
			return -ENOMEM;
		memcpy(&tmp->dmabuf, &wl.dmabuf, sizeof(wl.dmabuf));
		addr.addr = get_host_addr(tmp);
		wl.fd = host_cmd(WL_CMD_NEW_DMABUF, addr.low, addr.high, 0, 0);
		memcpy(&wl.dmabuf, &tmp->dmabuf, sizeof(wl.dmabuf));
		kfree(tmp);
		break;
	default:
		bug("unsupported type %d\n", wl.type);
	}
	if (wl.fd < 0)
		return wl.fd;

	ret = setup_fd(&wl.fd, name, fop);
	if (ret < 0)
		return ret;

	if (copy_to_user((void __user *)arg, &wl, sizeof(wl)))
		return -EFAULT;
	return 0;
}

void init_vsock_pool(struct vsock_pool* pool, unsigned int magic)
{
	int i;
	mutex_init(&pool->lock);
	sema_init(&pool->free, 0);
	for (i = 0; i < POOL_SIZE; ++i) {
		if(connect_vsock(&pool->socks[i]))
			bug("can't connect to host");
		if (vsock_send(pool->socks[i], &magic, sizeof(magic))
		    != sizeof(magic))
			bug("can't send out magic");
		up(&pool->free);
	}
}

static struct socket* get_vsock(struct vsock_pool* pool)
{
	int i;
	if(down_interruptible(&pool->free))
		return NULL;
	mutex_lock(&pool->lock);
	i = find_next_zero_bit(pool->map, POOL_SIZE, 0);
	if ( i >= POOL_SIZE) bug("why we can't get one");
	set_bit(i, pool->map);
	mutex_unlock(&pool->lock);
	return pool->socks[i];
}

static void put_vsock(struct vsock_pool* pool, struct socket* sock)
{
	int i;
	int ret;
	for (i = 0; i < POOL_SIZE; ++i) {
		if (sock != pool->socks[i])
			continue;
		mutex_lock(&pool->lock);
		ret = __test_and_clear_bit(i, pool->map);
		mutex_unlock(&pool->lock);
		if (ret == 0)bug("double free\n");
		up(&pool->free);
		return;
	}
	bug("it's not a vsock %p\n", sock);
}

static long stream_pwrite(struct forward* fwd, struct drm_i915_gem_pwrite* pw)
{
	struct socket* vsock;
	struct pwrite_stream stream;
	struct msghdr msg;
	struct iovec iov;
	int ret;
	unsigned long done = 0;
	char c;

	ret = import_single_range(WRITE, (void __user *)pw->data_ptr, pw->size, &iov, &msg.msg_iter);
	if (unlikely(ret)) {
		bug("can't import range %d\n", ret);
		return ret;
	}
	stream.magic = STREAM_MAGIC;
	stream.fd = fwd->host_fd;
	stream.handle = pw->handle;
	stream.offset = pw->offset;
	stream.size = pw->size;
	vsock = get_vsock(&stream_pool);
	if (vsock == NULL)
		return -EINTR;
	ret = vsock_send(vsock, &stream, sizeof(stream));
	if (ret != sizeof(stream)) {
		put_vsock(&stream_pool, vsock);
		ERROR(-EIO);
	}
	msg.msg_name = NULL;
	msg.msg_control = NULL;
	msg.msg_controllen = 0;
	msg.msg_namelen = 0;
	msg.msg_flags = 0;
	for(;;) {
		ret = sock_sendmsg(vsock, &msg);
		if (ret <= 0)
			bug("Want to write %lld, got %d\n", pw->size, ret);
		done += ret;
		if (done == pw->size)
			break;
		iov.iov_base = (void __user *)(pw->data_ptr + done);
		iov.iov_len = pw->size - done;
		msg.msg_iter.count = iov.iov_len;
		msleep(1);
	}
	ret = vsock_recv(vsock, &c, 1);
	if (ret != 1)
		bug("can't get reply");
	put_vsock(&stream_pool, vsock);
	return 0;
}

static long ipc_pwrite(int host_fd, uint32_t handle,
		       uint64_t size, uint64_t offset, struct sg_table* sg) {
	int i;
	long ret;
	struct scatterlist *sgl;
	struct drm_i915_gem_pwrite* pw = (struct drm_i915_gem_pwrite *)ipc + 1;
	unsigned long host_arg = get_host_addr(pw);
	if (sg->nents > IPC_PAGE_SIZE/sizeof(*pw) - 1) {
		pr_warn("too much entries %d %lld", sg->nents, size);
		return -ENOMEM;
	}
	mutex_lock(&ipc_mutex);
	pw->pad = sg->nents;
	for_each_sg(sg->sgl, sgl, sg->nents, i) {
		pw->handle = handle;
		pw->offset = offset;
		pw->size = sgl->length;
		pw->data_ptr = phy_host_addr(sg_phys(sgl));
		offset += sgl->length;
		pw++;
	}
	ret = host_cmd(DRM_IOCTL_I915_GEM_PWRITE, host_fd, 0, 0, host_arg);
	mutex_unlock(&ipc_mutex);
	return ret;
}

static int host_recvmsg(int host_fd, int fds[], unsigned int fdc,
		        unsigned long usr_ptr, unsigned int size)
{
	unsigned int fd_size = sizeof(int) * fdc;
	struct cmsghdr* hdr = (struct cmsghdr *)ipc->data;
	size_t total;
	int ret;

	total = sizeof(*hdr) + fd_size + size;
	if (total > MAX_IPC_DATA_SIZE)
		return -ENOMEM;
	mutex_lock(&ipc_mutex);
	ret = host_cmd(WL_CMD_RECVMSG, host_fd, fdc, size, 0);
	if ( ret < 0) {
		mutex_unlock(&ipc_mutex);
		return ret;
	}
	memcpy(fds, ipc->data + sizeof(*hdr), fdc * sizeof(int));
	if (copy_to_user((void __user *)usr_ptr,
			 ipc->data + sizeof(*hdr) + fdc * sizeof(int),
			 ret)) {
		mutex_unlock(&ipc_mutex);
		return -EFAULT;
	}
	mutex_unlock(&ipc_mutex);
	return ret;
}

static int host_sendmsg(int host_fd, int fds[], unsigned int fdc,
		       unsigned long usr_ptr, unsigned int size)
{
	unsigned int fd_size = sizeof(int) * fdc;
	struct cmsghdr* hdr = (struct cmsghdr *)ipc->data;
	size_t total;
	char* data = ipc->data;
	int ret;

	if (fd_size)
		total = sizeof(*hdr) + fd_size + size;
	else
		total = size;
	if (total > MAX_IPC_DATA_SIZE)
		ERROR(-ENOMEM);
	mutex_lock(&ipc_mutex);
	if (fd_size) {
		hdr->cmsg_len = CMSG_LEN(fd_size);
		hdr->cmsg_level = SOL_SOCKET;
		hdr->cmsg_type =  SCM_RIGHTS;
		data += sizeof(*hdr);
		memcpy(data, fds, fd_size);
		data += fd_size;
	}
	if (copy_from_user(data, (void __user *)usr_ptr, size)) {
		mutex_unlock(&ipc_mutex);
		return -EFAULT;
	}
	ret = host_cmd(WL_CMD_SENDMSG, host_fd, fdc, size, 0);
	mutex_unlock(&ipc_mutex);
	return ret;
}

static int wayland_sendmsg(struct file *filp, unsigned long arg)
{
	struct virtwl_ioctl_txn txn;
	struct forward *fwd = (struct forward *)filp->private_data;
	int i, ret, fdc = ARRAY_SIZE(txn.fds);
	struct file *hold_fp[ARRAY_SIZE(txn.fds)];

	if (copy_from_user(&txn, (void __user *)arg, sizeof(txn)))
		ERROR(-EFAULT);
	if (txn.len == 0)
		ERROR(-EINVAL);
	// Relax, we have another check later.
	if (txn.len > MAX_IPC_DATA_SIZE)
		ERROR(-ENOMEM);
	for (i = 0; i <  fdc; ++i) {
		if(txn.fds[i] < 0) {
			fdc = i;
			break;
		}
		ret = get_host_fd(txn.fds[i], NULL, &hold_fp[i], __LINE__);
		if (ret < 0) {
			bug("why this ");
			fdc = i;
			goto out;
		}
		txn.fds[i] = ret;
	}
	ret = host_sendmsg(fwd->host_fd, txn.fds, fdc,
			   arg + sizeof(txn), txn.len);
out:
	for (i = 0; i < fdc; ++i) {
		fput(hold_fp[i]);
	}
	if (ret < 0)
		ERROR(ret);
	if (ret != txn.len)
		ERROR(-EIO);
	return 0;
}

static int wayland_recvmsg(struct file* filp, unsigned long arg)
{
	struct virtwl_ioctl_txn txn;
	struct forward *fwd = (struct forward *)filp->private_data;
	int i, ret;
	size_t size;
	struct wait_poll wp;
	unsigned int last_fd = 0;
	DEFINE_WAIT(wait);

	if (copy_from_user(&txn, (void __user *)arg, sizeof(txn))) {
		ERROR(-EFAULT);
	}
	if (txn.len == 0)
		return 0;
	if (!access_ok(VERIFY_WRITE, arg + sizeof(txn), txn.len))
		ERROR(-EFAULT);
	size = MAX_IPC_DATA_SIZE - sizeof(struct cmsghdr) - sizeof(txn.fds);
	if (size > txn.len)
		size = txn.len;

	fwd->signaled = 0;
	// FIXME, direct copy?
	while((ret = host_recvmsg(fwd->host_fd, txn.fds, ARRAY_SIZE(txn.fds),
				  arg + sizeof(txn), size)) == -EAGAIN) {
		// FIXME
		return -EAGAIN;
		if (!atomic_cmpxchg(&fwd->in_wait, 0, 1)) {
			get_file(filp);
			wp.data = filp;
			wp.fd = fwd->host_fd;
			ret = vsock_send(event_sock, &wp, sizeof(wp));
			if (ret != sizeof(wp))
				BUG();
		}
		prepare_to_wait(&fwd->wq, &wait, TASK_INTERRUPTIBLE);
		schedule();
		finish_wait(&fwd->wq, &wait);
	}
	if (ret < 0)
		ERROR(ret);
	txn.len = ret;
	for (i = 0; i < ARRAY_SIZE(txn.fds); ++i) {
		if (txn.fds[i] < 0) {
			last_fd = i;
			break;
		}
		// FIXME LEAK
		if (setup_fd(&txn.fds[i], "host wayland", &mem_fd_fops)) {
			BUG();
			return -ENOMEM;
		}
	}
	for(i = last_fd + 1; i < ARRAY_SIZE(txn.fds); ++i) {
		txn.fds[i] = -1;
	}
	if (copy_to_user((void __user *)arg, &txn, sizeof(txn))) {
		BUG();
		return -EFAULT;
	}
	return 0;
}

static long wayland_ioctl(struct file *filp, unsigned int cmd,
			    unsigned long arg)
{
	switch (cmd) {
	case VIRTWL_IOCTL_RECV:
		return wayland_recvmsg(filp, arg);
	case VIRTWL_IOCTL_SEND:
		return wayland_sendmsg(filp, arg);
	default:
		BUG();
		return -ENOTTY;
	}
}

static long less_copy_pwrite(struct drm_i915_gem_pwrite* pw, int host_fd)
{
	long pc, page_nr;
	int i;
	struct page **pages;
	struct sg_table sg = {};
	long ret = -ENOMEM;
	uint64_t user_ptr = ALIGN_DOWN(pw->data_ptr, PAGE_SIZE);
	uint64_t end_ptr = PAGE_ALIGN(pw->data_ptr + pw->size);
	uint64_t size = end_ptr - user_ptr;
	uint64_t offset = pw->data_ptr - user_ptr;

	pc = size >> PAGE_SHIFT;

	pages = kmalloc(sizeof(struct page *) * pc, GFP_KERNEL);
	if (pages == NULL)
		return -ENOMEM;

	down_read(&current->mm->mmap_sem);
	page_nr = get_user_pages(user_ptr, pc, 0, pages, NULL);
	up_read(&current->mm->mmap_sem);
	if (page_nr != pc) {
		pr_warn("can't pin all pages %ld %ld\n", page_nr, pc);
		goto out;
	}
	ret = sg_alloc_table_from_pages(&sg, pages, pc, offset,
					pw->size, GFP_KERNEL);
	if (ret) {
		pr_warn("can't get sg table");
		goto out;
	}
	ret = ipc_pwrite(host_fd, pw->handle, pw->size, pw->offset, &sg);
out:
	sg_free_table(&sg);
	for (i = 0; i < page_nr; ++i)
		put_page(pages[i]);
	kfree(pages);
	return ret;
}

typedef struct drm_version_32 {
	int version_major;	  /* Major version */
	int version_minor;	  /* Minor version */
	int version_patchlevel;	   /* Patch level */
	u32 name_len;		  /* Length of name buffer */
	u32 name;		  /* Name of driver */
	u32 date_len;		  /* Length of date buffer */
	u32 date;		  /* User-space buffer to hold date */
	u32 desc_len;		  /* Length of desc buffer */
	u32 desc;		  /* User-space buffer to hold desc */
} drm_version32_t;

typedef struct drm_i915_getparam_32 {
	__s32 param;
	u32 value;   /* User-space pointr to hold int */
} drm_i915_getparam32_t;

#define COMPAT_DRM_IOCTL_VERSION DRM_IOWR(0x00, drm_version32_t)
#define COMPAT_DRM_IOCTL_I915_GETPARAM DRM_IOWR(DRM_COMMAND_BASE + DRM_I915_GETPARAM, drm_i915_getparam32_t)

static unsigned int translate_from32(unsigned int cmd, char* data)
{
	struct drm_version dv;
	struct drm_i915_getparam  gv;
	drm_version32_t* dv32;
	drm_i915_getparam32_t* gv32;
	switch (cmd) {
	case COMPAT_DRM_IOCTL_VERSION:
		dv32 = (drm_version32_t *)data;
		cmd = DRM_IOCTL_VERSION;
		dv.name_len = dv32->name_len;
		dv.name = compat_ptr(dv32->name);
		dv.date_len = dv32->date_len;
		dv.date = compat_ptr(dv32->date);
		dv.desc_len = dv32->desc_len;
		dv.desc = compat_ptr(dv32->desc);
		memcpy(data, &dv, sizeof(dv));
		break;
	case COMPAT_DRM_IOCTL_I915_GETPARAM:
		gv32 = (drm_i915_getparam32_t *)data;
		cmd = DRM_IOCTL_I915_GETPARAM;
		gv.param = gv32->param;
		gv.value = compat_ptr(gv32->value);
		memcpy(data, &gv, sizeof(gv));
		break;
	default:
		break;
	}
	return cmd;
}

void translate_to32(unsigned int cmd, char *data)
{
	struct drm_version* dv;
	struct drm_i915_getparam*  gv;
	drm_version32_t dv32;
	drm_i915_getparam32_t gv32;
	switch (cmd) {
	case COMPAT_DRM_IOCTL_VERSION:
		dv = (struct drm_version *)data;
		dv32.version_major = dv->version_major;
		dv32.version_minor = dv->version_minor;
		dv32.version_patchlevel = dv->version_patchlevel;
		dv32.name_len = dv->name_len;
		dv32.name = ptr_to_compat(dv->name);
		dv32.date_len = dv->date_len;
		dv32.date = ptr_to_compat(dv->date);
		dv32.desc_len = dv->desc_len;
		dv32.desc = ptr_to_compat(dv->desc);
		memcpy(data, &dv32, sizeof(dv32));
		break;
	case COMPAT_DRM_IOCTL_I915_GETPARAM:
		gv = (drm_i915_getparam_t *)data;
		gv32.param = gv->param;
		gv32.value = ptr_to_compat(gv->value);
		memcpy(data, &gv32, sizeof(gv32));
		break;
	default:
		break;
	}
	return;
}

static long do_fast_ioctl(struct file* filp, unsigned int cmd, unsigned long arg, int *fd)
{
	struct forward* fwd = (struct forward *)filp->private_data;
	long ret = -EFAULT;
	size_t s = _IOC_SIZE(cmd);
	int guest_fd = -1;
	struct file* hold_fp = NULL;
	uint64_t keep[224];
	uint32_t count = ARRAY_SIZE(keep);
	struct drm_i915_gem_pwrite pw;
	unsigned int orig_cmd = cmd;

	if (cmd == DRM_IOCTL_I915_GEM_MADVISE)
		return 0;

	if (cmd == DRM_IOCTL_I915_GEM_PWRITE) {
		if (copy_from_user(&pw, (void __user *)arg, s))
			return -EFAULT;
		if (pw.size > stream_bar || (ret = less_copy_pwrite(&pw, fwd->host_fd))
			== -ENOMEM)
			return stream_pwrite(fwd, &pw);
		else
			return ret;
	}

	switch(cmd) {
	case COMPAT_DRM_IOCTL_VERSION:
	case COMPAT_DRM_IOCTL_I915_GETPARAM:
	case DRM_IOCTL_GEM_CLOSE:
	case DRM_IOCTL_GET_CAP:
	case DRM_IOCTL_I915_GEM_BUSY:
	case DRM_IOCTL_I915_GEM_CONTEXT_CREATE:
	case DRM_IOCTL_I915_GEM_CONTEXT_DESTROY:
	case DRM_IOCTL_I915_GEM_CONTEXT_GETPARAM:
	case DRM_IOCTL_I915_GEM_CONTEXT_SETPARAM:
	case DRM_IOCTL_I915_GEM_CREATE:
	case DRM_IOCTL_I915_GEM_GET_TILING:
	case DRM_IOCTL_I915_GEM_GET_APERTURE:
	case DRM_IOCTL_I915_GEM_MADVISE:
	case DRM_IOCTL_I915_GEM_MMAP:
	case DRM_IOCTL_I915_GEM_MMAP_GTT:
	case DRM_IOCTL_I915_GEM_WAIT:
	case DRM_IOCTL_I915_GEM_EXECBUFFER2:
	case DRM_IOCTL_I915_GEM_EXECBUFFER2_WR:
	case DRM_IOCTL_I915_GEM_SW_FINISH:
	case DRM_IOCTL_I915_GEM_SET_DOMAIN:
	case DRM_IOCTL_I915_GEM_SET_TILING:
	case DRM_IOCTL_I915_GEM_THROTTLE:
	case DRM_IOCTL_I915_REG_READ:
	case DRM_IOCTL_I915_GETPARAM:
	case DRM_IOCTL_I915_GET_RESET_STATS:
	case DRM_IOCTL_MODE_GETPROPERTY:
	case DRM_IOCTL_MODE_GETPLANE:
	case DRM_IOCTL_MODE_GETPLANERESOURCES:
	case DRM_IOCTL_MODE_GETPLANERESOURCES32:
	case DRM_IOCTL_MODE_OBJ_GETPROPERTIES:
	case DRM_IOCTL_MODE_OBJ_GETPROPERTIES32:
	case DRM_IOCTL_SET_CLIENT_CAP:
	case DRM_IOCTL_VERSION:
	case SYNC_IOC_FILE_INFO:
	case SYNC_IOC_MERGE:
	case SW_SYNC_IOC_CREATE_FENCE:
	case SW_SYNC_IOC_INC:
	case DRM_IOCTL_PRIME_FD_TO_HANDLE:
	case DRM_IOCTL_PRIME_HANDLE_TO_FD:
		break;
	default:
		return -ENOSYS;
	}
	if (s > MAX_IPC_DATA_SIZE) {
		bug("too big ioctl\n");
	}
	mutex_lock(&ipc_mutex);
	if (cmd & IOC_IN) {
		if (copy_from_user(ipc->data, (void __user *)arg, s))
			goto out;
		cmd = translate_from32(cmd, ipc->data);
		if (pre_deep_copy(cmd, ipc->data, &guest_fd, &hold_fp, keep, &count))
			goto out;
	}
	ret = host_cmd(cmd, fwd->host_fd, 0, 0,  get_host_addr(ipc->data));
	if (ret == 0) {
		if (deep_copy(filp, cmd, ipc->data, guest_fd, hold_fp,
				  keep, count, fd)) {
		   ret = -EFAULT;
		   goto out;
		}
		translate_to32(orig_cmd, ipc->data);
		if ((cmd & IOC_OUT) && copy_to_user((void __user *)arg, (void *)&ipc->data, s))
			ret = -EFAULT;
	}
out:
	mutex_unlock(&ipc_mutex);
	return ret;
}

static long do_ioctl(struct file *filp, unsigned int cmd, unsigned long arg,
		     int line)
{
	int fd = -1;
	int ret;

	ret = do_fast_ioctl(filp, cmd, arg, &fd);

	if (ret == 0 && cmd == DRM_IOCTL_PRIME_HANDLE_TO_FD) {
		if (fd < 0)bug("not expected: %d\n", fd);
		if (setup_fd(&fd, "forwarder", &forwarder_fops))
			ERROR(-ENOMEM);
		if(put_user(fd, (int __user *)(
					       arg +
					       offsetof(struct drm_prime_handle,
							fd))))
			ERROR(-EFAULT);
	}
	if (ret == -ENOSYS)bug("Not supported ioctl %x line:%d\n", cmd, line);
	return ret;
}

static long virt_wl_dmabuf_sync(struct file *filp, unsigned long arg)
{
	struct virtwl_ioctl_dmabuf_sync sync;
	struct forward* fwd = (struct forward *)filp->private_data;
	int ret;

	if(copy_from_user(&sync, (void __user *)arg, sizeof(sync)))
		return -EFAULT;

	if (sync.flags & ~DMA_BUF_SYNC_VALID_FLAGS_MASK)
		return -EINVAL;

	mutex_lock(&ipc_mutex);
	memcpy(ipc->data, &sync, sizeof(sync));
	*(int *)(ipc->data + 4) = 0;
	ret = host_cmd(DMA_BUF_IOCTL_SYNC, fwd->host_fd, 0, 0,  get_host_addr(ipc->data));
	mutex_unlock(&ipc_mutex);
	return ret;
}

static long forwarder_ioctl(struct file *filp, unsigned int cmd,
		     unsigned long arg) {
	if (cmd == VIRTWL_IOCTL_DMABUF_SYNC)
		return virt_wl_dmabuf_sync(filp, arg);
	if ((cmd & ~IOCSIZE_MASK) ==
	    (DRM_IOCTL_VIRTGPU_RESOURCE_INFO & ~IOCSIZE_MASK))
		return -ENOTTY;
	return do_ioctl(filp, cmd, arg, __LINE__);
}

static long sync_ioctl(struct file *filp, unsigned int cmd,
		       unsigned long arg) {
	if (cmd == SYNC_IOC_LEGACY_MERGE ||
	    cmd == SYNC_IOC_LEGACY_FENCE_INFO)
		return -ENOTTY;
        return do_ioctl(filp, cmd, arg, __LINE__);
}

static long sw_sync_ioctl(struct file *filp, unsigned int cmd,
		          unsigned long arg) {
        return do_ioctl(filp, cmd, arg, __LINE__);
}

//FIXME  host need to verify address/size etc.
void host_mmap_open(struct vm_area_struct *vma)
{
	struct host_mmap* m = vma->vm_private_data;
	m->count++;
	return;
}

//FIXME  host need to verify address/size etc.
void host_mmap_close(struct vm_area_struct *vma)
{
	struct host_mmap* m = vma->vm_private_data;
	int ret;

	m->count--;
	if (m->count) {
		return;
	}
	ret = host_cmd(WL_CMD_MUNMAP, m->pn_off, m->pn_count, 0, 0);
	if (ret) {
		bug("munmap host failed %d\n", ret);
	}
	kfree(m);
	vma->vm_private_data = NULL;
	return;
}

static const struct vm_operations_struct dummy_vm_ops;

static const struct vm_operations_struct vm_ops = {
	.open = host_mmap_open,
	.close = host_mmap_close,
};

static int null_vm_ops(const struct vm_operations_struct* vm_ops)
{
	return !vm_ops || !memcmp(vm_ops, &dummy_vm_ops, sizeof(*vm_ops));
}

static int quick_mmap(struct file *filp, struct vm_area_struct *vma)
{
	int ret;
	unsigned long size = vma->vm_end - vma->vm_start;
	struct host_mmap* m;

	if (size > UINT_MAX) {
		// FIXME, release host mmap?
		pr_warn("Too big map request %ld\n", size);
		return -ENOMEM;
	}
	ret = io_remap_pfn_range(vma, vma->vm_start, vma->vm_pgoff,
				 size, vma->vm_page_prot);
	//FIXME hook for vm_ops.close
	if(ret) {
		bug("quick mmap done %d\n", ret);
	} else {
		if (vma->vm_private_data || !null_vm_ops(vma->vm_ops)) {
			bug("We already have it %p %p\n", vma->vm_private_data,
			    vma->vm_ops);
			BUG();
		}
		m = kmalloc(sizeof(*m), GFP_KERNEL);
		m->pn_off = vma->vm_pgoff;
		m->pn_count = size >> PAGE_SHIFT;
		m->count = 1;
		vma->vm_private_data = m;
		vma->vm_ops = &vm_ops;
	}
	return ret;
}

static loff_t forwarder_lseek(struct file *filp, loff_t offset, int whence)
{
	struct forward *fwd = (struct forward *) filp->private_data;
	loff_t ret;
	if (offset) {
		bug("Who will call me with no zero off?");
		return -EINVAL;
	}
	ret = host_cmd(WL_CMD_LSEEK, fwd->host_fd, whence, 0, 0);
	return ret;
}

static int forwarder_mmap(struct file *filp, struct vm_area_struct *vma)
{
	struct forward *fwd = (struct forward *) filp->private_data;
	int pc;
	unsigned long size;
	struct host_mmap* m;
	int ret;
	long pfn;

	size = vma->vm_end - vma->vm_start;
	if (!PAGE_ALIGNED(size)){
		pr_warn("Not aligned: %ld\n", size);
		return -ENOMEM;
	}
	if (size > UINT_MAX || vma->vm_pgoff > UINT_MAX) {
		pr_warn("Too big mmap request: %ld %ld\n", size, vma->vm_pgoff);
		return -ENOMEM;
	}
	pc = size >> PAGE_SHIFT;

	pfn = host_cmd(WL_CMD_MMAP, fwd->host_fd, vma->vm_pgoff, pc, 0);
	if (pfn < 0) {
		bug("mmap from system failure %ld\n", pfn);
		ERROR(pfn);
	}
	ret = io_remap_pfn_range(vma, vma->vm_start, pfn,
				 size, vma->vm_page_prot);
	if(ret) {
		bug("forwarder mmap done %d\n", ret);
	} else {
		if (vma->vm_private_data || !null_vm_ops(vma->vm_ops)) {
			bug("We already have it %p %p\n", vma->vm_private_data,
			    vma->vm_ops);
			BUG();
		}
		m = kmalloc(sizeof(*m), GFP_KERNEL);
		m->pn_off = pfn;
		m->pn_count = pc;
		m->count = 1;
		vma->vm_private_data = m;
		vma->vm_ops = &vm_ops;
	}
	return ret;
}

static int forwarder_release(struct inode *inode, struct file *filp)
{
	struct forward* fwd = (struct forward *)filp->private_data;
	int ret;
	struct wait_poll wp;
	wp.data = NULL;
	wp.fd = fwd->host_fd;
	ret = vsock_send(event_sock, &wp, sizeof(wp));
	if (ret != sizeof(wp)) {
		BUG();
	}
	kfree(fwd);
	filp->private_data = NULL;
	return 0;
}

static int quick_release(struct inode *inode, struct file *filp)
{
	fput((struct file *)filp->private_data);
	filp->private_data = NULL;
	return 0;
}

#define DRM_NAME "drm"
#define DUMMY_NAME "dummy"
#define DEV_NAME "forwarder"

struct forwarder_dev {
	struct device *root;
	struct class *drm;
	struct class *dummy;
	struct device *render;
	struct device *sync;
	struct device *wl;
};

#define RENDER_NODE_NAME "renderD%d"

static int replace_devices(void)
{
	int ret;
	if (crostini)
		return 0;
	ret = ksys_chmod("/sys/kernel/debug/sync/sw_sync", 0);
	if (ret && ret != -ENOENT)
		return ret;
	ret = ksys_chown("/dev/sw_sync", 1000, 1000);
	if (ret)
		return ret;
	ret = ksys_chmod("/dev/fwl", 0666);
	if (ret)
		return ret;
	ksys_unlink("/dev/wl0");
	return ksys_link("/dev/fwl", "/dev/wl0");
}

static int wait_wake_thread(void * data)
{
	int ret, i;
	struct wait_poll w;
	struct file * filp = NULL;
	struct forward * fwd;
	unsigned long ipc_phy_addr;
	struct socket* sock;
	unsigned int magic;

	ipcq[0]  = kzalloc(IPC_PAGE_SIZE * (IPC_COUNT + 1), GFP_KERNEL);
	if (ipcq[0] == NULL) {
		pr_warn("can't allocate ipc ram");
		BUG();
	}

	for (i = 1; i <  IPC_COUNT; ++i)
		ipcq[i] =  ipcq[i - 1] + IPC_PAGE_SIZE;
	ipc = (struct ipc *)(ipcq[IPC_COUNT - 1]  + IPC_PAGE_SIZE);

	mutex_init(&ipc_mutex);
	mutex_init(&ipc_cmd_mutex);
	mutex_init(&stream_mutex);
	sema_init(&free_stream_socks, 0);
	ipc_phy_addr = virt_to_phys(ipc);

	ret = kvm_hypercall3(KVM_HC_FORWARDING, -1, 0, 0);
	hyper_ipc_working = (ret == -EBADF);

	if ((ret = connect_vsock(&sock))) {
		pr_warn("can't connect to host");
		BUG();
	}
	magic = EVENT_MAGIC;
	if (vsock_send(sock, &magic, sizeof(magic)) != sizeof(magic))
		bug("can't send out magic");

	init_vsock_pool(&stream_pool, STREAM_MAGIC);

	ret = vsock_send(sock, &ipc_phy_addr, sizeof(ipc_phy_addr));
	if (ret != sizeof(ipc_phy_addr)) {
		pr_warn("can't get ipc phy addr %d\n", ret);
		BUG();
	}
	ret = vsock_recv(sock, host_addr, sizeof(host_addr));
	if (ret != sizeof(host_addr)) {
		pr_warn("can't get back host_addr %d\n", ret);
		BUG();
	}

	ret = replace_devices();
	if (ret < 0) {
		pr_warn("can't replace devices\n");
		BUG();
	}

	event_sock = sock;
	for(;;) {
		ret = vsock_recv(event_sock, &w, sizeof(w));
		if (ret != sizeof(w)) {
			pr_warn("wait got %d\n", ret);
			BUG();
		}
		filp = w.data;
		fwd = (struct forward *)filp->private_data;
		fwd->signaled = 1;
		if (!atomic_cmpxchg(&fwd->in_wait, 1, 0))bug("why");
		wake_up(&fwd->wq);
		fput(filp);
	}
}

static char *render_node_name(struct device *dev, umode_t *mode)
{
	return kasprintf(GFP_KERNEL, "dri/%s", dev_name(dev));
}

static int pci_dummy_uevent(struct device *dev, struct kobj_uevent_env *env)
{
	return add_uevent_var(env, "PCI_SLOT_NAME=0000:00:00.0");
}

#define pci_config_attr(field, format_string)				   \
static ssize_t								   \
field##_show(struct device *dev, struct device_attribute *attr, char *buf) \
{									    \
	return sprintf(buf, format_string, field);			\
}									\
static DEVICE_ATTR_RO(field)

pci_config_attr(vendor, "0x%04x\n");
pci_config_attr(device, "0x%04x\n");
pci_config_attr(subsystem_vendor, "0x%04x\n");
pci_config_attr(subsystem_device, "0x%04x\n");
pci_config_attr(config, "%s");

static struct attribute *pci_dev_attrs[] = {
	&dev_attr_vendor.attr,
	&dev_attr_device.attr,
	&dev_attr_subsystem_vendor.attr,
	&dev_attr_subsystem_device.attr,
	&dev_attr_config.attr,
	NULL,
};

static const struct attribute_group pci_dev_group = {
	.attrs = pci_dev_attrs,
};

static const struct attribute_group *pci_dev_groups[] = {
	&pci_dev_group,
	NULL,
};

// Make libdrm happy to work around some checks for sysfs files.
static struct bus_type pci_dummy_bus = {
	.name = "pci_dummy",
	.uevent = pci_dummy_uevent,
	.dev_groups = pci_dev_groups,
};

static void init_config(void)
{
	unsigned short *c =(unsigned short *)config;
	*(c++) = vendor;
	*c = device;
}

static int __init forwarder_init(void)
{
	struct forwarder_dev *dev = NULL;
	int ret;
	unsigned int dev_num;

	if(!enable)
		return -ENODEV;

	init_config();

	dev = kzalloc(sizeof(*dev), GFP_KERNEL);
	if (!dev) {
		ret = -ENOMEM;
		goto err;
	}
	ret = bus_register(&pci_dummy_bus);
	if (ret)
		goto free_dev;
	dev->root = kzalloc(sizeof(*dev->root), GFP_KERNEL);
	if (!dev->root)
		goto unregister_bus;
	device_initialize(dev->root);
	dev->root->bus = &pci_dummy_bus;
	dev_set_name(dev->root, DEV_NAME);
	ret = device_add(dev->root);
	if (ret) {
		pr_warn("can't create config %d\n", ret);
		goto destroy_root;
	}
	ret = __register_chrdev(major, RENDER_MINOR, MINOR_NUM, DEV_NAME,
				&entry_fops);
	if (ret < 0) {
		pr_warn("can't register chrdev %d\n", ret);
		goto destroy_root;
	}
	if (major == 0) major = ret;
	dev_num = MKDEV(major, RENDER_MINOR);

	dev->drm = class_create(THIS_MODULE, DRM_NAME);
	if (IS_ERR(dev->drm)) {
		ret = PTR_ERR(dev->drm);
		pr_warn("can't create class %d\n", ret);
		goto unregister_dev;
	}
	dev->drm->devnode = render_node_name;

	dev->dummy = class_create(THIS_MODULE, DUMMY_NAME);
	if (IS_ERR(dev->dummy)) {
		ret = PTR_ERR(dev->dummy);
		pr_warn("can't create class %d\n", ret);
		goto destroy_drm;
	}

	dev->render = device_create(dev->drm, dev->root,
				    dev_num, dev,
				    RENDER_NODE_NAME, RENDER_MINOR);
	if (IS_ERR(dev->render)) {
		ret = PTR_ERR(dev->render);
		pr_warn(DEV_NAME ": failed to create device: %d\n", ret);
		goto destroy_dummy;
	}
	dev->sync = device_create(dev->dummy, dev->root,
				  dev_num + 1, dev, "sw_sync");

	if (IS_ERR(dev->sync)) {
		ret = PTR_ERR(dev->sync);
		pr_warn(DEV_NAME ": failed to create device: %d\n", ret);
		goto destroy_render;
	}

	dev->wl = device_create(dev->dummy, dev->root,
				dev_num + 2, dev, crostini ? "wl0" : "fwl");

	if (IS_ERR(dev->wl)) {
		ret = PTR_ERR(dev->wl);
		pr_warn(DEV_NAME ": failed to create device: %d\n", ret);
		goto destroy_sync;
	}

	wait_wake = kthread_create(wait_wake_thread, NULL, "forwarder-wait-wake");
	if (IS_ERR(wait_wake)) {
		ret = PTR_ERR(wait_wake);
		pr_warn("can't create kthread %d", ret);
		goto destroy_wl;
	}
	return 0;
destroy_wl:
	put_device(dev->wl);
destroy_sync:
	put_device(dev->sync);
destroy_render:
	put_device(dev->render);
destroy_dummy:
	class_destroy(dev->dummy);
destroy_drm:
	class_destroy(dev->drm);
unregister_dev:
	unregister_chrdev_region(dev_num, MINOR_NUM);
destroy_root:
	put_device(dev->root);
unregister_bus:
	bus_unregister(&pci_dummy_bus);
free_dev:
	kfree(dev);
err:
	bug("ret: %d\n", ret);
	return ret;
}

static void __exit forwarder_exit(void)
{
	// FIXME
}

module_init(forwarder_init);
module_exit(forwarder_exit);

module_param(enable, int, 0444);
module_param(major, ushort, 0444);
module_param(hyper_ipc, int, 0644);
module_param(hyper_ipc_working, int, 0444);
module_param(cursor_hack, int, 0644);
module_param(stream_bar, int, 0644);
module_param(vendor, ushort, 0444);
module_param(device, ushort, 0444);
MODULE_PARM_DESC(enable, "Boolean to enable forwarder");
