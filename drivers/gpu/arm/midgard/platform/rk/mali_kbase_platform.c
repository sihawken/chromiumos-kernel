/*
 * Rockchip SoC Mali-T764 platform-dependent codes
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software FoundatIon.
 */


#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/fb.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/kernel.h>
#include <linux/list.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/pci.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/poll.h>
#include <linux/semaphore.h>
#include <linux/suspend.h>
#include <linux/uaccess.h>

#include <mali_kbase.h>
#include <mali_kbase_config.h>
#include <mali_kbase_defs.h>
#include <mali_kbase_gator.h>
#include <mali_kbase_mem.h>
#include <mali_kbase_mem_linux.h>
#include <mali_kbase_pm.h>
#include <mali_kbase_uku.h>

#include <mali_midg_regmap.h>
#include <platform/rk/mali_kbase_dvfs.h>
#include <platform/rk/mali_kbase_platform.h>



#ifdef CONFIG_MALI_MIDGARD_RT_PM
#define RUNTIME_PM_DELAY_TIME 50
#endif

kbase_platform_funcs_conf platform_funcs;

static int mali_pm_notifier(struct notifier_block *nb,
	unsigned long event, void *cmd)
{
	int err = NOTIFY_OK;

	switch (event) {
	case PM_SUSPEND_PREPARE:
		err = kbase_platform_dvfs_suspend_prepare();
		if (err)
			err = NOTIFY_BAD;
		break;
	case PM_POST_SUSPEND:
		err = kbase_platform_dvfs_post_suspend();
		if (err)
			err = NOTIFY_BAD;
		break;
	default:
		break;
	}
	return err;
}

static struct notifier_block mali_pm_nb = {
	.notifier_call = mali_pm_notifier
};

#ifdef CONFIG_MALI_MIDGARD_RT_PM
static int pm_callback_power_on(struct kbase_device *kbdev)
{
	int result;
	int ret_val;

	struct rk_mali_context *platform = kbdev->platform_context;
	if (platform->mali_power_status)
		return 0;
	if (pm_runtime_status_suspended(kbdev->dev))
		ret_val = 1;
	else
		ret_val = 0;
	result = pm_runtime_resume(kbdev->dev);
	if (result < 0) {
		dev_err(kbdev->dev,
			"pm_runtime_get_sync failed (%d)\n", result);
		return result;
	}
	KBASE_TIMELINE_GPU_POWER(kbdev, 1);
	platform->mali_power_status = true;

	return ret_val;
}

