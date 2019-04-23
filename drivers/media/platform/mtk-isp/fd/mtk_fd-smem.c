// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Frederic Chen <frederic.chen@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/module.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/of_reserved_mem.h>
#include <linux/dma-contiguous.h>
#include <linux/dma-mapping.h>
#include <linux/slab.h>
#include <linux/err.h>
#include <linux/iommu.h>
#include <asm/cacheflush.h>
#include "mtk_fd-smem.h"

#define MTK_FD_SMEM_DEV_NAME "MTK-FD-SMEM"

static struct reserved_mem *fd_reserved_smem;
static struct dma_map_ops smem_dma_ops;

struct dma_coherent_mem {
	void		*virt_base;
	dma_addr_t	device_base;
	unsigned long	pfn_base;
	int		size;
	int		flags;
	unsigned long	*bitmap;
	spinlock_t	spinlock; /* protect dma_coherent_mem member */
	bool		use_dev_dma_pfn_offset;
};

static struct dma_coherent_mem *dev_get_coherent_memory(struct device *dev)
{
	if (dev && dev->dma_mem)
		return dev->dma_mem;
	return NULL;
}

phys_addr_t mtk_fd_smem_iova_to_phys(struct mtk_fd_smem_dev *smem_dev,
				     dma_addr_t iova)
{
		struct iommu_domain *smem_dom;
		phys_addr_t addr;
		phys_addr_t limit;

		if (!smem_dev)
			return 0;

		smem_dom = iommu_get_domain_for_dev(smem_dev->dev.parent);

		if (!smem_dom)
			return 0;

		addr = iommu_iova_to_phys(smem_dom, iova);

		limit = smem_dev->smem_base + smem_dev->smem_size;

		if (addr < smem_dev->smem_base || addr >= limit) {
			dev_err(&smem_dev->dev,
				"Unexpected scp_daddr %pa (must >= %pa and <%pa)\n",
				&addr, &smem_dev->smem_base, &limit);
			return 0;
		}
		dev_dbg(&smem_dev->dev, "Pa verifcation pass: %pa(>=%pa, <%pa)\n",
			&addr, &smem_dev->smem_base, &limit);
		return addr;
}

/********************************************
 * MTK FD SMEM DMA ops *
 ********************************************/
static int mtk_fd_smem_get_sgtable(struct device *dev,
				   struct sg_table *sgt,
				    void *cpu_addr,
				    dma_addr_t dma_addr,
				    size_t size, unsigned long attrs)
{
	struct mtk_fd_smem_dev *smem_dev = dev_get_drvdata(dev);
	int n_pages_align;
	int size_align;
	int page_start;
	unsigned long long offset_p;

	phys_addr_t paddr = mtk_fd_smem_iova_to_phys(smem_dev, dma_addr);

	offset_p = (unsigned long long)paddr -
		(unsigned long long)smem_dev->smem_base;

	dev_dbg(dev, "%s: dma_addr(%p), cpu_addr(%p), pa(%p), size(%d)\n",
		__func__, dma_addr, cpu_addr, paddr, size);

	size_align = round_up(size, PAGE_SIZE);
	n_pages_align = size_align >> PAGE_SHIFT;
	page_start = offset_p >> PAGE_SHIFT;

	dev_dbg(dev, "%s: page_start(%d), page pa(%p), pa(%p), aligned size(%d)\n",
		__func__,
		page_start,
		page_to_phys(*(smem_dev->smem_pages + page_start)),
		paddr,
		size_align
		);

	if (!smem_dev) {
		dev_err(dev, "can't get sgtable from smem_dev\n");
		return -EINVAL;
	}

	dev_dbg(dev, "%s: get sgt of the smem: %d pages\n", __func__,
		n_pages_align);

	return sg_alloc_table_from_pages(sgt,
					 smem_dev->smem_pages + page_start,
					 n_pages_align,
					 0, size_align, GFP_KERNEL);
}

static void *mtk_fd_smem_get_cpu_addr(struct mtk_fd_smem_dev *smem_dev,
				      struct scatterlist *sg)
{
	struct device *dev = &smem_dev->dev;
	struct dma_coherent_mem *dma_mem =
		dev_get_coherent_memory(dev);

	phys_addr_t addr = (phys_addr_t)sg_phys(sg);

	if (addr < smem_dev->smem_base ||
	    addr > smem_dev->smem_base + smem_dev->smem_size) {
		dev_err(dev, "%s: Invalid paddr %p from sg\n", __func__, addr);
		return NULL;
	}

	return dma_mem->virt_base + (addr - smem_dev->smem_base);
}

static void mtk_fd_smem_sync_sg_for_cpu(struct device *dev,
					struct scatterlist *sgl,
					 int nelems,
					 enum dma_data_direction dir)
{
	struct mtk_fd_smem_dev *smem_dev =
		dev_get_drvdata(dev);
	void *cpu_addr;

	cpu_addr = mtk_fd_smem_get_cpu_addr(smem_dev, sgl);

	dev_dbg(dev, "%s: paddr(%p),vaddr(%p),size(%d)\n",
		__func__, sg_phys(sgl), cpu_addr, sgl->length);

	if (cpu_addr)
		__dma_unmap_area(cpu_addr, sgl->length, dir);
}

static void mtk_fd_smem_sync_sg_for_device(struct device *dev,
					   struct scatterlist *sgl,
					    int nelems,
					    enum dma_data_direction dir)
{
	struct mtk_fd_smem_dev *smem_dev =
			dev_get_drvdata(dev);
	void *cpu_addr;

