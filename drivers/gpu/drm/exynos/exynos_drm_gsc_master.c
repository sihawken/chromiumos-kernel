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
#include <linux/platform_device.h>
#include <plat/cpu.h>

#include "exynos_drm_drv.h"
#include "exynos_drm_gsc_overlay.h"
#include "exynos_drm_gsc_master.h"
#include "regs-gsc-master.h"

enum gsc_usage {
	GSC_USAGE_AVAILABLE,
	GSC_USAGE_FIMD,
	GSC_USAGE_MIXER,
};

struct gsc_master_context {
	void __iomem	*disp_regs;
	void __iomem	*gsc_regs;
	struct device	*gsc_devs[MAX_GSC];
	/* Valid only if corresponding gsc_devs is not NULL */
	enum gsc_usage	gsc_usages[MAX_GSC];
};

#define get_gsc_master_context(drm_dev)	\
	platform_get_drvdata(to_platform_device(\
	((struct exynos_drm_private *)drm_dev->dev_private)->gsc_master_dev))

int gsc_master_register_gsc(struct drm_device *drm_dev,
		struct device *gsc_dev, int gsc_id)
{
	struct gsc_master_context *ctx = get_gsc_master_context(drm_dev);

	DRM_DEBUG_KMS("[GSC:%d]\n", gsc_id);

	if (gsc_id < 0 || gsc_id >= MAX_GSC) {
		DRM_ERROR("out of range\n");
		return -EINVAL;
	}

	if (ctx->gsc_devs[gsc_id]) {
		DRM_ERROR("already registered\n");
		return -EINVAL;
	}

	ctx->gsc_devs[gsc_id] = gsc_dev;
	ctx->gsc_usages[gsc_id] = GSC_USAGE_AVAILABLE;
	return 0;
}

int gsc_master_unregister_gsc(struct drm_device *drm_dev,
		struct device *gsc_dev, int gsc_id)
{
	struct gsc_master_context *ctx = get_gsc_master_context(drm_dev);

	DRM_DEBUG_KMS("[GSC:%d]\n", gsc_id);

	if (gsc_id < 0 || gsc_id >= MAX_GSC) {
		DRM_ERROR("out of range\n");
		return -EINVAL;
	}

	if (!ctx->gsc_devs[gsc_id]) {
		DRM_ERROR("not registered\n");
		return -EINVAL;
	}

	ctx->gsc_devs[gsc_id] = NULL;
	return 0;
}

static int gsc_master_get_gsc_id_for_fimd_win(int win)
{
	DRM_DEBUG_KMS("[WIN:%d]\n", win);

	/* GSC3 can also be used for WIN2, but it's reserved for mixer now.
	 * In future implementations this can be a dynamic assignment.
	 */
	if (win >= 0 && win <= 2)
		return win;
	return -1;
}

bool gsc_master_fimd_win_supported(struct drm_device *drm_dev, int win)
{
	struct gsc_master_context *ctx = get_gsc_master_context(drm_dev);
	int gsc_id = gsc_master_get_gsc_id_for_fimd_win(win);

	DRM_DEBUG_KMS("[WIN:%d]\n", win);

	if (gsc_id < 0)
		return false;

	return ctx->gsc_devs[gsc_id];
}

int gsc_master_fimd_plane_commit(struct drm_device *drm_dev, int win,
	struct drm_framebuffer *fb, u32 in_width, u32 in_height,
	u32 out_width, u32 out_height)
{
	struct gsc_master_context *ctx = get_gsc_master_context(drm_dev);
	int gsc_id = gsc_master_get_gsc_id_for_fimd_win(win);
	struct device *gsc_dev;
	enum gsc_usage usage;
	u32 val;
	int ret;

	DRM_DEBUG_KMS("[WIN:%d] [FB:%d]\n", win, DRM_BASE_ID(fb));

	if (gsc_id < 0 || gsc_id >= MAX_GSC) {
		DRM_ERROR("[GSC:%d] out of range\n", gsc_id);
		return -EINVAL;
	}

	gsc_dev = ctx->gsc_devs[gsc_id];
	usage = ctx->gsc_usages[gsc_id];

	if (!gsc_dev ||
		(usage != GSC_USAGE_AVAILABLE && usage != GSC_USAGE_FIMD)) {
		DRM_ERROR("[GSC:%d] unavailable\n", gsc_id);
		return -ENODEV;
	}

	if (usage == GSC_USAGE_AVAILABLE) {
		val = readl(ctx->gsc_regs + GSCLBLK_CFG0);
		if (soc_is_exynos5250()) {
			val &= ~GSCALER_OUT_DST_SEL_5250_MASK(gsc_id);
			val |= GSCALER_OUT_DST_SEL_5250_FIMD(gsc_id);
		} else if (soc_is_exynos542x()) {
			val &= ~GSCALER_OUT_DST_SEL_542x_MASK(gsc_id);
			val |= GSCALER_OUT_DST_SEL_542x_FIMD(gsc_id);
		} else {
			DRM_ERROR("unsupported SOC\n");
			return -EINVAL;
		}
		writel(val, ctx->gsc_regs + GSCLBLK_CFG0);

		val = readl(ctx->gsc_regs + DISP1BLK_CFG);
		val &= ~FIFORST_DISP1;
		writel(val, ctx->gsc_regs + DISP1BLK_CFG);
		val |= FIFORST_DISP1;
		writel(val, ctx->gsc_regs + DISP1BLK_CFG);

		val = readl(ctx->gsc_regs + GSCLBLK_CFG0);
		val &= ~PXLASYNC_SW_RESET_GSCL(gsc_id);
		writel(val, ctx->gsc_regs + GSCLBLK_CFG0);
		val |= PXLASYNC_SW_RESET_GSCL(gsc_id);
		writel(val, ctx->gsc_regs + GSCLBLK_CFG0);
	} else {
		ret = gsc_reset_if_needed(gsc_dev, fb, in_width, in_height,
				out_width, out_height);
		if (ret < 0)
			return ret;
	}

	ret = gsc_plane_commit(gsc_dev, fb, in_width, in_height,
			out_width, out_height);
	if (ret < 0)
		return ret;

	ctx->gsc_usages[gsc_id] = GSC_USAGE_FIMD;
	return 0;
}

