/*
 * Copyright (c) 2011 Samsung Electronics Co., Ltd.
 * Authors:
 *	Inki Dae <inki.dae@samsung.com>
 *	Joonyoung Shim <jy0922.shim@samsung.com>
 *	Seung-Woo Kim <sw0312.kim@samsung.com>
 *
 * This program is free software; you can redistribute  it and/or modify it
 * under  the terms of  the GNU General  Public License as published by the
 * Free Software Foundation;  either version 2 of the  License, or (at your
 * option) any later version.
 */

#include <drm/drmP.h>
#include <drm/drm_crtc_helper.h>

#include <drm/exynos_drm.h>

#include "exynos_drm_cursor.h"
#include "exynos_drm_debugfs.h"
#include "exynos_drm_drv.h"
#include "exynos_drm_fbdev.h"
#include "exynos_drm_fb.h"
#include "exynos_drm_gem.h"
#include "exynos_drm_vidi.h"
#include "exynos_drm_dmabuf.h"
#include "exynos_drm_g2d.h"
#include "exynos_drm_ipp.h"
#include "exynos_drm_iommu.h"
#include "exynos_drm_fimd.h"
#include "exynos_mixer.h"

#include <linux/i2c.h>
#include <linux/pm_runtime.h>

/* Two different workarounds at play here:
 * * Mali has trouble with the cursor overlay when the visible portion has
 *   width less than the minimum FIMD DMA burst, i.e. 32 bytes (8 pixels
 *   ARGB).  This is a problem when the cursor is at the left or right edge
 *   of the screen.  Work around this padding the cursor on the left and
 *   right sides.
 * * X has trouble with cursor dimensions that aren't a multiple of 32,
 *   because it expects bitmask cursors to have a bit pitch the size of the
 *   typical machine word, i.e. 32 bits.
 * We create a 96x64 pixel cursor overlay, with 16 pixels' (64 bytes')
 * worth of padding on each side, so we can export a 64x64 size to X as we'd
 * like to have HW accelerated cursors at least to this size.  We stay with
 * multiple-of-32-pixel sizes internally for efficiency since the longest FIMD
 * DMA burst length is 128 bytes (32 pixels ARGB).
 */
#define CURSORW  96
#define CURSORH  64
#define CURSORPAD 16

#define CURSORW_USER  64
#define CURSORH_USER  64

struct exynos_drm_gem_obj *g_cursor_obj = NULL;
struct exynos_drm_fb *g_cursor_fb = NULL;

static bool alloc_cursor_obj(struct drm_device *dev)
{
	if (!g_cursor_obj) {
		g_cursor_obj = exynos_drm_gem_create(dev,
				EXYNOS_BO_NONCONTIG | EXYNOS_BO_WC,
				CURSORW * CURSORH * 4);
		if (!g_cursor_obj)
			return false;
	}

	if (!g_cursor_fb) {
		struct drm_mode_fb_cmd2 mode_cmd = { 0 };
		mode_cmd.width = CURSORW;
		mode_cmd.height = CURSORH;
		mode_cmd.pitches[0] = CURSORW * 4;
		mode_cmd.pixel_format = DRM_FORMAT_ARGB8888;
		g_cursor_fb = exynos_drm_fb_init(dev, &mode_cmd, &g_cursor_obj->base);
		if (!g_cursor_fb)
			return false;
	}

	return true;
}

int exynos_crtc_cursor_set(struct drm_crtc *crtc, struct drm_file *file,
		uint32_t handle, uint32_t width, uint32_t height)
{
	struct drm_gem_object *obj;
	struct exynos_drm_gem_obj *exynos_gem_obj;
	struct exynos_drm_gem_buf *buf;
	struct scatterlist *sgl;
	uint8_t *cursor_copy;
	unsigned int offset;
	int i, j;

	if (!alloc_cursor_obj(crtc->dev)) {
		DRM_ERROR("failed to alloc cursor obj\n");
		return -EINVAL;
	}

	/* Currently we only support 64x64 cursors */
	if (width != CURSORW_USER || height != CURSORH_USER) {
		DRM_ERROR("we currently only support %dx%d cursors\n",
				CURSORW_USER, CURSORH_USER);
		return -EINVAL;
	}

	cursor_copy = kmalloc(CURSORW * CURSORH * 4, GFP_KERNEL);
	if (!cursor_copy) {
		DRM_ERROR("out of memory.\n");
		return -ENOMEM;
	}
	memset(cursor_copy, 0, CURSORW * CURSORH * 4);

	if (handle) {
		obj = drm_gem_object_lookup(crtc->dev, file, handle);
		if (!obj) {
			DRM_ERROR("failed to lookup gem object.\n");
			return -EINVAL;
		}

		exynos_gem_obj = to_exynos_gem_obj(obj);
		buf = exynos_gem_obj->buffer;
		if (!buf || !buf->sgt) {
			DRM_ERROR("invalid gem object buffer.\n");
			return -EINVAL;
		}

		/* copy data from exynos_gem_obj to cursor_copy */
		sgl = buf->sgt->sgl;
		offset = 0;
		for_each_sg(buf->sgt->sgl, sgl, buf->sgt->nents, i) {
			struct page *p = sg_page(sgl);
			uint8_t *data = kmap(p);
			if (!data) {
				DRM_ERROR("failed to map gem object buffer.\n");
				return -ENOMEM;
			}
			for (j = 0; j < sgl->length; ++j) {
				int src_offset = offset + j;
				int y = src_offset / (CURSORW_USER * 4);
				int x = src_offset % (CURSORW_USER * 4);
				int dst_offset = y * (CURSORW * 4) + x + CURSORPAD * 4;
				cursor_copy[dst_offset] = data[sgl->offset + j];
			}
			kunmap(p);
			offset += sgl->length;
		}
	}

	/* copy data from cursor_copy to g_cursor_obj */
	buf = g_cursor_obj->buffer;
	sgl = buf->sgt->sgl;
	offset = 0;
	for_each_sg(buf->sgt->sgl, sgl, buf->sgt->nents, i) {
		struct page *p = sg_page(sgl);
		uint8_t *data = kmap(p);
		if (!data) {
			DRM_ERROR("failed to map gem object buffer.\n");
			return -ENOMEM;
		}
		memcpy(&data[sgl->offset], &cursor_copy[offset], sgl->length);
		kunmap(p);
		offset += sgl->length;
	}

	kfree(cursor_copy);
	return 0;
}

int exynos_crtc_update_cursor(struct drm_crtc *crtc, struct drm_plane *plane,
		int x, int y)
{
	if (!g_cursor_fb)
		return 0;
	return plane->funcs->update_plane(plane, crtc, &g_cursor_fb->fb,
			x - CURSORPAD, y, CURSORW, CURSORH, 0, 0,
			CURSORW << 16, CURSORH << 16);
}

