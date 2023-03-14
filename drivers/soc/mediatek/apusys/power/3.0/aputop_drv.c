// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/device.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of_platform.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#if IS_ENABLED(CONFIG_PM_SLEEP)
#include <linux/pm_wakeup.h>
#endif
#include <linux/uaccess.h>

#include "apu_top.h"
#include "apu-pwr.h"
#include <apu_top_entry.h>

const struct apupwr_plat_data *pwr_data;

struct platform_device *this_pdev;
static int aputop_func_sel;
static DEFINE_MUTEX(aputop_func_mtx);

static int check_pwr_data(void)
{
	if (!pwr_data) {
		pr_info("%s error : has no platform data\n", __func__);
		return -ENODEV;
	}

	return 0;
}

static int apu_top_probe(struct platform_device *pdev)
{
	dev_info(&pdev->dev, "%s +\n", __func__);
	pwr_data = of_device_get_match_data(&pdev->dev);

	if (check_pwr_data())
		return -ENODEV;

	dev_info(&pdev->dev, "%s %s\n", __func__, pwr_data->plat_name);

	this_pdev = pdev;
	g_apupw_drv_ver = 3;

	return pwr_data->plat_aputop_pb(pdev);
}

static int apu_top_remove(struct platform_device *pdev)
{
	if (check_pwr_data())
		return -ENODEV;

	dev_info(&pdev->dev, "%s %s\n", __func__, pwr_data->plat_name);
	pwr_data->plat_aputop_rm(pdev);

	return 0;
}

#ifndef MT8188_PLAT_DATA
const struct apupwr_plat_data mt8188_plat_data;
#endif

static const struct of_device_id of_match_apu_top[] = {
	{ .compatible = "mt8188,apu_top_3", .data = &mt8188_plat_data},
	{ /* end of list */},
};

static struct platform_driver apu_top_drv = {
	.probe = apu_top_probe,
	.remove = apu_top_remove,
	.driver = {
		.name = "apu_top_3",
		.of_match_table = of_match_apu_top,
	},
};

static int set_aputop_func_param(const char *buf,
		const struct kernel_param *kp)
{
	struct aputop_func_param aputop;
	int ret = 0, arg_cnt = 0;

	mutex_lock(&aputop_func_mtx);

	if (check_pwr_data())
		return -ENODEV;

	memset(&aputop, 0, sizeof(struct aputop_func_param));

	arg_cnt = sscanf(buf, "%d %d %d %d %d",
				&aputop.func_id,
				&aputop.param1, &aputop.param2,
				&aputop.param3, &aputop.param4);

	if (arg_cnt > 5) {
		pr_notice("%s invalid input: %s, arg_cnt(%d)\n",
				__func__, buf, arg_cnt);
		return -EINVAL;
	}

	pr_info(
		"%s (func_id, param1, param2, param3, param4): (%d,%d,%d,%d,%d)\n",
		__func__, aputop.func_id,
		aputop.param1, aputop.param2,
		aputop.param3, aputop.param4);

	ret = pwr_data->plat_aputop_func(this_pdev, aputop.func_id, &aputop);

	mutex_unlock(&aputop_func_mtx);
	return ret;
}

static int get_aputop_func_param(char *buf, const struct kernel_param *kp)
{
	if (check_pwr_data())
		return -ENODEV;

	return snprintf(buf, 64, "aputop_func_sel:%d\n", aputop_func_sel);
}

static struct kernel_param_ops aputop_func_ops = {
	.set = set_aputop_func_param,
	.get = get_aputop_func_param,
};

__MODULE_PARM_TYPE(aputop_func_sel, "int");
module_param_cb(aputop_func_sel, &aputop_func_ops, &aputop_func_sel, 0644);
MODULE_PARM_DESC(aputop_func_sel, "trigger apu top func by parameter");

#if IS_ENABLED(CONFIG_DEBUG_FS)
static int aputop_dbg_open(struct inode *inode, struct file *file)
{
	pr_info("%s ++\n", __func__);
	if (pwr_data->plat_aputop_dbg_open)
		return pwr_data->plat_aputop_dbg_open(inode, file);
	else
		return 0;
}

static ssize_t aputop_dbg_write(struct file *flip, const char __user *buffer,
		size_t count, loff_t *f_pos)
{
	pr_info("%s ++\n", __func__);
	if (pwr_data->plat_aputop_dbg_write)
		return pwr_data->plat_aputop_dbg_write(
				flip, buffer, count, f_pos);
	else
		return 0;
}

static const struct file_operations aputop_dbg_fops = {
	.open = aputop_dbg_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
	.write = aputop_dbg_write,
};

/* john: caller is mdw, move to apu_top_3 itself */
// int aputop_dbg_init(struct apusys_core_info *info)
// {
// 	/* creating power file */
// 	aputop_dbg.file = debugfs_create_file("power", (0644),
// 			info->dbg_root, NULL, &aputop_dbg_fops);
// 	if (IS_ERR_OR_NULL(aputop_dbg.file)) {
// 		pr_info("failed to create \"power\" debug file.\n");
// 		return -1;
// 	}

// 	return 0;
// }

// void aputop_dbg_exit(void)
// {
// 	debugfs_remove(aputop_dbg.file);
// }

/* john modify for upstream */
struct dentry *apu_power_debugfs;

void apu_power_debugfs_init(struct apu_power *apupwr)
{
	int ret;

	apu_power_debugfs = debugfs_create_dir("apu_power",
					       apupwr->dbg_root);
	ret = IS_ERR_OR_NULL(apu_power_debugfs);
	if (ret) {
		dev_err(apupwr->dev, "failed to create debug dir.\n");
		apu_power_debugfs = NULL;
	}

	debugfs_create_file("power", (0644),
			    apu_power_debugfs, apupwr, &aputop_dbg_fops);
}

void apu_power_debugfs_exit(void)
{
	debugfs_remove_recursive(apu_power_debugfs);
}
#endif

int apu_top_3_init(void)
{
	int ret = 0;

	pr_info("%s register platform driver...\n", __func__);
	ret = platform_driver_register(&apu_top_drv);
	if (ret) {
		pr_info("failed to register aputop platform driver\n");
		return -1;
	}

	return ret;
}

void apu_top_3_exit(void)
{
	platform_driver_unregister(&apu_top_drv);
}
