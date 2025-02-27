/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2014 MediaTek Inc.
 * Author: Jie Qiu <jie.qiu@mediatek.com>
 */
#ifndef __MTK_DPI_REGS_H
#define __MTK_DPI_REGS_H

#define DPI_EN				0x00
#define EN					BIT(0)

#define DPI_RET				0x04
#define RST					BIT(0)

#define DPI_INTEN			0x08
#define INT_VSYNC_EN		BIT(0)
#define INT_VDE_EN			BIT(1)
#define INT_UNDERFLOW_EN	BIT(2)

#define DPI_INTSTA			0x0C
#define INT_VSYNC_STA		BIT(0)
#define INT_VDE_STA			BIT(1)
#define INT_UNDERFLOW_STA	BIT(2)

#define DPI_CON				0x10
#define BG_ENABLE			BIT(0)
#define IN_RB_SWAP			BIT(1)
#define INTL_EN				BIT(2)
#define TDFP_EN				BIT(3)
#define CLPF_EN				BIT(4)
#define YUV422_EN			BIT(5)
#define CSC_ENABLE			BIT(6)
#define R601_SEL			BIT(7)
#define EMBSYNC_EN			BIT(8)
#define VS_LODD_EN			BIT(16)
#define VS_LEVEN_EN			BIT(17)
#define VS_RODD_EN			BIT(18)
#define VS_REVEN			BIT(19)
#define FAKE_DE_LODD		BIT(20)
#define FAKE_DE_LEVEN		BIT(21)
#define FAKE_DE_RODD		BIT(22)
#define FAKE_DE_REVEN		BIT(23)
#define DPINTF_YUV422_EN	BIT(24)
#define DPINTF_CSC_ENABLE	BIT(26)
#define DPINTF_INPUT_2P_EN	BIT(29)

#define DPI_OUTPUT_SETTING	0x14
#define CH_SWAP				0
#define DPINTF_CH_SWAP		1
#define CH_SWAP_MASK		(0x7 << 0)
#define SWAP_RGB			0x00
#define SWAP_GBR			0x01
#define SWAP_BRG			0x02
#define SWAP_RBG			0x03
#define SWAP_GRB			0x04
#define SWAP_BGR			0x05
#define BIT_SWAP			BIT(3)
#define B_MASK				BIT(4)
#define G_MASK				BIT(5)
#define R_MASK				BIT(6)
#define DE_MASK				BIT(8)
#define HS_MASK				BIT(9)
#define VS_MASK				BIT(10)
#define DE_POL				BIT(12)
#define HSYNC_POL			BIT(13)
#define VSYNC_POL			BIT(14)
#define CK_POL				BIT(15)
#define OEN_OFF				BIT(16)
#define EDGE_SEL			BIT(17)
#define OUT_BIT				18
#define OUT_BIT_MASK		(0x3 << 18)
#define OUT_BIT_8			0x00
#define OUT_BIT_10			0x01
#define OUT_BIT_12			0x02
#define OUT_BIT_16			0x03
#define YC_MAP				20
#define YC_MAP_MASK			(0x7 << 20)
#define YC_MAP_RGB			0x00
#define YC_MAP_CYCY			0x04
#define YC_MAP_YCYC			0x05
#define YC_MAP_CY			0x06
#define YC_MAP_YC			0x07

#define DPI_SIZE			0x18
#define HSIZE				0
#define HSIZE_MASK			(0x1fff << 0)
#define DPINTF_HSIZE_MASK	(0xffff << 0)
#define VSIZE				16
#define VSIZE_MASK			(0x1fff << 16)
#define DPINTF_VSIZE_MASK	(0xffff << 16)

#define DPI_DDR_SETTING		0x1c
#define DDR_EN				BIT(0)
#define DDDR_SEL			BIT(1)
#define DDR_4PHASE			BIT(2)
#define DDR_WIDTH			(0x3 << 4)
#define DDR_PAD_MODE		(0x1 << 8)

#define DPI_TGEN_HWIDTH		0x20
#define HPW					0
#define HPW_MASK			(0xfff << 0)
#define DPINTF_HPW_MASK		(0xffff << 0)

#define DPI_TGEN_HPORCH		0x24
#define HBP					0
#define HBP_MASK			(0xfff << 0)
#define DPINTF_HBP_MASK		(0xffff << 0)
#define HFP					16
#define HFP_MASK			(0xfff << 16)
#define DPINTF_HFP_MASK		(0xffff << 16)

