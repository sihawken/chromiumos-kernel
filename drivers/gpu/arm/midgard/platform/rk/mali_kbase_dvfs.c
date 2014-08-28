/*
 * Rockchip SoC Mali-T764 DVFS driver
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software FoundatIon.
 */
#include <mali_kbase.h>
#include <mali_kbase_uku.h>
#include <mali_kbase_mem.h>
#include <mali_midg_regmap.h>
#include <mali_kbase_mem_linux.h>

#include <linux/module.h>
#include <linux/init.h>
#include <linux/poll.h>
#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/platform_device.h>
#include <linux/pci.h>
#include <linux/miscdevice.h>
#include <linux/list.h>
#include <linux/semaphore.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/cpufreq.h>
#include <linux/fb.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/regulator/consumer.h>
#include <linux/regulator/driver.h>
#include <linux/pm_opp.h>

#ifdef CONFIG_REGULATOR
static struct regulator *midgard_regulator;
static int midgard_gpu_vol = 1250000;	/* 1.25V @ 480 MHz */
#endif


#include <platform/rk/mali_kbase_platform.h>
#include <platform/rk/mali_kbase_dvfs.h>
#include <mali_kbase_gator.h>

#define ROCKCHIP_PM_POLICY_NORMAL 0
#define ROCKCHIP_PM_POLICY_PERFORMANCE 1

/***********************************************************/
/*  This table and variable are using the check time share of GPU Clock  */
/***********************************************************/
#define gpu_temp_limit 110
#define gpu_temp_statis_time 1
#define level0_min 0
#define level0_max 70
#define levelf_max 100

static u32 div_dvfs;

static struct mali_dvfs_info mali_dvfs_infotbl[] = {
	{ 850000,  100000, 0, 70, 0 },
	{ 900000,  200000, 50, 65, 0 },
	{ 1000000, 300000, 60, 78, 0 },
	{ 1050000, 420000, 65, 75, 0 },
	{ 1150000, 500000, 70, 75, 0 },
	{ 1200000, 600000, 90, 100, 0 },
};

struct mali_dvfs_info *p_mali_dvfs_infotbl = mali_dvfs_infotbl;

unsigned int MALI_DVFS_STEP = ARRAY_SIZE(mali_dvfs_infotbl);

static struct cpufreq_frequency_table *mali_freq_table;

#ifdef CONFIG_MALI_MIDGARD_DVFS
struct mali_dvfs_status {
	kbase_device *kbdev;
	int step;
	int utilisation;
	u32 temperature;
	u32 temperature_time;
#ifdef CONFIG_MALI_MIDGARD_FREQ_LOCK
	int upper_lock;
	int under_lock;
#endif
};

static struct workqueue_struct *mali_dvfs_wq;
spinlock_t mali_dvfs_spinlock;
struct mutex mali_set_clock_lock;
struct mutex mali_enable_clock_lock;

#ifdef CONFIG_MALI_MIDGARD_DEBUG_SYS
static void update_time_in_state(int level);
#endif

/* dvfs status */
static struct mali_dvfs_status mali_dvfs_status_current;

