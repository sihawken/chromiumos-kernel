// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/err.h>
#include <linux/spinlock.h>
#include <linux/platform_device.h>
#include <linux/devfreq.h>
#include <linux/devfreq_cooling.h>

#include "apusys_log.h"
#include "apusys_power.h"
#include "apusys_platform_driver.h"
#include "apusys_power_driver.h"
#include "apusys_power_internal.h"
#include "apusys_power_table.h"
#include "apusys_dvfs_table.h"

#define LOCAL_DBG                       (0)

#if APUSYS_DEVFREQ_COOLING

struct apu_pwr_devfreq_st {
	struct devfreq *apu_devfreq;
	struct devfreq_dev_profile profile;
	struct devfreq_cooling_power cooling_power_ops;
	struct thermal_cooling_device *apu_devfreq_cooling;
	spinlock_t pwr_tbl_lock;
	int ref_cnt;
};

/*
 * only TYPE_VPU cores and TYPE_MDLA need to be cooling
 * we treat VPU0 & MDLA0 as leading_user to represent TYPE_VPU and TYPE_MDLA
 * note: mdla only have 1 pdev no matter how many cores
 */
static struct apu_pwr_devfreq_st apu_pwr_devfreq_arr[DVFS_USER_TYPE_NUM];

int devfreq_set_target(struct device *dev, unsigned long *freq, u32 flags)
{
	struct dev_pm_opp *opp;
	uint8_t normalize_opp = 0;
	unsigned long normalize_freq = 0;
	unsigned long ori_freq;
	int dvfs_user;
	enum DVFS_USER_TYPE user_type;
	struct apu_dev_power_data *dev_pdata;
	struct apu_pwr_devfreq_st *apu_pwr_devfreq_ptr;

	dev_pdata = (struct apu_dev_power_data *)dev_get_drvdata(dev);

	dvfs_user = dev_pdata->dev_type;
	user_type = check_user_type(dvfs_user);
	if (user_type == TYPE_UNKNOWN || !is_leading_user(dvfs_user))
		return -1;

	apu_pwr_devfreq_ptr = &apu_pwr_devfreq_arr[user_type];

	if (!freq) {
		LOG_ERR("%s freq ptr is NULL\n", __func__);
		return -1;
	}

	/* The freq is an upper bound. opp should be lower */
	flags |= DEVFREQ_FLAG_LEAST_UPPER_BOUND;
	ori_freq = *freq;

	/*
	 * due to pm opp is not allow duplicated freq,
	 * so it is different with our freq table : pm_opp : 9 vs ours : 10
	 * we need to handle opp remap task as well.
	 * devfreq_recommended_opp will help to limit opp range (limit by therm)
	 */
	opp = devfreq_recommended_opp(dev, freq, flags);
	*freq = dev_pm_opp_get_freq(opp);
	normalize_freq = *freq / 1000;
	normalize_opp = apusys_freq_to_opp(
				apusys_user_to_buck_domain[dvfs_user],
				normalize_freq);
	dev_pm_opp_put(opp);

#if LOCAL_DBG
	pr_info("%s target:%lu limit:%lu (opp:%u)\n",
					__func__,
					ori_freq / 1000000,
					normalize_freq / 1000,
					normalize_opp);
#endif

	if (*freq == apu_pwr_devfreq_ptr->apu_devfreq->previous_freq) {
#if LOCAL_DBG
		pr_info("%s the same freq : %lu\n",
			__func__, normalize_freq / 1000);
#endif
		return 0;
	}

	apusys_opps.thermal_opp[dvfs_user] = normalize_opp;

	if (normalize_opp == 0)
		_apusys_thermal_dis_throttle(dvfs_user);
	else
		_apusys_thermal_en_throttle(dvfs_user, normalize_opp);

	return 0;
}

