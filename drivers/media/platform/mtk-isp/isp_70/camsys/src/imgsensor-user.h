/* SPDX-License-Identifier: GPL-2.0 */
/* Copyright (c) 2020 MediaTek Inc. */

#ifndef __IMGSENSOR_USER_H__
#define __IMGSENSOR_USER_H__

#include <linux/videodev2.h>

#include "kd_imgsensor_define_v4l2.h"
#include "mtk_camera-v4l2-controls.h"

enum {
	PAD_SINK = 0,
	PAD_SRC_RAW0,
	PAD_SRC_RAW1,
	PAD_SRC_RAW2,
	PAD_SRC_RAW_W0,
	PAD_SRC_RAW_EXT0,
	PAD_SRC_PDAF0,
	PAD_SRC_PDAF1,
	PAD_SRC_PDAF2,
	PAD_SRC_PDAF3,
	PAD_SRC_PDAF4,
	PAD_SRC_PDAF5,
	PAD_SRC_PDAF6,
	PAD_SRC_HDR0,
	PAD_SRC_HDR1,
	PAD_SRC_HDR2,
	PAD_SRC_GENERAL0,
	PAD_MAXCNT,
	PAD_ERR = 0xffff,
};

struct mtk_hdr_exposure {
	union {
		struct {
			__u32 le_exposure;
			__u32 me_exposure;
			__u32 se_exposure;
			__u32 sse_exposure;
			__u32 ssse_exposure;
		};
		__u32 arr[IMGSENSOR_STAGGER_EXPOSURE_CNT];
	};
};

struct mtk_hdr_gain {
	union {
		struct {
			__u32 le_gain;
			__u32 me_gain;
			__u32 se_gain;
			__u32 sse_gain;
			__u32 ssse_gain;
		};
		__u32 arr[IMGSENSOR_STAGGER_EXPOSURE_CNT];
	};
};

struct mtk_hdr_ae {
	struct mtk_hdr_exposure exposure;
	struct mtk_hdr_gain gain;
	__u32 actions;
	__u32 subsample_tags;
};

struct mtk_csi_param {
	__u8 dphy_trail;
	__u8 dphy_data_settle;
	__u8 dphy_clk_settle;
	__u8 cphy_settle;
};
#endif