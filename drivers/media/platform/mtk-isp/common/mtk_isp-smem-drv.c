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
#include <linux/pm_runtime.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/of_platform.h>
#include <linux/of_reserved_mem.h>
#include <linux/dma-contiguous.h>
#include <linux/cma.h>
#include <linux/memblock.h>
#include <linux/platform_device.h>
#include <linux/dma-mapping.h>
#include <linux/slab.h>
#include <linux/err.h>
#include <asm/dma-contiguous.h>
#include <linux/iommu.h>
#include <linux/cma.h>


#define MTK_ISP_SMEM_DEV_NAME			"MTK-ISP-SMEM"

struct mtk_isp_smem_drv {
	struct platform_device *pdev;
	struct sg_table sgt;
	struct page **smem_pages;
	int num_smem_pages;
	phys_addr_t smem_base;
	dma_addr_t smem_dma_base;
	int smem_size;
};

/* Recored the allocated CMA buffer */
struct mtk_isp_smem_dma_buffer {
	struct list_head list;
	unsigned long size;
	dma_addr_t dma;
	void *virt;
};

static struct cma *mtk_isp_smem_cam_area;
static struct reserved_mem *isp_reserved_smem;

static int mtk_isp_smem_setup_dma_ops(struct device *smem_dev,
	const struct dma_map_ops *smem_ops);

/* Default dma_map_ops of iommu dones't support */
/* CMA in Kernel 4.4 so I have to replace the following */
/* ops to allocate continuous physical address for */
/* ISP and coprossor's shared memory */

/* We are still testing the driver with internal android */
/* device and kernel 4.4. The MTK only codes */
/* are wrapped by MTK_INTERNAL_PHONE_VERIFICATION and */
/* will be removed after we migrate to kernel 4.14 and */
/* chrome environment */
#ifdef MTK_INTERNAL_PHONE_VERIFICATION
static int mtk_isp_smem_mmap_attrs(struct device *dev,
	struct vm_area_struct *vma,
	void *cpu_addr, dma_addr_t dma_addr, size_t size,
	struct dma_attrs *attrs);
static void mtk_isp_smem_free_attrs(struct device *dev,
	size_t size, void *cpu_addr,
	dma_addr_t handle, struct dma_attrs *attrs);
static void *mtk_isp_smem_alloc_attrs(struct device *dev,
	size_t size, dma_addr_t *handle,
	gfp_t gfp, struct dma_attrs *attrs);
static ssize_t mtk_isp_smem_dma_write_test(struct device *smem_dev,
	long size_kb);
static int mtk_isp_smem_get_sgtable(struct device *dev,
	struct sg_table *sgt,
	void *cpu_addr, dma_addr_t dma_addr,
	size_t size, struct dma_attrs *attrs);
static const struct dma_map_ops smem_dma_ops = {
	.alloc = mtk_isp_smem_alloc_attrs,
	.free = mtk_isp_smem_free_attrs,
	.mmap = mtk_isp_smem_mmap_attrs,
	.get_sgtable = mtk_isp_smem_get_sgtable,
};
#else
static int mtk_isp_smem_get_sgtable(struct device *dev,
	struct sg_table *sgt,
	void *cpu_addr, dma_addr_t dma_addr,
	size_t size, unsigned long attrs);
static const struct dma_map_ops smem_dma_ops = {
	.get_sgtable = mtk_isp_smem_get_sgtable,
};
#endif /* MTK_INTERNAL_PHONE_VERIFICATION */

static int mtk_isp_smem_init(
	struct mtk_isp_smem_drv **mtk_isp_smem_drv_out,
	struct platform_device *pdev)
{
	struct mtk_isp_smem_drv *isp_sys = NULL;
	struct device *dev = &pdev->dev;

	isp_sys = devm_kzalloc(dev,
		sizeof(*isp_sys), GFP_KERNEL);

	isp_sys->pdev = pdev;

	*mtk_isp_smem_drv_out = isp_sys;

	return 0;
}

