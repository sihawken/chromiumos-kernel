/*
 * udl_cursor.c
 *
 * Copyright (c) 2015 The Chromium OS Authors
 *
 * This program is free software; you can redistribute  it and/or modify it
 * under  the terms of  the GNU General  Public License as published by the
 * Free Software Foundation;  either version 2 of the  License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include <drm/drmP.h>
#include <drm/drm_crtc_helper.h>

#include "udl_cursor.h"
#include "udl_drv.h"

#define UDL_CURSOR_W 64
#define UDL_CURSOR_H 64
#define UDL_CURSOR_BUF (UDL_CURSOR_W * UDL_CURSOR_H)

/*
 * UDL drm cursor private structure.
 */
struct udl_cursor {
	uint32_t buffer[UDL_CURSOR_BUF];
	bool enabled;
	int x;
	int y;
};

int udl_cursor_init(struct drm_device *dev, struct udl_cursor **cursor)
{
	struct udl_cursor *new_cursor = kzalloc(sizeof(struct udl_cursor), GFP_KERNEL);
	if (!new_cursor)
		return -ENOMEM;

	*cursor = new_cursor;
	return 0;
}

void udl_cursor_fini(struct udl_cursor *cursor)
{
	kfree(cursor);
}

static inline uint32_t pixel32_to_val16_and_mask(const uint32_t pixel)
{
	uint32_t retval;
	retval = (((pixel >> 3) & 0x001f) |
		  ((pixel >> 5) & 0x07e0) |
		  ((pixel >> 8) & 0xf800) |
		  (((pixel >> 24) - 1) & 0xffff0000));
	return retval;
}

void udl_cursor_get_hline(struct udl_cursor *cursor,
		u32 **cursor_ptr, u32 *cursor_offset, u32 *cursor_width,
		int x, int y)
{
	u32 *hline_ptr;
	if (!cursor || !cursor->enabled ||
		x >= cursor->x + UDL_CURSOR_W ||
		y < cursor->y || y >= cursor->y + UDL_CURSOR_H) {
		*cursor_ptr = NULL;
		return;
	}

	hline_ptr = &cursor->buffer[UDL_CURSOR_W * (y - cursor->y)];
	if (x < cursor->x) {
		*cursor_ptr = hline_ptr;
		*cursor_offset = (cursor->x - x);
		*cursor_width = UDL_CURSOR_W;
	} else {
		*cursor_ptr = &hline_ptr[x - cursor->x];
		*cursor_offset = 0;
		*cursor_width = UDL_CURSOR_W - (x - cursor->x);
	}
}

static int udl_cursor_copy(struct udl_cursor *cursor,
		struct drm_gem_object *obj)
{
	struct udl_gem_object *udl_gem_obj;
	uint32_t *src_ptr, *dst_ptr;
	int i, j, ret;

	/* map src buffer to kvaddr */
	udl_gem_obj = to_udl_bo(obj);
	if (!udl_gem_obj->vmapping) {
		ret = udl_gem_vmap(udl_gem_obj);
		if (ret != 0 || !udl_gem_obj->vmapping) {
			DRM_ERROR("failed to vmap cursor\n");
			return ret;
		}
	}

	src_ptr = (uint32_t *)udl_gem_obj->vmapping;
	dst_ptr = (uint32_t *)cursor->buffer;

	/* copy data from src to dst */
	for (i = 0; i < UDL_CURSOR_H; ++i) {
		for (j = 0; j < UDL_CURSOR_W; ++j)
			dst_ptr[j] = pixel32_to_val16_and_mask(src_ptr[j]);
		src_ptr += UDL_CURSOR_W;
		dst_ptr += UDL_CURSOR_W;
	}
	ret = 0;

	udl_gem_vunmap(udl_gem_obj);
	return ret;
}

int udl_cursor_set(struct drm_crtc *crtc, struct drm_file *file,
		uint32_t handle, uint32_t width, uint32_t height,
		struct udl_cursor *cursor)
{
	if (handle) {
		struct drm_gem_object *obj;
		int err;
		/* Currently we only support 64x64 cursors */
		if (width != UDL_CURSOR_W || height != UDL_CURSOR_H) {
			DRM_ERROR("we currently only support %dx%d cursors\n",
					UDL_CURSOR_W, UDL_CURSOR_H);
			return -EINVAL;
		}
		obj = drm_gem_object_lookup(crtc->dev, file, handle);
		if (!obj) {
			DRM_ERROR("failed to lookup gem object.\n");
			return -EINVAL;
		}
		err = udl_cursor_copy(cursor, obj);
		drm_gem_object_unreference(obj);
		if (err != 0) {
			DRM_ERROR("failed to copy cursor.\n");
			return err;
		}
		cursor->enabled = true;
	} else {
		cursor->enabled = false;
	}

	return 0;
}

int udl_cursor_move(struct drm_crtc *crtc, int x, int y,
		struct udl_cursor *cursor)
{
	cursor->x = x;
	cursor->y = y;
	return 0;
}
