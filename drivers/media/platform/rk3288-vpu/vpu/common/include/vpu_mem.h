
#ifndef __VPU_MEM_H__
#define __VPU_MEM_H__

#include "vpu_type.h"
/* _linear memory area descriptor */

struct vpumem_linear {
	RK_U32 phy_addr;
	RK_U32 *vir_addr;
	RK_U32 size;
	RK_S32 offset;
#ifdef RVDS_PROGRAME
	RK_U8 *pbase;
#endif
};

#define VPU_MEM_IS_NULL(p)	((p)->offset < 0)

/* SW/HW shared memory */
RK_S32 vpu_malloc_linear(struct vpumem_linear *p, RK_U32 size);
RK_S32 vpu_free_linear(struct vpumem_linear *p);
RK_S32 vpu_mem_duplicate(struct vpumem_linear *dst,
			 struct vpumem_linear *src);
RK_S32 vpu_mem_link(struct vpumem_linear *p);
RK_S32 vpu_mem_flush(struct vpumem_linear *p);
RK_S32 vpu_mem_clean(struct vpumem_linear *p);
RK_S32 vpu_mem_invalidate(struct vpumem_linear *p);
RK_U32 *vpu_mem_virtual(struct vpumem_linear *p);
RK_S32 vpu_malloc_from_pool(struct vpumem_linear *p, RK_U32 size, void *ctx);
RK_S32 vpu_mem_get_fd(struct vpumem_linear *p);
RK_S32 vpu_mem_get_ref(struct vpumem_linear *p);
RK_S32 vpu_mem_judge_iommu(void);

enum VPU_CACHE_OP_E {
	VPU_CACHE_FLUSH,
	VPU_CACHE_CLEAN,
	VPU_CACHE_INVALID,
	VPU_CACHE_OP_NUM,
};

enum VPU_MEM_ERROR {
	INVALID_NULL_PTR = 0x8000000,
	INVALID_ALLOCATOR,
	INVALID_MEM_HND,
	INVALID_CACHE_OP,
};
#endif				/* __VPU_MEM_H__ */
