// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/clk.h>
#include <linux/reset.h>
#include <linux/component.h>
#include <linux/of_device.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/soc/mediatek/mtk-cmdq.h>

#include "mtk_drm_ddp_comp.h"
#include "mtk_drm_drv.h"
#include "mtk_disp_drv.h"

#define DISP_REG_MERGE_CTRL		0x000
#define FLD_MERGE_EN BIT(0)
#define FLD_MERGE_RST BIT(4)
#define FLD_MERGE_LR_SWAP BIT(8)
#define FLD_MERGE_DCM_DIS BIT(12)

#define DISP_MERGE_CFG_0		0x010
#define DISP_MERGE_CFG_4		0x020
#define DISP_MERGE_CFG_10		0x038
#define DISP_MERGE_CFG_12		0x040
#define CFG_10_10_1PI_2PO_BUF_MODE	6
#define CFG_10_10_2PI_2PO_BUF_MODE	8
#define DISP_MERGE_CFG_24		0x070
#define DISP_MERGE_CFG_25		0x074

#define DISP_MERGE_CFG_36		0x0a0
#define DISP_MERGE_CFG_36_FLD_ULTRA_EN GENMASK(0, 0)
#define DISP_MERGE_CFG_36_FLD_PREULTRA_EN GENMASK(4, 4)
#define DISP_MERGE_CFG_36_FLD_HALT_FOR_DVFS_EN GENMASK(8, 8)
#define DISP_MERGE_CFG_37		0x0a4
#define DISP_MERGE_CFG_37_FLD_BUFFER_MODE GENMASK(1, 0)
#define DISP_MERGE_CFG_38		0x0a8
#define DISP_MERGE_CFG_38_FLD_VDE_BLOCK_ULTRA GENMASK(0, 0)
#define DISP_MERGE_CFG_38_FLD_VALID_TH_BLOCK_ULTRA GENMASK(4, 4)
#define DISP_MERGE_CFG_38_FLD_ULTRA_FIFO_VALID_TH GENMASK(31, 16)
#define DISP_MERGE_CFG_39		0x0ac
#define DISP_MERGE_CFG_39_FLD_NVDE_FORCE_PREULTRA GENMASK(8, 8)
#define DISP_MERGE_CFG_39_FLD_NVALID_TH_FORCE_PREULTRA GENMASK(12, 12)
#define DISP_MERGE_CFG_39_FLD_PREULTRA_FIFO_VALID_TH GENMASK(31, 16)
#define DISP_MERGE_CFG_40		0x0b0
#define DISP_MERGE_CFG_40_FLD_ULTRA_TH_LOW GENMASK(15, 0)
#define DISP_MERGE_CFG_40_FLD_ULTRA_TH_HIGH GENMASK(31, 16)
#define DISP_MERGE_CFG_41		0x0b4
#define DISP_MERGE_CFG_41_FLD_PREULTRA_TH_LOW GENMASK(15, 0)
#define DISP_MERGE_CFG_41_FLD_PREULTRA_TH_HIGH GENMASK(31, 16)

struct mtk_disp_merge {
	void __iomem *regs;
	struct clk *clk;
	struct clk *async_clk;
	struct cmdq_client_reg		cmdq_reg;
	bool				fifo_en;
};

void mtk_merge_start(struct device *dev)
{
	struct mtk_disp_merge *priv = dev_get_drvdata(dev);

	mtk_ddp_write(NULL, 0x1, &priv->cmdq_reg, priv->regs, DISP_REG_MERGE_CTRL);
}

void mtk_merge_stop(struct device *dev)
{
	struct mtk_disp_merge *priv = dev_get_drvdata(dev);

	mtk_ddp_write(NULL, 0x0, &priv->cmdq_reg, priv->regs, DISP_REG_MERGE_CTRL);

	if (priv->async_clk)
		device_reset_optional(dev);
}

