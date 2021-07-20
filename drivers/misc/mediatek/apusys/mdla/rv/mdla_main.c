// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/device.h>
#include <linux/err.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/delay.h>
#include <linux/slab.h>

#include "mdla_debug.h"
#include "apusys_power.h"
#include "apusys_core.h"

struct apu_dev_power_data *pwr_data;

static int mdla_suspend(struct platform_device *pdev, pm_message_t mesg)
{
	return 0;
}

static int mdla_resume(struct platform_device *pdev)
{
	return 0;
}

static int mdla_probe(struct platform_device *pdev)
{
	int ret = 0;
	struct device *dev = &pdev->dev;

	dev_info(dev, "mdla probe start\n");
	pwr_data = kzalloc(sizeof(struct apu_dev_power_data), GFP_KERNEL);
	if (!pwr_data)
		return -1;

	/* Only one platform_device */
	pwr_data->dev_type = MDLA0;
	pwr_data->dev_core = 0;
	platform_set_drvdata(pdev, pwr_data);

	ret = apu_power_device_register(MDLA0, pdev);
	if (!ret) {
		dev_info(dev, "(f:%s/l:%d) mdla register power device pass\n",
						__func__, __LINE__);
	} else {
		dev_info(dev, "(f:%s/l:%d) register mdla power fail\n",
						__func__, __LINE__);
		return -1;
	}
	dev_info(dev, "%s probe pass\n", __func__);
	return 0;
}

static int mdla_remove(struct platform_device *pdev)
{
	int ret = 0;
	struct device *dev = &pdev->dev;

	//ret = apu_device_power_off(MDLA0);
	dev_info(dev, "mdla remove start\n");
	if (!ret) {
		dev_info(dev, "%s power off mdla device success\n", __func__);
	} else {
		dev_info(dev, "%s power off mdla device %d fail\n", __func__);
		return -1;
	}
	kfree(platform_get_drvdata(pdev));
	dev_info(dev, "%s remove pass\n", __func__);
	return 0;
}

static const struct of_device_id mdla_of_ids[] = {
	{.compatible = "mediatek,rv",},
	{}
};

static struct platform_driver mdla_driver = {
	.probe   = mdla_probe,
	.remove  = mdla_remove,
	.suspend = mdla_suspend,
	.resume  = mdla_resume,
	.driver  = {
		.name = "mtk_mdla",
		.owner = THIS_MODULE,
		.of_match_table = mdla_of_ids,
	}
};

int mdla_init(struct apusys_core_info *info)
{
	int ret;

	ret = platform_driver_register(&mdla_driver);
	if (ret != 0) {
		pr_info("mdla, register platform driver fail\n");
		return ret;
	}
	mdla_debugfs_init();
	pr_info("mdla, register platform driver pass\n");
	return 0;
}

void mdla_exit(void)
{
	mdla_debugfs_exit();
	platform_driver_unregister(&mdla_driver);
}

MODULE_AUTHOR("SS5");
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("MDLA driver");
