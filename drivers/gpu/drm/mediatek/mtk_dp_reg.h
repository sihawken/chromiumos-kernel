/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 * Copyright (c) 2021 BayLibre
 */
#ifndef _MTK_DP_REG_H_
#define _MTK_DP_REG_H_

#define MTK_DP_SIP_CONTROL_AARCH32 0x82000523
#define MTK_DP_SIP_ATF_VIDEO_UNMUTE 0x20
#define MTK_DP_SIP_ATF_EDP_VIDEO_UNMUTE 0x21

#define DP_PHY_GLB_BIAS_GEN_00 0x0000
#define RG_XTP_GLB_BIAS_INTR_CTRL (0x1f << 16)

#define DP_PHY_GLB_DPAUX_TX 0x0008
#define RG_CKM_PT0_CKTX_IMPSEL (0xf << 20)

#define DP_PHY_LANE_TX_0 0x104
#define RG_XTP_LN0_TX_IMPSEL_PMOS (0xf << 12)
#define RG_XTP_LN0_TX_IMPSEL_NMOS (0xf << 16)

#define DP_PHY_LANE_TX_1 0x204
#define RG_XTP_LN1_TX_IMPSEL_PMOS (0xf << 12)
#define RG_XTP_LN1_TX_IMPSEL_NMOS (0xf << 16)

#define DP_PHY_LANE_TX_2 0x304
#define RG_XTP_LN2_TX_IMPSEL_PMOS (0xf << 12)
#define RG_XTP_LN2_TX_IMPSEL_NMOS (0xf << 16)

#define DP_PHY_LANE_TX_3 0x404
#define RG_XTP_LN3_TX_IMPSEL_PMOS (0xf << 12)
#define RG_XTP_LN3_TX_IMPSEL_NMOS (0xf << 16)

#define TOP_OFFSET 0x2000
#define ENC0_OFFSET 0x3000
#define ENC1_OFFSET 0x3200
#define TRANS_OFFSET 0x3400
#define AUX_OFFSET 0x3600
#define SEC_OFFSET 0x4000

#define MTK_DP_HPD_DISCONNECT BIT(1)
#define MTK_DP_HPD_CONNECT BIT(2)
#define MTK_DP_HPD_INTERRUPT BIT(3)

#define MTK_DP_0034 0x034
#define DA_XTP_GLB_CKDET_EN_FORCE_VAL BIT(15)
#define DA_XTP_GLB_CKDET_EN_FORCE_EN BIT(14)
#define DA_CKM_INTCKTX_EN_FORCE_VAL BIT(13)
#define DA_CKM_INTCKTX_EN_FORCE_EN BIT(12)
#define DA_CKM_CKTX0_EN_FORCE_VAL BIT(11)
#define DA_CKM_CKTX0_EN_FORCE_EN BIT(10)
#define DA_CKM_XTAL_CK_FORCE_VAL BIT(9)
#define DA_CKM_XTAL_CK_FORCE_EN BIT(8)
#define DA_CKM_BIAS_LPF_EN_FORCE_VAL BIT(7)
#define DA_CKM_BIAS_LPF_EN_FORCE_EN BIT(6)
#define DA_CKM_BIAS_EN_FORCE_VAL BIT(5)
#define DA_CKM_BIAS_EN_FORCE_EN BIT(4)
#define DA_XTP_GLB_AVD10_ON_FORCE_VAL BIT(3)
#define DA_XTP_GLB_AVD10_ON_FORCE BIT(2)
#define DA_XTP_GLB_LDO_EN_FORCE_VAL BIT(1)
#define DA_XTP_GLB_LDO_EN_FORCE_EN BIT(0)

#define MTK_DP_1040 0x1040
#define RG_DPAUX_RX_VALID_DEGLITCH_EN BIT(2)
#define RG_XTP_GLB_CKDET_EN BIT(1)
#define RG_DPAUX_RX_EN BIT(0)

#define MTK_DP_ENC0_P0_3000 (ENC0_OFFSET + 0x000)
#define LANE_NUM_DP_ENC0_P0_MASK 0x3
#define VIDEO_MUTE_SW_DP_ENC0_P0_MASK 0x4
#define VIDEO_MUTE_SW_DP_ENC0_P0_SHIFT 2
#define VIDEO_MUTE_SEL_DP_ENC0_P0_MASK 0x8
#define VIDEO_MUTE_SEL_DP_ENC0_P0_SHIFT 3
#define ENHANCED_FRAME_EN_DP_ENC0_P0_MASK 0x10
#define ENHANCED_FRAME_EN_DP_ENC0_P0_SHIFT 4

#define MTK_DP_ENC0_P0_3004 (ENC0_OFFSET + 0x004)
#define VIDEO_M_CODE_SEL_DP_ENC0_P0_MASK 0x100
#define VIDEO_M_CODE_SEL_DP_ENC0_P0_SHIFT 8
#define DP_TX_ENCODER_4P_RESET_SW_DP_ENC0_P0_MASK 0x200
#define DP_TX_ENCODER_4P_RESET_SW_DP_ENC0_P0_SHIFT 9

#define MTK_DP_ENC0_P0_3008 (ENC0_OFFSET + 0x008)
#define VIDEO_M_CODE_SW_0_DP_ENC0_P0_MASK 0xffff

#define MTK_DP_ENC0_P0_300C (ENC0_OFFSET + 0x00C)
#define VIDEO_M_CODE_SW_1_DP_ENC0_P0_MASK 0xff

#define MTK_DP_ENC0_P0_3010 (ENC0_OFFSET + 0x010)
#define HTOTAL_SW_DP_ENC0_P0_MASK 0xffff

#define MTK_DP_ENC0_P0_3014 (ENC0_OFFSET + 0x014)
#define VTOTAL_SW_DP_ENC0_P0_MASK 0xffff

#define MTK_DP_ENC0_P0_3018 (ENC0_OFFSET + 0x018)
#define HSTART_SW_DP_ENC0_P0_MASK 0xffff

#define MTK_DP_ENC0_P0_301C (ENC0_OFFSET + 0x01C)
#define VSTART_SW_DP_ENC0_P0_MASK 0xffff

#define MTK_DP_ENC0_P0_3020 (ENC0_OFFSET + 0x020)
#define HWIDTH_SW_DP_ENC0_P0_MASK 0xffff

#define MTK_DP_ENC0_P0_3024 (ENC0_OFFSET + 0x024)
#define VHEIGHT_SW_DP_ENC0_P0_MASK 0xffff

#define MTK_DP_ENC0_P0_3028 (ENC0_OFFSET + 0x028)
#define HSW_SW_DP_ENC0_P0_MASK 0x7fff
#define HSW_SW_DP_ENC0_P0_SHIFT 0
#define HSP_SW_DP_ENC0_P0_MASK 0x8000

#define MTK_DP_ENC0_P0_302C (ENC0_OFFSET + 0x02C)
#define VSW_SW_DP_ENC0_P0_MASK 0x7fff
#define VSW_SW_DP_ENC0_P0_SHIFT 0
#define VSP_SW_DP_ENC0_P0_MASK 0x8000

#define MTK_DP_ENC0_P0_3030 (ENC0_OFFSET + 0x030)
#define HTOTAL_SEL_DP_ENC0_P0_SHIFT 0
#define VTOTAL_SEL_DP_ENC0_P0_SHIFT 1
#define HSTART_SEL_DP_ENC0_P0_SHIFT 2
#define VSTART_SEL_DP_ENC0_P0_SHIFT 3
#define HWIDTH_SEL_DP_ENC0_P0_SHIFT 4
#define VHEIGHT_SEL_DP_ENC0_P0_SHIFT 5
#define HSP_SEL_DP_ENC0_P0_SHIFT 6
#define HSW_SEL_DP_ENC0_P0_SHIFT 7
#define VSP_SEL_DP_ENC0_P0_SHIFT 8
#define VSW_SEL_DP_ENC0_P0_SHIFT 9
#define VBID_AUDIO_MUTE_FLAG_SW_DP_ENC0_P0_MASK 0x800
#define VBID_AUDIO_MUTE_SW_DP_ENC0_P0_SHIFT 11
#define VBID_AUDIO_MUTE_FLAG_SEL_DP_ENC0_P0_MASK 0x1000
#define VBID_AUDIO_MUTE_SEL_DP_ENC0_P0_SHIFT 12

#define MTK_DP_ENC0_P0_3034 (ENC0_OFFSET + 0x034)

#define MTK_DP_ENC0_P0_3038 (ENC0_OFFSET + 0x038)
#define VIDEO_SOURCE_SEL_DP_ENC0_P0_MASK 0x800
#define VIDEO_SOURCE_SEL_DP_ENC0_P0_SHIFT 11

#define MTK_DP_ENC0_P0_303C (ENC0_OFFSET + 0x03C)
#define SRAM_START_READ_THRD_DP_ENC0_P0_MASK 0x3f
#define SRAM_START_READ_THRD_DP_ENC0_P0_SHIFT 0
#define VIDEO_COLOR_DEPTH_DP_ENC0_P0_MASK 0x700
#define VIDEO_COLOR_DEPTH_DP_ENC0_P0_SHIFT 8
#define VIDEO_COLOR_DEPTH_DP_ENC0_P0_16BIT                                     \
	(0 << VIDEO_COLOR_DEPTH_DP_ENC0_P0_SHIFT)
#define VIDEO_COLOR_DEPTH_DP_ENC0_P0_12BIT                                     \
	(1 << VIDEO_COLOR_DEPTH_DP_ENC0_P0_SHIFT)
#define VIDEO_COLOR_DEPTH_DP_ENC0_P0_10BIT                                     \
	(2 << VIDEO_COLOR_DEPTH_DP_ENC0_P0_SHIFT)
#define VIDEO_COLOR_DEPTH_DP_ENC0_P0_8BIT                                      \
	(3 << VIDEO_COLOR_DEPTH_DP_ENC0_P0_SHIFT)
#define VIDEO_COLOR_DEPTH_DP_ENC0_P0_6BIT                                      \
	(4 << VIDEO_COLOR_DEPTH_DP_ENC0_P0_SHIFT)
#define PIXEL_ENCODE_FORMAT_DP_ENC0_P0_MASK 0x7000
#define PIXEL_ENCODE_FORMAT_DP_ENC0_P0_SHIFT 12
#define PIXEL_ENCODE_FORMAT_DP_ENC0_P0_RGB                                     \
	(0 << PIXEL_ENCODE_FORMAT_DP_ENC0_P0_SHIFT)
#define PIXEL_ENCODE_FORMAT_DP_ENC0_P0_YCBCR422                                \
	(1 << PIXEL_ENCODE_FORMAT_DP_ENC0_P0_SHIFT)
#define PIXEL_ENCODE_FORMAT_DP_ENC0_P0_YCBCR420                                \
	(2 << PIXEL_ENCODE_FORMAT_DP_ENC0_P0_SHIFT)
#define VIDEO_MN_GEN_EN_DP_ENC0_P0_MASK 0x8000
#define VIDEO_MN_GEN_EN_DP_ENC0_P0_SHIFT 15

#define MTK_DP_ENC0_P0_3040 (ENC0_OFFSET + 0x040)
#define SDP_DOWN_CNT_INIT_DP_ENC0_P0_MASK 0xfff
#define SDP_DOWN_CNT_INIT_DP_ENC0_P0_SHIFT 0

#define MTK_DP_ENC0_P0_3044 (ENC0_OFFSET + 0x044)
#define VIDEO_N_CODE_0_DP_ENC0_P0_MASK 0xffff

#define MTK_DP_ENC0_P0_3048 (ENC0_OFFSET + 0x048)
#define VIDEO_N_CODE_1_DP_ENC0_P0_MASK 0xff

#define MTK_DP_ENC0_P0_304C (ENC0_OFFSET + 0x04C)
#define VBID_VIDEO_MUTE_DP_ENC0_P0_MASK 0x4
#define SDP_VSYNC_RISING_MASK_DP_ENC0_P0_MASK 0x100

#define MTK_DP_ENC0_P0_3050 (ENC0_OFFSET + 0x050)
#define VIDEO_N_CODE_MN_GEN_0_DP_ENC0_P0_MASK 0xffff

#define MTK_DP_ENC0_P0_3054 (ENC0_OFFSET + 0x054)
#define VIDEO_N_CODE_MN_GEN_1_DP_ENC0_P0_MASK 0xff

#define MTK_DP_ENC0_P0_3064 (ENC0_OFFSET + 0x064)
#define HDE_NUM_LAST_DP_ENC0_P0_MASK 0xffff

#define MTK_DP_ENC0_P0_3088 (ENC0_OFFSET + 0x088)
#define AU_EN_DP_ENC0_P0_MASK 0x40
#define AU_EN_DP_ENC0_P0_SHIFT 6
#define AUDIO_8CH_EN_DP_ENC0_P0_MASK 0x80
#define AUDIO_8CH_SEL_DP_ENC0_P0_MASK 0x100
#define AUDIO_2CH_EN_DP_ENC0_P0_MASK 0x4000
#define AUDIO_2CH_SEL_DP_ENC0_P0_MASK 0x8000

#define MTK_DP_ENC0_P0_308C (ENC0_OFFSET + 0x08C)
#define CH_STATUS_0_DP_ENC0_P0_MASK 0xffff

#define MTK_DP_ENC0_P0_3090 (ENC0_OFFSET + 0x090)
#define CH_STATUS_1_DP_ENC0_P0_MASK 0xffff

#define MTK_DP_ENC0_P0_3094 (ENC0_OFFSET + 0x094)
#define CH_STATUS_2_DP_ENC0_P0_MASK 0xff

#define MTK_DP_ENC0_P0_30A0 (ENC0_OFFSET + 0x0A0)

#define MTK_DP_ENC0_P0_30A4 (ENC0_OFFSET + 0x0A4)
#define AU_TS_CFG_DP_ENC0_P0_MASK 0xff

