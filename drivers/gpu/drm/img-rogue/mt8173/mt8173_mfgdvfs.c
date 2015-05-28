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
#include <linux/clk.h>
#include <linux/platform_device.h>
#include <linux/delay.h>
#include <linux/regulator/consumer.h>

#include <linux/io.h>


#include "mt8173_mfgsys.h"
#include "mt8173_mfgdvfs.h"

#include "rgxdevice.h"
#include "pvrsrv_error.h"
#include "allocmem.h"
#include "osfunc.h"
#include "pvrsrv.h"
#include "power.h"
#include "rgxhwperf.h"


#define TIMER_INTERVAL_NS 1e9


/* TODO : ADD DVFS in drivers\devfreq\mediatek for gpu vol and freq settting*/
static void mtk_gpu_dfs_mmpll(struct clk *mmpll, unsigned int freq_new)
{
	unsigned int err;
	/* mmpll setting is on mt_freghopping.c  */
	mtk_mfg_debug("mtk_gpu_dfs_mmpll set freq_new = %d\n", freq_new);

	err = clk_set_rate(mmpll, freq_new * 1000);
	if (err)
		pr_err("mmpll err %d\n", err);

	udelay(100);
	mtk_mfg_debug("mmpll get freq = %ld\n",  clk_get_rate(mmpll));
}

static void mtk_gpu_clock_switch(struct clk *mmpll,
				 unsigned int freq_old, unsigned int freq_new)
{
	if (freq_new == freq_old)
		return;

	mtk_gpu_dfs_mmpll(mmpll, freq_new);

	mtk_mfg_debug("_mtk_gpu_clock_switch, freq_new = %d\n", freq_new);
}

static void mtk_gpu_volt_switch(struct regulator *vgpu,
				unsigned int volt_old, unsigned int volt_new)
{
	int ret;

	if (volt_new == volt_old)
		return;
	ret = regulator_set_voltage(vgpu, volt_new,
				    GPU_VOLT_TO_EXTBUCK_MAXVAL(volt_new));
	if (ret != 0) {
		mtk_mfg_debug("mtk_gpu_volt_switch: fail to set 0x%X (%d -> %d)\n",
			      ret, volt_old, volt_new);
		return;
	}

	udelay(GPU_DVFS_VOLT_SETTLE_TIME(volt_old/1000, volt_new/1000));

	mtk_mfg_debug("mtk_gpu_volt_switch, volt_new = %d\n", volt_new);
}

/***********************************************************
* [note]
* 1. frequency ramp up need to wait voltage settle
* 2. frequency ramp down do not need to wait voltage settle
************************************************************/
static void mtk_mfg_fv_set_by_level(struct mtk_mfg_base *mfg_base, int level)
{
	unsigned int curr_freq, curr_volt;
	unsigned int target_freq, target_volt;

	curr_freq = clk_get_rate(mfg_base->mmpll)/1000;
	curr_volt = regulator_get_voltage(mfg_base->vgpu);

	target_freq = mfg_base->fv_table[level].freq;
	target_volt = mfg_base->fv_table[level].volt;

	pr_info("Setting dvfs level %d, freq %d kHz, volt %d uV\n",
		level, target_freq, target_volt);

	mutex_lock(&mfg_base->set_freq_lock);

	if (target_freq > curr_freq) {
		mtk_gpu_volt_switch(mfg_base->vgpu, curr_volt, target_volt);
		mtk_gpu_clock_switch(mfg_base->mmpll, curr_freq, target_freq);
	} else {
		mtk_gpu_clock_switch(mfg_base->mmpll, curr_freq, target_freq);
		mtk_gpu_volt_switch(mfg_base->vgpu, curr_volt, target_volt);
	}

	mfg_base->current_level = level;

	mutex_unlock(&mfg_base->set_freq_lock);

	if (1) {
		curr_freq = clk_get_rate(mfg_base->mmpll)/1000;
		curr_volt = regulator_get_voltage(mfg_base->vgpu);

		pr_info("[MFG] mtk_gpufreq_set : freq = %d, volt = %d\n",
			curr_freq, curr_volt);
	}
}

