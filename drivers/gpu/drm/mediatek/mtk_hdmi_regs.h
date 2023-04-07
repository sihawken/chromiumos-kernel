/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2014 MediaTek Inc.
 * Author: Jie Qiu <jie.qiu@mediatek.com>
 */
#ifndef _MTK_HDMI_REGS_H
#define _MTK_HDMI_REGS_H

#define GRL_INT_MASK		0x18
#define GRL_IFM_PORT		0x188
#define GRL_CH_SWAP		0x198
#define LR_SWAP				BIT(0)
#define LFE_CC_SWAP			BIT(1)
#define LSRS_SWAP			BIT(2)
#define RLS_RRS_SWAP			BIT(3)
#define LR_STATUS_SWAP			BIT(4)
#define GRL_I2S_C_STA0		0x140
#define GRL_I2S_C_STA1		0x144
#define GRL_I2S_C_STA2		0x148
#define GRL_I2S_C_STA3		0x14C
#define GRL_I2S_C_STA4		0x150
#define GRL_I2S_UV		0x154
#define I2S_UV_V			BIT(0)
#define I2S_UV_U			BIT(1)
#define I2S_UV_CH_EN_MASK		0x3c
#define I2S_UV_CH_EN(x)			BIT((x) + 2)
#define I2S_UV_TMDS_DEBUG		BIT(6)
#define I2S_UV_NORMAL_INFO_INV		BIT(7)
#define GRL_ACP_ISRC_CTRL	0x158
#define VS_EN				BIT(0)
#define ACP_EN				BIT(1)
#define ISRC1_EN			BIT(2)
#define ISRC2_EN			BIT(3)
#define GAMUT_EN			BIT(4)
#define GRL_CTS_CTRL		0x160
#define CTS_CTRL_SOFT			BIT(0)
#define GRL_INT			0x14
#define INT_MDI				BIT(0)
#define INT_HDCP			BIT(1)
#define INT_FIFO_O			BIT(2)
#define INT_FIFO_U			BIT(3)
#define INT_IFM_ERR			BIT(4)
#define INT_INF_DONE			BIT(5)
#define INT_NCTS_DONE			BIT(6)
#define INT_CTRL_PKT_DONE		BIT(7)
#define GRL_INT_MASK		0x18
#define GRL_CTRL		0x1C
#define CTRL_GEN_EN			BIT(2)
#define CTRL_SPD_EN			BIT(3)
#define CTRL_MPEG_EN			BIT(4)
#define CTRL_AUDIO_EN			BIT(5)
#define CTRL_AVI_EN			BIT(6)
#define CTRL_AVMUTE			BIT(7)
#define	GRL_STATUS		0x20
#define STATUS_HTPLG			BIT(0)
#define STATUS_PORD			BIT(1)
#define GRL_DIVN		0x170
#define NCTS_WRI_ANYTIME		BIT(6)
#define GRL_AUDIO_CFG		0x17C
#define AUDIO_ZERO			BIT(0)
#define HIGH_BIT_RATE			BIT(1)
#define SACD_DST			BIT(2)
#define DST_NORMAL_DOUBLE		BIT(3)
#define DSD_INV				BIT(4)
#define LR_INV				BIT(5)
#define LR_MIX				BIT(6)
#define DSD_SEL				BIT(7)
#define GRL_NCTS		0x184
#define GRL_CH_SW0		0x18C
#define GRL_CH_SW1		0x190
#define GRL_CH_SW2		0x194
#define CH_SWITCH(from, to)		((from) << ((to) * 3))
#define GRL_INFOFRM_VER		0x19C
#define GRL_INFOFRM_TYPE	0x1A0
#define GRL_INFOFRM_LNG		0x1A4
#define GRL_MIX_CTRL		0x1B4
#define MIX_CTRL_SRC_EN			BIT(0)
#define BYPASS_VOLUME			BIT(1)
#define MIX_CTRL_FLAT			BIT(7)
#define GRL_AOUT_CFG		0x1C4
#define AOUT_BNUM_SEL_MASK		0x03
#define AOUT_24BIT			0x00
#define AOUT_20BIT			0x02
#define AOUT_16BIT			0x03
#define AOUT_FIFO_ADAP_CTRL		BIT(6)
#define AOUT_BURST_PREAMBLE_EN		BIT(7)
#define HIGH_BIT_RATE_PACKET_ALIGN	(AOUT_BURST_PREAMBLE_EN | \
					 AOUT_FIFO_ADAP_CTRL)
