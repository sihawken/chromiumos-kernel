/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef _APUSYS_DVFS_TABLE_H_
#define _APUSYS_DVFS_TABLE_H_

#include "apusys_power_driver.h"
#include "apusys_power_user.h"
#include "apusys_power_internal.h"

extern enum DVFS_VOLTAGE_DOMAIN apusys_user_to_buck_domain[
					APUSYS_DVFS_USER_NUM];
extern enum DVFS_VOLTAGE vcore_opp_mapping[APUSYS_VCORE_OPP_NUM];
extern struct apusys_dvfs_steps
	dvfs_table_0[APUSYS_MAX_NUM_OPPS][APUSYS_BUCK_DOMAIN_NUM];
extern struct apusys_dvfs_steps
	dvfs_table_1[APUSYS_MAX_NUM_OPPS][APUSYS_BUCK_DOMAIN_NUM];
extern struct apusys_dvfs_steps
	dvfs_table_2[APUSYS_MAX_NUM_OPPS][APUSYS_BUCK_DOMAIN_NUM];

static inline enum DVFS_USER_TYPE check_user_type(enum DVFS_USER user)
{
	if (user == VPU0 || user == VPU1)
		return TYPE_VPU;
	else if (user == MDLA0 || user == MDLA1)
		return TYPE_MDLA;
	else
		return TYPE_UNKNOWN;
}

static inline int is_leading_user(enum DVFS_USER user)
{
	if (user == VPU0 || user == MDLA0)
		return 1;

	return 0;
}

#endif // _APUSYS_DVFS_TABLE_H_
