// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2018 MediaTek Inc.
#include <linux/cpu.h>
#include <linux/cpufreq.h>
#include <linux/devfreq.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regulator/consumer.h>

#include "governor.h"

struct cci_devfreq_data {
	struct devfreq		*devfreq;
	struct regulator	*proc_reg;
	struct clk		*cci_clk;
	unsigned long		buck_volt;
	int			regulator_increasing;
};

static int mtk_cci_governor_get_target(struct devfreq *devfreq,
				       unsigned long *freq)
{
	struct cci_devfreq_data *cci_devdata;
	int	i, opp_count;
	struct dev_pm_opp	*opp;
	unsigned long	opp_rate, opp_voltage = 0;

	cci_devdata = dev_get_drvdata(devfreq->dev.parent);

	/* find available frequency */
	opp_count = dev_pm_opp_get_opp_count(devfreq->dev.parent);
	for (i = 0, opp_rate = (unsigned long)-1;
	     i < opp_count; i++, opp_rate--) {
		opp = dev_pm_opp_find_freq_floor(devfreq->dev.parent,
						 &opp_rate);
		opp_voltage = dev_pm_opp_get_voltage(opp);

		if (opp_voltage <= cci_devdata->buck_volt)
			break;
	}
	*freq = opp_rate;

	return 0;
}

static int mtk_cci_governor_event_handler(struct devfreq *devfreq,
					  unsigned int event, void *data)
{
	return 0;
}

static struct devfreq_governor mtk_cci_devfreq_governor = {
	.name = "voltage_monitor",
	.get_target_freq = mtk_cci_governor_get_target,
	.event_handler = mtk_cci_governor_event_handler,
};

static int mtk_cci_devfreq_target(struct device *dev, unsigned long *freq,
			      u32 flags)
{
	struct cci_devfreq_data *cci_devdata;

	/* dev is cci device */
	cci_devdata = dev_get_drvdata(dev);

	clk_set_rate(cci_devdata->cci_clk, *freq);

	return 0;
}

/* dev is cci device */
/* save information into cci platform_device data */
static struct devfreq_dev_profile cci_devfreq_profile = {
	.polling_ms	= 0,
	.target		= mtk_cci_devfreq_target,
};

struct platform_device *cci_platform_device;
static int cci_devfreq_regulator_notifier(struct notifier_block *nb,
					unsigned long val, void *data)
{
	static unsigned int last_val = -1;
	struct cci_devfreq_data *cci_devdata;

	cci_devdata = dev_get_drvdata(&cci_platform_device->dev);

	if (val == last_val)
		return 0;
	last_val = val;

	/* deal with reduce frequency */
	if (val & REGULATOR_EVENT_PRE_VOLTAGE_CHANGE) {
		struct pre_voltage_change_data *pvc_data = data;

		if (pvc_data->old_uV > pvc_data->min_uV) {
			cci_devdata->regulator_increasing = 0;
			cci_devdata->buck_volt
				= (unsigned long)(pvc_data->min_uV);
			mutex_lock(&cci_devdata->devfreq->lock);
			update_devfreq(cci_devdata->devfreq);
			mutex_unlock(&cci_devdata->devfreq->lock);
		} else {
			cci_devdata->regulator_increasing = 1;
		}
		dev_set_drvdata(&cci_platform_device->dev, cci_devdata);
	}
	/* deal with increase frequency */
	if (val & (REGULATOR_EVENT_VOLTAGE_CHANGE)) {
		if (cci_devdata->regulator_increasing == 1) {
			cci_devdata->buck_volt = (unsigned long)data;
			mutex_lock(&cci_devdata->devfreq->lock);
			update_devfreq(cci_devdata->devfreq);
			mutex_unlock(&cci_devdata->devfreq->lock);
		}
	}

	return 0;
}

static struct notifier_block ccidevfreq_notifier_block = {
	.notifier_call = cci_devfreq_regulator_notifier,
};

static int mtk_cci_devfreq_probe(struct platform_device *pdev)
{
	struct device *cci_dev = &pdev->dev;
	struct cci_devfreq_data *cci_devdata;
	int ret;

	dev_pm_opp_of_add_table(&pdev->dev);

	cci_devdata = devm_kzalloc(cci_dev, sizeof(*cci_devdata), GFP_KERNEL);
	if (!cci_devdata)
		return -ENOMEM;
	cci_devdata->cci_clk = ERR_PTR(-ENODEV);
	cci_devdata->proc_reg = ERR_PTR(-ENODEV);

	cci_devdata->cci_clk = clk_get(cci_dev, "cci_clock");
	ret = PTR_ERR_OR_ZERO(cci_devdata->cci_clk);
	if (ret) {
		if (ret == -EPROBE_DEFER)
			pr_err("cci clock not ready, retry\n");
		else
			pr_err("no clock for cci: %d\n", ret);

		goto out_free_resources;
	}

	cci_devdata->proc_reg = regulator_get_optional(cci_dev, "proc");
	ret = PTR_ERR_OR_ZERO(cci_devdata->proc_reg);
	if (ret) {
		if (ret == -EPROBE_DEFER)
			pr_err("cci regulator not ready, retry\n");
		else
			pr_err("no regulator for cci: %d\n", ret);

		goto out_free_resources;
	}

	platform_set_drvdata(pdev, cci_devdata);

	/* create cci_devfreq and add to cci device.
	 * governor is voltage_monitor.
	 * governor will get platform_device data to make decision.
	 */
	cci_devdata->devfreq = devm_devfreq_add_device(cci_dev,
						       &cci_devfreq_profile,
						       "voltage_monitor",
						       NULL);

	regulator_register_notifier(cci_devdata->proc_reg,
				    &ccidevfreq_notifier_block);

	cci_platform_device = pdev;

	return 0;

out_free_resources:
	if (!IS_ERR(cci_devdata->cci_clk))
		clk_put(cci_devdata->cci_clk);
	if (!IS_ERR(cci_devdata->proc_reg))
		regulator_put(cci_devdata->proc_reg);

	return ret;
}

static const struct of_device_id mediatek_cci_devfreq_of_match[] = {
	{ .compatible = "mediatek,mt8183-cci" },
	{ },
};
MODULE_DEVICE_TABLE(of, mediatek_cci_devfreq_of_match);

static struct platform_driver cci_devfreq_driver = {
	.probe	= mtk_cci_devfreq_probe,
	.driver = {
		.name = "mediatek-cci-devfreq",
		.of_match_table = mediatek_cci_devfreq_of_match,
	},
};

static int __init mtk_cci_devfreq_init(void)
{
	int ret = 0;

	ret = devfreq_add_governor(&mtk_cci_devfreq_governor);
	if (ret) {
		pr_err("%s: failed to add governor: %d\n", __func__, ret);
		return ret;
	}

	ret = platform_driver_register(&cci_devfreq_driver);
	if (ret)
		devfreq_remove_governor(&mtk_cci_devfreq_governor);

	return ret;
}
module_init(mtk_cci_devfreq_init)

static void __exit mtk_cci_devfreq_exit(void)
{
	int ret = 0;

	platform_driver_unregister(&cci_devfreq_driver);

	ret = devfreq_remove_governor(&mtk_cci_devfreq_governor);
	if (ret)
		pr_err("%s: failed to remove governor: %d\n", __func__, ret);
}
module_exit(mtk_cci_devfreq_exit)

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("Mediatek CCI devfreq driver");
MODULE_AUTHOR("andrew-sh.cheng");

