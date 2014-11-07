/*
 * Copyright (C) 2014 Google, Inc.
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
#include <linux/completion.h>
#include <linux/devfreq.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/pm_opp.h>
#include <linux/regulator/consumer.h>
#include <linux/suspend.h>

#define RK3288_DMC_NUM_CH	2
#define DMC_UPTHRESHOLD		15
#define DMC_DOWNDIFFERENTIAL	10

struct dmc_usage {
	u32 write;
	u32 read;
	u32 active;
	u32 time;
};

struct rk3288_dmcfreq {
	struct devfreq *devfreq;
	struct devfreq_simple_ondemand_data ondemand_data;
	struct clk *ddr_clk;
	struct regulator *vdd_logic;
	struct dmc_usage ch_usage[RK3288_DMC_NUM_CH];
	struct mutex lock;

	void __iomem *grf;
	void __iomem *pmu;
	void __iomem *noc;
	void __iomem *dmc;

	unsigned long rate, volt;
	bool enabled;
};

static int rk3288_dmcfreq_target(struct device *dev, unsigned long *freq,
				 u32 flags)
{
	struct rk3288_dmcfreq *dmc = dev_get_drvdata(dev);
	struct dev_pm_opp *opp;
	unsigned long rate, old_rate;
	unsigned long volt, old_volt;
	int err = 0;

	rcu_read_lock();
	opp = devfreq_recommended_opp(dev, freq, flags);
	if (IS_ERR(opp)) {
		rcu_read_unlock();
		return PTR_ERR(opp);
	}
	rate = dev_pm_opp_get_freq(opp);
	volt = dev_pm_opp_get_voltage(opp);
	rcu_read_unlock();

	old_rate = dmc->rate;
	old_volt = dmc->volt;

	if (old_rate == rate)
		return 0;

	printk("Usage %s %u %u %u %u %u %u\n", __func__, dmc->ch_usage[0].write,
			dmc->ch_usage[0].read, dmc->ch_usage[0].time,
			dmc->ch_usage[1].write, dmc->ch_usage[1].read,
			dmc->ch_usage[1].time);
	printk("DDR frequency %lu\n", rate);

	mutex_lock(&dmc->lock);

	if (old_rate < rate)
		err = regulator_set_voltage(dmc->vdd_logic, volt, volt);
	if (err) {
		dev_err(dev, "Unable to set voltage %lu\n", volt);
		goto out;
	}

	err = clk_set_rate(dmc->ddr_clk, rate);
	if (err) {
		dev_err(dev, "Unable to set freq %lu\n", rate);
		goto rate;
	}

	if (old_rate > rate)
		err = regulator_set_voltage(dmc->vdd_logic, volt, volt);
	if (err) {
		dev_err(dev, "Unable to set voltage %lu\n", volt);
		goto volt;
	}

	dmc->rate = rate;
	dmc->volt = volt;
	goto out;

volt:
	clk_set_rate(dmc->ddr_clk, old_rate);
rate:
	regulator_set_voltage(dmc->vdd_logic, old_volt, old_volt);
out:
	mutex_unlock(&dmc->lock);
	return err;
}

static void rk3288_dmc_start_hardware_counter(struct rk3288_dmcfreq *dmc)
{
	u32 tmp;
	int i;

	for (i = 1; i < 4; i++) {
		writel_relaxed(0x8, dmc->noc+(0x400 * i + 0x8));
		writel_relaxed(0x1, dmc->noc+(0x400 * i + 0xc));
		/* TODO: What are these registers? */
		writel_relaxed(0x6, dmc->noc+(0x400 * i + 0x138));
		writel_relaxed(0x10, dmc->noc+(0x400 * i + 0x14c));
		writel_relaxed(0x8, dmc->noc+(0x400 * i + 0x160));
		writel_relaxed(0x10, dmc->noc+(0x400 * i + 0x174));
	}

	tmp = (readl_relaxed(dmc->pmu + 0x9c) >> 13) & 7;
	writel_relaxed((tmp == 3) ? 0xc000c000 : 0xe000e000, dmc->grf + 0x0254);

	for (i = 1; i < 4; i++)
		writel_relaxed(0x1, dmc->noc + (0x400 * i + 0x28));
}

