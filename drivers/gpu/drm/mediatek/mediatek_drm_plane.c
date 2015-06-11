/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: CK Hu <ck.hu@mediatek.com>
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

#include <drm/drmP.h>
#include <drm/drm_plane_helper.h>
#include <drm/drm_atomic_helper.h>

#include "mediatek_drm_plane.h"
#include "mediatek_drm_crtc.h"
#include "mediatek_drm_fb.h"
#include "mediatek_drm_gem.h"
#include "mediatek_drm_drv.h"


static const uint32_t formats[] = {
	DRM_FORMAT_XRGB8888,
	DRM_FORMAT_ARGB8888,
};

static int mediatek_plane_get_size(int start, unsigned length, unsigned last)
{
	int end = start + length;
	int size = 0;

	if (start <= 0) {
		if (end > 0)
			size = min_t(unsigned, end, last);
	} else if (start <= last) {
		size = min_t(unsigned, last - start, length);
	}

	return size;
}

int mediatek_check_plane(struct drm_plane *plane, struct drm_framebuffer *fb)
{
	struct mediatek_drm_plane *mediatek_plane = to_mediatek_plane(plane);
	struct mtk_drm_fb *mtk_fb = to_mtk_fb(fb);
	struct mtk_drm_gem_buf *buffer =
		to_mtk_gem_obj(mtk_fb->gem_obj[0])->buffer;

	if (!fb)
		return 0;

	if (!buffer) {
		DRM_DEBUG_KMS("buffer is null\n");
		return -EFAULT;
	}

	mediatek_plane->dma_addr[0] = buffer->dma_addr;

	DRM_DEBUG_KMS("buffer: dma_addr = 0x%lx\n",
			(unsigned long)mediatek_plane->dma_addr[0]);

	return 0;
}

void mediatek_plane_mode_set(struct drm_plane *plane, struct drm_crtc *crtc,
			  struct drm_framebuffer *fb, int crtc_x, int crtc_y,
			  unsigned int crtc_w, unsigned int crtc_h,
			  uint32_t src_x, uint32_t src_y,
			  uint32_t src_w, uint32_t src_h)
{
	struct mediatek_drm_plane *mediatek_plane = to_mediatek_plane(plane);
	unsigned int actual_w;
	unsigned int actual_h;

	actual_w = mediatek_plane_get_size(crtc_x, crtc_w, crtc->mode.hdisplay);
	actual_h = mediatek_plane_get_size(crtc_y, crtc_h, crtc->mode.vdisplay);

	if (crtc_x < 0) {
		if (actual_w)
			src_x -= crtc_x;
		crtc_x = 0;
	}

	if (crtc_y < 0) {
		if (actual_h)
			src_y -= crtc_y;
		crtc_y = 0;
	}

	/* set ratio */
	mediatek_plane->h_ratio = (src_w << 16) / crtc_w;
	mediatek_plane->v_ratio = (src_h << 16) / crtc_h;

	/* set drm framebuffer data. */
	mediatek_plane->src_x = src_x;
	mediatek_plane->src_y = src_y;
	mediatek_plane->src_width = (actual_w * mediatek_plane->h_ratio) >> 16;
	mediatek_plane->src_height = (actual_h * mediatek_plane->v_ratio) >> 16;
	mediatek_plane->fb_width = fb->width;
	mediatek_plane->fb_height = fb->height;
	mediatek_plane->bpp = fb->bits_per_pixel;
	mediatek_plane->pitch = fb->pitches[0];
	mediatek_plane->pixel_format = fb->pixel_format;

	/* set plane range to be displayed. */
	mediatek_plane->crtc_x = crtc_x;
	mediatek_plane->crtc_y = crtc_y;
	mediatek_plane->crtc_width = actual_w;
	mediatek_plane->crtc_height = actual_h;

	/* set drm mode data. */
	mediatek_plane->mode_width = crtc->mode.hdisplay;
	mediatek_plane->mode_height = crtc->mode.vdisplay;
	mediatek_plane->refresh = crtc->mode.vrefresh;
	mediatek_plane->scan_flag = crtc->mode.flags;

	DRM_DEBUG_KMS("plane : offset_x/y(%d,%d), width/height(%d,%d)",
		mediatek_plane->crtc_x, mediatek_plane->crtc_y,
		mediatek_plane->crtc_width, mediatek_plane->crtc_height);

	plane->crtc = crtc;
}

