// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright(c) 2016, Analogix Semiconductor. All rights reserved.
 *
 */
#include <linux/async.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/extcon.h>
#include <linux/gpio.h>
#include <linux/i2c.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/types.h>
#include <linux/workqueue.h>

#include <linux/of_gpio.h>
#include <linux/of_platform.h>

#include <drm/drm_atomic_helper.h>
#include <drm/drm_crtc.h>
#include <drm/drm_crtc_helper.h>
#include <drm/drm_dp_helper.h>
#include <drm/drm_edid.h>

#include "anx7625.h"

static const unsigned char PPS_4K[] = { /*VC707 (DPI+DSC)*/
	0x11, 0x00, 0x00, 0x89, 0x10, 0x80, 0x08, 0x70,
	0x0f, 0x00, 0x00, 0x08, 0x07, 0x80, 0x07, 0x80,
	0x02, 0x00, 0x04, 0xc0, 0x00, 0x20, 0x01, 0x1e,
	0x00, 0x1a, 0x00, 0x0c, 0x0d, 0xb7, 0x03, 0x94,
	0x18, 0x00, 0x10, 0xf0, 0x03, 0x0c, 0x20, 0x00,
	0x06, 0x0b, 0x0b, 0x33, 0x0e, 0x1c, 0x2a, 0x38,
	0x46, 0x54, 0x62, 0x69, 0x70, 0x77, 0x79, 0x7b,
	0x7d, 0x7e, 0x01, 0x02, 0x01, 0x00, 0x09, 0x40,
	0x09, 0xbe, 0x19, 0xfc, 0x19, 0xfa, 0x19, 0xf8,
	0x1a, 0x38, 0x1a, 0x78, 0x1a, 0xb6, 0x2a, 0xf6,
	0x2b, 0x34, 0x2b, 0x74, 0x3b, 0x74, 0x6b, 0xf4,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static const unsigned char PPS_1080P[] = {
	0x11, 0x00, 0x00, 0x89, 0x30, 0x80, 0x04, 0x38,
	0x07, 0x80, 0x00, 0x08, 0x03, 0xc0, 0x03, 0xc0,
	0x02, 0x00, 0x02, 0xe0, 0x00, 0x20, 0x00, 0xed,
	0x00, 0x0d, 0x00, 0x0c, 0x0d, 0xb7, 0x07, 0x27,
	0x18, 0x00, 0x10, 0xf0, 0x03, 0x0c, 0x20, 0x00,
	0x06, 0x0b, 0x0b, 0x33, 0x0e, 0x1c, 0x2a, 0x38,
	0x46, 0x54, 0x62, 0x69, 0x70, 0x77, 0x79, 0x7b,
	0x7d, 0x7e, 0x01, 0x02, 0x01, 0x00, 0x09, 0x40,
	0x09, 0xbe, 0x19, 0xfc, 0x19, 0xfa, 0x19, 0xf8,
	0x1a, 0x38, 0x1a, 0x78, 0x1a, 0xb6, 0x2a, 0xf6,
	0x2b, 0x34, 0x2b, 0x74, 0x3b, 0x74, 0x6b, 0xf4,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static const unsigned char PPS_AR[] = {/*1440x2560@70*/
	0x11, 0x00, 0x00, 0x89, 0x30, 0x80, 0x0A, 0x00,
	0x05, 0xA0, 0x00, 0x10, 0x05, 0xa0, 0x05, 0xa0,
	0x02, 0x00, 0x03, 0xd0, 0x00, 0x20, 0x02, 0x33,
	0x00, 0x14, 0x00, 0x0c, 0x06, 0x67, 0x02, 0x63,
	0x18, 0x00, 0x10, 0xf0, 0x03, 0x0c, 0x20, 0x00,
	0x06, 0x0b, 0x0b, 0x33, 0x0e, 0x1c, 0x2a, 0x38,
	0x46, 0x54, 0x62, 0x69, 0x70, 0x77, 0x79, 0x7b,
	0x7d, 0x7e, 0x01, 0x02, 0x01, 0x00, 0x09, 0x40,
	0x09, 0xbe, 0x19, 0xfc, 0x19, 0xfa, 0x19, 0xf8,
	0x1a, 0x38, 0x1a, 0x78, 0x1a, 0xb6, 0x2a, 0xf6,
	0x2b, 0x34, 0x2b, 0x74, 0x3b, 0x74, 0x6b, 0xf4,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static const unsigned char PPS_Custom[] = {
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static const struct RegisterValueConfig Bit_Matrix[] = {
	{TX_P2, AUDIO_CONTROL_REGISTER, 0x80},
	{TX_P2, VIDEO_BIT_MATRIX_12, 0x18},
	{TX_P2, VIDEO_BIT_MATRIX_13, 0x19},
	{TX_P2, VIDEO_BIT_MATRIX_14, 0x1a},
	{TX_P2, VIDEO_BIT_MATRIX_15, 0x1b},
	{TX_P2, VIDEO_BIT_MATRIX_16, 0x1c},
	{TX_P2, VIDEO_BIT_MATRIX_17, 0x1d},
	{TX_P2, VIDEO_BIT_MATRIX_18, 0x1e},
	{TX_P2, VIDEO_BIT_MATRIX_19, 0x1f},
	{TX_P2, VIDEO_BIT_MATRIX_20, 0x20},
	{TX_P2, VIDEO_BIT_MATRIX_21, 0x21},
	{TX_P2, VIDEO_BIT_MATRIX_22, 0x22},
	{TX_P2, VIDEO_BIT_MATRIX_23, 0x23},
	{0x00, 0x00, 0x00}
};

static struct MIPI_Video_Format mipi_video_timing_table[] = {
	/*	lane_count--pixel_clk-----M---N--div- */
	/*	-diff--compr--3d--table--custom0--custom1*/
	/*	original timing */
	/*	total-H active-Vtotal-V active-HFP-HSW-HBP-VFP-VSW-VBP*/
	/*	decompressed timing */
	/*	tota-H active-Vtotal-V active-HFP-HSW-HBP-VFP-VSW-VBP*/
	{
		0, "720x480@60", 3, 27000000, 0xC00000, 0x100000, 0x0B,
			0x3B, 0, VIDEO_3D_NONE, NULL, Bit_Matrix, NULL,
		{ { 858, 720, 525, 480, 16, 60, 62, 10, 6, 29 } }
	},
	{
		1, "1280X720P@60", 3, 74250000, 0xB00000, 0x080000, 0x07,
			0x3A, 0, VIDEO_3D_NONE, NULL, Bit_Matrix, NULL,
		{ { 1650, 1280,  750,  720,	110,	 40,  220, 5, 5, 20 } }
	},
	{
		2, "1920x1080p@30", 3, 74000000, 0x940000, 0x06C000, 0x07,
			0x3B, 0, VIDEO_3D_NONE, NULL, Bit_Matrix, NULL,
		{ { 2200,  1920, 1125, 1080, 88, 44, 148, 4, 5, 36  } }
	},
	{
		3, "1920x1080p@60", 3, 148500000, 0xB00000, 0x080000, 0x03,
			0x37, 0, VIDEO_3D_NONE, NULL,  Bit_Matrix, NULL,
		{ { 2200, 1920, 1125, 1080, 88, 44, 148, 4, 5, 36 } }
	},
	/*X30 4K24 DPI*/
	{
		4, "3840x2160@24",  3, 297000000, 0xB00000, 0x080000, 0x01,
			0x37, 3, VIDEO_3D_NONE, PPS_4K, Bit_Matrix, NULL,
		{	{ 1650, 1280,  2250, 2160, 242, 30, 98, 8, 10, 72 },
			{ 4950, 3840,  2250, 2160, 726, 90, 294, 8, 10, 72 }
		}
	},
	/*X30 4K30 DPI*/
	{
		5, "3840x2160@30", 3, 297000000, 0xB00000, 0x080000, 0x01,
			0x37, 3, VIDEO_3D_NONE, PPS_4K, Bit_Matrix, NULL,
		{	{ 1474, 1280, 2250, 2160, 66,  30, 98,  8, 10, 72 },
			{ 4422, 3840, 2250, 2160, 198, 90, 294,  8, 10, 72 }
		}
	},

	{/*DSI*/
		6, "720x480@60", 3, 27000000, 0xC00000, 0x100000, 0x0B,
			0x3B,  0, VIDEO_3D_NONE, NULL, NULL, NULL,
		{ { 858, 720, 525, 480, 16, 60, 62, 10, 6, 29 } }
	},
	{/*DSI*/
		7, "1280X720P@60", 3, 74250000,	0xB00000, 0x080000, 0x07,
			0x3A, 0,  VIDEO_3D_NONE, NULL,   NULL, NULL,
		{ { 1650,	1280, 750, 720, 110, 40, 220, 5, 5, 20 } }
	},
	{/*DSI*/
		8, "1920x1080p@30", 3, 74250000, 0xB00000, 0x080000, 0x07,
			0x3B, 0, VIDEO_3D_NONE, NULL, NULL, NULL,
		{ { 2200, 1920, 1125, 1080, 88, 44, 148, 4, 5, 36 } }
	},
	{/*DSI*/
		9, "1920x1080p@60", 3, 148500000, 0xB00000, 0x080000, 0x03,
			0x37,   0,   VIDEO_3D_NONE, NULL,  NULL, NULL,
		{ { 2200, 1920, 1125, 1080, 88, 44, 148, 4, 5, 36 } }
	},

	/* 3840x2160p24  -  X30 -DSI*/
	{/*DSI*/
		10, "3840x2160p24", 3, 268176696, 0xAA808D, 0x089544, 0x01,
			0x37, 3, VIDEO_3D_NONE, PPS_4K, NULL, NULL,
		{	{ 1650, 1280, 2250, 2160, 242, 30, 98, 8, 10, 72 },
			{ 4950, 3840, 2250, 2160, 726, 90, 294, 8, 10, 72 }
		}
	},
	{/*DSI*/
		11, "1280x2160p30", 3, 297000000, 0xA7B3AB, 0x07A120, 0x01,
			0x37, 3, VIDEO_3D_NONE, PPS_4K, NULL, NULL,
		{	{ 1467, 1280, 2250, 2160,  66, 30,  91, 8, 10, 72 },
			{ 4400, 3840, 2250, 2160, 198, 90, 272, 8, 10, 72 }
		}
	},

	{
		12, "1440X2560P@70", 3, 285000000, 0xB00000, 0x080000, 0x01,
			0x37, 3, VIDEO_3D_NONE, PPS_AR, Bit_Matrix, NULL,
		{	{524,   480,  2576, 2560, 24, 10, 12, 6, 8, 2 },
			{1580, 1440, 2576, 2560, 80, 20, 40, 6,  8, 2}
		}
	},
	{
		13, "1920x1080p@60", 3, 148013144, 0x8D2805, 0x066FF3, 0x03,
			0x37,   0,   VIDEO_3D_NONE, NULL,  NULL, NULL,
		{ { 2200, 1920, 1125, 1080, 88, 44, 148, 4, 5, 36 } }
	},
	{
		14, "1280X720P@60", 3, 74069000, 0x90aa80, 0x069780, 0x07,
			0x37, 0,  VIDEO_3D_NONE, NULL,   NULL, NULL,
		{ { 1650,	1280, 750, 720, 110, 40, 220, 5, 5, 20 } }
	},
	{
		15, "custom@DPI/DSI", 3, 297000000, 0xB00000, 0x080000, 0x01,
			0x37, 3, VIDEO_3D_NONE, PPS_Custom, Bit_Matrix, NULL,
		{	{ 0,   0,  0,	 0, 0,  0, 0,  0,  0,  0 },
			{ 0,   0,  0,	 0, 0,  0, 0,  0,  0,  0 }
		}
	},


};

static struct AudioFormat audio_format_table[] = {
	{0,		AUDIO_I2S,      I2S_CH_2,	I2S_LAYOUT_0,
		AUDIO_FS_48K,	 AUDIO_W_LEN_24_24MAX},
	{1,		AUDIO_I2S,     I2S_CH_2,	I2S_LAYOUT_0,
		AUDIO_FS_441K,	 AUDIO_W_LEN_24_24MAX},
	{2,		AUDIO_I2S,     I2S_CH_2,	I2S_LAYOUT_0,
		AUDIO_FS_32K,	 AUDIO_W_LEN_24_24MAX},
	{3,		AUDIO_I2S,     I2S_CH_2,	I2S_LAYOUT_0,
		AUDIO_FS_882K,	 AUDIO_W_LEN_24_24MAX},
	{4,		AUDIO_I2S,	I2S_CH_2,	I2S_LAYOUT_0,
		AUDIO_FS_96K,  AUDIO_W_LEN_24_24MAX},
	{5,		AUDIO_I2S,	I2S_CH_2,	I2S_LAYOUT_0,
		AUDIO_FS_1764K,  AUDIO_W_LEN_24_24MAX},
	{6,		AUDIO_I2S,	I2S_CH_2,	I2S_LAYOUT_0,
		AUDIO_FS_192K,  AUDIO_W_LEN_24_24MAX},
	{7,		AUDIO_TDM,	TDM_CH_8,	I2S_LAYOUT_0,
		AUDIO_FS_48K,	 AUDIO_W_LEN_24_24MAX},
	{8,		AUDIO_TDM,	TDM_CH_8,	I2S_LAYOUT_0,
		AUDIO_FS_441K,  AUDIO_W_LEN_24_24MAX},
	{9,		AUDIO_TDM,	TDM_CH_8,	I2S_LAYOUT_0,
		AUDIO_FS_32K,	 AUDIO_W_LEN_24_24MAX},
	{10,		AUDIO_TDM,	TDM_CH_8,	I2S_LAYOUT_0,
		AUDIO_FS_882K,  AUDIO_W_LEN_24_24MAX},
	{11,		AUDIO_TDM,	TDM_CH_8,	I2S_LAYOUT_0,
		AUDIO_FS_96K,	AUDIO_W_LEN_24_24MAX},
	{12,		AUDIO_TDM,	TDM_CH_8,	I2S_LAYOUT_0,
		AUDIO_FS_1764K,  AUDIO_W_LEN_24_24MAX},
	{13,		AUDIO_TDM,	TDM_CH_8,	I2S_LAYOUT_0,
		AUDIO_FS_192K,  AUDIO_W_LEN_24_24MAX},
};

/*#define REV_AA*/
#define REV_AB
/* misc macros which are MIPI-DSI source (signal generator) dependent*/
#define  HS_Swing_300mV
/*#define  HS_Swing_400mV*/

#define mipi_pixel_frequency(id)   \
	mipi_video_timing_table[id].MIPI_pixel_frequency
#define mipi_lane_count(id)   \
	mipi_video_timing_table[id].MIPI_lane_count
#define mipi_m_value(id)   \
	mipi_video_timing_table[id].M
#define mipi_n_value(id)   \
	mipi_video_timing_table[id].N
#define mipi_post_divider(id)   \
	mipi_video_timing_table[id].post_divider
#define mipi_diff_ratio(id)   \
	mipi_video_timing_table[id].diff_ratio
#define mipi_compress_ratio(id)   \
	mipi_video_timing_table[id].compress_ratio

#define mipi_original_htotal(id)   \
	mipi_video_timing_table[id].MIPI_inputl[0].MIPI_HTOTAL
#define mipi_original_hactive(id)   \
	mipi_video_timing_table[id].MIPI_inputl[0].MIPI_HActive
#define mipi_original_vtotal(id)   \
	mipi_video_timing_table[id].MIPI_inputl[0].MIPI_VTOTAL
#define mipi_original_vactive(id)   \
	mipi_video_timing_table[id].MIPI_inputl[0].MIPI_VActive
#define mipi_original_hfp(id)   \
	mipi_video_timing_table[id].MIPI_inputl[0].MIPI_H_Front_Porch
#define mipi_original_hsw(id)  \
	mipi_video_timing_table[id].MIPI_inputl[0].MIPI_H_Sync_Width
#define mipi_original_hbp(id)   \
	mipi_video_timing_table[id].MIPI_inputl[0].MIPI_H_Back_Porch
#define mipi_original_vfp(id)   \
	mipi_video_timing_table[id].MIPI_inputl[0].MIPI_V_Front_Porch
#define mipi_original_vsw(id)   \
	mipi_video_timing_table[id].MIPI_inputl[0].MIPI_V_Sync_Width
#define mipi_original_vbp(id)   \
	mipi_video_timing_table[id].MIPI_inputl[0].MIPI_V_Back_Porch

#define mipi_decompressed_htotal(id)   \
	mipi_video_timing_table[id].MIPI_inputl[1].MIPI_HTOTAL
#define mipi_decompressed_hactive(id)   \
	mipi_video_timing_table[id].MIPI_inputl[1].MIPI_HActive
#define mipi_decompressed_vtotal(id)   \
	mipi_video_timing_table[id].MIPI_inputl[1].MIPI_VTOTAL
#define mipi_decompressed_vactive(id)   \
	mipi_video_timing_table[id].MIPI_inputl[1].MIPI_VActive
#define mipi_decompressed_hfp(id)   \
	mipi_video_timing_table[id].MIPI_inputl[1].MIPI_H_Front_Porch
#define mipi_decompressed_hsw(id)   \
	mipi_video_timing_table[id].MIPI_inputl[1].MIPI_H_Sync_Width
#define mipi_decompressed_hbp(id)  \
	mipi_video_timing_table[id].MIPI_inputl[1].MIPI_H_Back_Porch
#define mipi_decompressed_vfp(id)   \
	mipi_video_timing_table[id].MIPI_inputl[1].MIPI_V_Front_Porch
#define mipi_decompressed_vsw(id)   \
	mipi_video_timing_table[id].MIPI_inputl[1].MIPI_V_Sync_Width
#define mipi_decompressed_vbp(id)   \
	mipi_video_timing_table[id].MIPI_inputl[1].MIPI_V_Back_Porch

#define video_3d(id)   mipi_video_timing_table[id].video_3D_type

/* software workaround for silicon bug MIS2-124 */
static void i2c_access_workaround(struct i2c_client *anx7625_client,
		unsigned char last_read_DevAddr,
		unsigned char slave_addr)
{
	unsigned char new_addr;
	struct device *dev = &anx7625_client->dev;
	int ret;

	if (slave_addr != last_read_DevAddr) {
		switch (slave_addr) {
		case  RX_P2:
		case  TX_P2:
		default:
			new_addr = 0x00;
			break;
		case  I2C_ADDR_58_TCPC:
			new_addr = 0x00;
			break;
		case  TX_P0:
			new_addr = 0xD1;
			break;
		case  TX_P1:
			new_addr = 0x60;
			break;
		case  RX_P0:
			new_addr = 0x39;
			break;
		case  RX_P1:
			new_addr = 0x7F;
			break;
		}

		anx7625_client->addr = (slave_addr >> 1);
		ret = i2c_smbus_write_byte_data(anx7625_client, new_addr, 0x00);
		if (ret < 0)
			dev_err(dev, "%s %s: failed to write i2c addr=%x\n:%x",
				LOG_TAG, __func__, slave_addr, new_addr);
		last_read_DevAddr = slave_addr;
	}

}

static inline u8 anx7625_reg_read(struct anx7625_data *ctx,
		u8 slave_addr, u8 reg_addr)
{
	u8 ret = 0;
	struct i2c_client *anx7625_client = ctx->client;
	struct device *dev = &ctx->client->dev;

	i2c_access_workaround(anx7625_client, ctx->last_addr, slave_addr);
	anx7625_client->addr = slave_addr >> 1;
	ret = i2c_smbus_read_byte_data(anx7625_client, reg_addr);

	if (ret < 0)
		DRM_DEV_ERROR(dev, "%s %s: failed to read i2c addr=%x:%x\n",
			LOG_TAG, __func__, slave_addr, reg_addr);

	return ret;
}

static inline u8 anx7625_reg_block_read(struct anx7625_data *ctx,
		u8 slave_addr, u8 reg_addr, u8 len, u8 *buf)
{
	int ret = 0;
	struct i2c_client *anx7625_client = ctx->client;
	struct device *dev = &ctx->client->dev;

	i2c_access_workaround(anx7625_client, ctx->last_addr, slave_addr);
	anx7625_client->addr = slave_addr >> 1;

	ret = i2c_smbus_read_i2c_block_data(anx7625_client,
			reg_addr, len, buf);
	if (ret < 0)
		DRM_DEV_ERROR(dev, "%s %s: read i2c block failed addr=%x:%x\n",
			LOG_TAG, __func__, slave_addr, reg_addr);
	return ret;
}

static inline void anx7625_reg_write(struct anx7625_data *ctx,
		u8 slave_addr, u8 reg_addr, u8 reg_val)
{
	int ret = 0;
	struct i2c_client *anx7625_client = ctx->client;
	struct device *dev = &ctx->client->dev;

	i2c_access_workaround(anx7625_client, ctx->last_addr, slave_addr);
	anx7625_client->addr = slave_addr >> 1;
	ret = i2c_smbus_write_byte_data(anx7625_client, reg_addr, reg_val);

	if (ret < 0)
		DRM_DEV_ERROR(dev, "%s %s: failed to write i2c addr=%x\n:%x",
				LOG_TAG, __func__, slave_addr, reg_addr);
}

static inline void anx7625_reg_block_write(struct anx7625_data *ctx,
		u8 slave_addr, u8 reg_addr, u8 len, u8 *buf)
{
	int ret = 0;
	struct i2c_client *anx7625_client = ctx->client;
	struct device *dev = &ctx->client->dev;

	i2c_access_workaround(anx7625_client, ctx->last_addr, slave_addr);
	anx7625_client->addr = slave_addr >> 1;
	ret = i2c_smbus_write_i2c_block_data(anx7625_client,
			reg_addr, len, buf);

	if (ret < 0)
		DRM_DEV_ERROR(dev, "%s %s: write i2c block failed addr=%x\n:%x",
			LOG_TAG, __func__, slave_addr, reg_addr);
}

#define anx7625_i2c_read(saddr, reg) \
	anx7625_reg_read(ctx, saddr, reg)
#define anx7625_i2c_block_read(saddr, reg, len, buf) \
	anx7625_reg_block_read(ctx, saddr, reg, len, buf)
#define anx7625_i2c_write(saddr, reg, reg_val) \
	anx7625_reg_write(ctx, saddr, reg, reg_val)
#define anx7625_i2c_block_write(saddr, reg, len, buf) \
	anx7625_reg_block_write(ctx, saddr, reg, len, buf)

#define anx7625_write_or(address, offset, mask) { \
	anx7625_i2c_write(address, offset, \
		((unsigned char)anx7625_i2c_read(address, offset) \
		| (mask))); \
}
#define anx7625_write_and(address, offset, mask) { \
	anx7625_i2c_write(address, offset, \
		((unsigned char)anx7625_i2c_read(address, offset) \
		&(mask))); \
}

#define anx7625_write_and_or(address, offset, and_mask, or_mask) { \
	anx7625_i2c_write(address, offset, \
		(((unsigned char)anx7625_i2c_read(address, offset)) \
		&and_mask) | (or_mask)); \
}
#define anx7625_write_or_and(address, offset, or_mask, and_mask) { \
	anx7625_i2c_write(address, offset, \
		(((unsigned char)anx7625_i2c_read(address, offset)) \
		| or_mask) & (and_mask)); \
}

