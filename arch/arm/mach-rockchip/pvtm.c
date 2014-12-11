/*
 * Copyright (c) 2014, Fuzhou Rockchip Electronics Co., Ltd
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 */

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/pm_opp.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>
#include <linux/string.h>

#include "efuse.h"

#define GRF_PVTM_CON0		0x0368
#define PVTM_CORE_ENABLE		(BIT(1) | BIT(0))
#define PVTM_CORE_DISABLE		~(BIT(1) | BIT(0))
#define PVTM_CORE_MASK			(BIT(1) | BIT(0))

#define GRF_PVTM_CON1		0x036c
#define GRF_PVTM_CON2		0x0370

#define GRF_PVTM_STATUS0	0x0374
#define	PVTM_CORE_FREQ_DONE		BIT(1)
#define PVTM_GPU_FREQ_DONE		BIT(0)

#define GRF_PVTM_STATUS1	0x0378
#define GRF_PVTM_STATUS2	0x037c

#define SAMPLE_TIME_US		1000
#define PVTM_SAMPLE_TIMES	5

#define TRAINING_KHZ		(216 * 1000) /* 216MHz */

#define CORE_VDD_MIN_UV		800000
#define CORE_VDD_MAX_UV		1400000
#define CORE_VDD_STEP_UV	25000

struct cpufreq_pvtm_table {
	unsigned int	frequency; /* KHz */
	unsigned int	pvtm_value;
};

static const struct cpufreq_pvtm_table core_pvtm_table_v0[] = {
	// FIXME: added so 1800 (which is initial freq on V2)
	// does not produce warnings
	{ .frequency = 1800000,  .pvtm_value = 23150 },
	{ .frequency = 1608000,  .pvtm_value = 21282 },
	{ .frequency = 1416000,  .pvtm_value = 18076 },
	{ .frequency = 1200000,  .pvtm_value = 15532 },
	{ .frequency = 1008000,  .pvtm_value = 12906 },
	{ .frequency = 816000,  .pvtm_value = 11026 },
	{ .frequency = 600000,  .pvtm_value = 8345 },
	{ .frequency = 408000,  .pvtm_value = 6518 },
	{ .frequency = 216000,  .pvtm_value = 4006 },
	{ .frequency = CPUFREQ_TABLE_END, .pvtm_value = 0 },
};

static const struct cpufreq_pvtm_table core_pvtm_table_v1[] = {
	{ .frequency = 1800000,  .pvtm_value = 26278 },
	{ .frequency = 1608000,  .pvtm_value = 24061 },
	{ .frequency = 1416000,  .pvtm_value = 20081 },
	{ .frequency = 1200000,  .pvtm_value = 16886 },
	{ .frequency = 1008000,  .pvtm_value = 14741 },
	{ .frequency = 816000,  .pvtm_value = 12560 },
	{ .frequency = 600000,  .pvtm_value = 9192 },
	{ .frequency = 408000,  .pvtm_value = 7200 },
	{ .frequency = 216000,  .pvtm_value = 4710 },
	{ .frequency = CPUFREQ_TABLE_END, .pvtm_value = 0 },
};

static const struct cpufreq_pvtm_table core_pvtm_table_v2[] = {
	{ .frequency = 1800000,  .pvtm_value = 27000 },
	{ .frequency = 1608000,  .pvtm_value = 23800 },
	{ .frequency = 1416000,  .pvtm_value = 20400 },
	{ .frequency = 1200000,  .pvtm_value = 16800 },
	{ .frequency = 1008000,  .pvtm_value = 14000 },
	{ .frequency = 816000,  .pvtm_value = 11600 },
	{ .frequency = 600000,  .pvtm_value = 9580 },
	{ .frequency = 408000,  .pvtm_value = 7800 },
	{ .frequency = 216000,  .pvtm_value = 6200 },
	{ .frequency = CPUFREQ_TABLE_END, .pvtm_value = 0 },
};

static const struct cpufreq_pvtm_table *core_pvtm_table[] = {
	core_pvtm_table_v0,
	core_pvtm_table_v1,
	core_pvtm_table_v2,
};

