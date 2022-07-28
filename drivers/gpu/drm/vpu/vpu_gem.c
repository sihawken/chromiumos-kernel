// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright © 2020-2022 Intel Corporation
 */

#include <linux/dma-buf.h>
#include <linux/highmem.h>
#include <linux/module.h>
#include <linux/set_memory.h>
#include <linux/xarray.h>

#include <drm/drm_cache.h>
#include <drm/drm_debugfs.h>
#include <drm/drm_file.h>
#include <drm/drm_utils.h>

#include "vpu_drv.h"
#include "vpu_gem.h"
#include "vpu_hw.h"
#include "vpu_mmu.h"
#include "vpu_mmu_context.h"

MODULE_IMPORT_NS(DMA_BUF);

static const struct drm_gem_object_funcs vpu_gem_funcs;

static int __must_check prime_alloc_pages_locked(struct vpu_bo *bo)
{
	/* Pages are managed by the underlying dma-buf */
	return 0;
}

static void prime_free_pages_locked(struct vpu_bo *bo)
{
	/* Pages are managed by the underlying dma-buf */
}

static int prime_map_pages_locked(struct vpu_bo *bo)
{
	struct vpu_device *vdev = vpu_bo_to_vdev(bo);
	struct sg_table *sgt;

	WARN_ON(!bo->base.import_attach);

	sgt = dma_buf_map_attachment(bo->base.import_attach, DMA_BIDIRECTIONAL);
	if (IS_ERR(sgt)) {
		vpu_err(vdev, "Failed to map attachment: %ld\n", PTR_ERR(sgt));
		return PTR_ERR(sgt);
	}

	bo->sgt = sgt;
	return 0;
}

static void prime_unmap_pages_locked(struct vpu_bo *bo)
{
	WARN_ON(!bo->base.import_attach);

	dma_buf_unmap_attachment(bo->base.import_attach, bo->sgt, DMA_BIDIRECTIONAL);
	bo->sgt = NULL;
}

static const struct vpu_bo_ops prime_ops = {
	.type = VPU_BO_TYPE_PRIME,
	.name = "prime",
	.alloc_pages = prime_alloc_pages_locked,
	.free_pages = prime_free_pages_locked,
	.map_pages = prime_map_pages_locked,
	.unmap_pages = prime_unmap_pages_locked,
};

static int __must_check shmem_alloc_pages_locked(struct vpu_bo *bo)
{
	int npages = bo->base.size >> PAGE_SHIFT;
	struct page **pages;

	pages = drm_gem_get_pages(&bo->base);
	if (IS_ERR(pages))
		return PTR_ERR(pages);

	if (!vpu_bo_is_cached(bo))
		set_pages_array_uc(pages, npages);

	bo->pages = pages;
	return 0;
}

static void shmem_free_pages_locked(struct vpu_bo *bo)
{
	if (!vpu_bo_is_cached(bo))
		set_pages_array_wb(bo->pages, bo->base.size >> PAGE_SHIFT);

	drm_gem_put_pages(&bo->base, bo->pages, true, false);
	bo->pages = NULL;
}

static int vpu_bo_map_pages_locked(struct vpu_bo *bo)
{
	int npages = bo->base.size >> PAGE_SHIFT;
	struct vpu_device *vdev = vpu_bo_to_vdev(bo);
	struct sg_table *sgt;
	int ret;

	sgt = drm_prime_pages_to_sg(&vdev->drm, bo->pages, npages);
	if (IS_ERR(sgt)) {
		vpu_err(vdev, "Failed to allocate sgtable\n");
		return PTR_ERR(sgt);
	}

	ret = dma_map_sgtable(vdev->drm.dev, sgt, DMA_BIDIRECTIONAL, 0);
	if (ret) {
		vpu_err(vdev, "Failed to map BO in IOMMU: %d\n", ret);
		goto err_free_sgt;
	}

	bo->sgt = sgt;
	return 0;

err_free_sgt:
	kfree(sgt);
	return ret;
}