static void wait_aux_op_finish(struct anx7625_data *ctx, unchar *err_flag)
{
	unchar cnt;
	unchar c;
	struct device *dev = &ctx->client->dev;

	*err_flag = 0;
	cnt = 150;
	while (anx7625_i2c_read(RX_P0, AP_AUX_CTRL_STATUS) &
			AP_AUX_CTRL_OP_EN) {
		usleep_range(2000, 2100);
		if (cnt-- == 0) {
			DRM_DEV_ERROR(dev, "aux operate failed!\n");
			*err_flag = 1;
			break;
		}
	}

	c = anx7625_i2c_read(RX_P0, AP_AUX_CTRL_STATUS);
	if (c & 0x0F) {
		DRM_DEV_DEBUG_DRIVER(dev, "wait aux operation status %02x\n",
				(uint)c);
		*err_flag = 1;
	}
}

#define write_dpcd_addr(addrh, addrm, addrl)\
	do {\
		unchar temp;\
		if (anx7625_i2c_read(RX_P0, AP_AUX_ADDR_7_0) != (unchar)addrl)\
			anx7625_i2c_write(RX_P0, AP_AUX_ADDR_7_0,\
					(unchar)addrl);\
		if (anx7625_i2c_read(RX_P0, AP_AUX_ADDR_15_8) != (unchar)addrm)\
			anx7625_i2c_write(RX_P0, AP_AUX_ADDR_15_8,\
					(unchar)addrm);\
		temp = anx7625_i2c_read(RX_P0, AP_AUX_ADDR_19_16); \
		if ((unchar)(temp & 0x0F)  != ((unchar)addrh & 0x0F)) \
			anx7625_i2c_write(RX_P0, AP_AUX_ADDR_19_16, \
				(temp  & 0xF0) | ((unchar)addrh)); \
	} while (0)

#define sp_tx_aux_polling_enable() \
	anx7625_write_or(TX_P0, TX_DEBUG1, POLLING_EN)
#define sp_tx_aux_polling_disable() \
	anx7625_write_and(TX_P0, TX_DEBUG1, ~POLLING_EN)

static unchar sp_tx_aux_dpcdread_bytes(struct anx7625_data *ctx,
		unchar addrh, unchar addrm,
		unchar addrl, unchar cCount,
		unchar *pBuf)
{
	unchar c;
	unchar bOK;
	struct device *dev = &ctx->client->dev;

	/* command and length */
	c = ((cCount - 1) << 4) | 0x09;
	anx7625_i2c_write(RX_P0, AP_AUX_COMMAND, c);
	/* address */
	write_dpcd_addr(addrh, addrm, addrl);
	/*aux en*/
	anx7625_write_or(RX_P0, AP_AUX_CTRL_STATUS, AP_AUX_CTRL_OP_EN);

	usleep_range(2000, 2100);

	wait_aux_op_finish(ctx, &bOK);
	if (bOK == AUX_ERR) {
		DRM_DEV_ERROR(dev, "aux read failed\n");
		return AUX_ERR;
	}

	c = min(cCount, (unchar)MAX_BUF_CNT);
	anx7625_i2c_block_read(RX_P0, AP_AUX_BUFF_START, MAX_BUF_CNT, pBuf);

	return AUX_OK;
}

static unchar sp_tx_aux_dpcdwrite_bytes(struct anx7625_data *ctx,
		unchar addrh,
		unchar addrm, unchar addrl,
		unchar cCount, unchar *pBuf)
{
	unchar c, ret;
	struct device *dev = &ctx->client->dev;

	/* command and length */
	c =  ((cCount - 1) << 4) | 0x08;
	anx7625_i2c_write(RX_P0, AP_AUX_COMMAND, c);
	/* address */
	write_dpcd_addr(addrh, addrm, addrl);

	/* data */
	c = min((unchar)MAX_BUF_CNT, cCount);
	anx7625_i2c_block_write(RX_P0, AP_AUX_BUFF_START, c, pBuf);

	/* aux en */
	anx7625_write_or(RX_P0,  AP_AUX_CTRL_STATUS, AP_AUX_CTRL_OP_EN);
	wait_aux_op_finish(ctx, &ret);
	DRM_DEV_DEBUG_DRIVER(dev, "aux write done\n");
	return ret;
}

static void sp_tx_pclk_calc(struct anx7625_data *ctx,
		ulong hbr_rbr, unsigned long *pclk,
		unsigned long *M_val, unsigned long *N_val)
{
	ulong str_clk, temp;
	unchar c;

	str_clk = hbr_rbr;

	c = anx7625_i2c_read(TX_P0, M_VID_2);
	temp = c << 16;
	c = anx7625_i2c_read(TX_P0, M_VID_1);
	temp = temp + (c << 8);
	c = anx7625_i2c_read(TX_P0, M_VID_0);
	*M_val = temp + c;

	c = anx7625_i2c_read(TX_P0, N_VID_2);
	temp = c << 16;
	c = anx7625_i2c_read(TX_P0, N_VID_1);
	temp = temp + (c << 8);
	c = anx7625_i2c_read(TX_P0, N_VID_0);
	*N_val = temp + c;

	str_clk = str_clk * (*M_val);
	*pclk = str_clk / temp;
}