static int rk3288_get_pvtm_value(struct device *dev, struct regmap *grf,
				 unsigned int *value)
{
	int val, cnt = 0;
	int error, retval;

	/*
	 * Set core pvtm sample time to 1ms
	 * Since pvtm source is 24M, so cnt = sampletime(us) * 24
	 */
	val = SAMPLE_TIME_US * 24;
	error = regmap_write(grf, GRF_PVTM_CON1, val);
	if (error) {
		dev_err(dev, "couldn't update GRF_PVTM_CON1: %d\n", error);
		return error;
	}

	val = PVTM_CORE_ENABLE | (PVTM_CORE_MASK << 16);
	error = regmap_write(grf, GRF_PVTM_CON0, val);
	if (error) {
		dev_err(dev, "couldn't update GRF_PVTM_CON0: %d\n", error);
		return error;
	}

	/* wait for setting sample time */
	usleep_range(SAMPLE_TIME_US, SAMPLE_TIME_US);

	/* check core_freq_done bit */
	do {
		error = regmap_read(grf, GRF_PVTM_STATUS0, &val);
		if (!error && (val & PVTM_CORE_FREQ_DONE))
			break;
		udelay(10);
	} while (cnt++ < 100);

	if (cnt >= 100) {
		dev_err(dev, "couldn't read GRF_PVTM_STATUS0: %d/%d\n",
			val, error);
		error = error ? : -ETIMEDOUT;
	} else {
		/* read pvtm value */
		error = regmap_read(grf, GRF_PVTM_STATUS1, value);
		if (error)
			dev_err(dev, "couldn't read GRF_PVTM_STATUS1: %d\n",
				error);
	}

	retval = error ? error : 0;

	/* disable pvtm */
	regmap_read(grf, GRF_PVTM_CON0, &val);
	val = (val & PVTM_CORE_DISABLE) | (PVTM_CORE_MASK << 16);
	error = regmap_write(grf, GRF_PVTM_CON0, val);
	if (error)
		dev_err(dev, "couldn't update GRF_PVTM_CON0: %d\n", error);

	return error ? error : retval;
}

static int rk3288_get_average_pvtm_value(struct device *dev, struct regmap *grf,
					 unsigned int *value)
{
	unsigned int pvtm;
	int i;
	int error;

	*value = 0;

	for (i = 0; i < PVTM_SAMPLE_TIMES; i++) {
		error = rk3288_get_pvtm_value(dev, grf, &pvtm);
		if (error)
			return error;
		*value += pvtm;
	}

	*value /= PVTM_SAMPLE_TIMES;

	return 0;
}

static int
rk3288_generate_opp_cpu_table(struct device *dev,
			      struct regmap *grf,
			      struct device *cpu_dev,
			      struct regulator *cpu_reg,
			      const struct cpufreq_pvtm_table *pvtm_table)
{
	int volt;
	int last_volt = CORE_VDD_MAX_UV;
	int last_opp_volt = CORE_VDD_MAX_UV;
	int freq_idx = 0;
	unsigned int pvtm_value;
	int error;

	for (volt = CORE_VDD_MAX_UV;
	     volt >= CORE_VDD_MIN_UV;
	     volt -= CORE_VDD_STEP_UV) {

		error = regulator_set_voltage_tol(cpu_reg, volt,
						  CORE_VDD_STEP_UV / 2);
		if (error)
			continue;

		udelay(20); /* Wait for voltage to stabilize. */

		error = rk3288_get_average_pvtm_value(dev, grf, &pvtm_value);
		if (error) {
			/* This is serious enough to deserve big warning */
			dev_WARN(dev,
				 "failed to get pvtm value for voltage %d: %d\n",
				 volt, error);
			return error;
		}

		dev_dbg(dev, "voltage=%d pvtm_value=%d\n", volt, pvtm_value);

		while (pvtm_table[freq_idx].frequency != CPUFREQ_TABLE_END &&
		       pvtm_value < pvtm_table[freq_idx].pvtm_value) {
			int freq = pvtm_table[freq_idx].frequency * 1000;

			dev_dbg(cpu_dev,
				"adding OPP freq=%d, voltage=%d (ptvm threshold %d)\n",
				freq, last_volt, pvtm_table[freq_idx].pvtm_value);

			WARN_ON(last_volt > CORE_VDD_MAX_UV);

			error = dev_pm_opp_add(cpu_dev, freq, last_volt);
			if (error) {
				dev_err(cpu_dev,
					"failed to add OPP freq=%d, voltage=%d: %d\n",
					freq, last_volt, error);
				return error;
			}

			last_opp_volt = last_volt;
			freq_idx++;
		}

		if (pvtm_table[freq_idx].frequency == CPUFREQ_TABLE_END)
			break;

		last_volt = volt;
	}

	/*
	 * Finish adding the lower frequencies using the last valid
	 * voltage.
	 */
	while (pvtm_table[freq_idx].frequency != CPUFREQ_TABLE_END) {
		int freq = pvtm_table[freq_idx].frequency * 1000;

		dev_dbg(cpu_dev,
			"adding tail OPP freq=%d, voltage=%d (ptvm threshold %d)\n",
			freq, last_opp_volt, pvtm_table[freq_idx].pvtm_value);

		error = dev_pm_opp_add(cpu_dev, freq, last_opp_volt);
		if (error) {
			dev_err(cpu_dev,
				"failed to add OPP freq=%d, voltage=%d: %d\n",
				freq, last_volt, error);
			return error;
		}

		freq_idx++;
	}

	return 0;
}

