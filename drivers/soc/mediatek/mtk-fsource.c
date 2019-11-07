// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2019 MediaTek Inc.

#include <linux/err.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>

static struct regulator *buck;

static const struct of_device_id fsource_of_match[] = {
	{ .compatible = "mtk-fsource" },
	{ }
};

MODULE_DEVICE_TABLE(of, fsource_of_match);

static int fsource_probe(struct platform_device *pdev)
{
	int ret = -EINVAL;

	pr_notice("[%s]\n", __func__);

	buck = regulator_get(&pdev->dev, "vfsource");
	if (IS_ERR(buck)) {
		pr_notice("%s: cannot get regulator \"vfsource-supply\"\n", __func__);
		return IS_ERR(buck);
	}

	ret = regulator_enable(buck);
	if (ret)
		pr_notice("%s: fail to enable %s power: %d\n", __func__, ret);

	return 0;
}

static int fsource_remove(struct platform_device *pdev)
{
	int ret = -EINVAL;

	ret = regulator_disable(buck);
	if (ret)
		pr_notice("%s: fail to disable vfsource power: %d\n", __func__, ret);

	return 0;
}

static void fsource_shutdown(struct platform_device *pdev)
{
	int ret = -EINVAL;

	ret = regulator_disable(buck);
	if (ret)
		pr_notice("%s: fail to disable vfsource power: %d\n", __func__, ret);
}

static struct platform_driver fsource_driver = {
	.driver		= {
		.name		= "mtk-fsource",
		.of_match_table	= of_match_ptr(fsource_of_match),
	},
	.probe		= fsource_probe,
	.remove		= fsource_remove,
	.shutdown	= fsource_shutdown,
};

static int __init fsource_init(void)
{
	int ret;

	ret = platform_driver_register(&fsource_driver);
	if (ret) {
		pr_err("[%s] platform driver register failed: %d\n", __func__, ret);
		return ret;
	}

	return 0;
}
module_init(fsource_init);

static void __exit fsource_exit(void)
{
    platform_driver_unregister(&fsource_driver);
}
module_exit(fsource_exit);

MODULE_AUTHOR("Hsin-Hsiung Wang, MediaTek");
MODULE_DESCRIPTION("MediaTek Fsource Driver");
MODULE_LICENSE("GPL v2");
