/*
 * Copyright (c) 2017 Intel Corporation.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License version
 * 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */

#include <linux/types.h>
#include <linux/highmem.h>
#include <linux/huge_mm.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/version.h>
#include <linux/vmalloc.h>
#include "ipu3-css-pool.h"
#include "ipu3-mmu.h"

/*
 * Based on arch/arm64/mm/dma-mapping.c, with simplifications possible due
 * to driver-specific character of this file.
 */

static int dma_direction_to_prot(enum dma_data_direction dir, bool coherent)
{
	int prot = coherent ? IOMMU_CACHE : 0;

	switch (dir) {
	case DMA_BIDIRECTIONAL:
		return prot | IOMMU_READ | IOMMU_WRITE;
	case DMA_TO_DEVICE:
		return prot | IOMMU_READ;
	case DMA_FROM_DEVICE:
		return prot | IOMMU_WRITE;
	default:
		return 0;
	}
}

/*
 * Free a buffer allocated by ipu3_dmamap_alloc_buffer()
 */
static void ipu3_dmamap_free_buffer(struct page **pages,
				   size_t size)
{
	int count = size >> PAGE_SHIFT;

	while (count--)
		__free_page(pages[count]);
	kvfree(pages);
}

/*
 * Based on the implementation of __iommu_dma_alloc_pages()
 * defined in drivers/iommu/dma-iommu.c
 */
static struct page **ipu3_dmamap_alloc_buffer(size_t size,
					      unsigned long order_mask,
					      gfp_t gfp)
{
	struct page **pages;
	unsigned int i = 0, count = size >> PAGE_SHIFT;
	const gfp_t high_order_gfp = __GFP_NOWARN | __GFP_NORETRY;

	/* Allocate mem for array of page ptrs */
	pages = kvmalloc_array(count, sizeof(struct page *), GFP_KERNEL);

	if (!pages)
		return NULL;

	order_mask &= (2U << MAX_ORDER) - 1;
	if (!order_mask)
		return NULL;

	gfp |= __GFP_NOWARN | __GFP_HIGHMEM | __GFP_ZERO;

	while (count) {
		struct page *page = NULL;
		unsigned int order_size;

		for (order_mask &= (2U << __fls(count)) - 1;
		     order_mask; order_mask &= ~order_size) {
			unsigned int order = __fls(order_mask);

			order_size = 1U << order;
			page = alloc_pages((order_mask - order_size) ?
					   gfp | high_order_gfp : gfp, order);
			if (!page)
				continue;
			if (!order)
				break;
			if (!PageCompound(page)) {
				split_page(page, order);
				break;
			} else if (!split_huge_page(page)) {
				break;
			}

			__free_pages(page, order);
		}
		if (!page) {
			ipu3_dmamap_free_buffer(pages, i << PAGE_SHIFT);
			return NULL;
		}
		count -= order_size;
		while (order_size--)
			pages[i++] = page++;
	}

	return pages;
}

/**
 * ipu3_dmamap_alloc - allocate and map a buffer into KVA
 * @dev: struct device pointer
 * @map: struct to store mapping variables
 *
 * Return KVA on success or NULL on failure
 */

void *ipu3_dmamap_alloc(struct device *dev, struct ipu3_css_map *map)
{
	struct ipu3_mmu *mmu = to_ipu3_mmu(dev);
	unsigned int alloc_sizes = mmu->domain->domain.pgsize_bitmap;
	size_t size = map->size;
	struct page **pages;
	struct iova *iova;
	int i, rval;

	if (WARN(!dev, "cannot create IOMMU mapping for unknown device\n"))
		return NULL;

	size = PAGE_ALIGN(size);

	dev_dbg(dev, "%s: allocating %zu\n", __func__, size);

	iova = alloc_iova(&mmu->iova_domain, size >> PAGE_SHIFT,
			dma_get_mask(dev) >> PAGE_SHIFT, 0);
	if (!iova)
		return NULL;

	pages = ipu3_dmamap_alloc_buffer(size, alloc_sizes >> PAGE_SHIFT,
					 GFP_KERNEL);
	if (!pages)
		goto out_free_iova;

	/* Call IOMMU driver to setup pgt */
	for (i = 0; iova->pfn_lo + i <= iova->pfn_hi; i++) {
		rval = iommu_map(&mmu->domain->domain,/* iommu domain */
				 (iova->pfn_lo + i) << PAGE_SHIFT,
				 page_to_phys(pages[i]), PAGE_SIZE, 0);
		if (rval)
			goto out_unmap;
	}
	/* Now grab a virtual region */
	map->vma = __get_vm_area(size, VM_USERMAP, VMALLOC_START, VMALLOC_END);
	if (!map->vma)
		goto out_unmap;

	map->vma->pages = pages;
	/* And map it in KVA */
	if (map_vm_area(map->vma, PAGE_KERNEL, pages))
		goto out_vunmap;

	map->daddr = iova->pfn_lo << PAGE_SHIFT;

	dev_dbg(dev, "%s: allocated %zu @ IOVA %pad @ VA %p\n",
		__func__, size, &map->daddr, map->vma->addr);

	return map->vma->addr;

out_vunmap:
	vunmap(map->vma->addr);

out_unmap:
	ipu3_dmamap_free_buffer(pages, size);
	for (i--; i >= 0; i--) {
		iommu_unmap(&mmu->domain->domain,
			    (iova->pfn_lo + i) << PAGE_SHIFT,
			    PAGE_SIZE);
	}
	map->vma = NULL;

out_free_iova:
	__free_iova(&mmu->iova_domain, iova);

	return NULL;
}
EXPORT_SYMBOL_GPL(ipu3_dmamap_alloc);