static int rk3288_pvtm_train_cpu(struct device *dev, struct regmap *grf,
				 const struct cpufreq_pvtm_table *pvtm_table)
{
	struct device *cpu_dev;
	struct device_node *cpu_np;
	struct regulator *cpu_reg;
	struct clk *cpu_clk;
	unsigned long original_rate;
	int original_volt;
	int error, restore_err;

	cpu_dev = get_cpu_device(0);
	if (!cpu_dev) {
		dev_err(dev, "failed to get cpu0 device\n");
		return -ENODEV;
	}

	cpu_np = of_node_get(cpu_dev->of_node);
	if (!cpu_np) {
		dev_err(dev, "failed to find cpu0 node\n");
		return -ENOENT;
	}

	cpu_reg = regulator_get_optional(cpu_dev, "cpu0");
	if (IS_ERR(cpu_reg)) {
		error = PTR_ERR(cpu_reg);
		if (error != -EPROBE_DEFER)
			dev_err(dev, "failed to get cpu0 regulator: %d\n",
				error);
		else
			dev_dbg(dev, "cpu0 regulator not ready\n");
		goto out;
	}

	original_volt = regulator_get_voltage(cpu_reg);
	if (original_volt < 0) {
		error = original_volt;
		dev_err(dev, "failed to get current cpu0 voltage: %d\n", error);
		goto out_put_regulator;
	}

	cpu_clk = clk_get(cpu_dev, NULL);
	if (IS_ERR(cpu_clk)) {
		error = PTR_ERR(cpu_clk);
		if (error != -EPROBE_DEFER)
			dev_err(dev, "failed to get cpu0 clock: %d\n", error);
		goto out_put_regulator;
	}

	original_rate = clk_get_rate(cpu_clk);
	if (!original_rate) {
		dev_dbg(dev, "failed to get original CPU rate\n");
		error = -EPROBE_DEFER;
		goto out_clk_put;
	}

	error = clk_set_rate(cpu_clk, TRAINING_KHZ * 1000);
	if (error) {
		dev_err(dev, "failed to set cpu0 clock rate: %d\n", error);
		goto out_restore_rate;
	}

	error = rk3288_generate_opp_cpu_table(dev, grf, cpu_dev, cpu_reg,
					      pvtm_table);

out_restore_rate:
	/*
	 * Try to restore original voltage/frequency (which should be higher
	 * than what we end up with after generating OPP table. If we fail
	 * hopefully cpufreq driver will be able to recover still.
	 */
	restore_err = regulator_set_voltage(cpu_reg,
					    original_volt, original_volt);
	if (restore_err) {
		dev_err(dev, "failed to restore voltage to %d: %d\n",
			original_volt, restore_err);
	} else {
		restore_err = clk_set_rate(cpu_clk, original_rate);
		if (restore_err)
			dev_err(dev, "failed to restore clock rate to %ld: %d\n",
				original_rate, restore_err);
	}
out_clk_put:
	clk_put(cpu_clk);
out_put_regulator:
	regulator_put(cpu_reg);
out:
	of_node_put(cpu_np);
	return error ? error : 0;
}

static int rk3288_copy_property(struct device_node *np,
				struct property *p, const char *new_name)
{
	struct property *new_p;
	int error;

	new_p = kzalloc(sizeof(*new_p), GFP_KERNEL);
	if (!new_p)
		return -ENOMEM;

	new_p->name = kstrdup(new_name, GFP_KERNEL);
	if (!new_p->name) {
		error = -ENOMEM;
		goto err_free_mem;
	}

	new_p->length = p->length;
	new_p->value = p->value;

	error = of_add_property(np, new_p);
	if (error)
		goto err_free_name;

	return 0;

err_free_name:
	kfree(new_p->name);
err_free_mem:
	kfree(new_p);
	return error;
}

static int rk3288_cpu0_rename_properties(const char *from, const char *to)
{
	struct device *cpu_dev;
	struct device_node *np;
	struct property *from_prop;
	int error;

	cpu_dev = get_cpu_device(0);
	if (!cpu_dev)
		return -ENXIO;

	np = of_node_get(cpu_dev->of_node);
	if (!np)
		return -ENXIO;

	from_prop = of_find_property(np, from, NULL);
	if (!from_prop)
		error = 0;
	else {
		error = rk3288_copy_property(np, from_prop, to);
		if (!error)
			of_remove_property(np, from_prop);
	}

	of_node_put(np);
	return error;
}

