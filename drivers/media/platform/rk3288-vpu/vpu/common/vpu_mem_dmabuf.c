#define LOG_TAG "vpu_mem_dmabuf"

/*#include <sys/types.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/ioctl.h>

#include <signal.h>
#include <fcntl.h>
#include <unistd.h>

#include <pthread.h>
#include <errno.h>

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>*/

#include <linux/kernel.h>

#include "include/vpu_mem.h"
/*#include "vpu_list.h"*/
#include "vpu_mem_pool/vpu_mem_pool.h"
#include "vpu_mem_pool/vpu_dma_buf.h"
#include "include/vpu.h"
#define LOG_TAG "vpu_mem_dmabuf"

#undef ALOGV
#define ALOGV printk

#undef ALOGD
#define ALOGD printk

#undef ALOGI
#define ALOGI printk

#undef ALOGW
#define ALOGW printk

#undef ALOGE
#define ALOGE printk

/*#define _VPU_MEM_DEUBG*/
#define _VPU_MEM_ERROR

#ifdef _VPU_MEM_DEUBG
#define VPM_DEBUG(fmt, args...) ALOGD(fmt, ## args)
#else
#define VPM_DEBUG(fmt, args...)	/* not debugging: nothing */
#endif

#ifdef _VPU_MEM_ERROR
#define VPM_ERROR(fmt, args...) ALOGE(fmt, ## args)
#else
#define VPM_ERROR(fmt, args...)
#endif

#define assert(expr) do {} while (0)

#define ALIGN_SIZE()    (4096)
#define ALIGN_4K(x)     ((x+(4095))&(~4095))
#define SIZE_TO_PFN(x)  ((ALIGN_4K(x))/ALIGN_SIZE())
#define MAX_FD          (0x7FFF)
#define INVAILD_PTR     ((void *)(-1))

struct vpu_mem_file {
	RK_U32 pool_en;

	union {
		struct {
			void *vir_base;
			RK_U32 phy_base;
			RK_U32 size;
			int fd;
		} original;

		struct {
			int res;
			struct vpu_dmabuf_dev *dev;
		} dma_buf;
	} share;
};

static struct vpu_mem_file vpu_mem = {
	.pool_en = 1,
	.share = {
		  .original = {
			       .vir_base = NULL,
			       .phy_base = (RK_U32) (-1),
			       .fd = -1,
			       .size = 0,
			       },
		  .dma_buf = {
			      .res = 0,
			      .dev = NULL,
			      },
		  },
};

#define vpm_dmabuf  (vpu_mem.share.dma_buf)

RK_S32 vpu_mem_judge_iommu(void)
{
	int ret = 0;

	if (vpu_client_get_iommu_status() > 0) {
		VPM_DEBUG("media.used.iommu");
		ret = 1;
	}

	return ret;
}

static RK_S32 vpu_dma_buf_link(void)
{
	int err = vpu_dmabuf_open(ALIGN_SIZE(), &vpm_dmabuf.dev, "vpudmabuf");
	if (err) {
		VPM_ERROR("open ion client failed\n");
		vpm_dmabuf.dev = NULL;
		return err;
	}

	return 0;
}

static int is_renderbuf(struct vpumem_linear *p)
{
	struct vpumem_linear *p_dmabuf;
	struct vpu_dmabuf_dev *dev;
	int err;

	if (NULL == vpm_dmabuf.dev) {
		err = vpu_dma_buf_link();
		if (err) {
			VPM_DEBUG("IONMem: VPUMemLink to vpu_mem fail\n");
			return 0;
		}
	}

	dev = vpm_dmabuf.dev;

	assert(p);
	p_dmabuf = (struct vpumem_linear *)p->offset;

	if (p_dmabuf == INVAILD_PTR) {
		VPM_DEBUG("Invalid private data, when judge render buffer\n");
		return 0;
	}
	/* check the dmabuf private data validation for renderer buffer. */
	if (dev->get_fd(p_dmabuf) > 0 && dev->get_priv(p_dmabuf) != NULL) {
		VPM_DEBUG("--------------->, origin fd = %d\n",
			  dev->get_fd(p_dmabuf));
		return 1;
	} else {
		return 0;
	}
}

