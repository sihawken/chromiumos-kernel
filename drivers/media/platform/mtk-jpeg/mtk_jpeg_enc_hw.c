// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2019 MediaTek Inc.
 * Author: Xia Jiang <xia.jiang@mediatek.com>
 *
 */

#include <linux/io.h>
#include <linux/kernel.h>
#include <media/videobuf2-core.h>
#include <media/videobuf2-dma-contig.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/slab.h>
#include <linux/component.h>
#include <linux/clk.h>
#include <linux/pm_runtime.h>


#include "mtk_jpeg_enc_hw.h"
#include "mtk_jpeg_core.h"


static const struct mtk_jpeg_enc_qlt mtk_jpeg_enc_quality[] = {
	{.quality_param = 34, .hardware_value = JPEG_ENC_QUALITY_Q34},
	{.quality_param = 39, .hardware_value = JPEG_ENC_QUALITY_Q39},
	{.quality_param = 48, .hardware_value = JPEG_ENC_QUALITY_Q48},
	{.quality_param = 60, .hardware_value = JPEG_ENC_QUALITY_Q60},
	{.quality_param = 64, .hardware_value = JPEG_ENC_QUALITY_Q64},
	{.quality_param = 68, .hardware_value = JPEG_ENC_QUALITY_Q68},
	{.quality_param = 74, .hardware_value = JPEG_ENC_QUALITY_Q74},
	{.quality_param = 80, .hardware_value = JPEG_ENC_QUALITY_Q80},
	{.quality_param = 82, .hardware_value = JPEG_ENC_QUALITY_Q82},
	{.quality_param = 84, .hardware_value = JPEG_ENC_QUALITY_Q84},
	{.quality_param = 87, .hardware_value = JPEG_ENC_QUALITY_Q87},
	{.quality_param = 90, .hardware_value = JPEG_ENC_QUALITY_Q90},
	{.quality_param = 92, .hardware_value = JPEG_ENC_QUALITY_Q92},
	{.quality_param = 95, .hardware_value = JPEG_ENC_QUALITY_Q95},
	{.quality_param = 97, .hardware_value = JPEG_ENC_QUALITY_Q97},
};

typedef irqreturn_t (*jpegenc_irq_handler)(int irq, void *priv);

static int mtk_jpegenc_hw_bind(struct device *dev,
			       struct device *master, void *data)
{
	struct mtk_jpeg_dev *comp_priv = dev_get_drvdata(dev);
	struct mtk_jpeg_dev *master_priv = data;
	int i;

	for (i = 0; i < MTK_JPEGENC_HW_MAX; i++) {
		if (dev->of_node != master_priv->component_node[i])
			continue;
		master_priv->hw_dev[i] = comp_priv;
		comp_priv->comp_idx = i;
		master_priv->reg_base[i] = comp_priv->reg_base[MTK_JPEGENC_HW0];
		break;
	}
	if (i == MTK_JPEGENC_HW_MAX) {
		dev_err(dev, "Failed to get component node\n");
		return -EINVAL;
	}
	return 0;
}

static void mtk_jpegenc_hw_unbind(struct device *dev,
				  struct device *master, void *data)
{
	struct mtk_jpeg_dev *comp_priv = dev_get_drvdata(dev);

	comp_priv->reg_base[MTK_JPEGENC_HW0] = 0;
}

static const struct component_ops mtk_jpegenc_hw_component_ops = {
	.bind = mtk_jpegenc_hw_bind,
	.unbind = mtk_jpegenc_hw_unbind,
};

int mtk_jpegenc_init_pm(struct mtk_jpeg_dev *mtkdev)
{
	struct platform_device *pdev;
	struct mtk_jpegenc_pm *pm;
	struct mtk_jpegenc_clk *jpegenc_clk;
	struct mtk_jpegenc_clk_info *clk_info;
	int i = 0, ret = 0;

	pdev = mtkdev->plat_dev;
	pm = &mtkdev->pm;
	pm->mtkdev = mtkdev;

	jpegenc_clk = &pm->venc_clk;
	pm->dev = &pdev->dev;
	jpegenc_clk->clk_num =
		of_property_count_strings(pdev->dev.of_node, "clock-names");
	if (jpegenc_clk->clk_num > 0) {
		jpegenc_clk->clk_info = devm_kcalloc(&pdev->dev,
						     jpegenc_clk->clk_num,
						     sizeof(*clk_info),
						     GFP_KERNEL);
		if (!jpegenc_clk->clk_info)
			return -ENOMEM;
	} else {
		pr_err("Failed to get jpegenc clock count\n");
		return -EINVAL;
	}

	for (i = 0; i < jpegenc_clk->clk_num; i++) {
		clk_info = &jpegenc_clk->clk_info[i];
		ret = of_property_read_string_index(pdev->dev.of_node,
						    "clock-names", i,
						    &clk_info->clk_name);
		if (ret) {
			pr_err("Failed to get jpegenc clock name id = %d", i);
			return ret;
		}

		clk_info->jpegenc_clk = devm_clk_get(&pdev->dev,
						     clk_info->clk_name);
		if (IS_ERR(clk_info->jpegenc_clk)) {
			pr_err("devm_clk_get (%d)%s fail",
			       i, clk_info->clk_name);
			return PTR_ERR(clk_info->jpegenc_clk);
		}
	}

	pm_runtime_enable(&pdev->dev);
	return ret;
}

