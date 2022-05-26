// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2022 MediaTek Inc.
 */

#include <linux/reset/reset-mediatek-sysclk.h>

static u16 mt2712_infrasys_rst_ofs[] = { 0x30, 0x34, };
static u16 mt2712_pericfg_rst_ofs[] = { 0x0, 0x4, };

static const struct mtk_clk_rst_desc mt2712_infrasys_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2712_infrasys_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2712_infrasys_rst_ofs),
};

static const struct mtk_clk_rst_desc mt2712_pericfg_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2712_pericfg_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2712_pericfg_rst_ofs),
};

static struct mtk_clk_rst_data mt2712_infrasys_clk_rst_data = {
	.desc = &mt2712_infrasys_clk_rst_desc,
};

static struct mtk_clk_rst_data mt2712_pericfg_clk_rst_data = {
	.desc = &mt2712_pericfg_clk_rst_desc,
};

static int __init mt2712_rst_desc_init(void)
{
	int ret = mtk_rst_register_clk_rst_data(MTK_RST_ID_MT2712_INFRA,
						&mt2712_infrasys_clk_rst_data);
	if (ret)
		return ret;

	return mtk_rst_register_clk_rst_data(MTK_RST_ID_MT2712_PERI, &mt2712_pericfg_clk_rst_data);
}

arch_initcall(mt2712_rst_desc_init);