static void mtk_merge_fifo_setting(struct mtk_disp_merge *priv,
				    struct cmdq_pkt *handle)
{
	unsigned int ultra_en = 1;
	unsigned int preultra_en = 1;
	unsigned int halt_for_dvfs_en = 0;
	unsigned int buffer_mode = 3;
	unsigned int ultra_th_low = 0xe10;
	unsigned int ultra_th_high = 0x12c0;
	unsigned int preultra_th_low = 0x12c0;
	unsigned int preultra_th_high = 0x1518;

	mtk_ddp_write_mask(handle, ultra_en << 0 | preultra_en << 4 | halt_for_dvfs_en << 8,
			   &priv->cmdq_reg, priv->regs, DISP_MERGE_CFG_36,
			   DISP_MERGE_CFG_36_FLD_ULTRA_EN | DISP_MERGE_CFG_36_FLD_PREULTRA_EN |
			   DISP_MERGE_CFG_36_FLD_HALT_FOR_DVFS_EN);

	mtk_ddp_write_mask(handle, buffer_mode << 0,
			   &priv->cmdq_reg, priv->regs, DISP_MERGE_CFG_37,
			   DISP_MERGE_CFG_37_FLD_BUFFER_MODE);

	mtk_ddp_write_mask(handle, 0,
			   &priv->cmdq_reg, priv->regs, DISP_MERGE_CFG_38,
			   DISP_MERGE_CFG_38_FLD_VDE_BLOCK_ULTRA |
			   DISP_MERGE_CFG_38_FLD_VALID_TH_BLOCK_ULTRA |
			   DISP_MERGE_CFG_38_FLD_ULTRA_FIFO_VALID_TH);

	mtk_ddp_write_mask(handle, 0,
			   &priv->cmdq_reg, priv->regs, DISP_MERGE_CFG_39,
			   DISP_MERGE_CFG_39_FLD_NVDE_FORCE_PREULTRA |
			   DISP_MERGE_CFG_39_FLD_NVALID_TH_FORCE_PREULTRA |
			   DISP_MERGE_CFG_39_FLD_PREULTRA_FIFO_VALID_TH);

	mtk_ddp_write_mask(handle, ultra_th_low << 0 | ultra_th_high << 16,
			   &priv->cmdq_reg, priv->regs, DISP_MERGE_CFG_40,
			   DISP_MERGE_CFG_40_FLD_ULTRA_TH_LOW |
			   DISP_MERGE_CFG_40_FLD_ULTRA_TH_HIGH);

	mtk_ddp_write_mask(handle, preultra_th_low << 0 | preultra_th_high << 16,
			   &priv->cmdq_reg, priv->regs, DISP_MERGE_CFG_41,
			   DISP_MERGE_CFG_41_FLD_PREULTRA_TH_LOW |
			   DISP_MERGE_CFG_41_FLD_PREULTRA_TH_HIGH);
}

void mtk_merge_config(struct device *dev, unsigned int w,
		      unsigned int h, unsigned int vrefresh,
		      unsigned int bpc, struct cmdq_pkt *handle)
{
	struct mtk_disp_merge *priv = dev_get_drvdata(dev);
	unsigned int mode = CFG_10_10_1PI_2PO_BUF_MODE;

	if (!h || !w) {
		pr_err("%s: input width(%d) or height(%d) is invalid\n",
		       __func__, w, h);
		return;
	}

	if (priv->fifo_en) {
		mtk_merge_fifo_setting(priv, handle);
		mode = CFG_10_10_2PI_2PO_BUF_MODE;
	}

	mtk_ddp_write(handle, (h << 16 | w), &priv->cmdq_reg, priv->regs,
		     DISP_MERGE_CFG_0);

	mtk_ddp_write(handle, (h << 16 | w), &priv->cmdq_reg, priv->regs,
		     DISP_MERGE_CFG_4);

	mtk_ddp_write(handle, (h << 16 | w), &priv->cmdq_reg, priv->regs,
		     DISP_MERGE_CFG_24);

	mtk_ddp_write(handle, (h << 16 | w), &priv->cmdq_reg, priv->regs,
		     DISP_MERGE_CFG_25);

	/* no swap */
	mtk_ddp_write_mask(handle, 0, &priv->cmdq_reg, priv->regs,
			   DISP_MERGE_CFG_10, 0x1f);

	mtk_ddp_write_mask(handle, mode, &priv->cmdq_reg, priv->regs,
			   DISP_MERGE_CFG_12, 0x1f);
}