static void sp_tx_show_information(struct anx7625_data *ctx)
{
	unchar c, c1;
	uint h_res, h_act, v_res, v_act;
	uint h_fp, h_sw, h_bp, v_fp, v_sw, v_bp;
	struct device *dev = &ctx->client->dev;

	ulong fresh_rate;
	ulong pclk;
	ulong M_val;
	ulong N_val;

	DRM_DEV_DEBUG_DRIVER(dev, "\n********SP Video Information**********\n");

	c = anx7625_i2c_read(TX_P0, SP_TX_LANE_COUNT_SET_REG);
	DRM_DEV_DEBUG_DRIVER(dev, "LC = %02X\n", c);

	c = anx7625_i2c_read(TX_P0, SP_TX_LINK_BW_SET_REG);
	switch (c) {
	case 0x06:
		DRM_DEV_DEBUG_DRIVER(dev, "BW = 1.62G\n");
		/* str_clk = 162; */
		sp_tx_pclk_calc(ctx, BW_162G, &pclk, &M_val, &N_val);

		break;
	case 0x0a:
		DRM_DEV_DEBUG_DRIVER(dev, "BW = 2.7G\n");
		/* str_clk = 270; */
		sp_tx_pclk_calc(ctx, BW_27G, &pclk, &M_val, &N_val);
		break;
	case 0x14:
		DRM_DEV_DEBUG_DRIVER(dev, "BW = 5.4G\n");
		/* str_clk = 540; */
		sp_tx_pclk_calc(ctx, BW_54G, &pclk, &M_val, &N_val);
		break;
	case 0x19:
		DRM_DEV_DEBUG_DRIVER(dev, "BW = 6.75G\n");
		/* str_clk = 675; */
		sp_tx_pclk_calc(ctx, BW_675G, &pclk, &M_val, &N_val);
		break;
	default:
		break;
	}

	delay_ms(1);

	DRM_DEV_DEBUG_DRIVER(dev, "M =%lu, N=%lu, PCLK=%d MHz\n",
			M_val, N_val, (uint)pclk);

	c = anx7625_i2c_read(TX_P2, SP_TX_TOTAL_LINE_STA_L);
	c1 = anx7625_i2c_read(TX_P2, SP_TX_TOTAL_LINE_STA_H);

	v_res = c1;
	v_res = v_res << 8;
	v_res = v_res + c;


	c = anx7625_i2c_read(TX_P2, SP_TX_ACT_LINE_STA_L);
	c1 = anx7625_i2c_read(TX_P2, SP_TX_ACT_LINE_STA_H);

	v_act = c1;
	v_act = v_act << 8;
	v_act = v_act + c;


	c = anx7625_i2c_read(TX_P2, SP_TX_TOTAL_PIXEL_STA_L);
	c1 = anx7625_i2c_read(TX_P2, SP_TX_TOTAL_PIXEL_STA_H);

	h_res = c1;
	h_res = h_res << 8;
	h_res = h_res + c;


	c = anx7625_i2c_read(TX_P2, SP_TX_ACT_PIXEL_STA_L);
	c1 = anx7625_i2c_read(TX_P2, SP_TX_ACT_PIXEL_STA_H);

	h_act = c1;
	h_act = h_act << 8;
	h_act = h_act + c;

	c = anx7625_i2c_read(TX_P2, SP_TX_H_F_PORCH_STA_L);
	c1 = anx7625_i2c_read(TX_P2, SP_TX_H_F_PORCH_STA_H);

	h_fp = c1;
	h_fp = h_fp << 8;
	h_fp = h_fp + c;

	c = anx7625_i2c_read(TX_P2, SP_TX_H_SYNC_STA_L);
	c1 = anx7625_i2c_read(TX_P2, SP_TX_H_SYNC_STA_H);

	h_sw = c1;
	h_sw = h_sw << 8;
	h_sw = h_sw + c;

	c = anx7625_i2c_read(TX_P2, SP_TX_H_B_PORCH_STA_L);
	c1 = anx7625_i2c_read(TX_P2, SP_TX_H_B_PORCH_STA_H);

	h_bp = c1;
	h_bp = h_bp << 8;
	h_bp = h_bp + c;

	c = anx7625_i2c_read(TX_P2, SP_TX_V_F_PORCH_STA);
	v_fp = c;

	c = anx7625_i2c_read(TX_P2, SP_TX_V_SYNC_STA);
	v_sw = c;

	c = anx7625_i2c_read(TX_P2, SP_TX_V_B_PORCH_STA);
	v_bp = c;

	DRM_DEV_DEBUG_DRIVER(dev, "Total resolution is %d * %d\n",
			h_res, v_res);
	DRM_DEV_DEBUG_DRIVER(dev, "HF=%d, HSW=%d, HBP=%d\n",  h_fp, h_sw, h_bp);
	DRM_DEV_DEBUG_DRIVER(dev, "VF=%d, VSW=%d, VBP=%d\n", v_fp, v_sw, v_bp);
	DRM_DEV_DEBUG_DRIVER(dev, "Active resolution is %d * %d", h_act, v_act);

	if (h_res == 0 || v_res == 0)
		fresh_rate = 0;
	else {
		fresh_rate = pclk * 1000;
		fresh_rate = fresh_rate / h_res;
		fresh_rate = fresh_rate * 1000;
		fresh_rate = fresh_rate / v_res;
	}
	DRM_DEV_DEBUG_DRIVER(dev, "   @ %ldHz\n", fresh_rate);

	c = anx7625_i2c_read(TX_P0, SP_TX_VID_CTRL);

	if ((c & 0x06) == 0x00)
		DRM_DEV_DEBUG_DRIVER(dev, "ColorSpace: RGB,");
	else if ((c & 0x06) == 0x02)
		DRM_DEV_DEBUG_DRIVER(dev, "ColorSpace: YCbCr422,");
	else if ((c & 0x06) == 0x04)
		DRM_DEV_DEBUG_DRIVER(dev, "ColorSpace: YCbCr444,");

	c = anx7625_i2c_read(TX_P0, SP_TX_VID_CTRL);

	if ((c & 0xe0) == 0x00)
		DRM_DEV_DEBUG_DRIVER(dev, "6 BPC\n");
	else if ((c & 0xe0) == 0x20)
		DRM_DEV_DEBUG_DRIVER(dev, "8 BPC\n");
	else if ((c & 0xe0) == 0x40)
		DRM_DEV_DEBUG_DRIVER(dev, "10 BPC\n");
	else if ((c & 0xe0) == 0x60)
		DRM_DEV_DEBUG_DRIVER(dev, "12 BPC\n");


	DRM_DEV_DEBUG_DRIVER(dev, "\n******************************\n");

}

static void API_Video_Mute_Control(struct anx7625_data *ctx,
		unsigned char status)
{

	if (status) { /*mute on*/
		/*set mute flag*/
		anx7625_write_or(RX_P0, AP_AV_STATUS, AP_MIPI_MUTE);
		/*clear mipi RX en*/
		anx7625_write_and(RX_P0, AP_AV_STATUS, ~AP_MIPI_RX_EN);
	} else { /*mute off*/
		/*clear mute flag*/
		anx7625_write_and(RX_P0, AP_AV_STATUS, ~AP_MIPI_MUTE);
		/*set MIPI RX  EN*/
		anx7625_write_or(RX_P0, AP_AV_STATUS, AP_MIPI_RX_EN);
	}

}

static void API_Configure_Audio_Input(struct anx7625_data *ctx,
		unsigned char table_id)
{
	/*channel num*/
	anx7625_i2c_write(TX_P2, AUDIO_CHANNEL_STATUS_6,
		audio_format_table[table_id].bAudioChNum << 5);
	/*layout*/
	if (audio_format_table[table_id].bAudioChNum > I2S_CH_2)
		anx7625_write_or(TX_P2, AUDIO_CHANNEL_STATUS_6, 0x01);
	/*FS*/
	anx7625_write_and_or(TX_P2, AUDIO_CHANNEL_STATUS_4, 0xf0,
		audio_format_table[table_id].bAudio_Fs);
	/*word length*/
	anx7625_write_and_or(TX_P2, AUDIO_CHANNEL_STATUS_5, 0xf0,
		audio_format_table[table_id].bAudio_word_len);
	/*I2S/TDM*/
	if (audio_format_table[table_id].bAudioType == AUDIO_I2S) {
		anx7625_write_or(TX_P2, AUDIO_CHANNEL_STATUS_6, I2S_SLAVE_MODE);
		anx7625_write_and(TX_P2, AUDIO_CONTROL_REGISTER,
			~TDM_TIMING_MODE);
	} else {
		anx7625_write_or(TX_P2, AUDIO_CHANNEL_STATUS_6, TDM_SLAVE_MODE);
	/*anx7625_write_or(TX_P2, AUDIO_CONTROL_REGISTER, TDM_TIMING_MODE);*/
	}
	/*audio change flag*/
	anx7625_write_or(RX_P0, AP_AV_STATUS, AP_AUDIO_CHG);

}

static void API_Custom_Register0_Configuration(struct anx7625_data *ctx,
		unsigned char table_id)
{
	unchar i = 0;
	/*custom specific register*/
	if (mipi_video_timing_table[table_id].custom_reg0 != NULL) {
		while (mipi_video_timing_table[table_id].custom_reg0[i]
			.slave_addr) {
			anx7625_i2c_write(mipi_video_timing_table[table_id]
				.custom_reg0[i].slave_addr,
				mipi_video_timing_table[table_id]
				.custom_reg0[i].reg,
				mipi_video_timing_table[table_id]
				.custom_reg0[i].val);
			i++;
		}
	}
}

static void API_Custom_Register1_Configuration(struct anx7625_data *ctx,
		unsigned char table_id)
{
	unchar i = 0;
	/*custom specific register*/
	if (mipi_video_timing_table[table_id].custom_reg1 != NULL) {
		while (mipi_video_timing_table[table_id].custom_reg1[i]
				.slave_addr) {
			anx7625_i2c_write(mipi_video_timing_table[table_id]
				.custom_reg1[i].slave_addr,
				mipi_video_timing_table[table_id]
				.custom_reg1[i].reg,
				mipi_video_timing_table[table_id]
				.custom_reg1[i].val);
			i++;
		}
	}
}

static void DSI_Video_Timing_Configuration(struct anx7625_data *ctx,
		unsigned char table_id)
{
	/*configure pixel clock*/
	anx7625_i2c_write(RX_P0, PIXEL_CLOCK_L,
		(mipi_pixel_frequency(table_id) / 1000000) & 0xFF);
	anx7625_i2c_write(RX_P0, PIXEL_CLOCK_H,
		(mipi_pixel_frequency(table_id) / 1000000) >> 8);
	/*lane count*/
	anx7625_write_and(RX_P1, MIPI_LANE_CTRL_0, 0xfc);
	anx7625_write_or(RX_P1, MIPI_LANE_CTRL_0,
		mipi_lane_count(table_id));
	/*Htotal*/
	anx7625_i2c_write(RX_P2, HORIZONTAL_TOTAL_PIXELS_L,
		mipi_original_htotal(table_id) & 0xFF);
	anx7625_i2c_write(RX_P2, HORIZONTAL_TOTAL_PIXELS_H,
		mipi_original_htotal(table_id) >> 8);
	/*Hactive*/
	anx7625_i2c_write(RX_P2, HORIZONTAL_ACTIVE_PIXELS_L,
		mipi_original_hactive(table_id) & 0xFF);
	anx7625_i2c_write(RX_P2, HORIZONTAL_ACTIVE_PIXELS_H,
		mipi_original_hactive(table_id) >> 8);
	/*HFP*/
	anx7625_i2c_write(RX_P2, HORIZONTAL_FRONT_PORCH_L,
		mipi_original_hfp(table_id) & 0xFF);
	anx7625_i2c_write(RX_P2, HORIZONTAL_FRONT_PORCH_H,
		mipi_original_hfp(table_id) >> 8);
	/*HWS*/
	anx7625_i2c_write(RX_P2, HORIZONTAL_SYNC_WIDTH_L,
		mipi_original_hsw(table_id) & 0xFF);
	anx7625_i2c_write(RX_P2, HORIZONTAL_SYNC_WIDTH_H,
		mipi_original_hsw(table_id) >> 8);
	/*HBP*/
	anx7625_i2c_write(RX_P2, HORIZONTAL_BACK_PORCH_L,
		mipi_original_hbp(table_id) & 0xFF);
	anx7625_i2c_write(RX_P2, HORIZONTAL_BACK_PORCH_H,
		mipi_original_hbp(table_id) >> 8);
	/*Vactive*/
	anx7625_i2c_write(RX_P2, ACTIVE_LINES_L,
		mipi_original_vactive(table_id) & 0xFF);
	anx7625_i2c_write(RX_P2, ACTIVE_LINES_H,
		mipi_original_vactive(table_id)  >> 8);
	/*VFP*/
	anx7625_i2c_write(RX_P2, VERTICAL_FRONT_PORCH,
		mipi_original_vfp(table_id));
	/*VWS*/
	anx7625_i2c_write(RX_P2, VERTICAL_SYNC_WIDTH,
		mipi_original_vsw(table_id));
	/*VBP*/
	anx7625_i2c_write(RX_P2, VERTICAL_BACK_PORCH,
		mipi_original_vbp(table_id));
	/*M value*/
	anx7625_i2c_write(RX_P1, MIPI_PLL_M_NUM_23_16,
		(mipi_m_value(table_id) >> 16) & 0xff);
	anx7625_i2c_write(RX_P1, MIPI_PLL_M_NUM_15_8,
		(mipi_m_value(table_id) >> 8) & 0xff);
	anx7625_i2c_write(RX_P1, MIPI_PLL_M_NUM_7_0,
		mipi_m_value(table_id) & 0xff);
	/*N value*/
	anx7625_i2c_write(RX_P1, MIPI_PLL_N_NUM_23_16,
		(mipi_n_value(table_id) >> 16) & 0xff);
	anx7625_i2c_write(RX_P1, MIPI_PLL_N_NUM_15_8,
		(mipi_n_value(table_id) >> 8) & 0xff);
	anx7625_i2c_write(RX_P1, MIPI_PLL_N_NUM_7_0,
		mipi_n_value(table_id) & 0xff);
	/*diff*/
	anx7625_i2c_write(RX_P1, MIPI_DIGITAL_ADJ_1,
		mipi_diff_ratio(table_id));
}

