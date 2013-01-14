/* exynos_drm_fb.c
 *
 * Copyright (c) 2011 Samsung Electronics Co., Ltd.
 * Authors:
 *	Inki Dae <inki.dae@samsung.com>
 *	Joonyoung Shim <jy0922.shim@samsung.com>
 *	Seung-Woo Kim <sw0312.kim@samsung.com>
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice (including the next
 * paragraph) shall be included in all copies or substantial portions of the
 * Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * VA LINUX SYSTEMS AND/OR ITS SUPPLIERS BE LIABLE FOR ANY CLAIM, DAMAGES OR
 * OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */

#include "drmP.h"
#include "drm_crtc.h"
#include "drm_crtc_helper.h"
#include "drm_fb_helper.h"

#include "exynos_drm.h"
#include "exynos_drm_drv.h"
#include "exynos_drm_fb.h"
#include "exynos_drm_gem.h"
#include "exynos_drm_crtc.h"

static const struct vm_operations_struct exynos_drm_fbdev_vm_ops = {
	.fault = exynos_drm_gem_fault,
};

int
exynos_drm_fb_gem_mmap(struct exynos_drm_gem_obj *exynos_gem_obj,
		struct vm_area_struct *vma)
{
	struct drm_gem_object *gem_obj = &exynos_gem_obj->base;
	int ret = 0;

	/* Check for valid size. */
	if (gem_obj->size < vma->vm_end - vma->vm_start)
		return -EINVAL;

	vma->vm_flags |= VM_RESERVED | VM_IO | VM_MIXEDMAP | VM_DONTEXPAND;
	vma->vm_ops = &exynos_drm_fbdev_vm_ops;
	vma->vm_private_data = gem_obj;
	vma->vm_page_prot =
			pgprot_writecombine(vm_get_page_prot(vma->vm_flags));

	return ret;
}

/* Helper functions to push things in/out of the iommu. */
static int exynos_drm_fb_gem_map(struct exynos_drm_gem_obj *gem_ob)
{
	struct drm_gem_object *obj = &gem_ob->base;
	struct exynos_drm_gem_buf *buf;
	int ret;

	/* CONTIG object is mapped during gem obj creation */
	if (!(gem_ob->flags & EXYNOS_BO_NONCONTIG))
		return 0;

	buf = gem_ob->buffer;

	ret = dma_map_sg(obj->dev->dev,
			 buf->sgt->sgl,
			 buf->sgt->orig_nents,
			 DMA_BIDIRECTIONAL);
	if (!ret) {
		DRM_ERROR("failed to map sg\n");
		return -ENOMEM;
	}

	/* TODO: Use sg_dma_address(sgl) */
	buf->dma_addr = buf->sgt->sgl->dma_address;

	return 0;
}

static void exynos_drm_fb_gem_unmap(struct exynos_drm_gem_obj *gem_ob)
{
	struct drm_gem_object *obj = &gem_ob->base;
	struct exynos_drm_gem_buf *buf;

	/* CONTIG object is unmapped at gem obj destruction */
	if (!(gem_ob->flags & EXYNOS_BO_NONCONTIG))
		return;

	buf = gem_ob->buffer;

	if (!buf->dma_addr)
		return;

	buf->dma_addr = 0;

	/* Unmap the SGT to remove the IOMMU mapping created for this buffer */
	dma_unmap_sg(obj->dev->dev,
		     buf->sgt->sgl,
		     buf->sgt->orig_nents,
		     DMA_BIDIRECTIONAL);
}

void exynos_drm_fb_release(struct kref *kref)
{
	struct exynos_drm_fb *exynos_fb;

	exynos_fb = container_of(kref, struct exynos_drm_fb, refcount);
	schedule_work(&exynos_fb->release_work);
}

static void exynos_drm_fb_release_work_fn(struct work_struct *work)
{
	struct drm_framebuffer *fb;
	struct exynos_drm_fb *exynos_fb;
	int i, nr;

	DRM_DEBUG_KMS("%s\n", __FILE__);

	exynos_fb = container_of(work, struct exynos_drm_fb, release_work);
	fb = &exynos_fb->fb;

#ifdef CONFIG_DMA_SHARED_BUFFER_USES_KDS
	if (exynos_fb->dma_buf)
		dma_buf_put(exynos_fb->dma_buf);
#endif

	drm_framebuffer_cleanup(fb);

	nr = exynos_drm_format_num_buffers(fb->pixel_format);

	for (i = 0; i < nr; i++) {
		struct exynos_drm_gem_obj *exynos_gem_obj =
				exynos_fb->exynos_gem_obj[i];
		struct drm_gem_object *obj;

		exynos_drm_fb_gem_unmap(exynos_gem_obj);
		obj = &exynos_gem_obj->base;
		drm_gem_object_unreference_unlocked(obj);
	}

	kfree(exynos_fb);
}

static void exynos_drm_fb_destroy(struct drm_framebuffer *fb)
{
	exynos_drm_fb_put(to_exynos_fb(fb));
}

static int exynos_drm_fb_create_handle(struct drm_framebuffer *fb,
					struct drm_file *file_priv,
					unsigned int *handle)
{
	struct exynos_drm_fb *exynos_fb = to_exynos_fb(fb);

	DRM_DEBUG_KMS("%s\n", __FILE__);

	return drm_gem_handle_create(file_priv,
			&exynos_fb->exynos_gem_obj[0]->base, handle);
}

