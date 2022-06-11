
/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * A V4L2 driver for OmniVision OV7670 cameras.
 */


#ifndef __OV5675_H__
#define __OV5675_H__

#define sizeof_u32(__struct_name__) (sizeof(__struct_name__) / sizeof(u32))
#define sizeof_u16(__struct_name__) (sizeof(__struct_name__) / sizeof(u16))

struct mtk_mbus_frame_desc_entry_csi2 {
	u8 channel;
	u8 data_type;
	u8 enable;
	u16 hsize;
	u16 vsize;
	u16 user_data_desc;
};

struct mtk_mbus_frame_desc_entry {
	//enum v4l2_mbus_frame_desc_flags flags;
	//u32 pixelcode;
	//u32 length;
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
	__u8 dphy_trail;
	__u8 dphy_data_settle;
	__u8 dphy_clk_settle;
	__u8 cphy_settle;
};

#endif