static void vpu_bo_unmap_pages_locked(struct vpu_bo *bo)
{
	struct vpu_device *vdev = vpu_bo_to_vdev(bo);

	dma_unmap_sgtable(vdev->drm.dev, bo->sgt, DMA_BIDIRECTIONAL, 0);
	sg_free_table(bo->sgt);
	kfree(bo->sgt);
	bo->sgt = NULL;
}

static const struct vpu_bo_ops shmem_ops = {
	.type = VPU_BO_TYPE_SHMEM,
	.name = "shmem",
	.alloc_pages = shmem_alloc_pages_locked,
	.free_pages = shmem_free_pages_locked,
	.map_pages = vpu_bo_map_pages_locked,
	.unmap_pages = vpu_bo_unmap_pages_locked,
};

static int __must_check userptr_alloc_pages_locked(struct vpu_bo *bo)
{
	unsigned int npages = bo->base.size >> PAGE_SHIFT;
	struct page **pages;
	int ret;

	pages = kvmalloc_array(npages, sizeof(*bo->pages), GFP_KERNEL);
	if (!pages)
		return -ENOMEM;

	ret = pin_user_pages(bo->user_ptr & PAGE_MASK, npages,
			     FOLL_FORCE | FOLL_WRITE | FOLL_LONGTERM, pages, NULL);
	if (ret != npages) {
		if (ret > 0)
			goto err_unpin_pages;
		goto err_free_pages;
	}

	bo->pages = pages;
	return 0;

err_unpin_pages:
	unpin_user_pages(pages, ret);
err_free_pages:
	kvfree(pages);
	return ret;
}

static void userptr_free_pages_locked(struct vpu_bo *bo)
{
	unpin_user_pages(bo->pages, bo->base.size >> PAGE_SHIFT);
	kvfree(bo->pages);
	bo->pages = NULL;
}

static const struct vpu_bo_ops userptr_ops = {
	.type = VPU_BO_TYPE_USERPTR,
	.name = "userptr",
	.alloc_pages = userptr_alloc_pages_locked,
	.free_pages = userptr_free_pages_locked,
	.map_pages = vpu_bo_map_pages_locked,
	.unmap_pages = vpu_bo_unmap_pages_locked,
};

static int __must_check internal_alloc_pages_locked(struct vpu_bo *bo)
{
	unsigned int i, npages = bo->base.size >> PAGE_SHIFT;
	struct page **pages;
	int ret;

	pages = kvmalloc_array(npages, sizeof(*bo->pages), GFP_KERNEL);
	if (!pages)
		return -ENOMEM;

	for (i = 0; i < npages; i++) {
		pages[i] = alloc_page(GFP_KERNEL | __GFP_HIGHMEM | __GFP_ZERO);
		if (!pages[i]) {
			ret = -ENOMEM;
			goto err_free_pages;
		}
		cond_resched();
	}

	bo->pages = pages;
	return 0;

err_free_pages:
	while (i--)
		put_page(pages[i]);
	kvfree(pages);
	return ret;
}

static void internal_free_pages_locked(struct vpu_bo *bo)
{
	unsigned int i, npages = bo->base.size >> PAGE_SHIFT;

	for (i = 0; i < npages; i++)
		put_page(bo->pages[i]);

	kvfree(bo->pages);
	bo->pages = NULL;
}

static const struct vpu_bo_ops internal_ops = {
	.type = VPU_BO_TYPE_INTERNAL,
	.name = "internal",
	.alloc_pages = internal_alloc_pages_locked,
	.free_pages = internal_free_pages_locked,
	.map_pages = vpu_bo_map_pages_locked,
	.unmap_pages = vpu_bo_unmap_pages_locked,
};

static int __must_check vpu_bo_alloc_and_map_pages_locked(struct vpu_bo *bo)
{
	struct vpu_device *vdev = vpu_bo_to_vdev(bo);
	int ret;

	lockdep_assert_held(&bo->lock);
	WARN_ON(bo->sgt);

	ret = bo->ops->alloc_pages(bo);
	if (ret) {
		vpu_err(vdev, "Failed to allocate pages for BO: %d", ret);
		return ret;
	}

	ret = bo->ops->map_pages(bo);
	if (ret) {
		vpu_err(vdev, "Failed to map pages for BO: %d", ret);
		goto err_free_pages;
	}
	return ret;

err_free_pages:
	bo->ops->free_pages(bo);
	return ret;
}

