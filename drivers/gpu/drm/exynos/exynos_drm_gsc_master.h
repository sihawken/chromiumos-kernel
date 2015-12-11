/*
 * Copyright (C) 2015 Google, Inc.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef _EXYNOS_DRM_GSC_MASTER_H_
#define _EXYNOS_DRM_GSC_MASTER_H_

#define MAX_GSC 4

struct drm_device;
struct drm_framebuffer;

int gsc_master_register_gsc(struct drm_device *drm_dev,
		struct device *gsc_dev, int gsc_id);
int gsc_master_unregister_gsc(struct drm_device *drm_dev,
		struct device *gsc_dev, int gsc_id);
bool gsc_master_fimd_win_supported(struct drm_device *drm_dev, int win);
int gsc_master_fimd_plane_commit(struct drm_device *drm_dev, int win,
		struct drm_framebuffer *fb, u32 in_width, u32 in_height,
		u32 out_width, u32 out_height);
int gsc_master_fimd_plane_disable(struct drm_device *drm_dev, int win);
u32 gsc_master_get_current_plane_addr(struct drm_device *drm_dev, int win);

#endif /* _EXYNOS_DRM_GSC_MASTER_H_ */
