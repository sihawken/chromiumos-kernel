// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2025 MediaTek Inc.
 * Author: Kyrie Wu <kyrie.wu@mediatek.com>
 */

#include <linux/kthread.h>
#include <linux/module.h>
#include <linux/regulator/consumer.h>
#include <linux/sched/clock.h>

#if IS_ENABLED(CONFIG_MTK_MMDVFS)
#include <soc/mediatek/mmdvfs_v3.h>
#include "mtk-mmdvfs-debug.h"
#endif

#include "mmqos-mtk.h"

#define CREATE_TRACE_POINTS
#include "mmqos_hrt_events.h"

#define MULTIPLY_W_DRAM_WEIGHT(value) ((value) * 6 / 5)
#define MULTIPLY_RATIO(value) ((value) * 1000)
#define DIVIDE_RATIO(value) ((value) / 1000)

static bool disp_report_bw;
static u32 mmqos_log_hrt_level;

enum mmqos_log_hrt_level {
	log_hrt_bw = 0,
};

static int hrt_ftrace_ena;

static void record_hrt_bw(u32 avail_bw)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	struct hrt_record *rec;
	u32 pre_idx, idx;

	rec = &mmqos->hrt->hrt_rec;
	mutex_lock(&rec->lock);
	idx = rec->idx;
	pre_idx = (idx - 1) % RECORD_NUM;
	if (rec->avail_hrt[pre_idx] != avail_bw) {
		rec->time[idx] = sched_clock();
		rec->avail_hrt[idx] = avail_bw;
		rec->idx = (idx + 1) % RECORD_NUM;
	}
	mutex_unlock(&rec->lock);
}

s32 mtk_mmqos_get_avail_hrt_bw(enum hrt_type type)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 i, used_bw = 0;
	u32 result = 0;

	if (!mmqos->hrt)
		return -ENOENT;

	for (i = 0; i < HRT_TYPE_NUM; i++) {
		if (i != type)
			used_bw += (MULTIPLY_RATIO(mmqos->hrt->hrt_bw[i])
				    / mmqos->hrt->hrt_ratio[i]);

		if (hrt_ftrace_ena)
			trace_mmqos__used_hrt_bw(i, mmqos->hrt->hrt_bw[i]);
	}

	result = DIVIDE_RATIO(mmqos->hrt->hrt_total_bw
			      * mmqos->hrt->emi_ratio)
			      - used_bw;

	result = DIVIDE_RATIO(result * mmqos->hrt->hrt_ratio[type]);

	record_hrt_bw(result);

	if (hrt_ftrace_ena) {
		trace_mmqos__avail_hrt_bw(result);
	}

	return result;
}
EXPORT_SYMBOL_GPL(mtk_mmqos_get_avail_hrt_bw);


s32 mtk_mmqos_register_bw_throttle_notifier(struct notifier_block *nb)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();

	if (!nb || !mmqos->hrt)
		return -EINVAL;

	return blocking_notifier_chain_register(&mmqos->hrt->hrt_bw_throttle_notifier,
						nb);
}
EXPORT_SYMBOL_GPL(mtk_mmqos_register_bw_throttle_notifier);

s32 mtk_mmqos_unregister_bw_throttle_notifier(struct notifier_block *nb)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();

	if (!nb || !mmqos->hrt)
		return -EINVAL;

	return blocking_notifier_chain_unregister(&mmqos->hrt->hrt_bw_throttle_notifier,
						  nb);
}
EXPORT_SYMBOL_GPL(mtk_mmqos_unregister_bw_throttle_notifier);

void mtk_mmqos_wait_throttle_done(void)
{
	u32 wait_result;
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();

	if (!mmqos->hrt)
		return;

	if (atomic_read(&mmqos->hrt->lock_count) > 0) {
		wait_result = wait_event_timeout(mmqos->hrt->hrt_wait,
						 atomic_read(&mmqos->hrt->lock_count) == 0,
						 msecs_to_jiffies(200));
	}
}
EXPORT_SYMBOL_GPL(mtk_mmqos_wait_throttle_done);

s32 mtk_mmqos_set_hrt_bw(enum hrt_type type, u32 bw)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();

	if (type >= HRT_TYPE_NUM) {
		pr_notice("%s: wrong type:%d\n", __func__, type);
		return -EINVAL;
	}

	if (!mmqos->hrt)
		return -ENOENT;

	if (mmqos->hrt->hrt_bw[type] != bw) {
		mmqos->hrt->hrt_bw[type] = bw;
		if (mmqos_log_hrt_level & 1 << log_hrt_bw)
			pr_notice("%s: type=%d bw=%d\n", __func__, type, bw);
		if (hrt_ftrace_ena)
			trace_mmqos__total_hrt_bw(type, bw);
	}

	if (unlikely(!disp_report_bw) && type == HRT_DISP) {
		disp_report_bw = true;
#if IS_ENABLED(CONFIG_MTK_MMDEBUG)
		mtk_mmdvfs_debug_release_step0();
#endif
	}

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_mmqos_set_hrt_bw);

s32 mtk_mmqos_get_hrt_ratio(enum hrt_type type)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();

	if (type >= HRT_TYPE_NUM)
		return 1000;

	return mmqos->hrt->hrt_ratio[type];
}
EXPORT_SYMBOL_GPL(mtk_mmqos_get_hrt_ratio);

void mtk_mmqos_init_hrt(struct mmqos_hrt *hrt)
{
	if (!hrt)
		return;

	atomic_set(&hrt->lock_count, 0);
	BLOCKING_INIT_NOTIFIER_HEAD(&hrt->hrt_bw_throttle_notifier);
	mutex_init(&hrt->blocking_lock);
	init_waitqueue_head(&hrt->hrt_wait);
	mutex_init(&hrt->hrt_rec.lock);
}
EXPORT_SYMBOL_GPL(mtk_mmqos_init_hrt);


module_param(mmqos_log_hrt_level, uint, 0644);
MODULE_PARM_DESC(mmqos_log_hrt_level, "mmqos hrt log level");

module_param(hrt_ftrace_ena, uint, 0644);
MODULE_PARM_DESC(hrt_ftrace_ena, "hrt ftrace enable");

MODULE_LICENSE("GPL");