#define MTK_DP_ENC0_P0_30A8 (ENC0_OFFSET + 0x0A8)

#define MTK_DP_ENC0_P0_30AC (ENC0_OFFSET + 0x0AC)

#define MTK_DP_ENC0_P0_30B0 (ENC0_OFFSET + 0x0B0)

#define MTK_DP_ENC0_P0_30B4 (ENC0_OFFSET + 0x0B4)
#define ISRC_CFG_DP_ENC0_P0_MASK 0xff00
#define ISRC_CFG_DP_ENC0_P0_SHIFT 8

#define MTK_DP_ENC0_P0_30B8 (ENC0_OFFSET + 0x0B8)

#define MTK_DP_ENC0_P0_30BC (ENC0_OFFSET + 0x0BC)
#define ISRC_CONT_DP_ENC0_P0_MASK 0x1
#define ISRC_CONT_DP_ENC0_P0_SHIFT 0
#define AUDIO_M_CODE_MULT_DIV_SEL_DP_ENC0_P0_MASK 0x700
#define AUDIO_M_CODE_MULT_DIV_SEL_DP_ENC0_P0_SHIFT 8
#define AUDIO_M_CODE_MULT_DIV_SEL_DP_ENC0_P0_MUL_2                             \
	(1 << AUDIO_M_CODE_MULT_DIV_SEL_DP_ENC0_P0_SHIFT)
#define AUDIO_M_CODE_MULT_DIV_SEL_DP_ENC0_P0_MUL_4                             \
	(2 << AUDIO_M_CODE_MULT_DIV_SEL_DP_ENC0_P0_SHIFT)
#define AUDIO_M_CODE_MULT_DIV_SEL_DP_ENC0_P0_MUL_8                             \
	(3 << AUDIO_M_CODE_MULT_DIV_SEL_DP_ENC0_P0_SHIFT)
#define AUDIO_M_CODE_MULT_DIV_SEL_DP_ENC0_P0_DIV_2                             \
	(5 << AUDIO_M_CODE_MULT_DIV_SEL_DP_ENC0_P0_SHIFT)
#define AUDIO_M_CODE_MULT_DIV_SEL_DP_ENC0_P0_DIV_4                             \
	(6 << AUDIO_M_CODE_MULT_DIV_SEL_DP_ENC0_P0_SHIFT)
#define AUDIO_M_CODE_MULT_DIV_SEL_DP_ENC0_P0_DIV_8                             \
	(7 << AUDIO_M_CODE_MULT_DIV_SEL_DP_ENC0_P0_SHIFT)

#define MTK_DP_ENC0_P0_30D8 (ENC0_OFFSET + 0x0D8)

#define MTK_DP_ENC0_P0_312C (ENC0_OFFSET + 0x12C)
#define ASP_HB2_DP_ENC0_P0_MASK 0xff
#define ASP_HB3_DP_ENC0_P0_MASK 0xff00
#define ASP_HB3_DP_ENC0_P0_SHIFT 8

#define MTK_DP_ENC0_P0_3130 (ENC0_OFFSET + 0x130)

#define MTK_DP_ENC0_P0_3138 (ENC0_OFFSET + 0x138)

#define MTK_DP_ENC0_P0_3154 (ENC0_OFFSET + 0x154)
#define PGEN_HTOTAL_DP_ENC0_P0_MASK 0x3fff

#define MTK_DP_ENC0_P0_3158 (ENC0_OFFSET + 0x158)
#define PGEN_HSYNC_RISING_DP_ENC0_P0_MASK 0x3fff

#define MTK_DP_ENC0_P0_315C (ENC0_OFFSET + 0x15C)
#define PGEN_HSYNC_PULSE_WIDTH_DP_ENC0_P0_MASK 0x3fff

#define MTK_DP_ENC0_P0_3160 (ENC0_OFFSET + 0x160)
#define PGEN_HFDE_START_DP_ENC0_P0_MASK 0x3fff

#define MTK_DP_ENC0_P0_3164 (ENC0_OFFSET + 0x164)
#define PGEN_HFDE_ACTIVE_WIDTH_DP_ENC0_P0_MASK 0x3fff

#define MTK_DP_ENC0_P0_3168 (ENC0_OFFSET + 0x168)
#define PGEN_VTOTAL_DP_ENC0_P0_MASK 0x1fff

#define MTK_DP_ENC0_P0_316C (ENC0_OFFSET + 0x16C)
#define PGEN_VSYNC_RISING_DP_ENC0_P0_MASK 0x1fff

#define MTK_DP_ENC0_P0_3170 (ENC0_OFFSET + 0x170)
#define PGEN_VSYNC_PULSE_WIDTH_DP_ENC0_P0_MASK 0x1fff

#define MTK_DP_ENC0_P0_3174 (ENC0_OFFSET + 0x174)
#define PGEN_VFDE_START_DP_ENC0_P0_MASK 0x1fff

#define MTK_DP_ENC0_P0_3178 (ENC0_OFFSET + 0x178)
#define PGEN_VFDE_ACTIVE_WIDTH_DP_ENC0_P0_MASK 0x1fff

#define MTK_DP_ENC0_P0_31B0 (ENC0_OFFSET + 0x1B0)
#define PGEN_PATTERN_SEL_SHIFT 4
#define PGEN_PATTERN_SEL_MASK 0x0070

#define MTK_DP_ENC0_P0_31C8 (ENC0_OFFSET + 0x1C8)
#define VSC_EXT_VESA_HB0_DP_ENC0_P0_MASK 0xff
#define VSC_EXT_VESA_HB1_DP_ENC0_P0_MASK 0xff00
#define VSC_EXT_VESA_HB1_DP_ENC0_P0_SHIFT 8

#define MTK_DP_ENC0_P0_31CC (ENC0_OFFSET + 0x1CC)
#define VSC_EXT_VESA_HB2_DP_ENC0_P0_MASK 0xff
#define VSC_EXT_VESA_HB2_DP_ENC0_P0_SHIFT 0
#define VSC_EXT_VESA_HB3_DP_ENC0_P0_MASK 0xff00

#define MTK_DP_ENC0_P0_31D0 (ENC0_OFFSET + 0x1D0)
#define VSC_EXT_CEA_HB0_DP_ENC0_P0_MASK 0xff
#define VSC_EXT_CEA_HB1_DP_ENC0_P0_MASK 0xff00
#define VSC_EXT_CEA_HB1_DP_ENC0_P0_SHIFT 8

#define MTK_DP_ENC0_P0_31D4 (ENC0_OFFSET + 0x1D4)
#define VSC_EXT_CEA_HB2_DP_ENC0_P0_MASK 0xff
#define VSC_EXT_CEA_HB2_DP_ENC0_P0_SHIFT 0
#define VSC_EXT_CEA_HB3_DP_ENC0_P0_MASK 0xff00

#define MTK_DP_ENC0_P0_31D8 (ENC0_OFFSET + 0x1D8)
#define VSC_EXT_VESA_NUM_DP_ENC0_P0_MASK 0x3f
#define VSC_EXT_VESA_NUM_DP_ENC0_P0_SHIFT 0
#define VSC_EXT_CEA_NUM_DP_ENC0_P0_MASK 0x3f00
#define VSC_EXT_CEA_NUM_DP_ENC0_P0_SHIFT 8

#define MTK_DP_ENC0_P0_31DC (ENC0_OFFSET + 0x1DC)
#define HDR0_CFG_DP_ENC0_P0_MASK 0xff
#define HDR0_CFG_DP_ENC0_P0_SHIFT 0

#define MTK_DP_ENC0_P0_31E8 (ENC0_OFFSET + 0x1E8)

#define MTK_DP_ENC0_P0_31EC (ENC0_OFFSET + 0x1EC)
#define AUDIO_CH_SRC_SEL_DP_ENC0_P0_MASK 0x10
#define AUDIO_CH_SRC_SEL_DP_ENC0_P0_SHIFT 4
#define ISRC1_HB3_DP_ENC0_P0_MASK 0xff00
#define ISRC1_HB3_DP_ENC0_P0_SHIFT 8

#define MTK_DP_ENC1_P0_3200 (ENC1_OFFSET + 0x000)

#define MTK_DP_ENC1_P0_3280 (ENC1_OFFSET + 0x080)
#define SDP_PACKET_TYPE_DP_ENC1_P0_MASK 0x1f
#define SDP_PACKET_W_DP_ENC1_P0 0x20
#define SDP_PACKET_W_DP_ENC1_P0_MASK 0x20
#define SDP_PACKET_W_DP_ENC1_P0_SHIFT 5

#define MTK_DP_ENC1_P0_328C (ENC1_OFFSET + 0x08C)

#define MTK_DP_ENC1_P0_3290 (ENC1_OFFSET + 0x090)

#define MTK_DP_ENC1_P0_32A0 (ENC1_OFFSET + 0x0A0)

#define MTK_DP_ENC1_P0_32A4 (ENC1_OFFSET + 0x0A4)

#define MTK_DP_ENC1_P0_3300 (ENC1_OFFSET + 0x100)
#define VIDEO_AFIFO_RDY_SEL_DP_ENC1_P0_MASK 0x300
#define VIDEO_AFIFO_RDY_SEL_DP_ENC1_P0_SHIFT 8

#define MTK_DP_ENC1_P0_3304 (ENC1_OFFSET + 0x104)
#define AU_PRTY_REGEN_DP_ENC1_P0_MASK 0x100
#define AU_CH_STS_REGEN_DP_ENC1_P0_MASK 0x200
#define AUDIO_SAMPLE_PRSENT_REGEN_DP_ENC1_P0_MASK 0x1000

#define MTK_DP_ENC1_P0_3324 (ENC1_OFFSET + 0x124)
#define AUDIO_SOURCE_MUX_DP_ENC1_P0_MASK 0x300
#define AUDIO_SOURCE_MUX_DP_ENC1_P0_SHIFT 8
#define AUDIO_SOURCE_MUX_DP_ENC1_P0_DPRX                                       \
	(0 << AUDIO_SOURCE_MUX_DP_ENC1_P0_SHIFT)

#define MTK_DP_ENC1_P0_3364 (ENC1_OFFSET + 0x164)
#define SDP_DOWN_CNT_INIT_IN_HBLANK_DP_ENC1_P0_MASK 0xfff
#define SDP_DOWN_CNT_INIT_IN_HBLANK_DP_ENC1_P0_SHIFT 0
#define FIFO_READ_START_POINT_DP_ENC1_P0_MASK 0xf000
#define FIFO_READ_START_POINT_DP_ENC1_P0_SHIFT 12

#define MTK_DP_ENC1_P0_3368 (ENC1_OFFSET + 0x168)
#define VIDEO_SRAM_FIFO_CNT_RESET_SEL_DP_ENC1_P0_SHIFT 0
#define VIDEO_STABLE_CNT_THRD_DP_ENC1_P0_SHIFT 4
#define SDP_DP13_EN_DP_ENC1_P0_SHIFT 8
#define BS2BS_MODE_DP_ENC1_P0_MASK 0x3000
#define BS2BS_MODE_DP_ENC1_P0_SHIFT 12

#define MTK_DP_ENC1_P0_33F4 (ENC1_OFFSET + 0x1F4)

#define MTK_DP_TRANS_P0_3400 (TRANS_OFFSET + 0x000)
#define PATTERN1_EN_DP_TRANS_P0_MASK 0x1000
#define PATTERN1_EN_DP_TRANS_P0_SHIFT 12
#define PATTERN2_EN_DP_TRANS_P0_MASK 0x2000
#define PATTERN3_EN_DP_TRANS_P0_MASK 0x4000
#define PATTERN4_EN_DP_TRANS_P0_MASK 0x8000

#define MTK_DP_TRANS_P0_3404 (TRANS_OFFSET + 0x004)
#define DP_SCR_EN_DP_TRANS_P0_MASK 0x1

#define MTK_DP_TRANS_P0_340C (TRANS_OFFSET + 0x00C)
#define DP_TX_TRANSMITTER_4P_RESET_SW_DP_TRANS_P0_MASK 0x2000
#define DP_TX_TRANSMITTER_4P_RESET_SW_DP_TRANS_P0_SHIFT 13

#define MTK_DP_TRANS_P0_3410 (TRANS_OFFSET + 0x010)
#define HPD_DEB_THD_DP_TRANS_P0_MASK 0xf
#define HPD_DEB_THD_DP_TRANS_P0_SHIFT 0
#define HPD_INT_THD_DP_TRANS_P0_MASK 0xf0
#define HPD_INT_THD_DP_TRANS_P0_SHIFT 4
#define HPD_INT_THD_DP_TRANS_P0_LOWER_500US (2 << HPD_INT_THD_DP_TRANS_P0_SHIFT)
#define HPD_INT_THD_DP_TRANS_P0_UPPER_1100US                                   \
	(2 << (HPD_INT_THD_DP_TRANS_P0_SHIFT + 2))
#define HPD_DISC_THD_DP_TRANS_P0_MASK 0xf00
#define HPD_DISC_THD_DP_TRANS_P0_SHIFT 8
#define HPD_CONN_THD_DP_TRANS_P0_MASK 0xf000
#define HPD_CONN_THD_DP_TRANS_P0_SHIFT 12

#define MTK_DP_TRANS_P0_3414 (TRANS_OFFSET + 0x014)
#define HPD_DB_DP_TRANS_P0_MASK 0x4

