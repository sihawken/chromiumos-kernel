/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: Ming Hsiu Tsai <minghsiu.tsai@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/err.h>
#include <linux/gpio.h>
#include <linux/gfp.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/slab.h>

#define MTK_RF_WAKE_NAME	"mtk-rf-wake"

struct mtk_rf_wake_dev {
	struct device	*dev;
	int		irq_wifi;
	int		irq_bt;
};

static irqreturn_t mtk_rf_wake_irq_wifi(int irq, void *priv)
{
	struct mtk_rf_wake_dev *rf = priv;
	pm_wakeup_event(rf->dev, 0);
	return IRQ_HANDLED;
}

static irqreturn_t mtk_rf_wake_irq_bt(int irq, void *priv)
{
	return IRQ_HANDLED;
}

static int mtk_rf_wake_probe(struct platform_device *pdev)
{
	int ret;
	struct mtk_rf_wake_dev *rf;
	int gpio;

	rf = devm_kzalloc(&pdev->dev, sizeof(*rf), GFP_KERNEL);
	if (!rf)
		return -ENOMEM;

	rf->dev = &pdev->dev;
	rf->irq_wifi = platform_get_irq(pdev, 0);
	if (rf->irq_wifi < 0)
		dev_err(&pdev->dev, "Failed to get irq_wifi\n");

	rf->irq_bt = platform_get_irq(pdev, 1);
	if (rf->irq_bt < 0)
		dev_err(&pdev->dev, "Failed to get irq_bt\n");

	gpio = of_get_gpio(pdev->dev.of_node, 0);
	if (gpio_is_valid(gpio))
		gpio_direction_input(gpio);
	else
		dev_err(&pdev->dev, "gpio wifi is invalid\n");

	gpio = of_get_gpio(pdev->dev.of_node, 1);
	if (gpio_is_valid(gpio))
		gpio_direction_input(gpio);
	else
		dev_err(&pdev->dev, "gpio bt is invalid\n");

	if (rf->irq_wifi >= 0) {
		ret = devm_request_irq(&pdev->dev, rf->irq_wifi,
				       mtk_rf_wake_irq_wifi, IRQF_TRIGGER_LOW,
				       "wifi_wake", rf);
		if (ret) {
			dev_err(&pdev->dev,
				"Failed to request irq_wifi %d (%d)\n",
				rf->irq_wifi, ret);
			return -EINVAL;
		}
		disable_irq(rf->irq_wifi);
	}
	if (rf->irq_bt >= 0) {
		ret = devm_request_irq(&pdev->dev, rf->irq_bt,
				       mtk_rf_wake_irq_bt, IRQF_TRIGGER_LOW,
				       "bt_wake", NULL);
		if (ret) {
			dev_err(&pdev->dev,
				"Failed to request irq_bt %d (%d)\n",
				rf->irq_bt, ret);
			return -EINVAL;
		}
		disable_irq(rf->irq_bt);
	}

	platform_set_drvdata(pdev, rf);

	ret = device_init_wakeup(&pdev->dev, true);
	if (ret)
		return ret;

	return 0;
}

static int mtk_rf_wake_remove(struct platform_device *pdev)
{
	return 0;
}

#ifdef CONFIG_PM_SLEEP
static int mtk_rf_wake_suspend(struct device *dev)
{
	struct mtk_rf_wake_dev *rf = dev_get_drvdata(dev);
	int ret;

	if (rf->irq_wifi >= 0) {
		enable_irq(rf->irq_wifi);
		ret = enable_irq_wake(rf->irq_wifi);
		if (ret)
			return ret;
	}
	if (rf->irq_bt >= 0) {
		enable_irq(rf->irq_bt);
		ret = enable_irq_wake(rf->irq_bt);
		if (ret)
			return ret;
	}

	return 0;
}

static int mtk_rf_wake_resume(struct device *dev)
{
	struct mtk_rf_wake_dev *rf = dev_get_drvdata(dev);
	int ret;

	if (rf->irq_wifi >= 0) {
		ret = disable_irq_wake(rf->irq_wifi);
		disable_irq(rf->irq_wifi);
		if (ret)
			return ret;
	}
	if (rf->irq_bt >= 0) {
		ret = disable_irq_wake(rf->irq_bt);
		disable_irq(rf->irq_bt);
		if (ret)
			return ret;
	}

	return 0;
}

static const struct dev_pm_ops mtk_rf_wake_pm_ops = {
	.suspend = mtk_rf_wake_suspend,
	.resume_noirq = mtk_rf_wake_resume
};
#endif /* CONFIG_PM_SLEEP */

static const struct of_device_id mtk_rf_wake_match[] = {
	{
		.compatible = "mediatek,rf_wake-eint",
	},
	{},
};

MODULE_DEVICE_TABLE(of, mtk_rf_wake_match);

static struct platform_driver mtk_rf_wake_driver = {
	.probe		= mtk_rf_wake_probe,
	.remove		= mtk_rf_wake_remove,
	.driver = {
		.name	= MTK_RF_WAKE_NAME,
		.of_match_table = mtk_rf_wake_match,
		.pm             = &mtk_rf_wake_pm_ops,
	}
};

module_platform_driver(mtk_rf_wake_driver);

MODULE_AUTHOR("Ming Hsiu Tsai <minghsiu.tsai@mediatek.com>");
MODULE_DESCRIPTION("Mediatek RF Wake driver");
MODULE_LICENSE("GPL");
