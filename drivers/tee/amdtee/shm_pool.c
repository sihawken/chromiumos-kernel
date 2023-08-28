// SPDX-License-Identifier: MIT
/*
 * Copyright 2019 Advanced Micro Devices, Inc.
 */

#include <linux/slab.h>
<<<<<<< PATCH SET (2467d6 BACKPORT: FROMLIST: tee: amdtee: add support for CMA buffer )
<<<<<<< HEAD   (98425d FIXUP: FROMLIST: drm/panel: boe-tv101wum-nl6: Drop macros an)
=======
#include <linux/mm.h>
#include <linux/dma-map-ops.h>
>>>>>>> CHANGE (98b547 BACKPORT: FROMLIST: tee: amdtee: add support for CMA buffer )
=======
#include <linux/mm.h>
>>>>>>> BASE      (f5413b BACKPORT: FROMLIST: tee: amdtee: use page_alloc_exact() for )
#include <linux/tee_drv.h>
#include <linux/psp-sev.h>
#include "amdtee_private.h"

#if IS_BUILTIN(CONFIG_AMDTEE) && IS_ENABLED(CONFIG_DMA_CMA)
static void *alloc_from_cma(size_t size)
{

	int nr_pages = size >> PAGE_SHIFT;
	struct page *page;

	page = dma_alloc_from_contiguous(NULL, nr_pages, 0, false);
	if (page)
		return page_to_virt(page);

	return NULL;
}

static bool free_from_cma(struct tee_shm *shm)
{

	int nr_pages;
	struct page *page;

	if (!dev_get_cma_area(NULL))
		return false;

	nr_pages = shm->size >> PAGE_SHIFT;
	page = virt_to_page(shm->kaddr);
	return dma_release_from_contiguous(NULL, page, nr_pages);
}
#else
static void *alloc_from_cma(size_t size)
{
	return NULL;
}

static bool free_from_cma(struct tee_shm *shm)
{
	return false;
}
#endif

static int pool_op_alloc(struct tee_shm_pool_mgr *poolm, struct tee_shm *shm,
			 size_t size)
{
	void *va;
	int rc;

<<<<<<< PATCH SET (2467d6 BACKPORT: FROMLIST: tee: amdtee: add support for CMA buffer )
<<<<<<< HEAD   (98425d FIXUP: FROMLIST: drm/panel: boe-tv101wum-nl6: Drop macros an)
	va = __get_free_pages(GFP_KERNEL | __GFP_ZERO, order);
=======
	size = PAGE_ALIGN(size);

	va = alloc_from_cma(size);

	if (!va)
		va = alloc_pages_exact(size, GFP_KERNEL | __GFP_ZERO);

>>>>>>> CHANGE (98b547 BACKPORT: FROMLIST: tee: amdtee: add support for CMA buffer )
=======
	size = PAGE_ALIGN(size);

	va = alloc_pages_exact(size, GFP_KERNEL | __GFP_ZERO);
>>>>>>> BASE      (f5413b BACKPORT: FROMLIST: tee: amdtee: use page_alloc_exact() for )
	if (!va)
		return -ENOMEM;

	shm->kaddr = (void *)va;
	shm->paddr = __psp_pa((void *)va);
	shm->size = size;

	/* Map the allocated memory in to TEE */
	rc = amdtee_map_shmem(shm);
	if (rc) {
		free_pages_exact(va, size);
		shm->kaddr = NULL;
		return rc;
	}

	return 0;
}

static void pool_op_free(struct tee_shm_pool_mgr *poolm, struct tee_shm *shm)
{
	/* Unmap the shared memory from TEE */
	amdtee_unmap_shmem(shm);
<<<<<<< PATCH SET (2467d6 BACKPORT: FROMLIST: tee: amdtee: add support for CMA buffer )
<<<<<<< HEAD   (98425d FIXUP: FROMLIST: drm/panel: boe-tv101wum-nl6: Drop macros an)
	free_pages((unsigned long)shm->kaddr, get_order(shm->size));
=======

	if (!free_from_cma(shm))
		free_pages_exact(shm->kaddr, shm->size);

>>>>>>> CHANGE (98b547 BACKPORT: FROMLIST: tee: amdtee: add support for CMA buffer )
=======
	free_pages_exact(shm->kaddr, shm->size);
>>>>>>> BASE      (f5413b BACKPORT: FROMLIST: tee: amdtee: use page_alloc_exact() for )
	shm->kaddr = NULL;
}

static void pool_op_destroy_poolmgr(struct tee_shm_pool_mgr *poolm)
{
	kfree(poolm);
}

static const struct tee_shm_pool_mgr_ops pool_ops = {
	.alloc = pool_op_alloc,
	.free = pool_op_free,
	.destroy_poolmgr = pool_op_destroy_poolmgr,
};

static struct tee_shm_pool_mgr *pool_mem_mgr_alloc(void)
{
	struct tee_shm_pool_mgr *mgr = kzalloc(sizeof(*mgr), GFP_KERNEL);

	if (!mgr)
		return ERR_PTR(-ENOMEM);

	mgr->ops = &pool_ops;

	return mgr;
}

struct tee_shm_pool *amdtee_config_shm(void)
{
	struct tee_shm_pool_mgr *priv_mgr;
	struct tee_shm_pool_mgr *dmabuf_mgr;
	void *rc;

	rc = pool_mem_mgr_alloc();
	if (IS_ERR(rc))
		return rc;
	priv_mgr = rc;

	rc = pool_mem_mgr_alloc();
	if (IS_ERR(rc)) {
		tee_shm_pool_mgr_destroy(priv_mgr);
		return rc;
	}
	dmabuf_mgr = rc;

	rc = tee_shm_pool_alloc(priv_mgr, dmabuf_mgr);
	if (IS_ERR(rc)) {
		tee_shm_pool_mgr_destroy(priv_mgr);
		tee_shm_pool_mgr_destroy(dmabuf_mgr);
	}

	return rc;
}
