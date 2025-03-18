// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2020 MediaTek Inc.
 */

#include "linux/clk.h"
#include "linux/device.h"
#include "ged_clk_rate_trace.h"
#include "ged_type.h"
#include "mali_kbase_config.h"
#include "mtk_gpufreq.h"

#define KHZ_TO_HZ(KHz) ((KHz) * 1000)

static struct device *ged_dev;
static struct srcu_notifier_head notifier_head;
static unsigned int last_freq_hz;
static struct mutex clk_rate_trace_lock;

static unsigned int get_last_freq(void)
{
	return last_freq_hz;
}

static void update_last_freq(unsigned int freq)
{
	last_freq_hz = freq;
}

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

	last_freq_hz = KHZ_TO_HZ(gpufreq_get_freq_by_idx(
		TARGET_STACK, gpufreq_get_cur_oppidx(TARGET_STACK)));
	if (last_freq_hz == 0)
		return GED_ERROR_FAIL;

	mutex_init(&clk_rate_trace_lock);

	dev_info(ged_dev, "@%s: done", __func__);
	return GED_OK;
}
EXPORT_SYMBOL(ged_clk_rate_trace_init);

void ged_clk_rate_trace_exit(void)
{
	mutex_destroy(&clk_rate_trace_lock);
}
EXPORT_SYMBOL(ged_clk_rate_trace_exit);

void ged_clk_rate_change_notify(void)
{
	struct kbase_gpu_clk_notifier_data data;
	unsigned int old_rate;
	unsigned int new_rate = KHZ_TO_HZ(gpufreq_get_freq_by_idx(
		TARGET_STACK, gpufreq_get_cur_oppidx(TARGET_STACK)));

	mutex_lock(&clk_rate_trace_lock);
	old_rate = get_last_freq();
	if (new_rate != old_rate) {
		data.gpu_clk_handle = ged_get_notifier_handle();
		data.old_rate = old_rate;
		data.new_rate = new_rate;

		srcu_notifier_call_chain(ged_get_notifier_handle(), POST_RATE_CHANGE,
					&data);
		dev_dbg(ged_dev, "@%s: clk change notify", __func__);
	}
	update_last_freq(new_rate);
	mutex_unlock(&clk_rate_trace_lock);
}
EXPORT_SYMBOL(ged_clk_rate_change_notify);