static void mtk_mfg_fv_set_initial(struct mtk_mfg_base *mfg_base,
				   unsigned int freq, unsigned int volt)
{
	unsigned int curr_freq, curr_volt;
	unsigned long freq_in_hz;

	freq_in_hz = clk_get_rate(mfg_base->mmpll);
	curr_freq = freq_in_hz / 1000;
	curr_volt = regulator_get_voltage(mfg_base->vgpu);

	mutex_lock(&mfg_base->set_freq_lock);

	mtk_gpu_volt_switch(mfg_base->vgpu, curr_volt, volt);
	mtk_gpu_clock_switch(mfg_base->mmpll, curr_freq, freq);

	mutex_unlock(&mfg_base->set_freq_lock);

	if (1) {
		freq_in_hz = clk_get_rate(mfg_base->mmpll);
		curr_freq = freq_in_hz / 1000;
		curr_volt = regulator_get_voltage(mfg_base->vgpu);
		pr_info("[MFG] Set GPU Initial Freq. : freq = %d, volt = %d\n",
			curr_freq, curr_volt);
	}
}

static PVRSRV_DEVICE_NODE *mtk_mfg_get_rgx_device_node(void)
{
	int i;
	PVRSRV_DATA *psPVRSRVData = PVRSRVGetPVRSRVData();
	PVRSRV_DEVICE_NODE *node;

	for (i = 0; i < psPVRSRVData->ui32RegisteredDevices; i++) {
		node = psPVRSRVData->apsRegisteredDevNodes[i];
		if (node && node->psDevConfig &&
		    node->psDevConfig->eDeviceType == PVRSRV_DEVICE_TYPE_RGX) {
			return node;
		}
	}
	return NULL;
}

static void mtk_mfg_get_gpu_utilisation(unsigned long *utilisation,
					unsigned long *block,
					unsigned long *idle)
{
	PVRSRV_DEVICE_NODE *psDevNode;
	PVRSRV_RGXDEV_INFO *psDevInfo;
	PVRSRV_ERROR eError = PVRSRV_OK;

	static IMG_HANDLE ghDebugFS;

	psDevNode = mtk_mfg_get_rgx_device_node();
	if (!psDevNode)
		return;

	psDevInfo = psDevNode->pvDevice;

	if (psDevInfo && psDevInfo->pfnRegisterGpuUtilStats &&
	    (ghDebugFS == NULL))
		eError = psDevInfo->pfnRegisterGpuUtilStats(&ghDebugFS);

	if (psDevInfo && psDevInfo->pfnGetGpuUtilStats &&
	    (ghDebugFS != NULL)) {
		RGXFWIF_GPU_UTIL_STATS sGpuUtilStats = {0};

		eError = psDevInfo->pfnGetGpuUtilStats(psDevInfo->psDeviceNode,
						       ghDebugFS,
						       &sGpuUtilStats);
		if ((eError == PVRSRV_OK) &&
		    ((u32)sGpuUtilStats.ui64GpuStatCumulative)) {
			*utilisation = sGpuUtilStats.ui64GpuStatActiveHigh;
			*block = sGpuUtilStats.ui64GpuStatBlocked;
			*idle = sGpuUtilStats.ui64GpuStatIdle;
			mtk_mfg_debug("utilisation = %lu\n",
				      sGpuUtilStats.ui64GpuStatActiveHigh);
		}
	}
}

static bool mtk_mfg_apply_dvfs_policy(u32 max_level, u32 loading, int *level)
{
	int new_level = *level;

	mtk_mfg_debug("mtk_mfg_apply_dvfs_policy %d %d\n", loading, new_level);

	if (loading >= 70) {
		new_level++;
		if (loading >= 85)
			new_level++;
		if (loading >= 99 || (new_level > max_level))
			new_level = max_level;
	} else {
		if (loading <= 50)
			new_level--;
		if (loading <= 30)
			new_level--;
		if (loading <= 1 || (new_level < 0))
			new_level = 0;
	}

	if (new_level != *level) {
		*level = new_level;
		return true;
	}

	return false;
}

