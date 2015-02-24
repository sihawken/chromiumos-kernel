/*
 * drivers/misc/bluedroid_pm.c
 *
 * Copyright (c) 2014, NVIDIA Corporation. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#include <linux/err.h>
#include <linux/types.h>
#include <linux/uaccess.h>
#include <linux/fs.h>
#include <linux/gpio.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/regulator/consumer.h>
#include <linux/rfkill.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/of_gpio.h>

struct bluedroid_pm_data {
	int gpio_reset;
	int gpio_shutdown;
	int ext_wake;
	struct regulator *vdd_3v3;
	struct regulator *vdd_1v8;
	struct rfkill *rfkill;
	struct device *dev;
};

static void bluedroid_pm_free_res(struct bluedroid_pm_data *bluedroid_pm);

static int bluedroid_pm_rfkill_set_power(void *data, bool blocked)
{
	struct bluedroid_pm_data *bluedroid_pm = data;

	if (blocked) {
		if (gpio_is_valid(bluedroid_pm->gpio_shutdown))
			gpio_set_value_cansleep(bluedroid_pm->gpio_shutdown, 0);
		if (gpio_is_valid(bluedroid_pm->gpio_reset))
			gpio_set_value_cansleep(bluedroid_pm->gpio_reset, 0);
		if (!IS_ERR(bluedroid_pm->vdd_3v3))
			regulator_disable(bluedroid_pm->vdd_3v3);
		if (!IS_ERR(bluedroid_pm->vdd_1v8))
			regulator_disable(bluedroid_pm->vdd_1v8);
	} else {
		int ret = 0, ret2 = 0;
		if (!IS_ERR(bluedroid_pm->vdd_3v3))
			ret = regulator_enable(bluedroid_pm->vdd_3v3);
		if (!IS_ERR(bluedroid_pm->vdd_1v8))
			ret2 = regulator_enable(bluedroid_pm->vdd_1v8);
		if (gpio_is_valid(bluedroid_pm->gpio_shutdown))
			gpio_set_value(bluedroid_pm->gpio_shutdown, 1);
		if (gpio_is_valid(bluedroid_pm->gpio_reset))
			gpio_set_value(bluedroid_pm->gpio_reset, 1);
		if (ret)
			return ret;
		if (ret2)
			return ret2;
	}
	return 0;
}

static const struct rfkill_ops bluedroid_pm_rfkill_ops = {
	.set_block = bluedroid_pm_rfkill_set_power,
};

static const struct of_device_id bluedroid_match[] = {
	{ .compatible = "bcm,bt-bcm4354", .data = "bluedroid_pm" },
	{}
};
MODULE_DEVICE_TABLE(of, bluedroid_match);

static int bluedroid_pm_probe(struct platform_device *pdev)
{
	static struct bluedroid_pm_data *bluedroid_pm;
	struct rfkill *rfkill;
	const struct of_device_id *match;
	struct device_node *np;
	int ret;
	bool enable = false;  /* off */

	match = of_match_device(bluedroid_match, &pdev->dev);
	if (!match)
		return -EINVAL;

	bluedroid_pm = kzalloc(sizeof(*bluedroid_pm), GFP_KERNEL);
	if (!bluedroid_pm)
		return -ENOMEM;

	np = (&pdev->dev)->of_node;

	bluedroid_pm->dev = &pdev->dev;

	bluedroid_pm->vdd_3v3 = regulator_get(&pdev->dev, "avdd");
	if (IS_ERR(bluedroid_pm->vdd_3v3))
		dev_warn(bluedroid_pm->dev, "regulator avdd not available\n");

	bluedroid_pm->vdd_1v8 = regulator_get(&pdev->dev, "dvdd");
	if (IS_ERR(bluedroid_pm->vdd_1v8))
		dev_warn(bluedroid_pm->dev, "regulator dvdd not available\n");

	bluedroid_pm->gpio_reset = of_get_named_gpio(np, "bt_reset_on", 0);
	if (gpio_is_valid(bluedroid_pm->gpio_reset)) {
		if (gpio_request(bluedroid_pm->gpio_reset, "reset_gpio")) {
			dev_err(bluedroid_pm->dev,
				"Failed to get reset gpio\n");
			goto free_res;
		}
		gpio_direction_output(bluedroid_pm->gpio_reset, enable);
	} else {
		dev_dbg(bluedroid_pm->dev, "Reset gpio not registered.\n");
	}

	bluedroid_pm->gpio_shutdown = of_get_named_gpio(np, "bt_reg_on", 0);
	if (gpio_is_valid(bluedroid_pm->gpio_shutdown)) {
		if (gpio_request(bluedroid_pm->gpio_shutdown,
				"shutdown_gpio")) {
			dev_err(bluedroid_pm->dev,
				"Failed to get shutdown gpio\n");
			goto free_res;
		}
		gpio_direction_output(bluedroid_pm->gpio_shutdown, enable);
	} else {
		dev_dbg(bluedroid_pm->dev, "shutdown gpio not registered\n");
	}

	/*
	 * make sure at-least one of the GPIO or regulators avaiable to
	 * register with rfkill is defined
	 */
	if (gpio_is_valid(bluedroid_pm->gpio_reset) ||
			gpio_is_valid(bluedroid_pm->gpio_shutdown) ||
			!IS_ERR(bluedroid_pm->vdd_1v8) ||
			!IS_ERR(bluedroid_pm->vdd_3v3)) {
		rfkill = rfkill_alloc(match->data, &pdev->dev,
				RFKILL_TYPE_BLUETOOTH, &bluedroid_pm_rfkill_ops,
				bluedroid_pm);

		if (unlikely(!rfkill))
			goto free_res;

		rfkill_set_states(rfkill, !enable, false);

		ret = rfkill_register(rfkill);

		if (unlikely(ret)) {
			rfkill_destroy(rfkill);
			kfree(rfkill);
			goto free_res;
		}
		bluedroid_pm->rfkill = rfkill;
	}

	bluedroid_pm->ext_wake = of_get_named_gpio(np, "bt_ext_wake", 0);
	if (gpio_is_valid(bluedroid_pm->ext_wake)) {
		if (gpio_request(bluedroid_pm->ext_wake, "bt_ext_wake")) {
			dev_err(bluedroid_pm->dev,
				"Failed to get ext_wake gpio\n");
			goto free_res;
		}
		/* configure ext_wake as output mode*/
		gpio_direction_output(bluedroid_pm->ext_wake, 1);
	} else {
		dev_dbg(bluedroid_pm->dev, "gpio_ext_wake not registered\n");
	}

	platform_set_drvdata(pdev, bluedroid_pm);
	dev_dbg(bluedroid_pm->dev, "driver successfully registered");
	return 0;

