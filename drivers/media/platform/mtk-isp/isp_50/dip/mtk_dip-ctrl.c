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
#include "mtk_dip-dev.h"
#include "mtk_dip-ctrl.h"

#define CONFIG_MTK_DIP_COMMON_UT

static void handle_buf_usage_config(struct v4l2_ctrl *ctrl);
static void handle_buf_rotate_config(struct v4l2_ctrl *ctrl);
static int mtk_dip_ctx_s_ctrl(struct v4l2_ctrl *ctrl);

static void handle_buf_usage_config(struct v4l2_ctrl *ctrl)
{
	struct mtk_dip_ctx_queue *queue =
		container_of(ctrl->handler,
			     struct mtk_dip_ctx_queue, ctrl_handler);

	if (ctrl->val < MTK_DIP_V4l2_BUF_USAGE_DEFAULT ||
	    ctrl->val >= MTK_DIP_V4l2_BUF_USAGE_NONE) {
		pr_err("Invalid buffer usage id %d", ctrl->val);
		return;
	}
	queue->buffer_usage = ctrl->val;
}

static void handle_buf_rotate_config(struct v4l2_ctrl *ctrl)
{
	struct mtk_dip_ctx_queue *queue =
		container_of(ctrl->handler,
			     struct mtk_dip_ctx_queue, ctrl_handler);

	if (ctrl->val != 0 || ctrl->val != 90 ||
	    ctrl->val != 180 || ctrl->val != 270) {
		pr_err("Invalid buffer rotation %d", ctrl->val);
		return;
	}
	queue->rotation = ctrl->val;
}

static const struct v4l2_ctrl_ops mtk_dip_ctx_ctrl_ops = {
	.s_ctrl = mtk_dip_ctx_s_ctrl,
};

#ifdef CONFIG_MTK_DIP_COMMON_UT

static void handle_ctrl_common_util_ut_set_debug_mode
	(struct v4l2_ctrl *ctrl)
{
	struct mtk_dip_ctx *dev_ctx =
		container_of(ctrl->handler, struct mtk_dip_ctx, ctrl_handler);
	dev_ctx->mode = ctrl->val;
	dev_dbg(&dev_ctx->pdev->dev, "Set ctx(id = %d) mode to %d\n",
		dev_ctx->ctx_id, dev_ctx->mode);
}

static const struct v4l2_ctrl_config mtk_dip_mode_config = {
	.ops	= &mtk_dip_ctx_ctrl_ops,
	.id	= V4L2_CID_PRIVATE_SET_CTX_MODE_NUM,
	.name	= "MTK ISP UNIT TEST CASE",
	.type	= V4L2_CTRL_TYPE_INTEGER,
	.min	= 0,
	.max	= 65535,
	.step	= 1,
	.def	= 0,
	.flags	= V4L2_CTRL_FLAG_SLIDER | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
};
#endif /* CONFIG_MTK_DIP_COMMON_UT */

static int mtk_dip_ctx_s_ctrl(struct v4l2_ctrl *ctrl)
{
	switch (ctrl->id) {
	#ifdef CONFIG_MTK_DIP_COMMON_UT
	case V4L2_CID_PRIVATE_SET_CTX_MODE_NUM:
		handle_ctrl_common_util_ut_set_debug_mode(ctrl);
		break;
	#endif /* CONFIG_MTK_DIP_COMMON_UT */
	default:
			break;
	}
	return 0;
}

static int mtk_dip_ctx_queue_s_ctrl(struct v4l2_ctrl *ctrl)
{
	switch (ctrl->id) {
	case V4L2_CID_PRIVATE_SET_BUFFER_USAGE:
		handle_buf_usage_config(ctrl);
		break;
	case V4L2_CID_ROTATE:
		handle_buf_rotate_config(ctrl);
		break;
	default:
			break;
	}
	return 0;
}

static const struct v4l2_ctrl_ops mtk_dip_ctx_queue_ctrl_ops = {
	.s_ctrl = mtk_dip_ctx_queue_s_ctrl,
};

static const struct v4l2_ctrl_config mtk_dip_buf_usage_config = {
	.ops	= &mtk_dip_ctx_queue_ctrl_ops,
	.id	= V4L2_CID_PRIVATE_SET_BUFFER_USAGE,
	.name	= "MTK ISP SET BUFFER USAGE",
	.type	= V4L2_CTRL_TYPE_INTEGER,
	.min	= MTK_DIP_V4l2_BUF_USAGE_DEFAULT,
	.max	= MTK_DIP_V4l2_BUF_USAGE_POSTPROC,
	.step	= 1,
	.def	= MTK_DIP_V4l2_BUF_USAGE_DEFAULT,
	.flags	= V4L2_CTRL_FLAG_SLIDER | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	};

int mtk_dip_ctrl_init(struct mtk_dip_ctx *ctx)
{
	struct v4l2_ctrl_handler *hdl = &ctx->ctrl_handler;
	int i = 0;

	/* Initialized HW controls, allow V4L2_CID_MTK_DIP_MAX ctrls */
	v4l2_ctrl_handler_init(hdl, V4L2_CID_MTK_DIP_MAX);
	if (hdl->error) {
		pr_err("Failed in v4l2_ctrl_handler_init\n");
		return hdl->error;
}

#ifdef CONFIG_MTK_DIP_COMMON_UT
if (!v4l2_ctrl_new_custom(hdl, &mtk_dip_mode_config, NULL)) {
	pr_err("Failed in v4l2_ctrl_new_custom: mtk_dip_mode_config\n");
	return hdl->error;
}
#endif /* CONFIG_MTK_DIP_COMMON_UT */

/* Enumerate all nodes and setup the node specified ctrl */
for (i = 0; i < ctx->queues_attr.total_num; i++) {
	struct v4l2_ctrl_handler *node_hdl =
		&ctx->queue[i].ctrl_handler;

	if (!node_hdl) {
		pr_err("ctrl_handler can't be NULL\n");
	} else {
		v4l2_ctrl_handler_init(node_hdl, V4L2_CID_MTK_DIP_MAX);

		if (v4l2_ctrl_new_custom(node_hdl,
					 &mtk_dip_buf_usage_config,
					 NULL) == NULL)
			pr_err("Node (%d) create buf_usage_config ctrl failed:(%d)",
			       i, node_hdl->error);
		if (v4l2_ctrl_new_std(&ctx->ctrl_handler,
				      &mtk_dip_ctx_queue_ctrl_ops,
				V4L2_CID_ROTATE, 0, 270, 90, 0)	== NULL)
			pr_err("Node (%d) create rotate ctrl failed:(%d)",
			       i, node_hdl->error);
	}
}

return 0;
}
EXPORT_SYMBOL_GPL(mtk_dip_ctrl_init);
