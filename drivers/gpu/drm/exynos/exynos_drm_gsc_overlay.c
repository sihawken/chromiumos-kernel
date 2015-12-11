/*
 * Copyright (C) 2015 Google, Inc.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */
#include <linux/clk.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of_platform.h>
#include <linux/pm_runtime.h>

#include <drm/drm_crtc.h>

#include "exynos_drm_fb.h"
#include "exynos_drm_gem.h"
#include "exynos_drm_gsc_overlay.h"
#include "exynos_drm_gsc_master.h"
#include "exynos_drm_iommu.h"
#include "regs-gsc.h"

struct gsc_context {
	int id;
	atomic_t is_on;
	void __iomem *regs;
	struct clk *gsc_clk;
	struct exynos_drm_subdrv subdrv;
};

#define get_gsc_context(dev) platform_get_drvdata(to_platform_device(dev))

static int gsc_wait_reset(struct gsc_context *ctx)
{
	unsigned long end = jiffies + msecs_to_jiffies(50);
	u32 val;

	DRM_DEBUG_KMS("[GSC:%d]\n", ctx->id);

	while (time_before(jiffies, end)) {
		val = readl(ctx->regs + GSC_SW_RESET);
		if (!val)
			return 0;
		usleep_range(10, 20);
	}

	DRM_ERROR("timed out\n");
	return -EBUSY;
}

static int gsc_wait_enable(struct gsc_context *ctx, bool enable)
{
	unsigned long end = jiffies + msecs_to_jiffies(50);
	u32 val;

	DRM_DEBUG_KMS("[GSC:%d]\n", ctx->id);

	while (time_before(jiffies, end)) {
		val = readl(ctx->regs + GSC_ENABLE);
		if ((val & GSC_ENABLE_OP_STATUS) ==
				(enable ? GSC_ENABLE_OP_STATUS : 0))
			return 0;
		usleep_range(10, 20);
	}

	DRM_ERROR("timed out\n");
	return -EBUSY;
}

static int gsc_input_config(struct gsc_context *ctx, struct drm_framebuffer *fb,
		u32 in_width, u32 in_height)
{
	struct exynos_drm_fb *exynos_fb = to_exynos_fb(fb);
	struct exynos_drm_gem_buf *buffers[MAX_FB_BUFFER] = {0};
	int i;

	DRM_DEBUG_KMS("[GSC:%d] [FB:%d]\n", ctx->id, DRM_BASE_ID(fb));

	for (i = 0; i < exynos_fb->buf_cnt; i++) {
		buffers[i] = exynos_drm_fb_buffer(exynos_fb, i);
		if (buffers[i]->dma_addr & 0x7) {
			DRM_ERROR("FB dma_addr %X not 8 byte aligned\n",
				buffers[i]->dma_addr);
			return -EINVAL;
		}
	}

	if (fb->width & 0xF) {
		DRM_ERROR("FB width %d not 16 byte aligned\n", fb->width);
		return -EINVAL;
	}

	if (fb->height & 0x7) {
		DRM_ERROR("FB height %d not 8 byte aligned\n", fb->height);
		return -EINVAL;
	}

	/* TODO: Enable all GSC supported formats. */
	if (fb->pixel_format != DRM_FORMAT_NV12) {
		DRM_ERROR("FB pixel_format %X unsupported\n", fb->pixel_format);
		return -EINVAL;
	}

	writel(GSC_IN_YUV420_2P, ctx->regs + GSC_IN_CON);

	writel(GSC_SRCIMG_WIDTH(fb->width) | GSC_SRCIMG_HEIGHT(fb->height),
		ctx->regs + GSC_SRCIMG_SIZE);

	/* TODO: Support x, y offsets inside fb */
	writel(0, ctx->regs + GSC_SRCIMG_OFFSET);

	writel(GSC_CROPPED_WIDTH(in_width) | GSC_CROPPED_HEIGHT(in_height),
		ctx->regs + GSC_CROPPED_SIZE);

	/* Round-robin all 4 slots */
	for (i = 0; i < 4; i++) {
		writel(buffers[0]->dma_addr + fb->offsets[0],
				ctx->regs + GSC_IN_BASE_ADDR_Y(i));
		writel(buffers[exynos_fb->buf_cnt > 1 ? 1 : 0]->dma_addr +
				fb->offsets[1],
				ctx->regs + GSC_IN_BASE_ADDR_CB(i));
	}
	writel(GSC_IN_BASE_ADDR_PINGPONG(4),
			ctx->regs + GSC_IN_BASE_ADDR_Y_MASK);
	return 0;
}

