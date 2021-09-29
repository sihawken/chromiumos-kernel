// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 * Author: Yunfei Dong <yunfei.dong@mediatek.com>
 */

#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/slab.h>

#include "mtk_vcodec_drv.h"
#include "mtk_vcodec_dec.h"
#include "mtk_vcodec_dec_hw.h"
#include "mtk_vcodec_dec_pm.h"
#include "mtk_vcodec_intr.h"
#include "mtk_vcodec_util.h"

static const struct of_device_id mtk_vdec_comp_ids[] = {
	{
		.compatible = "mediatek,mtk-vcodec-lat",
		.data = (void *)MTK_VDEC_LAT0,
	},
	{
		.compatible = "mediatek,mtk-vcodec-core",
		.data = (void *)MTK_VDEC_CORE,
	},
	{
		.compatible = "mediatek,mtk-vcodec-lat-soc",
		.data = (void *)MTK_VDEC_LAT_SOC,
	},
	{
		.compatible = "mediatek,mtk-vcodec-core1",
		.data = (void *)MTK_VDEC_CORE1,
	},
	{},
};

/* Wake up core context wait_queue */
static void mtk_vdec_comp_wake_up_ctx(struct mtk_vcodec_ctx *ctx,
	unsigned int hw_id)
{
	ctx->int_core_cond[hw_id] = 1;
	wake_up_interruptible(&ctx->core_queue[hw_id]);
}

static irqreturn_t mtk_vdec_comp_irq_handler(int irq, void *priv)
{
	struct mtk_vdec_comp_dev *dev = priv;
	struct mtk_vcodec_ctx *ctx;
	u32 cg_status;
	unsigned int dec_done_status;
	void __iomem *vdec_misc_addr = dev->reg_base[VDEC_COMP_MISC] +
					VDEC_IRQ_CFG_REG;

	ctx = mtk_vcodec_get_curr_ctx(dev->master_dev, dev->comp_idx);

	/* check if HW active or not */
	cg_status = readl(dev->reg_base[VDEC_COMP_SYS]);
	if ((cg_status & VDEC_HW_ACTIVE) != 0) {
		mtk_v4l2_err("vdec active is not 0x0 (0x%08x)",
			cg_status);
		return IRQ_HANDLED;
	}

	dec_done_status = readl(vdec_misc_addr);
	if ((dec_done_status & MTK_VDEC_IRQ_STATUS_DEC_SUCCESS) !=
		MTK_VDEC_IRQ_STATUS_DEC_SUCCESS)
		return IRQ_HANDLED;

	/* clear interrupt */
	writel((readl(vdec_misc_addr) | VDEC_IRQ_CFG), vdec_misc_addr);
	writel((readl(vdec_misc_addr) & ~VDEC_IRQ_CLR), vdec_misc_addr);

	mtk_vdec_comp_wake_up_ctx(ctx, dev->comp_idx);

	mtk_v4l2_debug(3, "wake up ctx %d, dec_done_status=%x",
		ctx->id, dec_done_status);

	return IRQ_HANDLED;
}

static int mtk_vdec_comp_init_irq(struct mtk_vdec_comp_dev *dev)
{
	struct platform_device *pdev = dev->plat_dev;
	int ret;

	dev->dec_irq = platform_get_irq(pdev, 0);
	if (dev->dec_irq < 0) {
		dev_err(&pdev->dev, "Failed to get irq resource");
		return dev->dec_irq;
	}

	ret = devm_request_irq(&pdev->dev, dev->dec_irq,
				mtk_vdec_comp_irq_handler, 0, pdev->name, dev);
	if (ret) {
		dev_err(&pdev->dev, "Failed to install dev->dec_irq %d (%d)",
			dev->dec_irq, ret);
		return -ENOENT;
	}

	disable_irq(dev->dec_irq);
	return 0;
}

static int mtk_vdec_comp_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mtk_vdec_comp_dev *comp_dev;
	struct mtk_vcodec_dev *master_dev;
	int comp_idx;
	const struct of_device_id *of_id;
	int ret;

	if (!dev->parent) {
		dev_err(&pdev->dev, "parent is not ready");
		return -EPROBE_DEFER;
	}

	master_dev = dev_get_drvdata(dev->parent);
	if (!master_dev) {
		dev_err(&pdev->dev, "failed to get master device");
		return -EPROBE_DEFER;
	}

	comp_dev = devm_kzalloc(&pdev->dev, sizeof(*comp_dev), GFP_KERNEL);
	if (!comp_dev)
		return -ENOMEM;

	comp_dev->plat_dev = pdev;
	spin_lock_init(&comp_dev->irqlock);

	of_id = of_match_device(mtk_vdec_comp_ids,&pdev->dev);
	comp_idx = (enum mtk_vdec_hw_id)of_id->data;
	ret = mtk_vcodec_init_dec_pm(comp_dev->plat_dev, &comp_dev->pm);
	if (ret) {
		dev_err(&pdev->dev, "Failed to get mt vcodec clock source");
		return ret;
	}

	comp_dev->reg_base[VDEC_COMP_MISC] =
		devm_platform_ioremap_resource_byname(pdev, "reg-base");
	if (IS_ERR((__force void *)comp_dev->reg_base[VDEC_COMP_MISC])) {
		ret = PTR_ERR((__force void *)comp_dev->reg_base[VDEC_COMP_MISC]);
		goto err;
	}

	if (of_get_property(pdev->dev.of_node, "dma-ranges", NULL))
		dma_set_mask_and_coherent(&pdev->dev, DMA_BIT_MASK(34));

	ret = mtk_vdec_comp_init_irq(comp_dev);
	if (ret) {
		dev_err(&pdev->dev, "Failed to register irq handler.\n");
	}

	dev_err(&pdev->dev, "comp_idx: %d.\n", comp_idx);
	if (comp_idx < MTK_VDEC_HW_MAX) {
		master_dev->comp_dev[comp_idx] = comp_dev;
		comp_dev->comp_idx = comp_idx;
		comp_dev->master_dev = master_dev;
		comp_dev->reg_base[VDEC_COMP_SYS] =
			master_dev->reg_base[VDEC_COMP_SYS];
		set_bit(comp_dev->comp_idx, master_dev->hardware_bitmap);
	}

	platform_set_drvdata(pdev, comp_dev);
	return 0;
err:
	mtk_vcodec_release_dec_pm(&comp_dev->pm);
	return ret;
}

MODULE_DEVICE_TABLE(of, mtk_vdec_comp_ids);
struct platform_driver mtk_vdec_comp_driver = {
	.probe	= mtk_vdec_comp_probe,
	.driver	= {
		.name	= "mtk-vdec-comp",
		.of_match_table = mtk_vdec_comp_ids,
	},
};
