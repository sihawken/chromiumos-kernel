// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/slab.h>


#include <linux/dma-mapping.h>
#include <asm/mman.h>

#include "mdw_cmn.h"
#include "mdw_mem_cmn.h"

#define APUSYS_ION_PAGE_SIZE PAGE_SIZE

/* ion mem allocator */
struct mdw_mem_dma_ma {
	struct mdw_mem_ops ops;
};



#ifdef PORTING_MDW
/* check argument */
static int mdw_mem_dma_check(struct apusys_kmem *mem)
{
	int ret = 0;

	if (mem == NULL) {
		mdw_drv_err("invalid argument\n");
		return -EINVAL;
	}

	if ((mem->align != 0) &&
		((mem->align > APUSYS_ION_PAGE_SIZE) ||
		((APUSYS_ION_PAGE_SIZE % mem->align) != 0))) {
		mdw_drv_err("align argument invalid (%d)\n", mem->align);
		return -EINVAL;
	}
	if (mem->cache > 1) {
		mdw_drv_err("Cache argument invalid (%d)\n", mem->cache);
		return -EINVAL;
	}
	if ((mem->iova_size % APUSYS_ION_PAGE_SIZE) != 0) {
		mdw_drv_err("iova_size argument invalid 0x%x\n",
			mem->iova_size);
		return -EINVAL;
	}

	return ret;
}
#endif
static int mdw_mem_dma_map_kva(struct apusys_kmem *mem)
{
	int ret = 0;

	mdw_mem_debug("+\n");

	return ret;
}

static int mdw_mem_dma_map_iova(struct apusys_kmem *mem)
{
	int ret = 0;

	mdw_mem_debug("+\n");

	return ret;
}

static int mdw_mem_dma_unmap_iova(struct apusys_kmem *mem)
{
	int ret = 0;

	mdw_mem_debug("+\n");

	return ret;
}

static int mdw_mem_dma_unmap_kva(struct apusys_kmem *mem)
{
	int ret = 0;

	mdw_mem_debug("+\n");

	return ret;
}

static int mdw_mem_dma_alloc(struct apusys_kmem *mem)
{
	mdw_mem_debug("+\n");
	return -ENOMEM;
}

static int mdw_mem_dma_free(struct apusys_kmem *mem)
{
	mdw_mem_debug("+\n");
	return -ENOMEM;
}

static int mdw_mem_dma_flush(struct apusys_kmem *mem)
{
	int ret = 0;

	mdw_mem_debug("+\n");

	return ret;
}

static int mdw_mem_dma_invalidate(struct apusys_kmem *mem)
{
	int ret = 0;

	mdw_mem_debug("+\n");

	return ret;
}

static int mdw_mem_dma_init(void)
{
	mdw_mem_debug("+\n");

	return 0;
}

static void mdw_mem_dma_exit(void)
{
	mdw_mem_debug("-\n");
}


static struct mdw_mem_ops mem_dma_ops = {
	.init = mdw_mem_dma_init,
	.exit = mdw_mem_dma_exit,
	.alloc = mdw_mem_dma_alloc,
	.free = mdw_mem_dma_free,
	.flush = mdw_mem_dma_flush,
	.invalidate = mdw_mem_dma_invalidate,
	.map_kva = mdw_mem_dma_map_kva,
	.unmap_kva = mdw_mem_dma_unmap_kva,
	.map_iova = mdw_mem_dma_map_iova,
	.unmap_iova = mdw_mem_dma_unmap_iova
};

struct mdw_mem_ops *mdw_mops_dma(void)
{
	return &mem_dma_ops;
}