static int exynos_drm_fb_dirty(struct drm_framebuffer *fb,
				struct drm_file *file_priv, unsigned flags,
				unsigned color, struct drm_clip_rect *clips,
				unsigned num_clips)
{
	DRM_DEBUG_KMS("%s\n", __FILE__);

	/* TODO */

	return 0;
}

static struct drm_framebuffer_funcs exynos_drm_fb_funcs = {
	.destroy	= exynos_drm_fb_destroy,
	.create_handle	= exynos_drm_fb_create_handle,
	.dirty		= exynos_drm_fb_dirty,
};

/*
 * Create and an initialize an exynos_drm_fb.
 *
 * The number of gem objects passed must match the number of buffers required
 * per mode_cmd->pixel_format (as given by exynos_drm_format_num_buffers()).
 * The caller must take a reference to these gem objects, and these reference
 * will now be owned by the new exynos_drm_fb.
 */
struct exynos_drm_fb *
exynos_drm_fb_init(struct drm_device *dev,
		struct drm_mode_fb_cmd2 *mode_cmd,
		struct exynos_drm_gem_obj *exynos_gem_obj[])
{
	struct exynos_drm_fb *exynos_fb;
	int i, nr;
	int ret;

	exynos_fb = kzalloc(sizeof(*exynos_fb), GFP_KERNEL);
	if (!exynos_fb) {
		DRM_ERROR("failed to allocate exynos drm framebuffer\n");
		return ERR_PTR(-ENOMEM);
	}

	kref_init(&exynos_fb->refcount);
	INIT_WORK(&exynos_fb->release_work, exynos_drm_fb_release_work_fn);

	nr = exynos_drm_format_num_buffers(mode_cmd->pixel_format);
	for (i = 0; i < nr; i++) {
		ret = exynos_drm_fb_gem_map(exynos_gem_obj[i]);
		if (ret) {
			DRM_ERROR("Failed to map gem object\n");
			goto err;
		}

		exynos_fb->exynos_gem_obj[i] = exynos_gem_obj[i];
	}

	ret = drm_framebuffer_init(dev, &exynos_fb->fb, &exynos_drm_fb_funcs);
	if (ret) {
		DRM_ERROR("failed to initialize framebuffer\n");
		goto err;
	}

	drm_helper_mode_fill_fb_struct(&exynos_fb->fb, mode_cmd);

	return exynos_fb;

err:
	while (--i >= 0)
		exynos_drm_fb_gem_unmap(exynos_gem_obj[i]);
	kfree(exynos_fb);
	return ERR_PTR(ret);
}

static struct drm_framebuffer *
exynos_user_fb_create(struct drm_device *dev, struct drm_file *file_priv,
		      struct drm_mode_fb_cmd2 *mode_cmd)
{
	struct drm_gem_object *obj;
	struct exynos_drm_fb *exynos_fb;
	struct exynos_drm_gem_obj *exynos_gem_obj[MAX_FB_BUFFER];
	int i, nr, ret = 0;

	DRM_DEBUG_KMS("%s\n", __FILE__);

	nr = exynos_drm_format_num_buffers(mode_cmd->pixel_format);
	for (i = 0; i < nr; i++) {
		obj = drm_gem_object_lookup(dev, file_priv,
				mode_cmd->handles[i]);
		if (!obj) {
			DRM_ERROR("failed to lookup gem object\n");
			ret = -ENOENT;
			goto err;
		}
		exynos_gem_obj[i] = to_exynos_gem_obj(obj);
	}

	exynos_fb = exynos_drm_fb_init(dev, mode_cmd, exynos_gem_obj);
	if (IS_ERR(exynos_fb)) {
		ret = PTR_ERR(exynos_fb);
		goto err;
	}

	return &exynos_fb->fb;

err:
	while (--i >= 0)
		drm_gem_object_unreference_unlocked(&exynos_gem_obj[i]->base);
	return ERR_PTR(ret);
}

struct exynos_drm_gem_buf *
exynos_drm_fb_buffer(struct exynos_drm_fb *exynos_fb, int index)
{
	struct exynos_drm_gem_buf *buffer;

	DRM_DEBUG_KMS("%s\n", __FILE__);

	if (index >= MAX_FB_BUFFER)
		return NULL;

	buffer = exynos_fb->exynos_gem_obj[index]->buffer;
	if (!buffer)
		return NULL;

	DRM_DEBUG_KMS("vaddr = 0x%lx, dma_addr = 0x%lx\n",
			(unsigned long)buffer->kvaddr,
			(unsigned long)buffer->dma_addr);

	return buffer;
}

static void exynos_drm_output_poll_changed(struct drm_device *dev)
{
	struct exynos_drm_private *private = dev->dev_private;
	struct drm_fb_helper *fb_helper = private->fb_helper;

	if (fb_helper)
		drm_fb_helper_hotplug_event(fb_helper);
}

static struct drm_mode_config_funcs exynos_drm_mode_config_funcs = {
	.fb_create = exynos_user_fb_create,
	.output_poll_changed = exynos_drm_output_poll_changed,
};

void exynos_drm_mode_config_init(struct drm_device *dev)
{
	dev->mode_config.min_width = 0;
	dev->mode_config.min_height = 0;

	/*
	 * set max width and height as default value(4096x4096).
	 * this value would be used to check framebuffer size limitation
	 * at drm_mode_addfb().
	 */
	dev->mode_config.max_width = 4096;
	dev->mode_config.max_height = 4096;

	dev->mode_config.funcs = &exynos_drm_mode_config_funcs;
}