#define MTK_DP_TRANS_P0_3418 (TRANS_OFFSET + 0x018)
#define IRQ_CLR_DP_TRANS_P0_MASK 0xf
#define IRQ_MASK_DP_TRANS_P0_MASK 0xf0
#define IRQ_MASK_DP_TRANS_P0_SHIFT 4
#define IRQ_MASK_DP_TRANS_P0_DISC_IRQ (BIT(1) << IRQ_MASK_DP_TRANS_P0_SHIFT)
#define IRQ_MASK_DP_TRANS_P0_CONN_IRQ (BIT(2) << IRQ_MASK_DP_TRANS_P0_SHIFT)
#define IRQ_MASK_DP_TRANS_P0_INT_IRQ (BIT(3) << IRQ_MASK_DP_TRANS_P0_SHIFT)
#define IRQ_STATUS_DP_TRANS_P0_MASK 0xf000
#define IRQ_STATUS_DP_TRANS_P0_SHIFT 12

#define MTK_DP_TRANS_P0_342C (TRANS_OFFSET + 0x02C)
#define XTAL_FREQ_DP_TRANS_P0_DEFAULT 0x69
#define XTAL_FREQ_DP_TRANS_P0_MASK 0xff

#define MTK_DP_TRANS_P0_3430 (TRANS_OFFSET + 0x030)
#define HPD_INT_THD_ECO_DP_TRANS_P0_MASK 0x3
#define HPD_INT_THD_ECO_DP_TRANS_P0_HIGH_BOUND_EXT BIT(1)

#define MTK_DP_TRANS_P0_34A4 (TRANS_OFFSET + 0x0A4)
#define LANE_NUM_DP_TRANS_P0_MASK 0xc
#define LANE_NUM_DP_TRANS_P0_SHIFT 2

#define MTK_DP_TRANS_P0_3540 (TRANS_OFFSET + 0x140)
#define FEC_EN_DP_TRANS_P0_MASK 0x1
#define FEC_EN_DP_TRANS_P0_SHIFT 0
#define FEC_CLOCK_EN_MODE_DP_TRANS_P0_MASK 0x8
#define FEC_CLOCK_EN_MODE_DP_TRANS_P0_SHIFT 3

#define MTK_DP_TRANS_P0_3580 (TRANS_OFFSET + 0x180)
#define POST_MISC_DATA_LANE0_OV_DP_TRANS_P0_MASK 0x100
#define POST_MISC_DATA_LANE1_OV_DP_TRANS_P0_MASK 0x200
#define POST_MISC_DATA_LANE2_OV_DP_TRANS_P0_MASK 0x400
#define POST_MISC_DATA_LANE3_OV_DP_TRANS_P0_MASK 0x800

#define MTK_DP_TRANS_P0_35C4 (TRANS_OFFSET + 0x1C4)
#define SW_IRQ_MASK_DP_TRANS_P0_MASK 0xffff

#define MTK_DP_TRANS_P0_35C8 (TRANS_OFFSET + 0x1C8)
#define SW_IRQ_CLR_DP_TRANS_P0_MASK 0xffff

#define SW_IRQ_STATUS_DP_TRANS_P0_MASK 0xffff
#define SW_IRQ_STATUS_DP_TRANS_P0_SHIFT 0

#define MTK_DP_TRANS_P0_35D0 (TRANS_OFFSET + 0x1D0)
#define SW_IRQ_FINAL_STATUS_DP_TRANS_P0_MASK 0xffff

#define MTK_DP_TRANS_P0_35F0 (TRANS_OFFSET + 0x1F0)

#define MTK_DP_AUX_P0_360C (AUX_OFFSET + 0x00C)
#define AUX_TIMEOUT_THR_AUX_TX_P0_MASK 0x1fff

#define MTK_DP_AUX_P0_3614 (AUX_OFFSET + 0x014)
#define AUX_RX_UI_CNT_THR_AUX_TX_P0_MASK 0x7f
#define AUX_RX_UI_CNT_THR_AUX_TX_P0_SHIFT 0

#define MTK_DP_AUX_P0_3618 (AUX_OFFSET + 0x018)
#define AUX_RX_FIFO_FULL_AUX_TX_P0_MASK 0x200
#define AUX_RX_FIFO_WRITE_POINTER_AUX_TX_P0_MASK 0xf

#define MTK_DP_AUX_P0_3620 (AUX_OFFSET + 0x020)
#define AUX_RD_MODE_AUX_TX_P0_MASK 0x200
#define AUX_RX_FIFO_READ_PULSE_TX_P0_MASK 0x100
#define AUX_RX_FIFO_R_PULSE_TX_P0_SHIFT 8
#define AUX_RX_FIFO_READ_DATA_AUX_TX_P0_MASK 0xff
#define AUX_RX_FIFO_READ_DATA_AUX_TX_P0_SHIFT 0

#define MTK_DP_AUX_P0_3624 (AUX_OFFSET + 0x024)
#define AUX_RX_REPLY_COMMAND_AUX_TX_P0_MASK 0xf

#define MTK_DP_AUX_P0_3628 (AUX_OFFSET + 0x028)
#define AUX_RX_PHY_STATE_AUX_TX_P0_MASK 0x3ff
#define AUX_RX_PHY_STATE_AUX_TX_P0_SHIFT 0
#define AUX_RX_PHY_STATE_AUX_TX_P0_RX_IDLE                                     \
	(BIT(0) << AUX_RX_PHY_STATE_AUX_TX_P0_SHIFT)

#define MTK_DP_AUX_P0_362C (AUX_OFFSET + 0x02C)
#define AUX_NO_LENGTH_AUX_TX_P0_MASK 0x1
#define AUX_NO_LENGTH_AUX_TX_P0_SHIFT 0
#define AUX_TX_AUXTX_OV_EN_AUX_TX_P0_MASK 0x2
#define AUX_RESERVED_RW_0_AUX_TX_P0_MASK 0xfffc

#define MTK_DP_AUX_P0_3630 (AUX_OFFSET + 0x030)
#define AUX_TX_REQUEST_READY_AUX_TX_P0_MASK 0x8
#define AUX_TX_REQUEST_READY_AUX_TX_P0_SHIFT 3

#define MTK_DP_AUX_P0_3634 (AUX_OFFSET + 0x034)
#define AUX_TX_OVER_SAMPLE_RATE_AUX_TX_P0_MASK 0xff00
#define AUX_TX_OVER_SAMPLE_RATE_AUX_TX_P0_SHIFT 8

#define MTK_DP_AUX_P0_3640 (AUX_OFFSET + 0x040)
#define AUX_RX_RECV_COMPLETE_IRQ_TX_P0_MASK 0x40
#define AUX_RX_AUX_RECV_COMPLETE_IRQ_AUX_TX_P0_SHIFT 6
#define AUX_RX_EDID_RECV_COMPLETE_IRQ_AUX_TX_P0_SHIFT 5
#define AUX_RX_MCCS_RECV_COMPLETE_IRQ_AUX_TX_P0_SHIFT 4
#define AUX_RX_CMD_RECV_IRQ_AUX_TX_P0_SHIFT 3
#define AUX_RX_ADDR_RECV_IRQ_AUX_TX_P0_SHIFT 2
#define AUX_RX_DATA_RECV_IRQ_AUX_TX_P0_SHIFT 1
#define AUX_400US_TIMEOUT_IRQ_AUX_TX_P0_MASK 0x1
#define AUX_400US_TIMEOUT_IRQ_AUX_TX_P0_SHIFT 0

#define MTK_DP_AUX_P0_3644 (AUX_OFFSET + 0x044)
#define MCU_REQUEST_COMMAND_AUX_TX_P0_MASK 0xf

#define MTK_DP_AUX_P0_3648 (AUX_OFFSET + 0x048)
#define MCU_REQUEST_ADDRESS_LSB_AUX_TX_P0_MASK 0xffff

#define MTK_DP_AUX_P0_364C (AUX_OFFSET + 0x04C)
#define MCU_REQUEST_ADDRESS_MSB_AUX_TX_P0_MASK 0xf

#define MTK_DP_AUX_P0_3650 (AUX_OFFSET + 0x050)
#define MCU_REQ_DATA_NUM_AUX_TX_P0_MASK 0xf000
#define MCU_REQ_DATA_NUM_AUX_TX_P0_SHIFT 12
#define PHY_FIFO_RST_AUX_TX_P0_MASK 0x200
#define MCU_ACK_TRAN_COMPLETE_AUX_TX_P0_MASK 0x100
#define MCU_ACK_TRAN_COMPLETE_AUX_TX_P0_SHIFT 8

#define MTK_DP_AUX_P0_3658 (AUX_OFFSET + 0x058)
#define AUX_TX_OV_EN_AUX_TX_P0_MASK 0x1

#define MTK_DP_AUX_P0_3690 (AUX_OFFSET + 0x090)
#define RX_REPLY_COMPLETE_MODE_AUX_TX_P0_MASK 0x100
#define RX_REPLY_COMPLETE_MODE_AUX_TX_P0_SHIFT 8

#define MTK_DP_AUX_P0_3704 (AUX_OFFSET + 0x104)
#define AUX_TX_FIFO_WRITE_DATA_NEW_MODE_TOGGLE_AUX_TX_P0_MASK 0x2
#define AUX_TX_FIFO_NEW_MODE_EN_AUX_TX_P0_MASK 0x4
#define AUX_TX_FIFO_NEW_MODE_EN_AUX_TX_P0_SHIFT 2

#define MTK_DP_AUX_P0_3708 (AUX_OFFSET + 0x108)

#define MTK_DP_AUX_P0_37C8 (AUX_OFFSET + 0x1C8)
#define MTK_ATOP_EN_AUX_TX_P0_MASK 0x1
#define MTK_ATOP_EN_AUX_TX_P0_SHIFT 0

#define MTK_DP_TOP_PWR_STATE (TOP_OFFSET + 0x00)
#define DP_PWR_STATE_MASK 0x3
#define DP_PWR_STATE_BANDGAP 1
#define DP_PWR_STATE_BANDGAP_TPLL 2
#define DP_PWR_STATE_BANDGAP_TPLL_LANE 3

#define MTK_DP_TOP_SWING_EMP (TOP_OFFSET + 0x04)
#define DP_TX0_VOLT_SWING_MASK 0x3
#define DP_TX0_VOLT_SWING_SHIFT 0
#define DP_TX0_PRE_EMPH_MASK 0xc
#define DP_TX0_PRE_EMPH_SHIFT 2
#define DP_TX1_VOLT_SWING_MASK 0x300
#define DP_TX1_VOLT_SWING_SHIFT 8
#define DP_TX1_PRE_EMPH_MASK 0xc00
#define DP_TX2_VOLT_SWING_MASK 0x30000
#define DP_TX2_PRE_EMPH_MASK 0xc0000
#define DP_TX3_VOLT_SWING_MASK 0x3000000
#define DP_TX3_PRE_EMPH_MASK 0xc000000

#define MTK_DP_TOP_RESET_AND_PROBE (TOP_OFFSET + 0x20)
#define SW_RST_B_SHIFT 0
#define SW_RST_B_PHYD (BIT(4) << SW_RST_B_SHIFT)

#define MTK_DP_TOP_IRQ_STATUS (TOP_OFFSET + 0x28)
#define RGS_IRQ_STATUS_SHIFT 0
#define RGS_IRQ_STATUS_TRANSMITTER (BIT(1) << RGS_IRQ_STATUS_SHIFT)

#define MTK_DP_TOP_IRQ_MASK (TOP_OFFSET + 0x2C)
#define IRQ_MASK_AUX_TOP_IRQ BIT(2)

#define MTK_DP_TOP_MEM_PD (TOP_OFFSET + 0x38)
#define MEM_ISO_EN_SHIFT 0
#define FUSE_SEL_SHIFT 2


#define REG_3600_AUX_TX_P0              (0x3600)
#define DP_TX_SW_RESET_AUX_TX_P0_FLDMASK                                  0x1
#define DP_TX_SW_RESET_AUX_TX_P0_FLDMASK_POS                              0
#define DP_TX_SW_RESET_AUX_TX_P0_FLDMASK_LEN                              1

#define AUX_TOP_RESET_AUX_TX_P0_FLDMASK                                   0x2
#define AUX_TOP_RESET_AUX_TX_P0_FLDMASK_POS                               1
#define AUX_TOP_RESET_AUX_TX_P0_FLDMASK_LEN                               1

#define SOFTWARE_RESET_RESERVED_AUX_TX_P0_FLDMASK                         0x1c
#define SOFTWARE_RESET_RESERVED_AUX_TX_P0_FLDMASK_POS                     2
#define SOFTWARE_RESET_RESERVED_AUX_TX_P0_FLDMASK_LEN                     3

#define AUX_CLK_EN_AUX_TX_P0_FLDMASK                                      0x100
#define AUX_CLK_EN_AUX_TX_P0_FLDMASK_POS                                  8
#define AUX_CLK_EN_AUX_TX_P0_FLDMASK_LEN                                  1

#define AUX_CLK_INV_AUX_TX_P0_FLDMASK                                     0x200
#define AUX_CLK_INV_AUX_TX_P0_FLDMASK_POS                                 9
#define AUX_CLK_INV_AUX_TX_P0_FLDMASK_LEN                                 1

#define AUX_CLK_SEL_AUX_TX_P0_FLDMASK                                     0xc00
#define AUX_CLK_SEL_AUX_TX_P0_FLDMASK_POS                                 10
#define AUX_CLK_SEL_AUX_TX_P0_FLDMASK_LEN                                 2

#define REG_3604_AUX_TX_P0              (0x3604)
#define AUX_TX_FSM_SOFTWARE_RESET_AUX_TX_P0_FLDMASK                       0x8000
#define AUX_TX_FSM_SOFTWARE_RESET_AUX_TX_P0_FLDMASK_POS                   15
#define AUX_TX_FSM_SOFTWARE_RESET_AUX_TX_P0_FLDMASK_LEN                   1

#define AUX_TX_PHY_SOFTWARE_RESET_AUX_TX_P0_FLDMASK                       0x4000
#define AUX_TX_PHY_SOFTWARE_RESET_AUX_TX_P0_FLDMASK_POS                   14
#define AUX_TX_PHY_SOFTWARE_RESET_AUX_TX_P0_FLDMASK_LEN                   1