#define WORK_TO_MFGBASE(x) container_of(x, struct mtk_mfg_base, work)
static void mtk_mfg_dvfs_event_proc(struct work_struct *w)
{
	struct mtk_mfg_base *mfg_base = WORK_TO_MFGBASE(w);
	int level = mfg_base->current_level;
	int max_level = mfg_base->max_level;
	unsigned long utilisation;
	unsigned long block;
	unsigned long idle;

	mtk_mfg_get_gpu_utilisation(&utilisation, &block, &idle);

	if (!mtk_mfg_apply_dvfs_policy(max_level,
				       (u32)utilisation / 100, &level))
		return;

	mtk_mfg_fv_set_by_level(mfg_base, level);
}

bool mtk_mfg_dvfs_is_enabled(struct mtk_mfg_base *mfg_base)
{
	return mfg_base->dvfs_enable;
}

void mtk_mfg_dvfs_enable(struct mtk_mfg_base *mfg_base)
{
	mfg_base->dvfs_enable = true;
}

void mtk_mfg_dvfs_disable(struct mtk_mfg_base *mfg_base)
{
	mfg_base->dvfs_enable = false;
	cancel_work_sync(&mfg_base->work);
}

static bool mtk_mfg_dvfs_event(struct mtk_mfg_base *mfg_base)
{
	if (mfg_base->dvfs_enable)
		schedule_work(&mfg_base->work);

	return true;
}

#define TIMER_TO_MFGBASE(x) container_of(x, struct mtk_mfg_base, timer)
static enum hrtimer_restart mtk_mfg_dvfs_callback(struct hrtimer *timer)
{
	unsigned long flags;
	struct mtk_mfg_base *mfg_base = TIMER_TO_MFGBASE(timer);
	ktime_t ktime = ktime_set(0, TIMER_INTERVAL_NS);

	mtk_mfg_debug("mtk_mfg_dvfs_callback %d\n",
		      mfg_base->dvfs_enable);

	spin_lock_irqsave(&mfg_base->dvfs_lock, flags);
	mtk_mfg_dvfs_event(mfg_base);
	hrtimer_start(timer, ktime, HRTIMER_MODE_REL);
	spin_unlock_irqrestore(&mfg_base->dvfs_lock, flags);

	return HRTIMER_NORESTART;
}

int mtk_mfg_dvfs_init(struct mtk_mfg_base *mfg_base)
{
	ktime_t ktime = ktime_set(0, TIMER_INTERVAL_NS);

	INIT_WORK(&mfg_base->work, mtk_mfg_dvfs_event_proc);
	mfg_base->dvfs_enable = true;

	spin_lock_init(&mfg_base->dvfs_lock);
	hrtimer_init(&mfg_base->timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	mfg_base->timer.function = mtk_mfg_dvfs_callback;
	hrtimer_start(&mfg_base->timer, ktime, HRTIMER_MODE_REL);

	return 0;
}

void mtk_mfg_dvfs_deinit(struct mtk_mfg_base *mfg_base)
{
	unsigned long flags;

	spin_lock_irqsave(&mfg_base->dvfs_lock, flags);
	hrtimer_cancel(&mfg_base->timer);
	spin_unlock_irqrestore(&mfg_base->dvfs_lock, flags);

	cancel_work_sync(&mfg_base->work);
}

#ifdef CONFIG_MT8173_MFG_DEBUG_SYS

static struct mtk_mfg_base *debug_sys_mfg_base;

static ssize_t show_available_frequencies(struct device *dev,
					  struct device_attribute *attr,
					  char *buf)
{
	ssize_t ret = 0;
	u32 i;

	for (i = 0; i < debug_sys_mfg_base->fv_table_length; i++)
		ret += scnprintf(buf + ret, PAGE_SIZE - ret, "%d\n",
				 debug_sys_mfg_base->fv_table[i].freq);

	return ret;
}

static ssize_t show_clock(struct device *dev,
			  struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%lu\n",
			 clk_get_rate(debug_sys_mfg_base->mmpll));
}

static ssize_t set_clock(struct device *dev, struct device_attribute *attr,
			 const char *buf, size_t count)
{
	unsigned long freq;
	int level;
	ssize_t ret;

	ret = kstrtoul(buf, 10, &freq);
	if (ret)
		return ret;

	for (level = debug_sys_mfg_base->max_level; level > 0; level--) {
		if (debug_sys_mfg_base->fv_table[level].freq <= freq)
			break;
	}

	mtk_mfg_fv_set_by_level(debug_sys_mfg_base, level);

	return count;
}