free_res:
	bluedroid_pm_free_res(bluedroid_pm);
	return -ENODEV;
}

static void bluedroid_pm_free_res(struct bluedroid_pm_data *bluedroid_pm)
{
	if (!IS_ERR(bluedroid_pm->vdd_3v3))
		regulator_put(bluedroid_pm->vdd_3v3);
	if (!IS_ERR(bluedroid_pm->vdd_1v8))
		regulator_put(bluedroid_pm->vdd_1v8);
	if (gpio_is_valid(bluedroid_pm->gpio_shutdown))
		gpio_free(bluedroid_pm->gpio_shutdown);
	if (gpio_is_valid(bluedroid_pm->gpio_reset))
		gpio_free(bluedroid_pm->gpio_reset);
	if (gpio_is_valid(bluedroid_pm->ext_wake))
		gpio_free(bluedroid_pm->ext_wake);
	if (bluedroid_pm->rfkill) {
		rfkill_unregister(bluedroid_pm->rfkill);
		rfkill_destroy(bluedroid_pm->rfkill);
		kfree(bluedroid_pm->rfkill);
	}
	kfree(bluedroid_pm);
}

static int bluedroid_pm_remove(struct platform_device *pdev)
{
	struct bluedroid_pm_data *bluedroid_pm = platform_get_drvdata(pdev);

	bluedroid_pm_free_res(bluedroid_pm);
	return 0;
}

static struct platform_driver bluedroid_pm_driver = {
	.probe = bluedroid_pm_probe,
	.remove = bluedroid_pm_remove,
	.driver = {
		.name = "bluedroid_pm",
		.of_match_table = bluedroid_match,
	},
};

module_platform_driver(bluedroid_pm_driver);

MODULE_DESCRIPTION("bluedroid PM");
MODULE_AUTHOR("NVIDIA");
MODULE_LICENSE("GPL");