#define AUX_RX_FSM_SOFTWARE_RESET_AUX_TX_P0_FLDMASK                       0x2000
#define AUX_RX_FSM_SOFTWARE_RESET_AUX_TX_P0_FLDMASK_POS                   13
#define AUX_RX_FSM_SOFTWARE_RESET_AUX_TX_P0_FLDMASK_LEN                   1

#define AUX_RX_PHY_SOFTWARE_RESET_AUX_TX_P0_FLDMASK                       0x1000
#define AUX_RX_PHY_SOFTWARE_RESET_AUX_TX_P0_FLDMASK_POS                   12
#define AUX_RX_PHY_SOFTWARE_RESET_AUX_TX_P0_FLDMASK_LEN                   1

#define DP_TX_TESTBUS_SEL_AUX_TX_P0_FLDMASK                               0xff
#define DP_TX_TESTBUS_SEL_AUX_TX_P0_FLDMASK_POS                           0
#define DP_TX_TESTBUS_SEL_AUX_TX_P0_FLDMASK_LEN                           8

#define REG_3608_AUX_TX_P0              (0x3608)
#define DP_TX_INT_STATUS_AUX_TX_P0_FLDMASK                                0xffff
#define DP_TX_INT_STATUS_AUX_TX_P0_FLDMASK_POS                            0
#define DP_TX_INT_STATUS_AUX_TX_P0_FLDMASK_LEN                            16

#define REG_360C_AUX_TX_P0              (0x360C)
#define AUX_SWAP_AUX_TX_P0_FLDMASK                                        0x8000
#define AUX_SWAP_AUX_TX_P0_FLDMASK_POS                                    15
#define AUX_SWAP_AUX_TX_P0_FLDMASK_LEN                                    1

#define AUX_AUX_REPLY_MCU_AUX_TX_P0_FLDMASK                               0x4000
#define AUX_AUX_REPLY_MCU_AUX_TX_P0_FLDMASK_POS                           14
#define AUX_AUX_REPLY_MCU_AUX_TX_P0_FLDMASK_LEN                           1

#define AUX_TIMEOUT_CMP_MASK_AUX_TX_P0_FLDMASK                            0x2000
#define AUX_TIMEOUT_CMP_MASK_AUX_TX_P0_FLDMASK_POS                        13
#define AUX_TIMEOUT_CMP_MASK_AUX_TX_P0_FLDMASK_LEN                        1

#define AUX_TIMEOUT_THR_AUX_TX_P0_FLDMASK                                 0x1fff
#define AUX_TIMEOUT_THR_AUX_TX_P0_FLDMASK_POS                             0
#define AUX_TIMEOUT_THR_AUX_TX_P0_FLDMASK_LEN                             13

#define REG_3610_AUX_TX_P0              (0x3610)
#define AUX_EDID_REPLY_MCU_AUX_TX_P0_FLDMASK                              0x8000
#define AUX_EDID_REPLY_MCU_AUX_TX_P0_FLDMASK_POS                          15
#define AUX_EDID_REPLY_MCU_AUX_TX_P0_FLDMASK_LEN                          1

#define AUX_EDID_ADDR_AUX_TX_P0_FLDMASK                                   0x7f00
#define AUX_EDID_ADDR_AUX_TX_P0_FLDMASK_POS                               8
#define AUX_EDID_ADDR_AUX_TX_P0_FLDMASK_LEN                               7

#define AUX_MCCS_REPLY_MCU_AUX_TX_P0_FLDMASK                              0x80
#define AUX_MCCS_REPLY_MCU_AUX_TX_P0_FLDMASK_POS                          7
#define AUX_MCCS_REPLY_MCU_AUX_TX_P0_FLDMASK_LEN                          1

#define AUX_MCCS_ADDR_AUX_TX_P0_FLDMASK                                   0x7f
#define AUX_MCCS_ADDR_AUX_TX_P0_FLDMASK_POS                               0
#define AUX_MCCS_ADDR_AUX_TX_P0_FLDMASK_LEN                               7

#define REG_3614_AUX_TX_P0              (0x3614)
#define AUX_TIMEOUT_THR_EXTEN_AUX_TX_P0_FLDMASK                           0x4000
#define AUX_TIMEOUT_THR_EXTEN_AUX_TX_P0_FLDMASK_POS                       14
#define AUX_TIMEOUT_THR_EXTEN_AUX_TX_P0_FLDMASK_LEN                       1

#define AUX_RX_AVERAGE_SEL_AUX_TX_P0_FLDMASK                              0x3000
#define AUX_RX_AVERAGE_SEL_AUX_TX_P0_FLDMASK_POS                          12
#define AUX_RX_AVERAGE_SEL_AUX_TX_P0_FLDMASK_LEN                          2

#define AUX_RX_SYNC_PATTERN_THR_AUX_TX_P0_FLDMASK                         0xf00
#define AUX_RX_SYNC_PATTERN_THR_AUX_TX_P0_FLDMASK_POS                     8
#define AUX_RX_SYNC_PATTERN_THR_AUX_TX_P0_FLDMASK_LEN                     4

#define AUX_RX_DECODE_SEL_AUX_TX_P0_FLDMASK                               0x80
#define AUX_RX_DECODE_SEL_AUX_TX_P0_FLDMASK_POS                           7
#define AUX_RX_DECODE_SEL_AUX_TX_P0_FLDMASK_LEN                           1

#define AUX_RX_UI_CNT_THR_AUX_TX_P0_FLDMASK                               0x7f
#define AUX_RX_UI_CNT_THR_AUX_TX_P0_FLDMASK_POS                           0
#define AUX_RX_UI_CNT_THR_AUX_TX_P0_FLDMASK_LEN                           7

#define REG_3618_AUX_TX_P0              (0x3618)
#define AUX_RX_DP_REV_AUX_TX_P0_FLDMASK                                   0x400
#define AUX_RX_DP_REV_AUX_TX_P0_FLDMASK_POS                               10
#define AUX_RX_DP_REV_AUX_TX_P0_FLDMASK_LEN                               1

#define AUX_RX_FIFO_FULL_AUX_TX_P0_FLDMASK                                0x200
#define AUX_RX_FIFO_FULL_AUX_TX_P0_FLDMASK_POS                            9
#define AUX_RX_FIFO_FULL_AUX_TX_P0_FLDMASK_LEN                            1

#define AUX_RX_FIFO_EMPTY_AUX_TX_P0_FLDMASK                               0x100
#define AUX_RX_FIFO_EMPTY_AUX_TX_P0_FLDMASK_POS                           8
#define AUX_RX_FIFO_EMPTY_AUX_TX_P0_FLDMASK_LEN                           1

#define AUX_RX_FIFO_READ_POINTER_AUX_TX_P0_FLDMASK                        0xf0
#define AUX_RX_FIFO_READ_POINTER_AUX_TX_P0_FLDMASK_POS                    4
#define AUX_RX_FIFO_READ_POINTER_AUX_TX_P0_FLDMASK_LEN                    4

#define AUX_RX_FIFO_WRITE_POINTER_AUX_TX_P0_FLDMASK                       0xf
#define AUX_RX_FIFO_WRITE_POINTER_AUX_TX_P0_FLDMASK_POS                   0
#define AUX_RX_FIFO_WRITE_POINTER_AUX_TX_P0_FLDMASK_LEN                   4

#define REG_361C_AUX_TX_P0              (0x361C)
#define AUX_RX_DATA_BYTE_CNT_AUX_TX_P0_FLDMASK                            0xff00
#define AUX_RX_DATA_BYTE_CNT_AUX_TX_P0_FLDMASK_POS                        8
#define AUX_RX_DATA_BYTE_CNT_AUX_TX_P0_FLDMASK_LEN                        8

#define AUX_RESERVED_RO_0_AUX_TX_P0_FLDMASK                               0xff
#define AUX_RESERVED_RO_0_AUX_TX_P0_FLDMASK_POS                           0
#define AUX_RESERVED_RO_0_AUX_TX_P0_FLDMASK_LEN                           8

#define REG_3620_AUX_TX_P0              (0x3620)
#define AUX_RD_MODE_AUX_TX_P0_FLDMASK                                     0x200
#define AUX_RD_MODE_AUX_TX_P0_FLDMASK_POS                                 9
#define AUX_RD_MODE_AUX_TX_P0_FLDMASK_LEN                                 1

#define AUX_RX_FIFO_READ_PULSE_TX_P0_FLDMASK                          0x100
#define AUX_RX_FIFO_R_PULSE_TX_P0_FLDMASK_POS                      8
#define AUX_RX_FIFO_READ_PULSE_AUX_TX_P0_FLDMASK_LEN                      1

#define AUX_RX_FIFO_READ_DATA_AUX_TX_P0_FLDMASK                           0xff
#define AUX_RX_FIFO_READ_DATA_AUX_TX_P0_FLDMASK_POS                       0
#define AUX_RX_FIFO_READ_DATA_AUX_TX_P0_FLDMASK_LEN                       8

#define REG_3624_AUX_TX_P0              (0x3624)
#define AUX_RX_REPLY_COMMAND_AUX_TX_P0_FLDMASK                            0xf
#define AUX_RX_REPLY_COMMAND_AUX_TX_P0_FLDMASK_POS                        0
#define AUX_RX_REPLY_COMMAND_AUX_TX_P0_FLDMASK_LEN                        4

#define AUX_RX_REPLY_ADDRESS_NONE_AUX_TX_P0_FLDMASK                       0xf00
#define AUX_RX_REPLY_ADDRESS_NONE_AUX_TX_P0_FLDMASK_POS                   8
#define AUX_RX_REPLY_ADDRESS_NONE_AUX_TX_P0_FLDMASK_LEN                   4

#define REG_3628_AUX_TX_P0              (0x3628)
#define AUX_RESERVED_RO_1_AUX_TX_P0_FLDMASK                               0xfc00
#define AUX_RESERVED_RO_1_AUX_TX_P0_FLDMASK_POS                           10
#define AUX_RESERVED_RO_1_AUX_TX_P0_FLDMASK_LEN                           6

#define AUX_RX_PHY_STATE_AUX_TX_P0_FLDMASK                                0x3ff
#define AUX_RX_PHY_STATE_AUX_TX_P0_FLDMASK_POS                            0
#define AUX_RX_PHY_STATE_AUX_TX_P0_FLDMASK_LEN                            10

#define REG_362C_AUX_TX_P0              (0x362C)
#define AUX_NO_LENGTH_AUX_TX_P0_FLDMASK                                   0x1
#define AUX_NO_LENGTH_AUX_TX_P0_FLDMASK_POS                               0
#define AUX_NO_LENGTH_AUX_TX_P0_FLDMASK_LEN                               1

#define AUX_TX_AUXTX_OV_EN_AUX_TX_P0_FLDMASK                              0x2
#define AUX_TX_AUXTX_OV_EN_AUX_TX_P0_FLDMASK_POS                          1
#define AUX_TX_AUXTX_OV_EN_AUX_TX_P0_FLDMASK_LEN                          1

#define AUX_RESERVED_RW_0_AUX_TX_P0_FLDMASK                               0xfffc
#define AUX_RESERVED_RW_0_AUX_TX_P0_FLDMASK_POS                           2
#define AUX_RESERVED_RW_0_AUX_TX_P0_FLDMASK_LEN                           14

#define REG_3630_AUX_TX_P0              (0x3630)
#define AUX_TX_REQUEST_READY_AUX_TX_P0_FLDMASK                            0x8
#define AUX_TX_REQUEST_READY_AUX_TX_P0_FLDMASK_POS                        3
#define AUX_TX_REQUEST_READY_AUX_TX_P0_FLDMASK_LEN                        1

#define AUX_TX_PRE_NUM_AUX_TX_P0_FLDMASK                                  0xff00
#define AUX_TX_PRE_NUM_AUX_TX_P0_FLDMASK_POS                              8
#define AUX_TX_PRE_NUM_AUX_TX_P0_FLDMASK_LEN                              8

#define REG_3634_AUX_TX_P0              (0x3634)
#define AUX_TX_OVER_SAMPLE_RATE_AUX_TX_P0_FLDMASK                         0xff00
#define AUX_TX_OVER_SAMPLE_RATE_AUX_TX_P0_FLDMASK_POS                     8
#define AUX_TX_OVER_SAMPLE_RATE_AUX_TX_P0_FLDMASK_LEN                     8

#define AUX_TX_FIFO_WRITE_DATA_AUX_TX_P0_FLDMASK                          0xff
#define AUX_TX_FIFO_WRITE_DATA_AUX_TX_P0_FLDMASK_POS                      0
#define AUX_TX_FIFO_WRITE_DATA_AUX_TX_P0_FLDMASK_LEN                      8

#define REG_3638_AUX_TX_P0              (0x3638)
#define AUX_TX_FIFO_READ_POINTER_AUX_TX_P0_FLDMASK                        0xf0
#define AUX_TX_FIFO_READ_POINTER_AUX_TX_P0_FLDMASK_POS                    4
#define AUX_TX_FIFO_READ_POINTER_AUX_TX_P0_FLDMASK_LEN                    4

#define AUX_TX_FIFO_WRITE_POINTER_AUX_TX_P0_FLDMASK                       0xf
#define AUX_TX_FIFO_WRITE_POINTER_AUX_TX_P0_FLDMASK_POS                   0
#define AUX_TX_FIFO_WRITE_POINTER_AUX_TX_P0_FLDMASK_LEN                   4

#define REG_363C_AUX_TX_P0              (0x363C)
#define AUX_TX_FIFO_FULL_AUX_TX_P0_FLDMASK                                0x1000
#define AUX_TX_FIFO_FULL_AUX_TX_P0_FLDMASK_POS                            12
#define AUX_TX_FIFO_FULL_AUX_TX_P0_FLDMASK_LEN                            1