void mtk_jpegenc_release_pm(struct mtk_jpeg_dev *dev)
{
	pm_runtime_disable(dev->pm.dev);
}

void mtk_jpeg_enc_reset(void __iomem *base)
{
	writel(0, base + JPEG_ENC_RSTB);
	writel(JPEG_ENC_RESET_BIT, base + JPEG_ENC_RSTB);
	writel(0, base + JPEG_ENC_CODEC_SEL);
}

u32 mtk_jpeg_enc_get_file_size(void __iomem *base)
{
	return readl(base + JPEG_ENC_DMA_ADDR0) -
	       readl(base + JPEG_ENC_DST_ADDR0);
}

void mtk_jpeg_enc_start(void __iomem *base)
{
	u32 value;

	value = readl(base + JPEG_ENC_CTRL);
	value |= JPEG_ENC_CTRL_INT_EN_BIT | JPEG_ENC_CTRL_ENABLE_BIT;
	writel(value, base + JPEG_ENC_CTRL);
}

void mtk_jpeg_set_enc_src(struct mtk_jpeg_ctx *ctx,  void __iomem *base,
			  struct vb2_buffer *src_buf)
{
	int i;
	dma_addr_t dma_addr;

	for (i = 0; i < src_buf->num_planes; i++) {
		dma_addr = vb2_dma_contig_plane_dma_addr(src_buf, i) +
			   src_buf->planes[i].data_offset;
		if (!i)
			writel(dma_addr, base + JPEG_ENC_SRC_LUMA_ADDR);
		else
			writel(dma_addr, base + JPEG_ENC_SRC_CHROMA_ADDR);
	}
}

void mtk_jpeg_set_enc_dst(struct mtk_jpeg_ctx *ctx, void __iomem *base,
			  struct vb2_buffer *dst_buf)
{
	dma_addr_t dma_addr;
	size_t size;
	u32 dma_addr_offset;
	u32 dma_addr_offsetmask;

	dma_addr = vb2_dma_contig_plane_dma_addr(dst_buf, 0);
	dma_addr_offset = ctx->enable_exif ? MTK_JPEG_MAX_EXIF_SIZE : 0;
	dma_addr_offsetmask = dma_addr & JPEG_ENC_DST_ADDR_OFFSET_MASK;
	size = vb2_plane_size(dst_buf, 0);

	writel(dma_addr_offset & ~0xf, base + JPEG_ENC_OFFSET_ADDR);
	writel(dma_addr_offsetmask & 0xf, base + JPEG_ENC_BYTE_OFFSET_MASK);
	writel(dma_addr & ~0xf, base + JPEG_ENC_DST_ADDR0);
	writel((dma_addr + size) & ~0xf, base + JPEG_ENC_STALL_ADDR0);
}

void mtk_jpeg_set_enc_params(struct mtk_jpeg_ctx *ctx,  void __iomem *base)
{
	u32 value;
	u32 width = ctx->out_q.enc_crop_rect.width;
	u32 height = ctx->out_q.enc_crop_rect.height;
	u32 enc_format = ctx->out_q.fmt->fourcc;
	u32 bytesperline = ctx->out_q.pix_mp.plane_fmt[0].bytesperline;
	u32 blk_num;
	u32 img_stride;
	u32 mem_stride;
	u32 i, enc_quality;

	value = width << 16 | height;
	writel(value, base + JPEG_ENC_IMG_SIZE);

	if (enc_format == V4L2_PIX_FMT_NV12M ||
	    enc_format == V4L2_PIX_FMT_NV21M)
	    /*
	     * Total 8 x 8 block number of luma and chroma.
	     * The number of blocks is counted from 0.
	     */
		blk_num = DIV_ROUND_UP(width, 16) *
			  DIV_ROUND_UP(height, 16) * 6 - 1;
	else
		blk_num = DIV_ROUND_UP(width, 16) *
			  DIV_ROUND_UP(height, 8) * 4 - 1;
	writel(blk_num, base + JPEG_ENC_BLK_NUM);

	if (enc_format == V4L2_PIX_FMT_NV12M ||
	    enc_format == V4L2_PIX_FMT_NV21M) {
		/* 4:2:0 */
		img_stride = round_up(width, 16);
		mem_stride = bytesperline;
	} else {
		/* 4:2:2 */
		img_stride = round_up(width * 2, 32);
		mem_stride = img_stride;
	}
	writel(img_stride, base + JPEG_ENC_IMG_STRIDE);
	writel(mem_stride, base + JPEG_ENC_STRIDE);

	enc_quality = mtk_jpeg_enc_quality[0].hardware_value;
	for (i = 0; i < ARRAY_SIZE(mtk_jpeg_enc_quality); i++) {
		if (ctx->enc_quality <= mtk_jpeg_enc_quality[i].quality_param) {
			enc_quality = mtk_jpeg_enc_quality[i].hardware_value;
			break;
		}
	}
	writel(enc_quality, base + JPEG_ENC_QUALITY);

	value = readl(base + JPEG_ENC_CTRL);
	value &= ~JPEG_ENC_CTRL_YUV_FORMAT_MASK;
	value |= (ctx->out_q.fmt->hw_format & 3) << 3;
	if (ctx->enable_exif)
		value |= JPEG_ENC_CTRL_FILE_FORMAT_BIT;
	else
		value &= ~JPEG_ENC_CTRL_FILE_FORMAT_BIT;
	if (ctx->restart_interval)
		value |= JPEG_ENC_CTRL_RESTART_EN_BIT;
	else
		value &= ~JPEG_ENC_CTRL_RESTART_EN_BIT;
	writel(value, base + JPEG_ENC_CTRL);

	writel(ctx->restart_interval, base + JPEG_ENC_RST_MCU_NUM);
}

