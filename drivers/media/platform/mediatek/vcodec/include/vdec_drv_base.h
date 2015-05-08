/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: PC Chen <pc.chen@mediatek.com>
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

#ifndef _VDEC_DRV_BASE_
#define _VDEC_DRV_BASE_

#include "vdec_drv_if.h"

#define MAX_BUFFER_SIZE 21

struct vdec_common_if {
	int (*init)(unsigned long *h_vdec, void *ctx,
		    struct vdec_ringbuf *bs, struct vdec_seq_info *seq,
			enum vdec_video_fmt fmt);
	int (*decode)(unsigned long h_vdec, struct vdec_ringbuf *bs,
		      struct vdec_fb *fb, enum vdec_status *status);
	int (*get_param)(unsigned long h_vdec, enum vdec_get_type type,
			 void *in, void *out);
	int (*set_param)(unsigned long h_vdec, enum vdec_set_type type,
			 void *in);
	int (*deinit)(unsigned long h_vdec);
	struct vdec_fb *(*get_display_buffer)(unsigned long h_vdec);
	struct vdec_fb *(*get_free_buffer)(unsigned long h_vdec);
};

struct vdec_frm_bufs {
	bool disp_flag;
	struct vdec_fb *fb;
};

struct vdec_handle {
	bool drv_init_flag;
	bool flush_all_flag;
	enum vdec_video_fmt fmt;
	struct vdec_common_if *dec_if;
	unsigned long drv_handle;
	struct vdec_frm_bufs frm_bufs[MAX_BUFFER_SIZE];
	struct vdec_set_dec_mode dec_mode;
	struct mtk_vcodec_ctx *ctx;
};

#endif