#define LIMIT_FPS 60
#define LIMIT_FPS_POWER_SAVE 50
static void mali_dvfs_event_proc(struct work_struct *w)
{
	unsigned long flags;
	struct mali_dvfs_status *dvfs_status;
	static int level_down_time;
	static int level_up_time;
	static u32 temp_tmp;
	struct rk_context *platform;
	u32 fps = 60;
	u32 fps_limit;
	u32 policy;

	mutex_lock(&mali_enable_clock_lock);
	dvfs_status = &mali_dvfs_status_current;

	if (!kbase_platform_dvfs_get_enable_status()) {
		mutex_unlock(&mali_enable_clock_lock);
		return;
	}
	platform = (struct rk_context *)dvfs_status->kbdev->platform_context;
	dvfs_status->temperature_time++;
	if (dvfs_status->temperature_time >= gpu_temp_statis_time) {
		dvfs_status->temperature_time = 0;
		dvfs_status->temperature = temp_tmp / gpu_temp_statis_time;
		temp_tmp = 0;
	}

	spin_lock_irqsave(&mali_dvfs_spinlock, flags);

	policy = ROCKCHIP_PM_POLICY_PERFORMANCE;
	if (ROCKCHIP_PM_POLICY_PERFORMANCE == policy) {
		/* Highest level when performance mode */
		dvfs_status->step = MALI_DVFS_STEP - 1;
	} else {
		fps_limit = (ROCKCHIP_PM_POLICY_NORMAL == policy) ?
				LIMIT_FPS : LIMIT_FPS_POWER_SAVE;
		if (dvfs_status->temperature > gpu_temp_limit) {
			if (dvfs_status->step > 0)
				dvfs_status->step--;

			if (gpu_temp_statis_time > 1)
				dvfs_status->temperature = 0;
		} else if ((dvfs_status->utilisation > mali_dvfs_infotbl[dvfs_status->step].max_threshold) &&
				(dvfs_status->step < MALI_DVFS_STEP-1) &&
				fps < fps_limit) {
			level_up_time++;
			if (level_up_time == MALI_DVFS_TIME_INTERVAL) {
				dvfs_status->step++;
				level_up_time = 0;
				BUG_ON(dvfs_status->step >= MALI_DVFS_STEP);
			}
			level_down_time = 0;
		} else if ((dvfs_status->step > 0) &&
			 (dvfs_status->utilisation < mali_dvfs_infotbl[dvfs_status->step].min_threshold)) {
			level_down_time++;
			if (level_down_time == MALI_DVFS_TIME_INTERVAL) {
				BUG_ON(dvfs_status->step <= 0);
				dvfs_status->step--;
				level_down_time = 0;
			}
			level_up_time = 0;
		} else {
			level_down_time = 0;
			level_up_time = 0;
		}
	}
#ifdef CONFIG_MALI_MIDGARD_FREQ_LOCK
	if (dvfs_status->upper_lock >= 0 &&
			dvfs_status->step > dvfs_status->upper_lock)
		dvfs_status->step = dvfs_status->upper_lock;

	if (dvfs_status->under_lock > 0) {
		if (dvfs_status->step < dvfs_status->under_lock)
			dvfs_status->step = dvfs_status->under_lock;
	}
#endif
	spin_unlock_irqrestore(&mali_dvfs_spinlock, flags);
	kbase_platform_dvfs_set_level(dvfs_status->kbdev, dvfs_status->step);

	mutex_unlock(&mali_enable_clock_lock);
}

static DECLARE_WORK(mali_dvfs_work, mali_dvfs_event_proc);

int kbase_platform_dvfs_event(struct kbase_device *kbdev, u32 utilisation)
{
	unsigned long flags;
	struct rk_context *platform;

	BUG_ON(!kbdev);
	platform = (struct rk_context *)kbdev->platform_context;

	spin_lock_irqsave(&mali_dvfs_spinlock, flags);
	if (platform->time_tick < MALI_DVFS_TIME_INTERVAL) {
		platform->time_tick++;
		platform->time_busy += kbdev->pm.metrics.time_busy;
		platform->time_idle += kbdev->pm.metrics.time_idle;
	} else {
		platform->time_busy = kbdev->pm.metrics.time_busy;
		platform->time_idle = kbdev->pm.metrics.time_idle;
		platform->time_tick = 0;
	}

	if ((platform->time_tick == MALI_DVFS_TIME_INTERVAL) &&
	    (platform->time_idle + platform->time_busy > 0))
		platform->utilisation = (100 * platform->time_busy) /
				(platform->time_idle + platform->time_busy);

	mali_dvfs_status_current.utilisation = utilisation;
	spin_unlock_irqrestore(&mali_dvfs_spinlock, flags);

	queue_work_on(0, mali_dvfs_wq, &mali_dvfs_work);
	/* add error handle here */
	return MALI_TRUE;
}

int kbase_platform_dvfs_get_utilisation(void)
{
	unsigned long flags;
	int utilisation = 0;

	spin_lock_irqsave(&mali_dvfs_spinlock, flags);
	utilisation = mali_dvfs_status_current.utilisation;
	spin_unlock_irqrestore(&mali_dvfs_spinlock, flags);

	return utilisation;
}

int kbase_platform_dvfs_get_enable_status(void)
{
	struct kbase_device *kbdev;
	unsigned long flags;
	int enable;

	kbdev = mali_dvfs_status_current.kbdev;
	spin_lock_irqsave(&kbdev->pm.metrics.lock, flags);
	enable = kbdev->pm.metrics.timer_active;
	spin_unlock_irqrestore(&kbdev->pm.metrics.lock, flags);

	return enable;
}

