/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __MTK_DISP_PSEUDO_OVL_H__
#define __MTK_DISP_PSEUDO_OVL_H__

#include <drm/mediatek_drm.h>

void mtk_pseudo_ovl_start(struct device *dev);
void mtk_pseudo_ovl_stop(struct device *dev);
int mtk_pseudo_ovl_clk_enable(struct device *dev);
void mtk_pseudo_ovl_clk_disable(struct device *dev);
void mtk_pseudo_ovl_config(struct device *dev, unsigned int w, unsigned int h,
			   unsigned int vrefresh, unsigned int bpc,
			   struct cmdq_pkt *cmdq_pkt);
void mtk_pseudo_ovl_layer_config(struct device *dev, unsigned int idx,
				 struct mtk_plane_state *state,
				 struct cmdq_pkt *cmdq_pkt);

#endif

