#ifndef _VPU_MEM_POOL_H_
#define _VPU_MEM_POOL_H_

#define ENABLE_VPU_MEMORY_POOL_ALLOCATOR    0
#define VPU_MEMORY_POOL_MANAGER_ENABLE      0

#define vpu_display_mem_pool_fileds \
	int (*commit_hdl)(struct vpu_display_mem_pool *p, int hdl, int size); \
	void *(*get_free)(struct vpu_display_mem_pool *p); \
	int (*inc_used)(struct vpu_display_mem_pool *p, int hdl); \
	int (*put_used)(struct vpu_display_mem_pool *p, int hdl); \
	int (*reset)(struct vpu_display_mem_pool *p); \
	int (*get_unused_num)(struct vpu_display_mem_pool *p); \
	int res[20];

struct vpu_display_mem_pool {
	vpu_display_mem_pool_fileds
};

struct vpu_display_mem_pool *open_vpu_memory_pool(void);
void close_vpu_memory_pool(struct vpu_display_mem_pool *p);

#if ENABLE_VPU_MEMORY_POOL_ALLOCATOR
int create_vpu_memory_pool_allocator(struct vpu_display_mem_pool **ipool,
	int num, int size);
void release_vpu_memory_pool_allocator(struct vpu_display_mem_pool *ipool);
#endif

#endif