int kbase_platform_dvfs_enable(bool enable, int freq)
{
	struct mali_dvfs_status *dvfs_status;
	struct kbase_device *kbdev;
	unsigned long flags;
	struct rk_context *platform;

	dvfs_status = &mali_dvfs_status_current;
	kbdev = mali_dvfs_status_current.kbdev;

	BUG_ON(kbdev == NULL);
	platform = (struct rk_context *)kbdev->platform_context;

	mutex_lock(&mali_enable_clock_lock);

	if (enable != kbdev->pm.metrics.timer_active) {
		if (enable) {
			spin_lock_irqsave(&kbdev->pm.metrics.lock, flags);
			kbdev->pm.metrics.timer_active = MALI_TRUE;
			spin_unlock_irqrestore(&kbdev->pm.metrics.lock, flags);
			hrtimer_start(&kbdev->pm.metrics.timer,
					HR_TIMER_DELAY_MSEC(KBASE_PM_DVFS_FREQUENCY),
					HRTIMER_MODE_REL);
		} else {
			spin_lock_irqsave(&kbdev->pm.metrics.lock, flags);
			kbdev->pm.metrics.timer_active = MALI_FALSE;
			spin_unlock_irqrestore(&kbdev->pm.metrics.lock, flags);
			hrtimer_cancel(&kbdev->pm.metrics.timer);
		}
	}

	if (freq != MALI_DVFS_CURRENT_FREQ) {
		spin_lock_irqsave(&mali_dvfs_spinlock, flags);
		platform->time_tick = 0;
		platform->time_busy = 0;
		platform->time_idle = 0;
		platform->utilisation = 0;
		dvfs_status->step = kbase_platform_dvfs_get_level(freq);
		spin_unlock_irqrestore(&mali_dvfs_spinlock, flags);
		kbase_platform_dvfs_set_level(dvfs_status->kbdev,
				dvfs_status->step);

	}

	mutex_unlock(&mali_enable_clock_lock);

	return MALI_TRUE;
}
#define dividend 7
#define fix_float(a) ((((a) * dividend) % 10) ? \
		((((a) * dividend) / 10) + 1) : (((a) * dividend) / 10))
static bool calculate_dvfs_max_min_threshold(u32 level)
{
	u32 pre_level;
	u32 tmp;
	if (0 == level) {
		if ((MALI_DVFS_STEP - 1) == level) {
			mali_dvfs_infotbl[level].min_threshold = level0_min;
			mali_dvfs_infotbl[level].max_threshold = levelf_max;
		} else {
			mali_dvfs_infotbl[level].min_threshold = level0_min;
			mali_dvfs_infotbl[level].max_threshold = level0_max;
		}
	} else {
		pre_level = level - 1;
		if ((MALI_DVFS_STEP - 1) == level) {
			mali_dvfs_infotbl[level].max_threshold = levelf_max;
		} else {
			mali_dvfs_infotbl[level].max_threshold =
					mali_dvfs_infotbl[pre_level].max_threshold +
					div_dvfs;
		}
		mali_dvfs_infotbl[level].min_threshold =
				(mali_dvfs_infotbl[pre_level].max_threshold *
				(mali_dvfs_infotbl[pre_level].clock/1000)) /
				(mali_dvfs_infotbl[level].clock/1000);

		tmp = mali_dvfs_infotbl[level].max_threshold -
				mali_dvfs_infotbl[level].min_threshold;

		mali_dvfs_infotbl[level].min_threshold += fix_float(tmp);
	}
	printk(KERN_DEBUG "mali_dvfs_infotbl[%d].clock=%d,min_threshold=%d,max_threshold=%d\n",
			level,
			mali_dvfs_infotbl[level].clock,
			mali_dvfs_infotbl[level].min_threshold,
			mali_dvfs_infotbl[level].max_threshold);

	return MALI_TRUE;
}

int kbase_platform_regulator_disable(void)
{
#ifdef CONFIG_REGULATOR
	if (!midgard_regulator) {
		printk(KERN_DEBUG "[kbase_platform_regulator_disable] midgard_regulator is not initialized\n");
		return -1;
	}

	if (regulator_disable(midgard_regulator) != 0) {
		printk(KERN_DEBUG "[kbase_platform_regulator_disable] failed to disable midgard_regulator\n");
		return -1;
	}
#endif
	return 0;
}

