/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef _APUSYS_POWER_DRIVER_H_
#define _APUSYS_POWER_DRIVER_H_

#include <linux/platform_device.h>

#include "apusys_power.h"
#include "apusys_power_user.h"
#include "apusys_power_internal.h"

struct apusys_dvfs_steps {
	enum DVFS_FREQ freq;
	enum DVFS_VOLTAGE voltage;
	enum DVFS_FREQ_POSTDIV post_divider;
	unsigned int dds;
	bool div2;
};

struct apusys_dvfs_opps {
	struct apusys_dvfs_steps (*opps)[APUSYS_BUCK_DOMAIN_NUM];
	enum DVFS_VOLTAGE user_path_volt[APUSYS_DVFS_USER_NUM][APUSYS_PATH_USER_NUM];
	enum DVFS_VOLTAGE next_buck_volt[APUSYS_BUCK_NUM];
	enum DVFS_VOLTAGE cur_buck_volt[APUSYS_BUCK_NUM];
	uint8_t next_opp_index[APUSYS_BUCK_DOMAIN_NUM];
	uint8_t cur_opp_index[APUSYS_BUCK_DOMAIN_NUM];
	uint8_t power_lock_max_opp[APUSYS_DVFS_USER_NUM];
	uint8_t power_lock_min_opp[APUSYS_DVFS_USER_NUM];
	uint8_t thermal_opp[APUSYS_DVFS_USER_NUM];
	uint8_t user_opp_index[APUSYS_DVFS_USER_NUM];
	uint8_t driver_opp_index[APUSYS_DVFS_USER_NUM];
	bool is_power_on[APUSYS_POWER_USER_NUM];
	uint32_t power_bit_mask;
	uint64_t id;
	enum DVFS_VOLTAGE vsram_volatge;
	int qos_apu_vcore;
	int driver_apu_vcore;
};

struct apu_chip_data {
	uint32_t s_code;
	uint32_t b_code;
	uint32_t r_code;
	uint32_t a_code;
};

extern struct apusys_dvfs_opps apusys_opps;
extern struct workqueue_struct *apusys_power_wq;
extern struct apusys_power_device *g_apu_pwr_dev;
extern uint32_t efuse[APUSYS_EFUSE_NUM];

uint8_t apusys_freq_to_opp(enum DVFS_VOLTAGE_DOMAIN buck_domain, uint32_t freq);

int register_devfreq_cooling(struct platform_device *pdev, enum DVFS_USER user);
void unregister_devfreq_cooling(struct platform_device *pdev, enum DVFS_USER user);
void start_monitor_devfreq_cooling(enum DVFS_USER user);
void stop_monitor_devfreq_cooling(enum DVFS_USER user);

#endif