static void vpu_bo_unmap_and_free_pages(struct vpu_bo *bo)
{
	mutex_lock(&bo->lock);

	WARN_ON(!bo->sgt);
	bo->ops->unmap_pages(bo);
	WARN_ON(bo->sgt);
	bo->ops->free_pages(bo);
	WARN_ON(bo->pages);

	mutex_unlock(&bo->lock);
}

/**
 * vpu_bo_pin() - pin the backing physical pages and map them to VPU.
 *
 * This function pins physical memory pages, then maps the physical pages
 * to IOMMU address space and finally updates the VPU MMU page tables
 * to allow the VPU to translate VPU address to IOMMU address.
 */
int __must_check vpu_bo_pin(struct vpu_bo *bo)
{
	struct vpu_device *vdev = vpu_bo_to_vdev(bo);
	int ret = 0;

	mutex_lock(&bo->lock);

	if (!bo->vpu_addr) {
		vpu_err(vdev, "vpu_addr not set for BO ctx_id: %d handle: %d\n",
			bo->ctx->id, bo->handle);
		ret = -EINVAL;
		goto unlock;
	}

	if (!bo->sgt) {
		ret = vpu_bo_alloc_and_map_pages_locked(bo);
		if (ret)
			goto unlock;
	}

	if (!bo->mmu_mapped) {
		ret = vpu_mmu_context_map_sgt(vdev, bo->ctx, bo->vpu_addr, bo->sgt,
					      vpu_bo_is_cached(bo));
		if (ret) {
			vpu_err(vdev, "Failed to map BO in MMU: %d\n", ret);
			goto unlock;
		}
		bo->mmu_mapped = true;
	}

unlock:
	mutex_unlock(&bo->lock);

	return ret;
}

static int
vpu_bo_alloc_vpu_addr(struct vpu_bo *bo, struct vpu_mmu_context *ctx,
		      const struct vpu_addr_range *range)
{
	struct vpu_device *vdev = vpu_bo_to_vdev(bo);
	int ret;

	if (!range) {
		if (bo->flags & DRM_VPU_BO_HIGH_MEM)
			range = &vdev->hw->ranges.user_high;
		else
			range = &vdev->hw->ranges.user_low;
	}

	mutex_lock(&ctx->lock);
	ret = vpu_mmu_context_insert_node_locked(ctx, range, bo->base.size, &bo->mm_node);
	if (!ret) {
		bo->ctx = ctx;
		bo->vpu_addr = bo->mm_node.start;
		list_add_tail(&bo->ctx_node, &ctx->bo_list);
	}
	mutex_unlock(&ctx->lock);

	return ret;
}

static void vpu_bo_free_vpu_addr(struct vpu_bo *bo)
{
	struct vpu_device *vdev = vpu_bo_to_vdev(bo);
	struct vpu_mmu_context *ctx = bo->ctx;

	vpu_dbg(BO, "remove from ctx: ctx %d vpu_addr 0x%llx allocated %d mmu_mapped %d\n",
		ctx->id, bo->vpu_addr, (bool)bo->sgt, bo->mmu_mapped);

	mutex_lock(&bo->lock);

	if (bo->mmu_mapped) {
		WARN_ON(!bo->sgt);
		vpu_mmu_context_unmap_sgt(vdev, ctx, bo->vpu_addr, bo->sgt);
		bo->mmu_mapped = false;
	}

	mutex_lock(&ctx->lock);
	list_del(&bo->ctx_node);
	bo->vpu_addr = 0;
	bo->ctx = NULL;
	vpu_mmu_context_remove_node_locked(ctx, &bo->mm_node);
	mutex_unlock(&ctx->lock);

	mutex_unlock(&bo->lock);
}

void vpu_bo_remove_all_bos_from_context(struct vpu_mmu_context *ctx)
{
	struct vpu_bo *bo, *tmp;

	list_for_each_entry_safe(bo, tmp, &ctx->bo_list, ctx_node)
		vpu_bo_free_vpu_addr(bo);
}