#define GRL_SHIFT_L1		0x1C0
#define GRL_SHIFT_R2		0x1B0
#define AUDIO_PACKET_OFF		BIT(6)
#define GRL_CFG0		0x24
#define CFG0_I2S_MODE_MASK		0x3
#define CFG0_I2S_MODE_RTJ		0x1
#define CFG0_I2S_MODE_LTJ		0x0
#define CFG0_I2S_MODE_I2S		0x2
#define CFG0_W_LENGTH_MASK		0x30
#define CFG0_W_LENGTH_24BIT		0x00
#define CFG0_W_LENGTH_16BIT		0x10
#define GRL_CFG1		0x28
#define CFG1_EDG_SEL			BIT(0)
#define CFG1_SPDIF			BIT(1)
#define CFG1_DVI			BIT(2)
#define CFG1_HDCP_DEBUG			BIT(3)
#define GRL_CFG2		0x2c
#define CFG2_MHL_DE_SEL			BIT(3)
#define CFG2_MHL_FAKE_DE_SEL		BIT(4)
#define CFG2_MHL_DATA_REMAP		BIT(5)
#define CFG2_NOTICE_EN			BIT(6)
#define CFG2_ACLK_INV			BIT(7)
#define GRL_CFG3		0x30
#define CFG3_AES_KEY_INDEX_MASK		0x3f
#define CFG3_CONTROL_PACKET_DELAY	BIT(6)
#define CFG3_KSV_LOAD_START		BIT(7)
#define GRL_CFG4		0x34
#define CFG4_AES_KEY_LOAD		BIT(4)
#define CFG4_AV_UNMUTE_EN		BIT(5)
#define CFG4_AV_UNMUTE_SET		BIT(6)
#define CFG4_MHL_MODE			BIT(7)
#define GRL_CFG5		0x38
#define CFG5_CD_RATIO_MASK	0x8F
#define CFG5_FS128			(0x1 << 4)
#define CFG5_FS256			(0x2 << 4)
#define CFG5_FS384			(0x3 << 4)
#define CFG5_FS512			(0x4 << 4)
#define CFG5_FS768			(0x6 << 4)
#define DUMMY_304		0x304
#define CHMO_SEL			(0x3 << 2)
#define CHM1_SEL			(0x3 << 4)
#define CHM2_SEL			(0x3 << 6)
#define AUDIO_I2S_NCTS_SEL		BIT(1)
#define AUDIO_I2S_NCTS_SEL_64		(1 << 1)
#define AUDIO_I2S_NCTS_SEL_128		(0 << 1)
#define NEW_GCP_CTRL			BIT(0)
#define NEW_GCP_CTRL_MERGE		BIT(0)
#define GRL_L_STATUS_0		0x200
#define GRL_L_STATUS_1		0x204
#define GRL_L_STATUS_2		0x208
#define GRL_L_STATUS_3		0x20c
#define GRL_L_STATUS_4		0x210
#define GRL_L_STATUS_5		0x214
#define GRL_L_STATUS_6		0x218
#define GRL_L_STATUS_7		0x21c
#define GRL_L_STATUS_8		0x220
#define GRL_L_STATUS_9		0x224
#define GRL_L_STATUS_10		0x228
#define GRL_L_STATUS_11		0x22c
#define GRL_L_STATUS_12		0x230
#define GRL_L_STATUS_13		0x234
#define GRL_L_STATUS_14		0x238
#define GRL_L_STATUS_15		0x23c
#define GRL_L_STATUS_16		0x240
#define GRL_L_STATUS_17		0x244
#define GRL_L_STATUS_18		0x248
#define GRL_L_STATUS_19		0x24c
#define GRL_L_STATUS_20		0x250
#define GRL_L_STATUS_21		0x254
#define GRL_L_STATUS_22		0x258
#define GRL_L_STATUS_23		0x25c
#define GRL_R_STATUS_0		0x260
#define GRL_R_STATUS_1		0x264
#define GRL_R_STATUS_2		0x268
#define GRL_R_STATUS_3		0x26c
#define GRL_R_STATUS_4		0x270
#define GRL_R_STATUS_5		0x274
#define GRL_R_STATUS_6		0x278
#define GRL_R_STATUS_7		0x27c
#define GRL_R_STATUS_8		0x280
#define GRL_R_STATUS_9		0x284
#define GRL_R_STATUS_10		0x288
#define GRL_R_STATUS_11		0x28c
#define GRL_R_STATUS_12		0x290
#define GRL_R_STATUS_13		0x294
#define GRL_R_STATUS_14		0x298
#define GRL_R_STATUS_15		0x29c
#define GRL_R_STATUS_16		0x2a0
#define GRL_R_STATUS_17		0x2a4
#define GRL_R_STATUS_18		0x2a8
#define GRL_R_STATUS_19		0x2ac
#define GRL_R_STATUS_20		0x2b0
#define GRL_R_STATUS_21		0x2b4
#define GRL_R_STATUS_22		0x2b8
#define GRL_R_STATUS_23		0x2bc
#define GRL_ABIST_CTRL0		0x2D4
#define GRL_ABIST_CTRL1		0x2D8
#define ABIST_EN			BIT(7)
#define ABIST_DATA_FMT			(0x7 << 0)
#define VIDEO_CFG_0		0x380
#define VIDEO_CFG_1		0x384
#define VIDEO_CFG_2		0x388
#define VIDEO_CFG_3		0x38c
#define VIDEO_CFG_4		0x390
#define VIDEO_SOURCE_SEL		BIT(7)
#define NORMAL_PATH			(1 << 7)
#define GEN_RGB				(0 << 7)