int kbase_platform_regulator_enable(void)
{
#ifdef CONFIG_REGULATOR
	if (!midgard_regulator) {
		printk(KERN_DEBUG "[kbase_platform_regulator_enable] midgard_regulator is not initialized\n");
		return -1;
	}

	if (regulator_enable(midgard_regulator) != 0) {
		printk(KERN_DEBUG "[kbase_platform_regulator_enable] failed to enable  midgard_regulator\n");
		return -1;
	}
#endif
	return 0;
}

int kbase_platform_regulator_init(void)
{
#ifdef CONFIG_REGULATOR
	int mali_gpu_vol = 0;

	midgard_regulator = regulator_get(NULL, "vdd_gpu");
	if (IS_ERR(midgard_regulator)) {
		printk(KERN_DEBUG "[kbase_platform_regulator_init] failed to get mali t76x regulator\n");
		return -1;
	}

	if (regulator_enable(midgard_regulator) != 0) {
		printk(KERN_DEBUG "[kbase_platform_regulator_init] failed to enable mali t6xx regulator\n");
		return -1;
	}

	if (regulator_set_voltage(midgard_regulator, midgard_gpu_vol,
			midgard_gpu_vol) != 0) {
		printk(KERN_DEBUG "[kbase_platform_regulator_init] failed to set mali t76x operating voltage [%d]\n", mali_gpu_vol);
		return -1;
	}
#endif
	return 0;
}

int kbase_platform_dvfs_init(struct kbase_device *kbdev)
{
	unsigned long flags;
	unsigned int volt;
	/* default status
	 * add here with the right function to get initialization value.
	 */
	int ret;
	int i;
	struct rk_context *platform;
	struct dev_pm_opp *opp;

	platform = (struct rk_context *)kbdev->platform_context;
	if (NULL == platform)
		panic("oops");

	ret = of_init_opp_table(kbdev->dev);
	if (ret) {
		dev_err(kbdev->dev, "failed to init OPP table: %d\n", ret);
		goto not_assigned;
	}

	ret = dev_pm_opp_init_cpufreq_table(kbdev->dev, &mali_freq_table);
	if (ret) {
		dev_err(kbdev->dev,
			"failed to init cpufreq table: %d\n", ret);
		goto not_assigned;
	} else {
		/* recalculate step */
		MALI_DVFS_STEP = 0;
		for (i = 0;
		     mali_freq_table[i].frequency != CPUFREQ_TABLE_END;
		     i++) {
			mali_dvfs_infotbl[i].clock =
					mali_freq_table[i].frequency;

			opp = dev_pm_opp_find_freq_exact(kbdev->dev,
					mali_freq_table[i].frequency * 1000,
					true);

			if (IS_ERR(opp)) {
				dev_err(kbdev->dev,
					"failed to find valid OPP for %u KHZ\n",
					mali_freq_table[i].frequency);
				return PTR_ERR(opp);
			}

			volt = dev_pm_opp_get_voltage(opp);
			mali_dvfs_infotbl[i].voltage = volt;

			MALI_DVFS_STEP++;
		}

		if (MALI_DVFS_STEP > 1)
			div_dvfs = round_up((levelf_max - level0_max) /
					(MALI_DVFS_STEP - 1), 1);
		printk(KERN_DEBUG "MALI_DVFS_STEP=%d,div_dvfs=%d\n",
				MALI_DVFS_STEP, div_dvfs);

		for (i = 0; i < MALI_DVFS_STEP; i++)
			calculate_dvfs_max_min_threshold(i);

		p_mali_dvfs_infotbl = mali_dvfs_infotbl;
	}
not_assigned:
	if (!mali_dvfs_wq)
		mali_dvfs_wq = create_singlethread_workqueue("mali_dvfs");

	spin_lock_init(&mali_dvfs_spinlock);
	mutex_init(&mali_set_clock_lock);
	mutex_init(&mali_enable_clock_lock);

	/*add a error handling here */
	spin_lock_irqsave(&mali_dvfs_spinlock, flags);
	mali_dvfs_status_current.kbdev = kbdev;
	mali_dvfs_status_current.utilisation = 0;
	mali_dvfs_status_current.step = 0;
#ifdef CONFIG_MALI_MIDGARD_FREQ_LOCK
	mali_dvfs_status_current.upper_lock = -1;
	mali_dvfs_status_current.under_lock = -1;
#endif

	spin_unlock_irqrestore(&mali_dvfs_spinlock, flags);

	return MALI_TRUE;
}