int devfreq_get_status(struct device *dev, struct devfreq_dev_status *stat)
{
	int dvfs_user;
	enum DVFS_USER_TYPE user_type;
	struct apu_dev_power_data *dev_pdata;
	struct apu_pwr_devfreq_st *apu_pwr_devfreq_ptr;

	dev_pdata = (struct apu_dev_power_data *)dev_get_drvdata(dev);

	dvfs_user = dev_pdata->dev_type;
	user_type = check_user_type(dvfs_user);
	if (user_type == TYPE_UNKNOWN || !is_leading_user(dvfs_user))
		return -1;

	apu_pwr_devfreq_ptr = &apu_pwr_devfreq_arr[user_type];

	if (!stat)
		return -1;

	// total_time assign to 0 could force simple_ondemand return max freq
	stat->total_time = 0;
	stat->busy_time = 0;
	stat->current_frequency =
		apu_pwr_devfreq_ptr->apu_devfreq->previous_freq;

#if LOCAL_DBG
	pr_info("%s stat->current_frequency:%lu\n",
				__func__, stat->current_frequency / 1000000);
#endif
	return 0;
}

int devfreq_get_cur_freq(struct device *dev, unsigned long *freq)
{
	int dvfs_user;
	enum DVFS_USER_TYPE user_type;
	struct apu_dev_power_data *dev_pdata;
	struct apu_pwr_devfreq_st *apu_pwr_devfreq_ptr;

	dev_pdata = (struct apu_dev_power_data *)dev_get_drvdata(dev);

	dvfs_user = dev_pdata->dev_type;
	user_type = check_user_type(dvfs_user);
	if (user_type == TYPE_UNKNOWN || !is_leading_user(dvfs_user))
		return -1;

	apu_pwr_devfreq_ptr = &apu_pwr_devfreq_arr[user_type];

	if (!freq)
		return -1;

	*freq = apu_pwr_devfreq_ptr->apu_devfreq->previous_freq;

#if LOCAL_DBG
	pr_info("%s: %lu max:%lu min:%lu\n",
			__func__, *freq / 1000000,
			apu_pwr_devfreq_ptr->apu_devfreq->scaling_max_freq / 1000000,
			apu_pwr_devfreq_ptr->apu_devfreq->scaling_min_freq / 1000000);
#endif
	return 0;
}

static unsigned long apusys_static_power(struct devfreq *devfreq,
					unsigned long voltage_mv)
{
#if LOCAL_DBG
	// FIXME: need static power ?
	pr_info("%s volt=%lu\n", __func__, voltage_mv);
#endif
	return 0;
}

static unsigned long apusys_dynamic_power(struct devfreq *devfreq,
			unsigned long freqHz, unsigned long voltage_mv)
{
	int opp;
	unsigned long power;
	unsigned long normalize_freq = freqHz / 1000;
	int dvfs_user;
	enum DVFS_USER_TYPE user_type;
	struct apu_dev_power_data *dev_pdata;

	dev_pdata = (struct apu_dev_power_data *)dev_get_drvdata(
						devfreq->dev.parent);
	dvfs_user = dev_pdata->dev_type;
	user_type = check_user_type(dvfs_user);
	if (user_type == TYPE_UNKNOWN || !is_leading_user(dvfs_user))
		return -1;

	opp = apusys_freq_to_opp(
		apusys_user_to_buck_domain[dvfs_user], normalize_freq);

#if VPU_DEV_ENABLE_COOLING
	if (user_type == TYPE_VPU)
		power = ((unsigned int)vpu_power_table[
				(enum APU_OPP_INDEX)opp].power);
#endif
#if MDLA_DEV_ENABLE_COOLING
	if (user_type == TYPE_MDLA)
		power = ((unsigned int)mdla_power_table[
				(enum APU_OPP_INDEX)opp].power);
#endif
#if LOCAL_DBG
	pr_info("%s user=%d, freq=%lu, volt=%lu, power=%lu\n",
			__func__, dvfs_user, freqHz, voltage_mv, power);
#endif
	return power;
}