#define DPI_TGEN_VWIDTH		0x28
#define DPI_TGEN_VPORCH		0x2c

#define VSYNC_WIDTH_SHIFT	0
#define VSYNC_WIDTH_MASK			(0xfff << 0)
#define DPINTF_VSYNC_WIDTH_MASK		(0xffff << 0)
#define VSYNC_HALF_LINE_SHIFT		16
#define VSYNC_HALF_LINE_MASK		BIT(16)
#define VSYNC_BACK_PORCH_SHIFT		0
#define VSYNC_BACK_PORCH_MASK		(0xfff << 0)
#define DPINTF_VSYNC_BACK_PORCH_MASK	(0xffff << 0)
#define VSYNC_FRONT_PORCH_SHIFT		16
#define VSYNC_FRONT_PORCH_MASK		(0xfff << 16)
#define DPINTF_VSYNC_FRONT_PORCH_MASK	(0xffff << 16)

#define DPI_BG_HCNTL		0x30
#define BG_RIGHT			(0x1fff << 0)
#define BG_LEFT				(0x1fff << 16)

#define DPI_BG_VCNTL		0x34
#define BG_BOT				(0x1fff << 0)
#define BG_TOP				(0x1fff << 16)

#define DPI_BG_COLOR		0x38
#define BG_B				(0xf << 0)
#define BG_G				(0xf << 8)
#define BG_R				(0xf << 16)

#define DPI_FIFO_CTL		0x3c
#define FIFO_VALID_SET		(0x1f << 0)
#define FIFO_RST_SEL		(0x1 << 8)

#define DPI_STATUS			0x40
#define VCOUNTER			(0x1fff << 0)
#define DPI_BUSY			BIT(16)
#define OUTEN				BIT(17)
#define FIELD				BIT(20)
#define TDLR				BIT(21)

#define DPI_TMODE			0x44
#define DPI_OEN_ON			BIT(0)

#define DPI_CHECKSUM		0x48
#define DPI_CHECKSUM_MASK		(0xffffff << 0)
#define DPI_CHECKSUM_READY		BIT(30)
#define DPI_CHECKSUM_EN			BIT(31)

#define DPI_DUMMY			0x50
#define DPI_DUMMY_MASK			(0xffffffff << 0)

#define DPI_YUV				0x54
#define DPI_YUV_EN			BIT(0)
#define DPI_YUV422_EN		BIT(2)

#define DPI_TGEN_VWIDTH_LEVEN	0x68
#define DPI_TGEN_VPORCH_LEVEN	0x6c
#define DPI_TGEN_VWIDTH_RODD	0x70
#define DPI_TGEN_VPORCH_RODD	0x74
#define DPI_TGEN_VWIDTH_REVEN	0x78
#define DPI_TGEN_VPORCH_REVEN	0x7c

#define DPI_ESAV_VTIMING_LODD	0x80
#define ESAV_VOFST_LODD			(0xfff << 0)
#define ESAV_VWID_LODD			(0xfff << 16)

#define DPI_ESAV_VTIMING_LEVEN	0x84
#define ESAV_VOFST_LEVEN		(0xFFF << 0)
#define ESAV_VWID_LEVEN			(0xFFF << 16)

#define DPI_ESAV_VTIMING_RODD	0x88
#define ESAV_VOFST_RODD			(0xfff << 0)
#define ESAV_VWID_RODD			(0xfff << 16)

#define DPI_ESAV_VTIMING_REVEN	0x8c
#define ESAV_VOFST_REVEN		(0xfff << 0)
#define ESAV_VWID_REVEN			(0xfff << 16)

#define DPI_ESAV_FTIMING	0x90
#define ESAV_FOFST_ODD			(0xfff << 0)
#define ESAV_FOFST_EVEN			(0xfff << 16)

#define DPI_CLPF_SETTING	0x94
#define CLPF_TYPE			(0x3 << 0)
#define ROUND_EN			BIT(4)

#define DPI_Y_LIMIT			0x98
#define Y_LIMINT_BOT		0
#define Y_LIMINT_BOT_MASK		(0xfff << 0)
#define Y_LIMINT_TOP			16
#define Y_LIMINT_TOP_MASK		(0xfff << 16)

#define DPI_C_LIMIT			0x9c
#define C_LIMIT_BOT			0
#define C_LIMIT_BOT_MASK		(0xfff << 0)
#define C_LIMIT_TOP			16
#define C_LIMIT_TOP_MASK		(0xfff << 16)

