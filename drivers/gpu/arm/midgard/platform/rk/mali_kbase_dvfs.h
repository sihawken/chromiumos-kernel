/*
 * Rockchip SoC Mali-T764 DVFS driver
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software FoundatIon.
 */
#ifndef _RK_MALI_KBASE_DVFS_H_
#define _RK_MALI_KBASE_DVFS_H_

/* Frequency that DVFS clock frequency decisions should be made */
#define KBASE_PM_DVFS_FREQUENCY 100

#define MALI_DVFS_KEEP_STAY_CNT 10
#define MALI_DVFS_TIME_INTERVAL 2

#define MALI_DVFS_CURRENT_FREQ 0

struct mali_dvfs_info {
	unsigned int voltage;
	unsigned int clock;
	int min_threshold;
	int max_threshold;
	unsigned long long time;
};

#define MALI_KHZ 1000
extern struct mali_dvfs_info *p_mali_dvfs_infotbl;
extern unsigned int MALI_DVFS_STEP;
#ifdef CONFIG_MALI_MIDGARD_DVFS
#define CONFIG_MALI_MIDGARD_FREQ_LOCK
#endif

void kbase_platform_dvfs_set_clock(struct kbase_device *kbdev, int freq);
void kbase_platform_dvfs_set_level(struct kbase_device *kbdev, int level);
int kbase_platform_dvfs_get_level(int freq);
int kbase_platform_regulator_init(void);
int kbase_platform_regulator_disable(void);
int kbase_platform_regulator_enable(void);
int kbase_platform_set_voltage(struct device *dev, int vol);
int kbase_platform_get_voltage(struct device *dev, int *vol);

#ifdef CONFIG_MALI_MIDGARD_DVFS
int kbase_platform_dvfs_init(struct kbase_device *dev);
void kbase_platform_dvfs_term(void);
int kbase_platform_dvfs_event(struct kbase_device *kbdev, u32 utilisation);
int kbase_platform_dvfs_get_enable_status(void);
int kbase_platform_dvfs_enable(bool enable, int freq);
int kbase_platform_dvfs_get_utilisation(void);
#endif

#endif /* _RK_MALI_KBASE_DVFS_H_ */