static ssize_t show_dvfs_enable(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%u\n",
			 mtk_mfg_dvfs_is_enabled(debug_sys_mfg_base));
}

static ssize_t set_dvfs_enable(struct device *dev,
			       struct device_attribute *attr, const char *buf,
			       size_t count)
{
	unsigned long enable;
	ssize_t ret;

	ret = kstrtoul(buf, 0, &enable);
	if (ret)
		return ret;

	if (enable == 1)
		debug_sys_mfg_base->dvfs_enable = true;
	else if (enable == 0)
		debug_sys_mfg_base->dvfs_enable = false;
	else
		return -EINVAL;

	return count;
}


DEVICE_ATTR(available_frequencies, S_IRUGO, show_available_frequencies, NULL);
DEVICE_ATTR(clock, S_IRUGO | S_IWUSR, show_clock, set_clock);
DEVICE_ATTR(dvfs_enable, S_IRUGO | S_IWUSR, show_dvfs_enable, set_dvfs_enable);

static struct attribute *mfgsys_sysfs_entries[] = {
	&dev_attr_available_frequencies.attr,
	&dev_attr_clock.attr,
	&dev_attr_dvfs_enable.attr,
	NULL,
};

static const struct attribute_group mgfsys_attr_group = {
	.attrs	= mfgsys_sysfs_entries,
};

static int mtk_mfg_create_sysfs(struct mtk_mfg_base *mfg_base)
{
	int ret;
	struct device *dev = &mfg_base->pdev->dev;

	ret = sysfs_create_group(&dev->kobj, &mgfsys_attr_group);
	if (ret)
		dev_err(dev, "create sysfs group error, %d\n", ret);

	/* backup mfg_base */
	debug_sys_mfg_base = mfg_base;
	return ret;
}

void mtk_mfg_remove_sysfs(struct mtk_mfg_base *mfg_base)
{
	struct device *dev = &mfg_base->pdev->dev;

	sysfs_remove_group(&dev->kobj, &mgfsys_attr_group);
}
#else
static int mtk_mfg_create_sysfs(struct mtk_mfg_base *mfg_base)
{
	return 0;
}

static void mtk_mfg_remove_sysfs(struct mtk_mfg_base *mfg_base)
{

}
#endif


void mtk_mfg_gpu_dvfs_init(struct mtk_mfg_base *mfg_base)
{
	int index = GPU_DVFS_INIT_LVL;
	unsigned int curr_freq, curr_volt;

	if (mfg_base->mfgsys_control & MFGSYS_NO_RESOURCE)
		return;

	mutex_init(&mfg_base->set_freq_lock);

	if (mfg_base->fv_table)	{
		curr_freq = mfg_base->fv_table[index].freq;
		curr_volt = mfg_base->fv_table[index].volt;
		mfg_base->current_level = index;
		mfg_base->max_level =  mfg_base->fv_table_length - 1;
	} else {
		curr_freq = GPU_DVFS_FREQ3;
		curr_volt = GPU_DVFS_VOLT2 * 1000;
		mfg_base->current_level = -1;
	}

	mtk_mfg_fv_set_initial(mfg_base, curr_freq, curr_volt);

	pr_info("[MFG] mtk_mfg_gpu_dvfs_init  %d, level = %d\n",
		mfg_base->mfgsys_control, mfg_base->current_level);

	if ((mfg_base->mfgsys_control & MFGSYS_TRY_DVFS) &&
	    (mfg_base->current_level != -1)) {
		mtk_mfg_dvfs_init(mfg_base);
	}

	if (mtk_mfg_create_sysfs(mfg_base))
		return;
}

void mtk_mfg_gpu_dvfs_deinit(struct mtk_mfg_base *mfg_base)
{
	mtk_mfg_remove_sysfs(mfg_base);

	if (mfg_base->mfgsys_control & MFGSYS_TRY_DVFS)
		mtk_mfg_dvfs_deinit(mfg_base);
}
