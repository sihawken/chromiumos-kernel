// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Frederic Chen <frederic.chen@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

#include <linux/device.h>
#include <linux/platform_device.h>
#include "mtk_cam.h"
#include "mtk_cam-ctx.h"
#include "mtk_cam-v4l2.h"

static struct mtk_cam_ctx_format meta_fmts[] = {
	{
		.fmt.meta = {
			.dataformat = V4L2_META_FMT_MTISP_PARAMS,
			.buffersize = 128 * PAGE_SIZE,
		},
	},
	{
		.fmt.meta = {
			.dataformat = V4L2_META_FMT_MTISP_3A,
			.buffersize = 300 * PAGE_SIZE,
		},
	},
	{
		.fmt.meta = {
			.dataformat = V4L2_META_FMT_MTISP_AF,
			.buffersize = 160 * PAGE_SIZE,
		},
	},
	{
		.fmt.meta = {
			.dataformat = V4L2_META_FMT_MTISP_LCS,
			.buffersize = 128 * PAGE_SIZE,
		},
	},
	{
		.fmt.meta = {
			.dataformat = V4L2_META_FMT_MTISP_LMV,
			.buffersize = 128 * PAGE_SIZE,
		},
	},
};

static struct mtk_cam_ctx_format out_fmts[] = {
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_B10,
			.depth		= { 10 },
			.row_depth	= { 10 },
			.num_planes	= 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_F10,
			.depth		= { 15 },
			.row_depth	= { 15 },
			.num_planes	= 1,
		},
	},
};

static struct mtk_cam_ctx_queue_desc
	output_queues[MTK_CAM_CTX_P1_TOTAL_OUTPUT] = {
	{
		.id = MTK_CAM_CTX_P1_META_IN_0,
		.name = "meta intput",
		.capture = 0,
		.image = 0,
		.smem_alloc = 1,
		.fmts = meta_fmts,
		.num_fmts = ARRAY_SIZE(meta_fmts),
		.default_fmt_idx = 0,
	},
};

static struct mtk_cam_ctx_queue_desc
	capture_queues[MTK_CAM_CTX_P1_TOTAL_CAPTURE] = {
	{
		.id = MTK_CAM_CTX_P1_MAIN_STREAM_OUT,
		.name = "main stream",
		.capture = 1,
		.image = 1,
		.smem_alloc = 0,
		.dma_port = R_IMGO,
		.fmts = out_fmts,
		.num_fmts = ARRAY_SIZE(out_fmts),
		.default_fmt_idx = 0,

	},
	{
		.id = MTK_CAM_CTX_P1_PACKED_BIN_OUT,
		.name = "packed out",
		.capture = 1,
		.image = 1,
		.smem_alloc = 0,
		.dma_port = R_RRZO,
		.fmts = out_fmts,
		.num_fmts = ARRAY_SIZE(out_fmts),
		.default_fmt_idx = 1,

	},
	{
		.id = MTK_CAM_CTX_P1_META_OUT_0,
		.name = "partial meta 0",
		.capture = 1,
		.image = 0,
		.smem_alloc = 0,
		.dma_port = R_AAO | R_FLKO | R_PSO,
		.fmts = meta_fmts,
		.num_fmts = ARRAY_SIZE(meta_fmts),
		.default_fmt_idx = 1,
	},
	{
		.id = MTK_CAM_CTX_P1_META_OUT_1,
		.name = "partial meta 1",
		.capture = 1,
		.image = 0,
		.smem_alloc = 0,
		.dma_port = R_AFO,
		.fmts = meta_fmts,
		.num_fmts = ARRAY_SIZE(meta_fmts),
		.default_fmt_idx = 2,
	},
	{
		.id = MTK_CAM_CTX_P1_META_OUT_2,
		.name = "partial meta 2",
		.capture = 1,
		.image = 0,
		.smem_alloc = 0,
		.dma_port = R_LCSO,
		.fmts = meta_fmts,
		.num_fmts = ARRAY_SIZE(meta_fmts),
		.default_fmt_idx = 3,
	},
	{
		.id = MTK_CAM_CTX_P1_META_OUT_3,
		.name = "partial meta 3",
		.capture = 1,
		.image = 0,
		.smem_alloc = 0,
		.dma_port = R_LMVO,
		.fmts = meta_fmts,
		.num_fmts = ARRAY_SIZE(meta_fmts),
		.default_fmt_idx = 4,
	},
};

static struct mtk_cam_ctx_queues_setting queues_setting = {
	.master = MTK_CAM_CTX_P1_MAIN_STREAM_OUT,
	.output_queue_descs = output_queues,
	.total_output_queues = MTK_CAM_CTX_P1_TOTAL_OUTPUT,
	.capture_queue_descs = capture_queues,
	.total_capture_queues = MTK_CAM_CTX_P1_TOTAL_CAPTURE,
};

/* MTK ISP context initialization */
int mtk_cam_ctx_p1_init(struct mtk_cam_ctx *ctx)
{
	/* Initialize main data structure */
	return mtk_cam_ctx_core_queue_setup(ctx, &queues_setting);
}
EXPORT_SYMBOL_GPL(mtk_cam_ctx_p1_init);
