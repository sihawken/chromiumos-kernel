// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2022 MediaTek Inc.
 */

#include <dt-bindings/reset/mt8195-resets.h>
#include <linux/reset/reset-mediatek-sysclk.h>

static u16 mt8195_infra_ao_idx_map[] = {
	[MT8195_INFRA_RST0_THERM_CTRL_SWRST] = 0 * RST_NR_PER_BANK + 0,
	[MT8195_INFRA_RST2_USBSIF_P1_SWRST] = 2 * RST_NR_PER_BANK + 18,
	[MT8195_INFRA_RST2_PCIE_P0_SWRST] = 2 * RST_NR_PER_BANK + 26,
	[MT8195_INFRA_RST2_PCIE_P1_SWRST] = 2 * RST_NR_PER_BANK + 27,
	[MT8195_INFRA_RST3_THERM_CTRL_PTP_SWRST] = 3 * RST_NR_PER_BANK + 5,
	[MT8195_INFRA_RST4_THERM_CTRL_MCU_SWRST] = 4 * RST_NR_PER_BANK + 10,
};

static u16 mt8195_infra_ao_rst_ofs[] = {
	INFRA_RST0_SET_OFFSET,
	INFRA_RST1_SET_OFFSET,
	INFRA_RST2_SET_OFFSET,
	INFRA_RST3_SET_OFFSET,
	INFRA_RST4_SET_OFFSET,
};

static struct mtk_clk_rst_desc mt8195_rst_desc = {
	.version = MTK_RST_SET_CLR,
	.rst_bank_ofs = mt8195_infra_ao_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt8195_infra_ao_rst_ofs),
	.rst_idx_map = mt8195_infra_ao_idx_map,
	.rst_idx_map_nr = ARRAY_SIZE(mt8195_infra_ao_idx_map),
};

static struct mtk_clk_rst_data mt8195_clk_rst_data = {
	.desc = &mt8195_rst_desc,
};

static int __init mt8195_rst_desc_init(void)
{
	return mtk_rst_register_clk_rst_data(MTK_RST_ID_MT8195_INFRA_AO, &mt8195_clk_rst_data);
}

arch_initcall(mt8195_rst_desc_init);
