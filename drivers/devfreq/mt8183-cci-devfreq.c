// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2018 MediaTek Inc.
#include <linux/cpu.h>
#include <linux/cpufreq.h>
#include <linux/devfreq.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>

#include "governor.h"

#define MAX_VOLT_LIMIT		(1150000)
#define CCI_BW_CNT_NUM		8

#define OFFSET_CCI_BW_CNT	0x20
#define OFFSET_CCI_CONFIG	0x04
#define OFFSET_ID_MASK		0x14

#define PORT_SHIFT		12
#define MASTER_PORT_SHIFT	9
#define CHANNEL_SHIFT		7

#define TARGET_ID_MASK_ALL	0b1111111

#define ENABLE_COUNTER(a)	(1<<(a+2))
#define CONFIG_SHIFT(a)		(((a) & 1) << 4)
#define TARGET_MASK_SHIFT(a)	(((a) & 7) << 3)

struct freq_map {
	unsigned int cci_bw;
	unsigned int target_freq;
};

struct cci_devfreq_data {
	struct devfreq		*devfreq;
	struct regulator	*proc_reg;
	struct freq_map		*bw_map;
	struct clk		*cci_clk;
	void __iomem 		*base;
	unsigned long		buck_volt;
	unsigned long		cci_bw_cnt[CCI_BW_CNT_NUM];
	int			bw_map_size;
};

static int mtk_cci_governor_get_target(struct devfreq *devfreq,
				       unsigned long *freq)
{
	struct cci_devfreq_data *cci_devdata;
	struct dev_pm_opp	*opp;
	unsigned long	opp_rate;
	int err, i, opp_voltage, old_voltage;
	unsigned long cci_bw_cnt_nxt, cci_bw_sum = 0, cci_delta;

	cci_devdata = dev_get_drvdata(devfreq->dev.parent);

	/* setting frequency and voltage by cci_bw_cnt */
	for (i = 0; i < CCI_BW_CNT_NUM; i++) {
		cci_bw_cnt_nxt = readl(cci_devdata->base + OFFSET_CCI_BW_CNT +
				       4 * i);
		if (cci_bw_cnt_nxt < cci_devdata->cci_bw_cnt[i])
			cci_delta = (ULONG_MAX - cci_bw_cnt_nxt) +
				    cci_devdata->cci_bw_cnt[i];
		else
			cci_delta = cci_bw_cnt_nxt - cci_devdata->cci_bw_cnt[i];
		printk(KERN_DEBUG "counter %d: %u\n", i, cci_delta);
		cci_devdata->cci_bw_cnt[i] = cci_bw_cnt_nxt;
		cci_bw_sum += cci_delta;
	}
	printk(KERN_DEBUG "bw_sum: %u\n", cci_bw_sum);

	if (cci_devdata->bw_map_size == -1) {
		printk(KERN_DEBUG "map error\n");
		return 0;
	}
	for (i = 0; i < cci_devdata->bw_map_size; i++) {
		if (cci_devdata->bw_map[i].cci_bw >= cci_bw_sum)
			break;
	}
	if (i == cci_devdata->bw_map_size)
		i--;
	opp_rate = cci_devdata->bw_map[i].target_freq;
	printk(KERN_DEBUG "target freq %u\n", opp_rate);
	opp = dev_pm_opp_find_freq_floor(devfreq->dev.parent, &opp_rate);
	*freq = opp_rate;

	opp_voltage = dev_pm_opp_get_voltage(opp);
	old_voltage = regulator_get_voltage(cci_devdata->proc_reg);
	if (opp_voltage > old_voltage) {
		err = regulator_set_voltage(cci_devdata->proc_reg, opp_voltage,
							MAX_VOLT_LIMIT);
		if (err)
			pr_err("Cannot set voltage %lu uV\n", opp_voltage);
	}
	return 0;
}

static int mtk_cci_governor_event_handler(struct devfreq *devfreq,
					  unsigned int event, void *data)
{
	switch (event) {
	case DEVFREQ_GOV_START:
		devfreq_monitor_start(devfreq);
		break;

	case DEVFREQ_GOV_STOP:
		devfreq_monitor_stop(devfreq);
		break;

	case DEVFREQ_GOV_SUSPEND:
		devfreq_monitor_suspend(devfreq);
		break;

	case DEVFREQ_GOV_RESUME:
		devfreq_monitor_resume(devfreq);
		break;

	default:
		break;
	}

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

	cci_devdata = dev_get_drvdata(dev);

	clk_set_rate(cci_devdata->cci_clk, *freq);

	return 0;
}

static struct devfreq_dev_profile cci_devfreq_profile = {
	.polling_ms	= 100,
	.target		= mtk_cci_devfreq_target,
};

