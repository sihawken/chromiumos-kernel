// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2024 MediaTek Inc.
 * Author: Guangjie Song <guangjie.song@mediatek.com>
 */
#include "clk-gate.h"
#include "clk-mtk.h"

#include <dt-bindings/clock/mt8196-clk.h>
#include <linux/clk-provider.h>
#include <linux/module.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>

static const struct mtk_gate_regs dip_nr1_dip1_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

#define GATE_DIP_NR1_DIP1(_id, _name, _parent, _shift) {\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &dip_nr1_dip1_cg_regs,		\
		.shift = _shift,			\
		.flags = CLK_OPS_PARENT_ENABLE,		\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

#define GATE_DIP_NR1_DIP1_V(_id, _name, _parent) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &cg_regs_dummy,			\
		.ops = &mtk_clk_dummy_ops,		\
	}

static const struct mtk_gate dip_nr1_dip1_clks[] = {
	GATE_DIP_NR1_DIP1(CLK_DIP_NR1_DIP1_LARB, "dip_nr1_dip1_larb",
			"ck2_img1_ck", 0),
	GATE_DIP_NR1_DIP1_V(CLK_DIP_NR1_DIP1_LARB_CAMERA_P2, "dip_nr1_dip1_larb_camera_p2",
			"dip_nr1_dip1_larb"),
	GATE_DIP_NR1_DIP1(CLK_DIP_NR1_DIP1_DIP_NR1, "dip_nr1_dip1_dip_nr1",
			"ck2_img1_ck", 1),
	GATE_DIP_NR1_DIP1_V(CLK_DIP_NR1_DIP1_DIP_NR1_CAMERA_P2, "dip_nr1_dip1_dip_nr1_camera_p2",
			"dip_nr1_dip1_dip_nr1"),
};

static const struct mtk_clk_desc dip_nr1_dip1_mcd = {
	.clks = dip_nr1_dip1_clks,
	.num_clks = ARRAY_SIZE(dip_nr1_dip1_clks),
	.need_runtime_pm = true,
};

static const struct mtk_gate_regs dip_nr2_dip1_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

#define GATE_DIP_NR2_DIP1(_id, _name, _parent, _shift) {\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &dip_nr2_dip1_cg_regs,		\
		.shift = _shift,			\
		.flags = CLK_OPS_PARENT_ENABLE,		\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

#define GATE_DIP_NR2_DIP1_V(_id, _name, _parent) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &cg_regs_dummy,			\
		.ops = &mtk_clk_dummy_ops,		\
	}

static const struct mtk_gate dip_nr2_dip1_clks[] = {
	GATE_DIP_NR2_DIP1(CLK_DIP_NR2_DIP1_DIP_NR, "dip_nr2_dip1_dip_nr",
			"ck2_img1_ck", 0),
	GATE_DIP_NR2_DIP1_V(CLK_DIP_NR2_DIP1_DIP_NR_CAMERA_P2, "dip_nr2_dip1_dip_nr_camera_p2",
			"dip_nr2_dip1_dip_nr"),
	GATE_DIP_NR2_DIP1(CLK_DIP_NR2_DIP1_LARB15, "dip_nr2_dip1_larb15",
			"ck2_img1_ck", 1),
	GATE_DIP_NR2_DIP1_V(CLK_DIP_NR2_DIP1_LARB15_CAMERA_P2, "dip_nr2_dip1_larb15_camera_p2",
			"dip_nr2_dip1_larb15"),
	GATE_DIP_NR2_DIP1_V(CLK_DIP_NR2_DIP1_LARB15_SMI, "dip_nr2_dip1_larb15_smi",
			"dip_nr2_dip1_larb15"),
	GATE_DIP_NR2_DIP1(CLK_DIP_NR2_DIP1_LARB39, "dip_nr2_dip1_larb39",
			"ck2_img1_ck", 2),
	GATE_DIP_NR2_DIP1_V(CLK_DIP_NR2_DIP1_LARB39_SMI, "dip_nr2_dip1_larb39_smi",
			"dip_nr2_dip1_larb39"),
	GATE_DIP_NR2_DIP1_V(CLK_DIP_NR2_DIP1_LARB39_CAMERA_P2, "dip_nr2_dip1_larb39_camera_p2",
			"dip_nr2_dip1_larb39"),
};

static const struct mtk_clk_desc dip_nr2_dip1_mcd = {
	.clks = dip_nr2_dip1_clks,
	.num_clks = ARRAY_SIZE(dip_nr2_dip1_clks),
	.need_runtime_pm = true,
};

static const struct mtk_gate_regs dip_top_dip1_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

#define GATE_DIP_TOP_DIP1(_id, _name, _parent, _shift) {\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &dip_top_dip1_cg_regs,		\
		.shift = _shift,			\
		.flags = CLK_OPS_PARENT_ENABLE,		\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

#define GATE_DIP_TOP_DIP1_V(_id, _name, _parent) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &cg_regs_dummy,			\
		.ops = &mtk_clk_dummy_ops,		\
	}