void kbase_platform_dvfs_term(void)
{
	if (mali_dvfs_wq)
		destroy_workqueue(mali_dvfs_wq);

	mali_dvfs_wq = NULL;
}
#endif /*CONFIG_MALI_MIDGARD_DVFS*/

int kbase_platform_set_voltage(struct device *dev, int vol)
{
#ifdef CONFIG_REGULATOR
	if (!midgard_regulator) {
		dev_dbg(dev, "[kbase_platform_set_voltage] midgard_regulator is not initialized\n");
		return -1;
	}

	if (regulator_set_voltage(midgard_regulator, vol, vol) != 0) {
		dev_dbg(dev, "[kbase_platform_set_voltage] failed to set voltage\n");
		return -1;
	}
#endif
	return 0;
}

void kbase_platform_dvfs_set_clock(struct kbase_device *kbdev, int freq)
{
	struct rk_context *platform;

	if (!kbdev)
		panic("oops");

	platform = (struct rk_context *)kbdev->platform_context;
	if (NULL == platform)
		panic("oops");

	mali_dvfs_clk_set(kbdev, freq);
}

static void kbase_platform_dvfs_set_vol(unsigned int vol)
{
	static int _vol = -1;

	if (_vol == vol)
		return;

	kbase_platform_set_voltage(NULL, vol);
	_vol = vol;
}

int kbase_platform_dvfs_get_level(int freq)
{
	int i;
	for (i = 0; i < MALI_DVFS_STEP; i++)
		if (mali_dvfs_infotbl[i].clock == freq)
			return i;
	return -1;
}

void kbase_platform_dvfs_set_level(struct kbase_device *kbdev, int level)
{
	static int prev_level = -1;

	if (level == prev_level)
		return;

	if (WARN_ON(level >= MALI_DVFS_STEP || level < 0)) {
		dev_err(kbdev->dev, "unknown mali dvfs level: %d\n",
				level);
		return;
	}
	/* panic("invalid level"); */
#ifdef CONFIG_MALI_MIDGARD_FREQ_LOCK
	if (mali_dvfs_status_current.upper_lock >= 0 &&
			level > mali_dvfs_status_current.upper_lock)
		level = mali_dvfs_status_current.upper_lock;
	if (mali_dvfs_status_current.under_lock >= 0 &&
			level < mali_dvfs_status_current.under_lock)
		level = mali_dvfs_status_current.under_lock;
#endif
#ifdef CONFIG_MALI_MIDGARD_DVFS
	mutex_lock(&mali_set_clock_lock);
#endif
	if (level > prev_level) {
		kbase_platform_dvfs_set_vol(mali_dvfs_infotbl[level].voltage);
		kbase_platform_dvfs_set_clock(kbdev,
				mali_dvfs_infotbl[level].clock);
	} else {
		kbase_platform_dvfs_set_clock(kbdev,
				mali_dvfs_infotbl[level].clock);
		kbase_platform_dvfs_set_vol(mali_dvfs_infotbl[level].voltage);
	}

#if defined(CONFIG_MALI_MIDGARD_DEBUG_SYS) && defined(CONFIG_MALI_MIDGARD_DVFS)
	update_time_in_state(prev_level);
#endif
	prev_level = level;
#ifdef CONFIG_MALI_MIDGARD_DVFS
	mutex_unlock(&mali_set_clock_lock);
#endif
}

#ifdef CONFIG_MALI_MIDGARD_DEBUG_SYS
#ifdef CONFIG_MALI_MIDGARD_DVFS
static void update_time_in_state(int level)
{
	u64 current_time;
	static u64 prev_time;

	if (level < 0)
		return;

	if (!kbase_platform_dvfs_get_enable_status())
		return;

	if (prev_time == 0)
		prev_time = get_jiffies_64();

	current_time = get_jiffies_64();
	mali_dvfs_infotbl[level].time += current_time - prev_time;

	prev_time = current_time;
}
#endif
#endif
