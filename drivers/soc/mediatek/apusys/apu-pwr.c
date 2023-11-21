// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#include <linux/device.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>

#include "apu-pwr.h"

static int check_pwr_data(struct apu_power *apupwr)
{
	if (!apupwr->plat_data) {
		dev_err(apupwr->dev, "%s: no platform data\n", __func__);
		return -ENODEV;
	}
	return 0;
}

static int apu_power_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct apu_power *apupwr;
	int ret = 0;

	apupwr = devm_kzalloc(dev, sizeof(struct apu_power), GFP_KERNEL);
	if (!apupwr)
		return -ENOMEM;

	platform_set_drvdata(pdev, apupwr);

	apupwr->dev = dev;
	apupwr->plat_data = device_get_match_data(dev);
	if (check_pwr_data(apupwr))
		return -ENODEV;

	dev_info(dev, "%s: %s probe\n",
		 __func__, apupwr->plat_data->plat_name);

	/* init remote ipi channel */
	ret = apu_power_ipi_init(dev);
	if (ret) {
		dev_err(dev, "failed to rpmsg channel\n");
		goto err_ipi_init;
	}

	pm_runtime_enable(dev);
	return 0;

err_ipi_init:
	apu_power_ipi_exit(dev);
	return ret;
}

static int apu_power_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct apu_power *apupwr = dev_get_drvdata(dev);

	if (check_pwr_data(apupwr))
		return -ENODEV;

	apu_power_ipi_exit(dev);

	return 0;
}

static const struct apupwr_plat_data mt8188_plat_data = {
	.plat_name             = "mt8188_apupwr",
};

static const struct of_device_id apu_power_of_match[] = {
	{ .compatible = "mediatek,mt8188-apu-power", .data = &mt8188_plat_data},
	{ /* end of list */ },
};
MODULE_DEVICE_TABLE(of, apu_power_of_match);

static struct platform_driver apu_power_driver = {
	.probe = apu_power_probe,
	.remove = apu_power_remove,
	.driver = {
		.name = "apusys_power",
		.of_match_table = of_match_ptr(apu_power_of_match),
	},
};

static int __init apu_power_drv_init(void)
{
	platform_driver_register(&apu_power_driver);
	return 0;
}

static void __exit apu_power_drv_exit(void)
{
	platform_driver_unregister(&apu_power_driver);
}

module_init(apu_power_drv_init);
module_exit(apu_power_drv_exit);
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("apu power driver");