static const struct mtk_gate dip_top_dip1_clks[] = {
	GATE_DIP_TOP_DIP1(CLK_DIP_TOP_DIP1_DIP_TOP, "dip_dip1_dip_top",
			"ck2_img1_ck", 0),
	GATE_DIP_TOP_DIP1_V(CLK_DIP_TOP_DIP1_DIP_TOP_CAMERA_P2, "dip_dip1_dip_top_camera_p2",
			"dip_dip1_dip_top"),
	GATE_DIP_TOP_DIP1(CLK_DIP_TOP_DIP1_DIP_TOP_GALS0, "dip_dip1_dip_gals0",
			"ck2_img1_ck", 1),
	GATE_DIP_TOP_DIP1_V(CLK_DIP_TOP_DIP1_DIP_TOP_GALS0_CAMERA_P2, "dip_dip1_dip_gals0_camera_p2",
			"dip_dip1_dip_gals0"),
	GATE_DIP_TOP_DIP1(CLK_DIP_TOP_DIP1_DIP_TOP_GALS1, "dip_dip1_dip_gals1",
			"ck2_img1_ck", 2),
	GATE_DIP_TOP_DIP1_V(CLK_DIP_TOP_DIP1_DIP_TOP_GALS1_CAMERA_P2, "dip_dip1_dip_gals1_camera_p2",
			"dip_dip1_dip_gals1"),
	GATE_DIP_TOP_DIP1(CLK_DIP_TOP_DIP1_DIP_TOP_GALS2, "dip_dip1_dip_gals2",
			"ck2_img1_ck", 3),
	GATE_DIP_TOP_DIP1_V(CLK_DIP_TOP_DIP1_DIP_TOP_GALS2_CAMERA_P2, "dip_dip1_dip_gals2_camera_p2",
			"dip_dip1_dip_gals2"),
	GATE_DIP_TOP_DIP1(CLK_DIP_TOP_DIP1_DIP_TOP_GALS3, "dip_dip1_dip_gals3",
			"ck2_img1_ck", 4),
	GATE_DIP_TOP_DIP1_V(CLK_DIP_TOP_DIP1_DIP_TOP_GALS3_CAMERA_P2, "dip_dip1_dip_gals3_camera_p2",
			"dip_dip1_dip_gals3"),
	GATE_DIP_TOP_DIP1(CLK_DIP_TOP_DIP1_LARB10, "dip_dip1_larb10",
			"ck2_img1_ck", 5),
	GATE_DIP_TOP_DIP1_V(CLK_DIP_TOP_DIP1_LARB10_SMI, "dip_dip1_larb10_smi",
			"dip_dip1_larb10"),
	GATE_DIP_TOP_DIP1_V(CLK_DIP_TOP_DIP1_LARB10_CAMERA_P2, "dip_dip1_larb10_camera_p2",
			"dip_dip1_larb10"),
	GATE_DIP_TOP_DIP1(CLK_DIP_TOP_DIP1_LARB15, "dip_dip1_larb15",
			"ck2_img1_ck", 6),
	GATE_DIP_TOP_DIP1_V(CLK_DIP_TOP_DIP1_LARB15_SMI, "dip_dip1_larb15_smi",
			"dip_dip1_larb15"),
	GATE_DIP_TOP_DIP1_V(CLK_DIP_TOP_DIP1_LARB15_CAMERA_P2, "dip_dip1_larb15_camera_p2",
			"dip_dip1_larb15"),
	GATE_DIP_TOP_DIP1(CLK_DIP_TOP_DIP1_LARB38, "dip_dip1_larb38",
			"ck2_img1_ck", 7),
	GATE_DIP_TOP_DIP1_V(CLK_DIP_TOP_DIP1_LARB38_SMI, "dip_dip1_larb38_smi",
			"dip_dip1_larb38"),
	GATE_DIP_TOP_DIP1_V(CLK_DIP_TOP_DIP1_LARB38_CAMERA_P2, "dip_dip1_larb38_camera_p2",
			"dip_dip1_larb38"),
	GATE_DIP_TOP_DIP1(CLK_DIP_TOP_DIP1_LARB39, "dip_dip1_larb39",
			"ck2_img1_ck", 8),
	GATE_DIP_TOP_DIP1_V(CLK_DIP_TOP_DIP1_LARB39_SMI, "dip_dip1_larb39_smi",
			"dip_dip1_larb39"),
	GATE_DIP_TOP_DIP1_V(CLK_DIP_TOP_DIP1_LARB39_CAMERA_P2, "dip_dip1_larb39_camera_p2",
			"dip_dip1_larb39"),
};

static const struct mtk_clk_desc dip_top_dip1_mcd = {
	.clks = dip_top_dip1_clks,
	.num_clks = ARRAY_SIZE(dip_top_dip1_clks),
	.need_runtime_pm = true,
};

static const struct mtk_gate_regs img0_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

static const struct mtk_gate_regs img0_hwv_regs = {
	.set_ofs = 0x0040,
	.clr_ofs = 0x0044,
	.sta_ofs = 0x2C20,
};

