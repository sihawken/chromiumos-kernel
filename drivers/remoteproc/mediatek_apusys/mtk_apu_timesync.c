// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#include <linux/sched/clock.h>

#include <linux/remoteproc/mediatek_apusys/mtk_apu.h>

static struct workqueue_struct *mtk_apu_ts_workq;
static u64 timesync_stamp;

static void mtk_apu_timesync_work_func(struct work_struct *work)
{
	struct mtk_apu *apu = container_of(work, struct mtk_apu, timesync_work);
	int ret;

	timesync_stamp = sched_clock();
	ret = mtk_apu_ipi_send(apu, MTK_APU_IPI_TIMESYNC, &timesync_stamp, sizeof(u64),
			   0);
	pr_info("%s %d\n", __func__, __LINE__);
}

static void mtk_apu_timesync_handler(void *data, u32 len, void *priv)
{
	struct mtk_apu *apu = (struct mtk_apu *)priv;

	dev_info(apu->dev, "%s timesync request received\n", __func__);
	queue_work(mtk_apu_ts_workq, &apu->timesync_work);
}

int mtk_apu_timesync_init(struct mtk_apu *apu)
{
	int ret;

	mtk_apu_ts_workq = alloc_workqueue("apu_timesync",
				       WQ_UNBOUND | WQ_HIGHPRI, 0);
	if (!mtk_apu_ts_workq) {
		dev_info(apu->dev, "%s: failed to allocate wq for timesync\n",
			 __func__);
		return -ENOMEM;
	}

	INIT_WORK(&apu->timesync_work, mtk_apu_timesync_work_func);

	ret = mtk_apu_ipi_register(apu, MTK_APU_IPI_TIMESYNC, mtk_apu_timesync_handler,
			       apu);
	if (ret) {
		dev_info(apu->dev, "%s: failed to register IPI\n", __func__);
		destroy_workqueue(mtk_apu_ts_workq);
		mtk_apu_ts_workq = NULL;
		return ret;
	}

	pr_info("%s %d\n", __func__, __LINE__);
	return 0;
}

void mtk_apu_timesync_remove(struct mtk_apu *apu)
{
	mtk_apu_ipi_unregister(apu, MTK_APU_IPI_TIMESYNC);

	if (mtk_apu_ts_workq)
		destroy_workqueue(mtk_apu_ts_workq);

	pr_info("%s %d\n", __func__, __LINE__);
}
