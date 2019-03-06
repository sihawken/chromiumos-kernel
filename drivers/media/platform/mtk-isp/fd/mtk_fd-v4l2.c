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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/device.h>
#include <linux/platform_device.h>
#include "mtk_fd.h"
#include "mtk_fd-ctx.h"

#define MTK_FD_DEV_FD_NAME     "MTK-FD-V4L2"

/* Input: YUV image */
#define MTK_FD_CTX_FD_YUV_IN		(0)
/* Input: FD Configuration */
#define MTK_FD_CTX_FD_CONFIG_IN		(1)
#define MTK_FD_CTX_FD_TOTAL_OUTPUT	(2)

/* OUT: FD output devices*/
#define MTK_FD_CTX_FD_OUT		(2)
#define MTK_FD_CTX_FD_TOTAL_CAPTURE	(1)

static int mtk_fd_ctx_fd_open(struct mtk_fd_ctx *dev_ctx,
			      struct mtk_fd_ctx_open_param *param);

static int mtk_fd_ctx_fd_release(struct mtk_fd_ctx *dev_ctx,
				 struct mtk_fd_ctx_release_param *param);

static int mtk_fd_ctx_fd_streamon(struct mtk_fd_ctx *dev_ctx,
				  struct mtk_fd_ctx_streamon_param *param);

static int mtk_fd_ctx_fd_streamoff(struct mtk_fd_ctx *dev_ctx,
				   struct mtk_fd_ctx_streamoff_param *param);

static int mtk_fd_ctx_fd_start(struct mtk_fd_ctx *dev_ctx,
			       struct mtk_fd_ctx_start_param *param);

/* The implementation of FD device context operation */
struct mtk_fd_ctx_ops mtk_fd_ctx_fd_ops = {
	.open = mtk_fd_ctx_fd_open,
	.release = mtk_fd_ctx_fd_release,
	.start = mtk_fd_ctx_fd_start,
	.finish = mtk_fd_ctx_core_job_finish,
	.streamon = mtk_fd_ctx_fd_streamon,
	.streamoff = mtk_fd_ctx_fd_streamoff,
};

/* The setting for the quick conifgurtion provided */
/* by mtk_fd_ctx_core_steup */
struct mtk_fd_ctx_setting mtk_fd_ctx_fd_setting = {
	.device_name = MTK_FD_DEV_FD_NAME,
	.ops = &mtk_fd_ctx_fd_ops,
};

static struct mtk_fd_ctx_format fd_param_fmts[] = {
	{
		.fmt.meta = {
		.dataformat = V4L2_META_FMT_MTISP_PARAMS,
		.max_buffer_size = 1024 * 30,
		},
	},
};

static struct mtk_fd_ctx_format in_fmts[] = {
	{
		.fmt.img = {
			.pixelformat  = V4L2_PIX_FMT_VYUY,
			.depth    = { 16 },
			.row_depth  = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat  = V4L2_PIX_FMT_YUYV,
			.depth    = { 16 },
			.row_depth  = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat  = V4L2_PIX_FMT_YVYU,
			.depth	  = { 16 },
			.row_depth  = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat  = V4L2_PIX_FMT_UYVY,
			.depth    = { 16 },
			.row_depth  = { 16 },
			.num_planes = 1,
		},
	},
};

static struct mtk_fd_ctx_queue_desc
output_queues[MTK_FD_CTX_FD_TOTAL_OUTPUT] = {
	{
		.id = MTK_FD_CTX_FD_YUV_IN,
		.name = "FDInput",
		.capture = 0,
		.image = 1,
		.fmts = in_fmts,
		.num_fmts = ARRAY_SIZE(in_fmts),
		.default_fmt_idx = 1,
	},
	{
		.id = MTK_FD_CTX_FD_CONFIG_IN,
		.name = "FDConfig",
		.capture = 0,
		.image = 0,
		.fmts = fd_param_fmts,
		.num_fmts = 1,
		.default_fmt_idx = 0,
	},
};

static struct mtk_fd_ctx_queue_desc
capture_queues[MTK_FD_CTX_FD_TOTAL_CAPTURE] = {
	{
		.id = MTK_FD_CTX_FD_OUT,
		.name = "FDOutput",
		.capture = 1,
		.image = 0,
		.fmts = fd_param_fmts,
		.num_fmts = 1,
		.default_fmt_idx = 0,
	},
};

static struct mtk_fd_ctx_queues_setting queues_setting = {
	.master = MTK_FD_CTX_FD_OUT,
	.output_queue_descs = output_queues,
	.total_output_queues = MTK_FD_CTX_FD_TOTAL_OUTPUT,
	.capture_queue_descs = capture_queues,
	.total_capture_queues = MTK_FD_CTX_FD_TOTAL_CAPTURE,
};