static const struct mtk_gate_regs img1_cg_regs = {
	.set_ofs = 0x54,
	.clr_ofs = 0x58,
	.sta_ofs = 0x50,
};

static const struct mtk_gate_regs img1_hwv_regs = {
	.set_ofs = 0x0038,
	.clr_ofs = 0x003C,
	.sta_ofs = 0x2C1C,
};

#define GATE_IMG0(_id, _name, _parent, _shift) {\
		.id = _id,			\
		.name = _name,			\
		.parent_name = _parent,		\
		.regs = &img0_cg_regs,		\
		.shift = _shift,		\
		.flags = CLK_OPS_PARENT_ENABLE,	\
		.ops = &mtk_clk_gate_ops_setclr,\
	}

#define GATE_IMG0_V(_id, _name, _parent) {	\
		.id = _id,			\
		.name = _name,			\
		.parent_name = _parent,		\
		.regs = &cg_regs_dummy,		\
		.ops = &mtk_clk_dummy_ops,	\
	}

#define GATE_HWV_IMG0(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.hwv_comp = "mm-hw-ccf-regmap",		\
		.regs = &img0_cg_regs,			\
		.hwv_regs = &img0_hwv_regs,		\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_hwv,		\
		.dma_ops = &mtk_clk_gate_ops_setclr,	\
		.flags = CLK_USE_HW_VOTER |		\
			 CLK_OPS_PARENT_ENABLE,		\
	}

#define GATE_IMG1(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &img1_cg_regs,			\
		.shift = _shift,			\
		.flags = CLK_OPS_PARENT_ENABLE,		\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

#define GATE_IMG1_V(_id, _name, _parent) {	\
		.id = _id,			\
		.name = _name,			\
		.parent_name = _parent,		\
		.regs = &cg_regs_dummy,		\
		.ops = &mtk_clk_dummy_ops,	\
	}

#define GATE_HWV_IMG1(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.hwv_comp = "mm-hw-ccf-regmap",		\
		.regs = &img1_cg_regs,			\
		.hwv_regs = &img1_hwv_regs,		\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_hwv,		\
		.dma_ops = &mtk_clk_gate_ops_setclr,	\
		.flags = CLK_USE_HW_VOTER |		\
			 CLK_OPS_PARENT_ENABLE,		\
	}

