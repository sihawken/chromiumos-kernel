/*
 * This program is free software and is provided to you under the terms of the
 * GNU General Public License version 2 as published by the Free Software
 * Foundation, and any use by you of this program is subject to the terms
 * of such GNU licence.
 */

#include <linux/ioport.h>
#include <mali_kbase.h>
#include <mali_kbase_defs.h>
#include <mali_kbase_config.h>
#ifdef CONFIG_UMP
#include <linux/ump-common.h>
#endif /* CONFIG_UMP */
#include <platform/rk/mali_kbase_platform.h>
#include <platform/rk/mali_kbase_dvfs.h>
#include <linux/pm_runtime.h>
#include <linux/suspend.h>

#define HZ_IN_MHZ                           (1000000)
#ifdef CONFIG_MALI_MIDGARD_RT_PM
#define RUNTIME_PM_DELAY_TIME 50
#endif

/* Versatile Express (VE) configuration defaults shared between
 * config_attributes[] and config_attributes_hw_issue_8408[]. Settings are not
 * shared for JS_HARD_STOP_TICKS_SS and JS_RESET_TICKS_SS.
 */
#define KBASE_VE_MEMORY_PER_PROCESS_LIMIT       (512 * 1024 * 1024UL)	/* 512MB */
#define KBASE_VE_MEMORY_OS_SHARED_MAX           (2048 * 1024 * 1024UL)	/* 768MB */
#define KBASE_VE_MEMORY_OS_SHARED_PERF_GPU      KBASE_MEM_PERF_FAST/*KBASE_MEM_PERF_SLOW*/
#define KBASE_VE_GPU_FREQ_KHZ_MAX               500000
#define KBASE_VE_GPU_FREQ_KHZ_MIN               100000
#ifdef CONFIG_UMP
#define KBASE_VE_UMP_DEVICE                     UMP_DEVICE_Z_SHIFT
#endif				/* CONFIG_UMP */

#define KBASE_VE_JS_SCHEDULING_TICK_NS_DEBUG    15000000u      /* 15ms, an agressive tick for testing purposes. This will reduce performance significantly */
#define KBASE_VE_JS_SOFT_STOP_TICKS_DEBUG       1	/* between 15ms and 30ms before soft-stop a job */
#define KBASE_VE_JS_HARD_STOP_TICKS_SS_DEBUG    333	/* 5s before hard-stop */
#define KBASE_VE_JS_HARD_STOP_TICKS_SS_8401_DEBUG 2000	/* 30s before hard-stop, for a certain GLES2 test at 128x128 (bound by combined vertex+tiler job) - for issue 8401 */
#define KBASE_VE_JS_HARD_STOP_TICKS_NSS_DEBUG   100000	/* 1500s (25mins) before NSS hard-stop */
#define KBASE_VE_JS_RESET_TICKS_SS_DEBUG        500	/* 45s before resetting GPU, for a certain GLES2 test at 128x128 (bound by combined vertex+tiler job) */
#define KBASE_VE_JS_RESET_TICKS_SS_8401_DEBUG   3000	/* 7.5s before resetting GPU - for issue 8401 */
#define KBASE_VE_JS_RESET_TICKS_NSS_DEBUG       100166	/* 1502s before resetting GPU */

#define KBASE_VE_JS_SCHEDULING_TICK_NS          2500000000u	/* 2.5s */
#define KBASE_VE_JS_SOFT_STOP_TICKS             1	/* 2.5s before soft-stop a job */
#define KBASE_VE_JS_HARD_STOP_TICKS_SS          2	/* 5s before hard-stop */
#define KBASE_VE_JS_HARD_STOP_TICKS_SS_8401     12	/* 30s before hard-stop, for a certain GLES2 test at 128x128 (bound by combined vertex+tiler job) - for issue 8401 */
#define KBASE_VE_JS_HARD_STOP_TICKS_NSS         600	/* 1500s before NSS hard-stop */
#define KBASE_VE_JS_RESET_TICKS_SS              3	/* 7.5s before resetting GPU */
#define KBASE_VE_JS_RESET_TICKS_SS_8401         18	/* 45s before resetting GPU, for a certain GLES2 test at 128x128 (bound by combined vertex+tiler job) - for issue 8401 */
#define KBASE_VE_JS_RESET_TICKS_NSS             601	/* 1502s before resetting GPU */