static int mtk_isp_smem_drv_probe(struct platform_device *pdev)
{
	struct mtk_isp_smem_drv *smem_drv = NULL;
	int r = 0;
	struct device *dev = &pdev->dev;

	dev_info(dev, "probe mtk_isp_smem_drv\n");

	r = mtk_isp_smem_init(&smem_drv, pdev);

	if (smem_drv == NULL)
		return -ENOMEM;

	/* Put the instance of the ISP system to the driver data */
	dev_set_drvdata(dev, smem_drv);

	if (mtk_isp_smem_cam_area) {
		dev_dbg(dev, "register CAM with dev_set_cma_area\n");
		dev_set_cma_area(dev, mtk_isp_smem_cam_area);
		smem_drv->smem_base = cma_get_base(mtk_isp_smem_cam_area);
		smem_drv->smem_size = cma_get_size(mtk_isp_smem_cam_area);
	} else {
		dev_dbg(dev, "No cma area initialized\n");
		if (isp_reserved_smem) {
			dma_addr_t dma_addr;
			phys_addr_t addr;
			struct iommu_domain *smem_dom;
			int i = 0;
			int size_align = 0;
			struct page **pages = NULL;
			int n_pages = 0;
			struct sg_table *sgt = &smem_drv->sgt;

			size_align = round_down(isp_reserved_smem->size,
				PAGE_SIZE);
			n_pages = size_align >> PAGE_SHIFT;

			pages = kmalloc_array(n_pages, sizeof(struct page *),
				GFP_KERNEL);
			if (!pages)
				return -ENOMEM;

			for (i = 0; i < n_pages; i++)
				pages[i] = phys_to_page(isp_reserved_smem->base
					+ i * PAGE_SIZE);

			r = sg_alloc_table_from_pages(sgt,
				pages, n_pages,
				0, size_align, GFP_KERNEL);

			if (r) {
				dev_err(dev, "failed to get alloca sg table\n");
				return -ENOMEM;
			}

			dma_map_sg_attrs(dev, sgt->sgl, sgt->nents,
					 DMA_BIDIRECTIONAL,
					 DMA_ATTR_SKIP_CPU_SYNC);
			dma_addr = sg_dma_address(sgt->sgl);
			smem_dom =	iommu_get_domain_for_dev(dev);
			addr = iommu_iova_to_phys(smem_dom, dma_addr);

			if (addr != isp_reserved_smem->base)
				dev_err(dev,
				"incorrect pa(%llx) from iommu_iova_to_phys, should be %llx\n",
				(unsigned long long)addr,
				(unsigned long long)isp_reserved_smem->base);

			r = dma_declare_coherent_memory(dev,
				isp_reserved_smem->base,
				dma_addr, size_align, DMA_MEMORY_EXCLUSIVE);

			dev_dbg(dev,
				"Coherent mem base(%llx,%llx),size(%lx),ret(%d)\n",
				isp_reserved_smem->base,
				dma_addr, size_align, r);

			smem_drv->smem_base = isp_reserved_smem->base;
			smem_drv->smem_size = size_align;
			smem_drv->smem_pages = pages;
			smem_drv->num_smem_pages = n_pages;
			smem_drv->smem_dma_base = dma_addr;

			dev_dbg(dev, "smem_drv setting (%llx,%lx,%llx,%d)\n",
				smem_drv->smem_base, smem_drv->smem_size,
				(unsigned long long)smem_drv->smem_pages,
				smem_drv->num_smem_pages);

		}
	}


	r = mtk_isp_smem_setup_dma_ops(dev, &smem_dma_ops);

#ifdef MTK_INTERNAL_PHONE_VERIFICATION
	if (mtk_isp_smem_dma_write_test(dev, 1) > 0)
		dev_info(dev, "dma alloc self-test success\n");
	else
		dev_warn(dev, "dma alloc self-test failed\n");
#endif

	return r;

}


