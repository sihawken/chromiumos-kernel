// SPDX-License-Identifier: GPL-2.0
/* Copyright 2022 Google LLC. */

#include "mali_kbase_runtime_pm.h"

void voltage_range_check(struct kbase_device *kbdev, unsigned long *volts)
{
	struct mt_platform_context *ctx = kbdev->platform_context;

	if (volts[1] < volts[0] + ctx->min_volt_bias ||
	    volts[1] > volts[0] + ctx->max_volt_bias)
		volts[1] = volts[0] + ctx->min_volt_bias;
	volts[1] = clamp_t(unsigned long, volts[1],
			   ctx->vsram_gpu_min_volt,
			   ctx->vsram_gpu_max_volt);
}

int map_mfg_base(struct mfg_base *mfg, const char *node_name)
{
	struct device_node *node;

	node = of_find_compatible_node(NULL, NULL, node_name);
	if (!node)
		return -ENODEV;

	mfg->g_mfg_base = of_iomap(node, 0);
	of_node_put(node);
	if (!mfg->g_mfg_base)
		return -ENOMEM;

	return 0;
}

void unmap_mfg_base(struct mfg_base *mfg)
{
	iounmap(mfg->g_mfg_base);
}

void enable_timestamp_register(struct kbase_device *kbdev)
{
	struct mt_platform_context *ctx = kbdev->platform_context;
	struct mfg_base *mfg = &ctx->mfg;

	/* Set register MFG_TIMESTAMP to TOP_TSVALEUB_EN */
	writel(mfg->top_tsvalueb_en, mfg->g_mfg_base + mfg->reg_timestamp);
}

void pm_domain_term(struct kbase_device *kbdev)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(kbdev->pm_domain_devs); i++)
		if (kbdev->pm_domain_devs[i])
			dev_pm_domain_detach(kbdev->pm_domain_devs[i], true);
}

void platform_term(struct kbase_device *kbdev)
{
	struct mt_platform_context *ctx = kbdev->platform_context;
	struct mfg_base *mfg = &ctx->mfg;

	unmap_mfg_base(mfg);
	kbdev->platform_context = NULL;
	pm_domain_term(kbdev);
}

int kbase_device_runtime_init(struct kbase_device *kbdev)
{
	return 0;
}

void kbase_device_runtime_disable(struct kbase_device *kbdev)
{
}

int pm_callback_runtime_on(struct kbase_device *kbdev)
{
	return 0;
}

void pm_callback_runtime_off(struct kbase_device *kbdev)
{
}