static void DSC_Video_Timing_Configuration(struct anx7625_data *ctx,
		unsigned char table_id)
{
	unchar i;

	/*config uncompressed video format*/
	/*Htotal*/
	anx7625_i2c_write(TX_P2, HORIZONTAL_TOTAL_PIXELS_L,
		(mipi_original_htotal(table_id) * mipi_compress_ratio(table_id))
		& 0xFF);
	anx7625_i2c_write(TX_P2, HORIZONTAL_TOTAL_PIXELS_H,
		(mipi_original_htotal(table_id) * mipi_compress_ratio(table_id))
		>> 8);
	/*Hactive*/
	anx7625_i2c_write(TX_P2, HORIZONTAL_ACTIVE_PIXELS_L,
		(mipi_original_hactive(table_id)
		 * mipi_compress_ratio(table_id)) & 0xFF);
	anx7625_i2c_write(TX_P2, HORIZONTAL_ACTIVE_PIXELS_H,
		(mipi_original_hactive(table_id)
		 * mipi_compress_ratio(table_id)) >> 8);
	/*HFP*/
	anx7625_i2c_write(TX_P2, HORIZONTAL_FRONT_PORCH_L,
		(mipi_original_hfp(table_id) * mipi_compress_ratio(table_id))
		& 0xFF);
	anx7625_i2c_write(TX_P2, HORIZONTAL_FRONT_PORCH_H,
		(mipi_original_hfp(table_id) * mipi_compress_ratio(table_id))
		>> 8);
	/*HWS*/
	anx7625_i2c_write(TX_P2, HORIZONTAL_SYNC_WIDTH_L,
		(mipi_original_hsw(table_id) * mipi_compress_ratio(table_id))
		& 0xFF);
	anx7625_i2c_write(TX_P2, HORIZONTAL_SYNC_WIDTH_H,
		(mipi_original_hsw(table_id) * mipi_compress_ratio(table_id))
		>> 8);
	/*HBP*/
	anx7625_i2c_write(TX_P2, HORIZONTAL_BACK_PORCH_L,
		(mipi_original_hbp(table_id) * mipi_compress_ratio(table_id))
		& 0xFF);
	anx7625_i2c_write(TX_P2, HORIZONTAL_BACK_PORCH_H,
		(mipi_original_hbp(table_id) * mipi_compress_ratio(table_id))
		>> 8);
	/*Vtotal*/
	anx7625_i2c_write(TX_P2, TOTAL_LINES_L,
		mipi_original_vtotal(table_id) & 0xFF);
	anx7625_i2c_write(TX_P2, TOTAL_LINES_H,
		mipi_original_vtotal(table_id) >> 8);
	/*Vactive*/
	anx7625_i2c_write(TX_P2, ACTIVE_LINES_L,
		mipi_original_vactive(table_id) & 0xFF);
	anx7625_i2c_write(TX_P2, ACTIVE_LINES_H,
		mipi_original_vactive(table_id) >> 8);
	/*VFP*/
	anx7625_i2c_write(TX_P2, VERTICAL_FRONT_PORCH,
		mipi_original_vfp(table_id));
	/*VWS*/
	anx7625_i2c_write(TX_P2, VERTICAL_SYNC_WIDTH,
		mipi_original_vsw(table_id));
	/*VBP*/
	anx7625_i2c_write(TX_P2, VERTICAL_BACK_PORCH,
		mipi_original_vbp(table_id));

	/*config uncompressed video format to woraround */
	/* downstream compatibility issues*/
	/*Htotal*/
	anx7625_i2c_write(RX_P0, TOTAL_PIXEL_L_7E,
		mipi_decompressed_htotal(table_id) & 0xFF);
	anx7625_i2c_write(RX_P0, TOTAL_PIXEL_H_7E,
		mipi_decompressed_htotal(table_id) >> 8);
	/*Hactive*/
	anx7625_i2c_write(RX_P0, ACTIVE_PIXEL_L_7E,
		mipi_decompressed_hactive(table_id) & 0xFF);
	anx7625_i2c_write(RX_P0, ACTIVE_PIXEL_H_7E,
		mipi_decompressed_hactive(table_id) >> 8);
	/*HFP*/
	anx7625_i2c_write(RX_P0, HORIZON_FRONT_PORCH_L_7E,
		mipi_decompressed_hfp(table_id) & 0xFF);
	anx7625_i2c_write(RX_P0, HORIZON_FRONT_PORCH_H_7E,
		mipi_decompressed_hfp(table_id) >> 8);
	/*HWS*/
	anx7625_i2c_write(RX_P0, HORIZON_SYNC_WIDTH_L_7E,
		mipi_decompressed_hsw(table_id) & 0xFF);
	anx7625_i2c_write(RX_P0, HORIZON_SYNC_WIDTH_H_7E,
		mipi_decompressed_hsw(table_id) >> 8);
	/*HBP*/
	anx7625_i2c_write(RX_P0, HORIZON_BACK_PORCH_L_7E,
		mipi_decompressed_hbp(table_id)  & 0xFF);
	anx7625_i2c_write(RX_P0, HORIZON_BACK_PORCH_H_7E,
		mipi_decompressed_hbp(table_id)  >> 8);

	/*config DSC decoder internal blank timing for decoder to start*/
	anx7625_i2c_write(RX_P1, H_BLANK_L, ((mipi_original_htotal(table_id)
		- mipi_original_hactive(table_id))) & 0xFF);
	anx7625_i2c_write(RX_P1, H_BLANK_H, ((mipi_original_htotal(table_id)
		- mipi_original_hactive(table_id))) >> 8);

	/*compress ratio  RATIO [7:6] 3:div2; 0,1,2:div3*/
	anx7625_write_and(RX_P0, R_I2C_1, 0x3f);
	anx7625_write_or(RX_P0, R_I2C_1,
		(5 - mipi_compress_ratio(table_id)) << 6);

	/*PPS table*/
	if (mipi_video_timing_table[table_id].pps_reg != NULL) {
		for (i = 0; i < 0x80; i += 0x10)
			anx7625_i2c_block_write(RX_P2, R_PPS_REG_0 + i, 0x10,
				(unsigned char *)mipi_video_timing_table
				[table_id].pps_reg + i);
	}
}

static void API_ODFC_Configuration(struct anx7625_data *ctx,
		unsigned char table_id)
{

	/*config input reference clock frequency 27MHz/19.2MHz*/
	anx7625_write_and(RX_P1, MIPI_DIGITAL_PLL_16,
		~(REF_CLK_27000kHz << MIPI_FREF_D_IND));
	anx7625_write_or(RX_P1, MIPI_DIGITAL_PLL_16,
		(((XTAL_FRQ >= 26000000UL) && (XTAL_FRQ <= 27000000UL)) ?
		(REF_CLK_27000kHz << MIPI_FREF_D_IND)
		: (REF_CLK_19200kHz << MIPI_FREF_D_IND)));
	/*post divider*/
	anx7625_write_and(RX_P1, MIPI_DIGITAL_PLL_8, 0x0f);
	anx7625_write_or(RX_P1, MIPI_DIGITAL_PLL_8,
		mipi_post_divider(table_id) << 4);

	/*add patch for MIS2-125 (5pcs ANX7625 fail ATE MBIST test)*/
	anx7625_write_and(RX_P1, MIPI_DIGITAL_PLL_7,
	~MIPI_PLL_VCO_TUNE_REG_VAL);

	/*reset ODFC PLL*/
	anx7625_write_and(RX_P1, MIPI_DIGITAL_PLL_7,
		~MIPI_PLL_RESET_N);
	anx7625_write_or(RX_P1, MIPI_DIGITAL_PLL_7,
		MIPI_PLL_RESET_N);
	/*force PLL lock*/
	/*anx7625_i2c_write(TX_P0, DP_CONFIG_24, 0x0c);*/ /*Force HPD*/

}
static void API_DSC_Configuration(struct anx7625_data *ctx,
		unsigned char table_id)
{
	DSC_Video_Timing_Configuration(ctx, table_id);
	/*DSC enable*/
	anx7625_write_or(RX_P0, R_DSC_CTRL_0, DSC_EN);
}

static void  swap_DSI_lane3(struct anx7625_data *ctx)
{
#if (defined(REV_AB) || defined(BONDING_CHANGED_BASED_ON_REV_AA))
	unsigned char  RegValue;
	/* swap MIPI-DSI data lane 3 P and N */
	RegValue = anx7625_i2c_read(RX_P1, MIPI_SWAP);
	RegValue |= (1 << MIPI_SWAP_CH3);
	anx7625_i2c_write(RX_P1, MIPI_SWAP, RegValue);
#endif
}

static void API_DSI_Configuration(struct anx7625_data *ctx,
		unsigned char table_id)

{
	unsigned char  RegValue;

	/* swap MIPI-DSI data lane 3 P and N */
	swap_DSI_lane3(ctx);

	/* DSI clock settings */
	RegValue = (0 << MIPI_HS_PWD_CLK) |
		(0 << MIPI_HS_RT_CLK)  |
		(0 << MIPI_PD_CLK)     |
		(1 << MIPI_CLK_RT_MANUAL_PD_EN) |
		(1 << MIPI_CLK_HS_MANUAL_PD_EN) |
		(0 << MIPI_CLK_DET_DET_BYPASS)  |
		(0 << MIPI_CLK_MISS_CTRL)       |
		(0 << MIPI_PD_LPTX_CH_MANUAL_PD_EN);
	anx7625_i2c_write(RX_P1, MIPI_PHY_CONTROL_3, RegValue);

	/*
	 * Decreased HS prepare timing delay from 160ns to 80ns work with
	 *     a) Dragon board 810 series (Qualcomm AP)
	 *     b) Moving Pixel DSI source (PG3A pattern generator +
	 *	P332 D-PHY Probe) default D-PHY timing
	 */
	anx7625_i2c_write(RX_P1, MIPI_TIME_HS_PRPR, 0x10);  /* 5ns/step */

	anx7625_write_or(RX_P1, MIPI_DIGITAL_PLL_18,
		SELECT_DSI<<MIPI_DPI_SELECT); /* enable DSI mode*/

	DSI_Video_Timing_Configuration(ctx, table_id);

	API_ODFC_Configuration(ctx, table_id);

	/*toggle m, n ready*/
	anx7625_write_and(RX_P1, MIPI_DIGITAL_PLL_6,
		~(MIPI_M_NUM_READY | MIPI_N_NUM_READY));
	usleep_range(1000, 1100);
	anx7625_write_or(RX_P1, MIPI_DIGITAL_PLL_6,
		MIPI_M_NUM_READY | MIPI_N_NUM_READY);

	/*configure integer stable register*/
	anx7625_i2c_write(RX_P1, MIPI_VIDEO_STABLE_CNT, 0x02);
	/*power on MIPI RX*/
	anx7625_i2c_write(RX_P1, MIPI_LANE_CTRL_10, 0x00);
	anx7625_i2c_write(RX_P1, MIPI_LANE_CTRL_10, 0x80);
	usleep_range(10000, 11000);
}

static void API_DPI_Configuration(struct anx7625_data *ctx,
		unsigned char table_id)
{
	/*configure pixel clock*/
	anx7625_i2c_write(RX_P0, PIXEL_CLOCK_L,
		(mipi_pixel_frequency(table_id) / 1000000) & 0xFF);
	anx7625_i2c_write(RX_P0, PIXEL_CLOCK_H,
		(mipi_pixel_frequency(table_id) / 1000000) >> 8);
	/*set DPI mode*/
	/* set to DPI PLL module sel*/
	anx7625_i2c_write(RX_P1, MIPI_DIGITAL_PLL_9, 0x20);
	/*power down MIPI*/
	anx7625_i2c_write(RX_P1, MIPI_LANE_CTRL_10, 0x08);
	/*enable DPI mode*/
	anx7625_i2c_write(RX_P1, MIPI_DIGITAL_PLL_18, 0x1C);
	/*set first edge*/
	anx7625_i2c_write(TX_P2, VIDEO_CONTROL_0, 0x05);
}

static void DPI_Configuration(struct anx7625_data *ctx,
		unsigned char table_id)
{
	struct device *dev = &ctx->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "%s Input Index = %02X\n",
			__func__, table_id);

	/*DSC disable*/
	anx7625_write_and(RX_P0, R_DSC_CTRL_0, ~DSC_EN);
	API_Custom_Register0_Configuration(ctx, table_id);
	API_DPI_Configuration(ctx, table_id);
	API_Custom_Register1_Configuration(ctx, table_id);

	/*set MIPI RX  EN*/
	anx7625_write_or(RX_P0, AP_AV_STATUS, AP_MIPI_RX_EN);
	/*clear mute flag*/
	anx7625_write_and(RX_P0, AP_AV_STATUS, ~AP_MIPI_MUTE);
}

static void command_DPI_Configuration(struct anx7625_data *ctx,
		unsigned char table_id)
{
	struct device *dev = &ctx->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "%s Input Index = %02X\n",
			__func__, table_id);

	anx7625_write_and(TX_P0, 0x87, 0xfe);
	anx7625_write_and(TX_P2, 0x08, 0x7f);

	API_Video_Mute_Control(ctx, 1);

	DPI_Configuration(ctx, table_id);
}

static void DPI_DSC_Configuration(struct anx7625_data *ctx,
		unsigned char table_id)
{
	struct device *dev = &ctx->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "%s Input Index=%02X\n", __func__, table_id);

	API_Custom_Register0_Configuration(ctx, table_id);
	API_DSC_Configuration(ctx, table_id);
	API_ODFC_Configuration(ctx, table_id);
	API_DPI_Configuration(ctx, table_id);
	API_Custom_Register1_Configuration(ctx, table_id);

	/*set MIPI RX  EN*/
	anx7625_write_or(RX_P0, AP_AV_STATUS, AP_MIPI_RX_EN);
	/*clear mute flag*/
	anx7625_write_and(RX_P0, AP_AV_STATUS, ~AP_MIPI_MUTE);
}

static void command_DPI_DSC_Configuration(struct anx7625_data *ctx,
		unsigned char table_id)
{
	struct device *dev = &ctx->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "%s Input Index=%02X\n", __func__, table_id);

	anx7625_write_and(TX_P0, 0x87, 0xfe);
	anx7625_write_and(TX_P2, 0x08, 0x7f);

	API_Video_Mute_Control(ctx, 1);

	DPI_DSC_Configuration(ctx, table_id);
}

static void DSI_Configuration(struct anx7625_data *ctx,
		unsigned char table_id)
{
	struct device *dev = &ctx->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "%s Input Index = %02X\n",
			__func__, table_id);

	API_Custom_Register0_Configuration(ctx, table_id);
	/*DSC disable*/
	anx7625_write_and(RX_P0, R_DSC_CTRL_0, ~DSC_EN);
	API_DSI_Configuration(ctx, table_id);
	API_Custom_Register1_Configuration(ctx, table_id);

	/*set MIPI RX  EN*/
	anx7625_write_or(RX_P0, AP_AV_STATUS, AP_MIPI_RX_EN);
	/*clear mute flag*/
	anx7625_write_and(RX_P0, AP_AV_STATUS, ~AP_MIPI_MUTE);
}

static void command_DSI_Configuration(struct anx7625_data *ctx,
		unsigned char table_id)
{
	struct device *dev = &ctx->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "%s Input Index = %02X\n",
			__func__, table_id);

	anx7625_write_and(TX_P0, 0x87, 0xfe);
	anx7625_write_and(TX_P2, 0x08, 0x7f);

	API_Video_Mute_Control(ctx, 1);

	DSI_Configuration(ctx, table_id);
}

static void DSI_DSC_Configuration(struct anx7625_data *ctx,
		unsigned char table_id)

{
	struct device *dev = &ctx->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "%s Input Index = %02X\n",
			__func__, table_id);

	API_Custom_Register0_Configuration(ctx, table_id);

	API_DSC_Configuration(ctx, table_id);

	API_DSI_Configuration(ctx, table_id);
	API_Custom_Register1_Configuration(ctx, table_id);

	/*set MIPI RX  EN*/
	anx7625_write_or(RX_P0, AP_AV_STATUS, AP_MIPI_RX_EN);
	/*clear mute flag*/
	anx7625_write_and(RX_P0, AP_AV_STATUS, ~AP_MIPI_MUTE);
}

static void command_DSI_DSC_Configuration(struct anx7625_data *ctx,
		unsigned char table_id)

{
	struct device *dev = &ctx->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "%s Input Index = %02X\n",
			__func__, table_id);

	anx7625_write_and(TX_P0, 0x87, 0xfe);
	anx7625_write_and(TX_P2, 0x08, 0x7f);

	API_Video_Mute_Control(ctx, 1);

	DSI_DSC_Configuration(ctx, table_id);
}

static void command_Configure_Audio_Input(struct anx7625_data *ctx,
		unsigned char table_id)
{
	struct device *dev = &ctx->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "%s Input Index = %02X\n",
			__func__, table_id);

	API_Configure_Audio_Input(ctx, table_id);
}

static void command_Mute_Video(struct anx7625_data *ctx,
		unsigned char mute_flag)
{
	struct device *dev = &ctx->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "%s: %d\n", __func__, mute_flag);

	if (mute_flag == 1) {
		/*disable video input*/
		API_Video_Mute_Control(ctx, 1);
	} else {
		/*enable video input*/
		API_Video_Mute_Control(ctx, 0);
	}
}

const unsigned char ANX_OUI[3] = { 0x00, 0x22, 0xB9 };

static unsigned char is_anx_dongle(struct anx7625_data *ctx)
{
	unsigned char buf[3];

	/*  0x0500~0x0502: BRANCH_IEEE_OUI*/
	sp_tx_aux_dpcdread_bytes(ctx, 0x00, 0x05, 0x00, sizeof(buf), buf);
	if (memcmp(buf, ANX_OUI, 3) == 0)
		return 1;

	return 0;
}