static void pm_callback_power_off(struct kbase_device *kbdev)
{
	struct rk_mali_context *platform = kbdev->platform_context;
	int ret;

	if (!platform->mali_power_status)
		return;
	ret = pm_schedule_suspend(kbdev->dev, RUNTIME_PM_DELAY_TIME);
	if (ret) {
		dev_err(kbdev->dev, "mali power off error (%d)\n", ret);
		return;
	}
	KBASE_TIMELINE_GPU_POWER(kbdev, 0);
	platform->mali_power_status = false;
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

static int pm_callback_runtime_on(struct kbase_device *kbdev)
{
	int ret;

	ret = kbase_platform_clock_on(kbdev);
	if (ret)
		return ret;
	ret = kbase_platform_dvfs_runtime(true);
	if (!ret) {
		dev_err(kbdev->dev, "dvfs runtime on error\n");
		return ret;
	}
	return 0;
}

static void pm_callback_runtime_off(struct kbase_device *kbdev)
{
	int ret;

	kbase_platform_clock_off(kbdev);
	ret = kbase_platform_dvfs_runtime(false);
	if (!ret)
		dev_err(kbdev->dev, "dvfs runtime off error\n");
}

static kbase_pm_callback_conf pm_callbacks = {
	.power_on_callback = pm_callback_power_on,
	.power_off_callback = pm_callback_power_off,
#ifdef CONFIG_PM_RUNTIME
	.power_runtime_init_callback = kbase_device_runtime_init,
	.power_runtime_term_callback = kbase_device_runtime_disable,
	.power_runtime_on_callback = pm_callback_runtime_on,
	.power_runtime_off_callback = pm_callback_runtime_off,
#else				/* CONFIG_PM_RUNTIME */
	.power_runtime_init_callback = NULL,
	.power_runtime_term_callback = NULL,
	.power_runtime_on_callback = NULL,
	.power_runtime_off_callback = NULL,
#endif				/* CONFIG_PM_RUNTIME */
};
#endif

static kbase_attribute config_attributes[] = {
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
#ifdef CONFIG_MALI_DEBUG
/* Use more aggressive scheduling timeouts in
 * debug builds for testing purposes
 */ {
	KBASE_CONFIG_ATTR_JS_SCHEDULING_TICK_NS,
	KBASE_VE_JS_SCHEDULING_TICK_NS_DEBUG},
	{
	KBASE_CONFIG_ATTR_JS_SOFT_STOP_TICKS,
	KBASE_VE_JS_SOFT_STOP_TICKS_DEBUG},
	{
	KBASE_CONFIG_ATTR_JS_HARD_STOP_TICKS_SS,
	KBASE_VE_JS_HARD_STOP_TICKS_SS_DEBUG},
	{
	KBASE_CONFIG_ATTR_JS_HARD_STOP_TICKS_NSS,
	KBASE_VE_JS_HARD_STOP_TICKS_NSS_DEBUG},
	{
	KBASE_CONFIG_ATTR_JS_RESET_TICKS_SS,
	KBASE_VE_JS_RESET_TICKS_SS_DEBUG},
	{
	KBASE_CONFIG_ATTR_JS_RESET_TICKS_NSS,
	KBASE_VE_JS_RESET_TICKS_NSS_DEBUG},
#endif				/* CONFIG_MALI_DEBUG */
	{
	KBASE_CONFIG_ATTR_JS_RESET_TIMEOUT_MS,
	KBASE_VE_JS_RESET_TIMEOUT_MS},
	{
	KBASE_CONFIG_ATTR_END,
	0}
};

static kbase_platform_config rk_platform_config = {
	.attributes = config_attributes,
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

static int kbase_platform_clk_get(struct kbase_device *kbdev)
{
	struct rk_mali_context *platform = kbdev->platform_context;

	platform->sclk = devm_clk_get(kbdev->dev, "sclk_gpu");
	if (IS_ERR(platform->sclk)) {
		platform->sclk = NULL;
		dev_err(kbdev->dev, "failed to get [platform->sclk]\n");
		return PTR_ERR(platform->sclk);
	}
	platform->aclk = devm_clk_get(kbdev->dev, "aclk_gpu");
	if (IS_ERR(platform->aclk)) {
		platform->aclk = NULL;
		platform->sclk = NULL;
		dev_err(kbdev->dev, "failed to get [platform->aclk]\n");
		return PTR_ERR(platform->aclk);
	}

	return 0;
}

static int kbase_platform_power_clock_init(struct kbase_device *kbdev)
{
	int ret;

	ret = kbase_platform_clk_get(kbdev);
	if (ret)
		return ret;
	ret = kbase_platform_clock_on(kbdev);
	if (ret)
		return ret;
	ret = kbase_platform_dvfs_clk_set(kbdev, MALI_T7XX_DEFAULT_CLOCK);
	if (ret) {
		dev_err(kbdev->dev, "mali set clock rate error\n");
		kbase_platform_clock_off(kbdev);
		return ret;
	}
	return 0;
}

static void kbase_platform_power_clock_term(struct kbase_device *kbdev)
{
	pm_callback_power_off(kbdev);
	pm_runtime_disable(kbdev->dev);
	kbase_platform_clock_off(kbdev);
	kbdev->platform_context = NULL;
}

int kbase_platform_clock_on(struct kbase_device *kbdev)
{
	struct rk_mali_context *platform = kbdev->platform_context;
	int ret;

	ret = clk_prepare_enable(platform->sclk);
	if (ret) {
		dev_err(kbdev->dev, "mali enable sclk error\n");
		return ret;
	}
	ret = clk_prepare_enable(platform->aclk);
	if (ret) {
		clk_disable_unprepare(platform->sclk);
		dev_err(kbdev->dev, "mali enable aclk error\n");
		return ret;
	}

	return 0;
}
void kbase_platform_clock_off(struct kbase_device *kbdev)
{
	struct rk_mali_context *platform = kbdev->platform_context;

	clk_disable_unprepare(platform->aclk);
	clk_disable_unprepare(platform->sclk);
}

static mali_bool kbase_platform_init(struct kbase_device *kbdev)
{
	struct rk_mali_context *platform;

	platform = devm_kzalloc(kbdev->dev, sizeof(*platform), GFP_KERNEL);

	if (NULL == platform)
		return MALI_FALSE;

	kbdev->platform_context = platform;

	if (kbase_platform_power_clock_init(kbdev))
		goto platform_init_fail;

	if (register_pm_notifier(&mali_pm_nb))
		goto power_clock_term;

	if (!kbase_platform_dvfs_init(kbdev))
		goto unregister_pm;

	return MALI_TRUE;

power_clock_term:
	kbase_platform_power_clock_term(kbdev);
unregister_pm:
	unregister_pm_notifier(&mali_pm_nb);
platform_init_fail:
	kbdev->platform_context = NULL;
	return MALI_FALSE;
}

static void kbase_platform_term(struct kbase_device *kbdev)
{
	kbase_platform_power_clock_term(kbdev);
	kbase_platform_dvfs_term(kbdev);
	unregister_pm_notifier(&mali_pm_nb);
	kbdev->platform_context = NULL;
}

kbase_platform_funcs_conf platform_funcs = {
	.platform_init_func = kbase_platform_init,
	.platform_term_func = kbase_platform_term,
};