int mtk_merge_clk_enable(struct device *dev)
{
	int ret = 0;
	struct mtk_disp_merge *priv = dev_get_drvdata(dev);

	ret = clk_prepare_enable(priv->clk);
	if (ret)
		pr_err("merge clk prepare enable failed\n");

	if (priv->async_clk) {
		ret = clk_prepare_enable(priv->async_clk);
		if (ret)
			pr_err("async clk prepare enable failed\n");
	}

	return ret;
}

void mtk_merge_clk_disable(struct device *dev)
{
	struct mtk_disp_merge *priv = dev_get_drvdata(dev);

	if (priv->async_clk)
		clk_disable_unprepare(priv->async_clk);

	clk_disable_unprepare(priv->clk);
}

static int mtk_disp_merge_bind(struct device *dev, struct device *master,
			       void *data)
{
	return 0;
}

static void mtk_disp_merge_unbind(struct device *dev, struct device *master,
				  void *data)
{
}

static const struct component_ops mtk_disp_merge_component_ops = {
	.bind	= mtk_disp_merge_bind,
	.unbind = mtk_disp_merge_unbind,
};

static int mtk_disp_merge_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct resource *res;
	struct mtk_disp_merge *priv;
	int ret;

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	priv->regs = devm_ioremap_resource(dev, res);
	if (IS_ERR(priv->regs)) {
		dev_err(dev, "failed to ioremap merge\n");
		return PTR_ERR(priv->regs);
	}

	priv->clk = devm_clk_get(dev, NULL);
	if (IS_ERR(priv->clk)) {
		dev_err(dev, "failed to get merge clk\n");
		return PTR_ERR(priv->clk);
	}

	priv->async_clk = of_clk_get(dev->of_node, 1);
	if (IS_ERR(priv->async_clk)) {
		ret = PTR_ERR(priv->async_clk);
		dev_dbg(dev, "No merge async clock: %d\n", ret);
		priv->async_clk = NULL;
	}

#if IS_REACHABLE(CONFIG_MTK_CMDQ)
	ret = cmdq_dev_get_client_reg(dev, &priv->cmdq_reg, 0);
	if (ret)
		dev_dbg(dev, "get mediatek,gce-client-reg fail!\n");
#endif

	priv->fifo_en = of_property_read_bool(dev->of_node,
		"mediatek,merge-fifo-en");

	platform_set_drvdata(pdev, priv);

	ret = component_add(dev, &mtk_disp_merge_component_ops);
	if (ret != 0)
		dev_err(dev, "Failed to add component: %d\n", ret);

	return ret;
}

static int mtk_disp_merge_remove(struct platform_device *pdev)
{
	component_del(&pdev->dev, &mtk_disp_merge_component_ops);

	return 0;
}

static const struct of_device_id mtk_disp_merge_driver_dt_match[] = {
	{ .compatible = "mediatek,mt8195-disp-merge", },
	{},
};

MODULE_DEVICE_TABLE(of, mtk_disp_merge_driver_dt_match);

struct platform_driver mtk_disp_merge_driver = {
	.probe = mtk_disp_merge_probe,
	.remove = mtk_disp_merge_remove,
	.driver = {
		.name = "mediatek-disp-merge",
		.owner = THIS_MODULE,
		.of_match_table = mtk_disp_merge_driver_dt_match,
	},
};
