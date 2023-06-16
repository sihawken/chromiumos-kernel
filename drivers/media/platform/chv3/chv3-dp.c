// SPDX-License-Identifier: GPL-2.0+
/*
 * Copyright 2022 Google LLC.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/interrupt.h>
#include <linux/delay.h>
#include "chv3-dp.h"

#define MODULE_NAME "chv3-dp"

#define CHV3_IRQ_MASK 0x8
#define CHV3_IRQ_CLR  0xc

static ssize_t hpd_store(struct device *dev, struct device_attribute *attr,
			 const char *buf, size_t count)
{
	struct chv3_dp *dp = dev_get_drvdata(dev);
	unsigned long val;
	int res;

	res = kstrtoul(buf, 10, &val);
	if (res)
		return res;

	chv3_dprx_set_hpd(dp, val);
	return count;
}

static ssize_t hpd_show(struct device *dev, struct device_attribute *attr,
			char *buf)
{
	struct chv3_dp *dp = dev_get_drvdata(dev);

	return sprintf(buf, "%d\n", chv3_dprx_get_hpd(dp));
}

static struct device_attribute dev_attr_hpd = __ATTR_RW(hpd);

static irqreturn_t chv3_dp_isr(int irq, void *data)
{
	struct chv3_dp *dp = data;
	u32 clr;
	struct aux_msg req;
	struct aux_msg res;

	clr = readl(dp->iobase_irq + CHV3_IRQ_CLR);
	if (chv3_aux_read_request(dp, &req)) {
		chv3_aux_handle_request(dp, &req, &res);
		chv3_aux_write_response(dp, &res);
	}
	writel(clr, dp->iobase_irq + CHV3_IRQ_CLR);

	return IRQ_HANDLED;
}

static void chv3_sink_init(struct chv3_dp *dp)
{
	int i;

	for (i = 0; i < 4; i++) {
		dp->sinks[i].edid = default_edid;
		dp->sinks[i].blocks = default_edid_blocks;
	}
}

static int chv3_dp_probe(struct platform_device *pdev)
{
	struct chv3_dp *dp;
	int irq;
	int res;

	dp = devm_kzalloc(&pdev->dev, sizeof(*dp), GFP_KERNEL);
	if (!dp)
		return -ENOMEM;
	dp->dev = &pdev->dev;
	platform_set_drvdata(pdev, dp);

	/* map register space */
	dp->iobase = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(dp->iobase))
		return -ENOMEM;

	dp->iobase_irq = devm_platform_ioremap_resource(pdev, 1);
	if (IS_ERR(dp->iobase_irq))
		return -ENOMEM;

	/* setup interrupts */
	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return -ENXIO;
	res = devm_request_irq(dp->dev, irq, chv3_dp_isr, 0, MODULE_NAME, dp);
	if (res)
		return res;
	writel(1, dp->iobase_irq + CHV3_IRQ_MASK);

	/* create sysfs files */
	device_create_file(dp->dev, &dev_attr_hpd);

	dp->has_mst = 1;
	dp->sink_count = 4;

	chv3_dprx_init(dp);
	chv3_dpcd_init(dp);
	chv3_sink_init(dp);

	chv3_dprx_set_hpd(dp, 1);

	return 0;
}

static const struct of_device_id chv3_dp_match_table[] = {
	{ .compatible = "google,chv3-dp" },
	{ },
};

static struct platform_driver dp_platform_driver = {
	.probe = chv3_dp_probe,
	.driver = {
		.name = MODULE_NAME,
		.of_match_table = chv3_dp_match_table,
	},
};

module_platform_driver(dp_platform_driver);

MODULE_LICENSE("GPL");