#define HDMI_SYS_CFG1C		0x000
#define HDMI_ON				BIT(0)
#define HDMI_RST			BIT(1)
#define ANLG_ON				BIT(2)
#define CFG10_DVI			BIT(3)
#define HDMI_TST			BIT(3)
#define SYS_KEYMASK1			(0xff << 8)
#define SYS_KEYMASK2			(0xff << 16)
#define AUD_OUTSYNC_EN			BIT(24)
#define AUD_OUTSYNC_PRE_EN		BIT(25)
#define I2CM_ON				BIT(26)
#define E2PROM_TYPE_8BIT		BIT(27)
#define MCM_E2PROM_ON			BIT(28)
#define EXT_E2PROM_ON			BIT(29)
#define HTPLG_PIN_SEL_OFF		BIT(30)
#define AES_EFUSE_ENABLE		BIT(31)
#define HDMI_SYS_CFG20		0x004
#define DEEP_COLOR_MODE_MASK		(3 << 1)
#define COLOR_8BIT_MODE			(0 << 1)
#define COLOR_10BIT_MODE		(1 << 1)
#define COLOR_12BIT_MODE		(2 << 1)
#define COLOR_16BIT_MODE		(3 << 1)
#define DEEP_COLOR_EN			BIT(0)
#define HDMI_AUDIO_TEST_SEL		BIT(8)
#define HDMI2P0_EN			BIT(11)
#define HDMI_OUT_FIFO_EN		BIT(16)
#define HDMI_OUT_FIFO_CLK_INV		BIT(17)
#define MHL_MODE_ON			BIT(28)
#define MHL_PP_MODE			BIT(29)
#define MHL_SYNC_AUTO_EN		BIT(30)
#define HDMI_PCLK_FREE_RUN		BIT(31)
//#define TOP_CFG00 0x000
//#define TOP_CFG01 0x004
//#define TOP_INT_MASK00 0x1B0
//#define TOP_INT_MASK01 0x1B4
//#define TOP_INT_STA00 0x1A8
//#define TOP_INT_CLR00 0x1B8
//#define TOP_INT_CLR01 0x1BC

#define SPD_DIS 0
#define SPD_DIS_WR 0
#define SPD_EN BIT(1)
#define SPD_EN_WR BIT(17)
#define SPD_RPT_DIS 0
#define SPD_RPT_EN BIT(1)

