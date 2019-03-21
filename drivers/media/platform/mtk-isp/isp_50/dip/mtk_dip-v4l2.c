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
#include "mtk_dip-ctx.h"
#include "mtk_dip.h"
#include "mtk_dip-v4l2.h"
#include "mtk-mdp3-regs.h"

#define MTK_DIP_DEV_DIP_MEDIA_MODEL_NAME "MTK-ISP-DIP-V4L2"
#define MTK_DIP_DEV_DIP_PREVIEW_NAME \
	MTK_DIP_DEV_DIP_MEDIA_MODEL_NAME
#define MTK_DIP_DEV_DIP_CAPTURE_NAME "MTK-ISP-DIP-CAP-V4L2"
#define MTK_DIP_DEV_DIP_REPROCESS_NAME "MTK-ISP-DIP-REP-V4L2"

/* The setting for the quick conifgurtion provided */
/* by mtk_dip_ctx_core_steup */
struct mtk_dip_ctx_setting mtk_dip_ctx_dip_preview_setting = {
	.device_name = MTK_DIP_DEV_DIP_PREVIEW_NAME,
};

struct mtk_dip_ctx_setting mtk_dip_ctx_dip_capture_setting = {
	.device_name = MTK_DIP_DEV_DIP_CAPTURE_NAME,
};

struct mtk_dip_ctx_setting mtk_dip_ctx_dip_reprocess_setting = {
	.device_name = MTK_DIP_DEV_DIP_REPROCESS_NAME,
};

static struct mtk_dip_ctx_format fw_param_fmts[] = {
	{
		.fmt.meta = {
			.dataformat = V4L2_META_FMT_MTISP_PARAMS,
			.max_buffer_size = 1024 * 128,
		},
	},
};

static struct mtk_dip_ctx_format lcei_fmts[] = {
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_B8,
			.mdp_color = MDP_COLOR_BAYER8,
			.depth = { 8 },
			.row_depth = { 8 },
			.num_planes = 1,
		},
	},
};

static struct mtk_dip_ctx_format in_fmts[] = {
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_B10,
			.mdp_color = MDP_COLOR_BAYER10,
			.depth = { 10 },
			.row_depth = { 10 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_F10,
			.mdp_color = MDP_COLOR_FULLG10,
			.depth = { 15 },
			.row_depth = { 15 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_VYUY,
			.mdp_color = MDP_COLOR_VYUY,
			.depth	 = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YUYV,
			.mdp_color = MDP_COLOR_YUYV,
			.depth	 = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YVYU,
			.mdp_color = MDP_COLOR_YVYU,
			.depth	 = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_NV12,
			.mdp_color = MDP_COLOR_NV12,
			.depth = { 12 },
			.row_depth = { 8 },
			.num_planes = 1,
		},
	}
};

static struct mtk_dip_ctx_format mdp_fmts[] = {
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_VYUY,
			.mdp_color = MDP_COLOR_VYUY,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YUYV,
			.mdp_color = MDP_COLOR_YUYV,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YVYU,
			.mdp_color = MDP_COLOR_YVYU,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YVU420,
			.mdp_color = MDP_COLOR_YV12,
			.depth = { 12 },
			.row_depth = { 8 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_NV12,
			.mdp_color = MDP_COLOR_NV12,
			.depth = { 12 },
			.row_depth = { 8 },
			.num_planes = 1,
		},
	}
};

static struct mtk_dip_ctx_format img2_fmts[] = {
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YUYV,
			.mdp_color = MDP_COLOR_YUYV,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
};

static struct mtk_dip_ctx_format img3_fmts[] = {
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_VYUY,
			.mdp_color = MDP_COLOR_VYUY,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YUYV,
			.mdp_color = MDP_COLOR_YUYV,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YVYU,
			.mdp_color = MDP_COLOR_YVYU,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YVU420,
			.mdp_color = MDP_COLOR_YV12,
			.depth = { 12 },
			.row_depth = { 8 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_NV12,
			.mdp_color = MDP_COLOR_NV12,
			.depth = { 12 },
			.row_depth = { 8 },
			.num_planes = 1,
		},
	}
};

static struct mtk_dip_ctx_queue_desc
	output_queues[MTK_DIP_CTX_P2_TOTAL_OUTPUT] = {
	{
		.id = MTK_DIP_CTX_P2_RAW_QUEUE_IN,
		.name = "Raw Input",
		.dynamic = 0,
		.capture = 0,
		.image = 1,
		.smem_alloc = 0,
		.fmts = in_fmts,
		.num_fmts = ARRAY_SIZE(in_fmts),
		.default_fmt_idx = 0,
	},
	{
		.id = MTK_DIP_CTX_P2_TUNING_QUEUE_IN,
		.name = "Tuning",
		.dynamic = 0,
		.capture = 0,
		.image = 0,
		.smem_alloc = 1,
		.fmts = fw_param_fmts,
		.num_fmts = 1,
		.default_fmt_idx = 0,
	},
	{
		.id = MTK_DIP_CTX_P2_VIPI_QUEUE_IN,
		.name = "Vipi Input",
		.dynamic = 0,
		.capture = 0,
		.image = 1,
		.smem_alloc = 0,
		.fmts = img3_fmts,
		.num_fmts = ARRAY_SIZE(img3_fmts),
		.default_fmt_idx = 1,
	},
	{
		.id = MTK_DIP_CTX_P2_LCEI_QUEUE_IN,
		.name = "LCEI Input",
		.dynamic = 0,
		.capture = 0,
		.image = 1,
		.smem_alloc = 0,
		.fmts = lcei_fmts,
		.num_fmts = ARRAY_SIZE(lcei_fmts),
		.default_fmt_idx = 1,
	},

};

