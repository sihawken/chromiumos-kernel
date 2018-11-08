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
#include "mtk_isp-dev.h"
#include "mtk_isp-ctrl.h"

#define CONFIG_MTK_ISP_COMMON_UT

static void handle_buf_usage_config(struct v4l2_ctrl *ctrl);
static void handle_buf_rotate_config(struct v4l2_ctrl *ctrl);
static int mtk_isp_ctx_s_ctrl(struct v4l2_ctrl *ctrl);

static void handle_buf_usage_config(struct v4l2_ctrl *ctrl)
{
	struct mtk_isp_ctx_queue *queue =
		container_of(ctrl->handler,
	struct mtk_isp_ctx_queue, ctrl_handler);

	if (ctrl->val < MTK_ISP_V4l2_BUF_USAGE_DEFAULT
		|| ctrl->val >= MTK_ISP_V4l2_BUF_USAGE_NONE) {
		pr_err("Invalid buffer usage id %d", ctrl->val);
		return;
	}
	queue->buffer_usage = ctrl->val;
}

static void handle_buf_rotate_config(struct v4l2_ctrl *ctrl)
{
	struct mtk_isp_ctx_queue *queue =
		container_of(ctrl->handler,
	struct mtk_isp_ctx_queue, ctrl_handler);

	if (ctrl->val != 0 || ctrl->val != 90||
			ctrl->val != 180 || ctrl->val != 270) {
		pr_err("Invalid buffer rotation %d", ctrl->val);
		return;
	}
	queue->rotation = ctrl->val;
}


static const struct v4l2_ctrl_ops mtk_isp_ctx_ctrl_ops = {
	.s_ctrl = mtk_isp_ctx_s_ctrl,
};

#ifdef CONFIG_MTK_ISP_COMMON_UT
static void handle_ctrl_common_util_ut_start(struct v4l2_ctrl *ctrl);
static void handle_ctrl_common_util_ut_open(struct v4l2_ctrl *ctrl);
static void handle_ctrl_common_util_ut_close(struct v4l2_ctrl *ctrl);
static void handle_ctrl_common_util_ut_streamon(struct v4l2_ctrl *ctrl);
static void handle_ctrl_common_util_ut_streamoff(struct v4l2_ctrl *ctrl);

static void handle_ctrl_common_util_ut_streamon(struct v4l2_ctrl *ctrl)
{
	struct mtk_isp_ctx *dev_ctx
		= container_of(ctrl->handler, struct mtk_isp_ctx, ctrl_handler);
	struct mtk_isp_dev *isp_dev
		=	container_of(dev_ctx, struct mtk_isp_dev, ctx);
	int ret = 0;
	char *dev_name = "unknown";
	struct mtk_isp_ctx_streamon_param params = {0};

	if (dev_ctx->device_name != NULL)
		dev_name = dev_ctx->device_name;

	dev_dbg(&isp_dev->pdev->dev,
		"[%s]streamon: v4l2-pdev(%llx),ctx(%d)\n",
		dev_name,
		(unsigned long long) isp_dev->pdev,
		dev_ctx->ctx_id);
	ret = dev_ctx->ops->streamon(dev_ctx, &params);
	dev_dbg(&isp_dev->pdev->dev, "[%s]streamon: ret(%d)\n",
		dev_name,
		ret);
}

static void handle_ctrl_common_util_ut_streamoff(struct v4l2_ctrl *ctrl)
{
	struct mtk_isp_ctx *dev_ctx
		= container_of(ctrl->handler, struct mtk_isp_ctx, ctrl_handler);
	struct mtk_isp_dev *isp_dev
		=	container_of(dev_ctx, struct mtk_isp_dev, ctx);
	int ret = 0;
	char *dev_name = "unknown";
	struct mtk_isp_ctx_streamoff_param params = {0};

	if (dev_ctx->device_name != NULL)
		dev_name = dev_ctx->device_name;

	dev_dbg(&isp_dev->pdev->dev, "[%s]streamoff: v4l2-pdev(%llx), ctx(%d)\n",
		dev_name,
		(unsigned long long) isp_dev->pdev,
		dev_ctx->ctx_id);
	ret = dev_ctx->ops->streamoff(dev_ctx, &params);
	dev_dbg(&isp_dev->pdev->dev, "[%s]streamoff: ret(%d)\n",
		dev_name,
		ret);
}