static int mtk_jpegenc_hw_init_irq(struct mtk_jpeg_dev *dev,
				   jpegenc_irq_handler irq_handler)
{
	struct platform_device *pdev = dev->plat_dev;
	int ret;

	dev->jpegenc_irq = platform_get_irq(pdev, 0);
	if (dev->jpegenc_irq < 0) {
		dev_err(&pdev->dev, "Failed to get irq resource");
		return dev->jpegenc_irq;
	}

	ret = devm_request_irq(&pdev->dev, dev->jpegenc_irq,
			       irq_handler, 0, pdev->name, dev);
	if (ret) {
		dev_err(&pdev->dev, "Failed to install dev->jpegenc_irq %d (%d)",
			dev->jpegenc_irq, ret);

		return -ENOENT;
	}

	//disable_irq(dev->jpegenc_irq);
	return 0;
}

static int mtk_jpegenc_hw_probe(struct platform_device *pdev)
{
	struct mtk_jpeg_dev *dev;
	jpegenc_irq_handler irq_handler;
	int ret;

	dev = devm_kzalloc(&pdev->dev, sizeof(*dev), GFP_KERNEL);
	if (!dev)
		return -ENOMEM;
	dev->plat_dev = pdev;
	spin_lock_init(&dev->irqlock);
	mutex_init(&dev->dev_mutex);
	atomic_set(&dev->hw_rdy, 1U);
	spin_lock_init(&dev->hw_lock);

	dev->hw_state = MTK_JPEG_HW_IDLE;
	INIT_DELAYED_WORK(&dev->job_timeout_work, mtk_jpegenc_timeout_work);

	ret = mtk_jpegenc_init_pm(dev);
	if (ret) {
		dev_err(&pdev->dev, "Failed to get jpeg enc clock source");
		return ret;
	}

	dev->reg_base[MTK_JPEGENC_HW0] =
		devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR((__force void *)dev->reg_base[MTK_JPEGENC_HW0])) {
		ret = PTR_ERR((__force void *)dev->reg_base[MTK_JPEGENC_HW0]);
		goto err;
	}

	irq_handler = of_device_get_match_data(&pdev->dev);
	if (!irq_handler) {
		dev_err(&pdev->dev, "Failed to get match data.\n");
		goto err;
	}

	ret = mtk_jpegenc_hw_init_irq(dev, irq_handler);
	if (ret) {
		dev_err(&pdev->dev, "Failed to register JPEGENC irq handler.\n");
		goto err;
	}

	platform_set_drvdata(pdev, dev);

	ret = component_add(&pdev->dev, &mtk_jpegenc_hw_component_ops);
	if (ret) {
		dev_err(&pdev->dev, "Failed to component_add: %d\n", ret);
		goto err;
	}

	return 0;

err:
	mtk_jpegenc_release_pm(dev);
	return ret;
}

static const struct of_device_id mtk_jpegenc_hw_ids[] = {
	{
		.compatible = "mediatek,mt8195-jpgenc0",
		.data = mtk_jpegenc_hw_irq_handler,
	},
	{	.compatible = "mediatek,mt8195-jpgenc1",
		.data = mtk_jpegenc_hw_irq_handler,
	},
	{},
};
MODULE_DEVICE_TABLE(of, mtk_jpegenc_hw_ids);

struct platform_driver mtk_jpegenc_hw_driver = {
	.probe	= mtk_jpegenc_hw_probe,
	.driver	= {
		.name	= "mtk-jpegenc-hw",
		.of_match_table = mtk_jpegenc_hw_ids,
	},
};