#define TOP_AIF_HEADER 0x040
#define TOP_AIF_PKT00 0x044
#define TOP_AIF_PKT01 0x048
#define TOP_AIF_PKT02 0x04C
#define TOP_AIF_PKT03 0x050
#define TOP_AUD_MAP 0x00C
#define TOP_AVI_HEADER 0x024
#define TOP_AVI_PKT00 0x028
#define TOP_AVI_PKT01 0x02C
#define TOP_AVI_PKT02 0x030
#define TOP_AVI_PKT03 0x034
#define TOP_AVI_PKT04 0x038
#define TOP_AVI_PKT05 0x03C
#define TOP_CFG00 0x000
#define TOP_CFG01 0x004
#define TOP_INFO_EN 0x01C
#define TOP_INFO_EN_EXPAND 0x368
#define TOP_INFO_RPT 0x020
#define TOP_INT_CLR00 0x1B8
#define TOP_INT_CLR01 0x1BC
#define TOP_INT_MASK00 0x1B0
#define TOP_INT_MASK01 0x1B4
#define TOP_INT_STA00 0x1A8
#define TOP_MISC_CTLR 0x1A4
#define TOP_SPDIF_HEADER 0x054
#define TOP_SPDIF_PKT00 0x058
#define TOP_SPDIF_PKT01 0x05C
#define TOP_SPDIF_PKT02 0x060
#define TOP_SPDIF_PKT03 0x064
#define TOP_SPDIF_PKT04 0x068
#define TOP_SPDIF_PKT05 0x06C
#define TOP_SPDIF_PKT06 0x070
#define TOP_SPDIF_PKT07 0x074
#define TOP_VMUTE_CFG1 0x1C8

#define AVI_DIS (0)
#define AVI_DIS_WR (0)
#define AVI_EN (0x1)
#define AVI_EN_WR BIT(16)
#define AVI_HEADER GENMASK(23, 0)
#define AVI_PKT00 GENMASK(31, 0)
#define AVI_PKT01 GENMASK(23, 0)
#define AVI_PKT02 GENMASK(31, 0)
#define AVI_PKT03 GENMASK(23, 0)
#define AVI_PKT04 GENMASK(31, 0)
#define AVI_PKT05 GENMASK(23, 0)
#define AVI_RPT_DIS (0x0)
#define AVI_RPT_EN (0x1)

#define HDCP_TOP_CTRL 0xC00
#define NULL_PKT_VSYNC_HIGH_EN BIT(3)
#define NULL_PKT_EN BIT(2)

#define DEEPCOLOR_MODE_10BIT BIT(8)
#define DEEPCOLOR_MODE_12BIT GENMASK(9, 8)
#define DEEPCOLOR_MODE_16BIT GENMASK(10, 8)
#define DEEPCOLOR_MODE_8BIT (0)
#define DEEPCOLOR_MODE_MASKBIT GENMASK(10, 8)
#define DEEPCOLOR_PAT_EN BIT(12)
#define DEEP_COLOR_ADD BIT(4)

#define HDMI_MODE_DVI (0)
#define HDMI_MODE_HDMI BIT(3)

#define SCR_OFF 0
#define SCR_ON BIT(4)
#define SPDIF_EN BIT(13)
#define SPDIF_EN_SHIFT 13

#define HDMI2_OFF (0)
#define HDMI2_ON BIT(2)

#define HDMI_YUV420_MODE BIT(10)
#define HDMI_YUV420_MODE_SHIFT (10)

#define VID_DOWNSAMPLE_CONFIG 0x8F0
#define VID_OUT_FORMAT 0x8FC

#define C422_C420_CONFIG_BYPASS BIT(5)
#define C422_C420_CONFIG_ENABLE BIT(4)
#define C422_C420_CONFIG_OUT_CB_OR_CR BIT(6)
#define C444_C422_CONFIG_ENABLE (0x1)

#define OUTPUT_FORMAT_DEMUX_420_ENABLE BIT(10)

#define AIP_TXCTRL 0x424
#define AIP_CTRL BIT(10)
#define AIP_SPDIF_CTRL 0x40C
#define AIP_I2S_CTRL 0x410

#define AUD_DIS (0x0)
#define AUD_DIS_WR (0x0)
#define AUD_EN BIT(2)
#define AUD_EN_WR BIT(18)
#define AUD_ERR_THRESH GENMASK(29, 24)
#define AUD_ERR_THRESH_SHIFT 24
#define AUD_IN_EN BIT(8)
#define AUD_IN_EN_SHIFT 8
#define AUD_MUTE_DIS (0x0)
#define AUD_MUTE_FIFO_EN BIT(5)
#define AUD_PACKET_DROP BIT(6)
#define AUD_RPT_DIS (0x0)
#define AUD_RPT_EN BIT(2)
#define AUD_SEL_OWRT BIT(9)

#define I2S2DSD_EN BIT(30)
#define I2S_EN_SHIFT 16
#define I2S_EN GENMASK(19, 16)
#define I2S_1ST_BIT_NOSHIFT BIT(8)

