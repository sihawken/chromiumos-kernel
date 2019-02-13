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
#include "mtk_cam-ctx.h"
#include "mtk_cam.h"
#include "mtk_cam-v4l2.h"

#define MTK_CAM_DEV_P1_NAME			"MTK-ISP-P1-V4L2"

static int mtk_cam_ctx_p1_open(struct mtk_cam_ctx *dev_ctx,
			       struct mtk_cam_ctx_open_param *param);

static int mtk_cam_ctx_p1_release(struct mtk_cam_ctx *dev_ctx,
				  struct mtk_cam_ctx_release_param *param);

static int mtk_cam_ctx_p1_start(struct mtk_cam_ctx *dev_ctx,
				struct mtk_cam_ctx_start_param *param);

static int mtk_cam_ctx_p1_streamon(struct mtk_cam_ctx *dev_ctx,
				   struct mtk_cam_ctx_streamon_param *param);

static int mtk_cam_ctx_p1_streamoff(struct mtk_cam_ctx *dev_ctx,
				    struct mtk_cam_ctx_streamoff_param *param);

/* The implementation of P1 device context operation */
struct mtk_cam_ctx_ops mtk_cam_ctx_p1_ops = {
	.open = mtk_cam_ctx_p1_open,
	.release = mtk_cam_ctx_p1_release,
	.start = mtk_cam_ctx_p1_start,
	.finish = mtk_cam_ctx_core_job_finish,
	.streamon = mtk_cam_ctx_p1_streamon,
	.streamoff = mtk_cam_ctx_p1_streamoff,
};

/* The setting for the quick conifgurtion provided */
/* by mtk_cam_ctx_core_steup */
struct mtk_cam_ctx_setting mtk_cam_ctx_p1_setting = {
	.device_name = MTK_CAM_DEV_P1_NAME,
	.ops = &mtk_cam_ctx_p1_ops,
};

static struct mtk_cam_ctx_format meta_fmts[] = {
	{
		.fmt.meta = {
			.dataformat = V4L2_META_FMT_MTISP_PARAMS,
			.max_buffer_size = 0x200000,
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
		.id = MTK_CAM_CTX_P1_META_OUT_0,
		.name = "partial meta 0",
		.capture = 1,
		.image = 0,
		.smem_alloc = 0,
		.dma_port = R_AAO | R_FLKO | R_PSO,
		.fmts = meta_fmts,
		.num_fmts = ARRAY_SIZE(meta_fmts),
		.default_fmt_idx = 0,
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
		.default_fmt_idx = 0,

	},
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
	mtk_cam_ctx_core_queue_setup(ctx, &queues_setting);
	return mtk_cam_ctx_core_steup(ctx, &mtk_cam_ctx_p1_setting);
}
EXPORT_SYMBOL_GPL(mtk_cam_ctx_p1_init);

static int mtk_cam_ctx_p1_open(struct mtk_cam_ctx *dev_ctx,
			       struct mtk_cam_ctx_open_param *param)
{
	struct platform_device *pdev = dev_ctx->pdev;

	dev_dbg(&pdev->dev,
		"open: pdev(%llx), enabled DMA port %x\n",
		(long long)pdev, param->enabled_dma_ports);
	mtk_isp_prepare(pdev, param);
	mtk_isp_open(pdev);
	return 0;
}

static int mtk_cam_ctx_p1_release(struct mtk_cam_ctx *dev_ctx,
				  struct mtk_cam_ctx_release_param *param)
{
	struct platform_device *pdev = dev_ctx->pdev;