phys_addr_t mtk_isp_smem_iova_to_phys(struct device *dev,
	dma_addr_t iova)
{
		struct iommu_domain *smem_dom;
		phys_addr_t addr;
		phys_addr_t limit;
		struct mtk_isp_smem_drv *smem_dev =
			dev_get_drvdata(dev);

		if (smem_dev == NULL)
			return 0;

		smem_dom =	iommu_get_domain_for_dev(dev);

		if (smem_dom == NULL)
			return 0;

		addr = iommu_iova_to_phys(smem_dom, iova);

		limit = smem_dev->smem_base + smem_dev->smem_size;

		if (addr < smem_dev->smem_base || addr >= limit) {
			dev_err(dev,
				"Unexpected smem paddr %pa (must >= %pa and <%pa)\n",
				&addr, &smem_dev->smem_base, &limit);
			return 0;
		}
		dev_dbg(dev, "Pa verifcation pass: %pa(>=%pa, <%pa\n",
				&addr, &smem_dev->smem_base, &limit);
		return addr;

}

static int mtk_isp_smem_drv_remove(struct platform_device *pdev)
{
	struct mtk_isp_smem_drv *smem_drv =
		dev_get_drvdata(&pdev->dev);

	kfree(smem_drv->smem_pages);
	return 0;
}

static int mtk_isp_smem_drv_suspend(struct device *dev)
{
	return 0;
}

static int mtk_isp_smem_drv_resume(struct device *dev)
{
	return 0;
}

static int mtk_isp_smem_drv_dummy_cb(struct device *dev)
{
	return 0;
}


static const struct dev_pm_ops mtk_isp_smem_drv_pm_ops = {
	SET_RUNTIME_PM_OPS(&mtk_isp_smem_drv_dummy_cb,
		&mtk_isp_smem_drv_dummy_cb, NULL)
	SET_SYSTEM_SLEEP_PM_OPS
		(&mtk_isp_smem_drv_suspend, &mtk_isp_smem_drv_resume)
};

static const struct of_device_id mtk_isp_smem_drv_of_match[] = {
	{
	 .compatible = "mediatek,isp_smem",
	 },
	{},
};

MODULE_DEVICE_TABLE(of, mtk_isp_smem_drv_of_match);

static struct platform_driver mtk_isp_smem_driver = {
	.probe = mtk_isp_smem_drv_probe,
	.remove = mtk_isp_smem_drv_remove,
	.driver = {
			.name = MTK_ISP_SMEM_DEV_NAME,
			.of_match_table =
				of_match_ptr(mtk_isp_smem_drv_of_match),
			.pm = &mtk_isp_smem_drv_pm_ops,
			},
};

