// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/slab.h>


#include <linux/dma-mapping.h>
#include <asm/mman.h>
#include <linux/slab.h>
#include <linux/mod_devicetable.h>
#include <linux/platform_device.h>
#include <linux/highmem.h>

#include "mdw_cmn.h"
#include "mdw_mem_cmn.h"
#include "vpubuf-core.h"

#define APUSYS_DMA_PAGE_SIZE PAGE_SIZE

struct mdw_mem_dev {
	struct device *dev;
};

static struct mdw_mem_dev md;

#if 0

static int check_arg(struct apusys_kmem *mem)
{
	int ret = 0;

	if (!mem)
		return -EINVAL;

	if ((mem->align != 0) &&
		((mem->align > APUSYS_DMA_PAGE_SIZE) ||
		((APUSYS_DMA_PAGE_SIZE % mem->align) != 0))) {
		mdw_drv_err("invalid alignment: %d\n", mem->align);
		return -EINVAL;
	}
	if (mem->cache > 1) {
		mdw_drv_err("invalid cache setting: %d\n", mem->cache);
		return -EINVAL;
	}
	if ((mem->iova_size % APUSYS_DMA_PAGE_SIZE) != 0) {
		mdw_drv_err("invalid iova_size: 0x%x\n",
			mem->iova_size);
		return -EINVAL;
	}

	return ret;
}
#endif
static int mdw_mem_dma_map_kva(struct apusys_kmem *mem)
{

	int ret = 0;
	struct vbuf_alloc alloc_buf = {0};
	unsigned char* data;

	mdw_mem_debug("+\n");

	alloc_buf.type = VBUF_TYPE_IMPORT;
	alloc_buf.req_size = mem->size;
	alloc_buf.imp_fd = mem->fd;
	vbuf_std_alloc(&alloc_buf);

	mem->iova = alloc_buf.iova_addr;
	mem->iova_size = alloc_buf.iova_size;
	mem->fd = (int) alloc_buf.exp_fd;
	mem->khandle = alloc_buf.handle;
	mem->kva = alloc_buf.kva;

	apu_mem_dbg(mem);

	data = (unsigned char*)mem->kva;
	mdw_mem_debug("[%x][%x][%x]\n", data[0], data[1], data[2] );


#if 0
	void *buffer = NULL;
	struct dma_buf *d = NULL;

	mdw_mem_debug("+\n");

	if (!md.dev) {
		mdw_drv_err("No memory device\n");
		return -EINVAL;
	}

	/* check argument */
	if (!mem) {
		mdw_drv_err("invalid argument\n");
		return -EINVAL;
	}

	d = dma_buf_get(mem->fd);
	if (IS_ERR_OR_NULL(d)) {
		ret = PTR_ERR(d);
		mdw_drv_err("dma_buf_get(%d) failed: %d\n", mem->fd, ret);
		return -EBADF;
	}

	ret = dma_buf_begin_cpu_access(d, DMA_FROM_DEVICE);
	if (ret) {
		mdw_drv_err("dma_buf_begin_cpu_access fail(%p)\n", d);
		goto err;
	}
	/* map kernel va*/
	buffer = dma_buf_kmap(d, 0);
	if (IS_ERR_OR_NULL(buffer)) {
		mdw_drv_err("map kernel va fail(%p)\n",	d);
		ret = -ENOMEM;
		goto err;
	}

	mem->d = d;
	mem->kva = (uint64_t)buffer;
	apu_mem_dbg(mem);

err:
	if (ret)
		dma_buf_put(d);
#endif
	return ret;
}

static int mdw_mem_dma_map_iova(struct apusys_kmem *mem)
{
	int ret = 0;
	struct vbuf_alloc alloc_buf = {0};
	unsigned char* data;

	mdw_mem_debug("+\n");

	alloc_buf.type = VBUF_TYPE_IMPORT;
	alloc_buf.req_size = mem->size;
	alloc_buf.imp_fd = mem->fd;
	vbuf_std_alloc(&alloc_buf);

	mem->iova = alloc_buf.iova_addr;
	mem->iova_size = alloc_buf.iova_size;
	mem->fd = (int) alloc_buf.exp_fd;
	mem->khandle = alloc_buf.handle;
	mem->kva = alloc_buf.kva;

	data = (unsigned char*)mem->kva;
	mdw_mem_debug("[%x][%x][%x]\n", data[0], data[1], data[2] );

	apu_mem_dbg(mem);

	return ret;

}

static int mdw_mem_dma_unmap_iova(struct apusys_kmem *mem)
{
	int ret = 0;
	struct vbuf_free free_buf = {0};

	free_buf.handle = mem->khandle;

	vbuf_std_free(&free_buf);

	mdw_mem_debug("+\n");


	apu_mem_dbg(mem);


	return ret;
}

static int mdw_mem_dma_unmap_kva(struct apusys_kmem *mem)
{
	int ret = 0;
	struct vbuf_free free_buf = {0};



	free_buf.handle = mem->khandle;

	vbuf_std_free(&free_buf);

	mdw_mem_debug("+\n");


	apu_mem_dbg(mem);

	return ret;

}

static int mdw_mem_dma_alloc(struct apusys_kmem *mem)
{
	struct vbuf_alloc alloc_buf = {0};
	int ret = 0;

	/* check argument */
	if (!mem) {
		mdw_drv_err("invalid argument\n");
		return -EINVAL;
	}

	mdw_mem_debug("+alloc\n");
	alloc_buf.type = VBUF_TYPE_ALLOC;
	alloc_buf.req_size = mem->size;
	alloc_buf.exp_flag = 1;
	vbuf_std_alloc(&alloc_buf);



	if (alloc_buf.buf_size > alloc_buf.iova_size) {
		mdw_drv_err("invalid iova size %x/%x\n", alloc_buf.buf_size ,alloc_buf.iova_size);
		return -EINVAL;
	}

	mem->iova = alloc_buf.iova_addr;
	mem->iova_size = alloc_buf.iova_size;
	mem->fd = (int) alloc_buf.exp_fd;
	mem->khandle = alloc_buf.handle;
	mem->kva = alloc_buf.kva;

	mdw_mem_debug("mem->fd %d\n", mem->fd);
	apu_mem_dbg(mem);

	return ret;


}

static int mdw_mem_dma_free(struct apusys_kmem *mem)
{
	struct vbuf_free free_buf = {0};

	free_buf.handle = mem->khandle;

	vbuf_std_free(&free_buf);

	mdw_mem_debug("+free\n");

	apu_mem_dbg(mem);
	return 0;
}

static int mdw_mem_dma_flush(struct apusys_kmem *mem)
{

	return -EINVAL;
}

static int mdw_mem_dma_invalidate(struct apusys_kmem *mem)
{

	return -EINVAL;
}

static int mdw_mem_dma_init(void)
{
	mdw_mem_debug("+\n");

	md.dev = vbuf_std_get_dev();
	if (!md.dev) {
		mdw_drv_err("get dma device null\n");
		return -ENODEV;
	}	

	return 0;
}

static void mdw_mem_dma_exit(void)
{
	mdw_mem_debug("-\n");

	md.dev = NULL;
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