static const struct mtk_gate img_clks[] = {
	/* IMG0 */
	GATE_IMG0(CLK_IMG_LARB9, "img_larb9",
			"ck2_img1_ck", 0),
	GATE_IMG0_V(CLK_IMG_LARB9_CAMERA_P2, "img_larb9_camera_p2",
			"img_larb9"),
	GATE_IMG0_V(CLK_IMG_LARB9_SMI, "img_larb9_smi",
			"img_larb9"),
	GATE_IMG0(CLK_IMG_TRAW0, "img_traw0",
			"ck2_img1_ck", 1),
	GATE_IMG0_V(CLK_IMG_TRAW0_CAMERA_P2, "img_traw0_camera_p2",
			"img_traw0"),
	GATE_IMG0(CLK_IMG_TRAW1, "img_traw1",
			"ck2_img1_ck", 2),
	GATE_IMG0_V(CLK_IMG_TRAW1_CAMERA_P2, "img_traw1_camera_p2",
			"img_traw1"),
	GATE_IMG0(CLK_IMG_DIP0, "img_dip0",
			"ck2_img1_ck", 3),
	GATE_IMG0_V(CLK_IMG_DIP0_CAMERA_P2, "img_dip0_camera_p2",
			"img_dip0"),
	GATE_IMG0(CLK_IMG_WPE0, "img_wpe0",
			"ck2_img1_ck", 4),
	GATE_IMG0_V(CLK_IMG_WPE0_CAMERA_P2, "img_wpe0_camera_p2",
			"img_wpe0"),
	GATE_HWV_IMG0(CLK_IMG_IPE, "img_ipe",
			"ck2_ipe_ck", 5),
	GATE_IMG0_V(CLK_IMG_IPE_CAMERA_P2, "img_ipe_camera_p2",
			"img_ipe"),
	GATE_IMG0(CLK_IMG_WPE1, "img_wpe1",
			"ck2_img1_ck", 6),
	GATE_IMG0_V(CLK_IMG_WPE1_CAMERA_P2, "img_wpe1_camera_p2",
			"img_wpe1"),
	GATE_IMG0(CLK_IMG_WPE2, "img_wpe2",
			"ck2_img1_ck", 7),
	GATE_IMG0_V(CLK_IMG_WPE2_CAMERA_P2, "img_wpe2_camera_p2",
			"img_wpe2"),
	GATE_IMG0(CLK_IMG_ADL_LARB, "img_adl_larb",
			"ck2_img1_ck", 8),
	GATE_IMG0_V(CLK_IMG_ADL_LARB_CAMERA_P2, "img_adl_larb_camera_p2",
			"img_adl_larb"),
	GATE_IMG0_V(CLK_IMG_ADL_LARB_SMI, "img_adl_larb_smi",
			"img_adl_larb"),
	GATE_IMG0(CLK_IMG_ADLRD, "img_adlrd",
			"ck2_img1_ck", 9),
	GATE_IMG0_V(CLK_IMG_ADLRD_CAMERA_P2, "img_adlrd_camera_p2",
			"img_adlrd"),
	GATE_IMG0(CLK_IMG_ADLWR0, "img_adlwr0",
			"ck2_img1_ck", 10),
	GATE_IMG0_V(CLK_IMG_ADLWR0_CAMERA_P2, "img_adlwr0_camera_p2",
			"img_adlwr0"),
	GATE_IMG0(CLK_IMG_AVS, "img_avs",
			"ck2_avs_img_ck", 11),
	GATE_IMG0_V(CLK_IMG_AVS_CAMERA_P2, "img_avs_camera_p2",
			"img_avs"),
	GATE_IMG0(CLK_IMG_IPS, "img_ips",
			"ck2_img1_ck", 12),
	GATE_IMG0_V(CLK_IMG_IPS_CAMERA_P2, "img_ips_camera_p2",
			"img_ips"),
	GATE_IMG0(CLK_IMG_ADLWR1, "img_adlwr1",
			"ck2_img1_ck", 13),
	GATE_IMG0_V(CLK_IMG_ADLWR1_CAMERA_P2, "img_adlwr1_camera_p2",
			"img_adlwr1"),
	GATE_IMG0(CLK_IMG_ROOTCQ, "img_rootcq",
			"ck2_img1_ck", 14),
	GATE_IMG0_V(CLK_IMG_ROOTCQ_CAMERA_P2, "img_rootcq_camera_p2",
			"img_rootcq"),
	GATE_IMG0(CLK_IMG_BLS, "img_bls",
			"ck2_img1_ck", 15),
	GATE_IMG0_V(CLK_IMG_BLS_CAMERA_P2, "img_bls_camera_p2",
			"img_bls"),
	GATE_IMG0(CLK_IMG_SUB_COMMON0, "img_sub_common0",
			"ck2_img1_ck", 16),
	GATE_IMG0_V(CLK_IMG_SUB_COMMON0_CAMERA_P2, "img_sub_common0_camera_p2",
			"img_sub_common0"),
	GATE_IMG0_V(CLK_IMG_SUB_COMMON0_SMI, "img_sub_common0_smi",
			"img_sub_common0"),
	GATE_IMG0(CLK_IMG_SUB_COMMON1, "img_sub_common1",
			"ck2_img1_ck", 17),
	GATE_IMG0_V(CLK_IMG_SUB_COMMON1_CAMERA_P2, "img_sub_common1_camera_p2",
			"img_sub_common1"),
	GATE_IMG0_V(CLK_IMG_SUB_COMMON1_SMI, "img_sub_common1_smi",
			"img_sub_common1"),
	GATE_HWV_IMG0(CLK_IMG_SUB_COMMON2, "img_sub_common2",
			"ck2_img1_ck", 18),
	GATE_IMG0_V(CLK_IMG_SUB_COMMON2_CAMERA_P2, "img_sub_common2_camera_p2",
			"img_sub_common2"),
	GATE_IMG0_V(CLK_IMG_SUB_COMMON2_SMI, "img_sub_common2_smi",
			"img_sub_common2"),
	GATE_HWV_IMG0(CLK_IMG_SUB_COMMON3, "img_sub_common3",
			"ck2_img1_ck", 19),
	GATE_IMG0_V(CLK_IMG_SUB_COMMON3_CAMERA_P2, "img_sub_common3_camera_p2",
			"img_sub_common3"),
	GATE_IMG0_V(CLK_IMG_SUB_COMMON3_SMI, "img_sub_common3_smi",
			"img_sub_common3"),
	GATE_IMG0(CLK_IMG_SUB_COMMON4, "img_sub_common4",
			"ck2_img1_ck", 20),
	GATE_IMG0_V(CLK_IMG_SUB_COMMON4_CAMERA_P2, "img_sub_common4_camera_p2",
			"img_sub_common4"),
	GATE_IMG0_V(CLK_IMG_SUB_COMMON4_SMI, "img_sub_common4_smi",
			"img_sub_common4"),
	GATE_IMG0(CLK_IMG_GALS_RX_DIP0, "img_gals_rx_dip0",
			"ck2_img1_ck", 21),
	GATE_IMG0_V(CLK_IMG_GALS_RX_DIP0_CAMERA_P2, "img_gals_rx_dip0_camera_p2",
			"img_gals_rx_dip0"),
	GATE_IMG0(CLK_IMG_GALS_RX_DIP1, "img_gals_rx_dip1",
			"ck2_img1_ck", 22),
	GATE_IMG0_V(CLK_IMG_GALS_RX_DIP1_CAMERA_P2, "img_gals_rx_dip1_camera_p2",
			"img_gals_rx_dip1"),
	GATE_IMG0(CLK_IMG_GALS_RX_TRAW0, "img_gals_rx_traw0",
			"ck2_img1_ck", 23),
	GATE_IMG0_V(CLK_IMG_GALS_RX_TRAW0_CAMERA_P2, "img_gals_rx_traw0_camera_p2",
			"img_gals_rx_traw0"),
	GATE_IMG0(CLK_IMG_GALS_RX_WPE0, "img_gals_rx_wpe0",
			"ck2_img1_ck", 24),
	GATE_IMG0_V(CLK_IMG_GALS_RX_WPE0_CAMERA_P2, "img_gals_rx_wpe0_camera_p2",
			"img_gals_rx_wpe0"),
	GATE_IMG0(CLK_IMG_GALS_RX_WPE1, "img_gals_rx_wpe1",
			"ck2_img1_ck", 25),
	GATE_IMG0_V(CLK_IMG_GALS_RX_WPE1_CAMERA_P2, "img_gals_rx_wpe1_camera_p2",
			"img_gals_rx_wpe1"),
	GATE_IMG0(CLK_IMG_GALS_RX_WPE2, "img_gals_rx_wpe2",
			"ck2_img1_ck", 26),
	GATE_IMG0_V(CLK_IMG_GALS_RX_WPE2_CAMERA_P2, "img_gals_rx_wpe2_camera_p2",
			"img_gals_rx_wpe2"),
	GATE_HWV_IMG0(CLK_IMG_GALS_TRX_IPE0, "img_gals_trx_ipe0",
			"ck2_img1_ck", 27),
	GATE_IMG0_V(CLK_IMG_GALS_TRX_IPE0_CAMERA_P2, "img_gals_trx_ipe0_camera_p2",
			"img_gals_trx_ipe0"),
	GATE_HWV_IMG0(CLK_IMG_GALS_TRX_IPE1, "img_gals_trx_ipe1",
			"ck2_img1_ck", 28),
	GATE_IMG0_V(CLK_IMG_GALS_TRX_IPE1_CAMERA_P2, "img_gals_trx_ipe1_camera_p2",
			"img_gals_trx_ipe1"),
	GATE_IMG0(CLK_IMG26, "img26",
			"ck_f26m_ck", 29),
	GATE_IMG0_V(CLK_IMG26_CAMERA_P2, "img26_camera_p2",
			"img26"),
	GATE_IMG0(CLK_IMG_BWR, "img_bwr",
			"ck2_img1_ck", 30),
	GATE_IMG0_V(CLK_IMG_BWR_CAMERA_P2, "img_bwr_camera_p2",
			"img_bwr"),
	GATE_HWV_IMG0(CLK_IMG_GALS, "img_gals",
			"ck2_img1_ck", 31),
	GATE_IMG0_V(CLK_IMG_GALS_CAMERA_P2, "img_gals_camera_p2",
			"img_gals"),
	/* IMG1 */
	GATE_HWV_IMG1(CLK_IMG_FDVT, "img_fdvt",
			"ck2_ipe_ck", 0),
	GATE_IMG1_V(CLK_IMG_FDVT_CAMERA_P2, "img_fdvt_camera_p2",
			"img_fdvt"),
	GATE_IMG1(CLK_IMG_ME, "img_me",
			"ck2_ipe_ck", 1),
	GATE_IMG1_V(CLK_IMG_ME_CAMERA_P2, "img_me_camera_p2",
			"img_me"),
	GATE_IMG1(CLK_IMG_MMG, "img_mmg",
			"ck2_ipe_ck", 2),
	GATE_IMG1_V(CLK_IMG_MMG_CAMERA_P2, "img_mmg_camera_p2",
			"img_mmg"),
	GATE_HWV_IMG1(CLK_IMG_LARB12, "img_larb12",
			"ck2_ipe_ck", 3),
	GATE_IMG1_V(CLK_IMG_LARB12_CAMERA_P2, "img_larb12_camera_p2",
			"img_larb12"),
	GATE_IMG1_V(CLK_IMG_LARB12_SMI, "img_larb12_smi",
			"img_larb12"),
};