static struct vpu_bo *
vpu_bo_alloc(struct vpu_device *vdev, struct vpu_mmu_context *mmu_context,
	     u64 unaligned_size, u32 flags, const struct vpu_bo_ops *ops,
	     const struct vpu_addr_range *range, u64 user_ptr)
{
	u64 size = PAGE_ALIGN(unaligned_size);
	struct vpu_bo *bo;
	int ret = 0;

	bo = kzalloc(sizeof(*bo), GFP_KERNEL);
	if (!bo)
		return ERR_PTR(-ENOMEM);

	mutex_init(&bo->lock);
	bo->base.funcs = &vpu_gem_funcs;
	bo->flags = flags;
	bo->ops = ops;
	bo->user_ptr = user_ptr;

	if (ops->type == VPU_BO_TYPE_SHMEM)
		ret = drm_gem_object_init(&vdev->drm, &bo->base, size);
	else
		drm_gem_private_object_init(&vdev->drm, &bo->base, size);

	if (ret) {
		vpu_err(vdev, "Failed to initialize drm object\n");
		goto err_free;
	}

	if (flags & DRM_VPU_BO_MAPPABLE) {
		ret = drm_gem_create_mmap_offset(&bo->base);
		if (ret) {
			vpu_err(vdev, "Failed to allocate mmap offset\n");
			goto err_release;
		}
	}

	if (mmu_context) {
		ret = vpu_bo_alloc_vpu_addr(bo, mmu_context, range);
		if (ret) {
			vpu_err(vdev, "Failed to add BO to context: %d\n", ret);
			goto err_release;
		}
	}

	return bo;

err_release:
	drm_gem_object_release(&bo->base);
err_free:
	kfree(bo);
	return ERR_PTR(ret);
}

static void vpu_bo_free(struct drm_gem_object *obj)
{
	struct vpu_bo *bo = to_vpu_bo(obj);
	struct vpu_device *vdev = vpu_bo_to_vdev(bo);

	if (bo->ctx)
		vpu_dbg(BO, "free: ctx %d vpu_addr 0x%llx allocated %d mmu_mapped %d\n",
			bo->ctx->id, bo->vpu_addr, (bool)bo->sgt, bo->mmu_mapped);
	else
		vpu_dbg(BO, "free: ctx (released) allocated %d mmu_mapped %d\n",
			(bool)bo->sgt, bo->mmu_mapped);

	WARN_ON(!dma_resv_test_signaled(obj->resv, true));

	vunmap(bo->kvaddr);

	if (bo->ctx)
		vpu_bo_free_vpu_addr(bo);

	if (bo->sgt)
		vpu_bo_unmap_and_free_pages(bo);

	if (bo->base.import_attach)
		drm_prime_gem_destroy(&bo->base, bo->sgt);

	drm_gem_object_release(&bo->base);

	mutex_destroy(&bo->lock);
	kfree(bo);
}

static int vpu_bo_mmap(struct drm_gem_object *obj, struct vm_area_struct *vma)
{
	struct vpu_bo *bo = to_vpu_bo(obj);
	struct vpu_device *vdev = vpu_bo_to_vdev(bo);
	pgprot_t vm_page_prot;

	vpu_dbg(BO, "mmap: ctx %u handle %u vpu_addr 0x%llx size %zu type %s",
		bo->ctx->id, bo->handle, bo->vpu_addr, bo->base.size, bo->ops->name);

	if (obj->import_attach) {
		/* Drop the reference drm_gem_mmap_obj() acquired.*/
		drm_gem_object_put(obj);
		vma->vm_private_data = NULL;
		return dma_buf_mmap(obj->dma_buf, vma, 0);
	}

	vma->vm_flags |= VM_PFNMAP | VM_DONTEXPAND;

	if (!vpu_bo_is_cached(bo)) {
		vm_page_prot = vm_get_page_prot(vma->vm_flags);
		vma->vm_page_prot = pgprot_noncached(vm_page_prot);
	}

	return 0;
}

static struct sg_table *vpu_bo_get_sg_table(struct drm_gem_object *obj)
{
	struct vpu_bo *bo = to_vpu_bo(obj);
	loff_t npages = obj->size >> PAGE_SHIFT;
	int ret = 0;

