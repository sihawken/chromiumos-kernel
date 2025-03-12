/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2025 MediaTek Inc.
 */

#ifndef __MTK_DISP_OVL_H__
#define __MTK_DISP_OVL_H__

bool mtk_ovl_is_10bit_rgb(unsigned int fmt);
bool mtk_ovl_is_ignore_pixel_alpha(struct mtk_plane_state *state, unsigned int blend_mode);
unsigned int mtk_ovl_get_blend_mode(struct mtk_plane_state *state, unsigned int blend_modes);
unsigned int mtk_ovl_fmt_convert(unsigned int fmt, unsigned int blend_mode,
				 bool fmt_rgb565_is_0, bool color_convert,
				 u8 clrfmt_shift, u32 clrfmt_man, u32 byte_swap, u32 rgb_swap);

#endif // __MTK_MDP_RDMA_H__