	cpu_addr = mtk_fd_smem_get_cpu_addr(smem_dev, sgl);

	dev_dbg(dev, "%s: pa(%p),va(%p),size(%d),dir(%d)\n",
		__func__, sg_phys(sgl), cpu_addr, sgl->length, dir);

	if (cpu_addr)
		__dma_map_area(cpu_addr, sgl->length, dir);
}

static int mtk_fd_smem_setup_dma_ops(struct device *dev,
				     struct device *default_alloc_dev)
{
	memcpy((void *)&smem_dma_ops, default_alloc_dev->dma_ops,
	       sizeof(smem_dma_ops));

	smem_dma_ops.get_sgtable =
		mtk_fd_smem_get_sgtable;
	smem_dma_ops.sync_sg_for_device =
		mtk_fd_smem_sync_sg_for_device;
	smem_dma_ops.sync_sg_for_cpu =
		mtk_fd_smem_sync_sg_for_cpu;

	dev->dma_ops = &smem_dma_ops;

	dev_dbg(dev, "setup smem_dma_ops: %p\n", dev->dma_ops);

	return 0;
}

void mtk_fd_smem_alloc_dev_release(struct mtk_fd_smem_dev *smem_dev)
{
	device_unregister(&smem_dev->dev);
}

int mtk_fd_smem_alloc_dev_init(struct mtk_fd_smem_dev *smem_dev,
			       struct device *parent)
{
	int ret;
	struct device *dev = &smem_dev->dev;

	dev->parent  = parent;
	dev_set_name(&smem_dev->dev, "fd-smem");

	ret = device_register(dev);

	if (ret)
		dev_err(parent, "Failed to register smem device\n");

	dev_dbg(dev, "init alloc dev(%p), parent(%p)\n", dev, dev->parent);

	dev_set_drvdata(dev, smem_dev);

	if (fd_reserved_smem) {
		dma_addr_t dma_addr;
		phys_addr_t addr;
		struct iommu_domain *smem_dom;
		int i;
		int size_align;
		struct page **pages;
		int n_pages;
		struct sg_table *sgt = &smem_dev->sgt;

		size_align = round_down(fd_reserved_smem->size, PAGE_SIZE);
		n_pages = size_align >> PAGE_SHIFT;
		pages = kmalloc_array(n_pages, sizeof(struct page *),
				      GFP_KERNEL);

		if (!pages)
			return -ENOMEM;

		for (i = 0; i < n_pages; i++)
			pages[i] = phys_to_page(fd_reserved_smem->base
						+ i * PAGE_SIZE);

		ret = sg_alloc_table_from_pages(sgt, pages, n_pages, 0,
						size_align, GFP_KERNEL);

		if (ret) {
			dev_err(dev, "failed to get alloca sg table\n");
			return -ENOMEM;
		}

		dma_map_sg_attrs(parent, sgt->sgl, sgt->nents,
				 DMA_BIDIRECTIONAL,
				 DMA_ATTR_SKIP_CPU_SYNC);

		dma_addr = sg_dma_address(sgt->sgl);
		smem_dom = iommu_get_domain_for_dev(parent);
		addr = iommu_iova_to_phys(smem_dom, dma_addr);

		if (addr != fd_reserved_smem->base)
			dev_warn(dev,
				 "incorrect pa(%p) from iommu_iova_to_phys, should be %p\n",
				 addr, fd_reserved_smem->base);

		ret = dma_declare_coherent_memory(dev,
						  fd_reserved_smem->base,
						  dma_addr, size_align,
						  DMA_MEMORY_EXCLUSIVE);

		dev_dbg(dev, "Coherent mem base(%p,%p),size(%lx),ret(%d)\n",
			fd_reserved_smem->base, dma_addr, size_align, ret);

		smem_dev->smem_base = fd_reserved_smem->base;
		smem_dev->smem_size = size_align;
		smem_dev->smem_pages = pages;
		smem_dev->num_smem_pages = n_pages;
		smem_dev->smem_dma_base = dma_addr;

		dev_dbg(dev, "smem_dev setting (%p,%lx,%p,%d)\n",
			smem_dev->smem_base, smem_dev->smem_size,
			smem_dev->smem_pages, smem_dev->num_smem_pages);
	}

	ret = mtk_fd_smem_setup_dma_ops(dev, parent);

	return ret;
}

static int __init mtk_fd_smem_dma_setup(struct reserved_mem *rmem)
{
	unsigned long node = rmem->fdt_node;

	if (of_get_flat_dt_prop(node, "reusable", NULL))
		return -EINVAL;

	if (!of_get_flat_dt_prop(node, "no-map", NULL)) {
		pr_err("Reserved memory: regions without no-map are not yet supported\n");
		return -EINVAL;
	}

	fd_reserved_smem = rmem;

	pr_debug("Reserved memory: created DMA memory pool at %pa, size %ld MiB\n",
		 &rmem->base, (unsigned long)rmem->size / SZ_1M);
	return 0;
}

RESERVEDMEM_OF_DECLARE(mtk_fd_smem,
		       "mediatek,reserve-memory-fd_smem",
		       mtk_fd_smem_dma_setup);

MODULE_AUTHOR("Frederic Chen <frederic.chen@mediatek.com>");
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("Mediatek Camera FD shared memory alloc device");

