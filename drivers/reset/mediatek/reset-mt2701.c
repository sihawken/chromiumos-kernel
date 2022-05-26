// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2022 MediaTek Inc.
 */

#include <linux/reset/reset-mediatek-sysclk.h>

#if defined(CONFIG_COMMON_CLK_MT2701_ETHSYS)
static u16 mt2701_eth_rst_ofs[] = { 0x34, };

static const struct mtk_clk_rst_desc mt2701_eth_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2701_eth_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2701_eth_rst_ofs),
};

static struct mtk_clk_rst_data mt2701_eth_clk_rst_data = {
	.desc = &mt2701_eth_rst_desc,
};
#endif

#if defined(CONFIG_COMMON_CLK_MT2701_G3DSYS)
static u16 mt2701_g3d_rst_ofs[] = { 0xc, };

static const struct mtk_clk_rst_desc mt2701_g3d_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2701_g3d_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2701_g3d_rst_ofs),
};

static struct mtk_clk_rst_data mt2701_g3d_clk_rst_data = {
	.desc = &mt2701_g3d_clk_rst_desc,
};
#endif

#if defined(CONFIG_COMMON_CLK_MT2701_HIFSYS)
static u16 mt2701_hif_rst_ofs[] = { 0x34, };

static const struct mtk_clk_rst_desc mt2701_hif_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2701_hif_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2701_hif_rst_ofs),
};

static struct mtk_clk_rst_data mt2701_hif_clk_rst_data = {
	.desc = &mt2701_hif_rst_desc,
};
#endif

static u16 mt2701_infrasys_rst_ofs[] = { 0x30, 0x34, };
static u16 mt2701_pericfg_rst_ofs[] = { 0x0, 0x4, };

static const struct mtk_clk_rst_desc mt2701_infrasys_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2701_infrasys_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2701_infrasys_rst_ofs),
};

static const struct mtk_clk_rst_desc mt2701_pericfg_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2701_pericfg_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2701_pericfg_rst_ofs),
};

static struct mtk_clk_rst_data mt2701_infrasys_clk_rst_data = {
	.desc = &mt2701_infrasys_clk_rst_desc,
};

static struct mtk_clk_rst_data mt2701_pericfg_clk_rst_data = {
	.desc = &mt2701_pericfg_clk_rst_desc,
};

static int __init mt2701_rst_desc_init(void)
{
	int ret;

#if defined(CONFIG_COMMON_CLK_MT2701_ETHSYS)
	ret = mtk_rst_register_clk_rst_data(MTK_RST_ID_MT2701_ETH, &mt2701_eth_clk_rst_data);
	if (ret)
		return ret;
#endif
#if defined(CONFIG_COMMON_CLK_MT2701_G3DSYS)
	ret = mtk_rst_register_clk_rst_data(MTK_RST_ID_MT2701_G3D, &mt2701_g3d_clk_rst_data);
	if (ret)
		return ret;
#endif
#if defined(CONFIG_COMMON_CLK_MT2701_HIFSYS)
	ret = mtk_rst_register_clk_rst_data(MTK_RST_ID_MT2701_HIF, &mt2701_hif_clk_rst_data);
	if (ret)
		return ret;
#endif
	ret = mtk_rst_register_clk_rst_data(MTK_RST_ID_MT2701_INFRASYS,
					    &mt2701_infrasys_clk_rst_data);
	if (ret)
		return ret;

	return mtk_rst_register_clk_rst_data(MTK_RST_ID_MT2701_PERICFG,
					     &mt2701_pericfg_clk_rst_data);
}

arch_initcall(mt2701_rst_desc_init);