static void rk3288_dmc_stop_hardware_counter(struct rk3288_dmcfreq *dmc)
{
	writel_relaxed(0xc0000000, dmc->grf + 0x0254);
}

static int rk3288_dmc_get_busier_ch(struct rk3288_dmcfreq *dmc)
{
	u64 tmp, max = 0;
	int i, busier_ch;

	rk3288_dmc_stop_hardware_counter(dmc);
	/* Find out which channel is busier */
	for (i = 0; i < RK3288_DMC_NUM_CH; i++) {
		dmc->ch_usage[i].write = readl_relaxed(dmc->grf + 0x02ac +
				i * 16);
		dmc->ch_usage[i].read = readl_relaxed(dmc->grf + 0x02b0 +
				i * 16);
		dmc->ch_usage[i].active = readl_relaxed(dmc->grf + 0x02b4 +
				i * 16);
		dmc->ch_usage[i].time = readl_relaxed(dmc->grf + 0x02b8 +
				i * 16);
		tmp = (u64)dmc->ch_usage[i].write + dmc->ch_usage[i].read;
		if (tmp > max) {
			busier_ch = i;
			max = tmp;
		}
	}
	rk3288_dmc_start_hardware_counter(dmc);

	return busier_ch;
}

static int rk3288_dmcfreq_get_dev_status(struct device *dev,
					 struct devfreq_dev_status *stat)
{
	struct rk3288_dmcfreq *dmc = dev_get_drvdata(dev);
	int busier_ch;

	busier_ch = rk3288_dmc_get_busier_ch(dmc);
	stat->current_frequency = dmc->rate;
	stat->busy_time = (dmc->ch_usage[busier_ch].write +
		dmc->ch_usage[busier_ch].read) * 4;
	stat->total_time = dmc->ch_usage[busier_ch].time;

	return 0;
}

static void rk3288_dmcfreq_exit(struct device *dev)
{
	struct rk3288_dmcfreq *data = dev_get_drvdata(dev);

	devfreq_unregister_opp_notifier(dev, data->devfreq);
}

static struct devfreq_dev_profile rk3288_devfreq_dmc_profile = {
	/* TODO: read this during probe? */
	.initial_freq	= 648000,
	.polling_ms	= 200,
	.target		= rk3288_dmcfreq_target,
	.get_dev_status	= rk3288_dmcfreq_get_dev_status,
	.exit		= rk3288_dmcfreq_exit,
};

static int rk3288_dmcfreq_resume(struct device *dev)
{
	struct rk3288_dmcfreq *dmc = dev_get_drvdata(dev);

	rk3288_dmc_stop_hardware_counter(dmc);
	rk3288_dmc_start_hardware_counter(dmc);
	return devfreq_resume_device(dmc->devfreq);
}

static int rk3288_dmcfreq_suspend(struct device *dev)
{
	struct rk3288_dmcfreq *dmc = dev_get_drvdata(dev);

	return devfreq_suspend_device(dmc->devfreq);
}

static const struct dev_pm_ops rk3288_dmcfreq_pm = {
	.resume	= rk3288_dmcfreq_resume,
	.suspend = rk3288_dmcfreq_suspend,
};

static int rk3288_get_iomem(struct device *dev, const char *name,
			    void __iomem **mem)
{
	void __iomem *addr;
	struct device_node *node;
	struct resource res;
	int err;

	node = of_parse_phandle(dev->of_node, name, 0);
	err = of_address_to_resource(node, 0, &res);
	if (err) {
		dev_err(dev, "Could not find %s\n", name);
		return err;
	}
	addr = devm_ioremap(dev, res.start, resource_size(&res));
	if (!addr)
		return -ENOMEM;

	*mem = addr;
	return 0;
}

