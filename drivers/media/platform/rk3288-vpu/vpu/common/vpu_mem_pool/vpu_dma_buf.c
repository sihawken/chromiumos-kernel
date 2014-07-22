/*#include <sys/ioctl.h>
#include <sys/mman.h>
#include <stdbool.h>*/

/*#include <linux/rockchip_ion.h>*/
#include <linux/sched.h>
#include <linux/mm.h>
#include <linux/slab.h>
#include <linux/err.h>
#include <linux/dma-buf.h>
/*#include <ion/ion.h>*/

/*#include <cutils/log.h>*/

/*#include "list.h"*/
/*#include "classmagic.h"*/
#include "vpu_dma_buf.h"
/*#include "atomic.h"*/
#include "../include/vpu.h"

#define LOG_TAG "vpu_dma_buf"

#define ENABLE_DUPLICATE_WITH_REF   1

/*#define VPU_DMABUF_DEBUG*/
#define VPU_DMABUF_ERROR

#ifdef VPU_DMABUF_DEBUG
#define DMABUF_DBG(fmt, args...)	\
	pr_info("%s:%d: " fmt, __func__, __LINE__, ## args)
#else
#define DMABUF_DBG(fmt, args...)
#endif

#ifdef VPU_DMABUF_ERROR
#define DMABUF_ERR(fmt, args...)	\
	pr_info("%s:%d: " fmt, __func__, __LINE__, ## args)
#else
#define DMABUF_ERR(fmt, args...)
#endif

struct vpu_dmabuf_dev_impl {
	vpu_dmabuf_dev_fields
	struct list_head mem_list;
	struct device *dev;
	unsigned long align;
	/* mutex for access list */
	struct mutex list_lock;
	char title[20];
};

#define DMABUF_STATUS_ALLOC     (1L<<0)
#define DMABUF_STATUS_SHARE     (1L<<1)
#define DMABUF_STATUS_MAP       (1L<<2)
#define DMABUF_STATUS_MAX       (DMABUF_STATUS_MAP+1)
char dmabuf_status[5][6] = { "inval", "alloc", "share", "inval", "map" };

union addr_cfg {
	RK_U32 map_fd;
	RK_U32 phy_addr;
};

enum HEAP_TYPE {
	HEAP_TYPE_CMA,
	HEAP_TYPE_VMALLOC
};

char heap_type_title[2][10] = { "cma", "vmalloc" };

struct _vpu_mem_linear_dmabuf {
	union addr_cfg cfg;
	RK_U32 *vir_addr;
	RK_U32 size;
	RK_S32 offset;
	int origin_fd;
	int fd;
	struct ion_handle *handle;
	void *priv;
	struct list_head mgr_lnk;
	int status;
#if ENABLE_DUPLICATE_WITH_REF
	atomic_t ref_cnt;
#endif
	enum HEAP_TYPE heap_type;
	struct dma_buf_attachment *attach;
	struct sg_table *sgt;
	struct dma_buf *dbuf;

	struct device *dev;
	enum dma_data_direction dma_dir;
	struct sg_table *dma_sgt;

	/* MMAP related */
	struct sg_table *sgt_base;

	/* USERPTR related */
	struct vm_area_struct *vma;

	/* DMABUF related */
	struct dma_buf_attachment *db_attach;
};

#define ENABLE_MEMORY_MANAGE    0
#define ENABLE_MEMORY_DUMP	0

int vpu_dmabuf_dump(struct vpu_dmabuf_dev *idev, const char *parent)
{
	struct vpu_dmabuf_dev_impl *dev = (struct vpu_dmabuf_dev_impl *)idev;
	struct _vpu_mem_linear_dmabuf *ldata = NULL, *n;
	int total = 0;
	int cnt = 0;

	pr_info("current vpu memory status in %s from %s\n",
		dev->title, parent);

	mutex_lock(&dev->list_lock);
	list_for_each_entry_safe(ldata, n, &dev->mem_list, mgr_lnk) {
		if ((ldata->status & (DMABUF_STATUS_ALLOC | DMABUF_STATUS_MAP |
				      DMABUF_STATUS_SHARE)) != 0) {
			pr_info("[%02d]\t%08d @ 0x%08x (%s)\n", ldata->fd,
				ldata->size, ldata->cfg.phy_addr,
				dmabuf_status[ldata->status]);
			total += ldata->size;
			cnt++;
		}
	}
	mutex_unlock(&dev->list_lock);

	pr_info("---------- total %d count %d -------------\n", total, cnt);

	return 0;
}

inline int vpu_mem_judge_used_heaps_type()
{
	return 0;
}

static int vpu_dmabuf_alloc(struct vpu_dmabuf_dev *idev, int size,
			    struct vpumem_linear **data)
{
	struct _vpu_mem_linear_dmabuf *dmabuf;
	struct vpu_dmabuf_dev_impl *dev =
		(struct vpu_dmabuf_dev_impl *)idev;

	if (dev == NULL) {
		DMABUF_ERR("input parameter invalidate\n");
		return -EINVAL;
	}

	dmabuf = kzalloc(sizeof(struct _vpu_mem_linear_dmabuf), GFP_KERNEL);
	if (dmabuf == NULL) {
		DMABUF_ERR("memory allocate failed\n");
		return -ENOMEM;
	}

	dmabuf->vir_addr =
	    dma_alloc_coherent(dev->dev, size, &dmabuf->cfg.phy_addr,
			       GFP_KERNEL);
	if (dmabuf->vir_addr == NULL) {
		DMABUF_ERR("dma alloc failed\n");
		return -ENOMEM;
	}

	dmabuf->size = size;

	dmabuf->dbuf = NULL;
	dmabuf->fd = 0;

	atomic_set(&dmabuf->ref_cnt, 1);

	memset(dmabuf->vir_addr, 0, size);

	*data = (struct vpumem_linear *)dmabuf;

	DMABUF_DBG("success\n");

	return 0;
}

static int vpu_dmabuf_free(struct vpu_dmabuf_dev *idev,
			   struct vpumem_linear *idata)
{
	struct _vpu_mem_linear_dmabuf *data =
		(struct _vpu_mem_linear_dmabuf *)idata;

	if (data == NULL) {
		DMABUF_ERR("input parameters invalidate\n");
		return -EINVAL;
	}

	if (!atomic_dec_and_test(&data->ref_cnt))
		return 0;

	dma_free_coherent(data->dev, data->size, data->vir_addr,
			  data->cfg.phy_addr);

	kfree(data);

	return 0;
}

static int vpu_dmabuf_share(struct vpu_dmabuf_dev *idev,
			    struct vpumem_linear *idata,
			    struct vpumem_linear **out_data)
{
	struct _vpu_mem_linear_dmabuf *data =
		(struct _vpu_mem_linear_dmabuf *)idata;

	if (data == NULL) {
		DMABUF_ERR("input paramters invalidate\n");
		return -EINVAL;
	}

	atomic_inc(&data->ref_cnt);
	*out_data = idata;
	return 0;
}

static int vpu_dmabuf_map(struct vpu_dmabuf_dev *idev,
			  int share_fd, int size, struct vpumem_linear **data)
{
	if (*data == NULL) {
		struct vpu_dmabuf_dev_impl *dev =
			(struct vpu_dmabuf_dev_impl *)idev;
		struct _vpu_mem_linear_dmabuf *dmabuf =
			kzalloc(sizeof(struct _vpu_mem_linear_dmabuf),
				GFP_KERNEL);
		if (dmabuf == NULL) {
			DMABUF_ERR("allocate dmabuf failed\n");
			return -ENOMEM;
		}

		dmabuf->dbuf = dma_buf_get(share_fd);
		if (PTR_ERR(dmabuf->dbuf) == -EINVAL ||
		    PTR_ERR(dmabuf->dbuf) == -EBADF) {
			DMABUF_ERR("dma_buf_get failed with param fd = %d\n",
				   share_fd);
			return -EINVAL;
		}

		dmabuf->dev = NULL;/*get_device(dev->dev);*/

		dmabuf->attach = dma_buf_attach(dmabuf->dbuf, dmabuf->dev);
		dmabuf->sgt =
		    dma_buf_map_attachment(dmabuf->attach, DMA_BIDIRECTIONAL);
		dmabuf->cfg.phy_addr = sg_dma_address(dmabuf->sgt->sgl);
		dmabuf->vir_addr = dma_buf_vmap(dmabuf->dbuf);
		dmabuf->size = size;
		dmabuf->fd = share_fd;

		atomic_set(&dmabuf->ref_cnt, 1);

		memset(dmabuf->vir_addr, 0, size);

		*data = (struct vpumem_linear *)dmabuf;

		return 0;
	} else {
		struct _vpu_mem_linear_dmabuf *dmabuf =
		    (struct _vpu_mem_linear_dmabuf *)(*data);
		if (size > dmabuf->size) {
			DMABUF_ERR("require larger than pool memory size\n");
			return -1;
		}
		return 0;
	}
}

static int vpu_dmabuf_unmap(struct vpu_dmabuf_dev *idev,
			    struct vpumem_linear *idata)
{
	struct _vpu_mem_linear_dmabuf *data =
		(struct _vpu_mem_linear_dmabuf *)idata;
	struct vpu_dmabuf_dev_impl *dev =
		(struct vpu_dmabuf_dev_impl *)idev;

	if (dev == NULL || data == NULL) {
		DMABUF_ERR("vpu dmabuf unmap input paramters invalidate\n");
		return -EINVAL;
	}

	if (!atomic_dec_and_test(&data->ref_cnt))
		return 0;

	dma_buf_vunmap(data->dbuf, data->vir_addr);
	dma_buf_unmap_attachment(data->attach, data->sgt, DMA_BIDIRECTIONAL);
	dma_buf_detach(data->dbuf, data->attach);
	dma_buf_put(data->dbuf);

	return 0;
}

static int vpu_dmabuf_reserve_private_data(struct vpumem_linear *idata,
					   int origin_fd, void *priv)
{
	struct _vpu_mem_linear_dmabuf *data =
		(struct _vpu_mem_linear_dmabuf *)idata;

	if (data == NULL || priv == NULL) {
		DMABUF_ERR("vpu dmabuf reserve input parameters invalidate\n");
		return -EINVAL;
	}

	data->origin_fd = origin_fd;
	data->priv = priv;

	return 0;
}

static int vpu_dmabuf_get_origin_fd(struct vpumem_linear *idata)
{
	struct _vpu_mem_linear_dmabuf *data =
		(struct _vpu_mem_linear_dmabuf *)idata;

	if (data == NULL) {
		DMABUF_ERR
		    ("vpu dmabuf get origin fd input parameter invalidate\n");
		return -1;
	}

	return data->origin_fd;
}

static int vpu_dmabuf_get_fd(struct vpumem_linear *idata)
{
	struct _vpu_mem_linear_dmabuf *data =
		(struct _vpu_mem_linear_dmabuf *)idata;

	if (data == NULL) {
		DMABUF_ERR("vpu dmabuf get fd input parameter invalidate\n");
		return -1;
	}

	return data->fd;
}

static void *vpu_dmabuf_get_priv(struct vpumem_linear *idata)
{
	struct _vpu_mem_linear_dmabuf *data =
		(struct _vpu_mem_linear_dmabuf *)idata;

	if (data == NULL) {
		DMABUF_ERR("vpu dmabuf get priv input parameter invalidate\n");
		return NULL;
	}

	return data->priv;
}

static int vpu_dmabuf_get_ref(struct vpumem_linear *idata)
{
	struct _vpu_mem_linear_dmabuf *data =
		(struct _vpu_mem_linear_dmabuf *)idata;
	int ref;

	if (data == NULL) {
		DMABUF_ERR("vpu dmabuf get priv input parameter invalidate\n");
		return -1;
	}

	ref = atomic_read(&data->ref_cnt);

	return ref;
}

/*extern struct device rockchip_ion_cma_dev;*/
int vpu_dmabuf_open(unsigned long align, struct vpu_dmabuf_dev **dev,
		    char *title)
{
	struct vpu_dmabuf_dev_impl *d =
		kzalloc(sizeof(struct vpu_dmabuf_dev_impl), GFP_KERNEL);
	if (!d)
		return -EINVAL;

	d->dev = NULL;/*get_device(&rockchip_ion_cma_dev);*/
	d->alloc = vpu_dmabuf_alloc;
	d->free = vpu_dmabuf_free;
	d->map = vpu_dmabuf_map;
	d->unmap = vpu_dmabuf_unmap;
	d->share = vpu_dmabuf_share;
	d->reserve = vpu_dmabuf_reserve_private_data;
	d->get_origin_fd = vpu_dmabuf_get_origin_fd;
	d->get_fd = vpu_dmabuf_get_fd;
	d->get_ref = vpu_dmabuf_get_ref;
	d->get_priv = vpu_dmabuf_get_priv;
	d->align = align;

	if (strlen(title) != 0)
		strcpy(d->title, title);
	else
		strcpy(d->title, "anonymous");

#if ENABLE_MEMORY_MANAGE
	mutex_init(&d->list_lock);
	INIT_LIST_HEAD(&d->mem_list);
#endif

	*dev = (struct vpu_dmabuf_dev *)d;

	DMABUF_DBG("successfully opened\n");

	return 0;
}

int vpu_dmabuf_close(struct vpu_dmabuf_dev *idev)
{
	struct vpu_dmabuf_dev_impl *dev = (struct vpu_dmabuf_dev_impl *)idev;

	kfree(dev);

	return 0;
}