static void gsc_output_config(struct gsc_context *ctx,
	u32 in_width, u32 in_height, u32 out_width, u32 out_height)
{
	DRM_DEBUG_KMS("[GSC:%d]\n", ctx->id);

	writel(GSC_OUT_YUV444 | GSC_OUT_PATH_LOCAL, ctx->regs + GSC_OUT_CON);

	/* TODO: Support pre-scaling when scaling is not enough */
	writel(GSC_PRESC_V_RATIO(1) | GSC_PRESC_H_RATIO(1),
			ctx->regs + GSC_PRE_SCALE_RATIO);

	/* TODO: Improve scaling result by adjusting the filter coefficients */
	writel(GSC_SCALED_WIDTH(out_width) | GSC_SCALED_HEIGHT(out_height),
			ctx->regs + GSC_SCALED_SIZE);
	writel((in_width << 16) / out_width, ctx->regs + GSC_MAIN_H_RATIO);
	writel((in_height << 16) / out_height, ctx->regs + GSC_MAIN_V_RATIO);

	writel(GSC_DSTIMG_WIDTH(out_width) | GSC_DSTIMG_HEIGHT(out_height),
		ctx->regs + GSC_DSTIMG_SIZE);
	writel(0, ctx->regs + GSC_DSTIMG_OFFSET);
}

int gsc_reset_if_needed(struct device *gsc_dev, struct drm_framebuffer *fb,
		u32 in_width, u32 in_height, u32 out_width, u32 out_height)
{
	struct gsc_context *ctx = get_gsc_context(gsc_dev);

	u32 src_size_cur = readl(ctx->regs + GSC_SRCIMG_SIZE);
	u32 src_size_new = GSC_SRCIMG_WIDTH(fb->width) |
			GSC_SRCIMG_HEIGHT(fb->height);

	u32 crop_size_cur = readl(ctx->regs + GSC_CROPPED_SIZE);
	u32 crop_size_new = GSC_CROPPED_WIDTH(in_width) |
			GSC_CROPPED_HEIGHT(in_height);

	u32 scaled_size_cur = readl(ctx->regs + GSC_SCALED_SIZE);
	u32 scaled_size_new = GSC_SCALED_WIDTH(out_width) |
			GSC_SCALED_HEIGHT(out_height);

	u32 dst_size_cur = readl(ctx->regs + GSC_DSTIMG_SIZE);
	u32 dst_size_new = GSC_DSTIMG_WIDTH(out_width) |
			GSC_DSTIMG_HEIGHT(out_height);

	if (src_size_cur != src_size_new || crop_size_cur != crop_size_new ||
			scaled_size_cur != scaled_size_new ||
			dst_size_cur != dst_size_new) {
		int ret;

		ret = gsc_poweroff(gsc_dev);
		if (ret < 0)
			return ret;
		ret = gsc_poweron(gsc_dev);
		if (ret < 0)
			return ret;
	}

	return 0;
}

int gsc_plane_commit(struct device *gsc_dev, struct drm_framebuffer *fb,
	u32 in_width, u32 in_height, u32 out_width, u32 out_height)
{
	struct gsc_context *ctx = get_gsc_context(gsc_dev);
	int ret;

	DRM_DEBUG_KMS("[GSC:%d] [FB:%d]\n", ctx->id, DRM_BASE_ID(fb));

	/* No-op if already powered on */
	ret = gsc_poweron(gsc_dev);
	if (ret < 0)
		return ret;

	ret = gsc_input_config(ctx, fb, in_width, in_height);
	if (ret < 0)
		return ret;

	gsc_output_config(ctx, in_width, in_height, out_width, out_height);

	writel(GSC_ENABLE_IN_PP_UPDATE | GSC_ENABLE_ON, ctx->regs + GSC_ENABLE);
	ret = gsc_wait_enable(ctx, true);
	if (ret < 0)
		return ret;

	return 0;
}

u32 gsc_get_current_plane_addr(struct device *gsc_dev)
{
	struct gsc_context *ctx = get_gsc_context(gsc_dev);
	u32 val, i;

	if (!atomic_read(&ctx->is_on))
		return 0;

	DRM_DEBUG_KMS("[GSC:%d]\n", ctx->id);

	val = readl(ctx->regs + GSC_IN_BASE_ADDR_Y_MASK);
	i = GSC_IN_CURR_GET_INDEX(val & GSC_IN_CURR_ADDR_INDEX);
	return readl(ctx->regs + GSC_IN_BASE_ADDR_Y_CUR(i));
}

static int gsc_subdrv_probe(struct drm_device *drm_dev, struct device *dev)
{
	struct gsc_context *ctx = get_gsc_context(dev);
	int ret = 0;

	DRM_DEBUG_KMS("[GSC:%d]\n", ctx->id);

	ret = gsc_master_register_gsc(drm_dev, dev, ctx->id);
	if (ret < 0)
		return ret;

	if (is_drm_iommu_supported(drm_dev)) {
		ret = drm_iommu_attach_device(drm_dev, dev);
		if (ret < 0) {
			DRM_ERROR("drm_iommu_attach_device() ret %d\n", ret);
			return ret;
		}
	}

	return 0;
}

static void gsc_subdrv_remove(struct drm_device *drm_dev, struct device *dev)
{
	struct gsc_context *ctx = get_gsc_context(dev);

	DRM_DEBUG_KMS("[GSC:%d]\n", ctx->id);

	if (is_drm_iommu_supported(drm_dev))
		drm_iommu_detach_device(drm_dev, dev);

	gsc_master_unregister_gsc(drm_dev, dev, ctx->id);
}

