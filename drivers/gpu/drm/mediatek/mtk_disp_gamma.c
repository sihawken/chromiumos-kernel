// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/clk.h>
#include <linux/component.h>
#include <linux/module.h>
#include <linux/of_device.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/soc/mediatek/mtk-cmdq.h>

#include "mtk_disp_drv.h"
#include "mtk_drm_crtc.h"
#include "mtk_drm_ddp_comp.h"

#define DISP_GAMMA_EN				0x0000
#define GAMMA_EN					BIT(0)
#define DISP_GAMMA_CFG				0x0020
#define RELAY_MODE					BIT(0)
#define GAMMA_LUT_EN					BIT(1)
#define GAMMA_DITHERING					BIT(2)
#define DISP_GAMMA_SIZE				0x0030
#define DISP_GAMMA_BANK				0x0100
#define DISP_GAMMA_LUT				0x0700
#define DISP_GAMMA_LUT1				0x0b00

#define LUT_10BIT_MASK				0x03ff
#define LUT_SIZE_DEFAULT			512 /* for setting gamma lut from AAL */
#define LUT_BITS_DEFAULT			10
#define LUT_INPUT_BITS				16 /* input lut bit from application */

struct mtk_disp_gamma_data {
	bool has_dither;
	bool lut_diff;
	u16 lut_size;
	u8 lut_bits;
	u16 bank_size;
};

/*
 * struct mtk_disp_gamma - DISP_GAMMA driver structure
 */
struct mtk_disp_gamma {
	struct clk *clk;
	void __iomem *regs;
	struct cmdq_client_reg cmdq_reg;
	const struct mtk_disp_gamma_data *data;
};

int mtk_gamma_clk_enable(struct device *dev)
{
	struct mtk_disp_gamma *gamma = dev_get_drvdata(dev);

	return clk_prepare_enable(gamma->clk);
}

void mtk_gamma_clk_disable(struct device *dev)
{
	struct mtk_disp_gamma *gamma = dev_get_drvdata(dev);

	clk_disable_unprepare(gamma->clk);
}

unsigned int mtk_gamma_get_size(struct device *dev)
{
	struct mtk_disp_gamma *gamma = dev_get_drvdata(dev);
	unsigned int lut_size = LUT_SIZE_DEFAULT;

	if (gamma && gamma->data)
		lut_size = gamma->data->lut_size;

	return lut_size;
}

void mtk_gamma_set_common(struct device *dev, void __iomem *regs, struct drm_crtc_state *state)
{
	struct mtk_disp_gamma *gamma = dev_get_drvdata(dev);
	bool lut_diff = false;
	u16 lut_size = LUT_SIZE_DEFAULT;
	u16 bank_size = lut_size;
	u8 lut_bits = LUT_BITS_DEFAULT;
	u8 shift_bits;
	unsigned int i, j, reg, bank_num;
	struct drm_color_lut *lut;
	void __iomem *lut_base, *lut1_base;
	u32 word, word1, mask;

	if (gamma && gamma->data) {
		lut_diff = gamma->data->lut_diff;
		lut_size = gamma->data->lut_size;
		lut_bits = gamma->data->lut_bits;
		bank_size = gamma->data->bank_size;
	}

	bank_num = lut_size / bank_size;
	shift_bits = LUT_INPUT_BITS - lut_bits;
	mask = GENMASK(lut_bits - 1, 0);

	if (state->gamma_lut) {
		reg = readl(regs + DISP_GAMMA_CFG);
		reg = reg & ~RELAY_MODE;
		reg = reg | GAMMA_LUT_EN;
		writel(reg, regs + DISP_GAMMA_CFG);
		lut_base = regs + DISP_GAMMA_LUT;
		lut1_base = regs + DISP_GAMMA_LUT1;
		lut = (struct drm_color_lut *)state->gamma_lut->data;
		for (j = 0; j < bank_num; j++) {
			writel(j, regs + DISP_GAMMA_BANK);
			for (i = 0; i < bank_size; i++) {
				struct drm_color_lut input;

				input.red = (lut[i].red >> shift_bits) & mask;
				input.green = (lut[i].green >> shift_bits) & mask;
				input.blue = (lut[i].blue >> shift_bits) & mask;
				if (!lut_diff || i % 2 == 0) {
					word = (lut_bits == 12) ?
					       (input.red + (input.green << 12)) :
					       ((input.red << 20) + (input.green << 10) +
						input.blue);
					word1 = input.blue;
				} else {
					struct drm_color_lut diff;

					diff.red = input.red  -
						   ((lut[i - 1].red >> shift_bits) & mask);
					diff.green = input.green -
						     ((lut[i - 1].green >> shift_bits & mask));
					diff.blue = input.blue -
						    ((lut[i - 1].blue >> shift_bits) & mask);

					word = (lut_bits == 12) ?
					       (input.red + (input.green << 12)) :
					       (diff.red << 20) + (diff.green << 10) + diff.blue;
					word1 = input.blue;
				}

				writel(word, (lut_base + i * 4));
				if (lut_bits == 12)
					writel(word1, (lut1_base + i * 4));
			}
		}
	}
}

