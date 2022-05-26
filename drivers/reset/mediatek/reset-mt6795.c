// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2022 MediaTek Inc.
 */

#include <dt-bindings/reset/mediatek,mt6795-resets.h>
#include <linux/reset/reset-mediatek-sysclk.h>

static u16 mt6795_infra_ao_rst_ofs[] = { 0x30, 0x34 };
static u16 mt6795_peri_rst_ofs[] = { 0x0 };

static u16 mt6795_infra_ao_idx_map[] = {
	[MT6795_INFRA_RST0_SCPSYS_RST]    = 0 * RST_NR_PER_BANK + 5,
	[MT6795_INFRA_RST0_PMIC_WRAP_RST] = 0 * RST_NR_PER_BANK + 7,
	[MT6795_INFRA_RST1_MIPI_DSI_RST]  = 1 * RST_NR_PER_BANK + 4,
	[MT6795_INFRA_RST1_MIPI_CSI_RST]  = 1 * RST_NR_PER_BANK + 7,
	[MT6795_INFRA_RST1_MM_IOMMU_RST]  = 1 * RST_NR_PER_BANK + 15,
};

static u16 mt6795_peri_idx_map[] = {
	[MT6795_PERI_NFI_SW_RST]   = 14,
	[MT6795_PERI_THERM_SW_RST] = 16,
	[MT6795_PERI_MSDC1_SW_RST] = 20,
};

static const struct mtk_clk_rst_desc mt6795_infra_rst_desc = {
	.version = MTK_RST_SET_CLR,
	.rst_bank_ofs = mt6795_infra_ao_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt6795_infra_ao_rst_ofs),
	.rst_idx_map = mt6795_infra_ao_idx_map,
	.rst_idx_map_nr = ARRAY_SIZE(mt6795_infra_ao_idx_map),
};

static const struct mtk_clk_rst_desc mt6795_peri_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt6795_peri_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt6795_peri_rst_ofs),
	.rst_idx_map = mt6795_peri_idx_map,
	.rst_idx_map_nr = ARRAY_SIZE(mt6795_peri_idx_map),
};

static struct mtk_clk_rst_data mt6795_infra_clk_rst_data = {
	.desc = &mt6795_infra_rst_desc,
};

static struct mtk_clk_rst_data mt6795_peri_clk_rst_data = {
	.desc = &mt6795_peri_clk_rst_desc,
};

static int __init mt6795_rst_desc_init(void)
{
	int ret = mtk_rst_register_clk_rst_data(MTK_RST_ID_MT6795_INFRA,
						&mt6795_infra_clk_rst_data);
	if (ret)
		return ret;

	return mtk_rst_register_clk_rst_data(MTK_RST_ID_MT6795_PERI, &mt6795_peri_clk_rst_data);
}

arch_initcall(mt6795_rst_desc_init);
