/* SPDX-License-Identifier: GPL-2.0 */
/* Copyright (c) 2020 MediaTek Inc. */

#ifndef __IMGSENSOR_USER_H__
#define __IMGSENSOR_USER_H__

#include "kd_imgsensor_define_v4l2.h"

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
			u32 le_exposure;
			u32 me_exposure;
			u32 se_exposure;
			u32 sse_exposure;
			u32 ssse_exposure;
		};
		u32 arr[IMGSENSOR_STAGGER_EXPOSURE_CNT];
	};
};

struct mtk_hdr_gain {
	union {
		struct {
			u32 le_gain;
			u32 me_gain;
			u32 se_gain;
			u32 sse_gain;
			u32 ssse_gain;
		};
		u32 arr[IMGSENSOR_STAGGER_EXPOSURE_CNT];
	};
};

struct mtk_hdr_ae {
	struct mtk_hdr_exposure exposure;
	struct mtk_hdr_gain gain;
	u32 actions;
	u32 subsample_tags;
};

struct mtk_mbus_frame_desc_entry_csi2 {
	u8 channel;
	u8 data_type;
	u8 enable;
	u16 hsize;
	u16 vsize;
	u16 user_data_desc;
};

struct mtk_mbus_frame_desc_entry {
	union {
		struct mtk_mbus_frame_desc_entry_csi2 csi2;
	} bus;
};
#define MTK_FRAME_DESC_ENTRY_MAX 8

enum mtk_mbus_frame_desc_type {
	MTK_MBUS_FRAME_DESC_TYPE_PLATFORM,
	MTK_MBUS_FRAME_DESC_TYPE_PARALLEL,
	MTK_MBUS_FRAME_DESC_TYPE_CCP2,
	MTK_MBUS_FRAME_DESC_TYPE_CSI2,
};

struct mtk_mbus_frame_desc {
	enum mtk_mbus_frame_desc_type type;
	struct mtk_mbus_frame_desc_entry entry[MTK_FRAME_DESC_ENTRY_MAX];
	unsigned short num_entries;
};

struct mtk_csi_param {
	u8 dphy_trail;
	u8 dphy_data_settle;
	u8 dphy_clk_settle;
	u8 cphy_settle;
};
#endif