	mutex_lock(&bo->lock);

	if (!bo->sgt)
		ret = vpu_bo_alloc_and_map_pages_locked(bo);

	mutex_unlock(&bo->lock);

	if (ret)
		return ERR_PTR(ret);

	return drm_prime_pages_to_sg(obj->dev, bo->pages, npages);
}

static vm_fault_t vpu_vm_fault(struct vm_fault *vmf)
{
	struct vm_area_struct *vma = vmf->vma;
	struct drm_gem_object *obj = vma->vm_private_data;
	struct vpu_bo *bo = to_vpu_bo(obj);
	loff_t npages = obj->size >> PAGE_SHIFT;
	pgoff_t page_offset;
	struct page *page;
	vm_fault_t ret;
	int err;

	mutex_lock(&bo->lock);

	if (!bo->sgt) {
		err = vpu_bo_alloc_and_map_pages_locked(bo);
		if (err) {
			ret = vmf_error(err);
			goto unlock;
		}
	}

	/* We don't use vmf->pgoff since that has the fake offset */
	page_offset = (vmf->address - vma->vm_start) >> PAGE_SHIFT;
	if (page_offset >= npages) {
		ret = VM_FAULT_SIGBUS;
	} else {
		page = bo->pages[page_offset];
		ret = vmf_insert_pfn(vma, vmf->address, page_to_pfn(page));
	}

unlock:
	mutex_unlock(&bo->lock);

	return ret;
}

static const struct vm_operations_struct vpu_vm_ops = {
	.fault = vpu_vm_fault,
	.open = drm_gem_vm_open,
	.close = drm_gem_vm_close,
};

static const struct drm_gem_object_funcs vpu_gem_funcs = {
	.free = vpu_bo_free,
	.mmap = vpu_bo_mmap,
	.vm_ops = &vpu_vm_ops,
	.get_sg_table = vpu_bo_get_sg_table,
};

int
vpu_bo_create_ioctl(struct drm_device *dev, void *data, struct drm_file *file)
{
	struct vpu_file_priv *file_priv = file->driver_priv;
	struct vpu_device *vdev = file_priv->vdev;
	struct drm_vpu_bo_create *args = data;
	struct vpu_bo *bo;
	int ret;

	if (args->flags & ~DRM_VPU_BO_FLAGS)
		return -EINVAL;

	if (args->size == 0)
		return -EINVAL;

	ret = vpu_mmu_user_context_init(file_priv);
	if (ret)
		return ret;

	bo = vpu_bo_alloc(vdev, &file_priv->ctx, args->size, args->flags,
			  &shmem_ops, NULL, 0);
	if (IS_ERR(bo)) {
		vpu_err(vdev, "Failed to create BO: %pe (ctx %u size %llu flags 0x%x)",
			bo, file_priv->ctx.id, args->size, args->flags);
		return PTR_ERR(bo);
	}

	ret = drm_gem_handle_create(file, &bo->base, &bo->handle);
	if (!ret) {
		args->vpu_addr = bo->vpu_addr;
		args->handle = bo->handle;
	}

	drm_gem_object_put(&bo->base);

	vpu_dbg(BO, "alloc shmem: ctx %u vpu_addr 0x%llx size %zu flags 0x%x\n",
		file_priv->ctx.id, bo->vpu_addr, bo->base.size, bo->flags);

	return ret;
}