static void sp_tx_get_rx_bw(struct anx7625_data *ctx, unsigned char *bw)
{
	unchar data_buf[4];
	/*
	 * When ANX dongle connected, if CHIP_ID = 0x7750, bandwidth is 6.75G,
	 * because ANX7750 DPCD 0x052x was not available.
	 */
	if (is_anx_dongle(ctx)) {
		sp_tx_aux_dpcdread_bytes(ctx, 0x00, 0x05, 0x03, 0x04, data_buf);
		if ((data_buf[0] == 0x37) && (data_buf[1] == 0x37)
			&& (data_buf[2] == 0x35) && (data_buf[3] == 0x30)) {
			*bw = 0x19;
		} else {
			sp_tx_aux_dpcdread_bytes(ctx, 0x00, 0x05, 0x21, 1, bw);
			/*
			 * some ANX dongle read out value 0,
			 * retry standard register.
			 */
			if (((*bw) == 0) || ((*bw) == 0xff))
				sp_tx_aux_dpcdread_bytes(ctx, 0x00, 0x00,
					DPCD_MAX_LINK_RATE,
					1, bw);
		}
	} else
		sp_tx_aux_dpcdread_bytes(ctx, 0x00, 0x00,
			DPCD_MAX_LINK_RATE, 1, bw);
}

static void SP_CTRL_Dump_Reg(struct anx7625_data *ctx)
{
	struct device *dev = &ctx->client->dev;
	unsigned int begin_value = 0x70, end_value = 0xFF, i;
	uint8_t temp, D3, D4, D5, D6, D7, D8, c;
	unsigned int Maud, Naud;

	for (i = begin_value; i <= end_value; i++) {
		temp = anx7625_i2c_read(SP_TX_PORT0_ADDR, i);
		DRM_DEV_ERROR(dev, "reg:%x,offset:%x, temp:%d\n",
			SP_TX_PORT0_ADDR, i, temp);
	}
	for (i = begin_value; i <= end_value; i++) {
		temp = anx7625_i2c_read(SP_TX_PORT2_ADDR, i);
		DRM_DEV_ERROR(dev, "reg:%x,offset:%x, temp:%d\n",
			SP_TX_PORT2_ADDR, i, temp);
	}

	D3 = anx7625_i2c_read(SP_TX_PORT0_ADDR, 0xD3);
	D4 = anx7625_i2c_read(SP_TX_PORT0_ADDR, 0xD4);
	D5 = anx7625_i2c_read(SP_TX_PORT0_ADDR, 0xD5);
	Maud = D5 << 16 | D4 << 8 | D3;

	D6 = anx7625_i2c_read(SP_TX_PORT0_ADDR, 0xD6);
	D7 = anx7625_i2c_read(SP_TX_PORT0_ADDR, 0xD7);
	D8 = anx7625_i2c_read(SP_TX_PORT0_ADDR, 0xD8);
	Naud = D8 << 16 | D7 << 8 | D6;

	c = anx7625_i2c_read(MIPI_RX_PORT1_ADDR, MIPI_ANALOG_PWD_CTRL1);
	if (c & 0x10) {
		c = anx7625_i2c_read(SP_TX_PORT0_ADDR, SP_TX_LINK_BW_SET_REG);
		if (c == 0x06)
			DRM_DEV_ERROR(dev, "   BW = 1.62G");
		else if (c == 0x0a)
			DRM_DEV_ERROR(dev, "   BW = 2.7G");
		else if (c == 0x14)
			DRM_DEV_ERROR(dev, "   BW = 5.4G");
		else if (c == 0x19)
			DRM_DEV_ERROR(dev, "   BW = 6.75G");
	} else {
		c = anx7625_i2c_read(SP_TX_PORT0_ADDR, SP_TX_LINK_BW_SET_REG);
		if (c == 0x06)
			DRM_DEV_ERROR(dev, "   BW = 1.62G");
		else if (c == 0x0a)
			DRM_DEV_ERROR(dev, "   BW = 2.7G");
		else if (c == 0x14)
			DRM_DEV_ERROR(dev, "   BW = 5.4G");
		else if (c == 0x19)
			DRM_DEV_ERROR(dev, "   BW = 6.75G");
	}

	/*freqency = (Maud / Naud) * (540000 / 512);*/
	DRM_DEV_ERROR(dev,
		"Maud:%d, Naud:%d, (Maud / Naud * 540 000 / 512) KHz\n",
		Maud, Naud);
}

static void anx7625_dp_start(struct anx7625_data *ctx)
{
	API_Configure_Audio_Input(ctx, AUDIO_I2S_2CH_48K);

#ifdef ANX7625_DSI
	if (ctx->vtotal < 720 && ctx->htotal < 1280)
		DPI_Configuration(ctx, RESOLUTION_480P_DSI);
	else if (ctx->vtotal < 1080 && ctx->htotal < 1920)
		DPI_Configuration(ctx, RESOLUTION_720P_DSI);
	else
		DPI_Configuration(ctx, RESOLUTION_1080P30_DSI);
#else
	if (ctx->vtotal < 720 && ctx->htotal < 1280)
		DPI_Configuration(ctx, RESOLUTION_480P_DSI);
	else if (ctx->vtotal < 1080 && ctx->htotal < 1920)
		DPI_Configuration(ctx, RESOLUTION_720P_DSI);
	else
		DPI_Configuration(ctx, RESOLUTION_1080P30_DSI);
#endif
}

static void anx7625_dp_stop(struct anx7625_data *ctx)
{
	struct device *dev = &ctx->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "%s, stop dp output\n", __func__);

	/*
	 * video disable: 0x72:08 bit 7 = 0;
	 * audio disable: 0x70:87 bit 0  = 0;
	 */
	anx7625_write_and(TX_P0, 0x87, 0xfe);
	anx7625_write_and(TX_P2, 0x08, 0x7f);

	API_Video_Mute_Control(ctx, 1);
}

static void sp_tx_rst_aux(struct anx7625_data *ctx)
{
	anx7625_write_or(TX_P2, RST_CTRL2, AUX_RST);
	anx7625_write_and(TX_P2, RST_CTRL2, ~AUX_RST);
}

static unchar  sp_tx_aux_wr(struct anx7625_data *ctx, unchar offset)
{
	unchar c;

	anx7625_i2c_write(RX_P0, AP_AUX_BUFF_START, offset);
	anx7625_i2c_write(RX_P0, AP_AUX_COMMAND, 0x04);
	anx7625_write_or(RX_P0, AP_AUX_CTRL_STATUS, AP_AUX_CTRL_OP_EN);
	wait_aux_op_finish(ctx, &c);

	return c;
}

static unchar sp_tx_aux_rd(struct anx7625_data *ctx, unchar len_cmd)
{
	unchar c = 0;

	anx7625_i2c_write(RX_P0, AP_AUX_COMMAND, len_cmd);
	anx7625_write_or(RX_P0, AP_AUX_CTRL_STATUS, AP_AUX_CTRL_OP_EN);
	wait_aux_op_finish(ctx, &c);

	return c;
}

static unchar sp_tx_get_edid_block(struct anx7625_data *ctx)
{
	unchar c = 0;
	struct device *dev = &ctx->client->dev;

	sp_tx_aux_wr(ctx, 0x7e);
	sp_tx_aux_rd(ctx, 0x01);
	c = anx7625_i2c_read(RX_P0, AP_AUX_BUFF_START);
	DRM_DEV_DEBUG_DRIVER(dev, " EDID Block = %d\n", (int)(c + 1));

	if (c > 3)
		c = 3;

	return c;
}

static unchar edid_read(struct anx7625_data *ctx,
		unchar offset, unchar *pblock_buf)
{
	unchar c, cnt = 0;
	struct device *dev = &ctx->client->dev;

	c = 0;
	for (cnt = 0; cnt < 3; cnt++) {
		sp_tx_aux_wr(ctx, offset);
		/* set I2C read com 0x01 mot = 0 and read 16 bytes  */
		c = sp_tx_aux_rd(ctx, 0xf1);

		if (c == 1) {
			sp_tx_rst_aux(ctx);
			DRM_DEV_DEBUG_DRIVER(dev, "edid read failed, reset!\n");
			cnt++;
		} else {
			anx7625_i2c_block_read(RX_P0, AP_AUX_BUFF_START,
				MAX_BUF_CNT, pblock_buf);
			return 0;
		}
	}

	return 1;

}

static unchar segments_edid_read(struct anx7625_data *ctx,
		unchar segment, unchar *buf, unchar offset)
{
	unchar c, cnt = 0;
	struct device *dev = &ctx->client->dev;

	/*write address only*/
	anx7625_i2c_write(RX_P0, AP_AUX_ADDR_7_0, 0x30);
	anx7625_i2c_write(RX_P0, AP_AUX_COMMAND, 0x04);
	anx7625_i2c_write(RX_P0, AP_AUX_CTRL_STATUS,
		AP_AUX_CTRL_ADDRONLY | AP_AUX_CTRL_OP_EN);

	wait_aux_op_finish(ctx, &c);
	/*write segment address*/
	sp_tx_aux_wr(ctx, segment);
	/*data read*/
	anx7625_i2c_write(RX_P0, AP_AUX_ADDR_7_0, 0x50);

	for (cnt = 0; cnt < 3; cnt++) {
		sp_tx_aux_wr(ctx, offset);
		/* set I2C read com 0x01 mot = 0 and read 16 bytes*/
		c = sp_tx_aux_rd(ctx, 0xf1);

		if (c == 1) {
			sp_tx_rst_aux(ctx);
			DRM_DEV_ERROR(dev, "segment read failed, reset!\n");
			cnt++;
		} else {
			anx7625_i2c_block_read(RX_P0,
					AP_AUX_BUFF_START, MAX_BUF_CNT, buf);
			return 0;
		}
	}

	return 1;
}

static unchar sp_tx_edid_read(struct anx7625_data *ctx,
		unchar *pedid_blocks_buf)
{
	unchar offset, edid_pos;
	unchar count, blocks_num;
	unchar pblock_buf[MAX_BUF_CNT];
	unchar i, j;
	unchar g_edid_break = 0;
	struct device *dev = &ctx->client->dev;

	/*address initial*/
	anx7625_i2c_write(RX_P0, AP_AUX_ADDR_7_0, 0x50);
	anx7625_i2c_write(RX_P0, AP_AUX_ADDR_15_8, 0);
	anx7625_write_and(RX_P0, AP_AUX_ADDR_19_16, 0xf0);

	blocks_num = sp_tx_get_edid_block(ctx);

	count = 0;

	do {
		switch (count) {
		case 0:
		case 1:
			for (i = 0; i < 8; i++) {
				offset = (i + count * 8) * MAX_BUF_CNT;
				g_edid_break = edid_read(ctx, offset,
						pblock_buf);

				if (g_edid_break == 1)
					break;

				memcpy(&pedid_blocks_buf[offset],
						pblock_buf, MAX_BUF_CNT);
			}

			break;
		case 2:
			offset = 0x00;

			for (j = 0; j < 8; j++) {
				edid_pos = (j + count * 8) * MAX_BUF_CNT;
				if (g_edid_break == 1)
					break;

				segments_edid_read(ctx, count / 2,
						pblock_buf, offset);
				memcpy(&pedid_blocks_buf[edid_pos],
						pblock_buf, MAX_BUF_CNT);
				offset = offset + 0x10;
			}

			break;
		case 3:
			offset = 0x80;

			for (j = 0; j < 8; j++) {
				edid_pos = (j + count * 8) * MAX_BUF_CNT;
				if (g_edid_break == 1)
					break;

				segments_edid_read(ctx, count / 2,
						pblock_buf, offset);
				memcpy(&pedid_blocks_buf[edid_pos],
						pblock_buf, MAX_BUF_CNT);
				offset = offset + 0x10;
			}

			break;
		default:
			break;
		}

		count++;

	} while (blocks_num >= count);

	/* check edid data */
	if (drm_edid_is_valid((struct edid *)pedid_blocks_buf) == false)
		DRM_DEV_ERROR(dev, "WARNING! %s : edid check failed!\n",
				__func__);

	/*reset aux channel*/
	sp_tx_rst_aux(ctx);

	return blocks_num;
}

#include <linux/gcd.h>
#define  MAX_UNSIGNED_24BIT   16777215UL
/* reduction of fraction a/b */
static void reduction_of_a_fraction(unsigned long *a, unsigned long *b)
{
	unsigned long  g;
	unsigned long  tmp_a, tmp_b;
	unsigned int   i = 1;

	g = gcd(*a, *b);
	*a /= g;
	*b /= g;

	tmp_a = *a;
	tmp_b = *b;

	while ((*a > MAX_UNSIGNED_24BIT) || (*b > MAX_UNSIGNED_24BIT)) {
		i++;
		*a = tmp_a / i;
		*b = tmp_b / i;
	}
	/*
	 * in the end, make a, b larger to have higher ODFC
	 * PLL output frequency accuracy
	 */
	while ((*a < MAX_UNSIGNED_24BIT) && (*b < MAX_UNSIGNED_24BIT)) {
		*a <<= 1;
		*b <<= 1;
	}

	*a >>= 1;
	*b >>= 1;
}


/*
 * calculate ODFC PLL settings for DSI
 * given a pixel_frequency which belongs to [18750000, 297000000],
 * decide integer values M, N, and post_divider to satisfy
 * pixel_frequency = XTAL_FRQ * M / N / post_divider
 * (if not exactly equal, try to minimize the error)
 * post_divider belongs to [1, 16]
 * M belongs to [1, 2^24-1]
 * N belongs to [1, 2^24-1]
 * XTAL_FRQ * M / N belongs to [300000000, 800000000]
 * f_vco frequency:
 * band 0:    1 ~ 1.15 GHz
 * band 1: 1.15 ~ 1.3  GHz
 * band 2:  1.3 ~ 1.5  GHz
 * band 3:  1.5 ~ 2.0  GHz
 *
 * band 3 is usable but not recommended, as using band 3:
 * a) The power consumption is higher.
 * b) For SS corner chips, VCO may not work at 2GHz.
 *
 * let f_vco = 1~1.5GHz ==> f2 = f_vco = 1~1.5GHz
 * ==> f1 = 0.5~0.75GHz ==> add some margin, let f1 = 0.52~0.73GHz
 */