static const struct mtk_clk_desc img_mcd = {
	.clks = img_clks,
	.num_clks = ARRAY_SIZE(img_clks),
	.need_runtime_pm = true,
};

static const struct mtk_gate_regs img_v_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

static const struct mtk_gate_regs img_v_hwv_regs = {
	.set_ofs = 0x0048,
	.clr_ofs = 0x004C,
	.sta_ofs = 0x2C24,
};

#define GATE_IMG_V(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &img_v_cg_regs,			\
		.shift = _shift,			\
		.flags = CLK_OPS_PARENT_ENABLE |	\
			 CLK_IGNORE_UNUSED,		\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

#define GATE_IMG_V_V(_id, _name, _parent) {	\
		.id = _id,			\
		.name = _name,			\
		.parent_name = _parent,		\
		.regs = &cg_regs_dummy,		\
		.ops = &mtk_clk_dummy_ops,	\
	}

#define GATE_HWV_IMG_V(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.hwv_comp = "mm-hw-ccf-regmap",		\
		.regs = &img_v_cg_regs,			\
		.hwv_regs = &img_v_hwv_regs,		\
		.shift = _shift,			\
		.ops = &mtk_clk_gate_ops_hwv,		\
		.dma_ops = &mtk_clk_gate_ops_setclr,	\
		.flags = CLK_USE_HW_VOTER |		\
			 CLK_OPS_PARENT_ENABLE,		\
	}