#define AUX_TX_FIFO_EMPTY_AUX_TX_P0_FLDMASK                               0x800
#define AUX_TX_FIFO_EMPTY_AUX_TX_P0_FLDMASK_POS                           11
#define AUX_TX_FIFO_EMPTY_AUX_TX_P0_FLDMASK_LEN                           1

#define AUX_TX_PHY_STATE_AUX_TX_P0_FLDMASK                                0x7ff
#define AUX_TX_PHY_STATE_AUX_TX_P0_FLDMASK_POS                            0
#define AUX_TX_PHY_STATE_AUX_TX_P0_FLDMASK_LEN                            11

#define REG_3640_AUX_TX_P0              (0x3640)
#define AUX_RX_RECV_COMPLETE_IRQ_TX_P0_FLDMASK                    0x40
#define AUX_RX_AUX_RECV_COMPLETE_IRQ_AUX_TX_P0_FLDMASK_POS                6
#define AUX_RX_AUX_RECV_COMPLETE_IRQ_AUX_TX_P0_FLDMASK_LEN                1

#define AUX_RX_EDID_RECV_COMPLETE_IRQ_AUX_TX_P0_FLDMASK                   0x20
#define AUX_RX_EDID_RECV_COMPLETE_IRQ_AUX_TX_P0_FLDMASK_POS               5
#define AUX_RX_EDID_RECV_COMPLETE_IRQ_AUX_TX_P0_FLDMASK_LEN               1

#define AUX_RX_MCCS_RECV_COMPLETE_IRQ_AUX_TX_P0_FLDMASK                   0x10
#define AUX_RX_MCCS_RECV_COMPLETE_IRQ_AUX_TX_P0_FLDMASK_POS               4
#define AUX_RX_MCCS_RECV_COMPLETE_IRQ_AUX_TX_P0_FLDMASK_LEN               1

#define AUX_RX_CMD_RECV_IRQ_AUX_TX_P0_FLDMASK                             0x8
#define AUX_RX_CMD_RECV_IRQ_AUX_TX_P0_FLDMASK_POS                         3
#define AUX_RX_CMD_RECV_IRQ_AUX_TX_P0_FLDMASK_LEN                         1

#define AUX_RX_ADDR_RECV_IRQ_AUX_TX_P0_FLDMASK                            0x4
#define AUX_RX_ADDR_RECV_IRQ_AUX_TX_P0_FLDMASK_POS                        2
#define AUX_RX_ADDR_RECV_IRQ_AUX_TX_P0_FLDMASK_LEN                        1

#define AUX_RX_DATA_RECV_IRQ_AUX_TX_P0_FLDMASK                            0x2
#define AUX_RX_DATA_RECV_IRQ_AUX_TX_P0_FLDMASK_POS                        1
#define AUX_RX_DATA_RECV_IRQ_AUX_TX_P0_FLDMASK_LEN                        1

#define AUX_400US_TIMEOUT_IRQ_AUX_TX_P0_FLDMASK                           0x1
#define AUX_400US_TIMEOUT_IRQ_AUX_TX_P0_FLDMASK_POS                       0
#define AUX_400US_TIMEOUT_IRQ_AUX_TX_P0_FLDMASK_LEN                       1

#define REG_3644_AUX_TX_P0              (0x3644)
#define MCU_REQUEST_COMMAND_AUX_TX_P0_FLDMASK                             0xf
#define MCU_REQUEST_COMMAND_AUX_TX_P0_FLDMASK_POS                         0
#define MCU_REQUEST_COMMAND_AUX_TX_P0_FLDMASK_LEN                         4

#define AUX_STATE_AUX_TX_P0_FLDMASK                                       0xf00
#define AUX_STATE_AUX_TX_P0_FLDMASK_POS                                   8
#define AUX_STATE_AUX_TX_P0_FLDMASK_LEN                                   4

#define REG_3648_AUX_TX_P0              (0x3648)
#define MCU_REQUEST_ADDRESS_LSB_AUX_TX_P0_FLDMASK                         0xffff
#define MCU_REQUEST_ADDRESS_LSB_AUX_TX_P0_FLDMASK_POS                     0
#define MCU_REQUEST_ADDRESS_LSB_AUX_TX_P0_FLDMASK_LEN                     16

#define REG_364C_AUX_TX_P0              (0x364C)
#define MCU_REQUEST_ADDRESS_MSB_AUX_TX_P0_FLDMASK                         0xf
#define MCU_REQUEST_ADDRESS_MSB_AUX_TX_P0_FLDMASK_POS                     0
#define MCU_REQUEST_ADDRESS_MSB_AUX_TX_P0_FLDMASK_LEN                     4

#define REG_3650_AUX_TX_P0              (0x3650)
#define MCU_REQUEST_DATA_NUM_AUX_TX_P0_FLDMASK                            0xf000
#define MCU_REQ_DATA_NUM_AUX_TX_P0_FLDMASK_POS                        12
#define MCU_REQUEST_DATA_NUM_AUX_TX_P0_FLDMASK_LEN                        4

#define PHY_FIFO_RST_AUX_TX_P0_FLDMASK                                    0x200
#define PHY_FIFO_RST_AUX_TX_P0_FLDMASK_POS                                9
#define PHY_FIFO_RST_AUX_TX_P0_FLDMASK_LEN                                1

#define MCU_ACK_TRANSACTION_COMPLETE_AUX_TX_P0_FLDMASK                    0x100
#define MCU_ACK_TRAN_COMPLETE_AUX_TX_P0_FLDMASK_POS                8
#define MCU_ACK_TRANSACTION_COMPLETE_AUX_TX_P0_FLDMASK_LEN                1

#define AUX_TEST_CONFIG_AUX_TX_P0_FLDMASK                                 0xff
#define AUX_TEST_CONFIG_AUX_TX_P0_FLDMASK_POS                             0
#define AUX_TEST_CONFIG_AUX_TX_P0_FLDMASK_LEN                             8

#define REG_3654_AUX_TX_P0              (0x3654)
#define TST_AUXRX_AUX_TX_P0_FLDMASK                                       0xff
#define TST_AUXRX_AUX_TX_P0_FLDMASK_POS                                   0
#define TST_AUXRX_AUX_TX_P0_FLDMASK_LEN                                   8

#define REG_3658_AUX_TX_P0              (0x3658)
#define AUX_TX_OV_EN_AUX_TX_P0_FLDMASK                                    0x1
#define AUX_TX_OV_EN_AUX_TX_P0_FLDMASK_POS                                0
#define AUX_TX_OV_EN_AUX_TX_P0_FLDMASK_LEN                                1

#define AUX_TX_VALUE_SET_AUX_TX_P0_FLDMASK                                0x2
#define AUX_TX_VALUE_SET_AUX_TX_P0_FLDMASK_POS                            1
#define AUX_TX_VALUE_SET_AUX_TX_P0_FLDMASK_LEN                            1

#define AUX_TX_OEN_SET_AUX_TX_P0_FLDMASK                                  0x4
#define AUX_TX_OEN_SET_AUX_TX_P0_FLDMASK_POS                              2
#define AUX_TX_OEN_SET_AUX_TX_P0_FLDMASK_LEN                              1

#define AUX_TX_OV_MODE_AUX_TX_P0_FLDMASK                                  0x8
#define AUX_TX_OV_MODE_AUX_TX_P0_FLDMASK_POS                              3
#define AUX_TX_OV_MODE_AUX_TX_P0_FLDMASK_LEN                              1

#define AUX_TX_OFF_AUX_TX_P0_FLDMASK                                      0x10
#define AUX_TX_OFF_AUX_TX_P0_FLDMASK_POS                                  4
#define AUX_TX_OFF_AUX_TX_P0_FLDMASK_LEN                                  1

#define EXT_AUX_PHY_MODE_AUX_TX_P0_FLDMASK                                0x20
#define EXT_AUX_PHY_MODE_AUX_TX_P0_FLDMASK_POS                            5
#define EXT_AUX_PHY_MODE_AUX_TX_P0_FLDMASK_LEN                            1

#define EXT_TX_OEN_POLARITY_AUX_TX_P0_FLDMASK                             0x40
#define EXT_TX_OEN_POLARITY_AUX_TX_P0_FLDMASK_POS                         6
#define EXT_TX_OEN_POLARITY_AUX_TX_P0_FLDMASK_LEN                         1

#define AUX_RX_OEN_SET_AUX_TX_P0_FLDMASK                                  0x80
#define AUX_RX_OEN_SET_AUX_TX_P0_FLDMASK_POS                              7
#define AUX_RX_OEN_SET_AUX_TX_P0_FLDMASK_LEN                              1

#define REG_365C_AUX_TX_P0              (0x365C)
#define AUX_RCTRL_AUX_TX_P0_FLDMASK                                       0x1f
#define AUX_RCTRL_AUX_TX_P0_FLDMASK_POS                                   0
#define AUX_RCTRL_AUX_TX_P0_FLDMASK_LEN                                   5

#define AUX_RPD_AUX_TX_P0_FLDMASK                                         0x20
#define AUX_RPD_AUX_TX_P0_FLDMASK_POS                                     5
#define AUX_RPD_AUX_TX_P0_FLDMASK_LEN                                     1

#define AUX_RX_SEL_AUX_TX_P0_FLDMASK                                      0x40
#define AUX_RX_SEL_AUX_TX_P0_FLDMASK_POS                                  6
#define AUX_RX_SEL_AUX_TX_P0_FLDMASK_LEN                                  1

#define AUXRX_DEBOUNCE_SEL_AUX_TX_P0_FLDMASK                              0x80
#define AUXRX_DEBOUNCE_SEL_AUX_TX_P0_FLDMASK_POS                          7
#define AUXRX_DEBOUNCE_SEL_AUX_TX_P0_FLDMASK_LEN                          1

#define AUXRXVALID_DEBOUNCE_SEL_AUX_TX_P0_FLDMASK                         0x100
#define AUXRXVALID_DEBOUNCE_SEL_AUX_TX_P0_FLDMASK_POS                     8
#define AUXRXVALID_DEBOUNCE_SEL_AUX_TX_P0_FLDMASK_LEN                     1

#define AUX_DEBOUNCE_CLKSEL_AUX_TX_P0_FLDMASK                             0xe00
#define AUX_DEBOUNCE_CLKSEL_AUX_TX_P0_FLDMASK_POS                         9
#define AUX_DEBOUNCE_CLKSEL_AUX_TX_P0_FLDMASK_LEN                         3

#define DATA_VALID_DEBOUNCE_SEL_AUX_TX_P0_FLDMASK                         0x1000
#define DATA_VALID_DEBOUNCE_SEL_AUX_TX_P0_FLDMASK_POS                     12
#define DATA_VALID_DEBOUNCE_SEL_AUX_TX_P0_FLDMASK_LEN                     1

#define REG_3660_AUX_TX_P0              (0x3660)
#define DP_TX_INT_MASK_AUX_TX_P0_FLDMASK                                  0xffff
#define DP_TX_INT_MASK_AUX_TX_P0_FLDMASK_POS                              0
#define DP_TX_INT_MASK_AUX_TX_P0_FLDMASK_LEN                              16

#define REG_3664_AUX_TX_P0              (0x3664)
#define DP_TX_INT_FORCE_AUX_TX_P0_FLDMASK                                 0xffff
#define DP_TX_INT_FORCE_AUX_TX_P0_FLDMASK_POS                             0
#define DP_TX_INT_FORCE_AUX_TX_P0_FLDMASK_LEN                             16

#define REG_3668_AUX_TX_P0              (0x3668)
#define DP_TX_INT_CLR_AUX_TX_P0_FLDMASK                                   0xffff
#define DP_TX_INT_CLR_AUX_TX_P0_FLDMASK_POS                               0
#define DP_TX_INT_CLR_AUX_TX_P0_FLDMASK_LEN                               16

#define REG_366C_AUX_TX_P0              (0x366C)
#define XTAL_FREQ_AUX_TX_P0_FLDMASK                                       0xff00
#define XTAL_FREQ_AUX_TX_P0_FLDMASK_POS                                   8
#define XTAL_FREQ_AUX_TX_P0_FLDMASK_LEN                                   8

#define REG_3670_AUX_TX_P0              (0x3670)
#define DPTX_GPIO_OEN_AUX_TX_P0_FLDMASK                                   0x7
#define DPTX_GPIO_OEN_AUX_TX_P0_FLDMASK_POS                               0
#define DPTX_GPIO_OEN_AUX_TX_P0_FLDMASK_LEN                               3

#define DPTX_GPIO_OUT_AUX_TX_P0_FLDMASK                                   0x38
#define DPTX_GPIO_OUT_AUX_TX_P0_FLDMASK_POS                               3
#define DPTX_GPIO_OUT_AUX_TX_P0_FLDMASK_LEN                               3

#define DPTX_GPIO_IN_AUX_TX_P0_FLDMASK                                    0x1c0
#define DPTX_GPIO_IN_AUX_TX_P0_FLDMASK_POS                                6
#define DPTX_GPIO_IN_AUX_TX_P0_FLDMASK_LEN                                3

#define AUX_IN_AUX_TX_P0_FLDMASK                                          0x200
#define AUX_IN_AUX_TX_P0_FLDMASK_POS                                      9
#define AUX_IN_AUX_TX_P0_FLDMASK_LEN                                      1

#define PD_AUX_RTERM_AUX_TX_P0_FLDMASK                                    0x400
#define PD_AUX_RTERM_AUX_TX_P0_FLDMASK_POS                                10
#define PD_AUX_RTERM_AUX_TX_P0_FLDMASK_LEN                                1

#define DPTX_GPIO_EN_AUX_TX_P0_FLDMASK                                    0x7000
#define DPTX_GPIO_EN_AUX_TX_P0_FLDMASK_POS                                12
#define DPTX_GPIO_EN_AUX_TX_P0_FLDMASK_LEN                                3