#define  POST_DIVIDER_MIN    1
#define  POST_DIVIDER_MAX   16
#define  PLL_OUT_FREQ_MIN    520000000UL
#define  PLL_OUT_FREQ_MAX    730000000UL
#define  PLL_OUT_FREQ_ABS_MIN    300000000UL
#define  PLL_OUT_FREQ_ABS_MAX    800000000UL
static char  cal_ODFC_PLL_settings_DSI(struct device *dev,
		unsigned long pixel_frequency, unsigned long *M,
		unsigned long *N, unsigned char *post_divider)
{
	unsigned long pixel_cal_freq;

	if (pixel_frequency > PLL_OUT_FREQ_ABS_MAX / POST_DIVIDER_MIN) {
		DRM_DEV_ERROR(dev, "ERROR! %s : pixel clock freq = %lu>%luHz\n",
				__func__,
				pixel_frequency,
				PLL_OUT_FREQ_ABS_MAX / POST_DIVIDER_MIN);
		return  -AUX_ERR;  /* pixel clock frequency is too high*/
	}

	if (pixel_frequency < PLL_OUT_FREQ_ABS_MIN / POST_DIVIDER_MAX) {
		DRM_DEV_ERROR(dev, "ERROR! %s : pixel clock freq = %lu<%luHz\n",
				__func__,
				pixel_frequency,
				PLL_OUT_FREQ_ABS_MIN / POST_DIVIDER_MAX);
		return  -AUX_ERR;  /* pixel clock frequency is too low*/
	}

	*post_divider = 1;

	while (1) {
		if (pixel_frequency >= (PLL_OUT_FREQ_MIN / (*post_divider)))
			break;


		*post_divider += 1;
	}

	if (*post_divider > POST_DIVIDER_MAX) {
		*post_divider = 1;

		while (1) {
			pixel_cal_freq = PLL_OUT_FREQ_ABS_MIN / (*post_divider);
			if (pixel_frequency >= pixel_cal_freq)
				break;

			*post_divider += 1;
		}

		/*
		 * internal error A (theoretically speaking, should not happen)
		 */
		if (*post_divider > POST_DIVIDER_MAX)
			return  -AUX_ERR;

	}

	/* patch to improve the accuracy */
	if (*post_divider == 7) {
		/* 27,000,000 is not divisible by 7*/
		*post_divider = 8;
	} else if (*post_divider == 11) {
		/* 27,000,000 is not divisible by 11*/
		*post_divider = 12;
	} else if ((*post_divider == 13) || (*post_divider == 14)) {
		/*27,000,000 is not divisible by 13 or 14*/
		*post_divider = 15;
	}

	if (pixel_frequency * (*post_divider) > PLL_OUT_FREQ_ABS_MAX)
		return  -AUX_ERR;  /* internal error B*/


	/*
	 * Theoretical analysis of why "internal error B" should not happen:
	 * 730MHz/520MHz = 1.404
	 * The impact of "patch to improve the accuracy":
	 * In the worst case, e.g.
	 * pixel_frequency == PLL_OUT_FREQ_MIN / (6+¦Ä) or
	 * pixel_frequency == PLL_OUT_FREQ_ABS_MIN / (6+¦Ä)
	 * 0<¦Ä<<1, "¦Ä<<1" means ¦Ä is much less than 1, say 1/1000.
	 * After such "patch to improve the accuracy", (6+¦Ä)
	 * will be corrected to 8.
	 * 8/(7-1) = 1.333
	 * 12/(11-1) = 1.2
	 * 15/(13-1) = 1.25
	 * All of these ratios are lower than 1.404, not to mention
	 * 800MHz/520MHz = 1.538
	 */

	*M = pixel_frequency;
	*N = XTAL_FRQ / (*post_divider);
	reduction_of_a_fraction(M, N);

	return  AUX_OK;
}

static void reconfig_current_pclk(struct anx7625_data *ctx,
		unsigned char id, unsigned char direction,
		unsigned int delta_clk)
{
	unsigned long temp_m, temp_n;
	unsigned char temp_div;
	unsigned char ret = 0;
	struct device *dev = &ctx->client->dev;

	if (direction)
		mipi_video_timing_table[id].MIPI_pixel_frequency += (delta_clk);
	else
		mipi_video_timing_table[id].MIPI_pixel_frequency -= (delta_clk);

	ret = cal_ODFC_PLL_settings_DSI(
			dev,
			mipi_video_timing_table[id].MIPI_pixel_frequency,
			&temp_m,
			&temp_n,
			&temp_div
			);
	if (ret != AUX_OK) {
		DRM_DEV_ERROR(dev, "Calculate M N value failed!\n");
		return;
	}
	mipi_video_timing_table[id].M = temp_m;
	mipi_video_timing_table[id].N = temp_n;
	mipi_video_timing_table[id].post_divider = temp_div - 1;

	DRM_DEV_DEBUG_DRIVER(dev, "Config New Pixel CLK=%ld\n",
			mipi_video_timing_table[id].MIPI_pixel_frequency);
	DRM_DEV_DEBUG_DRIVER(dev, "new M=0x%lx\n",
			mipi_video_timing_table[id].M);
	DRM_DEV_DEBUG_DRIVER(dev, "new N=0x%lx\n",
			mipi_video_timing_table[id].N);
	DRM_DEV_DEBUG_DRIVER(dev, "new post_divider=%d\n",
			mipi_video_timing_table[id].post_divider);

}

static void anx7625_power_on(struct anx7625_data *ctx)
{
	struct device *dev = &ctx->client->dev;

	/*power on pin enable */
	gpio_set_value(ctx->pdata.gpio_p_on, 1);
	usleep_range(10000, 11000);
	/*power reset pin enable */
	gpio_set_value(ctx->pdata.gpio_reset, 1);
	usleep_range(10000, 11000);

	DRM_DEV_DEBUG_DRIVER(dev, "%s %s: Anx7625 power on !\n",
			LOG_TAG, __func__);
}

static void anx7625_power_standby(struct anx7625_data *ctx)
{
	struct device *dev = &ctx->client->dev;

	gpio_set_value(ctx->pdata.gpio_reset, 0);
	usleep_range(1000, 1100);
	gpio_set_value(ctx->pdata.gpio_p_on, 0);
	usleep_range(1000, 1100);

	DRM_DEV_DEBUG_DRIVER(dev, "%s %s: anx7625 power down\n",
			LOG_TAG, __func__);
}

/* basic configurations of ANX7625 */
static void anx7625_config(struct anx7625_data *ctx)
{
	anx7625_i2c_write(RX_P0, XTAL_FRQ_SEL, XTAL_FRQ_27M);
}

#define FLASH_LOAD_STA 0x05
#define FLASH_LOAD_STA_CHK	(1<<7)

static void anx7625_power_on_init(struct anx7625_data *ctx)
{
	int retry_count, i;
	char r = 0;
	struct device *dev = &ctx->client->dev;

	for (retry_count = 0; retry_count < 3; retry_count++) {
		anx7625_power_on(ctx);
		anx7625_config(ctx);

		for (i = 0; i < OCM_LOADING_TIME; i++) {
			/*Interface work? */
			r = anx7625_i2c_read(OCM_SLAVE_I2C_ADDR,
					FLASH_LOAD_STA);
			if ((r & FLASH_LOAD_STA_CHK) == FLASH_LOAD_STA_CHK) {
				DRM_DEV_DEBUG_DRIVER(dev,
					"%s %s: interface initialization\n",
					LOG_TAG, __func__);

				/*reset main ocm*/
				anx7625_i2c_write(RX_P0, 0x88,  0x40);
				/*Disable PD*/
				anx7625_i2c_write(OCM_SLAVE_I2C_ADDR,
						AP_AV_STATUS,
						AP_DISABLE_PD);
				/*release main ocm*/
				anx7625_i2c_write(RX_P0, 0x88,  0x00);
				DRM_DEV_DEBUG_DRIVER(dev,
						"Firmware version %02x%02x,",
					anx7625_i2c_read(OCM_SLAVE_I2C_ADDR,
						OCM_FW_VERSION),
					anx7625_i2c_read(OCM_SLAVE_I2C_ADDR,
						OCM_FW_REVERSION));
				DRM_DEV_DEBUG_DRIVER(dev, "Driver version %s\n",
						ANX7625_DRV_VERSION);

				return;
			}
			usleep_range(1000, 1100);
		}
		anx7625_power_standby(ctx);
	}
}

static int anx7625_extcon_notifier(struct notifier_block *nb,
				  unsigned long event, void *ptr)
{
	struct anx7625_data *ctx =
		container_of(nb, struct anx7625_data, event_nb);

	schedule_work(&ctx->extcon_wq);
	return NOTIFY_DONE;
}

static void anx7625_extcon_work(struct work_struct *work)
{
	struct anx7625_data *ctx =
		container_of(work, struct anx7625_data, extcon_wq);

	int state = extcon_get_state(ctx->extcon, EXTCON_DISP_DP);

#ifdef LOW_POWER_MODE
	if (state > 0) {
		if (atomic_read(&ctx->power_status) == 0) {
			anx7625_power_on_init(ctx);
			atomic_set(&ctx->power_status, 1);
		}
	} else {
		if (atomic_read(&ctx->power_status) == 1) {
			anx7625_power_standby(ctx);
			atomic_set(&ctx->power_status, 0);
		}
	}
#endif
}

static int anx7625_extcon_notifier_init(struct anx7625_data *ctx)
{
	int ret;
	struct device *dev = &ctx->client->dev;

	ctx->event_nb.notifier_call = anx7625_extcon_notifier;
	INIT_WORK(&ctx->extcon_wq, anx7625_extcon_work);
	ret = devm_extcon_register_notifier(&ctx->client->dev, ctx->extcon,
					    EXTCON_DISP_DP, &ctx->event_nb);
	if (ret) {
		DRM_DEV_ERROR(dev, "failed to register notifier for DP");
		return ret;
	}
	return 0;
}

static void anx7625_free_gpio(struct anx7625_data *platform)
{
	if (platform->pdata.gpio_intr_hpd)
		gpio_free(platform->pdata.gpio_intr_hpd);

	gpio_free(platform->pdata.gpio_reset);
	gpio_free(platform->pdata.gpio_p_on);
}

static int anx7625_init_gpio(struct anx7625_data *platform)
{
	int ret = 0;
	struct device *dev = &platform->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "%s %s: anx7625 init gpio\n", LOG_TAG,
			__func__);
	/*  gpio for chip power down  */
	ret = gpio_request(platform->pdata.gpio_p_on,
		"anx7625_p_on_ctl");
	if (ret) {
		DRM_DEV_ERROR(dev, "%s : failed to request gpio %d\n", __func__,
			platform->pdata.gpio_p_on);
		goto err0;
	}
	/*  gpio for chip reset  */
	ret = gpio_request(platform->pdata.gpio_reset,
		"anx7625_reset_n");
	if (ret) {
		DRM_DEV_ERROR(dev, "%s : failed to request gpio %d\n",
				__func__,
				platform->pdata.gpio_reset);
		goto err1;
	}

	if (platform->pdata.gpio_intr_hpd) {
		/*  gpio for chip interface communaction */
		ret = gpio_request(platform->pdata.gpio_intr_hpd,
			"anx7625_hpd");
		if (ret) {
			DRM_DEV_ERROR(dev, "%s : failed to request gpio %d\n",
					__func__,
					platform->pdata.gpio_intr_hpd);
			goto err2;
		}
	}

	goto out;


err2:
	if (platform->pdata.gpio_intr_hpd)
		gpio_free(platform->pdata.gpio_intr_hpd);
err1:
	gpio_free(platform->pdata.gpio_reset);
err0:
	gpio_free(platform->pdata.gpio_p_on);

	return 1;
out:

	return 0;
}

static void anx7625_stop_dp_work(struct anx7625_data *ctx)
{
	ctx->hpd_status = 0;
	ctx->hpd_high_cnt = 0;

	if (ctx->slimport_edid_p != NULL)
		kfree(ctx->slimport_edid_p);
	ctx->slimport_edid_p = NULL;
}

static void anx7625_start_dp_work(struct anx7625_data *ctx)
{
	unsigned char edid_blocks[FOUR_BLOCK_SIZE];
	unsigned char  blocks_num, c;
	u8 ByteBuf[MAX_BUF_CNT];
	u8 hdcp_cap;
	struct device *dev = &ctx->client->dev;

	u8 sp_tx_bw;  /*linktraining banwidth*/
	u8 sp_tx_lane_count; /*link training lane count*/

	if (ctx->hpd_high_cnt >= 2) {
		DRM_DEV_DEBUG_DRIVER(dev, "anx7625 filter useless HPD\n");
		return;
	}

	ctx->hpd_high_cnt++;

	if (ctx->slimport_edid_p == NULL) {
		ctx->slimport_edid_p =
			kmalloc(sizeof(struct s_edid_data), GFP_KERNEL);
		memset(ctx->slimport_edid_p, 0, sizeof(struct s_edid_data));
	}

	blocks_num = sp_tx_edid_read(ctx, edid_blocks);

	/*read EDID*/
	if (ctx->slimport_edid_p != NULL) {

		struct s_edid_data *p_edid =
			(struct s_edid_data *)ctx->slimport_edid_p;

		memcpy(p_edid->EDID_block_data,
			edid_blocks, (blocks_num + 1) * 128);

		p_edid->edid_block_num = blocks_num;

		sp_tx_get_rx_bw(ctx, &sp_tx_bw);

		sp_tx_aux_dpcdread_bytes(ctx,
			0x00, 0x00, DPCD_MAX_LANE_COUNT,
			1, &sp_tx_lane_count);

		sp_tx_lane_count = sp_tx_lane_count & 0x1f;
		sp_tx_aux_dpcdread_bytes(ctx,
			0x06, 0x80, 0x28,
			1, ByteBuf);  /* read Bcap*/

		if ((ByteBuf[0] & 0x01) == 1)
			hdcp_cap = HDCP14_SUPPORT;
		else
			hdcp_cap = NO_HDCP_SUPPORT;

		/*not support HDCP*/
		anx7625_write_and(RX_P1, 0xee, 0x9f);

		if (hdcp_cap == HDCP14_SUPPORT) {
			/*anx7625_write_or(RX_P1, 0xee, 0x20);*/
			DRM_DEV_DEBUG_DRIVER(dev, "HDCP1.4\n");
		} else if (hdcp_cap == HDCP22_SUPPORT) {
			/*anx7625_write_or(RX_P1, 0xee, 0x40);*/
			DRM_DEV_DEBUG_DRIVER(dev, "HDCP2.2\n");
		}

		/*try auth flag*/
		anx7625_write_or(RX_P1, 0xec, 0x10);
		/* interrupt for DRM*/
		anx7625_write_or(RX_P1, 0xff, 0x01);
		DRM_DEV_DEBUG_DRIVER(dev,
			"MAX BW=%02x, MAX Lane cnt=%02x, HDCP=%02x\n",
			(unsigned int)sp_tx_bw,
			(unsigned int)sp_tx_lane_count,
			(unsigned int)hdcp_cap);

		c = anx7625_i2c_read(MIPI_RX_PORT1_ADDR, 0x86);
		DRM_DEV_DEBUG_DRIVER(dev, "Secure OCM version=%02x\n",
				(unsigned int)c);
	}
}

static void dp_hpd_change_handler(struct anx7625_data *ctx, bool on)
{
	struct device *dev = &ctx->client->dev;

	/* hpd changed */
	DRM_DEV_DEBUG_DRIVER(dev, "dp_hpd_change_default_func: %d\n",
			(unsigned int)on);

	if (on == 0) {
		DRM_DEV_DEBUG_DRIVER(dev, " HPD low\n");
		anx7625_stop_dp_work(ctx);
	} else {
		DRM_DEV_DEBUG_DRIVER(dev, " HPD high\n");
		anx7625_start_dp_work(ctx);
	}

	ctx->hpd_status = on;

}

static void anx7625_main_process(struct anx7625_data *ctx)
{
	u8 intr_vector = 0, status = 0;
	struct device *dev = &ctx->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "%s %s:power_status=%d\n",
		LOG_TAG, __func__,
		(unsigned int)atomic_read(&ctx->power_status));

	anx7625_i2c_write(TCPC_INTERFACE, INTR_ALERT_1, 0xFF);
	intr_vector = anx7625_i2c_read(OCM_SLAVE_I2C_ADDR,
						INTERFACE_CHANGE_INT);
	anx7625_i2c_write(OCM_SLAVE_I2C_ADDR, INTERFACE_CHANGE_INT,
			intr_vector & (~intr_vector));

	if (intr_vector & HPD_STATUS_CHANGE) {
		status = anx7625_i2c_read(OCM_SLAVE_I2C_ADDR, SYSTEM_STSTUS);
		dp_hpd_change_handler(ctx, status & HPD_STATUS);
		drm_helper_hpd_irq_event(ctx->connector.dev);
	}
}

