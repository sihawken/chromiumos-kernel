/*
 * Rockchip SoC Mali-T764 DVFS driver
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software FoundatIon.
 */

#ifndef _KBASE_DVFS_H_
#define _KBASE_DVFS_H_

/* Frequency that DVFS clock frequency decisions should be made */
#define KBASE_PM_DVFS_FREQUENCY                 100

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

int kbase_dvfs_set_clock(struct kbase_device *kbdev, unsigned int freq);
void kbase_dvfs_set_level(struct kbase_device *kbdev, int level);
int kbase_dvfs_get_level(int freq);
int kbase_dvfs_regulator_init(struct kbase_device *kbdev);
int kbase_dvfs_regulator_disable(struct kbase_device *kbdev);
int kbase_dvfs_regulator_enable(void);
int kbase_dvfs_set_voltage(struct device *dev, int vol);

#ifdef CONFIG_MALI_MIDGARD_DVFS
int kbase_platform_dvfs_init(struct kbase_device *dev);
void kbase_platform_dvfs_term(struct kbase_device *kbdev);
int kbase_platform_dvfs_enable(bool enable, int freq);
int kbase_platform_dvfs_clk_set(struct kbase_device *kbdev,
			unsigned int rate);
int kbase_platform_dvfs_suspend_prepare(void);
int kbase_platform_dvfs_post_suspend(void);
int kbase_platform_dvfs_runtime(bool enable);

#else
static inline int kbase_platform_dvfs_init(struct kbase_device *dev)
{
	return -1;
}
static inline void kbase_platform_dvfs_term(struct kbase_device *kbdev)
{
}
static inline int kbase_platform_dvfs_enable(bool enable, int freq)
{
	return -1;
}
static inline int kbase_platform_dvfs_clk_set(struct kbase_device *kbdev,
			unsigned int rate)
{
	return -1;
}
static inline int kbase_platform_dvfs_suspend_prepare(void)
{
	return -1;
}
static inline int kbase_platform_dvfs_post_suspend(void)
{
	return -1;
}
static inline int kbase_platform_dvfs_runtime(bool enable)
{
	return -1;
}
#endif
#endif				/* _KBASE_DVFS_H_ */