int
vpu_bo_userptr_ioctl(struct drm_device *dev, void *data, struct drm_file *file)
{
	struct vpu_file_priv *file_priv = file->driver_priv;
	struct vpu_device *vdev = file_priv->vdev;
	struct drm_vpu_bo_userptr *args = data;
	struct vpu_bo *bo;
	int ret;

	if (args->user_ptr == 0 || !PAGE_ALIGNED(args->user_ptr))
		return -EINVAL;

	if (args->user_size == 0 || !PAGE_ALIGNED(args->user_size))
		return -EINVAL;

	if (args->flags & ~DRM_VPU_BO_HIGH_MEM)
		return -EINVAL;

	if (!access_ok((const void __user *)args->user_ptr, args->user_size))
		return -EFAULT;

	ret = vpu_mmu_user_context_init(file_priv);
	if (ret)
		return ret;

	bo = vpu_bo_alloc(vdev, &file_priv->ctx, args->user_size, args->flags,
			  &userptr_ops, NULL, args->user_ptr);
	if (IS_ERR(bo)) {
		vpu_err(vdev, "Failed to create BO: %pe (ctx %u size %llu flags 0x%x)",
			bo, file_priv->ctx.id, args->user_size, args->flags);
		return PTR_ERR(bo);
	}

	if (!bo)
		return -ENOMEM;

	ret = drm_gem_handle_create(file, &bo->base, &bo->handle);
	if (!ret) {
		args->vpu_addr = bo->vpu_addr;
		args->handle = bo->handle;
	}

	drm_gem_object_put(&bo->base);

	vpu_dbg(BO, "alloc userptr: ctx %u vpu_addr 0x%llx size %zu flags 0x%x\n",
		file_priv->ctx.id, bo->vpu_addr, bo->base.size, args->flags);

	return ret;
}

struct vpu_bo *
vpu_bo_alloc_internal(struct vpu_device *vdev, u64 vpu_addr, u64 size, bool cached)
{
	const struct vpu_addr_range *range;
	struct vpu_addr_range fixed_range;
	pgprot_t prot = PAGE_KERNEL;
	struct vpu_bo *bo;
	int flags = cached ? 0 : DRM_VPU_BO_UNCACHED;
	int ret;

	WARN_ON(!PAGE_ALIGNED(vpu_addr));
	WARN_ON(!PAGE_ALIGNED(size));

	if (vpu_addr) {
		fixed_range.start = vpu_addr;
		fixed_range.end = vpu_addr + size;
		range = &fixed_range;
	} else {
		range = &vdev->hw->ranges.global_low;
	}

	bo = vpu_bo_alloc(vdev, &vdev->gctx, size, flags, &internal_ops, range, 0);
	if (IS_ERR(bo)) {
		vpu_err(vdev, "Failed to create BO: %pe (vpu_addr 0x%llx size %llu cached %d)",
			bo, vpu_addr, size, cached);
		return NULL;
	}

	ret = vpu_bo_pin(bo);
	if (ret)
		goto err_put;

	if (!vpu_bo_is_cached(bo)) {
		prot = pgprot_noncached(prot);
		drm_clflush_pages(bo->pages, bo->base.size >> PAGE_SHIFT);
	}

	bo->kvaddr = vmap(bo->pages, bo->base.size >> PAGE_SHIFT, VM_MAP, prot);
	if (!bo->kvaddr) {
		vpu_err(vdev, "Failed to map BO into kernel virtual memory\n");
		goto err_put;
	}

	vpu_dbg(BO, "alloc internal: ctx 0 vpu_addr 0x%llx size %zu cached %d\n",
		bo->vpu_addr, bo->base.size, cached);

	return bo;

err_put:
	drm_gem_object_put(&bo->base);
	return NULL;
}

void vpu_bo_free_internal(struct vpu_bo *bo)
{
	drm_gem_object_put(&bo->base);
}

int vpu_bo_vremap_internal(struct vpu_device *vdev, struct vpu_bo *bo, bool cached)
{
	pgprot_t prot = cached ? PAGE_KERNEL : pgprot_noncached(PAGE_KERNEL);

	vunmap(bo->kvaddr);

	bo->kvaddr = vmap(bo->pages, bo->base.size >> PAGE_SHIFT, VM_MAP, prot);
	if (!bo->kvaddr) {
		vpu_err(vdev, "Failed to remap BO into kernel virtual memory\n");
		return -ENOMEM;
	}
	return 0;
}

struct drm_gem_object *vpu_gem_prime_import(struct drm_device *dev, struct dma_buf *buf)
{
	struct vpu_device *vdev = to_vpu_dev(dev);
	struct dma_buf_attachment *attach;
	struct vpu_bo *bo;

	attach = dma_buf_attach(buf, dev->dev);
	if (IS_ERR(attach))
		return ERR_CAST(attach);