static int apusys_real_power(struct devfreq *devfreq, unsigned int *power,
			unsigned long freqHz, unsigned long voltage_mv)
{
	int opp;
	unsigned long normalize_freq = freqHz / 1000;
	int dvfs_user;
	enum DVFS_USER_TYPE user_type;
	struct apu_dev_power_data *dev_pdata;

	if (!power)
		return -1;

	dev_pdata = (struct apu_dev_power_data *)dev_get_drvdata(
							devfreq->dev.parent);
	dvfs_user = dev_pdata->dev_type;
	user_type = check_user_type(dvfs_user);
	if (user_type == TYPE_UNKNOWN || !is_leading_user(dvfs_user))
		return -1;

	opp = apusys_freq_to_opp(
		apusys_user_to_buck_domain[dvfs_user], normalize_freq);

#if VPU_DEV_ENABLE_COOLING
	if (user_type == TYPE_VPU)
		*power = ((unsigned int)vpu_power_table[
				(enum APU_OPP_INDEX)opp].power);
#endif
#if MDLA_DEV_ENABLE_COOLING
	if (user_type == TYPE_MDLA)
		*power = ((unsigned int)mdla_power_table[
				(enum APU_OPP_INDEX)opp].power);
#endif
#if LOCAL_DBG
	pr_info("%s user=%d, freq=%lu, volt=%lu, power=%ld, opp=%d\n",
				__func__, dvfs_user, freqHz, voltage_mv,
				*power, opp);
#endif
	return 0;
}

static int opp_tbl_to_freq_tbl(struct device *dev, enum DVFS_USER user)
{
	enum DVFS_VOLTAGE_DOMAIN buck_domain;
	int opp_num, ret = 0;
	unsigned long rate, volt;

	buck_domain = apusys_user_to_buck_domain[user];

	LOG_INF("%s buck_domain:%d\n", __func__, buck_domain);
	for (opp_num = 0 ; opp_num < APUSYS_MAX_NUM_OPPS ; opp_num++) {
		rate = apusys_opps.opps[opp_num][buck_domain].freq * 1000;
		volt = apusys_opps.opps[opp_num][buck_domain].voltage;
		ret = dev_pm_opp_add(dev, rate, volt);
#if LOCAL_DBG
		pr_info("%s, dev_pm_opp_adding opp[%d] = (%lu,%lu) ret %d\n",
				__func__, opp_num, rate, volt, ret);
#endif
		/* add opp fail and break */
		if (ret)
			break;
	}

	return ret;
}

static void remove_opp_tbl(struct device *dev, enum DVFS_USER user)
{
	enum DVFS_VOLTAGE_DOMAIN buck_domain;
	int opp_num;
	unsigned long freq;

	buck_domain = apusys_user_to_buck_domain[user];

	LOG_INF("%s buck_domain:%d\n", __func__, buck_domain);
	for (opp_num = 0 ; opp_num < APUSYS_MAX_NUM_OPPS ; opp_num++) {
		freq = apusys_opps.opps[opp_num][buck_domain].freq * 1000;
		dev_pm_opp_remove(dev, freq);
	}
}

