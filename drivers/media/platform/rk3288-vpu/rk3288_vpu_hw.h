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

#include "vpu/vcodec_service.h"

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

	/* maybe replace it with a gloable work_queue in rk3288_vpu_dev*/
	struct workqueue_struct *work_queue;

	uint32_t session_id;
	uint32_t dct_partition_offset;
	uint32_t hdr_size;

	/* for hardware to store output bufs' sizes */
	struct dma_addr ctrl_buf;

	/* mv buffer for encode */
	struct dma_addr mv_buf;

	/* ref & rec bufs */
	struct dma_addr ext_buf;

	/* reference buffer */
	dma_addr_t ref_buf;
};

#endif /*_RK3288_VPU_HW_*/