#define KBASE_VE_JS_RESET_TIMEOUT_MS            500	/* 3s before cancelling stuck jobs */
#define KBASE_VE_JS_CTX_TIMESLICE_NS            1000000	/* 1ms - an agressive timeslice for testing purposes (causes lots of scheduling out for >4 ctxs) */
#define KBASE_VE_SECURE_BUT_LOSS_OF_PERFORMANCE ((uintptr_t)MALI_FALSE)	/* By default we prefer performance over security on r0p0-15dev0 and KBASE_CONFIG_ATTR_ earlier */
/*#define KBASE_VE_POWER_MANAGEMENT_CALLBACKS     ((uintptr_t)&pm_callbacks)*/
#define KBASE_VE_CPU_SPEED_FUNC                 ((uintptr_t)&get_cpu_clock_speed)

static int mali_pm_notifier(struct notifier_block *nb, unsigned long event,
		void *cmd);

static struct notifier_block mali_pm_nb = {
	.notifier_call = mali_pm_notifier
};

#ifndef CONFIG_OF
static kbase_io_resources io_resources = {
	.job_irq_number = 68,
	.mmu_irq_number = 69,
	.gpu_irq_number = 70,
	.io_memory_region = {
			     .start = 0xFC010000,
			     .end = 0xFC010000 + (4096 * 5) - 1}
};
#endif

int get_cpu_clock_speed(u32 *cpu_clock)
{
	return 0;
}

static int mali_pm_notifier(struct notifier_block *nb, unsigned long event,
		void *cmd)
{
	int err = NOTIFY_OK;
	switch (event) {
	case PM_SUSPEND_PREPARE:
#ifdef CONFIG_MALI_MIDGARD_DVFS
		if (!kbase_platform_dvfs_enable(false,
				p_mali_dvfs_infotbl[0].clock))
			err = NOTIFY_BAD;
#endif
		break;
	case PM_POST_SUSPEND:
#ifdef CONFIG_MALI_MIDGARD_DVFS
		if (!kbase_platform_dvfs_enable(true,
				p_mali_dvfs_infotbl[0].clock))
			err = NOTIFY_BAD;
#endif
		break;
	default:
		break;
	}
	return err;
}

/*
 * rk3288 hardware specific initialization
 */
mali_bool kbase_platform_rk_init(struct kbase_device *kbdev)
{
	if (MALI_ERROR_NONE == kbase_platform_init(kbdev)) {
		if (register_pm_notifier(&mali_pm_nb))
			return MALI_FALSE;
		return MALI_TRUE;
	}
	return MALI_FALSE;
}

/*
 * rk3288 hardware specific termination
 */
void kbase_platform_rk_term(struct kbase_device *kbdev)
{
	unregister_pm_notifier(&mali_pm_nb);
	kbase_platform_term(kbdev);
}

kbase_platform_funcs_conf platform_funcs = {
	.platform_init_func = &kbase_platform_rk_init,
	.platform_term_func = &kbase_platform_rk_term,
};

#ifdef CONFIG_MALI_MIDGARD_RT_PM
static int pm_callback_power_on(kbase_device *kbdev)
{
	int result;
	int ret_val;
	struct device *dev = kbdev->dev;
	struct rk_context *platform = kbdev->platform_context;

	if (pm_runtime_status_suspended(dev))
		ret_val = 1;
	else
		ret_val = 0;

	if (dev->power.disable_depth > 0) {
		if (platform->cmu_pmu_status == 0)
			kbase_platform_cmu_pmu_control(kbdev, 1);
		return ret_val;
	}
	result = pm_runtime_resume(dev);

	if (result < 0 && result == -EAGAIN)
		kbase_platform_cmu_pmu_control(kbdev, 1);
	else if (result < 0)
		dev_err(dev, "pm_runtime_get_sync failed (%d)\n", result);

	return ret_val;
}

static void pm_callback_power_off(struct kbase_device *kbdev)
{
	struct device *dev = kbdev->dev;
	pm_schedule_suspend(dev, RUNTIME_PM_DELAY_TIME);
}