static void anx7625_work_func(struct work_struct *work)
{
	struct anx7625_data *ctx = container_of(work,
			struct anx7625_data, work);

	mutex_lock(&ctx->lock);
	anx7625_main_process(ctx);
	mutex_unlock(&ctx->lock);
}

static irqreturn_t anx7625_intr_hpd_isr(int irq, void *data)
{

	struct anx7625_data *ctx = (struct anx7625_data *)data;

	if (atomic_read(&ctx->power_status) != 1)
		return IRQ_NONE;

	queue_work(ctx->workqueue, &ctx->work);

	return IRQ_HANDLED;
}

#ifdef CONFIG_OF
static int anx7625_parse_dt(struct device *dev,
	struct anx7625_platform_data *pdata)
{
	struct device_node *np = dev->of_node;

	pdata->gpio_p_on =
		of_get_named_gpio_flags(np, "analogix,p-on-gpio",
		0, NULL);

	pdata->gpio_reset =
		of_get_named_gpio_flags(np, "analogix,reset-gpio",
		0, NULL);

	pdata->gpio_intr_hpd =
		of_get_named_gpio_flags(np, "analogix,intr-hpd-gpio",
		0, NULL);

	DRM_DEV_DEBUG_DRIVER(dev, "%s gpio p_on : %d, reset : %d\n",
		LOG_TAG, pdata->gpio_p_on,
		pdata->gpio_reset);

	return 0;
}
#else
static int anx7625_parse_dt(struct device *dev,
	struct anx7625_platform_data *pdata)
{
	return -ENODEV;
}
#endif

static ssize_t anx7625_rd_reg(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)
{
	struct anx7625_data *ctx = dev_get_drvdata(dev);
	int v_addr, cmd;
	int result;

	result = sscanf(buf, "%x  %x", &v_addr, &cmd);
	DRM_DEV_DEBUG_DRIVER(dev, "reg[%x] = %x\n", cmd,
			anx7625_i2c_read(v_addr, cmd));

	return count;

}

static ssize_t anx7625_wr_reg(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)
{
	struct anx7625_data *ctx = dev_get_drvdata(dev);
	int v_addr, cmd, val;
	int result;

	result = sscanf(buf, "%x  %x  %x", &v_addr, &cmd, &val);
	DRM_DEV_DEBUG_DRIVER(dev, "c %x val %x\n", cmd, val);
	anx7625_i2c_write(v_addr, cmd, val);
	DRM_DEV_DEBUG_DRIVER(dev, "reg[%x] = %x\n", cmd,
			anx7625_i2c_read(v_addr, cmd));
	return count;
}

static ssize_t anx7625_dump_register(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)
{
	struct anx7625_data *ctx = dev_get_drvdata(dev);
	int i = 0;
	int val;
	int result;
	unsigned char  pLine[100];

	memset(pLine, 0, 100);
	/*result = sscanf(buf, "%x", &val);*/
	result = kstrtoint(buf, 16, &val);

	DRM_DEV_DEBUG_DRIVER(dev, " dump register (0x%x)......\n", val);
	DRM_DEV_DEBUG_DRIVER(dev,
		"	 0  1  2  3  4  5  6  7  8  9  A  B  C  D  E  F\n");
	for (i = 0; i < 256; i++) {
		snprintf(&(pLine[(i%0x10)*3]), 4, "%02X ",
				anx7625_i2c_read(val, i));
		if ((i & 0x0f) == 0x0f)
			DRM_DEV_DEBUG_DRIVER(dev,
					"[%02x] %s\n", i - 0x0f, pLine);
	}
	DRM_DEV_DEBUG_DRIVER(dev, "\ndown!\n");
	return count;
}


/* dump all registers */
/* Usage: dumpall */
static void dumpall(struct anx7625_data *ctx)
{
	struct device *dev = &ctx->client->dev;
	unsigned char DevAddr;
	char DevAddrString[6+2+1];  /* (6+2) characters + NULL terminator*/
	char addr_string[] = {
		0x54, 0x58, 0x70, 0x72, 0x7a, 0x7e, 0x84 };

	for (DevAddr = 0; DevAddr < sizeof(addr_string); DevAddr++) {
		snprintf(DevAddrString, 3, "%02x", addr_string[DevAddr]);
		anx7625_dump_register(dev, NULL,
			DevAddrString, sizeof(DevAddrString));
	}

	SP_CTRL_Dump_Reg(ctx);
}

ssize_t anx7625_dpcd_read(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)
{
	struct anx7625_data *ctx = dev_get_drvdata(dev);
	int addrh, addrm, addrl;
	int result;

	result = sscanf(buf, "%x %x %x", &addrh, &addrm, &addrl);
	if (result == 3) {
		unsigned char buff[2];

		sp_tx_aux_dpcdread_bytes(ctx, addrh, addrm, addrl, 1, buff);
		DRM_DEV_DEBUG_DRIVER(dev, "aux_value = 0x%02x\n",
				(uint)buff[0]);
	} else {
		DRM_DEV_DEBUG_DRIVER(dev, "input parameter error");
	}


	return count;
}

static ssize_t anx7625_dpcd_write(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)


{
	struct anx7625_data *ctx = dev_get_drvdata(dev);
	int addrh, addrm, addrl, val;
	unsigned char buff;
	int result;

	result = sscanf(buf, "%x  %x  %x  %x",
		&addrh, &addrm, &addrl, &val);
	if (result == 4) {
		buff = (unsigned char)val;
		sp_tx_aux_dpcdwrite_bytes(ctx,
			addrh, addrm, addrl, 1, &buff);
	} else {
		DRM_DEV_DEBUG_DRIVER(dev, "error input parameter.");
	}
	return count;
}

static ssize_t anx7625_dump_edid(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct anx7625_data *ctx = dev_get_drvdata(dev);
	uint k, j;
	unsigned char   blocks_num;
	unsigned char edid_blocks[256*2];
	unsigned char  pLine[50];

	blocks_num = sp_tx_edid_read(ctx, edid_blocks);

	for (k = 0, j = 0; k < (128 * ((uint)blocks_num + 1)); k++) {
		if ((k&0x0f) == 0) {
			snprintf(&pLine[j], 14, "edid:[%02hhx] %02hhx ",
				(uint)(k / 0x10), (uint)edid_blocks[k]);
			j = j + 13;
		} else {
			snprintf(&pLine[j], 4, "%02hhx ", (uint)edid_blocks[k]);
			j = j + 3;

		}
		if ((k&0x0f) == 0x0f) {
			DRM_DEV_DEBUG_DRIVER(dev, "%s\n", pLine);
			j = 0;
		}
	}

	return snprintf(buf, 5, "OK!\n");

}

static void anx7625_dpi_config(struct anx7625_data *ctx, int table_id)
{
	command_DPI_Configuration(ctx, table_id);
}

static void anx7625_dsi_config(struct anx7625_data *ctx, int table_id)
{
	command_DSI_Configuration(ctx, table_id);
}

static void anx7625_audio_config(struct anx7625_data *ctx, int table_id)
{
	command_Configure_Audio_Input(ctx, table_id);

}
static void anx7625_dsc_config(struct anx7625_data *ctx,
		int table_id, int ratio)
{
	struct device *dev = &ctx->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "dsc configure table id %d, dsi config:%d\n",
		(uint)table_id, (uint)ratio);
	if (ratio == 0)
		command_DPI_DSC_Configuration(ctx, table_id);
	else
		command_DSI_DSC_Configuration(ctx, table_id);

}

static ssize_t anx7625_debug(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)
{
	struct anx7625_data *ctx = dev_get_drvdata(dev);
	int param[4];
	int result, i;
	char CommandName[20];

	memset(param, 0, sizeof(param));
	result = sscanf(buf, "%s %d %d %d %d", CommandName,
		param, param+1, param+2, param+3);
	DRM_DEV_DEBUG_DRIVER(dev, "anx7625 cmd[%s", CommandName);
	for (i = 0; i < result - 1; i++)
		DRM_DEV_DEBUG_DRIVER(dev, " 0x%x", param[i]);
	DRM_DEV_DEBUG_DRIVER(dev, "]\n");

	if (strcmp(CommandName, "poweron") == 0) {
		DRM_DEV_DEBUG_DRIVER(dev, "MI2_power_on\n");
		anx7625_power_on(ctx);
	} else if (strcmp(CommandName, "powerdown") == 0) {
		anx7625_power_standby(ctx);
	} else if (strcmp(CommandName, "dpi") == 0) {
		command_Mute_Video(ctx, 1);
		anx7625_dpi_config(ctx, param[0]);
	} else if (strcmp(CommandName, "dsi") == 0) {
		ctx->default_dsi_config = param[0];
		command_Mute_Video(ctx, 1);
		anx7625_dsi_config(ctx, param[0]);
	} else if (strcmp(CommandName, "dsi+") == 0) {
		ulong new_val;

		new_val = param[0]*1000 + param[1];
		reconfig_current_pclk(ctx, ctx->default_dsi_config, 1, new_val);
		command_Mute_Video(ctx, 1);
		anx7625_dsi_config(ctx, ctx->default_dsi_config);
	} else if (strcmp(CommandName, "dsi-") == 0) {
		ulong new_val;

		new_val = param[0]*1000 + param[1];
		reconfig_current_pclk(ctx, ctx->default_dsi_config, 0, new_val);
		command_Mute_Video(ctx, 1);
		anx7625_dsi_config(ctx, ctx->default_dsi_config);
	} else if (strcmp(CommandName, "audio") == 0) {
		anx7625_audio_config(ctx, param[0]);
	} else if (strcmp(CommandName, "dsc") == 0) {
		/*default_dpi_config = param[0];*/
		command_Mute_Video(ctx, 1);
		anx7625_dsc_config(ctx, param[0], param[1]);
	} else if (strcmp(CommandName, "show") == 0) {
		sp_tx_show_information(ctx);
	} else if (strcmp(CommandName, "dumpall") == 0) {
		dumpall(ctx);
	} else if (strcmp(CommandName, "mute") == 0) {
		command_Mute_Video(ctx, param[0]);
	} else {
		DRM_DEV_DEBUG_DRIVER(dev, "Usage:\n");
		DRM_DEV_DEBUG_DRIVER(dev, " echo poweron > cmd          :");
		DRM_DEV_DEBUG_DRIVER(dev, "   power on\n");
		DRM_DEV_DEBUG_DRIVER(dev, " echo powerdown > cmd        :");
		DRM_DEV_DEBUG_DRIVER(dev, "   power off\n");
		DRM_DEV_DEBUG_DRIVER(dev, " echo dpi [id] > cmd         :");
		DRM_DEV_DEBUG_DRIVER(dev, "   config dpi with table[id]\n");
		DRM_DEV_DEBUG_DRIVER(dev, " echo dsi [id] > cmd         :");
		DRM_DEV_DEBUG_DRIVER(dev, "   config dsi with table id\n");
		DRM_DEV_DEBUG_DRIVER(dev, " echo audio [id] > cmd       :");
		DRM_DEV_DEBUG_DRIVER(dev, "   config audio with table id\n");
		DRM_DEV_DEBUG_DRIVER(dev, " echo dsc [id][flag] > cmd   :");
		DRM_DEV_DEBUG_DRIVER(dev, "   config dsc with [id]&[flag]\n");
		DRM_DEV_DEBUG_DRIVER(dev, " echo dpstart > cmd          :");
		DRM_DEV_DEBUG_DRIVER(dev, "   Start DP process\n");
		DRM_DEV_DEBUG_DRIVER(dev, " echo show > cmd             :");
		DRM_DEV_DEBUG_DRIVER(dev, "   Show DP result information\n");
		DRM_DEV_DEBUG_DRIVER(dev, " echo dumpall > cmd          :");
		DRM_DEV_DEBUG_DRIVER(dev, "   Dump anx7625 all register\n");
	}

	return count;
}

/* for debugging */
static struct device_attribute anx7625_device_attrs[] = {
	__ATTR(rdreg,    0200, NULL, anx7625_rd_reg),
	__ATTR(wrreg,    0200, NULL, anx7625_wr_reg),
	__ATTR(dumpreg,  0200, NULL, anx7625_dump_register),
	__ATTR(dpcdr,    0200, NULL, anx7625_dpcd_read),
	__ATTR(dpcdw,    0200, NULL, anx7625_dpcd_write),
	__ATTR(dumpedid, 0444, anx7625_dump_edid, NULL),
	__ATTR(cmd,      0200, NULL, anx7625_debug)
};


static int create_sysfs_interfaces(struct device *dev)
{
	int i;

	DRM_DEV_DEBUG_DRIVER(dev, "anx7625 create system fs interface ...\n");
	for (i = 0; i < ARRAY_SIZE(anx7625_device_attrs); i++)
		if (device_create_file(dev, &anx7625_device_attrs[i]))
			goto error;
	DRM_DEV_DEBUG_DRIVER(dev, "success\n");
	return 0;

error:
	for (; i >= 0; i--)
		device_remove_file(dev, &anx7625_device_attrs[i]);
	DRM_DEV_ERROR(dev, "%s %s: anx7625 Unable to create interface",
		LOG_TAG, __func__);
	return -EINVAL;
}

static int destroy_sysfs_interfaces(struct device *dev)
{
	int i;

	DRM_DEV_DEBUG_DRIVER(dev, "anx7625 destroy system fs interface ...\n");

	for (i = 0; i < ARRAY_SIZE(anx7625_device_attrs); i++)
		device_remove_file(dev, &anx7625_device_attrs[i]);

	return 0;
}

static inline struct anx7625_data *connector_to_anx7625(struct drm_connector *c)
{
	return container_of(c, struct anx7625_data, connector);
}

static inline struct anx7625_data *bridge_to_anx7625(struct drm_bridge *bridge)
{
	return container_of(bridge, struct anx7625_data, bridge);
}

static ssize_t anx7625_i2c_over_aux(struct anx7625_data *ctx,
			char length, char offset, char *buf)
{
	char cnt;
	unchar c;
	struct device *dev = &ctx->client->dev;

	for (cnt = 0; cnt < 3; cnt++) {
		anx7625_i2c_write(RX_P0, AP_AUX_BUFF_START, offset);
		anx7625_i2c_write(RX_P0, AP_AUX_COMMAND, 0x04);
		anx7625_write_or(RX_P0, AP_AUX_CTRL_STATUS, AP_AUX_CTRL_OP_EN);
		wait_aux_op_finish(ctx, &c);

		anx7625_i2c_write(RX_P0, AP_AUX_COMMAND, 0xf1);
		anx7625_write_or(RX_P0, AP_AUX_CTRL_STATUS, AP_AUX_CTRL_OP_EN);
		wait_aux_op_finish(ctx, &c);

		if (c == 1) {
			anx7625_write_or(TX_P2, RST_CTRL2, AUX_RST);
			anx7625_write_and(TX_P2, RST_CTRL2, ~AUX_RST);
			DRM_DEV_ERROR(dev, "edid read failed, aux reset!\n");
			cnt++;
		}

		anx7625_i2c_block_read(RX_P0,
				AP_AUX_BUFF_START, MAX_BUF_CNT, buf);

		if (cnt == 3) {
			DRM_DEV_ERROR(dev, "3 times edid read fail, reset!\n");
			return 0;
		}
		cnt++;
	}

	return c;
}

