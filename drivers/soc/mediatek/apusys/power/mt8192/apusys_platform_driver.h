/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef _APUSYS_PLATFORM_DRIVER_H_
#define _APUSYS_PLATFORM_DRIVER_H_

#include <linux/platform_device.h>

#include "apusys_power_user.h"
#include "apusys_power_debug.h"
#include "apu_power_table.h"

int _init_platform_resource(struct platform_device *pdev);
void _uninit_platform_resource(struct platform_device *pdev);

void update_fixed_opp_by_reg(struct apusys_power_device *apusys_power,
			uint32_t opp_limit_stat);
void check_curr_opp_by_reg(struct apusys_power_device *apusys_power,
			enum DVFS_USER specify_usr);
void update_thermal_opp_by_reg(enum DVFS_USER user, int therm_opp);

//void _apu_device_set_opp(struct apusys_power_device *apusys_power, enum DVFS_USER user, uint8_t opp);
//int _apu_device_power_off(struct apusys_power_device *apusys_power, enum DVFS_USER user);
//int _apu_device_power_on(struct apusys_power_device *apusys_power, enum DVFS_USER user);
int32_t _apusys_thermal_en_throttle(enum DVFS_USER user,
					enum APU_OPP_INDEX opp);
int32_t _apusys_thermal_dis_throttle(enum DVFS_USER user);
bool _check_power_status(enum DVFS_USER user);
void _trigger_apusys_power_task(struct task_struct *power_task_handle);
#endif