mali_error kbase_device_runtime_init(struct kbase_device *kbdev)
{
	pm_suspend_ignore_children(kbdev->dev, true);
	pm_runtime_enable(kbdev->dev);
	return MALI_ERROR_NONE;
}

void kbase_device_runtime_disable(struct kbase_device *kbdev)
{
	pm_runtime_disable(kbdev->dev);
}

static int pm_callback_runtime_on(kbase_device *kbdev)
{
#ifdef CONFIG_MALI_MIDGARD_DVFS
	struct rk_context *platform = kbdev->platform_context;
#endif
	kbase_platform_power_on(kbdev);

	kbase_platform_clock_on(kbdev);
#ifdef CONFIG_MALI_MIDGARD_DVFS
	if (platform->dvfs_enabled) {
		if (!kbase_platform_dvfs_enable(true,
				p_mali_dvfs_infotbl[MALI_DVFS_STEP - 1].clock))
			return -EPERM;
	} else {
		if (!kbase_platform_dvfs_enable(false, MALI_DVFS_CURRENT_FREQ))
			return -EPERM;
	}
#endif
	return 0;
}

static void pm_callback_runtime_off(struct kbase_device *kbdev)
{
#ifdef CONFIG_MALI_MIDGARD_DVFS
	struct rk_context *platform = kbdev->platform_context;
#endif

	kbase_platform_clock_off(kbdev);
	kbase_platform_power_off(kbdev);
#ifdef CONFIG_MALI_MIDGARD_DVFS
	if (platform->dvfs_enabled) {
		if (!kbase_platform_dvfs_enable(false,
				p_mali_dvfs_infotbl[0].clock))
			dev_err(kbdev->dev, "failed to disable dvfs\n");
	}
#endif
}

static kbase_pm_callback_conf pm_callbacks = {
	.power_on_callback = pm_callback_power_on,
	.power_off_callback = pm_callback_power_off,
#ifdef CONFIG_PM_RUNTIME
	.power_runtime_init_callback = kbase_device_runtime_init,
	.power_runtime_term_callback = kbase_device_runtime_disable,
	.power_runtime_on_callback = pm_callback_runtime_on,
	.power_runtime_off_callback = pm_callback_runtime_off,

#else /* CONFIG_PM_RUNTIME */
	.power_runtime_init_callback = NULL,
	.power_runtime_term_callback = NULL,
	.power_runtime_on_callback = NULL,
	.power_runtime_off_callback = NULL,

#endif /* CONFIG_PM_RUNTIME */
};
#endif

/*
 * Please keep table config_attributes in sync with
 * config_attributes_hw_issue_8408
 */
static kbase_attribute config_attributes[] = {
#ifdef CONFIG_UMP
	{
	 KBASE_CONFIG_ATTR_UMP_DEVICE,
	 KBASE_VE_UMP_DEVICE},
#endif /* CONFIG_UMP */
#ifdef CONFIG_MALI_MIDGARD_RT_PM
	{
	 KBASE_CONFIG_ATTR_POWER_MANAGEMENT_CALLBACKS,
	 (uintptr_t)&pm_callbacks},
#endif
	{
	 KBASE_CONFIG_ATTR_PLATFORM_FUNCS,
	 (uintptr_t) &platform_funcs},

	{
	 KBASE_CONFIG_ATTR_GPU_FREQ_KHZ_MAX,
	 KBASE_VE_GPU_FREQ_KHZ_MAX},

	{
	 KBASE_CONFIG_ATTR_GPU_FREQ_KHZ_MIN,
	 KBASE_VE_GPU_FREQ_KHZ_MIN},
	{
	 KBASE_CONFIG_ATTR_JS_RESET_TIMEOUT_MS,
	 KBASE_VE_JS_RESET_TIMEOUT_MS},
	{
	 KBASE_CONFIG_ATTR_END,
	 0}
};

static kbase_platform_config rk_platform_config = {
	.attributes = config_attributes,
#ifndef CONFIG_OF
	.io_resources = &io_resources
#endif
};

kbase_platform_config *kbase_get_platform_config(void)
{
	return &rk_platform_config;
}

int kbase_platform_early_init(void)
{
	/* Nothing needed at this stage */
	return 0;
}
