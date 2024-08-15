// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2024 MediaTek Inc.
 * Author: Guangjie Song <guangjie.song@mediatek.com>
 */

#include "clk-mtk.h"
#include "clk-pll.h"

#include <dt-bindings/clock/mt8196-clk.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>

#define ARMPLL_LL_CON0	0x008
#define ARMPLL_LL_CON1	0x00C
#define ARMPLL_LL_CON2	0x010
#define ARMPLL_LL_CON3	0x014
#define ARMPLL_BL_CON0	0x008
#define ARMPLL_BL_CON1	0x00C
#define ARMPLL_BL_CON2	0x010
#define ARMPLL_BL_CON3	0x014
#define ARMPLL_B_CON0	0x008
#define ARMPLL_B_CON1	0x00C
#define ARMPLL_B_CON2	0x010
#define ARMPLL_B_CON3	0x014
#define CCIPLL_CON0	0x008
#define CCIPLL_CON1	0x00C
#define CCIPLL_CON2	0x010
#define CCIPLL_CON3	0x014
#define PTPPLL_CON0	0x008
#define PTPPLL_CON1	0x00C
#define PTPPLL_CON2	0x010
#define PTPPLL_CON3	0x014

#define MT8196_PLL_FMAX		(3800UL * MHZ)
#define MT8196_PLL_FMIN		(1500UL * MHZ)
#define MT8196_INTEGER_BITS	8

#define PLL(_id, _name, _reg, _en_reg, _en_mask, _pll_en_bit,	\
	    _flags, _rst_bar_mask,				\
	    _pd_reg, _pd_shift, _tuner_reg,			\
	    _tuner_en_reg, _tuner_en_bit,			\
	    _pcw_reg, _pcw_shift, _pcwbits) {			\
		.id = _id,					\
		.name = _name,					\
		.reg = _reg,					\
		.en_reg = _en_reg,				\
		.en_mask = _en_mask,				\
		.pll_en_bit = _pll_en_bit,			\
		.flags = (_flags | CLK_FENC_ENABLE),		\
		.rst_bar_mask = _rst_bar_mask,			\
		.fmax = MT8196_PLL_FMAX,			\
		.fmin = MT8196_PLL_FMIN,			\
		.pd_reg = _pd_reg,				\
		.pd_shift = _pd_shift,				\
		.tuner_reg = _tuner_reg,			\
		.tuner_en_reg = _tuner_en_reg,			\
		.tuner_en_bit = _tuner_en_bit,			\
		.pcw_reg = _pcw_reg,				\
		.pcw_shift = _pcw_shift,			\
		.pcwbits = _pcwbits,				\
		.pcwibits = MT8196_INTEGER_BITS,		\
	}

static const struct mtk_pll_data cpu_bl_plls[] = {
	PLL(CLK_CPBL_ARMPLL_BL, "armpll-bl", ARMPLL_BL_CON0,
		ARMPLL_BL_CON0, 0, 0, PLL_AO, BIT(0),
		ARMPLL_BL_CON1, 24, 0, 0, 0,
		ARMPLL_BL_CON1, 0, 22),
};

static const struct mtk_pll_data cpu_b_plls[] = {
	PLL(CLK_CPB_ARMPLL_B, "armpll-b", ARMPLL_B_CON0,
		ARMPLL_B_CON0, 0, 0, PLL_AO, BIT(0),
		ARMPLL_B_CON1, 24, 0, 0, 0,
		ARMPLL_B_CON1, 0, 22),
};

static const struct mtk_pll_data cpu_ll_plls[] = {
	PLL(CLK_CPLL_ARMPLL_LL, "armpll-ll", ARMPLL_LL_CON0,
		ARMPLL_LL_CON0, 0, 0, PLL_AO, BIT(0),
		ARMPLL_LL_CON1, 24, 0, 0, 0,
		ARMPLL_LL_CON1, 0, 22),
};

static const struct mtk_pll_data cci_plls[] = {
	PLL(CLK_CCIPLL, "ccipll", CCIPLL_CON0,
		CCIPLL_CON0, 0, 0, PLL_AO, BIT(0),
		CCIPLL_CON1, 24, 0, 0, 0,
		CCIPLL_CON1, 0, 22),
};

