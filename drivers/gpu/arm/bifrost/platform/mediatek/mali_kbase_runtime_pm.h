/* SPDX-License-Identifier: GPL-2.0 */
/* Copyright 2022 Google LLC. */

#ifndef _MALI_KBASE_RUNTIME_PM_H_
#define _MALI_KBASE_RUNTIME_PM_H_

#include <linux/of_address.h>
#include <linux/pm_domain.h>

#include <mali_kbase.h>
#include <mali_kbase_defs.h>

struct mfg_base {
	struct clk_bulk_data *clks;
	int num_clks;
	void __iomem *g_mfg_base;
	bool is_powered;
	unsigned int reg_timestamp;
	unsigned int top_tsvalueb_en;
};

/**
 * mt_platform_context:		Struct that stores the MediaTek platform specific
 *				private data.
 *
 * @gpu_pd_num:			How many GPU power domains there are.
 * @vgpu_min_volt:		Minimal required voltage for vgpu. (in uV)
 * @vgpu_max_volt:		Maximal acceptable voltage for vgpu. (in uV)
 * @vsram_gpu_min_volt:		Minimal required voltage for vsram-gpu. (in uV)
 * @vsram_gpu_max_volt:		Maximal acceptable voltage for vsram-gpu. (in uV)
 * @min_volt_bias:		Minimal required voltage bias between vgpu and
 *				vsram-gpu. (in uV)
 * @max_volt_bias:		Maximal acceptable voltage bias between vgpu and
 *				vsram-gpu. (in uV)
 *				@min_volt_bias <= vsram - vgpu <= @max_volt_bias
 * @volt_tol:			Voltage tolerance. (uV)
 * @gpu_freq_khz_min:		Minimum frequency GPU will be clocked at. (in kHz)
 * @gpu_freq_khz_max:		Maximum frequency GPU will be clocked at. (in kHz)
 * @auto_suspend_delay:		The delay time to be used for autosuspend. (in ms)
 */
struct mt_platform_context {
	/* Power domain definitions */
	unsigned long gpu_pd_num;
	/* PMIC regulators definitions */
	unsigned long vgpu_min_volt;
	unsigned long vgpu_max_volt;
	unsigned long vsram_gpu_min_volt;
	unsigned long vsram_gpu_max_volt;
	unsigned long min_volt_bias;
	unsigned long max_volt_bias;
	unsigned long volt_tol;
	/* GPU frequency definitions */
	unsigned long gpu_freq_khz_min;
	unsigned long gpu_freq_khz_max;
	/* Autosuspend definitions */
	unsigned long auto_suspend_delay;
	/* MFG definitions */
	struct mfg_base mfg;
};

void voltage_range_check(struct kbase_device *kbdev, unsigned long *volts);
int map_mfg_base(struct mfg_base *mfg, const char *node_name);
void unmap_mfg_base(struct mfg_base *mfg);
void enable_timestamp_register(struct kbase_device *kbdev);

void pm_domain_term(struct kbase_device *kbdev);
void platform_term(struct kbase_device *kbdev);

int kbase_device_runtime_init(struct kbase_device *kbdev);
void kbase_device_runtime_disable(struct kbase_device *kbdev);
int pm_callback_runtime_on(struct kbase_device *kbdev);
void pm_callback_runtime_off(struct kbase_device *kbdev);

#endif /* _MALI_KBASE_RUNTIME_PM_H_ */
