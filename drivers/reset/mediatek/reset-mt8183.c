// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2022 MediaTek Inc.
 */

#include <linux/reset/reset-mediatek-sysclk.h>

static u16 mt8183_infra_ao_rst_ofs[] = {
	INFRA_RST0_SET_OFFSET,
	INFRA_RST1_SET_OFFSET,
	INFRA_RST2_SET_OFFSET,
	INFRA_RST3_SET_OFFSET,
};

static struct mtk_clk_rst_desc mt8183_rst_desc = {
	.version = MTK_RST_SET_CLR,
	.rst_bank_ofs = mt8183_infra_ao_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt8183_infra_ao_rst_ofs),
};

static struct mtk_clk_rst_data mt8183_clk_rst_data = {
	.desc = &mt8183_rst_desc,
};

static int __init mt8183_rst_desc_init(void)
{
	return mtk_rst_register_clk_rst_data(MTK_RST_ID_MT8183_INFRA, &mt8183_clk_rst_data);
}

arch_initcall(mt8183_rst_desc_init);
