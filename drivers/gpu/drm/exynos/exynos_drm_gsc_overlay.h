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

#ifndef _EXYNOS_DRM_GSC_H_
#define _EXYNOS_DRM_GSC_H_

int gsc_poweron(struct device *gsc_dev);
int gsc_poweroff(struct device *gsc_dev);
int gsc_plane_commit(struct device *gsc_dev, struct drm_framebuffer *fb,
		u32 in_width, u32 in_height, u32 out_width, u32 out_height);
u32 gsc_get_current_plane_addr(struct device *gsc_dev);
int gsc_reset_if_needed(struct device *gsc_dev, struct drm_framebuffer *fb,
		u32 in_width, u32 in_height, u32 out_width, u32 out_height);

#endif /* _EXYNOS_DRM_GSC_H_ */
