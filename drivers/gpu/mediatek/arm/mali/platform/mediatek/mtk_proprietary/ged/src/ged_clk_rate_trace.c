// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2025 MediaTek Inc.
 */

#include "linux/clk.h"
#include "linux/device.h"
#include "linux/spinlock.h"
#include "ged_clk_rate_trace.h"
#include "ged_type.h"
#include "mali_kbase_config.h"
#include "mtk_gpufreq.h"

#define KHZ_TO_HZ(KHz) ((KHz) * 1000)

static struct device *ged_dev;
static struct srcu_notifier_head notifier_head;
static unsigned int last_freq_hz;
static spinlock_t clk_rate_trace_lock;

inline static unsigned int get_last_freq(void)
{
	return last_freq_hz;
}

inline static void update_last_freq(unsigned int freq)
{
	last_freq_hz = freq;
}

unsigned int ged_clk_rate_trace_get_freq(void)
{
	return KHZ_TO_HZ(gpufreq_get_freq_by_idx(
		TARGET_STACK, gpufreq_get_cur_oppidx(TARGET_STACK)));
}
EXPORT_SYMBOL(ged_clk_rate_trace_get_freq);

int ged_clk_rate_trace_notifier_register(void *notifier_handle,
					 struct notifier_block *nb)
{
	if (!notifier_handle || !nb)
		return -EINVAL;

	dev_dbg(ged_dev, "@%s:", __func__);
	return srcu_notifier_chain_register(notifier_handle, nb);
}
EXPORT_SYMBOL(ged_clk_rate_trace_notifier_register);

void ged_clk_rate_trace_notifier_unregister(void *notifier_handle,
					    struct notifier_block *nb)
{
	struct srcu_notifier_head *nh = notifier_handle;

	if (!nh || !nb)
		return;

	dev_dbg(ged_dev, "@%s:", __func__);
	srcu_notifier_chain_unregister(nh, nb);

	if (!nh->head)
		srcu_cleanup_notifier_head(nh);
}
EXPORT_SYMBOL(ged_clk_rate_trace_notifier_unregister);

struct srcu_notifier_head *ged_get_notifier_handle(void)
{
	return &notifier_head;
}
EXPORT_SYMBOL(ged_get_notifier_handle);

int ged_clk_rate_trace_init(struct device *dev)
{
	if (!dev)
		return GED_ERROR_INVALID_PARAMS;

	ged_dev = dev;
	srcu_init_notifier_head(ged_get_notifier_handle());

	last_freq_hz = ged_clk_rate_trace_get_freq();
	if (!last_freq_hz)
		return GED_ERROR_FAIL;

	dev_dbg(ged_dev, "@%s: last_freq_hz:%u", __func__, last_freq_hz);
	spin_lock_init(&clk_rate_trace_lock);

	dev_info(ged_dev, "@%s: done", __func__);
	return GED_OK;
}
EXPORT_SYMBOL(ged_clk_rate_trace_init);

void ged_clk_rate_trace_exit(void)
{
}
EXPORT_SYMBOL(ged_clk_rate_trace_exit);

void ged_clk_rate_change_notify(void)
{
	void *gpu_clk_handle;
	unsigned int old_rate, new_rate;
	unsigned long flags;

	gpu_clk_handle = ged_get_notifier_handle();
	if (!gpu_clk_handle) {
		dev_err(ged_dev, "%s: get gpu clock handle fail", __func__);
		return;
	}

	spin_lock_irqsave(&clk_rate_trace_lock, flags);

	new_rate = ged_clk_rate_trace_get_freq();
	if (!new_rate) {
		spin_unlock_irqrestore(&clk_rate_trace_lock, flags);
		dev_err(ged_dev, "%s: get current frequency fail", __func__);
		return;
	}

	old_rate = get_last_freq();
	if (!old_rate) {
		spin_unlock_irqrestore(&clk_rate_trace_lock, flags);
		dev_err(ged_dev, "%s: get last frequency fail", __func__);
		return;
	}

	if (new_rate != old_rate) {
		struct kbase_gpu_clk_notifier_data data;
		data.gpu_clk_handle = gpu_clk_handle;
		data.old_rate = old_rate;
		data.new_rate = new_rate;

		srcu_notifier_call_chain(gpu_clk_handle, POST_RATE_CHANGE,
					 &data);
		dev_dbg(ged_dev,
			"@%s: clk change notify: new_rate:%u, old_rate:%u",
			__func__, new_rate, old_rate);
	}

	update_last_freq(new_rate);
	spin_unlock_irqrestore(&clk_rate_trace_lock, flags);
}
EXPORT_SYMBOL(ged_clk_rate_change_notify);