#ifdef CONFIG_VIDEO_MEDIATEK_ISP_SMEM_CMA
static int __init mtk_isp_smem_cma_setup(struct reserved_mem
	*rmem)
{
	int err;
	struct cma *cma;
	phys_addr_t alignment;
	phys_addr_t start;
	phys_addr_t end;

	phys_addr_t cma_size = 1024 * 1024 * 50;
	int is_region_reserved = 0;

	pr_debug("V4L2 reserved memory init base: %llx, size: %lld\n",
			rmem->base, rmem->size);

	/* I use dma_declare_contiguous and the memory blcok */
	/* will be reserved by this function. */
	is_region_reserved =
		memblock_is_region_reserved(rmem->base, rmem->size);

	if (is_region_reserved) {
		pr_warn("The memblock is already reserved base(%llx), size(%llx)\n",
			rmem->base, rmem->size);
	}

	/* Align for CMA allocator */
	alignment = PAGE_SIZE << max(MAX_ORDER - 1, pageblock_order);
	start = ALIGN(rmem->base, alignment);
	cma_size = ALIGN(cma_size, alignment);
	end = start + cma_size;

	pr_debug("Reserve mem in DTS - [%pa - %pa]\n", &rmem->base, &end);
	pr_debug("Aligned reserved mem pass to cma init - [%pa - %pa]\n",
		&start, &end);

	if (is_region_reserved) {
		if (start < rmem->base) {
			pr_warn("Reserve fail due to insufficient memory\n");
			pr_warn("Reserve mem in DTS - [%pa - %pa]\n",
				&rmem->base, &end);
			pr_warn("Aligned reserved mem pass to cma init - [%pa - %pa]\n",
			&start, &end);
			return -ENOMEM;
		}

		/* If the memory region is alread reserved, */
		/* try to init the CAM */

#ifdef MTK_INTERNAL_PHONE_VERIFICATION
		err = cma_init_reserved_mem(start,
			cma_size, 0, &cma);
#else /* MTK_INTERNAL_PHONE_VERIFICATION */
		err = cma_init_reserved_mem(start,
			cma_size, 0, rmem->name, &cma);
#endif /*MTK_INTERNAL_PHONE_VERIFICATION*/


		if (err) {
			pr_warn("cma_init_reserved_mem failed ret: %d\n",  err);
			return err;
		}

			dma_contiguous_early_fixup(start, cma_size);

		if (rmem->size > 0) {
			memblock_free(rmem->base, rmem->size);
			memblock_add(rmem->base, rmem->size);
		}

	} else {
		/* use dma_contiguous_reserve_area to reserve the region */
		/* before init CMA */
		pr_debug("Call dma_contiguous_reserve_area: start");
		err = dma_contiguous_reserve_area(cma_size,
			rmem->base, rmem->base + rmem->size,
			&cma, true);
		if (err) {
			pr_err("dma_contiguous_reserve_area failed (%d)\n",
				err);
			return err;
		}
		pr_debug("Call dma_contiguous_reserve_area: pass");
	}

	mtk_isp_smem_cam_area = cma;
	pr_debug("Reserved memory: private CMA for ISP v4l2 at %pa, size %ld MiB\n",
		&rmem->base, (unsigned long)cma_size/SZ_1M);
	return 0;
}

RESERVEDMEM_OF_DECLARE(isp_v4l2_smem,
	"mediatek,reserve-memory-isp_smem",
	mtk_isp_smem_cma_setup);

#else /*#ifdef CONFIG_VIDEO_MEDIATEK_ISP_SMEM_CMA*/

static int __init mtk_isp_smem_dma_setup(struct reserved_mem
	*rmem)
{
	unsigned long node = rmem->fdt_node;

	if (of_get_flat_dt_prop(node, "reusable", NULL))
		return -EINVAL;

	if (!of_get_flat_dt_prop(node, "no-map", NULL)) {
		pr_err("Reserved memory: regions without no-map are not yet supported\n");
		return -EINVAL;
	}

	isp_reserved_smem = rmem;

	pr_debug("Reserved memory: created DMA memory pool at %pa, size %ld MiB\n",
		&rmem->base, (unsigned long)rmem->size / SZ_1M);
	return 0;

}
RESERVEDMEM_OF_DECLARE(isp_v4l2_smem,
	"mediatek,reserve-memory-isp_smem",
	mtk_isp_smem_dma_setup);

#endif /*#ifdef CONFIG_VIDEO_MEDIATEK_ISP_SMEM_CMA*/

int __init mtk_isp_smem_drv_init(void)
{
	int ret = 0;

	pr_debug("platform_driver_register: mtk_isp_smem_driver\n");
	ret = platform_driver_register(&mtk_isp_smem_driver);

	if (ret)
		pr_warn("isp smem drv init failed, driver didn't probe\n");

	return ret;
}
subsys_initcall(mtk_isp_smem_drv_init);

void __exit mtk_isp_smem_drv_ext(void)
{
	platform_driver_unregister(&mtk_isp_smem_driver);
}
module_exit(mtk_isp_smem_drv_ext);

#ifdef MTK_INTERNAL_PHONE_VERIFICATION

#include <linux/gfp.h>
#include <linux/acpi.h>
#include <linux/export.h>
#include <linux/slab.h>
#include <linux/genalloc.h>
#include <linux/dma-mapping.h>
#include <linux/dma-contiguous.h>
#include <linux/vmalloc.h>
#include <linux/swiotlb.h>
#include <linux/dma-iommu.h>
#include <linux/platform_device.h>
#include <linux/amba/bus.h>
#include <asm/cacheflush.h>
#include "scp_helper.h"
#include <mt_emi_api.h>