static const struct mtk_gate img_v_clks[] = {
	GATE_HWV_IMG_V(CLK_IMG_VCORE_GALS_DISP, "img_vcore_gals_disp",
			"ck2_mminfra_ck", 0),
	GATE_IMG_V_V(CLK_IMG_VCORE_GALS_DISP_CAMERA_P2, "img_vcore_gals_disp_camera_p2",
		"img_vcore_gals_disp"),
	GATE_HWV_IMG_V(CLK_IMG_VCORE_MAIN, "img_vcore_main", "ck2_mminfra_ck", 1),
	GATE_IMG_V_V(CLK_IMG_VCORE_MAIN_CAMERA_P2, "img_vcore_main_camera_p2",
			"img_vcore_main"),
	GATE_HWV_IMG_V(CLK_IMG_VCORE_SUB0, "img_vcore_sub0",
			"ck2_mminfra_ck", 2),
	GATE_IMG_V_V(CLK_IMG_VCORE_SUB0_SMI, "img_vcore_sub0_smi",
			"img_vcore_sub0"),
	GATE_IMG_V_V(CLK_IMG_VCORE_SUB0_CAMERA_P2, "img_vcore_sub0_camera_p2",
			"img_vcore_sub0"),
	GATE_HWV_IMG_V(CLK_IMG_VCORE_SUB1, "img_vcore_sub1",
			"ck2_mminfra_ck", 3),
	GATE_IMG_V_V(CLK_IMG_VCORE_SUB1_SMI, "img_vcore_sub1_smi",
			"img_vcore_sub1"),
	GATE_IMG_V_V(CLK_IMG_VCORE_SUB1_CAMERA_P2, "img_vcore_sub1_camera_p2",
			"img_vcore_sub1"),
	GATE_IMG_V(CLK_IMG_VCORE_IMG_26M, "img_vcore_img_26m",
			"ck_f26m_ck", 4),
	GATE_IMG_V_V(CLK_IMG_VCORE_IMG_26M_CAMERA_P2, "img_vcore_img_26m_camera_p2",
			"img_vcore_img_26m"),
};

static const struct mtk_clk_desc img_v_mcd = {
	.clks = img_v_clks,
	.num_clks = ARRAY_SIZE(img_v_clks),
	.need_runtime_pm = true,
};

static const struct mtk_gate_regs traw_cap_dip1_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

#define GATE_TRAW_CAP_DIP1(_id, _name, _parent, _shift) {	\
		.id = _id,					\
		.name = _name,					\
		.parent_name = _parent,				\
		.regs = &traw_cap_dip1_cg_regs,			\
		.shift = _shift,				\
		.flags = CLK_OPS_PARENT_ENABLE,			\
		.ops = &mtk_clk_gate_ops_setclr,		\
	}

#define GATE_TRAW_CAP_DIP1_V(_id, _name, _parent) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &cg_regs_dummy,			\
		.ops = &mtk_clk_dummy_ops,		\
	}

static const struct mtk_gate traw_cap_dip1_clks[] = {
	GATE_TRAW_CAP_DIP1(CLK_TRAW_CAP_DIP1_TRAW_CAP, "traw__dip1_cap",
			"ck2_img1_ck", 0),
	GATE_TRAW_CAP_DIP1_V(CLK_TRAW_CAP_DIP1_TRAW_CAP_CAMERA_P2, "traw__dip1_cap_camera_p2",
			"traw__dip1_cap"),
};

static const struct mtk_clk_desc traw_cap_dip1_mcd = {
	.clks = traw_cap_dip1_clks,
	.num_clks = ARRAY_SIZE(traw_cap_dip1_clks),
	.need_runtime_pm = true,
};

static const struct mtk_gate_regs traw_dip1_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

#define GATE_TRAW_DIP1(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &traw_dip1_cg_regs,		\
		.shift = _shift,			\
		.flags = CLK_OPS_PARENT_ENABLE,		\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

#define GATE_TRAW_DIP1_V(_id, _name, _parent) {	\
		.id = _id,			\
		.name = _name,			\
		.parent_name = _parent,		\
		.regs = &cg_regs_dummy,		\
		.ops = &mtk_clk_dummy_ops,	\
	}