#define REG_3674_AUX_TX_P0              (0x3674)
#define AUXTX_ISEL_AUX_TX_P0_FLDMASK                                      0x1f
#define AUXTX_ISEL_AUX_TX_P0_FLDMASK_POS                                  0
#define AUXTX_ISEL_AUX_TX_P0_FLDMASK_LEN                                  5

#define AUXRX_VTH_AUX_TX_P0_FLDMASK                                       0x60
#define AUXRX_VTH_AUX_TX_P0_FLDMASK_POS                                   5
#define AUXRX_VTH_AUX_TX_P0_FLDMASK_LEN                                   2

#define EN_RXCM_BOOST_AUX_TX_P0_FLDMASK                                   0x80
#define EN_RXCM_BOOST_AUX_TX_P0_FLDMASK_POS                               7
#define EN_RXCM_BOOST_AUX_TX_P0_FLDMASK_LEN                               1

#define DPTX_AUX_R_CTRL_AUX_TX_P0_FLDMASK                                 0x1f00
#define DPTX_AUX_R_CTRL_AUX_TX_P0_FLDMASK_POS                             8
#define DPTX_AUX_R_CTRL_AUX_TX_P0_FLDMASK_LEN                             5

#define I2C_EN_AUXN_AUX_TX_P0_FLDMASK                                     0x2000
#define I2C_EN_AUXN_AUX_TX_P0_FLDMASK_POS                                 13
#define I2C_EN_AUXN_AUX_TX_P0_FLDMASK_LEN                                 1

#define I2C_EN_AUXP_AUX_TX_P0_FLDMASK                                     0x4000
#define I2C_EN_AUXP_AUX_TX_P0_FLDMASK_POS                                 14
#define I2C_EN_AUXP_AUX_TX_P0_FLDMASK_LEN                                 1

#define REG_3678_AUX_TX_P0              (0x3678)
#define TEST_AUXTX_AUX_TX_P0_FLDMASK                                      0xff00
#define TEST_AUXTX_AUX_TX_P0_FLDMASK_POS                                  8
#define TEST_AUXTX_AUX_TX_P0_FLDMASK_LEN                                  8

#define REG_367C_AUX_TX_P0              (0x367C)
#define DPTX_AUXRX_AUX_TX_P0_FLDMASK                                      0x4
#define DPTX_AUXRX_AUX_TX_P0_FLDMASK_POS                                  2
#define DPTX_AUXRX_AUX_TX_P0_FLDMASK_LEN                                  1

#define DPTX_AUXRX_VALID_AUX_TX_P0_FLDMASK                                0x8
#define DPTX_AUXRX_VALID_AUX_TX_P0_FLDMASK_POS                            3
#define DPTX_AUXRX_VALID_AUX_TX_P0_FLDMASK_LEN                            1

#define DPTX_AUXRX_WO_TH_AUX_TX_P0_FLDMASK                                0x10
#define DPTX_AUXRX_WO_TH_AUX_TX_P0_FLDMASK_POS                            4
#define DPTX_AUXRX_WO_TH_AUX_TX_P0_FLDMASK_LEN                            1

#define DPTX_AUXRX_L_TEST_AUX_TX_P0_FLDMASK                               0x20
#define DPTX_AUXRX_L_TEST_AUX_TX_P0_FLDMASK_POS                           5
#define DPTX_AUXRX_L_TEST_AUX_TX_P0_FLDMASK_LEN                           1

#define EN_AUXRX_AUX_TX_P0_FLDMASK                                        0x400
#define EN_AUXRX_AUX_TX_P0_FLDMASK_POS                                    10
#define EN_AUXRX_AUX_TX_P0_FLDMASK_LEN                                    1

#define EN_AUXTX_AUX_TX_P0_FLDMASK                                        0x800
#define EN_AUXTX_AUX_TX_P0_FLDMASK_POS                                    11
#define EN_AUXTX_AUX_TX_P0_FLDMASK_LEN                                    1

#define EN_AUX_AUX_TX_P0_FLDMASK                                          0x1000
#define EN_AUX_AUX_TX_P0_FLDMASK_POS                                      12
#define EN_AUX_AUX_TX_P0_FLDMASK_LEN                                      1

#define EN_5V_TOL_AUX_TX_P0_FLDMASK                                       0x2000
#define EN_5V_TOL_AUX_TX_P0_FLDMASK_POS                                   13
#define EN_5V_TOL_AUX_TX_P0_FLDMASK_LEN                                   1

#define AUXP_I_AUX_TX_P0_FLDMASK                                          0x4000
#define AUXP_I_AUX_TX_P0_FLDMASK_POS                                      14
#define AUXP_I_AUX_TX_P0_FLDMASK_LEN                                      1

#define AUXN_I_AUX_TX_P0_FLDMASK                                          0x8000
#define AUXN_I_AUX_TX_P0_FLDMASK_POS                                      15
#define AUXN_I_AUX_TX_P0_FLDMASK_LEN                                      1

#define REG_3680_AUX_TX_P0              (0x3680)
#define AUX_SWAP_TX_AUX_TX_P0_FLDMASK                                     0x1
#define AUX_SWAP_TX_AUX_TX_P0_FLDMASK_POS                                 0
#define AUX_SWAP_TX_AUX_TX_P0_FLDMASK_LEN                                 1

#define REG_3684_AUX_TX_P0              (0x3684)
#define TEST_IO_LOOPBK_AUX_TX_P0_FLDMASK                                  0x1f
#define TEST_IO_LOOPBK_AUX_TX_P0_FLDMASK_POS                              0
#define TEST_IO_LOOPBK_AUX_TX_P0_FLDMASK_LEN                              5

#define RO_IO_LOOPBKT_AUX_TX_P0_FLDMASK                                   0x300
#define RO_IO_LOOPBKT_AUX_TX_P0_FLDMASK_POS                               8
#define RO_IO_LOOPBKT_AUX_TX_P0_FLDMASK_LEN                               2

#define SEL_TCLK_AUX_TX_P0_FLDMASK                                        0x3000
#define SEL_TCLK_AUX_TX_P0_FLDMASK_POS                                    12
#define SEL_TCLK_AUX_TX_P0_FLDMASK_LEN                                    2

#define TESTEN_ASIO_AUX_TX_P0_FLDMASK                                     0x4000
#define TESTEN_ASIO_AUX_TX_P0_FLDMASK_POS                                 14
#define TESTEN_ASIO_AUX_TX_P0_FLDMASK_LEN                                 1

#define REG_3688_AUX_TX_P0              (0x3688)
#define TEST_AUXRX_VTH_AUX_TX_P0_FLDMASK                                  0x7
#define TEST_AUXRX_VTH_AUX_TX_P0_FLDMASK_POS                              0
#define TEST_AUXRX_VTH_AUX_TX_P0_FLDMASK_LEN                              3

#define REG_368C_AUX_TX_P0              (0x368C)
#define RX_FIFO_DONE_AUX_TX_P0_FLDMASK                                    0x1
#define RX_FIFO_DONE_AUX_TX_P0_FLDMASK_POS                                0
#define RX_FIFO_DONE_AUX_TX_P0_FLDMASK_LEN                                1

#define RX_FIFO_DONE_CLR_AUX_TX_P0_FLDMASK                                0x2
#define RX_FIFO_DONE_CLR_AUX_TX_P0_FLDMASK_POS                            1
#define RX_FIFO_DONE_CLR_AUX_TX_P0_FLDMASK_LEN                            1

#define TX_FIFO_DONE_AUX_TX_P0_FLDMASK                                    0x4
#define TX_FIFO_DONE_AUX_TX_P0_FLDMASK_POS                                2
#define TX_FIFO_DONE_AUX_TX_P0_FLDMASK_LEN                                1

#define TX_FIFO_DONE_CLR_AUX_TX_P0_FLDMASK                                0x8
#define TX_FIFO_DONE_CLR_AUX_TX_P0_FLDMASK_POS                            3
#define TX_FIFO_DONE_CLR_AUX_TX_P0_FLDMASK_LEN                            1

#define REG_3690_AUX_TX_P0              (0x3690)
#define DATA_LOW_CNT_THRD_AUX_TX_P0_FLDMASK                               0x7f
#define DATA_LOW_CNT_THRD_AUX_TX_P0_FLDMASK_POS                           0
#define DATA_LOW_CNT_THRD_AUX_TX_P0_FLDMASK_LEN                           7

#define RX_REPLY_COMPLETE_MODE_AUX_TX_P0_FLDMASK                          0x100
#define RX_REPLY_COMPLETE_MODE_AUX_TX_P0_FLDMASK_POS                      8
#define RX_REPLY_COMPLETE_MODE_AUX_TX_P0_FLDMASK_LEN                      1

#define REG_36C0_AUX_TX_P0              (0x36C0)
#define RX_GTC_VALUE_0_AUX_TX_P0_FLDMASK                                  0xffff
#define RX_GTC_VALUE_0_AUX_TX_P0_FLDMASK_POS                              0
#define RX_GTC_VALUE_0_AUX_TX_P0_FLDMASK_LEN                              16

#define REG_36C4_AUX_TX_P0              (0x36C4)
#define RX_GTC_VALUE_1_AUX_TX_P0_FLDMASK                                  0xffff
#define RX_GTC_VALUE_1_AUX_TX_P0_FLDMASK_POS                              0
#define RX_GTC_VALUE_1_AUX_TX_P0_FLDMASK_LEN                              16

#define REG_36C8_AUX_TX_P0              (0x36C8)
#define RX_GTC_MASTER_REQ_AUX_TX_P0_FLDMASK                               0x1
#define RX_GTC_MASTER_REQ_AUX_TX_P0_FLDMASK_POS                           0
#define RX_GTC_MASTER_REQ_AUX_TX_P0_FLDMASK_LEN                           1

#define TX_GTC_VALUE_PHASE_SKEW_EN_AUX_TX_P0_FLDMASK                      0x2
#define TX_GTC_VALUE_PHASE_SKEW_EN_AUX_TX_P0_FLDMASK_POS                  1
#define TX_GTC_VALUE_PHASE_SKEW_EN_AUX_TX_P0_FLDMASK_LEN                  1

#define RX_GTC_FREQ_LOCK_DONE_AUX_TX_P0_FLDMASK                           0x4
#define RX_GTC_FREQ_LOCK_DONE_AUX_TX_P0_FLDMASK_POS                       2
#define RX_GTC_FREQ_LOCK_DONE_AUX_TX_P0_FLDMASK_LEN                       1

#define REG_36CC_AUX_TX_P0              (0x36CC)
#define RX_GTC_PHASE_SKEW_OFFSET_AUX_TX_P0_FLDMASK                        0xffff
#define RX_GTC_PHASE_SKEW_OFFSET_AUX_TX_P0_FLDMASK_POS                    0
#define RX_GTC_PHASE_SKEW_OFFSET_AUX_TX_P0_FLDMASK_LEN                    16

#define REG_36D0_AUX_TX_P0              (0x36D0)
#define TX_GTC_VALUE_0_AUX_TX_P0_FLDMASK                                  0xffff
#define TX_GTC_VALUE_0_AUX_TX_P0_FLDMASK_POS                              0
#define TX_GTC_VALUE_0_AUX_TX_P0_FLDMASK_LEN                              16

#define REG_36D4_AUX_TX_P0              (0x36D4)
#define TX_GTC_VALUE_1_AUX_TX_P0_FLDMASK                                  0xffff
#define TX_GTC_VALUE_1_AUX_TX_P0_FLDMASK_POS                              0
#define TX_GTC_VALUE_1_AUX_TX_P0_FLDMASK_LEN                              16

#define REG_36D8_AUX_TX_P0              (0x36D8)
#define RX_GTC_VALUE_PHASE_SKEW_EN_AUX_TX_P0_FLDMASK                      0x1
#define RX_GTC_VALUE_PHASE_SKEW_EN_AUX_TX_P0_FLDMASK_POS                  0
#define RX_GTC_VALUE_PHASE_SKEW_EN_AUX_TX_P0_FLDMASK_LEN                  1

#define TX_GTC_FREQ_LOCK_DONE_AUX_TX_P0_FLDMASK                           0x2
#define TX_GTC_FREQ_LOCK_DONE_AUX_TX_P0_FLDMASK_POS                       1
#define TX_GTC_FREQ_LOCK_DONE_AUX_TX_P0_FLDMASK_LEN                       1

#define TX_GTC_VALUE_PHASE_ADJUST_EN_AUX_TX_P0_FLDMASK                    0x4
#define TX_GTC_VALUE_PHASE_ADJUST_EN_AUX_TX_P0_FLDMASK_POS                2
#define TX_GTC_VALUE_PHASE_ADJUST_EN_AUX_TX_P0_FLDMASK_LEN                1

#define REG_36DC_AUX_TX_P0              (0x36DC)
#define TX_GTC_PHASE_SKEW_OFFSET_AUX_TX_P0_FLDMASK                        0xffff
#define TX_GTC_PHASE_SKEW_OFFSET_AUX_TX_P0_FLDMASK_POS                    0
#define TX_GTC_PHASE_SKEW_OFFSET_AUX_TX_P0_FLDMASK_LEN                    16

#define REG_36E0_AUX_TX_P0              (0x36E0)
#define GTC_STATE_AUX_TX_P0_FLDMASK                                       0xf
#define GTC_STATE_AUX_TX_P0_FLDMASK_POS                                   0
#define GTC_STATE_AUX_TX_P0_FLDMASK_LEN                                   4

#define RX_MASTER_LOCK_ACCQUI_CHKTIME_AUX_TX_P0_FLDMASK                   0xf0
#define RX_MASTER_LOCK_ACCQUI_CHKTIME_AUX_TX_P0_FLDMASK_POS               4
#define RX_MASTER_LOCK_ACCQUI_CHKTIME_AUX_TX_P0_FLDMASK_LEN               4

