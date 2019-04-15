/* SPDX-License-Identifier: GPL-2.0 */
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

#ifndef __MTK_DIP_V4L2__
#define __MTK_DIP_V4L2__

#include <linux/types.h>
#include <linux/device.h>

#define MTK_DIP_PIPE_ID_PREVIEW		0
#define MTK_DIP_PIPE_ID_CAPTURE		1
#define MTK_DIP_PIPE_ID_REPROCESS	2
#define MTK_DIP_PIPE_ID_TOTAL_NUM	3

#define MTK_DIP_VIDEO_NODE_ID_RAW_OUT			0
#define MTK_DIP_VIDEO_NODE_ID_TUNING_OUT		1
#define MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM		2
#define MTK_DIP_VIDEO_NODE_ID_MDP0_CAPTURE		2
#define MTK_DIP_VIDEO_NODE_ID_MDP1_CAPTURE		3
#define MTK_DIP_VIDEO_NODE_ID_CAPTURE_TOTAL_NUM		2
#define MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM \
	(MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM + \
	MTK_DIP_VIDEO_NODE_ID_CAPTURE_TOTAL_NUM)

#define MTK_DIP_VIDEO_NODE_ID_NO_MASTER			-1

#define MTK_DIP_OUTPUT_MIN_WIDTH	2U
#define MTK_DIP_OUTPUT_MIN_HEIGHT	2U
#define MTK_DIP_OUTPUT_MAX_WIDTH	480U
#define MTK_DIP_OUTPUT_MAX_HEIGHT	640U
#define MTK_DIP_CAPTURE_MIN_WIDTH	2U
#define MTK_DIP_CAPTURE_MIN_HEIGHT	2U
#define MTK_DIP_CAPTURE_MAX_WIDTH	480U
#define MTK_DIP_CAPTURE_MAX_HEIGHT	640U

#define MTK_DIP_DEV_DIP_MEDIA_MODEL_NAME	"MTK-ISP-DIP-V4L2"
#define MTK_DIP_DEV_DIP_PREVIEW_NAME \
	MTK_DIP_DEV_DIP_MEDIA_MODEL_NAME
#define MTK_DIP_DEV_DIP_CAPTURE_NAME		"MTK-ISP-DIP-CAP-V4L2"
#define MTK_DIP_DEV_DIP_REPROCESS_NAME		"MTK-ISP-DIP-REP-V4L2"

#endif /*__MTK_DIP_V4L2__*/
