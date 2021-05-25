/* SPDX-License-Identifier: GPL-2.0 */

/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef ADSP_PM_H
#define ADSP_PM_H

void adsp_pm_register_early(struct device *dev);
void adsp_pm_unregister_last(struct device *dev);
int adsp_power_enable(struct device *dev);
int adsp_power_disable(struct device *dev);
#endif /* ADSP_PM_H */