int
mediatek_update_plane(struct drm_plane *plane, struct drm_crtc *crtc,
		     struct drm_framebuffer *fb, int crtc_x, int crtc_y,
		     unsigned int crtc_w, unsigned int crtc_h,
		     uint32_t src_x, uint32_t src_y,
		     uint32_t src_w, uint32_t src_h)
{
	struct mtk_drm_crtc *mediatek_crtc = to_mtk_crtc(crtc);
	struct mediatek_drm_plane *mediatek_plane = to_mediatek_plane(plane);
#if 0
	int ret;

	ret = mediatek_check_plane(plane, fb);
	if (ret < 0)
		return ret;

	mediatek_plane_mode_set(plane, crtc, fb, crtc_x, crtc_y,
			      crtc_w, crtc_h, src_x >> 16, src_y >> 16,
			      src_w >> 16, src_h >> 16);
#endif
	if (fb) {
		struct mtk_drm_fb *mtk_fb = to_mtk_fb(fb);
		struct mtk_drm_gem_buf *buffer =
			to_mtk_gem_obj(mtk_fb->gem_obj[0])->buffer;

		if (mediatek_crtc->ops->ovl_layer_config)
			mediatek_crtc->ops->ovl_layer_config(mediatek_crtc,
				true, mediatek_plane->zpos, buffer->mva_addr);
	} else {
		if (mediatek_crtc->ops->ovl_layer_config)
			mediatek_crtc->ops->ovl_layer_config(mediatek_crtc,
				false, mediatek_plane->zpos, 0);
	}

	return 0;
}

static struct drm_plane_funcs mediatek_plane_funcs = {
	.update_plane	= drm_atomic_helper_update_plane,
	.disable_plane	= drm_atomic_helper_disable_plane,
	.destroy	= drm_plane_cleanup,
	.reset = drm_atomic_helper_plane_reset,
	.atomic_duplicate_state = drm_atomic_helper_plane_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_plane_destroy_state,
};

static int mediatek_plane_atomic_check(struct drm_plane *plane,
	struct drm_plane_state *state)
{
	return mediatek_check_plane(plane, state->fb);
}

static void mediatek_plane_atomic_update(struct drm_plane *plane,
	struct drm_plane_state *old_state)
{
	struct drm_plane_state *state = plane->state;

	if (!state->crtc)
		return;

	mediatek_update_plane(plane, state->crtc, state->fb,
		state->crtc_x, state->crtc_y,
		state->crtc_w, state->crtc_h,
		state->src_x, state->src_y,
		state->src_w, state->src_h);
}

static void mediatek_plane_atomic_disable(struct drm_plane *plane,
	struct drm_plane_state *old_state)
{
	struct mediatek_drm_plane *mediatek_plane = to_mediatek_plane(plane);
	struct mtk_drm_crtc *mediatek_crtc = to_mtk_crtc(old_state->crtc);

	if (!old_state->crtc)
		return;

	if (mediatek_crtc && mediatek_crtc->ops->ovl_layer_config)
		mediatek_crtc->ops->ovl_layer_config(mediatek_crtc,
			false, 0, mediatek_plane->zpos);
}

static const struct drm_plane_helper_funcs plane_helper_funcs = {
	.atomic_check = mediatek_plane_atomic_check,
	.atomic_update = mediatek_plane_atomic_update,
};

static void mediatek_plane_attach_zpos_property(struct drm_plane *plane,
					      unsigned int zpos)
{
	struct drm_device *dev = plane->dev;
	struct mtk_drm_private *dev_priv = dev->dev_private;
	struct drm_property *prop;

	prop = dev_priv->plane_zpos_property;
	if (!prop) {
		prop = drm_property_create_range(dev, DRM_MODE_PROP_IMMUTABLE,
						 "zpos", 0, MAX_PLANE - 1);
		if (!prop)
			return;

		dev_priv->plane_zpos_property = prop;
	}

	drm_object_attach_property(&plane->base, prop, zpos);
}

int mediatek_plane_init(struct drm_device *dev,
		      struct mediatek_drm_plane *mediatek_plane,
		      unsigned long possible_crtcs, enum drm_plane_type type,
		      unsigned int zpos)
{
	int err;

	err = drm_universal_plane_init(dev, &mediatek_plane->base,
		possible_crtcs, &mediatek_plane_funcs, formats,
		ARRAY_SIZE(formats), type);

	if (err) {
		DRM_ERROR("failed to initialize plane\n");
		return err;
	}

	drm_plane_helper_add(&mediatek_plane->base, &plane_helper_funcs);

	mediatek_plane->zpos = zpos;

	if (type == DRM_PLANE_TYPE_OVERLAY)
		mediatek_plane_attach_zpos_property(&mediatek_plane->base,
			zpos);

	return 0;
}