void mtk_isp_smem_enable_mpu(struct device *dev)
{
	struct cma *smem_cma = NULL;
	phys_addr_t cma_base;
	phys_addr_t cma_limit;
	struct emi_region_info_t region_info;

	smem_cma = dev_get_cma_area(dev);

	if (smem_cma == NULL) {
		pr_err("set_isp_smem_mpu need CMA\n");
		return;
	}
	cma_base = cma_get_base(smem_cma);
	cma_limit = cma_base + cma_get_size(smem_cma);

	region_info.start = cma_base;
	region_info.end = cma_limit - 0x1;
	/* For open MM development, we can use 28 or 29 */
	region_info.region = 28;
	SET_ACCESS_PERMISSION(region_info.apc, UNLOCK,
		FORBIDDEN, FORBIDDEN, FORBIDDEN, FORBIDDEN,
		FORBIDDEN, FORBIDDEN, FORBIDDEN, FORBIDDEN,
		FORBIDDEN, FORBIDDEN, FORBIDDEN, NO_PROTECTION,
		NO_PROTECTION, FORBIDDEN, FORBIDDEN, NO_PROTECTION);
	emi_mpu_set_protection(&region_info);
	dev_dbg(dev, "Start protect ISP SMEM Share region<%d:%08llx:%08llx>\n",
			region_info.region, region_info.start, region_info.end);
}

static pgprot_t __get_dma_pgprot(struct dma_attrs *attrs, pgprot_t prot,
				 bool coherent)
{
	if (!coherent || dma_get_attr(DMA_ATTR_WRITE_COMBINE, attrs))
		return pgprot_writecombine(prot);
	return prot;
}

static void *mtk_isp_smem_alloc_attrs(struct device *dev, size_t size,
				 dma_addr_t *handle, gfp_t gfp,
				 struct dma_attrs *attrs)
{
	bool coherent = is_device_dma_coherent(dev);
	int ioprot = dma_direction_to_prot(DMA_BIDIRECTIONAL, coherent);
	size_t iosize = size;
	void *addr;

	pr_debug(__func__ "alloc %zu\n", size);
	if (WARN(!dev, "cannot create IOMMU mapping for unknown device\n"))
		return NULL;


	size = PAGE_ALIGN(size);

	/*
	 * Some drivers rely on this, and we probably don't want the
	 * possibility of stale kernel data being read by devices anyway.
	 */
	gfp |= __GFP_ZERO;

	if (!gfpflags_allow_blocking(gfp)) {
		pr_err(__func__ "needs ___GFP_DIRECT_RECLAIM:%zu\n", size);
	} else if (dev_get_cma_area(dev)) {
		pgprot_t prot = __get_dma_pgprot(attrs, PAGE_KERNEL, coherent);
		struct page *page;

		page = dma_alloc_from_contiguous(dev, size >> PAGE_SHIFT,
						 get_order(size));
		if (!page)
			return NULL;

		*handle = iommu_dma_map_page(dev, page, 0, iosize, ioprot);
		if (iommu_dma_mapping_error(dev, *handle)) {
			dma_release_from_contiguous(dev, page,
				size >> PAGE_SHIFT);
			return NULL;
		}
		if (!coherent) {
			void *addr = page_address(page);

			__dma_flush_range(addr, addr + iosize);
			pr_debug("__dma_flush_area: %llx, %lld\n",
				(unsigned long long)addr,
				(unsigned long long)(addr + iosize));
		}

		addr = dma_common_contiguous_remap(page, size, VM_USERMAP,
			prot, __builtin_return_address(0));
		if (!addr) {
			iommu_dma_unmap_page(dev,
				*handle, iosize, 0, attrs);
			dma_release_from_contiguous(dev,
				page, size >> PAGE_SHIFT);
		}
	} else {
		pr_err(__func__ "need a CMA for dma memory allocation\n");
		return NULL;
	}
	return addr;
}

