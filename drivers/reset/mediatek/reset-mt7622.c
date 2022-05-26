// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2022 MediaTek Inc.
 */

#include <linux/reset/reset-mediatek-sysclk.h>

#if defined(CONFIG_COMMON_CLK_MT7622_ETHSYS)
static u16 mt7622_eth_rst_ofs[] = { 0x34, };

static const struct mtk_clk_rst_desc mt7622_eth_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt7622_eth_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt7622_eth_rst_ofs),
};

static struct mtk_clk_rst_data mt7622_eth_clk_rst_data = {
	.desc = &mt7622_eth_rst_desc,
};
#endif

#if defined(CONFIG_COMMON_CLK_MT7622_HIFSYS)
static u16 mt7622_hif_rst_ofs[] = { 0x34, };

static const struct mtk_clk_rst_desc mt7622_hif_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt7622_hif_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt7622_hif_rst_ofs),
};

static struct mtk_clk_rst_data mt7622_ssusb_clk_rst_data = {
	.desc = &mt7622_hif_rst_desc,
};

static struct mtk_clk_rst_data mt7622_pcie_clk_rst_data = {
	.desc = &mt7622_hif_rst_desc,
};
#endif

static u16 mt7622_infrasys_rst_ofs[] = { 0x30, };
static u16 mt7622_pericfg_rst_ofs[] = { 0x0, 0x4, };

static const struct mtk_clk_rst_desc mt7622_infrasys_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt7622_infrasys_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt7622_infrasys_rst_ofs),
};

static const struct mtk_clk_rst_desc mt7622_pericfg_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt7622_pericfg_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt7622_pericfg_rst_ofs),
};

static struct mtk_clk_rst_data mt7622_infrasys_clk_rst_data = {
	.desc = &mt7622_infrasys_clk_rst_desc,
};

static struct mtk_clk_rst_data mt7622_pericfg_clk_rst_data = {
	.desc = &mt7622_pericfg_clk_rst_desc,
};

static int __init mt7622_rst_desc_init(void)
{
	int ret;

#if defined(CONFIG_COMMON_CLK_MT7622_ETHSYS)
	ret = mtk_rst_register_clk_rst_data(MTK_RST_ID_MT7622_ETH, &mt7622_eth_clk_rst_data);
	if (ret)
		return ret;
#endif
#if defined(CONFIG_COMMON_CLK_MT7622_HIFSYS)
	ret = mtk_rst_register_clk_rst_data(MTK_RST_ID_MT7622_SSUSBSYS, &mt7622_ssusb_clk_rst_data);
	if (ret)
		return ret;

	ret = mtk_rst_register_clk_rst_data(MTK_RST_ID_MT7622_PCIESYS, &mt7622_pcie_clk_rst_data);
	if (ret)
		return ret;
#endif
	ret = mtk_rst_register_clk_rst_data(MTK_RST_ID_MT7622_INFRASYS,
					    &mt7622_infrasys_clk_rst_data);
	if (ret)
		return ret;

	return mtk_rst_register_clk_rst_data(MTK_RST_ID_MT7622_PERICFG,
					     &mt7622_pericfg_clk_rst_data);
}

arch_initcall(mt7622_rst_desc_init);
