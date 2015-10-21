/*
 * Copyright (c) 2015 MediaTek Inc.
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

#ifndef MTK_DRM_CRTC_H
#define MTK_DRM_CRTC_H

#include <drm/drm_sync_helper.h>
#include "mtk_drm_plane.h"

#define OVL_LAYER_NR	4

struct mtk_crtc_ddp_context;

/*
 * MediaTek specific crtc structure.
 *
 * @base: crtc object.
 * @pipe: a crtc index created at load() with a new crtc object creation
 *	and the crtc object would be set to private->crtc array
 *	to get a crtc object corresponding to this pipe from private->crtc
 *	array when irq interrupt occurred. the reason of using this pipe is that
 *	drm framework doesn't support multiple irq yet.
 *	we can refer to the crtc to current hardware interrupt occurred through
 *	this pipe value.
 * @enabled: crtc enabled
 * @ctx: mtk crtc context object
 * @event: drm pending vblank event
 * @pending_needs_vblank: Need to send event in vblank.
 */
struct mtk_drm_crtc {
	struct drm_crtc				base;
	unsigned int				pipe;
	bool					enabled;
	struct mtk_crtc_ddp_context		*ctx;

	struct drm_pending_vblank_event		*event;
	unsigned int				pending_update;
	bool					do_flush;
	bool					pending_needs_vblank;
};

struct mtk_crtc_ddp_context {
	struct device			*dev;
	struct drm_device		*drm_dev;
	struct mtk_drm_crtc		*crtc;
	struct mtk_drm_plane		planes[OVL_LAYER_NR];
	int				pipe;

	void __iomem			*config_regs;
	struct device			*mutex_dev;
	u32				ddp_comp_nr;
	struct mtk_ddp_comp		*ddp_comp;

	bool				pending_config;
	unsigned int			pending_width;
	unsigned int			pending_height;
	unsigned int			pending_framerate;

	bool				pending_ovl_config[OVL_LAYER_NR];
	bool				pending_ovl_enable[OVL_LAYER_NR];
	unsigned int			pending_ovl_addr[OVL_LAYER_NR];
	unsigned int			pending_ovl_pitch[OVL_LAYER_NR];
	unsigned int			pending_ovl_format[OVL_LAYER_NR];
	int				pending_ovl_x[OVL_LAYER_NR];
	int				pending_ovl_y[OVL_LAYER_NR];
	unsigned int			pending_ovl_size[OVL_LAYER_NR];
	bool				pending_ovl_dirty[OVL_LAYER_NR];
};

#define to_mtk_crtc(x) container_of(x, struct mtk_drm_crtc, base)

int mtk_drm_crtc_enable_vblank(struct drm_device *drm, int pipe);
void mtk_drm_crtc_disable_vblank(struct drm_device *drm, int pipe);
void mtk_drm_crtc_check_flush(struct mtk_drm_crtc *mtk_crtc);
void mtk_drm_crtc_plane_config(struct mtk_drm_crtc *crtc, unsigned int idx,
				  bool enable, dma_addr_t addr);
void mtk_drm_crtc_commit(struct mtk_drm_crtc *crtc);

#endif /* MTK_DRM_CRTC_H */