#define AUD_MUTE_DIS (0x0)
#define AUD_MUTE_FIFO_EN BIT(5)
#define AUD_PACKET_DROP BIT(6)
#define AUD_SEL_OWRT BIT(9)

#define AIP_N_VAL 0x404
#define AIP_CTS_SVAL 0x408

#define REG_VMUTE_EN BIT(16)

#define HDMITX_SW_RSTB_SHIFT (31)
#define HDMITX_SW_RSTB BIT(31)

#define HDCP2X_RX_REAUTH_REQ_DDCM_INT_MASK (0)
#define HDCP2X_RX_REAUTH_REQ_DDCM_INT_UNMASK BIT(25)

#define HDCP2X_CTRL_0 0xC20
#define HDCP2X_HPD_OVR BIT(10)
#define HDCP2X_HPD_SW BIT(11)

#define HBRA_ON BIT(14)

#define DSD_EN BIT(15)
#define DSD_MUTE_DATA BIT(7)

#define CP_CLR_MUTE_EN BIT(1)
#define CP_SET_MUTE_EN (1)
#define CP_RPT_EN BIT(5)
#define CP_EN BIT(5)
#define CP_EN_WR BIT(21)
#define CP_SET_MUTE_DIS (0)
#define CTS_CAL_N4 BIT(23)

#define RST4AUDIO BIT(0)
#define RST4AUDIO_ACR BIT(2)
#define RST4AUDIO_FIFO BIT(1)

#define NO_MCLK_CTSGEN_SEL BIT(3)
#define CTS_REQ_EN BIT(1)
#define CTS_SW_SEL (1)
#define MCLK_EN BIT(2)
#define TPI_AUDIO_LOOKUP_EN BIT(2)

#define C_SD0 (0x0)
#define C_SD1 BIT(4)
#define C_SD2 BIT(9)
#define C_SD3 GENMASK(14, 12)
#define C_SD4 BIT(19)
#define C_SD5 (0x5 << 20)
#define C_SD6 GENMASK(26, 25)
#define C_SD7 GENMASK(30, 28)

#define SCK_EDGE_RISE BIT(14)

#define CBIT_ORDER_SAME BIT(13)

#define HBR_FROM_SPDIF BIT(20)
#define SPDIF_INTERNAL_MODULE BIT(24)
#define DATA_DIR_LSB BIT(9)
#define DATA_DIR_MSB (0)

#define LAYOUT0 0
#define LAYOUT1 BIT(4)

#define FIFO0_MAP GENMASK(1, 0)
#define FIFO1_MAP GENMASK(3, 2)
#define FIFO2_MAP GENMASK(5, 4)
#define FIFO3_MAP GENMASK(7, 6)

#define FS_OVERRIDE_WRITE BIT(1)
#define FS_UNOVERRIDE (0)

#define WR_1UI_LOCK BIT(0)
#define WR_1UI_UNLOCK 0
#define WR_2UI_LOCK BIT(2)
#define WR_2UI_UNLOCK 0
#define WS_HIGH BIT(11)

#define JUSTIFY_RIGHT BIT(10)

#define MAP_SD0 0x0
#define MAP_SD1 0x1
#define MAP_SD2 0x2
#define MAP_SD3 0x3

#define MAX_1UI_WRITE GENMASK(15, 8)
#define MAX_1UI_WRITE_SHIFT 8
#define MAX_2UI_WRITE GENMASK(23, 16)
#define MAX_2UI_WRITE_SHIFT 16

#define VBIT_COM BIT(12)

#define VBIT_PCM 0
#define MTK_SIP_SET_AUTHORIZED_SECURE_REG 0x82000001
#define AIP_TPI_CTRL 0x428
#define TPI_AUDIO_LOOKUP_DIS 0
#define AIP_I2S_CHST0 0x414
#define AIP_I2S_CHST1 0x418

#define ABIST_ENABLE (1 << 31)
#define ABIST_VIDEO_FORMAT_MASKBIT (0x3F << 16)
#define ABIST_VIDEO_FORMAT_720x480P (0x2 << 16)
#define ABIST_VIDEO_FORMAT_720P50 (0xC << 16)
#define ABIST_VIDEO_FORMAT_1080P60 (0xA << 16)
#define ABIST_VIDEO_FORMAT_3840x2160P30 (0x19 << 16)
#endif
