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
#define GAMMA_LUT_EN					BIT(1)
#define GAMMA_DITHERING					BIT(2)
#define DISP_GAMMA_SIZE				0x0030
#define DISP_GAMMA_BANK				0x0100
#define DISP_GAMMA_LUT				0x0700
#define DISP_GAMMA_LUT1 			0x0b00
#define BANK_MASK					0xfffffffc
#define LUT_10BIT_MASK				0x03ff
#define TABLE_9BIT_SIZE				512
#define LUT_12BIT_MASK				0x0fff
#define TABLE_10BIT_SIZE			1024
#define BANK_SIZE 				256
struct mtk_disp_gamma_data {
	bool has_dither;
	bool lut_diff;
	unsigned int lut_size;
};
unsigned int now_lut_size;
bool now_lut_diff;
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

void mtk_gamma_set_common(void __iomem *regs, struct drm_color_lut *lut_data)
{
	unsigned int i, reg, idx;
	struct drm_color_lut *lut;
	void __iomem *lut_base;
	void __iomem *lut_base_RG;
	void __iomem *lut_base_B;
	void __iomem *lut_base_Bank;
	u32 word;

	if (lut_data) {
		u32 word_RG;
		u32 word_B;
		u32 bank_idx;
		struct drm_color_lut color, even, odd;
		bool lut_12bit;
		lut = lut_data;
		//lut = (struct drm_color_lut *)state->gamma_lut;
		lut_12bit = (now_lut_size == TABLE_10BIT_SIZE);
		reg = readl(regs + DISP_GAMMA_CFG);
		reg = reg | GAMMA_LUT_EN;
		writel(reg, regs + DISP_GAMMA_CFG);
		lut_base_Bank = regs + DISP_GAMMA_BANK;
		lut_base_RG = regs + DISP_GAMMA_LUT;
		lut_base_B = regs + DISP_GAMMA_LUT1;
		lut_base = regs + DISP_GAMMA_LUT;
		if (lut_12bit) {
			for (bank_idx = 0; bank_idx < 4; bank_idx++) {
				writel(bank_idx, lut_base_Bank);
				for (i = BANK_SIZE * bank_idx; i < BANK_SIZE * (bank_idx + 1); i++) {
					color.red = (lut[i].red >> 6) & LUT_12BIT_MASK;
					color.green = (lut[i].green >> 6) & LUT_12BIT_MASK;
					color.blue = (lut[i].blue >> 6) & LUT_12BIT_MASK;
					if (i % 2 && now_lut_diff) {
						odd.red = color.red;
						odd.green = color.green;
						odd.blue = color.blue;
						word_RG = ((odd.green - even.green) << 12) + (odd.red - even.red);
						word_B = (odd.blue - even.blue);
					} else {
						even.red = color.red;
						even.green = color.green;
						even.blue = color.blue;
						word_RG = (even.green << 12) + even.red;
						word_B = even.blue;
					}
					idx = i % BANK_SIZE;
					writel(word_RG, (lut_base_RG + idx * 4));
					writel(word_B, (lut_base_B + idx * 4));
				}
			}
		} else {
				for (int i = 0; i < TABLE_9BIT_SIZE; i++) {
					color.red = (lut[i].red >> 6) & LUT_10BIT_MASK;
					color.green = (lut[i].green >> 6) & LUT_10BIT_MASK;
					color.blue = (lut[i].blue >> 6) & LUT_10BIT_MASK;
					if (i % 2 && now_lut_diff) {
						odd.red = color.red;
						odd.green = color.green;
						odd.blue = color.blue;
						word= ((odd.red - even.red) << 20) + ((odd.green - even.green) << 10) + (odd.blue - even.blue);
					} else {
						even.red = color.red;
						even.green = color.green;
						even.blue = color.blue;
						word = (even.red << 20) + (even.green << 10) + even.blue;
					}
					writel(word, (lut_base + i * 4));
				}
			}
	}
}

unsigned int mtk_gamma_size(unsigned int idx)
{
	return now_lut_size;
}
void mtk_gamma_set(struct device *dev, struct drm_crtc_state *state)
{
	struct mtk_disp_gamma *gamma = dev_get_drvdata(dev);
	bool lut_diff = false;

	if (gamma->data)
		lut_diff = gamma->data->lut_diff;
	if(state->gamma_lut)
		mtk_gamma_set_common(gamma->regs, state->gamma_lut->data);
}

void mtk_gamma_config(struct device *dev, unsigned int w,
		      unsigned int h, unsigned int vrefresh,
		      unsigned int bpc, struct cmdq_pkt *cmdq_pkt)
{
	struct mtk_disp_gamma *gamma = dev_get_drvdata(dev);

	mtk_ddp_write(cmdq_pkt, w << 16 | h, &gamma->cmdq_reg, gamma->regs,
		      DISP_GAMMA_SIZE);
	if (gamma->data) {
		if (gamma->data->lut_size == TABLE_10BIT_SIZE) {
			mtk_dither_set_common(gamma->regs, &gamma->cmdq_reg, bpc,
				      DISP_GAMMA_CFG, GAMMA_DITHERING, cmdq_pkt);
		}
		else if (gamma->data->has_dither) {
			mtk_dither_set_common(gamma->regs, &gamma->cmdq_reg, bpc,
				      DISP_GAMMA_CFG, GAMMA_DITHERING, cmdq_pkt);
		}
	}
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
	now_lut_size = priv->data->lut_size;
	now_lut_diff = priv->data->lut_diff;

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
};

static const struct mtk_disp_gamma_data mt8183_gamma_driver_data = {
	.lut_diff = true,
	.lut_size = 512,
};
static const struct mtk_disp_gamma_data mt8195_gamma_driver_data = {
	.lut_diff = true,
	.lut_size = 1024,
};

static const struct of_device_id mtk_disp_gamma_driver_dt_match[] = {
	{ .compatible = "mediatek,mt8173-disp-gamma",
	  .data = &mt8173_gamma_driver_data},
	{ .compatible = "mediatek,mt8183-disp-gamma",
	  .data = &mt8183_gamma_driver_data},
	{ .compatible = "mediatek,mt8195-disp-gamma",
	  .data = &mt8195_gamma_driver_data},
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