	get_dma_buf(buf);

	bo = vpu_bo_alloc(vdev, NULL, buf->size, DRM_VPU_BO_MAPPABLE, &prime_ops, NULL, 0);
	if (IS_ERR(bo)) {
		vpu_err(vdev, "Failed to import BO: %pe (size %lu)", bo, buf->size);
		goto err_detach;
	}

	bo->base.import_attach = attach;
	bo->base.resv = buf->resv;

	return &bo->base;

err_detach:
	dma_buf_detach(buf, attach);
	dma_buf_put(buf);
	return ERR_CAST(bo);
}

int vpu_bo_info_ioctl(struct drm_device *dev, void *data, struct drm_file *file)
{
	struct vpu_file_priv *file_priv = file->driver_priv;
	struct vpu_device *vdev = to_vpu_dev(dev);
	struct drm_vpu_bo_info *args = data;
	struct drm_gem_object *obj;
	struct vpu_bo *bo;
	int ret;

	obj = drm_gem_object_lookup(file, args->handle);
	if (!obj)
		return -ENOENT;

	ret = vpu_mmu_user_context_init(file_priv);
	if (ret)
		goto obj_put;

	bo = to_vpu_bo(obj);

	mutex_lock(&bo->lock);

	if (!bo->ctx) {
		ret = vpu_bo_alloc_vpu_addr(bo, &file_priv->ctx, NULL);
		if (ret) {
			vpu_err(vdev, "Failed to allocate vpu_addr: %d\n", ret);
			goto unlock;
		}
	}

	args->flags = bo->flags;
	args->mmap_offset = drm_vma_node_offset_addr(&obj->vma_node);
	args->vpu_addr = bo->vpu_addr;
	args->size = obj->size;
unlock:
	mutex_unlock(&bo->lock);
obj_put:
	drm_gem_object_put(obj);
	return ret;
}

int vpu_bo_wait_ioctl(struct drm_device *dev, void *data, struct drm_file *file)
{
	struct drm_vpu_bo_wait *args = data;
	unsigned long timeout = drm_timeout_abs_to_jiffies(args->timeout_ns);
	long ret;

	ret = drm_gem_dma_resv_wait(file, args->handle, true, timeout);
	if (ret == -ETIME)
		ret = -ETIMEDOUT;

	return ret;
}

static void vpu_bo_print_info(struct vpu_bo *bo, struct drm_printer *p)
{
	unsigned long dma_refcount = 0;

	if (bo->base.dma_buf && bo->base.dma_buf->file)
		dma_refcount = atomic_long_read(&bo->base.dma_buf->file->f_count);

	drm_printf(p, "%5u %6d %16llx %10lu %10u %12lu %14s\n",
		   bo->ctx->id, bo->handle, bo->vpu_addr, bo->base.size,
		   kref_read(&bo->base.refcount), dma_refcount, bo->ops->name);
}

void vpu_bo_list(struct drm_device *dev, struct drm_printer *p)
{
	struct vpu_device *vdev = to_vpu_dev(dev);
	struct vpu_file_priv *file_priv;
	unsigned long ctx_id;
	struct vpu_bo *bo;

	drm_printf(p, "%5s %6s %16s %10s %10s %12s %14s\n",
		   "ctx", "handle", "vpu_addr", "size", "refcount", "dma_refcount", "type");

	list_for_each_entry(bo, &vdev->gctx.bo_list, ctx_node) {
		mutex_lock(&vdev->gctx.lock);
		vpu_bo_print_info(bo, p);
		mutex_unlock(&vdev->gctx.lock);
	}

	xa_for_each(&vdev->context_xa, ctx_id, file_priv) {
		if (!file_priv)
			continue;

		mutex_lock(&file_priv->ctx.lock);
		list_for_each_entry(bo, &file_priv->ctx.bo_list, ctx_node)
			vpu_bo_print_info(bo, p);
		mutex_unlock(&file_priv->ctx.lock);
	}
}

void vpu_bo_list_print(struct drm_device *dev)
{
	struct drm_printer p = drm_info_printer(dev->dev);

	vpu_bo_list(dev, &p);
}