static int rk3288_ptvm_get_chip_version(struct device *dev,
					unsigned int *version)
{
	struct device_node *efuse_np;
	struct platform_device *efuse;
	int retval;

	efuse_np = of_parse_phandle(dev->of_node, "rockchip,efuse", 0);
	if (!efuse_np) {
		dev_err(dev, "missing rockchip,efuse property\n");
		return -EINVAL;
	}

	efuse = of_find_device_by_node(efuse_np);
	of_node_put(efuse_np);

	if (!efuse) {
		dev_err(dev, "couldn't find efuse device\n");
		return -EINVAL;
	}

	retval = rockchip_efuse_get_chip_version(efuse, version);
	platform_device_put(efuse);
	return retval;
}

static int rk3288_pvtm_probe(struct platform_device *pdev)
{
	struct device_node *np = pdev->dev.of_node;
	const struct cpufreq_pvtm_table *pvtm_table;
	struct clk *pvtm_clk;
	struct regmap *grf;
	unsigned int chip_version;
	int error;

	/*
	 * This basically zaps the operating points table in device tree
	 * so that cpufreq-cpu0 driver can not access it. This will cause
	 * it to return -EPROBE_DEFER until we are done initializing
	 * our OPP table for it.
	 *
	 * We rely on Rockchip init code to enumerate device tree devices
	 * before creating cpufreq-cpu0 device so that our driver gets to
	 * run before cpufreq-cpu0 driver.
	 */
	rk3288_cpu0_rename_properties("operating-points",
				      "original-operating-points");

	error = rk3288_ptvm_get_chip_version(&pdev->dev, &chip_version);
	if (error) {
		if (error == -EAGAIN)
			error = -EPROBE_DEFER;
		goto out_restore_opp;
	}

	dev_info(&pdev->dev, "chip version: %d\n", chip_version);

	if (chip_version >= ARRAY_SIZE(core_pvtm_table)) {
		/* We want to be really loud about this */
		dev_WARN(&pdev->dev,
			 "Invalid chip version %d, expected range 0..%zd, PVTM can not run!\n",
			 chip_version, ARRAY_SIZE(core_pvtm_table) - 1);
		error = -EINVAL;
		goto out_restore_opp;
	}

	pvtm_table = core_pvtm_table[chip_version];
	if (!pvtm_table) {
		/*
		 * If chip version is within the bounds but the table
		 * is empty we'll rely on OPPs defined in device
		 * tree (if any) and PVTM will not be used.
		 */
		dev_info(&pdev->dev,
			 "No PTVM data for this chip version\n");
		error = -ENXIO;
		goto out_restore_opp;
	}

	grf = syscon_regmap_lookup_by_phandle(np, "rockchip,grf");
	if (IS_ERR(grf)) {
		error = PTR_ERR(grf);
		dev_err(&pdev->dev, "couldn't find grf regmap: %d\n", error);
		goto out_restore_opp;
	}

	pvtm_clk = clk_get(&pdev->dev, "pvtmcore_clk");
	if (IS_ERR(pvtm_clk)) {
		error = PTR_ERR(pvtm_clk);
		if (error != -EPROBE_DEFER)
			dev_err(&pdev->dev,
				"failed to get pvtm core clock: %d\n",
				error);
		goto out_restore_opp;
	}

	error = clk_prepare_enable(pvtm_clk);
	if (error) {
		dev_err(&pdev->dev, "failed to enable converter clock: %d\n",
			error);
		goto out_clk_put;
	}

	error = rk3288_pvtm_train_cpu(&pdev->dev, grf, pvtm_table);

	/*
	 * Clean up as we no longer need the resources.
	 */
	clk_disable_unprepare(pvtm_clk);
out_clk_put:
	clk_put(pvtm_clk);
out_restore_opp:
	if (error && error != -EPROBE_DEFER)
		rk3288_cpu0_rename_properties("original-operating-points",
					      "operating-points");

	return error;
}

static const struct of_device_id rk3288_pvtm_match[] = {
	{ .compatible = "rockchip,rk3288-pvtm", },
	{ /* sentinel */ },
};

static struct platform_driver rk3288_pvtm_driver = {
	.probe = rk3288_pvtm_probe,
	.driver = {
		.name = "rk3288-pvtm",
		.of_match_table = of_match_ptr(rk3288_pvtm_match),
		.suppress_bind_attrs = true,
	},
};

static int __init rk3288_ptvm_init(void)
{
	return platform_driver_register(&rk3288_pvtm_driver);
}
module_init(rk3288_ptvm_init);
/*
 * Note that we do not allow unloading this driver even if it
 * gets compiled as a module because it does not expect to find
 * CPU0 OPP table already populated which would happen if we bind/unbind
 * the driver or load/unload the module.
 */

MODULE_AUTHOR("Lin Huang <hl@rock-chips.com>");
MODULE_DESCRIPTION("RK3288 PVTM Driver");
MODULE_LICENSE("GPL");