#define FREQ_AUX_TX_P0_FLDMASK                                            0xff00
#define FREQ_AUX_TX_P0_FLDMASK_POS                                        8
#define FREQ_AUX_TX_P0_FLDMASK_LEN                                        8

#define REG_36E4_AUX_TX_P0              (0x36E4)
#define GTC_TX_1M_ADD_VAL_AUX_TX_P0_FLDMASK                               0x3ff
#define GTC_TX_1M_ADD_VAL_AUX_TX_P0_FLDMASK_POS                           0
#define GTC_TX_1M_ADD_VAL_AUX_TX_P0_FLDMASK_LEN                           10

#define GTC_TX_10M_ADD_VAL_AUX_TX_P0_FLDMASK                              0xf000
#define GTC_TX_10M_ADD_VAL_AUX_TX_P0_FLDMASK_POS                          12
#define GTC_TX_10M_ADD_VAL_AUX_TX_P0_FLDMASK_LEN                          4

#define REG_36E8_AUX_TX_P0              (0x36E8)
#define CHK_TX_PH_ADJUST_CHK_EN_AUX_TX_P0_FLDMASK                         0x1
#define CHK_TX_PH_ADJUST_CHK_EN_AUX_TX_P0_FLDMASK_POS                     0
#define CHK_TX_PH_ADJUST_CHK_EN_AUX_TX_P0_FLDMASK_LEN                     1

#define TX_SLAVE_WAIT_SKEW_EN_AUX_TX_P0_FLDMASK                           0x2
#define TX_SLAVE_WAIT_SKEW_EN_AUX_TX_P0_FLDMASK_POS                       1
#define TX_SLAVE_WAIT_SKEW_EN_AUX_TX_P0_FLDMASK_LEN                       1

#define GTC_SEND_RCV_EN_AUX_TX_P0_FLDMASK                                 0x4
#define GTC_SEND_RCV_EN_AUX_TX_P0_FLDMASK_POS                             2
#define GTC_SEND_RCV_EN_AUX_TX_P0_FLDMASK_LEN                             1

#define AUXTX_HW_ACCS_EN_AUX_TX_P0_FLDMASK                                0x8
#define AUXTX_HW_ACCS_EN_AUX_TX_P0_FLDMASK_POS                            3
#define AUXTX_HW_ACCS_EN_AUX_TX_P0_FLDMASK_LEN                            1

#define GTC_TX_MASTER_EN_AUX_TX_P0_FLDMASK                                0x10
#define GTC_TX_MASTER_EN_AUX_TX_P0_FLDMASK_POS                            4
#define GTC_TX_MASTER_EN_AUX_TX_P0_FLDMASK_LEN                            1

#define GTC_TX_SLAVE_EN_AUX_TX_P0_FLDMASK                                 0x20
#define GTC_TX_SLAVE_EN_AUX_TX_P0_FLDMASK_POS                             5
#define GTC_TX_SLAVE_EN_AUX_TX_P0_FLDMASK_LEN                             1

#define OFFSET_TRY_NUM_AUX_TX_P0_FLDMASK                                  0xf00
#define OFFSET_TRY_NUM_AUX_TX_P0_FLDMASK_POS                              8
#define OFFSET_TRY_NUM_AUX_TX_P0_FLDMASK_LEN                              4

#define HW_SW_ARBIT_AUX_TX_P0_FLDMASK                                     0xc000
#define HW_SW_ARBIT_AUX_TX_P0_FLDMASK_POS                                 14
#define HW_SW_ARBIT_AUX_TX_P0_FLDMASK_LEN                                 2

#define REG_36EC_AUX_TX_P0              (0x36EC)
#define GTC_DB_OPTION_AUX_TX_P0_FLDMASK                                   0x7
#define GTC_DB_OPTION_AUX_TX_P0_FLDMASK_POS                               0
#define GTC_DB_OPTION_AUX_TX_P0_FLDMASK_LEN                               3

#define TX_SLAVE_CHK_RX_LCK_EN_AUX_TX_P0_FLDMASK                          0x8
#define TX_SLAVE_CHK_RX_LCK_EN_AUX_TX_P0_FLDMASK_POS                      3
#define TX_SLAVE_CHK_RX_LCK_EN_AUX_TX_P0_FLDMASK_LEN                      1

#define GTC_PUL_DELAY_AUX_TX_P0_FLDMASK                                   0xff00
#define GTC_PUL_DELAY_AUX_TX_P0_FLDMASK_POS                               8
#define GTC_PUL_DELAY_AUX_TX_P0_FLDMASK_LEN                               8

#define REG_36F0_AUX_TX_P0              (0x36F0)
#define GTC_TX_LCK_ACQ_SEND_NUM_AUX_TX_P0_FLDMASK                         0x1f
#define GTC_TX_LCK_ACQ_SEND_NUM_AUX_TX_P0_FLDMASK_POS                     0
#define GTC_TX_LCK_ACQ_SEND_NUM_AUX_TX_P0_FLDMASK_LEN                     5

#define REG_3700_AUX_TX_P0              (0x3700)
#define AUX_PHYWAKE_MODE_AUX_TX_P0_FLDMASK                                0x1
#define AUX_PHYWAKE_MODE_AUX_TX_P0_FLDMASK_POS                            0
#define AUX_PHYWAKE_MODE_AUX_TX_P0_FLDMASK_LEN                            1

#define AUX_PHYWAKE_ONLY_AUX_TX_P0_FLDMASK                                0x2
#define AUX_PHYWAKE_ONLY_AUX_TX_P0_FLDMASK_POS                            1
#define AUX_PHYWAKE_ONLY_AUX_TX_P0_FLDMASK_LEN                            1

#define PHYWAKE_PRE_NUM_AUX_TX_P0_FLDMASK                                 0x70
#define PHYWAKE_PRE_NUM_AUX_TX_P0_FLDMASK_POS                             4
#define PHYWAKE_PRE_NUM_AUX_TX_P0_FLDMASK_LEN                             3

#define REG_3704_AUX_TX_P0              (0x3704)
#define AUX_PHYWAKE_ACK_RECV_COMPLETE_IRQ_AUX_TX_P0_FLDMASK               0x1
#define AUX_PHYWAKE_ACK_RECV_COMPLETE_IRQ_AUX_TX_P0_FLDMASK_POS           0
#define AUX_PHYWAKE_ACK_RECV_COMPLETE_IRQ_AUX_TX_P0_FLDMASK_LEN           1

#define AUX_TX_FIFO_WRITE_DATA_NEW_MODE_TOGGLE_AUX_TX_P0_FLDMASK          0x2
#define AUX_TX_FIFO_WRITE_DATA_NEW_MODE_TOGGLE_AUX_TX_P0_FLDMASK_POS      1
#define AUX_TX_FIFO_WRITE_DATA_NEW_MODE_TOGGLE_AUX_TX_P0_FLDMASK_LEN      1

#define AUX_TX_FIFO_NEW_MODE_EN_AUX_TX_P0_FLDMASK                         0x4
#define AUX_TX_FIFO_NEW_MODE_EN_AUX_TX_P0_FLDMASK_POS                     2
#define AUX_TX_FIFO_NEW_MODE_EN_AUX_TX_P0_FLDMASK_LEN                     1

#define REG_3708_AUX_TX_P0              (0x3708)
#define AUX_TX_FIFO_WRITE_DATA_BYTE0_AUX_TX_P0_FLDMASK                    0xff
#define AUX_TX_FIFO_WRITE_DATA_BYTE0_AUX_TX_P0_FLDMASK_POS                0
#define AUX_TX_FIFO_WRITE_DATA_BYTE0_AUX_TX_P0_FLDMASK_LEN                8

#define AUX_TX_FIFO_WRITE_DATA_BYTE1_AUX_TX_P0_FLDMASK                    0xff00
#define AUX_TX_FIFO_WRITE_DATA_BYTE1_AUX_TX_P0_FLDMASK_POS                8
#define AUX_TX_FIFO_WRITE_DATA_BYTE1_AUX_TX_P0_FLDMASK_LEN                8

#define REG_370C_AUX_TX_P0              (0x370C)
#define AUX_TX_FIFO_WRITE_DATA_BYTE2_AUX_TX_P0_FLDMASK                    0xff
#define AUX_TX_FIFO_WRITE_DATA_BYTE2_AUX_TX_P0_FLDMASK_POS                0
#define AUX_TX_FIFO_WRITE_DATA_BYTE2_AUX_TX_P0_FLDMASK_LEN                8

#define AUX_TX_FIFO_WRITE_DATA_BYTE3_AUX_TX_P0_FLDMASK                    0xff00
#define AUX_TX_FIFO_WRITE_DATA_BYTE3_AUX_TX_P0_FLDMASK_POS                8
#define AUX_TX_FIFO_WRITE_DATA_BYTE3_AUX_TX_P0_FLDMASK_LEN                8

#define REG_3710_AUX_TX_P0              (0x3710)
#define AUX_TX_FIFO_WRITE_DATA_BYTE4_AUX_TX_P0_FLDMASK                    0xff
#define AUX_TX_FIFO_WRITE_DATA_BYTE4_AUX_TX_P0_FLDMASK_POS                0
#define AUX_TX_FIFO_WRITE_DATA_BYTE4_AUX_TX_P0_FLDMASK_LEN                8

#define AUX_TX_FIFO_WRITE_DATA_BYTE5_AUX_TX_P0_FLDMASK                    0xff00
#define AUX_TX_FIFO_WRITE_DATA_BYTE5_AUX_TX_P0_FLDMASK_POS                8
#define AUX_TX_FIFO_WRITE_DATA_BYTE5_AUX_TX_P0_FLDMASK_LEN                8

#define REG_3714_AUX_TX_P0              (0x3714)
#define AUX_TX_FIFO_WRITE_DATA_BYTE6_AUX_TX_P0_FLDMASK                    0xff
#define AUX_TX_FIFO_WRITE_DATA_BYTE6_AUX_TX_P0_FLDMASK_POS                0
#define AUX_TX_FIFO_WRITE_DATA_BYTE6_AUX_TX_P0_FLDMASK_LEN                8

#define AUX_TX_FIFO_WRITE_DATA_BYTE7_AUX_TX_P0_FLDMASK                    0xff00
#define AUX_TX_FIFO_WRITE_DATA_BYTE7_AUX_TX_P0_FLDMASK_POS                8
#define AUX_TX_FIFO_WRITE_DATA_BYTE7_AUX_TX_P0_FLDMASK_LEN                8

#define REG_3718_AUX_TX_P0              (0x3718)
#define AUX_TX_FIFO_WRITE_DATA_BYTE8_AUX_TX_P0_FLDMASK                    0xff
#define AUX_TX_FIFO_WRITE_DATA_BYTE8_AUX_TX_P0_FLDMASK_POS                0
#define AUX_TX_FIFO_WRITE_DATA_BYTE8_AUX_TX_P0_FLDMASK_LEN                8

#define AUX_TX_FIFO_WRITE_DATA_BYTE9_AUX_TX_P0_FLDMASK                    0xff00
#define AUX_TX_FIFO_WRITE_DATA_BYTE9_AUX_TX_P0_FLDMASK_POS                8
#define AUX_TX_FIFO_WRITE_DATA_BYTE9_AUX_TX_P0_FLDMASK_LEN                8

#define REG_371C_AUX_TX_P0              (0x371C)
#define AUX_TX_FIFO_WRITE_DATA_BYTE10_AUX_TX_P0_FLDMASK                   0xff
#define AUX_TX_FIFO_WRITE_DATA_BYTE10_AUX_TX_P0_FLDMASK_POS               0
#define AUX_TX_FIFO_WRITE_DATA_BYTE10_AUX_TX_P0_FLDMASK_LEN               8

#define AUX_TX_FIFO_WRITE_DATA_BYTE11_AUX_TX_P0_FLDMASK                   0xff00
#define AUX_TX_FIFO_WRITE_DATA_BYTE11_AUX_TX_P0_FLDMASK_POS               8
#define AUX_TX_FIFO_WRITE_DATA_BYTE11_AUX_TX_P0_FLDMASK_LEN               8

#define REG_3720_AUX_TX_P0              (0x3720)
#define AUX_TX_FIFO_WRITE_DATA_BYTE12_AUX_TX_P0_FLDMASK                   0xff
#define AUX_TX_FIFO_WRITE_DATA_BYTE12_AUX_TX_P0_FLDMASK_POS               0
#define AUX_TX_FIFO_WRITE_DATA_BYTE12_AUX_TX_P0_FLDMASK_LEN               8

#define AUX_TX_FIFO_WRITE_DATA_BYTE13_AUX_TX_P0_FLDMASK                   0xff00
#define AUX_TX_FIFO_WRITE_DATA_BYTE13_AUX_TX_P0_FLDMASK_POS               8
#define AUX_TX_FIFO_WRITE_DATA_BYTE13_AUX_TX_P0_FLDMASK_LEN               8

#define REG_3724_AUX_TX_P0              (0x3724)
#define AUX_TX_FIFO_WRITE_DATA_BYTE14_AUX_TX_P0_FLDMASK                   0xff
#define AUX_TX_FIFO_WRITE_DATA_BYTE14_AUX_TX_P0_FLDMASK_POS               0
#define AUX_TX_FIFO_WRITE_DATA_BYTE14_AUX_TX_P0_FLDMASK_LEN               8

#define AUX_TX_FIFO_WRITE_DATA_BYTE15_AUX_TX_P0_FLDMASK                   0xff00
#define AUX_TX_FIFO_WRITE_DATA_BYTE15_AUX_TX_P0_FLDMASK_POS               8
#define AUX_TX_FIFO_WRITE_DATA_BYTE15_AUX_TX_P0_FLDMASK_LEN               8

#define REG_3740_AUX_TX_P0              (0x3740)
#define HPD_OEN_AUX_TX_P0_FLDMASK                                         0x1
#define HPD_OEN_AUX_TX_P0_FLDMASK_POS                                     0
#define HPD_OEN_AUX_TX_P0_FLDMASK_LEN                                     1