static void mtk_cci_set_config(struct cci_devfreq_data *cci, int id, int port,
			       int master, int channel)
{
	u16 offset = OFFSET_CCI_CONFIG + ((id >> 1) << 2);
	u32 temp = readl(cci->base + offset);
	u32 val = port << PORT_SHIFT | master << MASTER_PORT_SHIFT |
		  channel << CHANNEL_SHIFT;
	temp &= ~(0xffff << CONFIG_SHIFT(id));
	writel(val << CONFIG_SHIFT(id) | temp, cci->base + offset);
}

static void mtk_cci_set_target_mask(struct cci_devfreq_data *cci, int id,
				    int mask)
{
	u16 offset = OFFSET_ID_MASK + ((id >> 2) << 2);
	u32 temp = readl(cci->base + offset);
	temp &= ~(0xff << TARGET_MASK_SHIFT(id));
	writel(mask << TARGET_MASK_SHIFT(id) | temp, cci->base + offset);
}

#define NUM_COLS 2
int read_table(struct freq_map **map_ptr)
{
	int len, nf, i, j;
	u32 data;
	struct device_node *of_node;

	of_node = of_find_node_by_name(NULL, "cci");
	if (!of_find_property(of_node, "cci-bw-to-dev-map", &len))
		return -1;
	len /= sizeof(data);

	if (len % NUM_COLS || len == 0)
		return -1;
	nf = len / NUM_COLS;

	*map_ptr = kzalloc((nf + 1) * sizeof(struct freq_map), GFP_KERNEL);
	if (!(*map_ptr))
		return -1;

	for (i = 0, j = 0; i < nf; i++, j += NUM_COLS) {
		of_property_read_u32_index(of_node, "cci-bw-to-dev-map", j,
					   &data);
		(*map_ptr)[i].cci_bw = data;

		of_property_read_u32_index(of_node, "cci-bw-to-dev-map", j + 1,
					   &data);
		(*map_ptr)[i].target_freq = data;
	}

	return nf;
}

static int mtk_cci_devfreq_probe(struct platform_device *pdev)
{
	struct device *cci_dev = &pdev->dev;
	struct cci_devfreq_data *cci_devdata;
	struct resource *res;
	void __iomem *base;
	int i, ret, counter_en;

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

	/* init cci bandwidth counter  */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	base = devm_ioremap(&pdev->dev, res->start, resource_size(res));
	if (IS_ERR(base))
		return PTR_ERR(base);
	cci_devdata->base = base;

	// don't care source of master port, leave 0.
	mtk_cci_set_config(cci_devdata, 0, 4, 0, 0);
	mtk_cci_set_config(cci_devdata, 1, 4, 0, 1);
	mtk_cci_set_config(cci_devdata, 2, 4, 0, 2);
	mtk_cci_set_config(cci_devdata, 3, 4, 0, 3);
	mtk_cci_set_config(cci_devdata, 4, 5, 0, 0);
	mtk_cci_set_config(cci_devdata, 5, 5, 0, 1);
	mtk_cci_set_config(cci_devdata, 6, 5, 0, 2);
	mtk_cci_set_config(cci_devdata, 7, 5, 0, 3);

	mtk_cci_set_target_mask(cci_devdata, 0, TARGET_ID_MASK_ALL);
	mtk_cci_set_target_mask(cci_devdata, 1, TARGET_ID_MASK_ALL);
	mtk_cci_set_target_mask(cci_devdata, 2, TARGET_ID_MASK_ALL);
	mtk_cci_set_target_mask(cci_devdata, 3, TARGET_ID_MASK_ALL);
	mtk_cci_set_target_mask(cci_devdata, 4, TARGET_ID_MASK_ALL);
	mtk_cci_set_target_mask(cci_devdata, 5, TARGET_ID_MASK_ALL);
	mtk_cci_set_target_mask(cci_devdata, 6, TARGET_ID_MASK_ALL);
	mtk_cci_set_target_mask(cci_devdata, 7, TARGET_ID_MASK_ALL);

	counter_en = 1 | ENABLE_COUNTER(0) | ENABLE_COUNTER(1) |
		ENABLE_COUNTER(2) | ENABLE_COUNTER(3) | ENABLE_COUNTER(4) |
		ENABLE_COUNTER(5) | ENABLE_COUNTER(6) | ENABLE_COUNTER(7);
	writel(counter_en, cci_devdata->base);

	for (i = 0; i < CCI_BW_CNT_NUM; i++) {
		cci_devdata->cci_bw_cnt[i] = readl(cci_devdata->base +
						   OFFSET_CCI_BW_CNT + 4 * i);
	}

	cci_devdata->bw_map_size = read_table(&cci_devdata->bw_map);

	/* create cci_devfreq and add to cci device.
	 * governor is voltage_monitor.
	 * governor will get platform_device data to make decision.
	 */
	cci_devdata->devfreq = devm_devfreq_add_device(cci_dev,
						       &cci_devfreq_profile,
						       "voltage_monitor",
						       NULL);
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

