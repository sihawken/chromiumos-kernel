/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright 2025 Google LLC
 */

#include <linux/clk-provider.h>
#include <linux/device.h>
#include <linux/of.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/machine.h>

#include "ghpm_wrapper.h"
#include "gpufreq_v2.h"

struct mtk_gpufreq {
	struct device *dev;

	struct clk_hw clk_hw;
	unsigned cur_rate;

	int cur_uV;
};

static int gpueb_power(bool on)
{
	const enum ghpm_state ghpm = on ? GHPM_ON : GHPM_OFF;
	const enum mfg0_off_state mfg1 = MFG1_OFF;
	const enum gpueb_low_power_event event = on ? SUSPEND_POWER_ON :
						      SUSPEND_POWER_OFF;

	return gpueb_ctrl(ghpm, mfg1, event);
}

static int gpufreq_power(bool on)
{
	/* on,off/ SWCG(BG3D)/ MTCMOS/ BUCK */
	const enum gpufreq_power_state state = on ? GPU_PWR_ON : GPU_PWR_OFF;
	const int ret = gpufreq_power_control(state);

	return ret >= 0 ? 0 : ret;
}

static struct mtk_gpufreq *clk_to_gpufreq(struct clk_hw *hw)
{
	return container_of(hw, struct mtk_gpufreq, clk_hw);
}

static int gpufreq_clk_prepare(struct clk_hw *hw)
{
	struct mtk_gpufreq *gpufreq = clk_to_gpufreq(hw);
	int ret;

	ret = gpueb_power(true);
	if (ret) {
		dev_err(gpufreq->dev, "failed to power on gpueb\n");
		return ret;
	}

	ret = gpufreq_power(true);
	if (ret) {
		dev_err(gpufreq->dev, "failed to power on gpufreq\n");
		gpueb_power(false);
		return ret;
	}

	return 0;
}

static void gpufreq_clk_unprepare(struct clk_hw *hw)
{
	gpufreq_power(false);
	gpueb_power(false);
}

static unsigned long gpufreq_clk_recalc_rate(struct clk_hw *hw,
					     unsigned long parent_rate)
{
	const enum gpufreq_target target = TARGET_DEFAULT;
	const unsigned int khz = gpufreq_get_cur_freq(target);

	return khz * 1000ul;
}

static long gpufreq_clk_round_rate(struct clk_hw *hw, unsigned long rate,
				   unsigned long *parent_rate)
{
	return rate;
}

static int gpufreq_clk_set_rate(struct clk_hw *hw, unsigned long rate,
				unsigned long parent_rate)
{
	const enum gpufreq_target target = TARGET_DEFAULT;
	const unsigned int khz = rate / 1000ul;
	struct mtk_gpufreq *gpufreq = clk_to_gpufreq(hw);

	if (gpufreq->cur_rate == rate)
		return 0;

	const int oppidx = gpufreq_get_oppidx_by_freq(target, khz);
	if (oppidx < 0)
		return -EINVAL;

	const int ret = gpufreq_fix_target_oppidx(target, oppidx);
	if (ret)
		return ret;

	gpufreq->cur_rate = rate;

	return 0;
}

static const struct clk_ops gpufreq_clk_ops = {
	.prepare = gpufreq_clk_prepare,
	.unprepare = gpufreq_clk_unprepare,
	.round_rate = gpufreq_clk_round_rate,
	.recalc_rate = gpufreq_clk_recalc_rate,
	.set_rate = gpufreq_clk_set_rate,
};

static const struct clk_init_data gpufreq_clk_init = {
	.name = "gpufreq-clk",
	.ops = &gpufreq_clk_ops,
};

static int gpufreq_clk_register(struct mtk_gpufreq *gpufreq)
{
	int ret;

	gpufreq->clk_hw.init = &gpufreq_clk_init;

	ret = devm_clk_hw_register(gpufreq->dev, &gpufreq->clk_hw);
	if (ret) {
		dev_err(gpufreq->dev, "failed to register clk");
		return ret;
	}

	ret = devm_of_clk_add_hw_provider(gpufreq->dev, of_clk_hw_simple_get,
					  &gpufreq->clk_hw);
	if (ret) {
		dev_err(gpufreq->dev, "failed to add clk provider");
		return ret;
	}

	return 0;
}

static int gpufreq_reg_set_voltage(struct regulator_dev *rdev, int min_uV,
				   int max_uV, unsigned *selector)
{
	struct mtk_gpufreq *gpufreq = rdev_get_drvdata(rdev);

	gpufreq->cur_uV = min_uV;

	return 0;
}

static int gpufreq_reg_get_voltage(struct regulator_dev *rdev)
{
	const struct mtk_gpufreq *gpufreq = rdev_get_drvdata(rdev);
	return gpufreq->cur_uV;
}

static const struct regulator_ops gpufreq_reg_ops = {
	.set_voltage = gpufreq_reg_set_voltage,
	.get_voltage = gpufreq_reg_get_voltage,
};

static const struct regulator_desc gpufreq_reg_desc = {
	.name = "gpufreq-reg",
	.of_match = of_match_ptr("gpufreq-wrapper"),
	.ops = &gpufreq_reg_ops,
	.continuous_voltage_range = true,
};

static int gpufreq_reg_register(struct mtk_gpufreq *gpufreq)
{
	const struct regulator_config config = {
		.dev = gpufreq->dev,
		.driver_data = gpufreq,
	};
	struct regulator_dev *rdev;

	rdev = devm_regulator_register(gpufreq->dev, &gpufreq_reg_desc,
				       &config);
	if (IS_ERR(rdev)) {
		dev_err(gpufreq->dev, "failed to register regulator\n");
		return PTR_ERR(rdev);
	}

	return 0;
}

int gpufreq_register_clk_and_reg(struct device *dev)
{
	struct mtk_gpufreq *gpufreq;
	int ret;

	gpufreq = devm_kzalloc(dev, sizeof(*gpufreq), GFP_KERNEL);
	if (!gpufreq)
		return -ENOMEM;

	gpufreq->dev = dev;

	ret = gpufreq_clk_register(gpufreq);
	if (ret)
		return ret;

	return gpufreq_reg_register(gpufreq);
}