static ssize_t anx7625_dpcd_operation(struct anx7625_data *ctx, char cmd,
				unsigned int addr, size_t size, char *buf)
{
	unchar c, i, ret;
	unchar addrh, addrm, addrl;
	struct device *dev = &ctx->client->dev;

	addrh = (addr >> 16) & 0xff;
	addrm = (addr >> 8)  & 0xff;
	addrl = addr & 0xff;

	/*command and length*/
	if (cmd == 1)
		c =  ((size - 1) << 4) | 0x08;
	else
		c = ((size - 1) << 4) | 0x09;
	anx7625_i2c_write(RX_P0, AP_AUX_COMMAND, c);
	/*address*/
	write_dpcd_addr(addrh, addrm, addrl);

	if (cmd == 1) {
		/*data*/
		for (i = 0; i < size; i++) {
			c = *buf;
			buf++;
			anx7625_i2c_write(RX_P0, AP_AUX_BUFF_START + i, c);

			if (i >= 15)
				break;
		}
	}

	/*aux en*/
	anx7625_write_or(RX_P0,	AP_AUX_CTRL_STATUS, AP_AUX_CTRL_OP_EN);
	wait_aux_op_finish(ctx, &ret);
	DRM_DEV_DEBUG_DRIVER(dev, "aux read/write done\n");

	if (cmd == 0) {
		if (ret == AUX_ERR) {
			DRM_DEV_ERROR(dev, "aux read failed\n");
			return 0;
		}

		c = min(size, (size_t)MAX_BUF_CNT);
		anx7625_i2c_block_read(RX_P0, AP_AUX_BUFF_START, c, buf);
	}

	return size;

}

static ssize_t anx7625_aux_transfer(struct drm_dp_aux *aux,
				    struct drm_dp_aux_msg *msg)
{
	struct anx7625_data *ctx = container_of(aux, struct anx7625_data, aux);
	ssize_t ret;

	/* The DP AUX transmit and receive buffer has 16 bytes. */
	if (WARN_ON(msg->size > 16))
		return -E2BIG;

	if (msg->request & DP_AUX_I2C_READ)
		ret = anx7625_i2c_over_aux(ctx, (char)msg->size,
				(char)msg->address, (char *)msg->buffer);
	else if (msg->request & DP_AUX_NATIVE_WRITE)
		ret = anx7625_dpcd_operation(ctx, 1, msg->address,
				msg->size, (char *)msg->buffer);
	else if (msg->request & DP_AUX_NATIVE_READ)
		ret = anx7625_dpcd_operation(ctx, 0, msg->address,
				msg->size, (char *)msg->buffer);
	else
		ret = 0;

	return ret;
}


static int anx7625_get_sink_cnt(struct anx7625_data *ctx)
{
	u8 value;
	int err;

	err = drm_dp_dpcd_readb(&ctx->aux, DP_SINK_COUNT, &value);
	if (err < 0) {
		DRM_ERROR("Get sink count failed %d\n", err);
		return err;
	}

	if (!DP_GET_SINK_COUNT(value)) {
		DRM_ERROR("Downstream disconnected\n");
		return -EIO;
	}

	return 0;
}

static int anx7625_get_modes(struct drm_connector *connector)
{
	struct anx7625_data *ctx = connector_to_anx7625(connector);
	int err, num_modes = 0;
	struct s_edid_data *p_edid = (struct s_edid_data *)ctx->slimport_edid_p;

	if (WARN_ON(!atomic_read(&ctx->power_status)))
		return 0;

	if (ctx->slimport_edid_p)
		return drm_add_edid_modes(connector,
				(struct edid *)&p_edid->EDID_block_data);

	mutex_lock(&ctx->lock);

	err = anx7625_get_sink_cnt(ctx);
	if (err) {
		DRM_ERROR("Failed to get downstream info: %d\n", err);
		goto unlock;
	}

	ctx->slimport_edid_p = kzalloc(sizeof(struct s_edid_data), GFP_KERNEL);
	p_edid = ctx->slimport_edid_p;
	p_edid->edid_block_num = sp_tx_edid_read(ctx, p_edid->EDID_block_data);

	err = drm_connector_update_edid_property(connector,
			(struct edid *)&p_edid->EDID_block_data);

	if (err) {
		DRM_ERROR("Failed to update EDID property: %d\n", err);
		goto unlock;
	}

	num_modes = drm_add_edid_modes(connector,
			(struct edid *)&p_edid->EDID_block_data);

unlock:
	mutex_unlock(&ctx->lock);

	return num_modes;
}


static struct drm_connector_helper_funcs anx7625_connector_helper_funcs = {
	.get_modes = anx7625_get_modes,
};

static enum drm_connector_status anx7625_detect(struct drm_connector *connector,
						bool force)
{
	struct anx7625_data *ctx = connector_to_anx7625(connector);

	if (!(ctx->hpd_status))
		return connector_status_disconnected;

	return connector_status_connected;
}

static const struct drm_connector_funcs anx7625_connector_funcs = {
	.fill_modes = drm_helper_probe_single_connector_modes,
	.detect = anx7625_detect,
	.destroy = drm_connector_cleanup,
	.reset = drm_atomic_helper_connector_reset,
	.atomic_duplicate_state = drm_atomic_helper_connector_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_connector_destroy_state,
};


static int anx7625_bridge_attach(struct drm_bridge *bridge)
{
	struct anx7625_data *ctx = bridge_to_anx7625(bridge);
	int err;

	if (!bridge->encoder) {
		DRM_ERROR("Parent encoder object not found");
		return -ENODEV;
	}

	/* Register aux channel */
	ctx->aux.name = "DP-AUX";
	ctx->aux.dev = &ctx->client->dev;
	ctx->aux.transfer = anx7625_aux_transfer;

	err = drm_dp_aux_register(&ctx->aux);
	if (err < 0) {
		DRM_ERROR("Failed to register aux channel: %d\n", err);
		return err;
	}

	err = drm_connector_init(bridge->dev, &ctx->connector,
				 &anx7625_connector_funcs,
				 DRM_MODE_CONNECTOR_DisplayPort);
	if (err) {
		DRM_ERROR("Failed to initialize connector: %d\n", err);
		drm_dp_aux_unregister(&ctx->aux);
		return err;
	}

	drm_connector_helper_add(&ctx->connector,
				 &anx7625_connector_helper_funcs);

	err = drm_connector_register(&ctx->connector);
	if (err) {
		DRM_ERROR("Failed to register connector: %d\n", err);
		drm_dp_aux_unregister(&ctx->aux);
		return err;
	}

	ctx->connector.polled = DRM_CONNECTOR_POLL_HPD;

	err = drm_connector_attach_encoder(&ctx->connector,
					   bridge->encoder);
	if (err) {
		DRM_ERROR("Failed to link up connector to encoder: %d\n", err);
		drm_connector_unregister(&ctx->connector);
		drm_dp_aux_unregister(&ctx->aux);
		return err;
	}

	return 0;

}

static enum drm_mode_status
anx7625_bridge_mode_valid(struct drm_bridge *bridge,
		 const struct drm_display_mode *mode)
{
	if (mode->flags & DRM_MODE_FLAG_INTERLACE)
		return MODE_NO_INTERLACE;

	/* Max 1200p at 5.4 Ghz, one lane, pixel clock 300M */
	if (mode->clock > 300000)
		return MODE_CLOCK_HIGH;

	return MODE_OK;
}

static void anx7625_bridge_mode_set(struct drm_bridge *bridge,
		   struct drm_display_mode *mode,
		   struct drm_display_mode *adjusted_mode)
{
	struct anx7625_data *ctx = bridge_to_anx7625(bridge);

	if (WARN_ON(!atomic_read(&ctx->power_status)))
		return;

	mutex_lock(&ctx->lock);

	ctx->vtotal = adjusted_mode->crtc_vtotal;
	ctx->htotal = adjusted_mode->crtc_htotal;
	ctx->clock  = adjusted_mode->crtc_clock;

	mutex_unlock(&ctx->lock);

}

static void anx7625_bridge_enable(struct drm_bridge *bridge)
{
	struct anx7625_data *ctx = bridge_to_anx7625(bridge);

	if (WARN_ON(!atomic_read(&ctx->power_status)))
		return;

	mutex_lock(&ctx->lock);

	anx7625_dp_start(ctx);

	mutex_unlock(&ctx->lock);
}

static void anx7625_bridge_disable(struct drm_bridge *bridge)
{
	struct anx7625_data *ctx = bridge_to_anx7625(bridge);

	if (WARN_ON(!atomic_read(&ctx->power_status)))
		return;

	mutex_lock(&ctx->lock);

	anx7625_dp_stop(ctx);

	mutex_unlock(&ctx->lock);
}

static const struct drm_bridge_funcs anx7625_bridge_funcs = {
	.attach = anx7625_bridge_attach,
	.disable = anx7625_bridge_disable,
	.mode_valid = anx7625_bridge_mode_valid,
	.mode_set = anx7625_bridge_mode_set,
	.enable = anx7625_bridge_enable,
};

static int anx7625_i2c_probe(struct i2c_client *client,
			const struct i2c_device_id *id)
{

	struct anx7625_data *platform;
	struct anx7625_platform_data *pdata;
	int ret = 0;
	struct device *dev = &client->dev;

	if (!i2c_check_functionality(client->adapter,
				I2C_FUNC_SMBUS_I2C_BLOCK)) {
		DRM_DEV_ERROR(dev, "%s:anx7625's i2c bus doesn't support\n",
				__func__);
		ret = -ENODEV;
		goto exit;
	}

	platform = kzalloc(sizeof(struct anx7625_data), GFP_KERNEL);
	if (!platform) {
		DRM_DEV_ERROR(dev, "%s: failed to allocate driver data\n",
				__func__);
		ret = -ENOMEM;
		goto exit;
	}

	pdata = &platform->pdata;

	//client->dev.platform_data = pdata;
	/* device tree parsing function call */
	ret = anx7625_parse_dt(&client->dev, pdata);
	if (ret != 0)	/* if occurs error */
		goto err0;

	/* to access global platform data */
	platform->client = client;
	platform->last_addr = 0xFF;
	i2c_set_clientdata(client, platform);
	client->addr = (OCM_SLAVE_I2C_ADDR1 >> 1);

	/* get extcon device from DTS */
	platform->extcon = extcon_get_edev_by_phandle(&client->dev, 0);
	if (PTR_ERR(platform->extcon) == -EPROBE_DEFER)
		goto err0;
	if (IS_ERR(platform->extcon)) {
		DRM_DEV_ERROR(&client->dev, "can not get extcon device!");
		goto err0;
	}

	ret = anx7625_extcon_notifier_init(platform);
	if (ret < 0)
		goto err0;

	atomic_set(&platform->power_status, 0);

	mutex_init(&platform->lock);

	ret = anx7625_init_gpio(platform);
	if (ret) {
		DRM_DEV_ERROR(dev, "%s: failed to initialize gpio\n", __func__);
		goto err0;
	}

	INIT_WORK(&platform->work, anx7625_work_func);

	platform->workqueue = create_workqueue("anx7625_work");
	if (platform->workqueue == NULL) {
		DRM_DEV_ERROR(dev, "%s: failed to create work queue\n",
				__func__);
		ret = -ENOMEM;
		goto err1;
	}

	if (platform->pdata.gpio_intr_hpd) {
		platform->pdata.hpd_irq =
			gpio_to_irq(platform->pdata.gpio_intr_hpd);
		if (platform->pdata.hpd_irq < 0) {
			DRM_DEV_ERROR(dev, "%s : failed to get gpio irq\n",
					__func__);
			goto err1;
		}

		ret = request_threaded_irq(platform->pdata.hpd_irq,
				NULL, anx7625_intr_hpd_isr,
				IRQF_TRIGGER_FALLING | IRQF_TRIGGER_RISING
				| IRQF_ONESHOT, "anx7625-hpd", platform);
		if (ret < 0) {
			DRM_DEV_ERROR(dev, "%s : failed to request irq\n",
					__func__);
			goto err2;
		}

		ret = irq_set_irq_wake(platform->pdata.hpd_irq, 1);
		if (ret < 0) {
			DRM_DEV_ERROR(dev, "%s : Request irq for hpd",
					__func__);
			DRM_DEV_ERROR(dev, "interrupt wake set fail\n");
			goto err2;
		}

		ret = enable_irq_wake(platform->pdata.hpd_irq);
		if (ret < 0) {
			DRM_DEV_ERROR(dev, "%s : Enable irq for HPD", __func__);
			DRM_DEV_ERROR(dev, "interrupt wake enable fail\n");
			goto err2;
		}
	}

	ret = create_sysfs_interfaces(&client->dev);
	if (ret < 0) {
		DRM_DEV_ERROR(dev, "%s : sysfs register failed", __func__);
		goto err2;
	}

	/*add work function*/
	queue_work(platform->workqueue, &platform->work);

	anx7625_power_on_init(platform);
	atomic_set(&platform->power_status, 1);

	platform->bridge.funcs = &anx7625_bridge_funcs;
	drm_bridge_add(&platform->bridge);

	DRM_DEV_DEBUG_DRIVER(dev, "%s successfully %s end\n",
			__func__, LOG_TAG);
	goto exit;

err2:
	if (platform->pdata.gpio_intr_hpd)
		free_irq(platform->pdata.hpd_irq, platform);
err1:
	anx7625_free_gpio(platform);
	destroy_workqueue(platform->workqueue);
err0:
	kfree(platform);
exit:
	return ret;
}

static int anx7625_i2c_remove(struct i2c_client *client)
{
	struct anx7625_data *platform = i2c_get_clientdata(client);

	destroy_sysfs_interfaces(&client->dev);

	if (platform->pdata.gpio_intr_hpd)
		free_irq(platform->pdata.hpd_irq, platform);

	destroy_workqueue(platform->workqueue);
	devm_extcon_unregister_notifier(&platform->client->dev,
		platform->extcon,
		EXTCON_DISP_DP,
		&platform->event_nb);
	flush_work(&platform->extcon_wq);
	drm_connector_unregister(&platform->connector);
	drm_dp_aux_unregister(&platform->aux);


	anx7625_free_gpio(platform);

	kfree(platform);
	return 0;
}

static const struct i2c_device_id anx7625_id[] = {
	{"anx7625", 0},
	{}
};

MODULE_DEVICE_TABLE(i2c, anx7625_id);

#ifdef CONFIG_OF
static const struct of_device_id anx_match_table[] = {
	{.compatible = "analogix,anx7625", },
	{},
};
#endif

static struct i2c_driver anx7625_driver = {
	.driver = {
		.name = "anx7625",
		.owner = THIS_MODULE,
#ifdef CONFIG_OF
		.of_match_table = anx_match_table,
#endif
	},
	.probe = anx7625_i2c_probe,
	.remove = anx7625_i2c_remove,

	.id_table = anx7625_id,
};

module_i2c_driver(anx7625_driver);

MODULE_DESCRIPTION("MIPI2DP anx7625 driver");
MODULE_AUTHOR("Xin Ji <xji@analogixsemi.com>");
MODULE_LICENSE("GPL v2");
MODULE_VERSION(ANX7625_DRV_VERSION);