static const struct mtk_gate traw_dip1_clks[] = {
	GATE_TRAW_DIP1(CLK_TRAW_DIP1_LARB28, "traw_dip1_larb28",
			"ck2_img1_ck", 0),
	GATE_TRAW_DIP1_V(CLK_TRAW_DIP1_LARB28_SMI, "traw_dip1_larb28_smi",
			"traw_dip1_larb28"),
	GATE_TRAW_DIP1_V(CLK_TRAW_DIP1_LARB28_CAMERA_P2, "traw_dip1_larb28_camera_p2",
			"traw_dip1_larb28"),
	GATE_TRAW_DIP1(CLK_TRAW_DIP1_LARB40, "traw_dip1_larb40",
			"ck2_img1_ck", 1),
	GATE_TRAW_DIP1_V(CLK_TRAW_DIP1_LARB40_SMI, "traw_dip1_larb40_smi",
			"traw_dip1_larb40"),
	GATE_TRAW_DIP1_V(CLK_TRAW_DIP1_LARB40_CAMERA_P2, "traw_dip1_larb40_camera_p2",
			"traw_dip1_larb40"),
	GATE_TRAW_DIP1(CLK_TRAW_DIP1_TRAW, "traw_dip1_traw",
			"ck2_img1_ck", 2),
	GATE_TRAW_DIP1_V(CLK_TRAW_DIP1_TRAW_CAMERA_P2, "traw_dip1_traw_camera_p2",
			"traw_dip1_traw"),
	GATE_TRAW_DIP1(CLK_TRAW_DIP1_GALS, "traw_dip1_gals",
			"ck2_img1_ck", 3),
	GATE_TRAW_DIP1_V(CLK_TRAW_DIP1_GALS_CAMERA_P2, "traw_dip1_gals_camera_p2",
			"traw_dip1_gals"),
};

static const struct mtk_clk_desc traw_dip1_mcd = {
	.clks = traw_dip1_clks,
	.num_clks = ARRAY_SIZE(traw_dip1_clks),
	.need_runtime_pm = true,
};

static const struct mtk_gate_regs wpe1_dip1_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

#define GATE_WPE1_DIP1(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &wpe1_dip1_cg_regs,		\
		.shift = _shift,			\
		.flags = CLK_OPS_PARENT_ENABLE,		\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

#define GATE_WPE1_DIP1_V(_id, _name, _parent) {	\
		.id = _id,			\
		.name = _name,			\
		.parent_name = _parent,		\
		.regs = &cg_regs_dummy,		\
		.ops = &mtk_clk_dummy_ops,	\
	}

static const struct mtk_gate wpe1_dip1_clks[] = {
	GATE_WPE1_DIP1(CLK_WPE1_DIP1_LARB11, "wpe1_dip1_larb11",
			"ck2_img1_ck", 0),
	GATE_WPE1_DIP1_V(CLK_WPE1_DIP1_LARB11_SMI, "wpe1_dip1_larb11_smi",
			"wpe1_dip1_larb11"),
	GATE_WPE1_DIP1_V(CLK_WPE1_DIP1_LARB11_CAMERA_P2, "wpe1_dip1_larb11_camera_p2",
			"wpe1_dip1_larb11"),
	GATE_WPE1_DIP1(CLK_WPE1_DIP1_WPE, "wpe1_dip1_wpe",
			"ck2_img1_ck", 1),
	GATE_WPE1_DIP1_V(CLK_WPE1_DIP1_WPE_CAMERA_P2, "wpe1_dip1_wpe_camera_p2",
			"wpe1_dip1_wpe"),
	GATE_WPE1_DIP1(CLK_WPE1_DIP1_GALS0, "wpe1_dip1_gals0",
			"ck2_img1_ck", 2),
	GATE_WPE1_DIP1_V(CLK_WPE1_DIP1_GALS0_CAMERA_P2, "wpe1_dip1_gals0_camera_p2",
			"wpe1_dip1_gals0"),
};

static const struct mtk_clk_desc wpe1_dip1_mcd = {
	.clks = wpe1_dip1_clks,
	.num_clks = ARRAY_SIZE(wpe1_dip1_clks),
	.need_runtime_pm = true,
};

static const struct mtk_gate_regs wpe2_dip1_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

#define GATE_WPE2_DIP1(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &wpe2_dip1_cg_regs,		\
		.shift = _shift,			\
		.flags = CLK_OPS_PARENT_ENABLE,		\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

#define GATE_WPE2_DIP1_V(_id, _name, _parent) {	\
		.id = _id,			\
		.name = _name,			\
		.parent_name = _parent,		\
		.regs = &cg_regs_dummy,		\
		.ops = &mtk_clk_dummy_ops,	\
	}