static void mtk_isp_smem_free_attrs(struct device *dev,
	size_t size, void *cpu_addr,
	dma_addr_t handle, struct dma_attrs *attrs)
{
	size_t iosize = size;

	size = PAGE_ALIGN(size);

	if (dev_get_cma_area(dev)) {
		struct page *page = vmalloc_to_page(cpu_addr);

		iommu_dma_unmap_page(dev, handle, iosize, 0, attrs);
		dma_release_from_contiguous(dev, page, size >> PAGE_SHIFT);
		dma_common_free_remap(cpu_addr, size, VM_USERMAP);
	} else {
		pr_err("mtk_isp_smem need a CMA for dma memory allocation\n");
	}
}

static int __swiotlb_mmap_pfn(struct vm_area_struct *vma,
						unsigned long pfn, size_t size)
{
	int ret = -ENXIO;
	unsigned long nr_vma_pages = (vma->vm_end - vma->vm_start) >>
					PAGE_SHIFT;
	unsigned long nr_pages = PAGE_ALIGN(size) >> PAGE_SHIFT;
	unsigned long off = vma->vm_pgoff;

	if (off < nr_pages && nr_vma_pages <= (nr_pages - off)) {
		ret = remap_pfn_range(vma,
			vma->vm_start, pfn + off,
			vma->vm_end - vma->vm_start,
			vma->vm_page_prot);
	}

	return ret;
}


static int mtk_isp_smem_mmap_attrs(struct device *dev,
	struct vm_area_struct *vma,
	void *cpu_addr, dma_addr_t dma_addr, size_t size,
	struct dma_attrs *attrs)
{
	int ret;

	vma->vm_page_prot = __get_dma_pgprot(attrs,
		vma->vm_page_prot,
		is_device_dma_coherent(dev));

	if (dma_mmap_from_coherent(dev, vma, cpu_addr, size, &ret))
		return ret;

	if (dev_get_cma_area(dev)) {
		unsigned long pfn = vmalloc_to_pfn(cpu_addr);

		return __swiotlb_mmap_pfn(vma, pfn, size);
	}

	pr_err("mtk_isp_smem need a CMA for dma memory allocation\n");
	return -ENXIO;
}


static int mtk_isp_smem_get_sgtable(struct device *dev,
	struct sg_table *sgt,
	void *cpu_addr, dma_addr_t dma_addr,
	size_t size, struct dma_attrs *attrs)
{
	if (dev_get_cma_area(dev)) {
		int ret = 0;
		struct page *page = NULL;

		page = vmalloc_to_page(cpu_addr);
		ret = sg_alloc_table(sgt, 1, GFP_KERNEL);

		if (!ret)
			sg_set_page(sgt->sgl, page, PAGE_ALIGN(size), 0);

		return ret;
	}
	pr_err("mtk_isp_smem need a CMA for dma memory allocation\n");
	return -ENXIO;
}

static int mtk_isp_smem_setup_dma_ops(struct device *smem_dev,
	const struct dma_map_ops *smem_ops)
{
	const struct dma_map_ops *default_ops = smem_dev->archdata.dma_ops;

	if (!default_ops) {
		pr_err("smem need the defulat iommu_ops to be set but it is NULL now\n");
		return -EINVAL;
	}

	*smem_ops = *default_ops;

	smem_ops->alloc = mtk_isp_smem_alloc_attrs;
	smem_ops->free = mtk_isp_smem_free_attrs;
	smem_ops->mmap = mtk_isp_smem_mmap_attrs;
	smem_ops->get_sgtable = mtk_isp_smem_get_sgtable;

	smem_dev->archdata.dma_ops = smem_ops;

	return 0;
}

