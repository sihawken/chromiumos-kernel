/* SPDX-License-Identifier: GPL-2.0-only
 * 
 * drivers/net/wwan/fibocom_wwan.c
 * Driver for Fibocom wwan fm101 enable driver
 *
 * Copyright (c) 2022 The Linux Foundation. All rights reserved.
 */

#include <linux/acpi.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/gpio.h>
#include <linux/gpio/consumer.h>
#include <linux/kernel.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>

struct fm101_priv {
	struct gpio_desc *lte_w_disable;
	struct gpio_desc *sar_detect;
	struct gpio_desc *m2_power;
	struct gpio_desc *poweroff;
	struct gpio_desc *reset;
};

static int fm101_platform_probe(struct platform_device *pdev)
{
	struct fm101_priv *priv;
	struct device *dev = &pdev->dev;
	int ret;

	if (!dev->of_node && !dev_get_platdata(dev))
		return -EINVAL;

	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->lte_w_disable = devm_gpiod_get(&pdev->dev, "lte-w-disable", GPIOD_OUT_LOW);
	ret = PTR_ERR_OR_ZERO(priv->lte_w_disable);
	if (ret)
		return dev_err_probe(&pdev->dev, ret,
				     "Failed to request lte-w-disable gpio\n");

	priv->sar_detect = devm_gpiod_get(&pdev->dev, "sar-detect", GPIOD_OUT_LOW);
	ret = PTR_ERR_OR_ZERO(priv->sar_detect);
	if (ret)
		return dev_err_probe(&pdev->dev, ret,
				     "Failed to request sar-detect gpio\n");

	priv->m2_power = devm_gpiod_get(&pdev->dev, "m2-power", GPIOD_OUT_LOW);
	ret = PTR_ERR_OR_ZERO(priv->m2_power);
	if (ret)
		return dev_err_probe(&pdev->dev, ret,
				     "Failed to request m2-power gpio\n");

	priv->poweroff = devm_gpiod_get(&pdev->dev, "poweroff", GPIOD_OUT_LOW);
	ret = PTR_ERR_OR_ZERO(priv->poweroff);
	if (ret)
		return dev_err_probe(&pdev->dev, ret,
				     "Failed to request poweroff gpio\n");

	priv->reset = devm_gpiod_get(&pdev->dev, "reset", GPIOD_OUT_LOW);
	ret = PTR_ERR_OR_ZERO(priv->reset);
	if (ret)
		return dev_err_probe(&pdev->dev, ret,
				     "Failed to request reset gpio\n");

	platform_set_drvdata(pdev, priv);

	gpiod_set_value(priv->lte_w_disable, 1);
	gpiod_set_value(priv->sar_detect, 1);
	gpiod_set_value(priv->m2_power, 1);
	msleep(2);
	gpiod_set_value(priv->poweroff, 1);
	msleep(14);
	gpiod_set_value(priv->reset, 1);

	return 0;
}

static int fm101_platform_remove(struct platform_device *pdev)
{
	struct fm101_priv *priv = platform_get_drvdata(pdev);

	if (priv->lte_w_disable && !IS_ERR(priv->lte_w_disable))
		gpiod_set_value(priv->lte_w_disable, 0);
	if (priv->sar_detect && !IS_ERR(priv->sar_detect))
		gpiod_set_value(priv->sar_detect, 0);
	if (priv->m2_power && !IS_ERR(priv->m2_power))
		gpiod_set_value(priv->m2_power, 0);
	if (priv->poweroff && !IS_ERR(priv->poweroff))
		gpiod_set_value(priv->poweroff, 0);
	if (priv->reset && !IS_ERR(priv->reset))
		gpiod_set_value(priv->reset, 0);

	return 0;
}

#ifdef CONFIG_OF
static const struct of_device_id fm101_device_id[] = {
	{ .compatible = "fibocom,wwan-fm101" },
	{}
};
MODULE_DEVICE_TABLE(of, fm101_device_id);
#endif

#ifdef CONFIG_ACPI
static const struct acpi_device_id fm101_acpi_match[] = {
	{},
};
MODULE_DEVICE_TABLE(acpi, fm101_acpi_match);
#endif

#ifdef CONFIG_PM_SLEEP
static int fm101_platform_suspend(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct fm101_priv *priv = platform_get_drvdata(pdev);

	gpiod_set_value(priv->lte_w_disable, 0);
	gpiod_set_value(priv->sar_detect, 0);
	gpiod_set_value(priv->m2_power, 0);
	gpiod_set_value(priv->poweroff, 0);
	gpiod_set_value(priv->reset, 0);

	return 0;
}

static int fm101_platform_resume(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct fm101_priv *priv = platform_get_drvdata(pdev);

	gpiod_set_value(priv->lte_w_disable, 1);
	gpiod_set_value(priv->sar_detect, 1);
	gpiod_set_value(priv->m2_power, 1);
	msleep(2);
	gpiod_set_value(priv->poweroff, 1);
	msleep(14);
	gpiod_set_value(priv->reset, 1);

	return 0;
}
#endif

static const struct dev_pm_ops fm101_dev_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(fm101_platform_suspend, fm101_platform_resume)
};

static struct platform_driver fm101_platform_driver = {
	.driver = {
		.name = "fm101",
		.of_match_table = of_match_ptr(fm101_device_id),
		.acpi_match_table = ACPI_PTR(fm101_acpi_match),
		.pm = &fm101_dev_pm_ops,
	},
	.probe   = fm101_platform_probe,
	.remove  = fm101_platform_remove,
};
module_platform_driver(fm101_platform_driver);

MODULE_AUTHOR("Fibocom Corporation");
MODULE_DESCRIPTION("Fibocom wwan fm101 enable driver");
MODULE_LICENSE("GPL v2");