static const struct mtk_gate wpe2_dip1_clks[] = {
	GATE_WPE2_DIP1(CLK_WPE2_DIP1_LARB11, "wpe2_dip1_larb11",
			"ck2_img1_ck", 0),
	GATE_WPE2_DIP1_V(CLK_WPE2_DIP1_LARB11_SMI, "wpe2_dip1_larb11_smi",
			"wpe2_dip1_larb11"),
	GATE_WPE2_DIP1_V(CLK_WPE2_DIP1_LARB11_CAMERA_P2, "wpe2_dip1_larb11_camera_p2",
			"wpe2_dip1_larb11"),
	GATE_WPE2_DIP1(CLK_WPE2_DIP1_WPE, "wpe2_dip1_wpe",
			"ck2_img1_ck", 1),
	GATE_WPE2_DIP1_V(CLK_WPE2_DIP1_WPE_CAMERA_P2, "wpe2_dip1_wpe_camera_p2",
			"wpe2_dip1_wpe"),
	GATE_WPE2_DIP1(CLK_WPE2_DIP1_GALS0, "wpe2_dip1_gals0",
			"ck2_img1_ck", 2),
	GATE_WPE2_DIP1_V(CLK_WPE2_DIP1_GALS0_CAMERA_P2, "wpe2_dip1_gals0_camera_p2",
			"wpe2_dip1_gals0"),
};

static const struct mtk_clk_desc wpe2_dip1_mcd = {
	.clks = wpe2_dip1_clks,
	.num_clks = ARRAY_SIZE(wpe2_dip1_clks),
	.need_runtime_pm = true,
};

static const struct mtk_gate_regs wpe3_dip1_cg_regs = {
	.set_ofs = 0x4,
	.clr_ofs = 0x8,
	.sta_ofs = 0x0,
};

#define GATE_WPE3_DIP1(_id, _name, _parent, _shift) {	\
		.id = _id,				\
		.name = _name,				\
		.parent_name = _parent,			\
		.regs = &wpe3_dip1_cg_regs,		\
		.shift = _shift,			\
		.flags = CLK_OPS_PARENT_ENABLE,		\
		.ops = &mtk_clk_gate_ops_setclr,	\
	}

#define GATE_WPE3_DIP1_V(_id, _name, _parent) {	\
		.id = _id,			\
		.name = _name,			\
		.parent_name = _parent,		\
		.regs = &cg_regs_dummy,		\
		.ops = &mtk_clk_dummy_ops,	\
	}

static const struct mtk_gate wpe3_dip1_clks[] = {
	GATE_WPE3_DIP1(CLK_WPE3_DIP1_LARB11, "wpe3_dip1_larb11",
			"ck2_img1_ck", 0),
	GATE_WPE3_DIP1_V(CLK_WPE3_DIP1_LARB11_SMI, "wpe3_dip1_larb11_smi",
			"wpe3_dip1_larb11"),
	GATE_WPE3_DIP1_V(CLK_WPE3_DIP1_LARB11_CAMERA_P2, "wpe3_dip1_larb11_camera_p2",
			"wpe3_dip1_larb11"),
	GATE_WPE3_DIP1(CLK_WPE3_DIP1_WPE, "wpe3_dip1_wpe",
			"ck2_img1_ck", 1),
	GATE_WPE3_DIP1_V(CLK_WPE3_DIP1_WPE_CAMERA_P2, "wpe3_dip1_wpe_camera_p2",
			"wpe3_dip1_wpe"),
	GATE_WPE3_DIP1(CLK_WPE3_DIP1_GALS0, "wpe3_dip1_gals0",
			"ck2_img1_ck", 2),
	GATE_WPE3_DIP1_V(CLK_WPE3_DIP1_GALS0_CAMERA_P2, "wpe3_dip1_gals0_camera_p2",
			"wpe3_dip1_gals0"),
};

static const struct mtk_clk_desc wpe3_dip1_mcd = {
	.clks = wpe3_dip1_clks,
	.num_clks = ARRAY_SIZE(wpe3_dip1_clks),
	.need_runtime_pm = true,
};

static const struct of_device_id of_match_clk_mt8196_img[] = {
	{ .compatible = "mediatek,mt8196-dip_nr1_dip1", .data = &dip_nr1_dip1_mcd, },
	{ .compatible = "mediatek,mt8196-dip_nr2_dip1", .data = &dip_nr2_dip1_mcd, },
	{ .compatible = "mediatek,mt8196-dip_top_dip1", .data = &dip_top_dip1_mcd, },
	{ .compatible = "mediatek,mt8196-imgsys_main", .data = &img_mcd, },
	{ .compatible = "mediatek,mt8196-img_vcore_d1a", .data = &img_v_mcd, },
	{ .compatible = "mediatek,mt8196-traw_cap_dip1", .data = &traw_cap_dip1_mcd, },
	{ .compatible = "mediatek,mt8196-traw_dip1", .data = &traw_dip1_mcd, },
	{ .compatible = "mediatek,mt8196-wpe1_dip1", .data = &wpe1_dip1_mcd, },
	{ .compatible = "mediatek,mt8196-wpe2_dip1", .data = &wpe2_dip1_mcd, },
	{ .compatible = "mediatek,mt8196-wpe3_dip1", .data = &wpe3_dip1_mcd, },
	{ /* sentinel */ }
};

static struct platform_driver clk_mt8196_img_drv = {
	.probe = mtk_clk_simple_probe,
	.driver = {
		.name = "clk-mt8196-img",
		.of_match_table = of_match_clk_mt8196_img,
	},
};

module_platform_driver(clk_mt8196_img_drv);
MODULE_LICENSE("GPL");