void mtk_gamma_set(struct device *dev, struct drm_crtc_state *state)
{
	struct mtk_disp_gamma *gamma = dev_get_drvdata(dev);

	mtk_gamma_set_common(dev, gamma->regs, state);
}

void mtk_gamma_config(struct device *dev, unsigned int w,
		      unsigned int h, unsigned int vrefresh,
		      unsigned int bpc, struct cmdq_pkt *cmdq_pkt)
{
	struct mtk_disp_gamma *gamma = dev_get_drvdata(dev);

	mtk_ddp_write(cmdq_pkt, h << 16 | w, &gamma->cmdq_reg, gamma->regs,
		      DISP_GAMMA_SIZE);
	if (gamma->data && gamma->data->has_dither)
		mtk_dither_set_common(gamma->regs, &gamma->cmdq_reg, bpc,
				      DISP_GAMMA_CFG, GAMMA_DITHERING, cmdq_pkt);
}

void mtk_gamma_start(struct device *dev)
{
	struct mtk_disp_gamma *gamma = dev_get_drvdata(dev);

	writel(GAMMA_EN, gamma->regs + DISP_GAMMA_EN);
}

void mtk_gamma_stop(struct device *dev)
{
	struct mtk_disp_gamma *gamma = dev_get_drvdata(dev);

	writel_relaxed(0x0, gamma->regs + DISP_GAMMA_EN);
}

static int mtk_disp_gamma_bind(struct device *dev, struct device *master,
			       void *data)
{
	return 0;
}

static void mtk_disp_gamma_unbind(struct device *dev, struct device *master,
				  void *data)
{
}

static const struct component_ops mtk_disp_gamma_component_ops = {
	.bind	= mtk_disp_gamma_bind,
	.unbind = mtk_disp_gamma_unbind,
};

static int mtk_disp_gamma_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mtk_disp_gamma *priv;
	struct resource *res;
	int ret;

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->clk = devm_clk_get(dev, NULL);
	if (IS_ERR(priv->clk)) {
		dev_err(dev, "failed to get gamma clk\n");
		return PTR_ERR(priv->clk);
	}

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	priv->regs = devm_ioremap_resource(dev, res);
	if (IS_ERR(priv->regs)) {
		dev_err(dev, "failed to ioremap gamma\n");
		return PTR_ERR(priv->regs);
	}

#if IS_REACHABLE(CONFIG_MTK_CMDQ)
	ret = cmdq_dev_get_client_reg(dev, &priv->cmdq_reg, 0);
	if (ret)
		dev_dbg(dev, "get mediatek,gce-client-reg fail!\n");
#endif

	priv->data = of_device_get_match_data(dev);
	platform_set_drvdata(pdev, priv);

	ret = component_add(dev, &mtk_disp_gamma_component_ops);
	if (ret)
		dev_err(dev, "Failed to add component: %d\n", ret);

	return ret;
}

static int mtk_disp_gamma_remove(struct platform_device *pdev)
{
	component_del(&pdev->dev, &mtk_disp_gamma_component_ops);

	return 0;
}

static const struct mtk_disp_gamma_data mt8173_gamma_driver_data = {
	.has_dither = true,
	.lut_size = 512,
	.lut_bits = 10,
};

static const struct mtk_disp_gamma_data mt8183_gamma_driver_data = {
	.lut_diff = true,
	.lut_size = 512,
	.lut_bits = 10,
};

static const struct mtk_disp_gamma_data mt8195_gamma_driver_data = {
	.lut_diff = true,
	.lut_size = 512,
	.lut_bits = 10,
	.bank_size = 256,
};

static const struct of_device_id mtk_disp_gamma_driver_dt_match[] = {
	{ .compatible = "mediatek,mt8173-disp-gamma",
	  .data = &mt8173_gamma_driver_data},
	{ .compatible = "mediatek,mt8183-disp-gamma",
	  .data = &mt8183_gamma_driver_data},
	{ .compatible = "mediatek,mt8195-disp-gamma",
	  .data = &mt8195_gamma_driver_data},
	{},
};
MODULE_DEVICE_TABLE(of, mtk_disp_gamma_driver_dt_match);

struct platform_driver mtk_disp_gamma_driver = {
	.probe		= mtk_disp_gamma_probe,
	.remove		= mtk_disp_gamma_remove,
	.driver		= {
		.name	= "mediatek-disp-gamma",
		.owner	= THIS_MODULE,
		.of_match_table = mtk_disp_gamma_driver_dt_match,
	},
};