static struct mtk_dip_ctx_queue_desc
	reprocess_output_queues[MTK_DIP_CTX_P2_TOTAL_OUTPUT] = {
	{
		.id = MTK_DIP_CTX_P2_RAW_QUEUE_IN,
		.name = "Raw Input",
		.dynamic = 0,
		.capture = 0,
		.image = 1,
		.smem_alloc = 0,
		.fmts = in_fmts,
		.num_fmts = ARRAY_SIZE(in_fmts),
		.default_fmt_idx = 5,
	},
	{
		.id = MTK_DIP_CTX_P2_TUNING_QUEUE_IN,
		.name = "Tuning",
		.dynamic = 0,
		.capture = 0,
		.image = 0,
		.smem_alloc = 1,
		.fmts = fw_param_fmts,
		.num_fmts = 1,
		.default_fmt_idx = 0,
	},
	{
		.id = MTK_DIP_CTX_P2_VIPI_QUEUE_IN,
		.name = "Vipi Input",
		.dynamic = 0,
		.capture = 0,
		.image = 1,
		.smem_alloc = 0,
		.fmts = img3_fmts,
		.num_fmts = ARRAY_SIZE(img3_fmts),
		.default_fmt_idx = 1,
	},
	{
		.id = MTK_DIP_CTX_P2_LCEI_QUEUE_IN,
		.name = "LCEI Input",
		.dynamic = 0,
		.capture = 0,
		.image = 1,
		.smem_alloc = 0,
		.fmts = lcei_fmts,
		.num_fmts = ARRAY_SIZE(lcei_fmts),
		.default_fmt_idx = 1,
	},

};

static struct mtk_dip_ctx_queue_desc
	capture_queues[MTK_DIP_CTX_P2_TOTAL_CAPTURE] = {
	{
		.id = MTK_DIP_CTX_P2_MDP0_QUEUE_OUT,
		.name = "MDP0",
		.dynamic = 1,
		.capture = 1,
		.image = 1,
		.smem_alloc = 0,
		.fmts = mdp_fmts,
		.num_fmts = ARRAY_SIZE(mdp_fmts),
		.default_fmt_idx = 1,
	},
	{
		.id = MTK_DIP_CTX_P2_MDP1_QUEUE_OUT,
		.name = "MDP1",
		.dynamic = 1,
		.capture = 1,
		.image = 1,
		.smem_alloc = 0,
		.fmts = mdp_fmts,
		.num_fmts = ARRAY_SIZE(mdp_fmts),
		.default_fmt_idx = 1,
	},
	{
		.id = MTK_DIP_CTX_P2_IMG2_QUEUE_OUT,
		.name = "IMG2",
		.dynamic = 0,
		.capture = 1,
		.image = 1,
		.smem_alloc = 0,
		.fmts = img2_fmts,
		.num_fmts = ARRAY_SIZE(img2_fmts),
		.default_fmt_idx = 0,
	},
	{
		.id = MTK_DIP_CTX_P2_IMG3_QUEUE_OUT,
		.name = "IMG3",
		.dynamic = 0,
		.capture = 1,
		.image = 1,
		.smem_alloc = 0,
		.fmts = img3_fmts,
		.num_fmts = ARRAY_SIZE(img3_fmts),
		.default_fmt_idx = 1,
	},
};

static struct mtk_dip_ctx_queues_setting preview_queues_setting = {
	.master = MTK_DIP_CTX_P2_RAW_QUEUE_IN,
	.output_queue_descs = output_queues,
	.total_output_queues = MTK_DIP_CTX_P2_TOTAL_OUTPUT,
	.capture_queue_descs = capture_queues,
	.total_capture_queues = MTK_DIP_CTX_P2_TOTAL_CAPTURE,
};

static struct mtk_dip_ctx_queues_setting capture_queues_setting = {
	.master = MTK_DIP_CTX_P2_RAW_QUEUE_IN,
	.output_queue_descs = output_queues,
	.total_output_queues = MTK_DIP_CTX_P2_TOTAL_OUTPUT,
	.capture_queue_descs = capture_queues,
	.total_capture_queues = MTK_DIP_CTX_P2_TOTAL_CAPTURE,
};

