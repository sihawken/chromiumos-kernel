/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef _APUSYS_POWER_API_H_
#define _APUSYS_POWER_API_H_

#include "apusys_power.h"
#include "apusys_power_user.h"
#include "apusys_power_internal.h"
#include "apusys_power_debug.h"

#define SUPPORT_CCF_FMETER	(1)

#if SUPPORT_CCF_FMETER
extern unsigned int mt_get_ckgen_freq(unsigned int ID);
#else
static inline unsigned int mt_get_ckgen_freq(unsigned int ID) { return 0; }
#endif

/*
 * the following are clock related APIs
 */
// prepare/unprepare PLLs & Clocks
int prepare_apu_clock(struct device *dev);
void unprepare_apu_clock(void);

// enable/disable apu_vcore pre-clocks
int enable_apu_vcore_clksrc(void);
void disable_apu_vcore_clksrc(void);

// enable/disable apu_conn pre-clocks
int enable_apu_conn_clksrc(void);
void disable_apu_conn_clksrc(void);

// enable/disable apu engine pre-clocks (uP fallback to here)
int enable_apu_device_clksrc(enum DVFS_USER user);
void disable_apu_device_clksrc(enum DVFS_USER user);

// adjust apu top & apu_vcore freq, include engine part (uP fallback to here)
int set_apu_clock_freq(enum DVFS_FREQ freq, enum DVFS_VOLTAGE_DOMAIN domain);

// debug usage
unsigned int get_single_device_freq(enum DVFS_USER user);
void dump_frequency(struct apu_power_info *info, int print_log);


/*
 * the following are regulator related APIs
 */
// prepare/unprepare regulator resource by framework or PCU
int prepare_regulator(enum DVFS_BUCK buck, struct device *dev);
int unprepare_regulator(enum DVFS_BUCK buck, struct device *dev);

// enable/disable regulator, it can be bypassed in auto buck ctl solution
int enable_regulator(enum DVFS_BUCK buck, struct device *dev);
int disable_regulator(enum DVFS_BUCK buck, struct device *dev);

// adjust voltage of regulator by framework or PCU
int config_buck_volt(struct apusys_power_device *apusys_power,
		enum DVFS_BUCK buck, enum DVFS_VOLTAGE voltage_mV);

// switch pmic buck mode (force PWM, auto)
//int config_regulator_mode(struct apusys_power_device *apusys_power,
		//enum DVFS_BUCK buck, int is_normal);

// debug usage
void dump_voltage(struct apusys_power_device *apusys_power,
		struct apu_power_info *info, int print_log);

#endif // _APUSYS_POWER_API_H_