static int rk3288_dmcfreq_probe(struct platform_device *pdev)
{
	struct rk3288_dmcfreq *dmc;
	struct dev_pm_opp *opp;
	struct device *dev = &pdev->dev;
	struct device_node *node;
	struct resource res;
	int err = 0;

	dmc = devm_kzalloc(&pdev->dev, sizeof(*dmc), GFP_KERNEL);
	if (dmc == NULL) {
		dev_err(dev, "Cannot allocate memory.\n");
		return -ENOMEM;
	}

	mutex_init(&dmc->lock);

	err = rk3288_get_iomem(dev, "rockchip,dmc", &dmc->dmc);
	if (err)
		goto out;

	err = rk3288_get_iomem(dev, "rockchip,grf", &dmc->grf);
	if (err)
		goto grf;

	err = rk3288_get_iomem(dev, "rockchip,pmu", &dmc->pmu);
	if (err)
		goto pmu;

	err = rk3288_get_iomem(dev, "rockchip,noc", &dmc->noc);
	if (err)
		goto noc;

	dmc->vdd_logic = devm_regulator_get(dev, "vdd_logic");
	if (IS_ERR(dmc->vdd_logic)) {
		dev_err(dev, "Cannot get the regulator \"vdd_logic\"\n");
		err = PTR_ERR(dmc->vdd_logic);
		goto reg;
	}

	/* TODO: integrate this better with the clk-pll driver */
	dmc->ddr_clk = devm_clk_get(dev, "ddr_test");
	if (IS_ERR(dmc->ddr_clk)) {
		dev_err(dev, "Cannot get the clock \"ddr_test\"\n");
		err = PTR_ERR(dmc->ddr_clk);
		goto clk;
	};

	if (of_init_opp_table(dev)) {
		dev_err(dev, "Invalid operating-points in device tree.\n");
		err = -EINVAL;
		goto opp;
	}

	dmc->ondemand_data.upthreshold = DMC_UPTHRESHOLD;
	dmc->ondemand_data.downdifferential = DMC_DOWNDIFFERENTIAL;
	dmc->devfreq = devfreq_add_device(dev, &rk3288_devfreq_dmc_profile,
					  "simple_ondemand",
					  &dmc->ondemand_data);
	if (IS_ERR(dmc->devfreq))
		err = PTR_ERR(dmc->devfreq);
	else {
		platform_set_drvdata(pdev, dmc);
		return 0;
	}

opp:
	devm_clk_put(dev, dmc->ddr_clk);
clk:
	devm_regulator_put(dmc->vdd_logic);
reg:
	devm_iounmap(dev, dmc->noc);
noc:
	devm_iounmap(dev, dmc->pmu);
pmu:
	devm_iounmap(dev, dmc->grf);
grf:
	devm_iounmap(dev, dmc->dmc);
out:
	devm_kfree(dev, dmc);
	return err;
}

static int rk3288_dmcfreq_remove(struct platform_device *pdev)
{
	struct rk3288_dmcfreq *dmc = platform_get_drvdata(pdev);

	devfreq_remove_device(dmc->devfreq);

	return 0;
}

static struct of_device_id rk3288_dmcfreq_of_match[] = {
	{ .compatible = "rockchip,rk3288-dmcfreq", },
	{ },
};

static struct platform_driver rk3288_dmcfreq_driver = {
	.probe	= rk3288_dmcfreq_probe,
	.remove	= rk3288_dmcfreq_remove,
	.driver = {
		.name	= "rk3288-dmcfreq",
		.owner	= THIS_MODULE,
		.pm	= &rk3288_dmcfreq_pm,
		.of_match_table = rk3288_dmcfreq_of_match,
	},
};

module_platform_driver(rk3288_dmcfreq_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Rockchip dmcfreq driver with devfreq framework");
MODULE_AUTHOR("Derek Basehore <dbasehore@chromium.org>");