int gsc_master_fimd_plane_disable(struct drm_device *drm_dev, int win)
{
	struct gsc_master_context *ctx = get_gsc_master_context(drm_dev);
	int gsc_id = gsc_master_get_gsc_id_for_fimd_win(win);
	struct device *gsc_dev;
	enum gsc_usage usage;
	u32 val;
	int ret;

	DRM_DEBUG_KMS("[WIN:%d]\n", win);

	if (gsc_id < 0 || gsc_id >= MAX_GSC) {
		DRM_INFO("[GSC:%d] out of range\n", gsc_id);
		return -EINVAL;
	}

	gsc_dev = ctx->gsc_devs[gsc_id];
	usage = ctx->gsc_usages[gsc_id];

	if (!gsc_dev) {
		DRM_INFO("[GSC:%d] unavailable\n", gsc_id);
		return -ENODEV;
	}

	if (usage == GSC_USAGE_AVAILABLE)
		return 0;

	if (usage != GSC_USAGE_FIMD) {
		DRM_INFO("[GSC:%d] not in FIMD usage\n", gsc_id);
		return -ENODEV;
	}

	val = readl(ctx->gsc_regs + GSCLBLK_CFG0);
	if (soc_is_exynos5250()) {
		val &= ~GSCALER_OUT_DST_SEL_5250_MASK(gsc_id);
	} else if (soc_is_exynos542x()) {
		val &= ~GSCALER_OUT_DST_SEL_542x_MASK(gsc_id);
	} else {
		DRM_ERROR("unsupported SOC\n");
		return -EINVAL;
	}
	writel(val, ctx->gsc_regs + GSCLBLK_CFG0);

	ret = gsc_poweroff(gsc_dev);
	if (ret < 0)
		return ret;

	ctx->gsc_usages[gsc_id] = GSC_USAGE_AVAILABLE;
	return 0;
}

u32 gsc_master_get_current_plane_addr(struct drm_device *drm_dev, int win)
{
	struct gsc_master_context *ctx = get_gsc_master_context(drm_dev);
	int gsc_id = gsc_master_get_gsc_id_for_fimd_win(win);

	DRM_DEBUG_KMS("[WIN:%d]\n", win);

	if (gsc_id < 0 || gsc_id >= MAX_GSC) {
		DRM_ERROR("[GSC:%d] out of range\n", gsc_id);
		return -EINVAL;
	}

	return gsc_get_current_plane_addr(ctx->gsc_devs[gsc_id]);
}

static int gsc_master_subdrv_probe(struct drm_device *drm_dev,
		struct device *dev)
{
	struct exynos_drm_private *priv = drm_dev->dev_private;

	DRM_DEBUG_KMS("\n");

	priv->gsc_master_dev = dev;

	return 0;
}

static void gsc_master_subdrv_remove(struct drm_device *drm_dev,
		struct device *dev)
{
	struct exynos_drm_private *priv = drm_dev->dev_private;

	DRM_DEBUG_KMS("\n");

	priv->gsc_master_dev = NULL;
}

static struct exynos_drm_subdrv gsc_master_subdrv = {
	.probe = gsc_master_subdrv_probe,
	.remove = gsc_master_subdrv_remove,
};

static int gsc_master_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct gsc_master_context *ctx;
	struct resource *res;

	DRM_DEBUG_KMS("[PDEV:%s]\n", pdev->name);

	ctx = devm_kzalloc(dev, sizeof(*ctx), GFP_KERNEL);
	if (!ctx) {
		DRM_ERROR("failed to allocate memory.\n");
		return -ENOMEM;
	}

	/* resource memory */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	ctx->disp_regs = devm_request_and_ioremap(dev, res);
	if (!ctx->disp_regs) {
		DRM_ERROR("devm_request_and_ioremap() disp_regs failed\n");
		return -ENXIO;
	}

	res = platform_get_resource(pdev, IORESOURCE_MEM, 1);
	ctx->gsc_regs = devm_request_and_ioremap(dev, res);
	if (!ctx->gsc_regs) {
		DRM_ERROR("devm_request_and_ioremap() gsc_regs failed\n");
		return -ENXIO;
	}

	platform_set_drvdata(pdev, ctx);

	gsc_master_subdrv.dev = dev;
	exynos_drm_subdrv_register(&gsc_master_subdrv);

	DRM_INFO("drm gsc master registered successfully.\n");
	return 0;
}

static int gsc_master_remove(struct platform_device *pdev)
{
	DRM_DEBUG_KMS("[PDEV:%s]\n", pdev->name);

	exynos_drm_subdrv_unregister(&gsc_master_subdrv);
	return 0;
}

static const struct of_device_id exynos_gsc_master_dt_match[] = {
	{ .compatible = "samsung,exynos-drm-gsc-master" },
	{},
};

struct platform_driver gsc_master_driver = {
	.probe		= gsc_master_probe,
	.remove		= gsc_master_remove,
	.driver		= {
		.name	= "exynos-drm-gsc-master",
		.owner	= THIS_MODULE,
		.of_match_table = exynos_gsc_master_dt_match,
	},
};