static int mtk_fd_ctx_fd_start(struct mtk_fd_ctx *dev_ctx,
			       struct mtk_fd_ctx_start_param *param)
{
	struct platform_device *pdev = dev_ctx->pdev;
	int ret = 0;
	struct v4l2_fd_param fd_param;
	struct mtk_fd_ctx_buffer *ctx_buf_yuv_in = NULL;
	struct mtk_fd_ctx_buffer *ctx_buf_meta_in = NULL;
	struct mtk_fd_ctx_buffer *ctx_buf_meta_out = NULL;

	int i = 0;
	int scan_queue_idx[] = {
	MTK_FD_CTX_FD_YUV_IN, MTK_FD_CTX_FD_CONFIG_IN,
	MTK_FD_CTX_FD_OUT};
	int total_buffer_scan = ARRAY_SIZE(scan_queue_idx);

	if (!pdev || !param) {
		dev_err(&pdev->dev,
			"pdev(%llx) and param(%llx) in start can't be NULL\n",
			(long long)pdev, (long long)param);
		return -EINVAL;
	}

	dev_info(&pdev->dev,
		 "start: pdev(%llx), frame(%x)\n",
		 (long long)pdev, param->frame_bundle->id);

	/* Dump all information carried in this param */
	for (i = 0; i < total_buffer_scan; i++) {
		int queue_idx = scan_queue_idx[i];
		dma_addr_t daddr;
		void *vaddr = NULL;
		struct mtk_fd_ctx_buffer *buf =
			param->frame_bundle->buffers[queue_idx];

		dev_info(&pdev->dev, "get buf, queue = %d, addr = 0x%llx\n",
			 queue_idx, (long long)buf);

		if (!buf) {
			dev_warn(&pdev->dev,
				 "CTX buf(frame=%d, queue=%d) is NULL\n",
				 param->frame_bundle->id, queue_idx);
			continue;
		}

		daddr = buf->daddr;
		vaddr = buf->vaddr;

		if (buf->image) {
			struct v4l2_pix_format_mplane *pix_fmt =
				&buf->fmt.pix_mp;

			if (!pix_fmt)
				dev_warn(&pdev->dev,
					 "v4l2_pix_format is NULL,  queue=%d\n",
					 queue_idx);
			else
				dev_info(&pdev->dev,
					 "frm(%d):w(%d),h(%d),fmt(%d),sz(%d)\n",
					 buf->frame_id, pix_fmt->width,
					 pix_fmt->height, pix_fmt->pixelformat,
					 pix_fmt->plane_fmt[0].sizeimage);
		} else {
			struct v4l2_meta_format *meta_fmt = &buf->fmt.meta;

			if (!meta_fmt)
				dev_warn(&pdev->dev,
					 "meta_fmt is NULL, queue=%d\n",
					 queue_idx);
			else
				dev_info(&pdev->dev,
					 "frm(%d):mtype(%d),size(%d)\n",
					 buf->frame_id, meta_fmt->dataformat,
					 meta_fmt->buffersize);
		}
	}

	/* Fill fd_params for FD driver */
	memset(&fd_param, 0, sizeof(struct v4l2_fd_param));

	fd_param.frame_id = param->frame_bundle->id;

	/* Img-in buffer */
	ctx_buf_yuv_in = param->frame_bundle->buffers[MTK_FD_CTX_FD_YUV_IN];
	if (ctx_buf_yuv_in) {
		fd_param.src_img.iova =
			(uint32_t)ctx_buf_yuv_in->daddr;
		fd_param.src_img.va =
			(uint64_t)ctx_buf_yuv_in->vaddr;
		fd_param.src_img_h =
			(uint16_t)ctx_buf_yuv_in->fmt.pix_mp.height;
		fd_param.src_img_w =
			(uint16_t)ctx_buf_yuv_in->fmt.pix_mp.width;

		/* Dump IPI parameters */
		dev_info(&pdev->dev,
			 "FD img:w(%d),h(%d),size(%d),va(0x%llx),iova(0x%llx)",
			 fd_param.src_img_h,
			 fd_param.src_img_w,
			 ctx_buf_yuv_in->fmt.pix_mp.plane_fmt[0].sizeimage,
			 (unsigned long long)fd_param.src_img.va,
			 (unsigned long long)fd_param.src_img.iova);
	}

