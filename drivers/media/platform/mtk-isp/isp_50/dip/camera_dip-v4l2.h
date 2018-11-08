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

#ifndef __CAMERA_DIP_V4L2__
#define __CAMERA_DIP_V4L2__

#include <linux/types.h>
#include <linux/device.h>
#include "mtk_isp-dev.h"
#include "camera_dip-core.h"

#define MTK_ISP_CTX_P2_ID_PREVIEW (0)
#define MTK_ISP_CTX_P2_ID_CAPTURE (1)

/* Input: RAW image */
#define MTK_ISP_CTX_P2_RAW_QUEUE_IN		(0)
/* Input: binary parameters */
#define MTK_ISP_CTX_P2_TUNING_QUEUE_IN		(1)
#define MTK_ISP_CTX_P2_TOTAL_OUTPUT (2)

/* OUT: Main output for still or video */
#define MTK_ISP_CTX_P2_MDP0_QUEUE_OUT		(2)
/* OUT: Preview */
#define MTK_ISP_CTX_P2_MDP1_QUEUE_OUT		(3)
#define MTK_ISP_CTX_P2_TOTAL_CAPTURE (2)

enum STREAM_TYPE_ENUM {
		STREAM_UNKNOWN,
		STREAM_BITBLT,
		STREAM_GPU_BITBLT,
		STREAM_DUAL_BITBLT,
		STREAM_2ND_BITBLT,
		STREAM_ISP_IC,
		STREAM_ISP_VR,
		STREAM_ISP_ZSD,
		STREAM_ISP_IP,
		STREAM_ISP_VSS,
		STREAM_ISP_ZSD_SLOW,
		STREAM_WPE,
		STREAM_WPE2,
};

extern int mtk_isp_ctx_dip_preview_init(struct mtk_isp_ctx *preview_ctx);
extern int mtk_isp_ctx_dip_capture_init(struct mtk_isp_ctx *capture_ctx);
extern int mtk_isp_ctx_dip_v4l2_init(struct platform_device *pdev,
																		 struct mtk_isp_dev *isp_preview_dev,
																		 struct mtk_isp_dev *isp_capture_dev);
#endif /*__CAMERA_DIP_V4L2__*/
