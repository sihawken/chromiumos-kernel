// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2025 MediaTek Inc.

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/of.h>
#include <linux/regulator/coupler.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/machine.h>
#include <linux/suspend.h>
#include <linux/delay.h>

#define to_mediatek_coupler(x)	container_of(x, struct mediatek_regulator_coupler, coupler)
#define VSRAM_GPU_MIN_VOLTAGE 750000

struct mediatek_regulator_coupler {
	struct regulator_coupler coupler;
	struct regulator_dev *vsram_rdev;
};

/*
 * We currently support only couples of not more than two vregs and
 * modify the vsram voltage only when changing voltage of vgpu.
 *
 * This function is limited to the GPU<->SRAM voltages relationships.
 */
static int mediatek_regulator_balance_voltage(struct regulator_coupler *coupler,
					      struct regulator_dev *rdev,
					      suspend_state_t state)
{
	struct mediatek_regulator_coupler *mrc = to_mediatek_coupler(coupler);
	int min_uV = 0;
	int max_uV = INT_MAX;
	int tmp_uV = 0;
	int ret;
	const char *rdev_name = rdev_get_name(rdev);

	ret = regulator_check_consumers(rdev, &min_uV, &max_uV, state);
	if (ret < 0)
		return ret;

	ret = regulator_get_voltage_rdev(rdev);
	if (ret < 0)
		return ret;
	printk("this is mediatek_regulator_balance_voltage start %s min_uV:%d, tmp_uV:%d\n", rdev_name, min_uV, ret);
	tmp_uV = ret;
	if (min_uV == 0)
		min_uV = tmp_uV;

	ret = regulator_check_voltage(rdev, &min_uV, &max_uV);
	if (ret < 0)
		return ret;

	if (min_uV >= tmp_uV) {
		ret = regulator_set_voltage_rdev(rdev, min_uV, max_uV, state);
		if (ret)
			return ret;

		ret = regulator_set_voltage_rdev(mrc->vsram_rdev, min_uV, max_uV, state);
		if (ret)
			return ret;
	} else {
		ret = regulator_set_voltage_rdev(mrc->vsram_rdev, min_uV, max_uV, state);
		if (ret)
			return ret;

		if (strstr(rdev_name, "sram") && min_uV <= VSRAM_GPU_MIN_VOLTAGE)  {
			min_uV = VSRAM_GPU_MIN_VOLTAGE;
			max_uV = VSRAM_GPU_MIN_VOLTAGE;
		}
		ret = regulator_set_voltage_rdev(rdev, min_uV, max_uV, state);
		if (ret)
			return ret;
	}
printk("this is mediatek_regulator_balance_voltage vsram_gpu status:%d, vsram_gpu use_count:%d, vgpu status:%d, use_count:%d, min_uV:%d, tmp_uV:%d\n",
		regulator_is_enabled_regmap(rdev), rdev->use_count, regulator_is_enabled_regmap(mrc->vsram_rdev), mrc->vsram_rdev->use_count, min_uV, tmp_uV);
	if (strstr(rdev_name, "sram")) {
		if (tmp_uV == min_uV) {
			if (!regulator_is_enabled_regmap(rdev) &&
					regulator_is_enabled_regmap(mrc->vsram_rdev)) {
				ret = regulator_disable_regmap(mrc->vsram_rdev);
				mrc->vsram_rdev->use_count = 0;
				printk("this is mediatek_regulator_balance_voltage vgpu disable\n");
			} else {
				ret = regulator_enable_regmap(mrc->vsram_rdev);
				mrc->vsram_rdev->use_count = 1;
				printk("this is mediatek_regulator_balance_voltage vgpu enable\n");
			}
		}
	}
	printk("mediatek_regulator_balance_voltage end\n");
	return ret;
}

static int mediatek_regulator_attach(struct regulator_coupler *coupler,
				     struct regulator_dev *rdev)
{
	struct mediatek_regulator_coupler *mrc = to_mediatek_coupler(coupler);
	const char *rdev_name = rdev_get_name(rdev);

	if ((strstr(rdev_name, "vgpu") || strstr(rdev_name, "Vgpu")) &&
		strstr(rdev_name, "buck")) {
		if (mrc->vsram_rdev)
			return -EINVAL;
		mrc->vsram_rdev = rdev;
	} else if (!strstr(rdev_name, "sram")) {
		return 1;
	}

	return 0;
}

static int mediatek_regulator_detach(struct regulator_coupler *coupler,
				     struct regulator_dev *rdev)
{
	struct mediatek_regulator_coupler *mrc = to_mediatek_coupler(coupler);

	if (rdev == mrc->vsram_rdev)
		mrc->vsram_rdev = NULL;

	return 0;
}

static struct mediatek_regulator_coupler mediatek_coupler = {
	.coupler = {
		.attach_regulator = mediatek_regulator_attach,
		.detach_regulator = mediatek_regulator_detach,
		.balance_voltage = mediatek_regulator_balance_voltage,
	},
};

static int mediatek_regulator_coupler_init(void)
{
	if (!of_machine_is_compatible("mediatek,mt8189"))
		return 0;

	return regulator_coupler_register(&mediatek_coupler.coupler);
}
arch_initcall(mediatek_regulator_coupler_init);

MODULE_AUTHOR("Zhigang Qin <zhigang.qin@mediatek.com>");
MODULE_DESCRIPTION("MediaTek Regulator Coupler driver");
MODULE_LICENSE("GPL");