RK_S32 vpu_malloc_from_pool(struct vpumem_linear *p, RK_U32 size, void *ctx)
{
	int err = 0;
	struct vpu_display_mem_pool *pool;

	assert(p != NULL);
	assert(size != 0);

	if (0 == size) {
		memset(p, 0, sizeof(struct vpumem_linear));
		return -1;
	}

	if (ctx == NULL)
		return vpu_malloc_linear(p, size);
	else
		pool = (struct vpu_display_mem_pool *)ctx;

	p->offset = -1;
	p->phy_addr = 0;
	p->vir_addr = NULL;

	do {
		struct vpumem_linear *p_dmabuf = NULL, *dmabuf_from_pool;
		struct vpu_dmabuf_dev *dev;
		/*int share_fd; */

		if (NULL == vpm_dmabuf.dev) {
			err = vpu_dma_buf_link();
			if (err) {
				VPM_DEBUG
				    ("IONMem: VPUMem Link to vpu_mem fail\n");
				break;
			}
		}

		dev = vpm_dmabuf.dev;

		dmabuf_from_pool = pool->get_free(pool);
		if (dmabuf_from_pool == NULL) {
			VPM_ERROR("DMABUF: get free one from pool failed\n");
			break;
		}

		if (0 > dev->share(dev, dmabuf_from_pool, &p_dmabuf)) {
			VPM_ERROR("DMABUF: Share failed\n");
			break;
		}

		if (0 > dev->map(dev, -1, size, &p_dmabuf)) {
			VPM_ERROR("DMABUF: Map failed\n");
			break;
		}

		dev->reserve(p_dmabuf, -1, (void *)pool);

		memcpy(p, p_dmabuf, sizeof(struct vpumem_linear));
		p->offset = (RK_S32) p_dmabuf;

		VPM_DEBUG("DMABUF: map size %x phy_addr 0x%x", p->size,
			  p->phy_addr);

		return 0;
	} while (0);

	return -1;
}

RK_S32 vpu_malloc_linear(struct vpumem_linear *p, RK_U32 size)
{
	int err = 0;

	assert(p != NULL);
	assert(size != 0);

	if (0 == size) {
		memset(p, 0, sizeof(struct vpumem_linear));
		return -1;
	}

	p->offset = -1;
	p->phy_addr = 0;
	p->vir_addr = NULL;

	do {
		struct vpumem_linear *p_dmabuf = NULL;
		struct vpu_dmabuf_dev *dev;

		if (NULL == vpm_dmabuf.dev) {
			err = vpu_dma_buf_link();
			if (err) {
				VPM_DEBUG
				    ("IONMem: VPUMemLink to vpu_mem fail\n");
				break;
			}
		}

		dev = vpm_dmabuf.dev;

		err = dev->alloc(dev, size, &p_dmabuf);
		if (err) {
			VPM_ERROR("VPU Allocate failed\n");
			break;
		} else {
			VPM_DEBUG("VPU Allocate success\n");
		}

		memcpy(p, p_dmabuf, sizeof(struct vpumem_linear));
		p->offset = (RK_S32) p_dmabuf;
	} while (0);

	return err;
}

RK_S32 vpu_free_linear(struct vpumem_linear *p)
{
	int err = 0;
	struct vpu_dmabuf_dev *dev = vpm_dmabuf.dev;
	struct vpumem_linear *p_dmabuf = (struct vpumem_linear *)p->offset;

	if (NULL == dev || INVAILD_PTR == p_dmabuf) {
		VPM_DEBUG("IONMem: VPUFreeLinear non-linked handle %p\n",
			  p_dmabuf);
		return -1;
	}

	if (is_renderbuf(p)) {
		struct vpu_display_mem_pool *pool =
		    (struct vpu_display_mem_pool *)dev->get_priv(p_dmabuf);
		pool->put_used(pool, dev->get_fd(p_dmabuf));
		err = dev->unmap(dev, p_dmabuf);
	} else {
		err = dev->free(dev, p_dmabuf);
	}
	if (err)
		VPM_ERROR("DMABUF: VPUFreeLinear unmap failed\n");

	p->phy_addr = 0;
	p->vir_addr = NULL;
	p->size = 0;
	p->offset = -1;

	return err;
}

