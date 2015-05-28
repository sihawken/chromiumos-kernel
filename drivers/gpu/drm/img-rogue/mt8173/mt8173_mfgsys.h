/*
* Copyright (c) 2014 MediaTek Inc.
* Author: Chiawen Lee <chiawen.lee@mediatek.com>
*
* This program is free software; you can redistribute it and/or modify
* it under the terms of the GNU General Public License version 2 as
* published by the Free Software Foundation.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*/
#include "servicesext.h"
#include "rgxdevice.h"

#ifndef MT8173_MFGSYS_H
#define MT8173_MFGSYS_H

#include <linux/atomic.h>
#include <linux/hrtimer.h>
#include <linux/ktime.h>
#include <linux/spinlock.h>
#include <linux/workqueue.h>
#ifdef CONFIG_PM_DEVFREQ
#include <linux/devfreq.h>
#endif

#define MTK_PM_SUPPORT   1
#define MTK_GPU_DVFS_SUPPORT 1

#define ENABLE_MTK_MFG_DEBUG 0

#if ENABLE_MTK_MFG_DEBUG
#define mtk_mfg_debug(fmt, args...) pr_info("[MFG]" fmt, ##args)
#else
#define mtk_mfg_debug(fmt, args...)
#endif

#define MFGSYS_NO_RESOURCE  (1 << 0)
#define MFGSYS_TRY_DVFS     (1 << 1)

/*
 * freq : khz, volt : uV
 */
struct mfgsys_fv_table {
	u32 freq;
	u32 volt;
};

struct mtk_mfg_base {
	struct platform_device *pdev;

	struct clk **top_clk;
	void __iomem *reg_base;

	/* for gpu device freq/volt update */
	int mfgsys_control;
	struct regulator *vgpu;
	struct clk *mmpll;
	struct mfgsys_fv_table *fv_table;
	unsigned int fv_table_length;
	struct mutex set_freq_lock;

	/* for dvfs */
	bool dvfs_enable;
	int current_level;
	int max_level;
	struct work_struct work;
	struct hrtimer timer;
	spinlock_t dvfs_lock;

	unsigned long utilisation;
#ifdef CONFIG_PM_DEVFREQ
	struct devfreq_dev_profile devfreq_profile;
	struct devfreq *devfreq;
	unsigned long freq;
	void (*reset_dvfs_utilisation)(struct mtk_mfg_base *);
	void (*get_dvfs_utilisation)(struct mtk_mfg_base *mfg_base,
				     unsigned long *total_time,
				     unsigned long *busy_time);
#ifdef CONFIG_DEVFREQ_THERMAL
	struct devfreq_cooling_device *devfreq_cooling;
#endif
#endif

};

/* extern to be used in mtk_module.c  */
extern int MTKMFGSystemInit(struct platform_device *pdev);
extern void MTKMFGSystemDeInit(struct platform_device *pdev);

extern void MTKSysSetInitialPowerState(void);
extern void MTKSysRestoreInitialPowerState(void);

/* below register interface in RGX sysconfig.c */
extern PVRSRV_ERROR MTKSysDevPrePowerState(PVRSRV_DEV_POWER_STATE eNew,
					   PVRSRV_DEV_POWER_STATE eCurrent,
					   IMG_BOOL bForced);
extern PVRSRV_ERROR MTKSysDevPostPowerState(PVRSRV_DEV_POWER_STATE eNew,
					    PVRSRV_DEV_POWER_STATE eCurrent,
					    IMG_BOOL bForced);
extern PVRSRV_ERROR MTKSystemPrePowerState(PVRSRV_SYS_POWER_STATE eNew);
extern PVRSRV_ERROR MTKSystemPostPowerState(PVRSRV_SYS_POWER_STATE eNew);

#endif /* MT8173_MFGSYS_H*/
