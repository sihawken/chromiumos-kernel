/*
 * Rockchip RK3288 VPU codec driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Alpha Lin <Alpha.Lin@rock-chips.com>
 *
 * Copyright (C) 2014 Google, Inc.
 *	Tomasz Figa <tfiga@chromium.org>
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

#ifndef _RK3288_VPU_HW_
#define _RK3288_VPU_HW_

#include <linux/types.h>
#include <linux/kernel.h>

/* TODO:fix these with vcodec_service.h */
#if 0
#include "vpu/vcodec_service.h"
#else
struct memory_area {
	void *data;
	size_t size;
};

enum VPU_CLIENT_TYPE {
	VPU_ENC = 0x0,
	VPU_DEC = 0x1,
	VPU_PP = 0x2,
	VPU_DEC_PP = 0x3,
	VPU_TYPE_BUTT,
};

#define vcodec_create_session(...) (0)
#define vcodec_reclaim_session(...)
#define vcodec_set_client_type(...)
#define vcodec_set_reg(...)
#define vcodec_get_reg(...) (0)
#endif

#define DEBUG

#ifdef DEBUG
extern int debug;

#define vpu_debug(level, fmt, args...)				\
	do {							\
		if (debug >= level)				\
			pr_info("%s:%d: " fmt,	                \
				 __func__, __LINE__, ##args);	\
	} while (0)
#else
#define vpu_debug(level, fmt, args...)
#endif

#define vpu_debug_enter()   vpu_debug(0, "enter\n")

#define vpu_debug_enter_t(type)		\
			do { \
				if (type == \
				    V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) { \
					vpu_debug(0, "enter dst\n"); \
				} else { \
					vpu_debug(0, "enter src\n"); \
				} \
			} while (0)

#define vpu_debug_leave() vpu_debug(0, "leave\n")

#define vpu_err(fmt, args...)				\
		pr_err("%s:%d: " fmt, __func__, __LINE__, ##args)

enum vpu_codec_mode {
	RK_VPU_CODEC_NONE = -1,
	RK_VPU_CODEC_H264D,
	RK_VPU_CODEC_VP8D,
	RK_VPU_CODEC_H264E,
	RK_VPU_CODEC_VP8E
};

/**
 * enum vpu_fmt_type - type of the pixelformat
 */
enum vpu_fmt_type {
	VPU_FMT_DEC,
	VPU_FMT_ENC,
	VPU_FMT_RAW,
};

#define CTRL_BUF_SIZE		1024

struct dma_addr {
	dma_addr_t dma_addr;
	void *vir_addr;
};

struct rk3288_vpu_hw_ctx {
	uint32_t session_id;
	uint32_t ext_ctrl_buf_size;
	struct dma_addr ctrl_buf;
	struct dma_addr *ext_ctrl_bufs;
};

#endif /*_RK3288_VPU_HW_*/