	/* Meta-in buffer */
	ctx_buf_meta_in =
		param->frame_bundle->buffers[MTK_FD_CTX_FD_CONFIG_IN];
	if (ctx_buf_meta_in) {
		pr_info("FD meta in: pa(0x%llx), va(0x%llx), iova(0x%llx)\n",
			(unsigned long long)ctx_buf_meta_in->paddr,
			(unsigned long long)ctx_buf_meta_in->vaddr,
			(unsigned long long)ctx_buf_meta_in->daddr);
		fd_param.fd_user_param.va = (uint64_t)ctx_buf_meta_in->vaddr;
		fd_param.fd_user_param.pa = (uint32_t)ctx_buf_meta_in->paddr;
		fd_param.fd_user_param.iova = (uint32_t)ctx_buf_meta_in->daddr;
	} else {
		dev_err(&pdev->dev, "meta in is null!\n");
		fd_param.fd_user_param.pa = 0;
		fd_param.fd_user_param.va = 0;
		fd_param.fd_user_param.iova = 0;
	}

	/* Meta-out buffer */
	ctx_buf_meta_out = param->frame_bundle->buffers[MTK_FD_CTX_FD_OUT];
	if (ctx_buf_meta_out) {
		pr_info("FD meta out: pa(0x%llx), va(0x%llx), iova(0x%llx)\n",
			(unsigned long long)ctx_buf_meta_out->paddr,
			(unsigned long long)ctx_buf_meta_out->vaddr,
			(unsigned long long)ctx_buf_meta_out->daddr);
		fd_param.fd_user_result.va = (uint64_t)ctx_buf_meta_out->vaddr;
		fd_param.fd_user_result.pa = (uint32_t)ctx_buf_meta_out->paddr;
		fd_param.fd_user_result.iova =
					(uint32_t)ctx_buf_meta_out->daddr;
	} else {
		dev_err(&pdev->dev, "meta out is null!\n");
		fd_param.fd_user_result.pa = 0;
		fd_param.fd_user_result.va = 0;
		fd_param.fd_user_result.iova = 0;
	}

	dev_info(&pdev->dev,
		 "Delegate job to mtk_fd_enqueue: pdev(0x%llx), frame(%d)\n",
		 (long long)pdev, param->frame_bundle->id);
	ret = mtk_fd_enqueue(pdev, &fd_param);

	if (ret) {
		dev_warn(&pdev->dev, "mtk_fd_enqueue failed: %d\n", ret);
		return -EBUSY;
	}

	return 0;
}

static int mtk_fd_ctx_fd_open(struct mtk_fd_ctx *dev_ctx,
			      struct mtk_fd_ctx_open_param *param)
{
	struct platform_device *pdev = dev_ctx->pdev;

	dev_dbg(&pdev->dev,
		"mtk_fd_fd_open: pdev(%llx), enabled DMA port %x\n",
		(long long)pdev, param->enabled_dma_ports);
	return mtk_fd_open(pdev);
}

static int mtk_fd_ctx_fd_release(struct mtk_fd_ctx *dev_ctx,
				 struct mtk_fd_ctx_release_param *param)
{
	struct platform_device *pdev = dev_ctx->pdev;

	dev_dbg(&pdev->dev,
		"release: pdev(%llx)\n", (long long)pdev);
	return mtk_fd_release(pdev);
}

static int mtk_fd_ctx_fd_streamon(struct mtk_fd_ctx *dev_ctx,
				  struct mtk_fd_ctx_streamon_param *param)
{
	struct platform_device *pdev = dev_ctx->pdev;
	unsigned short ctx_id = dev_ctx->ctx_id;

	dev_dbg(&pdev->dev,
		"streamon: pdev(%llx), ctx(%d)\n", (long long)pdev, ctx_id);
	return mtk_fd_streamon(pdev, ctx_id);
}

static int mtk_fd_ctx_fd_streamoff(struct mtk_fd_ctx *dev_ctx,
				   struct mtk_fd_ctx_streamoff_param *param)
{
	struct platform_device *pdev = dev_ctx->pdev;
	unsigned short ctx_id = dev_ctx->ctx_id;

	dev_dbg(&pdev->dev,
		"streamoff: pdev(%llx), ctx(%d)\n", (long long)pdev, ctx_id);
	return mtk_fd_streamoff(pdev, ctx_id);
}

/* MTK ISP context initialization */
int mtk_fd_ctx_fd_init(struct mtk_fd_ctx *ctx)
{
	/* Initialize main data structure */
	mtk_fd_ctx_core_queue_setup(ctx, &queues_setting);
	return mtk_fd_ctx_core_steup(ctx, &mtk_fd_ctx_fd_setting);
}
EXPORT_SYMBOL_GPL(mtk_fd_ctx_fd_init);
