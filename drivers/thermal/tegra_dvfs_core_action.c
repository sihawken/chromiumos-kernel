/*
 * Copyright (C) 2012-2013 NVIDIA Corporation.  All rights reserved.
 *
 * Aleksandr Frid <afrid@nvidia.com>
 * Paul Walmsley <pwalmsley@nvidia.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * To do:
 * - Does not handle more than one DFLL per system.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/thermal.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/err.h>

#include <soc/tegra/tegra-dvfs.h>

static struct thermal_cooling_device *core_vmin_cdev;

static int tegra_core_get_max_state(struct thermal_cooling_device *cdev,
				unsigned long *max_state)
{
	*max_state = tegra_dvfs_core_count_therm_states();
	return 0;
}

static int tegra_core_get_cur_state(struct thermal_cooling_device *cdev,
				unsigned long *cur_state)
{
	*cur_state = tegra_dvfs_core_get_thermal_index();
	return 0;
}

static int tegra_core_set_cur_state(struct thermal_cooling_device *cdev,
				unsigned long new_state)
{
	tegra_dvfs_core_update_thermal_index(new_state);
	return 0;
}

static struct thermal_cooling_device_ops tegra_core_cooling_ops = {
	.get_max_state = tegra_core_get_max_state,
	.get_cur_state = tegra_core_get_cur_state,
	.set_cur_state = tegra_core_set_cur_state,
};

static int tegra_core_cdev_probe(struct platform_device *pdev)
{
	struct thermal_cooling_device *tcd;
	struct device *dev = &pdev->dev;
	const char *cdev_type;
	int ret = 0;

	cdev_type = of_get_property(dev->of_node, "cdev-type", NULL);
	if (IS_ERR_OR_NULL(cdev_type)) {
		dev_err(dev,
			"Missing core dvfs cdev type\n");
		ret = -EINVAL;
		goto error;
	}


	if (IS_ERR_VALUE(tegra_dvfs_core_count_therm_states())) {
		ret = -EPROBE_DEFER;
		goto error;
	}

	tcd = thermal_of_cooling_device_register(dev->of_node,
						(char *)cdev_type,
						NULL,
						&tegra_core_cooling_ops);
	if (IS_ERR_OR_NULL(tcd)) {
		dev_err(dev,
			"Tegra CORE DVFS thermal reaction driver failed to register\n");
		ret = PTR_ERR(tcd);
		goto error;
	}

	core_vmin_cdev = tcd;

	dev_info(dev, "Tegra CORE DFVS cooling device registered\n");

error:
	return ret;
}

static int tegra_core_cdev_remove(struct platform_device *pdev)
{
	thermal_cooling_device_unregister(core_vmin_cdev);

	return 0;
}

static const struct of_device_id tegra_core_cdev_match[] = {
	{ .compatible = "nvidia,tegra124-core-floor-cdev-reaction", },
	{ .compatible = "nvidia,tegra132-core-floor-cdev-reaction", },
	{},
};

static struct platform_driver tegra_core_cdev_driver = {
	.driver = {
		.name   = "tegra_core_dvfs_reaction",
		.owner  = THIS_MODULE,
		.of_match_table = tegra_core_cdev_match,
	},
	.probe = tegra_core_cdev_probe,
	.remove = tegra_core_cdev_remove,
};

module_platform_driver(tegra_core_cdev_driver);

MODULE_DESCRIPTION("Tegra CORE DVFS thermal reaction driver");
MODULE_LICENSE("GPL");
MODULE_AUTHOR("Wei Ni <wni@nvidia.com>");
