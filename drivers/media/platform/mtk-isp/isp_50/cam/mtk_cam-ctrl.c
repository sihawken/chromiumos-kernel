// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Ryan Yu <ryan.yu@mediatek.com>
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
#include "mtk_cam-dev.h"
#include "mtk_cam-ctrl.h"
#include "mtk_cam-v4l2.h"
#include "mtk_cam.h"
#include "mtk_cam-regs.h"

static int handle_ctrl_get_bin_info(struct v4l2_ctrl *ctrl)
{
	unsigned int width, height;
	struct mtk_cam_ctx *dev_ctx = ctrl->priv;
	struct isp_p1_device *p1_dev = get_p1_device(&dev_ctx->pdev->dev);
	struct mtk_cam_ctx_queue imgo_ctx_queue =
		dev_ctx->queue[MTK_CAM_CTX_P1_MAIN_STREAM_OUT];

	width = imgo_ctx_queue.fmt.pix_mp.width;
	height = imgo_ctx_queue.fmt.pix_mp.height;

	dev_dbg(&p1_dev->pdev->dev,
		"Get bin info w*h:(0x%x*0x%x)",
		width, height);

	ctrl->val = (width << 16) | height;

	return 0;
}

static int handle_ctrl_get_raw_path(struct v4l2_ctrl *ctrl)
{
	struct mtk_cam_ctx *ctx = ctrl->priv;
	struct isp_p1_device *p1_dev = get_p1_device(&ctx->pdev->dev);

	ctrl->val = p1_dev->isp_ctx.isp_raw_path;

	dev_dbg(&p1_dev->pdev->dev, "Get raw path:%d", ctrl->val);

	return 0;
}

static void handle_ctrl_set_raw_path(struct v4l2_ctrl *ctrl)
{
	struct mtk_cam_ctx *ctx = ctrl->priv;
	struct isp_p1_device *p1_dev = get_p1_device(&ctx->pdev->dev);

	p1_dev->isp_ctx.isp_raw_path = ctrl->val;

	dev_dbg(&p1_dev->pdev->dev, "Set raw path:%d", ctrl->val);
}

static int mtk_cam_ctx_g_ctrl(struct v4l2_ctrl *ctrl)
{
	switch (ctrl->id) {
	case V4L2_CID_PRIVATE_GET_BIN_INFO:
		handle_ctrl_get_bin_info(ctrl);
		break;
	case V4L2_CID_PRIVATE_RAW_PATH:
		handle_ctrl_get_raw_path(ctrl);
		break;
	default:
		break;
	}
	return 0;
}

static int mtk_cam_ctx_s_ctrl(struct v4l2_ctrl *ctrl)
{
	switch (ctrl->id) {
	case V4L2_CID_PRIVATE_RAW_PATH:
		handle_ctrl_set_raw_path(ctrl);
		break;
	default:
		break;
	}
	return 0;
}

static const struct v4l2_ctrl_ops mtk_cam_ctx_ctrl_ops = {
	.g_volatile_ctrl = mtk_cam_ctx_g_ctrl,
	.s_ctrl = mtk_cam_ctx_s_ctrl,
};

struct v4l2_ctrl_config mtk_cam_controls[] = {
	{
	.ops = &mtk_cam_ctx_ctrl_ops,
	.id = V4L2_CID_PRIVATE_GET_BIN_INFO,
	.type = V4L2_CTRL_TYPE_INTEGER,
	.name = "MTK CAM GET BIN INFO",
	.min = CAM_MIN_WIDTH,
	.max = CAM_B_MAX_WIDTH,
	.step = 0x01,
	.def = CAM_MIN_WIDTH,
	.flags = V4L2_CTRL_FLAG_VOLATILE,
	.menu_skip_mask = 0,
	},
	{
	.ops = &mtk_cam_ctx_ctrl_ops,
	.id = V4L2_CID_PRIVATE_RAW_PATH,
	.type = V4L2_CTRL_TYPE_BOOLEAN,
	.name = "MTK CAM RAW PATH",
	.min = 0,
	.max = 1,
	.step = 1,
	.def = 1,
	.flags = V4L2_CTRL_FLAG_SLIDER,
	.menu_skip_mask = 0,
	},
};

int mtk_cam_ctrl_init(struct mtk_cam_ctx *ctx)
{
	int i = 0, j = 0;
	struct v4l2_ctrl_handler *hdl = &ctx->ctrl_handler;

	/* Initialized HW controls, allow V4L2_CID_MTK_CAM_MAX ctrls */
	v4l2_ctrl_handler_init(hdl, V4L2_CID_MTK_CAM_MAX);
	dev_info(&ctx->pdev->dev, "mtk_cam_ctrl_init");

	if (ctx->ctrl_handler.error) {
		dev_err(&ctx->pdev->dev, "Failed in v4l2_ctrl_handler_init\n");
		v4l2_ctrl_handler_free(hdl);
		return ctx->ctrl_handler.error;
	}

	/* Support ctrl handle for image video devices only */
	for (i = 0; i < ctx->dev_node_num; i++) {
		hdl = &ctx->queue[i].ctrl_handler;
		v4l2_ctrl_handler_init(hdl, V4L2_CID_MTK_CAM_MAX);
		if (ctx->queue[i].ctrl_handler.error) {
			dev_err(&ctx->pdev->dev,
				"Failed in v4l2_ctrl_handler_init with err:0x%x\n",
				ctx->queue[i].ctrl_handler.error);
			v4l2_ctrl_handler_free(hdl);
			continue;
		}

		if (!ctx->queue[i].desc.image)
			continue;

		for (j = 0; j < ARRAY_SIZE(mtk_cam_controls); j++)
			v4l2_ctrl_new_custom(hdl, &mtk_cam_controls[j], ctx);

		if (ctx->queue[i].ctrl_handler.error) {
			dev_err(&ctx->pdev->dev,
				"Failed in v4l2_ctrl_new_custom with err:0x%x\n",
				ctx->queue[i].ctrl_handler.error);
		    v4l2_ctrl_handler_free(hdl);
		}
	}

	return 0;
}
