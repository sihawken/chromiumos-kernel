// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2022 MediaTek Inc.
 */

#include <linux/reset/reset-mediatek-sysclk.h>

#if defined(CONFIG_COMMON_CLK_MT7629_ETHSYS)
static u16 mt7629_eth_rst_ofs[] = { 0x34, };

static const struct mtk_clk_rst_desc mt7629_eth_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt7629_eth_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt7629_eth_rst_ofs),
};

static struct mtk_clk_rst_data mt7629_eth_clk_rst_data = {
	.desc = &mt7629_eth_rst_desc,
};
#endif

#if defined(CONFIG_COMMON_CLK_MT7629_HIFSYS)
static u16 mt7629_hif_rst_ofs[] = { 0x34, };

static const struct mtk_clk_rst_desc mt7629_hif_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt7629_hif_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt7629_hif_rst_ofs),
};

static struct mtk_clk_rst_data mt7629_ssusb_clk_rst_data = {
	.desc = &mt7629_hif_rst_desc,
};

static struct mtk_clk_rst_data mt7629_pcie_clk_rst_data = {
	.desc = &mt7629_hif_rst_desc,
};
#endif

static int __init mt7629_rst_desc_init(void)
{
	int ret = 0;

#if defined(CONFIG_COMMON_CLK_MT7629_ETHSYS)
	ret = mtk_rst_register_clk_rst_data(MTK_RST_ID_MT7629_ETHSYS, &mt7629_eth_clk_rst_data);
	if (ret)
		return ret;
#endif
#if defined(CONFIG_COMMON_CLK_MT7629_HIFSYS)
	ret = mtk_rst_register_clk_rst_data(MTK_RST_ID_MT7629_SSUSBSYS, &mt7629_ssusb_clk_rst_data);
	if (ret)
		return ret;

	ret = mtk_rst_register_clk_rst_data(MTK_RST_ID_MT7629_PCIESYS, &mt7629_pcie_clk_rst_data);
	if (ret)
		return ret;
#endif
	return ret;
}

arch_initcall(mt7629_rst_desc_init);