RK_S32 vpu_mem_duplicate(struct vpumem_linear *dst, struct vpumem_linear *src)
{
	int err = 0;

	if (NULL == vpm_dmabuf.dev) {
		VPM_DEBUG("IONMem: VPUMemDuplicate non-linked NULL dev\n");
		return -1;
	}

	do {
		struct vpu_dmabuf_dev *dev = vpm_dmabuf.dev;
		struct vpumem_linear *p_dmabuf =
		    (struct vpumem_linear *)src->offset;
		struct vpumem_linear *p_outbuf = NULL;

		if (p_dmabuf == INVAILD_PTR) {
			VPM_ERROR("DMABUF, Invalid dmabuf handle\n");
			break;
		}

		err = dev->share(dev, p_dmabuf, &p_outbuf);
		if (err) {
			VPM_ERROR("DMABUF, share failed\n");
			break;
		}

		if (is_renderbuf(src)) {
			struct vpu_display_mem_pool *pool =
			    (struct vpu_display_mem_pool *)
			    dev->get_priv(p_dmabuf);
			err = pool->inc_used(pool, dev->get_fd(p_dmabuf));
			if (err) {
				VPM_ERROR("DMABUF: inc ref %d failed\n",
					  dev->get_fd(p_dmabuf));
				break;
			}
		}

		memcpy(dst, p_outbuf, sizeof(struct vpumem_linear));
		dst->offset = (RK_S32) p_outbuf;

		return 0;
	} while (0);

	return err;
}

RK_S32 vpu_mem_link(struct vpumem_linear *p)
{
	int err = -1;

	do {
		struct vpu_dmabuf_dev *dev = vpm_dmabuf.dev;
		struct vpumem_linear *p_dmabuf =
		    (struct vpumem_linear *)p->offset;

		err = dev->map(dev, 0, p_dmabuf->size, &p_dmabuf);
		if (err) {
			VPM_ERROR("DMABUF: map failed\n");
			break;
		}

		memcpy(p, p_dmabuf, sizeof(struct vpumem_linear));

		p->offset = (RK_S32) p_dmabuf;

		return 0;
	} while (0);

	return err;
}

RK_S32 vpu_mem_get_fd(struct vpumem_linear *p)
{
	struct vpu_dmabuf_dev *dev = vpm_dmabuf.dev;
	struct vpumem_linear *p_dmabuf = (struct vpumem_linear *)p->offset;

	if (p_dmabuf == INVAILD_PTR) {
		VPM_ERROR("Invalid dmabuf\n");
		return -1;
	}

	return dev->get_fd(p_dmabuf);
}

RK_S32 vpu_mem_get_ref(struct vpumem_linear *p)
{
	struct vpu_dmabuf_dev *dev = vpm_dmabuf.dev;
	struct vpumem_linear *p_dmabuf = (struct vpumem_linear *)p->offset;

	if (p_dmabuf == INVAILD_PTR) {
		VPM_ERROR("Invalid dmabuf\n");
		return -1;
	}

	return dev->get_ref(p_dmabuf);
}

struct vpu_dmabuf_dev *vpu_mem_get_dev(void)
{
	return vpu_mem.share.dma_buf.dev;
}

RK_S32 vpu_mem_flush(struct vpumem_linear *p)
{
	/* implement later.*/
	return 0;
}

RK_S32 vpu_mem_clean(struct vpumem_linear *p)
{
	/* implement later. */
	return 0;
}

RK_S32 vpu_mem_invalidate(struct vpumem_linear *p)
{
	/* implement later. */
	return 0;
}