#define HPD_I_AUX_TX_P0_FLDMASK                                           0x2
#define HPD_I_AUX_TX_P0_FLDMASK_POS                                       1
#define HPD_I_AUX_TX_P0_FLDMASK_LEN                                       1

#define REG_3744_AUX_TX_P0              (0x3744)
#define TEST_AUXRX_AUX_TX_P0_FLDMASK                                      0xffff
#define TEST_AUXRX_AUX_TX_P0_FLDMASK_POS                                  0
#define TEST_AUXRX_AUX_TX_P0_FLDMASK_LEN                                  16

#define REG_3748_AUX_TX_P0              (0x3748)
#define CK_XTAL_AUX_TX_P0_FLDMASK                                         0x1
#define CK_XTAL_AUX_TX_P0_FLDMASK_POS                                     0
#define CK_XTAL_AUX_TX_P0_FLDMASK_LEN                                     1

#define EN_FT_MUX_AUX_TX_P0_FLDMASK                                       0x2
#define EN_FT_MUX_AUX_TX_P0_FLDMASK_POS                                   1
#define EN_FT_MUX_AUX_TX_P0_FLDMASK_LEN                                   1

#define EN_GPIO_AUX_TX_P0_FLDMASK                                         0x4
#define EN_GPIO_AUX_TX_P0_FLDMASK_POS                                     2
#define EN_GPIO_AUX_TX_P0_FLDMASK_LEN                                     1

#define EN_HBR3_AUX_TX_P0_FLDMASK                                         0x8
#define EN_HBR3_AUX_TX_P0_FLDMASK_POS                                     3
#define EN_HBR3_AUX_TX_P0_FLDMASK_LEN                                     1

#define PD_NGATE_OV_AUX_TX_P0_FLDMASK                                     0x10
#define PD_NGATE_OV_AUX_TX_P0_FLDMASK_POS                                 4
#define PD_NGATE_OV_AUX_TX_P0_FLDMASK_LEN                                 1

#define PD_NGATE_OVEN_AUX_TX_P0_FLDMASK                                   0x20
#define PD_NGATE_OVEN_AUX_TX_P0_FLDMASK_POS                               5
#define PD_NGATE_OVEN_AUX_TX_P0_FLDMASK_LEN                               1

#define PD_VCM_OP_AUX_TX_P0_FLDMASK                                       0x40
#define PD_VCM_OP_AUX_TX_P0_FLDMASK_POS                                   6
#define PD_VCM_OP_AUX_TX_P0_FLDMASK_LEN                                   1

#define CK_XTAL_SW_AUX_TX_P0_FLDMASK                                      0x80
#define CK_XTAL_SW_AUX_TX_P0_FLDMASK_POS                                  7
#define CK_XTAL_SW_AUX_TX_P0_FLDMASK_LEN                                  1

#define SEL_FTMUX_AUX_TX_P0_FLDMASK                                       0x300
#define SEL_FTMUX_AUX_TX_P0_FLDMASK_POS                                   8
#define SEL_FTMUX_AUX_TX_P0_FLDMASK_LEN                                   2

#define GTC_EN_AUX_TX_P0_FLDMASK                                          0x400
#define GTC_EN_AUX_TX_P0_FLDMASK_POS                                      10
#define GTC_EN_AUX_TX_P0_FLDMASK_LEN                                      1

#define GTC_DATA_IN_MODE_AUX_TX_P0_FLDMASK                                0x800
#define GTC_DATA_IN_MODE_AUX_TX_P0_FLDMASK_POS                            11
#define GTC_DATA_IN_MODE_AUX_TX_P0_FLDMASK_LEN                            1

#define REG_374C_AUX_TX_P0              (0x374C)
#define AUX_VALID_DB_TH_AUX_TX_P0_FLDMASK                                 0xf
#define AUX_VALID_DB_TH_AUX_TX_P0_FLDMASK_POS                             0
#define AUX_VALID_DB_TH_AUX_TX_P0_FLDMASK_LEN                             4

#define CLK_AUX_MUX_VALID_EN_AUX_TX_P0_FLDMASK                            0x100
#define CLK_AUX_MUX_VALID_EN_AUX_TX_P0_FLDMASK_POS                        8
#define CLK_AUX_MUX_VALID_EN_AUX_TX_P0_FLDMASK_LEN                        1

#define CLK_AUX_MUX_VALID_INV_AUX_TX_P0_FLDMASK                           0x200
#define CLK_AUX_MUX_VALID_INV_AUX_TX_P0_FLDMASK_POS                       9
#define CLK_AUX_MUX_VALID_INV_AUX_TX_P0_FLDMASK_LEN                       1

#define CLK_AUX_MUX_VALID_SEL_AUX_TX_P0_FLDMASK                           0xc00
#define CLK_AUX_MUX_VALID_SEL_AUX_TX_P0_FLDMASK_POS                       10
#define CLK_AUX_MUX_VALID_SEL_AUX_TX_P0_FLDMASK_LEN                       2

#define CLK_AUX_MUX_DATA_EN_AUX_TX_P0_FLDMASK                             0x1000
#define CLK_AUX_MUX_DATA_EN_AUX_TX_P0_FLDMASK_POS                         12
#define CLK_AUX_MUX_DATA_EN_AUX_TX_P0_FLDMASK_LEN                         1

#define CLK_AUX_MUX_DATA_INV_AUX_TX_P0_FLDMASK                            0x2000
#define CLK_AUX_MUX_DATA_INV_AUX_TX_P0_FLDMASK_POS                        13
#define CLK_AUX_MUX_DATA_INV_AUX_TX_P0_FLDMASK_LEN                        1

#define CLK_AUX_MUX_DATA_SEL_AUX_TX_P0_FLDMASK                            0xc000
#define CLK_AUX_MUX_DATA_SEL_AUX_TX_P0_FLDMASK_POS                        14
#define CLK_AUX_MUX_DATA_SEL_AUX_TX_P0_FLDMASK_LEN                        2

#define REG_3780_AUX_TX_P0              (0x3780)
#define AUX_RX_FIFO_DATA0_AUX_TX_P0_FLDMASK                               0xff
#define AUX_RX_FIFO_DATA0_AUX_TX_P0_FLDMASK_POS                           0
#define AUX_RX_FIFO_DATA0_AUX_TX_P0_FLDMASK_LEN                           8

#define AUX_RX_FIFO_DATA1_AUX_TX_P0_FLDMASK                               0xff00
#define AUX_RX_FIFO_DATA1_AUX_TX_P0_FLDMASK_POS                           8
#define AUX_RX_FIFO_DATA1_AUX_TX_P0_FLDMASK_LEN                           8

#define REG_3784_AUX_TX_P0              (0x3784)
#define AUX_RX_FIFO_DATA2_AUX_TX_P0_FLDMASK                               0xff
#define AUX_RX_FIFO_DATA2_AUX_TX_P0_FLDMASK_POS                           0
#define AUX_RX_FIFO_DATA2_AUX_TX_P0_FLDMASK_LEN                           8

#define AUX_RX_FIFO_DATA3_AUX_TX_P0_FLDMASK                               0xff00
#define AUX_RX_FIFO_DATA3_AUX_TX_P0_FLDMASK_POS                           8
#define AUX_RX_FIFO_DATA3_AUX_TX_P0_FLDMASK_LEN                           8

#define REG_3788_AUX_TX_P0              (0x3788)
#define AUX_RX_FIFO_DATA4_AUX_TX_P0_FLDMASK                               0xff
#define AUX_RX_FIFO_DATA4_AUX_TX_P0_FLDMASK_POS                           0
#define AUX_RX_FIFO_DATA4_AUX_TX_P0_FLDMASK_LEN                           8

#define AUX_RX_FIFO_DATA5_AUX_TX_P0_FLDMASK                               0xff00
#define AUX_RX_FIFO_DATA5_AUX_TX_P0_FLDMASK_POS                           8
#define AUX_RX_FIFO_DATA5_AUX_TX_P0_FLDMASK_LEN                           8

#define REG_378C_AUX_TX_P0              (0x378C)
#define AUX_RX_FIFO_DATA6_AUX_TX_P0_FLDMASK                               0xff
#define AUX_RX_FIFO_DATA6_AUX_TX_P0_FLDMASK_POS                           0
#define AUX_RX_FIFO_DATA6_AUX_TX_P0_FLDMASK_LEN                           8

#define AUX_RX_FIFO_DATA7_AUX_TX_P0_FLDMASK                               0xff00
#define AUX_RX_FIFO_DATA7_AUX_TX_P0_FLDMASK_POS                           8
#define AUX_RX_FIFO_DATA7_AUX_TX_P0_FLDMASK_LEN                           8

#define REG_3790_AUX_TX_P0              (0x3790)
#define AUX_RX_FIFO_DATA8_AUX_TX_P0_FLDMASK                               0xff
#define AUX_RX_FIFO_DATA8_AUX_TX_P0_FLDMASK_POS                           0
#define AUX_RX_FIFO_DATA8_AUX_TX_P0_FLDMASK_LEN                           8

#define AUX_RX_FIFO_DATA9_AUX_TX_P0_FLDMASK                               0xff00
#define AUX_RX_FIFO_DATA9_AUX_TX_P0_FLDMASK_POS                           8
#define AUX_RX_FIFO_DATA9_AUX_TX_P0_FLDMASK_LEN                           8

#define REG_3794_AUX_TX_P0              (0x3794)
#define AUX_RX_FIFO_DATA10_AUX_TX_P0_FLDMASK                              0xff
#define AUX_RX_FIFO_DATA10_AUX_TX_P0_FLDMASK_POS                          0
#define AUX_RX_FIFO_DATA10_AUX_TX_P0_FLDMASK_LEN                          8

#define AUX_RX_FIFO_DATA11_AUX_TX_P0_FLDMASK                              0xff00
#define AUX_RX_FIFO_DATA11_AUX_TX_P0_FLDMASK_POS                          8
#define AUX_RX_FIFO_DATA11_AUX_TX_P0_FLDMASK_LEN                          8

#define REG_3798_AUX_TX_P0              (0x3798)
#define AUX_RX_FIFO_DATA12_AUX_TX_P0_FLDMASK                              0xff
#define AUX_RX_FIFO_DATA12_AUX_TX_P0_FLDMASK_POS                          0
#define AUX_RX_FIFO_DATA12_AUX_TX_P0_FLDMASK_LEN                          8

#define AUX_RX_FIFO_DATA13_AUX_TX_P0_FLDMASK                              0xff00
#define AUX_RX_FIFO_DATA13_AUX_TX_P0_FLDMASK_POS                          8
#define AUX_RX_FIFO_DATA13_AUX_TX_P0_FLDMASK_LEN                          8

#define REG_379C_AUX_TX_P0              (0x379C)
#define AUX_RX_FIFO_DATA14_AUX_TX_P0_FLDMASK                              0xff
#define AUX_RX_FIFO_DATA14_AUX_TX_P0_FLDMASK_POS                          0
#define AUX_RX_FIFO_DATA14_AUX_TX_P0_FLDMASK_LEN                          8

#define AUX_RX_FIFO_DATA15_AUX_TX_P0_FLDMASK                              0xff00
#define AUX_RX_FIFO_DATA15_AUX_TX_P0_FLDMASK_POS                          8
#define AUX_RX_FIFO_DATA15_AUX_TX_P0_FLDMASK_LEN                          8

#define REG_37C0_AUX_TX_P0              (0x37C0)
#define AUX_DRV_EN_TIME_THRD_AUX_TX_P0_FLDMASK                            0x1f
#define AUX_DRV_EN_TIME_THRD_AUX_TX_P0_FLDMASK_POS                        0
#define AUX_DRV_EN_TIME_THRD_AUX_TX_P0_FLDMASK_LEN                        5

#define AUX_DRV_DIS_TIME_THRD_AUX_TX_P0_FLDMASK                           0x1f00
#define AUX_DRV_DIS_TIME_THRD_AUX_TX_P0_FLDMASK_POS                       8
#define AUX_DRV_DIS_TIME_THRD_AUX_TX_P0_FLDMASK_LEN                       5

#define REG_37C4_AUX_TX_P0              (0x37C4)
#define AUX_WAIT_TRANSFER_TIME_THRD_AUX_TX_P0_FLDMASK                     0xff
#define AUX_WAIT_TRANSFER_TIME_THRD_AUX_TX_P0_FLDMASK_POS                 0
#define AUX_WAIT_TRANSFER_TIME_THRD_AUX_TX_P0_FLDMASK_LEN                 8

#define AUX_WAIT_RECEIVE_TIME_THRD_AUX_TX_P0_FLDMASK                      0xff00
#define AUX_WAIT_RECEIVE_TIME_THRD_AUX_TX_P0_FLDMASK_POS                  8
#define AUX_WAIT_RECEIVE_TIME_THRD_AUX_TX_P0_FLDMASK_LEN                  8

#define REG_37C8_AUX_TX_P0              (0x37C8)
#define MTK_ATOP_EN_AUX_TX_P0_FLDMASK                                     0x1
#define MTK_ATOP_EN_AUX_TX_P0_FLDMASK_POS                                 0
#define MTK_ATOP_EN_AUX_TX_P0_FLDMASK_LEN                                 1

#define DP_TX_TOP_APB_WSTRB              (TOP_OFFSET + 0x10)
#define APB_WSTRB_FLDMASK                                      0xf
#define APB_WSTRB_FLDMASK_POS                                  0
#define APB_WSTRB_FLDMASK_LEN                                  4

#define APB_WSTRB_EN_FLDMASK                                   0x10
#define APB_WSTRB_EN_FLDMASK_POS                               4
#define APB_WSTRB_EN_FLDMASK_LEN                               1


#endif /*_MTK_DP_REG_H_*/