static const struct mtk_pll_data ptp_plls[] = {
	PLL(CLK_PTPPLL, "ptppll", PTPPLL_CON0,
		PTPPLL_CON0, 0, 0, PLL_AO, BIT(0),
		PTPPLL_CON1, 24, 0, 0, 0,
		PTPPLL_CON1, 0, 22),
};

static int clk_mt8196_registers_mcu_plls(
		struct platform_device *pdev,
		const struct mtk_pll_data *plls,
		int num_plls)
{
	struct clk_hw_onecell_data *clk_data;
	struct device_node *node = pdev->dev.of_node;
	int r;

	clk_data = mtk_alloc_clk_data(num_plls);
	if (!clk_data)
		return -ENOMEM;

	r = mtk_clk_register_plls(node, plls, num_plls, clk_data);
	if (r) {
		mtk_free_clk_data(clk_data);
		return r;
	}

	r = of_clk_add_hw_provider(node, of_clk_hw_onecell_get, clk_data);
	if (r) {
		mtk_clk_unregister_plls(plls, num_plls, clk_data);
		mtk_free_clk_data(clk_data);
		return r;
	}

	return 0;
}

static int clk_mt8196_cpu_bl_probe(struct platform_device *pdev)
{
	return clk_mt8196_registers_mcu_plls(
			pdev, cpu_bl_plls, ARRAY_SIZE(cpu_bl_plls));
}

static int clk_mt8196_cpu_b_probe(struct platform_device *pdev)
{
	return clk_mt8196_registers_mcu_plls(
		pdev, cpu_b_plls, ARRAY_SIZE(cpu_b_plls));
}

static int clk_mt8196_cpu_ll_probe(struct platform_device *pdev)
{
	return clk_mt8196_registers_mcu_plls(
			pdev, cpu_ll_plls, ARRAY_SIZE(cpu_ll_plls));
}

static int clk_mt8196_cci_probe(struct platform_device *pdev)
{
	return clk_mt8196_registers_mcu_plls(
			pdev, cci_plls, ARRAY_SIZE(cci_plls));
}

static int clk_mt8196_ptp_probe(struct platform_device *pdev)
{
	return clk_mt8196_registers_mcu_plls(
			pdev, ptp_plls, ARRAY_SIZE(ptp_plls));
}

static const struct of_device_id of_match_clk_mt8196_mcu[] = {
	{ .compatible = "mediatek,mt8196-armpll_bl_pll_ctrl", .data = clk_mt8196_cpu_bl_probe, },
	{ .compatible = "mediatek,mt8196-armpll_b_pll_ctrl", .data = clk_mt8196_cpu_b_probe, },
	{ .compatible = "mediatek,mt8196-armpll_ll_pll_ctrl", .data = clk_mt8196_cpu_ll_probe, },
	{ .compatible = "mediatek,mt8196-ccipll_pll_ctrl", .data = clk_mt8196_cci_probe, },
	{ .compatible = "mediatek,mt8196-ptppll_pll_ctrl", .data = clk_mt8196_ptp_probe, },
	{ /* sentinel */ }
};

static int clk_mt8196_mcu_probe(struct platform_device *pdev)
{
	int (*clk_probe)(struct platform_device *pd);
	int r;

	clk_probe = of_device_get_match_data(&pdev->dev);
	if (!clk_probe)
		return -EINVAL;

	r = clk_probe(pdev);
	if (r)
		dev_err(&pdev->dev,
			"could not register clock provider: %s: %d\n",
			pdev->name, r);

	return r;
}

static struct platform_driver clk_mt8196_mcu_drv = {
	.probe = clk_mt8196_mcu_probe,
	.driver = {
		.name = "clk-mt8196-mcu",
		.owner = THIS_MODULE,
		.of_match_table = of_match_clk_mt8196_mcu,
	},
};

module_platform_driver(clk_mt8196_mcu_drv);
MODULE_LICENSE("GPL");