/*
 * Counterpart of ipu3_dmamap_alloc
 */
void ipu3_dmamap_free(struct device *dev, struct ipu3_css_map *map)
{
	struct ipu3_mmu *mmu = to_ipu3_mmu(dev);
	struct iova *iova = find_iova(&mmu->iova_domain,
				      map->daddr >> PAGE_SHIFT);
	struct vm_struct *area = map->vma;

	if (WARN_ON(!area) || WARN_ON(!iova))
		return;

	if (WARN_ON(!area->pages))
		return;

	map->size = PAGE_ALIGN(map->size);

	dev_dbg(dev, "%s: freeing %zu @ IOVA %pad @ VA %p\n",
		__func__, map->size, &map->daddr, map->vaddr);

	iommu_unmap(&mmu->domain->domain, iova->pfn_lo << PAGE_SHIFT,
		(iova->pfn_hi - iova->pfn_lo + 1) << PAGE_SHIFT);

	__free_iova(&mmu->iova_domain, iova);

	ipu3_dmamap_free_buffer(area->pages, map->size);

	vunmap(map->vaddr);
}
EXPORT_SYMBOL_GPL(ipu3_dmamap_free);

void ipu3_dmamap_unmap_sg(struct device *dev, struct scatterlist *sglist,
				 int nents)
{
	struct ipu3_mmu *mmu = to_ipu3_mmu(dev);
	struct iova *iova = find_iova(&mmu->iova_domain,
					sg_dma_address(sglist) >> PAGE_SHIFT);

	if (!nents || WARN_ON(!iova))
		return;

	iommu_unmap(&mmu->domain->domain, iova->pfn_lo << PAGE_SHIFT,
			(iova->pfn_hi - iova->pfn_lo + 1) << PAGE_SHIFT);

	__free_iova(&mmu->iova_domain, iova);
}
EXPORT_SYMBOL_GPL(ipu3_dmamap_unmap_sg);

int ipu3_dmamap_map_sg(struct device *dev, struct scatterlist *sglist,
			      int nents, enum dma_data_direction dir)
{
	struct ipu3_mmu *mmu = to_ipu3_mmu(dev);
	struct scatterlist *sg;
	struct iova *iova;
	size_t size = 0;
	uint32_t iova_addr;
	int i;

	for_each_sg(sglist, sg, nents, i)
		size += PAGE_ALIGN(sg->length) >> PAGE_SHIFT;

	dev_dbg(dev, "dmamap: mapping sg %d entries, %zu pages\n", nents, size);

	iova = alloc_iova(&mmu->iova_domain, size,
			  dma_get_mask(dev) >> PAGE_SHIFT, 0);
	if (!iova)
		return -ENOMEM;

	dev_dbg(dev, "dmamap: iova low pfn %lu, high pfn %lu\n", iova->pfn_lo,
		iova->pfn_hi);

	iova_addr = iova->pfn_lo;

	for_each_sg(sglist, sg, nents, i) {
		sg_dma_address(sg) = iova_addr << PAGE_SHIFT;
#ifdef CONFIG_NEED_SG_DMA_LENGTH
		sg_dma_len(sg) = sg->length;
#endif /* CONFIG_NEED_SG_DMA_LENGTH */
		sg->length = PAGE_ALIGN(sg->length);
		iova_addr += sg->length >> PAGE_SHIFT;
	}

	if (iommu_map_sg(&mmu->domain->domain,
		iova_dma_addr(&mmu->iova_domain, iova),
		sglist, nents, dma_direction_to_prot(dir, true)) < size)
		goto out_fail;

	return nents;

out_fail:
	__free_iova(&mmu->iova_domain, iova);

	return 0;
}
EXPORT_SYMBOL_GPL(ipu3_dmamap_map_sg);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("IPU3 DMA mapping support");