/* Self-test to check if the CMA allocation works */
static ssize_t mtk_isp_smem_dma_write_test(struct device *smem_dev,
	long size_kb)
{
	struct mtk_isp_smem_dma_buffer *alloc;

	alloc = kmalloc(sizeof(*alloc), GFP_KERNEL);
	if (!alloc)
		return -ENOMEM;

	alloc->size = size_kb;

	if (alloc->size > (ULONG_MAX << PAGE_SHIFT))
		return -EOVERFLOW;

	alloc->size *= SZ_1K;
	dev_info(smem_dev, "alloc by dma_alloc_coherent\n");
	alloc->virt = dma_alloc_coherent(smem_dev, alloc->size,
		&alloc->dma, GFP_KERNEL);

	if (alloc->virt != NULL) {
		dev_dbg(smem_dev,
			"allocated at virtual address: 0x%p,DMA address: 0x%p size:%luKiB\n",
			alloc->virt, (void *)alloc->dma, alloc->size / SZ_1K);

		dma_free_coherent(smem_dev, alloc->size,
				alloc->virt, alloc->dma);
		dev_dbg(smem_dev,
			"release at virtual address: 0x%p,DMA address: 0x%p size:%luKiB\n",
			alloc->virt, (void *)alloc->dma, alloc->size / SZ_1K);
		return size_kb;
	}

	dev_err(smem_dev, "dma_alloc_coherent failed: no va\n");
	kfree(alloc);
	return -ENOSPC;
}
#else

static int mtk_isp_smem_get_sgtable(struct device *dev,
	struct sg_table *sgt,
	void *cpu_addr, dma_addr_t dma_addr,
	size_t size, unsigned long attrs)
{
	struct mtk_isp_smem_drv *smem_dev = dev_get_drvdata(dev);
	int n_pages_align = 0;
	int size_align = 0;
	int page_start = 0;
	unsigned long long offset_p = 0;
	unsigned long long offset_d = 0;

	phys_addr_t paddr = mtk_isp_smem_iova_to_phys(dev, dma_addr);

	offset_d = (unsigned long long)dma_addr -
		(unsigned long long)smem_dev->smem_dma_base;

	offset_p = (unsigned long long)paddr -
		(unsigned long long)smem_dev->smem_base;

	dev_dbg(dev, "%s:dma_addr:%llx,cpu_addr:%llx,pa:%llx,size:%d\n",
		__func__,
		(unsigned long long)dma_addr,
		(unsigned long long)cpu_addr,
		(unsigned long long)paddr,
		size
		);

	dev_dbg(dev, "%s:offset p:%llx,offset d:%llx\n",
		__func__,
		(unsigned long long)offset_p,
		(unsigned long long)offset_d
		);

	size_align = round_up(size, PAGE_SIZE);
	n_pages_align = size_align >> PAGE_SHIFT;
	page_start = offset_p >> PAGE_SHIFT;

	dev_dbg(dev,
		"%s:page idx:%d,page pa:%llx,pa:%llx, aligned size:%d\n",
		__func__,
		page_start,
		(unsigned long long)page_to_phys(*(smem_dev->smem_pages
			+ page_start)),
		(unsigned long long)paddr,
		size_align
		);

	if (!smem_dev) {
		dev_err(dev, "can't get sgtable from smem_dev\n");
		return -EINVAL;
	}

	dev_dbg(dev, "get sgt of the smem: %d pages\n", n_pages_align);

	return sg_alloc_table_from_pages(sgt,
		smem_dev->smem_pages + page_start,
		n_pages_align,
		0, size_align, GFP_KERNEL);
}

static int mtk_isp_smem_setup_dma_ops(struct device *smem_dev,
	const struct dma_map_ops *smem_ops)
{
	if (!smem_dev->dma_ops)
		return -EINVAL;

	memcpy((void *)smem_ops, smem_dev->dma_ops, sizeof(*smem_ops));

	((struct dma_map_ops *)smem_ops)->get_sgtable
		= mtk_isp_smem_get_sgtable;

	smem_dev->dma_ops = smem_ops;

	return 0;
}

void mtk_isp_smem_enable_mpu(struct device *smem_dev)
{
		pr_warn("MPU enabling func is not ready now\n");
}
#endif /* MTK_INTERNAL_PHONE_VERIFICATION */

MODULE_AUTHOR("Frederic Chen <frederic.chen@mediatek.com>");
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("Mediatek ISP V4L2 shared memory driver");