// all core user can call this API but only leading_user can afford instance
int register_devfreq_cooling(struct platform_device *pdev, enum DVFS_USER user)
{
	struct device *dev = &pdev->dev;
	struct device_node *of_node;
	int ret = 0;
	struct apu_dev_power_data *dev_pdata;
	struct apu_pwr_devfreq_st *apu_pwr_devfreq_ptr;
	enum DVFS_USER_TYPE user_type;

	dev_pdata = (struct apu_dev_power_data *)dev_get_drvdata(dev);

	user_type = check_user_type(user);
	if (user_type == TYPE_UNKNOWN || !is_leading_user(user))
		return -1;

	LOG_INF("%s for usr:%d type:%d\n", __func__, user, user_type);
	apu_pwr_devfreq_ptr = &apu_pwr_devfreq_arr[user_type];

	if (!apu_pwr_devfreq_ptr) {
		LOG_ERR("%s, apu_pwr_devfreq_ptr is NULL\n", __func__);
		return -1;
	}

	ret = opp_tbl_to_freq_tbl(dev, user);
	if (ret)
		return ret;

	spin_lock_init(&apu_pwr_devfreq_ptr->pwr_tbl_lock);
	apu_pwr_devfreq_ptr->ref_cnt = 0;

	apu_pwr_devfreq_ptr->profile.initial_freq = 0;
	apu_pwr_devfreq_ptr->profile.polling_ms = DEVFREQ_POOLING_INTERVAL;
	apu_pwr_devfreq_ptr->profile.target = devfreq_set_target;
	apu_pwr_devfreq_ptr->profile.get_dev_status = devfreq_get_status;
	apu_pwr_devfreq_ptr->profile.get_cur_freq = devfreq_get_cur_freq;
	apu_pwr_devfreq_ptr->cooling_power_ops.get_static_power =
						apusys_static_power;
	apu_pwr_devfreq_ptr->cooling_power_ops.get_dynamic_power =
						apusys_dynamic_power;
	apu_pwr_devfreq_ptr->cooling_power_ops.get_real_power =
						apusys_real_power;

	apu_pwr_devfreq_ptr->apu_devfreq = devm_devfreq_add_device(
			dev,
			&apu_pwr_devfreq_ptr->profile,
			"simple_ondemand",
			NULL);

	if (IS_ERR(apu_pwr_devfreq_ptr->apu_devfreq)) {
		LOG_ERR("%s error in devm_devfreq_add_device\n", __func__);
		return PTR_ERR(apu_pwr_devfreq_ptr->apu_devfreq);
	}

	of_node = of_node_get(dev->of_node);
	apu_pwr_devfreq_ptr->apu_devfreq_cooling =
		of_devfreq_cooling_register_power(
				of_node,
				apu_pwr_devfreq_ptr->apu_devfreq,
				&apu_pwr_devfreq_ptr->cooling_power_ops);
	of_node_put(of_node);

	if (IS_ERR(apu_pwr_devfreq_ptr->apu_devfreq_cooling)) {
		LOG_ERR("%s error in of_devfreq_cooling_register_power\n",
				__func__);
		ret = PTR_ERR(apu_pwr_devfreq_ptr->apu_devfreq_cooling);
		goto remove_devfreq;
	}

	ret = devm_devfreq_register_opp_notifier(
			dev, apu_pwr_devfreq_ptr->apu_devfreq);
	if (ret) {
		LOG_ERR("%s failed to register OPP notifier (%d)\n",
							__func__, ret);
		goto remove_devfreq;
	}

	// default turn off
	devfreq_suspend_device(apu_pwr_devfreq_ptr->apu_devfreq);
	return ret;

remove_devfreq:
	devm_devfreq_remove_device(dev, apu_pwr_devfreq_ptr->apu_devfreq);
	return ret;
}
EXPORT_SYMBOL(register_devfreq_cooling);

// all core user can call this API but only leading_user can afford instance
void unregister_devfreq_cooling(struct platform_device *pdev, enum DVFS_USER user)
{
	struct device *dev = &pdev->dev;
	struct apu_pwr_devfreq_st *apu_pwr_devfreq_ptr;
	enum DVFS_USER_TYPE user_type;

	user_type = check_user_type(user);
	if (user_type == TYPE_UNKNOWN || !is_leading_user(user))
		return;

	LOG_INF("%s for usr:%d type:%d\n", __func__, user, user_type);
	apu_pwr_devfreq_ptr = &apu_pwr_devfreq_arr[user_type];

	if (!apu_pwr_devfreq_ptr) {
		LOG_ERR("%s, apu_pwr_devfreq_ptr is NULL\n", __func__);
		return;
	}

	// make sure turn off first
	devfreq_suspend_device(apu_pwr_devfreq_ptr->apu_devfreq);

	devm_devfreq_unregister_opp_notifier(
			apu_pwr_devfreq_ptr->apu_devfreq->dev.parent,
			apu_pwr_devfreq_ptr->apu_devfreq);

	if (apu_pwr_devfreq_ptr->apu_devfreq_cooling) {
		devfreq_cooling_unregister(
			apu_pwr_devfreq_ptr->apu_devfreq_cooling);
		apu_pwr_devfreq_ptr->apu_devfreq_cooling = NULL;
	}

	if (apu_pwr_devfreq_ptr->apu_devfreq) {
		devm_devfreq_remove_device(
			apu_pwr_devfreq_ptr->apu_devfreq->dev.parent,
			apu_pwr_devfreq_ptr->apu_devfreq);
		apu_pwr_devfreq_ptr->apu_devfreq = NULL;
	}

	remove_opp_tbl(dev, user);
	apu_pwr_devfreq_ptr->ref_cnt = 0;
}
EXPORT_SYMBOL(unregister_devfreq_cooling);