	dev_dbg(&pdev->dev,
		"release: pdev(%llx)\n", (long long)pdev);
	mtk_isp_release(pdev);
	return 0;
}

static int mtk_cam_ctx_p1_start(struct mtk_cam_ctx *dev_ctx,
				struct mtk_cam_ctx_start_param *param)
{
	struct platform_device *pdev = dev_ctx->pdev;
	int i = 0;
	int scan_queue_idx[] = {MTK_CAM_CTX_P1_META_IN_0,
		MTK_CAM_CTX_P1_META_OUT_0, MTK_CAM_CTX_P1_META_OUT_1,
		MTK_CAM_CTX_P1_MAIN_STREAM_OUT,	MTK_CAM_CTX_P1_PACKED_BIN_OUT};
	int total_buffer_scan = ARRAY_SIZE(scan_queue_idx);

	if (!pdev || !param) {
		dev_err(&pdev->dev,
			"pdev(%llx) and param(%llx) in start can't be NULL\n",
			(long long)pdev, (long long)param);
		return -EINVAL;
	}

	dev_dbg(&pdev->dev,
		"trigger start op: pdev(%llx), frame(%x)\n",
		(long long)pdev, param->frame_bundle->id);

	/* Dump all information carried in this param */
	for (i = 0; i < total_buffer_scan; i++) {
		int queue_idx = scan_queue_idx[i];
		dma_addr_t daddr;
		void *vaddr = NULL;
		struct mtk_cam_ctx_buffer *buf =
			param->frame_bundle->buffers[queue_idx];

		if (!buf) {
			dev_dbg(&pdev->dev, "CTX buf(frame=%d, queue=%d) is NULL\n",
				param->frame_bundle->id, queue_idx);
			continue;
		}

		dev_dbg(&pdev->dev,
			"get buf, queue = %d, user_sequence = %d, addr = 0x%llx\n",
			queue_idx, buf->user_sequence, (long long)buf);

		daddr = buf->daddr;
		vaddr = buf->vaddr;

		if (buf->image) {
			struct v4l2_pix_format_mplane *pix_fmt =
				&buf->fmt.pix_mp;

			if (!pix_fmt)
				dev_warn(&pdev->dev, "v4l2_pix_format is NULL,  queue=%d\n",
					 queue_idx);
			else
				dev_dbg(&pdev->dev,
					"Buf f(%d):w(%d),h(%d),fmt(%d),color(%d),size(%d),useq(%d)\n",
					buf->frame_id,
					pix_fmt->width,	pix_fmt->height,
					pix_fmt->pixelformat,
					pix_fmt->colorspace,
					pix_fmt->plane_fmt[0].sizeimage,
					buf->user_sequence);
		} else {
			struct v4l2_meta_format *meta_fmt = &buf->fmt.meta;

			if (!meta_fmt)
				dev_warn(&pdev->dev, "meta_fmt is NULL,  queue=%d\n",
					 queue_idx);
			else
				dev_dbg(&pdev->dev,
					"Buf from frame(%d):metatype(%d),size(%d),useq(%d)\n",
					buf->frame_id, meta_fmt->dataformat,
					meta_fmt->buffersize,
					buf->user_sequence);
		}
	}

	mtk_isp_enqueue(pdev, param);
	return 0;
}

static int mtk_cam_ctx_p1_streamon(struct mtk_cam_ctx *dev_ctx,
				   struct mtk_cam_ctx_streamon_param *param)
{
	struct platform_device *pdev = dev_ctx->pdev;
	unsigned short ctx_id = dev_ctx->ctx_id;

	dev_dbg(&pdev->dev,
		"streamon: pdev(%llx), ctx(%d)\n", (long long)pdev, ctx_id);

	return mtk_isp_streamon(pdev, ctx_id);
}

static int mtk_cam_ctx_p1_streamoff(struct mtk_cam_ctx *dev_ctx,
				    struct mtk_cam_ctx_streamoff_param *param)
{
	struct platform_device *pdev = dev_ctx->pdev;
	unsigned short ctx_id = dev_ctx->ctx_id;

	dev_dbg(&pdev->dev,
		"streamoff: pdev(%llx), ctx(%d)\n", (long long)pdev, ctx_id);
	return mtk_isp_streamoff(pdev, ctx_id);
}