static void handle_ctrl_common_util_ut_start(struct v4l2_ctrl *ctrl)
{
	struct mtk_isp_ctx *dev_ctx
		= container_of(ctrl->handler, struct mtk_isp_ctx, ctrl_handler);
	struct device *dev = &dev_ctx->pdev->dev;
	int ret = 0;
	struct mtk_isp_ctx_start_param param;
	struct mtk_isp_ctx_frame_bundle bundle;
	char *dev_name = "unknown";

	if (dev_ctx->device_name != NULL)
		dev_name = dev_ctx->device_name;

	memset(&param, 0, sizeof(struct mtk_isp_ctx_start_param));
	memset(&bundle, 0, sizeof(struct mtk_isp_ctx_frame_bundle));

	bundle.id
		= mtk_isp_ctx_next_global_frame_sequence
			(dev_ctx, dev_ctx->ctx_id);
	param.frame_bundle = &bundle;
	ret = dev_ctx->ops->start(dev_ctx, &param);
	dev_dbg(dev, "Empty frame enqueue test, frame(%d), ret(%d)\n",
		bundle.id, ret);
}

static void handle_ctrl_common_util_ut_open(struct v4l2_ctrl *ctrl)
{
	struct mtk_isp_ctx *dev_ctx
		= container_of(ctrl->handler, struct mtk_isp_ctx, ctrl_handler);
	struct mtk_isp_dev *isp_dev
		=	container_of(dev_ctx, struct mtk_isp_dev, ctx);
	struct device *dev = &dev_ctx->pdev->dev;
	char *dev_name = "unknown";
	struct mtk_isp_ctx_open_param params = {0};

	if (dev_ctx->device_name != NULL)
		dev_name = dev_ctx->device_name;

	dev_dbg(dev, "[%s]open: v4l2-pdev(%llx), ctx(%d)\n",
		dev_name,
		(unsigned long long) isp_dev->pdev,
		dev_ctx->ctx_id);

	dev_ctx->ops->open(dev_ctx, &params);
}

static void handle_ctrl_common_util_ut_close(struct v4l2_ctrl *ctrl)
{
	struct mtk_isp_ctx *dev_ctx
		= container_of(ctrl->handler, struct mtk_isp_ctx, ctrl_handler);
	struct device *dev = &dev_ctx->pdev->dev;
	char *dev_name = "unknown";
	struct mtk_isp_ctx_release_param params = {0};

	if (dev_ctx->device_name != NULL)
		dev_name = dev_ctx->device_name;

	dev_dbg(dev, "[%s]close: v4l2-pdev(%llx),ctx(%d)\n",
		dev_name,
		(unsigned long long)dev,
		dev_ctx->ctx_id);
	dev_ctx->ops->release(dev_ctx, &params);
}

static void handle_ctrl_common_util_ut_set_debug_mode
	(struct v4l2_ctrl *ctrl)
{
	struct mtk_isp_ctx *dev_ctx =
		container_of(ctrl->handler, struct mtk_isp_ctx, ctrl_handler);
	dev_ctx->mode = ctrl->val;
	dev_dbg(&dev_ctx->pdev->dev, "Set ctx(id = %d) mode to %d\n",
			dev_ctx->ctx_id, dev_ctx->mode);
}

static const struct v4l2_ctrl_config mtk_isp_ut_config = {
	.ops	= &mtk_isp_ctx_ctrl_ops,
	.id	= V4L2_CID_PRIVATE_UT_NUM,
	.name	= "MTK ISP Common Util UT number",
	.type	= V4L2_CTRL_TYPE_INTEGER,
	.min	= 0,
	.max	= 200,
	.step	= 1,
	.def	= 0,
	.flags	= V4L2_CTRL_FLAG_SLIDER | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
};

static const struct v4l2_ctrl_config mtk_isp_mode_config = {
	.ops	= &mtk_isp_ctx_ctrl_ops,
	.id	= V4L2_CID_PRIVATE_SET_CTX_MODE_NUM,
	.name	= "MTK ISP UNIT TEST CASE",
	.type	= V4L2_CTRL_TYPE_INTEGER,
	.min	= 0,
	.max	= 65535,
	.step	= 1,
	.def	= 0,
	.flags	= V4L2_CTRL_FLAG_SLIDER | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
};
#endif /* CONFIG_MTK_ISP_COMMON_UT */