static int gsc_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct gsc_context *ctx;
	struct resource *res;

	DRM_DEBUG_KMS("[PDEV:%s]\n", pdev->name);

	ctx = devm_kzalloc(dev, sizeof(*ctx), GFP_KERNEL);
	if (!ctx) {
		DRM_ERROR("failed to allocate memory.\n");
		return -ENOMEM;
	}

	atomic_set(&ctx->is_on, 0);

	ctx->id = of_alias_get_id(dev->of_node, "gsc");
	if (ctx->id < 0 || ctx->id >= MAX_GSC) {
		DRM_ERROR("Invalid platform device id: %d\n", ctx->id);
		return -EINVAL;
	}

	/* clock control */
	ctx->gsc_clk = devm_clk_get(dev, "gscl");
	if (IS_ERR(ctx->gsc_clk)) {
		DRM_ERROR("devm_clk_get() failed with %d\n",
			(int)PTR_ERR(ctx->gsc_clk));
		return PTR_ERR(ctx->gsc_clk);
	}

	/* resource memory */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	ctx->regs = devm_request_and_ioremap(dev, res);
	if (!ctx->regs) {
		DRM_ERROR("devm_request_and_ioremap() failed\n");
		return -ENXIO;
	}

	platform_set_drvdata(pdev, ctx);

	pm_runtime_enable(dev);

	ctx->subdrv.dev = dev;
	ctx->subdrv.probe = gsc_subdrv_probe;
	ctx->subdrv.remove = gsc_subdrv_remove,
	exynos_drm_subdrv_register(&ctx->subdrv);

	DRM_INFO("drm gsc %d registered successfully.\n", ctx->id);
	return 0;
}

static int gsc_remove(struct platform_device *pdev)
{
	struct gsc_context *ctx = platform_get_drvdata(pdev);
	struct device *dev = &pdev->dev;

	DRM_DEBUG_KMS("[PDEV:%s] [GSC:%d]\n", pdev->name, ctx->id);

	exynos_drm_subdrv_unregister(&ctx->subdrv);

	gsc_poweroff(dev);
	pm_runtime_disable(dev);

	return 0;
}

int gsc_poweron(struct device *gsc_dev)
{
	struct gsc_context *ctx = get_gsc_context(gsc_dev);
	int ret, ret2;

	if (atomic_read(&ctx->is_on))
		return 0;

	DRM_DEBUG_KMS("[GSC:%d]\n", ctx->id);

	/* PM runtime is expected to be disabled when resuming from suspend.
	 * This is due to GSC power domain being resumed after DRM device.
	 */
	if (pm_runtime_enabled(gsc_dev)) {
		ret = pm_runtime_get_sync(gsc_dev);
		if (ret < 0) {
			DRM_ERROR("pm_runtime_get_sync() returned %d\n", ret);
			goto get_sync_err;
		}
	}

	ret = clk_prepare_enable(ctx->gsc_clk);
	if (ret < 0) {
		DRM_ERROR("clk_prepare_enable() returned %d\n", ret);
		goto clk_err;
	}

	writel(GSC_SW_RESET_SRESET, ctx->regs + GSC_SW_RESET);
	ret = gsc_wait_reset(ctx);
	if (ret < 0)
		goto rst_err;

	atomic_set(&ctx->is_on, 1);

	return 0;

rst_err:
	clk_disable_unprepare(ctx->gsc_clk);
clk_err:
	if (pm_runtime_enabled(gsc_dev)) {
		ret2 = pm_runtime_put_sync(gsc_dev);
		if (ret2 < 0)
			DRM_ERROR("pm_runtime_put_sync() returned %d\n", ret2);
	}
get_sync_err:
	return ret;
}

int gsc_poweroff(struct device *gsc_dev)
{
	struct gsc_context *ctx = get_gsc_context(gsc_dev);
	int ret;

	if (!atomic_cmpxchg(&ctx->is_on, 1, 0))
		return 0;

	DRM_DEBUG_KMS("[GSC:%d]\n", ctx->id);

	writel(0, ctx->regs + GSC_ENABLE);
	gsc_wait_enable(ctx, false);

	clk_disable_unprepare(ctx->gsc_clk);

	/* PM runtime is expected to be disabled when suspending.
	 * This is due to GSC power domain being suspended before DRM device.
	 */
	if (pm_runtime_enabled(gsc_dev)) {
		ret = pm_runtime_put_sync(gsc_dev);
		if (ret < 0)
			DRM_ERROR("pm_runtime_put_sync() returned %d\n", ret);
	}

	return ret;
}

static const struct of_device_id exynos_gsc_dt_match[] = {
	{ .compatible = "samsung,exynos-drm-gsc" },
	{},
};

struct platform_driver gsc_overlay_driver = {
	.probe		= gsc_probe,
	.remove		= gsc_remove,
	.driver		= {
		.name	= "exynos-drm-gsc",
		.owner	= THIS_MODULE,
		.of_match_table = exynos_gsc_dt_match,
	},
};