/*
 * all core user can call this API to accumulate ref_cnt
 * only type dedicated instance (boundle to leading_user
 * could trigger real devfreq API
 */
void start_monitor_devfreq_cooling(enum DVFS_USER user)
{
	struct apu_pwr_devfreq_st *apu_pwr_devfreq_ptr;
	enum DVFS_USER_TYPE user_type;

	user_type = check_user_type(user);
	if (user_type == TYPE_UNKNOWN)
		return;

	apu_pwr_devfreq_ptr = &apu_pwr_devfreq_arr[user_type];
	if (!apu_pwr_devfreq_ptr) {
		LOG_ERR("%s, apu_pwr_devfreq_ptr is NULL\n", __func__);
		return;
	}

	spin_lock(&apu_pwr_devfreq_ptr->pwr_tbl_lock);
	apu_pwr_devfreq_ptr->ref_cnt++;
	spin_unlock(&apu_pwr_devfreq_ptr->pwr_tbl_lock);

	LOG_INF("%s type:%d, ref_cnt:%d usr:%d\n",
		__func__, user_type, apu_pwr_devfreq_ptr->ref_cnt, user);

	if (apu_pwr_devfreq_ptr->ref_cnt == 1) {
		LOG_INF("%s trigger devfreq_resume for type:%d\n",
						__func__, user_type);
		devfreq_resume_device(apu_pwr_devfreq_ptr->apu_devfreq);
	}
}
EXPORT_SYMBOL(start_monitor_devfreq_cooling);

/*
 * all core user can call this API to accumulate ref_cnt
 * only type dedicated instance (boundle to leading_user
 * could trigger real devfreq API
 */
void stop_monitor_devfreq_cooling(enum DVFS_USER user)
{
	struct apu_pwr_devfreq_st *apu_pwr_devfreq_ptr;
	enum DVFS_USER_TYPE user_type;

	user_type = check_user_type(user);
	if (user_type == TYPE_UNKNOWN)
		return;

	apu_pwr_devfreq_ptr = &apu_pwr_devfreq_arr[user_type];
	if (!apu_pwr_devfreq_ptr) {
		LOG_ERR("%s, apu_pwr_devfreq_ptr is NULL\n", __func__);
		return;
	}

	spin_lock(&apu_pwr_devfreq_ptr->pwr_tbl_lock);
	apu_pwr_devfreq_ptr->ref_cnt--;
	spin_unlock(&apu_pwr_devfreq_ptr->pwr_tbl_lock);

	LOG_INF("%s type:%d, ref_cnt:%d usr:%d\n",
		__func__, user_type, apu_pwr_devfreq_ptr->ref_cnt, user);

	if (apu_pwr_devfreq_ptr->ref_cnt == 0) {
		LOG_INF("%s trigger devfreq_suspend for type:%d\n",
						__func__, user_type);
		devfreq_suspend_device(apu_pwr_devfreq_ptr->apu_devfreq);
	}
}
EXPORT_SYMBOL(stop_monitor_devfreq_cooling);
#else // APUSYS_DEVFREQ_COOLING

int register_devfreq_cooling(struct platform_device *pdev, enum DVFS_USER user)
{
	return 0;
}
EXPORT_SYMBOL(register_devfreq_cooling);

void unregister_devfreq_cooling(struct platform_device *pdev, enum DVFS_USER user)
{
}
EXPORT_SYMBOL(unregister_devfreq_cooling);

void start_monitor_devfreq_cooling(enum DVFS_USER user)
{
}
EXPORT_SYMBOL(start_monitor_devfreq_cooling);

void stop_monitor_devfreq_cooling(enum DVFS_USER user)
{
}
EXPORT_SYMBOL(stop_monitor_devfreq_cooling);
#endif
