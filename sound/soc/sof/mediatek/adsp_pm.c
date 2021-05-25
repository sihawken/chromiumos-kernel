// SPDX-License-Identifier: GPL-2.0

/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/pm_runtime.h>

void adsp_pm_register_early(struct device *dev)
{
	pm_runtime_enable(dev);
}

void adsp_pm_unregister_last(struct device *dev)
{
	pm_runtime_disable(dev);
}

int adsp_power_enable(struct device *dev)
{
	return pm_runtime_get_sync(dev);
}

int adsp_power_disable(struct device *dev)
{
	return pm_runtime_put_sync(dev);
}

