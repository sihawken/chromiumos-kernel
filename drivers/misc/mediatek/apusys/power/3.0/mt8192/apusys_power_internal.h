/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef _APUSYS_POWER_INTERNAL_H_
#define _APUSYS_POWER_INTERNAL_H_

#include <linux/spinlock.h>
#include "apusys_power_user.h"

// for next-generation
#define APUSYS_PLL_INSIDE		(0)

#define APUSYS_ENABLE_POWER_LOG		(1)

// DVFS info
#define APUSYS_MAX_NUM_OPPS             (6)
#define APUSYS_VCORE_OPP_NUM		(4)
#define APUSYS_PATH_USER_NUM        (2) // num of DVFS_XXX_PATH
#define APUSYS_ACC_NUM			(8)

// for power table (devfreq-cooling solution)
#define APUSYS_DEVFREQ_COOLING          (1)
#define VPU_DEV_ENABLE_COOLING		(1)
#define MDLA_DEV_ENABLE_COOLING		(1)
#define DEVFREQ_POOLING_INTERVAL        (0) // ms, 0 means event trigger

enum SEGMENT_INFO {
	SEGMENT_0 = 0,	// 5G_A++
	SEGMENT_1 = 1,	// 5G_A
	SEGMENT_2 = 2,	// 5G_A+(defalut)
};

// for callback func of iommu driver usage
enum subsys_id {
	SYS_VPU = 25,
};

enum DVFS_VOLTAGE_DOMAIN {
	V_VPU0 = 0,
	V_VPU1 = 1,
	V_MDLA0 = 2,
	V_MDLA1 = 3,
	V_APU_CONN = 4,
	V_TOP_IOMMU = 5,
	APUSYS_BUCK_DOMAIN_NUM,
};

enum DVFS_BUCK {
	SRAM_BUCK = -1,	// sepcial case for VSRAM constraint
	VPU_BUCK = 0,
	MDLA_BUCK = 1,
	APUSYS_BUCK_NUM,
};

#endif // _APUSYS_POWER_INTERNAL_H_