#define DPI_YUV422_SETTING	0xa0
#define UV_SWAP				BIT(0)
#define CR_DELSEL			BIT(4)
#define CB_DELSEL			BIT(5)
#define Y_DELSEL			BIT(6)
#define DE_DELSEL			BIT(7)

#define DPI_EMBSYNC_SETTING	0xa4
#define EMBSYNC_R_CR_EN			BIT(0)
#define EMPSYNC_G_Y_EN			BIT(1)
#define EMPSYNC_B_CB_EN			BIT(2)
#define ESAV_F_INV			BIT(4)
#define ESAV_V_INV			BIT(5)
#define ESAV_H_INV			BIT(6)
#define ESAV_CODE_MAN			BIT(8)
#define VS_OUT_SEL			(0x7 << 12)

#define DPI_ESAV_CODE_SET0	0xa8
#define ESAV_CODE0			(0xfff << 0)
#define ESAV_CODE1			(0xfff << 16)

#define DPI_ESAV_CODE_SET1	0xac
#define ESAV_CODE2			(0xfff << 0)
#define ESAV_CODE3_MSB		BIT(16)

#define EDGE_SEL_EN			BIT(5)
#define H_FRE_2N			BIT(25)

#define DPI_MATRIX_SET		0x54
#define INT_MATRIX_SEL_MASK		GENMASK(7, 4)

#define MATRIX_SEL_RGB_TO_JPEG		0
#define MATRIX_SEL_RGB_TO_BT601		2

#define DPI_BUF_CON0		0x0210
#define BUF_BUF_EN			BIT(0)
#define BUF_BUF_FIFO_UNDERFLOW_DONT_BLOCK	BIT(4)

#define DPI_BUF_RW_TIMES	0x0220
#define DPI_BUF_SODI_HIGH	0x0224
#define DPI_BUF_SODI_LOW	0x0228

#define DPI_CONFIG_1TNP		0x0250
#define DPI_CONFIG_1T1P		0x00
#define DPI_CONFIG_1T2P		BIT(1)
#define DPI_CONFIG_1T4P		BIT(2)
#define DPI_CONFIG_1TNP_MASK		GENMASK(3, 0)

#define DP_PATTERN_CTRL0				0x0f00
#define DP_PATTERN_COLOR_BAR			BIT(6)
#define DP_PATTERN_EN					BIT(0)

#define dvo_interrupt_en				0x08
#define dvo_interrupt_ext_tg_vde_end_en	BIT(16)

#define dvo_con				0x10
#define dvo_intl_en			BIT(0)

#define dvo_output_set		0x18
#define dvo_out_np_sel		0
#define dvo_out_np_sel_mask	(0x3 << 0)
#define dvo_out_bit			2
#define dvo_out_bit_mask	(0x3 << 2)
#define dvo_ch_swap			5
#define dvo_ch_swap_mask	(0x7 << 5)

#define dvo_src_size		0x20
#define dvo_src_hsize		0
#define dvo_src_hsize_mask	(0xFFFF << 0)
#define dvo_src_vsize		16

#define dvo_pic_size		0x24
#define dvo_pic_hsize		0
#define dvo_pic_vsize		16

#define dvo_out_hsize		0x28
#define dvo_hsize_mask		(0xFFFF << 0)

#define dvo_tgen_h0			0x50
#define dvo_hfp				0
#define dvo_hfp_mask		(0xFFFF << 0)
#define dvo_hsync			16

#define dvo_tgen_h1			0x54
#define dvo_hsync2act		0
#define dvo_hact			16

#define dvo_tgen_v0			0x58
#define dvo_vfp				0
#define dvo_vsync			16

#define dvo_tgen_v1			0x5C
#define dvo_vsync2act		0
#define dvo_vact			16

#define dvo_tgen_infoq_latency			0x80
#define dvo_infoq_start_latency_mask	(0xFFFF << 0)
#define dvo_infoq_end_latency_mask		(0xFFFF << 16)

#define dvo_matrix_set					0x140
#define dvo_csc_en						BIT(0)
#define dvo_int_mtx_sel_mask			GENMASK(8, 4)

#define dvo_yuv422_set					0x170
#define dvo_yuv422_en					BIT(0)
#define dvo_crycb_map					BIT(8)

#define dvo_shadow_ctrl					0x190
#define dvo_force_commit				BIT(0)
#define dvo_bypass_shadow				BIT(1)

#define dvo_buf_con0					0x220
#define dvo_disp_buf_en					BIT(0)
#define dvo_fifo_underflow_done_block	BIT(4)

#endif /* __MTK_DPI_REGS_H */