static struct mtk_dip_ctx_queues_setting reprocess_queues_setting = {
	.master = MTK_DIP_CTX_P2_RAW_QUEUE_IN,
	.output_queue_descs = reprocess_output_queues,
	.total_output_queues = MTK_DIP_CTX_P2_TOTAL_OUTPUT,
	.capture_queue_descs = capture_queues,
	.total_capture_queues = MTK_DIP_CTX_P2_TOTAL_CAPTURE,
};

static struct mtk_dip_ctx_desc mtk_dip_ctx_desc_dip_preview = {
	"proc_device_dip_preview", mtk_dip_ctx_dip_preview_init,};

static struct mtk_dip_ctx_desc mtk_dip_ctx_desc_dip_capture = {
	"proc_device_dip_capture", mtk_dip_ctx_dip_capture_init,};

static struct mtk_dip_ctx_desc mtk_dip_ctx_desc_dip_reprocess = {
	"proc_device_dip_reprocess", mtk_dip_ctx_dip_reprocess_init,};

int mtk_dip_ctx_dip_v4l2_init(struct platform_device *pdev,
			      struct mtk_dip_dev *isp_preview_dev,
			      struct mtk_dip_dev *isp_capture_dev,
			      struct mtk_dip_dev *isp_reprocess_dev)
{
	struct media_device *media_dev;
	struct v4l2_device *v4l2_dev;
	struct v4l2_ctrl_handler *ctrl_handler;
	int ret = 0;

	/* initialize the v4l2 common part */
	dev_info(&pdev->dev, "init v4l2 common part: dev=%llx\n",
		 (unsigned long long)&pdev->dev);

	media_dev = &isp_preview_dev->media_dev;
	v4l2_dev = &isp_preview_dev->v4l2_dev;
	ctrl_handler = &isp_preview_dev->ctx.ctrl_handler;

	ret = mtk_dip_media_register(&pdev->dev,
				     media_dev,
				     MTK_DIP_DEV_DIP_MEDIA_MODEL_NAME);

	ret = mtk_dip_v4l2_register(&pdev->dev,
				    media_dev,
				    v4l2_dev,
				    ctrl_handler);

	dev_info(&pdev->dev, "init v4l2 preview part\n");
	ret = mtk_dip_dev_core_init_ext(pdev,
					isp_preview_dev,
					&mtk_dip_ctx_desc_dip_preview,
					media_dev, v4l2_dev);

	if (ret)
		dev_err(&pdev->dev, "Preview v4l2 part init failed: %d\n", ret);

	dev_info(&pdev->dev, "init v4l2 capture part\n");

	ret = mtk_dip_dev_core_init_ext(pdev,
					isp_capture_dev,
					&mtk_dip_ctx_desc_dip_capture,
					media_dev, v4l2_dev);

	if (ret)
		dev_err(&pdev->dev, "Capture v4l2 part init failed: %d\n", ret);

	ret = mtk_dip_dev_core_init_ext(pdev,
					isp_reprocess_dev,
					&mtk_dip_ctx_desc_dip_reprocess,
					media_dev, v4l2_dev);

	if (ret)
		dev_err(&pdev->dev, "Reprocess v4l2 part init failed: %d\n", ret);

	return ret;
}

/* MTK DIP context initialization */
int mtk_dip_ctx_dip_preview_init(struct mtk_dip_ctx *preview_ctx)
{
	preview_ctx->ctx_id = MTK_DIP_CTX_P2_ID_PREVIEW;

	/* Initialize main data structure */
	mtk_dip_ctx_core_queue_setup(preview_ctx, &preview_queues_setting);

	return mtk_dip_ctx_core_steup(preview_ctx,
				      &mtk_dip_ctx_dip_preview_setting);
}
EXPORT_SYMBOL_GPL(mtk_dip_ctx_dip_preview_init);

int mtk_dip_ctx_dip_capture_init(struct mtk_dip_ctx *capture_ctx)
{
	capture_ctx->ctx_id =  MTK_DIP_CTX_P2_ID_CAPTURE;
	/* Initialize main data structure */
	mtk_dip_ctx_core_queue_setup(capture_ctx, &capture_queues_setting);

	return mtk_dip_ctx_core_steup(capture_ctx,
				      &mtk_dip_ctx_dip_capture_setting);
}
EXPORT_SYMBOL_GPL(mtk_dip_ctx_dip_capture_init);

int mtk_dip_ctx_dip_reprocess_init(struct mtk_dip_ctx *reprocess_ctx)
{
	reprocess_ctx->ctx_id =  MTK_DIP_CTX_P2_ID_REPROCESS;
	/* Initialize main data structure */
	mtk_dip_ctx_core_queue_setup(reprocess_ctx,
				     &reprocess_queues_setting);

	return mtk_dip_ctx_core_steup(reprocess_ctx,
				      &mtk_dip_ctx_dip_reprocess_setting);
}
EXPORT_SYMBOL_GPL(mtk_dip_ctx_dip_reprocess_init);