static int mtk_isp_ctx_s_ctrl(struct v4l2_ctrl *ctrl)
{
	switch (ctrl->id) {
	#ifdef CONFIG_MTK_ISP_COMMON_UT
	case V4L2_CID_PRIVATE_UT_NUM: {
		if (ctrl->val == MTK_ISP_COMMON_UTIL_UT_OPEN)
			handle_ctrl_common_util_ut_open(ctrl);
		else if (ctrl->val == MTK_ISP_COMMON_UTIL_UT_CLOSE)
			handle_ctrl_common_util_ut_close(ctrl);
		else if (ctrl->val == MTK_ISP_COMMON_UTIL_UT_START)
			handle_ctrl_common_util_ut_start(ctrl);
		else if (ctrl->val == MTK_ISP_COMMON_UTIL_UT_STREAMON)
			handle_ctrl_common_util_ut_streamon(ctrl);
		else if (ctrl->val == MTK_ISP_COMMON_UTIL_UT_STREAMOFF)
			handle_ctrl_common_util_ut_streamoff(ctrl);
	}
		break;
	case V4L2_CID_PRIVATE_SET_CTX_MODE_NUM:
		handle_ctrl_common_util_ut_set_debug_mode(ctrl);
		break;
	#endif /* CONFIG_MTK_ISP_COMMON_UT */
	default:
			break;
	}
	return 0;
}

static int mtk_isp_ctx_queue_s_ctrl(struct v4l2_ctrl *ctrl)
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

static const struct v4l2_ctrl_ops mtk_isp_ctx_queue_ctrl_ops = {
	.s_ctrl = mtk_isp_ctx_queue_s_ctrl,
};

static const struct v4l2_ctrl_config mtk_isp_buf_usage_config = {
	.ops	= &mtk_isp_ctx_queue_ctrl_ops,
	.id	= V4L2_CID_PRIVATE_SET_BUFFER_USAGE,
	.name	= "MTK ISP SET BUFFER USAGE",
	.type	= V4L2_CTRL_TYPE_INTEGER,
	.min	= MTK_ISP_V4l2_BUF_USAGE_DEFAULT,
	.max	= MTK_ISP_V4l2_BUF_USAGE_POSTPROC,
	.step	= 1,
	.def	= MTK_ISP_V4l2_BUF_USAGE_DEFAULT,
	.flags	= V4L2_CTRL_FLAG_SLIDER | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	};

int mtk_isp_ctrl_init(struct mtk_isp_ctx *ctx)
{
	struct v4l2_ctrl_handler *hdl = &ctx->ctrl_handler;
	int i = 0;

	/* Initialized HW controls, allow V4L2_CID_MTK_ISP_MAX ctrls */
	v4l2_ctrl_handler_init(hdl, V4L2_CID_MTK_ISP_MAX);
	if (hdl->error) {
		pr_err("Failed in v4l2_ctrl_handler_init\n");
		return hdl->error;
}

#ifdef CONFIG_MTK_ISP_COMMON_UT
if (v4l2_ctrl_new_custom(hdl, &mtk_isp_ut_config, NULL) == NULL) {
	pr_err("Failed in v4l2_ctrl_new_custom: mtk_isp_ut_config\n");
	return hdl->error;
}

if (v4l2_ctrl_new_custom(hdl, &mtk_isp_mode_config, NULL) == NULL) {
	pr_err("Failed in v4l2_ctrl_new_custom: mtk_isp_mode_config\n");
	return hdl->error;
}
#endif /* CONFIG_MTK_ISP_COMMON_UT */

/* Enumerate all nodes and setup the node specified ctrl */
for (i = 0; i < ctx->queues_attr.total_num; i++) {
	struct v4l2_ctrl_handler *node_hdl =
		&ctx->queue[i].ctrl_handler;

	if (node_hdl == NULL) {
		pr_err("ctrl_handler can't be NULL\n");
	} else {
		v4l2_ctrl_handler_init(node_hdl, V4L2_CID_MTK_ISP_MAX);

		if (v4l2_ctrl_new_custom(node_hdl,
			  &mtk_isp_buf_usage_config, NULL) == NULL)
			pr_err("Node (%d) create buf_usage_config ctrl failed:(%d)",
			i, node_hdl->error);
		if (v4l2_ctrl_new_std(&ctx->ctrl_handler,
			  	&mtk_isp_ctx_queue_ctrl_ops,
			  	V4L2_CID_ROTATE, 0, 270, 90, 0)	== NULL)
			pr_err("Node (%d) create rotate ctrl failed:(%d)",
			i, node_hdl->error);
	}
}

return 0;
}
EXPORT_SYMBOL_GPL(mtk_isp_ctrl_init);
