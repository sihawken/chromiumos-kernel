// SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Holmes Chiou <holmes.chiou@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/of_device.h>
#include <linux/module.h>
#include <linux/device.h>
#include <linux/kthread.h> /* thread functions */
#include <linux/pm_runtime.h>
#include <linux/dma-iommu.h>
#include <linux/spinlock.h>
#include <linux/slab.h> /* kzalloc and kfree */

#include <linux/remoteproc.h>
#include <linux/platform_data/mtk_scp.h>
#include "mtk-mdp3-cmdq.h"

#include "mtk_dip-dev.h"
#include "mtk_dip.h"
#include "mtk_dip-core.h"
#include "mtk_dip-v4l2.h"

#define DIP_DEV_NAME		"camera-dip"

#define DIP_COMPOSER_THREAD_TIMEOUT     (16U)
#define DIP_COMPOSING_WQ_TIMEOUT	(16U)
#define DIP_COMPOSING_MAX_NUM		(3)
#define DIP_FLUSHING_WQ_TIMEOUT		(16U)

#define DIP_MAX_ERR_COUNT		(188U)

#define DIP_FRM_SZ		(76 * 1024)
#define DIP_SUB_FRM_SZ		(16 * 1024)
#define DIP_TUNING_SZ		(32 * 1024)
#define DIP_COMP_SZ		(24 * 1024)
#define DIP_FRAMEPARAM_SZ	(4 * 1024)

#define DIP_TUNING_OFFSET	(DIP_SUB_FRM_SZ)
#define DIP_COMP_OFFSET		(DIP_TUNING_OFFSET + DIP_TUNING_SZ)
#define DIP_FRAMEPARAM_OFFSET	(DIP_COMP_OFFSET + DIP_COMP_SZ)

#define DIP_SUB_FRM_DATA_NUM	(32)

#define DIP_SCP_WORKINGBUF_OFFSET	(5 * 1024 * 1024)

#define DIP_GET_ID(x)			(((x) & 0xffff0000) >> 16)

static const struct of_device_id dip_of_ids[] = {
	/* Remider: Add this device node manually in .dtsi */
	{ .compatible = "mediatek,mt8183-dip", },
	{}
};

static void call_mtk_dip_ctx_finish(struct dip_device *dip_dev,
				    struct img_ipi_frameparam *iparam);

static struct img_frameparam *dip_create_framejob(int sequence)
{
	struct dip_frame_job *fjob = NULL;

	fjob = kzalloc(sizeof(*fjob), GFP_ATOMIC);

	if (!fjob)
		return NULL;

	fjob->sequence = sequence;

	return &fjob->fparam;
}

static void dip_free_framejob(struct img_frameparam *fparam)
{
	struct dip_frame_job *fjob = NULL;

	fjob = mtk_dip_fparam_to_job(fparam);

	/* to avoid use after free issue */
	fjob->sequence = -1;

	kfree(fjob);
}

static void dip_enable_ccf_clock(struct dip_device *dip_dev)
{
	int ret;

	ret = pm_runtime_get_sync(dip_dev->larb_dev);
	if (ret < 0)
		dev_err(&dip_dev->pdev->dev, "cannot get smi larb clock\n");

	ret = clk_prepare_enable(dip_dev->dip_clk.DIP_IMG_LARB5);
	if (ret)
		dev_err(&dip_dev->pdev->dev,
			"cannot prepare and enable DIP_IMG_LARB5 clock\n");

	ret = clk_prepare_enable(dip_dev->dip_clk.DIP_IMG_DIP);
	if (ret)
		dev_err(&dip_dev->pdev->dev,
			"cannot prepare and enable DIP_IMG_DIP clock\n");
}

static void dip_disable_ccf_clock(struct dip_device *dip_dev)
{
	clk_disable_unprepare(dip_dev->dip_clk.DIP_IMG_DIP);
	clk_disable_unprepare(dip_dev->dip_clk.DIP_IMG_LARB5);
	pm_runtime_put_sync(dip_dev->larb_dev);
}

static int dip_send(struct platform_device *pdev, enum scp_ipi_id id,
		    void *buf, unsigned int  len, unsigned int wait)
{
	return scp_ipi_send(pdev, id, buf, len, wait);
}

static void call_mtk_dip_ctx_finish(struct dip_device *dip_dev,
				    struct img_ipi_frameparam *iparam)
{
	struct mtk_dip_ctx_finish_param fparam;
	struct mtk_isp_dip_drv_data *drv_data;
	struct mtk_dip_ctx *dev_ctx;
	struct mtk_dip_dev *isp_dev;

	int ctx_id = 0;
	int r = 0;

	if (!dip_dev) {
		pr_err("Can't update buffer status, dip_dev can't be NULL\n");
		return;
	}

	if (!iparam) {
		dev_err(&dip_dev->pdev->dev,
			"%s: iparam can't be NULL\n", __func__);
		return;
	}

	drv_data = dip_dev_to_drv(dip_dev);

	frame_param_ipi_to_ctx(iparam, &fparam);
	ctx_id = MTK_DIP_GET_CTX_ID_FROM_SEQUENCE(fparam.frame_id);

	if (ctx_id == MTK_DIP_CTX_P2_ID_PREVIEW) {
		dev_ctx = &drv_data->isp_preview_dev.ctx;
	} else if (ctx_id == MTK_DIP_CTX_P2_ID_CAPTURE) {
		dev_ctx = &drv_data->isp_capture_dev.ctx;
	} else if (ctx_id == MTK_DIP_CTX_P2_ID_REPROCESS) {
		dev_ctx = &drv_data->isp_reprocess_dev.ctx;
	} else {
		dev_err(&dip_dev->pdev->dev,
			"unknown ctx id: %d\n", ctx_id);
		return;
	}

	isp_dev = mtk_dip_ctx_to_dev(dev_ctx);
	mutex_lock(&isp_dev->lock);
	r = mtk_dip_ctx_core_job_finish(dev_ctx, &fparam);
	mutex_unlock(&isp_dev->lock);

	if (r)
		dev_err(&dip_dev->pdev->dev, "finish op failed: %d\n",
			r);
	dev_dbg(&dip_dev->pdev->dev, "Ready to return buffers: CTX(%d), Frame(%d)\n",
		ctx_id, fparam.frame_id);
}

static void mtk_dip_notify(void *data)
{
	struct dip_device	*dip_dev;
	struct mtk_dip_hw_ctx	*dip_ctx;
	struct img_frameparam	*framejob;
	struct dip_user_id	*user_id;
	struct dip_subframe	*buf, *tmpbuf;
	struct img_ipi_frameparam	*frameparam;
	struct img_ipi_param ipi_param;
	u32 num;
	bool found = false;

	frameparam = (struct img_ipi_frameparam *)data;
	dip_ctx = (struct mtk_dip_hw_ctx *)frameparam->drv_data;
	dip_dev = container_of(dip_ctx, struct dip_device, dip_ctx);
	framejob = container_of(frameparam,
				struct img_frameparam,
				frameparam);

	if (frameparam->state == FRAME_STATE_HW_TIMEOUT) {
		ipi_param.usage = IMG_IPI_DEBUG;
		dip_send(dip_ctx->vpu_pdev, SCP_IPI_DIP,
			 (void *)&ipi_param, sizeof(ipi_param), 0);
		dev_err(&dip_dev->pdev->dev, "frame no(%d) HW timeout\n",
			frameparam->frame_no);
	}

	mutex_lock(&dip_ctx->dip_usedbufferlist.queuelock);
	list_for_each_entry_safe(buf, tmpbuf,
				 &dip_ctx->dip_usedbufferlist.queue,
				 list_entry) {
		if (buf->buffer.pa == frameparam->subfrm_data.pa) {
			list_del(&buf->list_entry);
			dip_ctx->dip_usedbufferlist.queue_cnt--;
			found = true;
			dev_dbg(&dip_dev->pdev->dev,
				"Find used buffer (%x)\n", buf->buffer.pa);
			break;
		}
	}
	mutex_unlock(&dip_ctx->dip_usedbufferlist.queuelock);

	if (!found) {
		dev_err(&dip_dev->pdev->dev,
			"frame_no(%d) buffer(%x) used buffer count(%d)\n",
			frameparam->frame_no, frameparam->subfrm_data.pa,
			dip_ctx->dip_usedbufferlist.queue_cnt);

		frameparam->state = FRAME_STATE_ERROR;

	} else {
		mutex_lock(&dip_ctx->dip_freebufferlist.queuelock);
		list_add_tail(&buf->list_entry,
			      &dip_ctx->dip_freebufferlist.queue);
		dip_ctx->dip_freebufferlist.queue_cnt++;
		mutex_unlock(&dip_ctx->dip_freebufferlist.queuelock);

		frameparam->state = FRAME_STATE_DONE;
	}

	call_mtk_dip_ctx_finish(dip_dev, frameparam);

	found = false;
	mutex_lock(&dip_ctx->dip_useridlist.queuelock);
	list_for_each_entry(user_id,
			    &dip_ctx->dip_useridlist.queue,
			    list_entry) {
		if (DIP_GET_ID(frameparam->index) == user_id->id) {
			user_id->num--;
			dev_dbg(&dip_dev->pdev->dev,
				"user_id(%x) is found, and cnt: %d\n",
				user_id->id, user_id->num);
			found = true;
			break;
		}
	}
	mutex_unlock(&dip_ctx->dip_useridlist.queuelock);
	wake_up(&dip_ctx->flushing_wq);
	dev_dbg(&dip_dev->pdev->dev,
		"frame_no(%d) is finished\n", framejob->frameparam.frame_no);
	dip_free_framejob(framejob);

	num = atomic_dec_return(&dip_ctx->num_running);
	dev_dbg(&dip_dev->pdev->dev, "Running count: %d\n", num);
}

static void mdp_cb_worker(struct work_struct *work)
{
	struct mtk_mdpcb_work *mdpcb_work;

	mdpcb_work = container_of(work, struct mtk_mdpcb_work, frame_work);
	mtk_dip_notify(mdpcb_work->frameparams);
	kfree(mdpcb_work);
}

static struct img_ipi_frameparam *convert_to_fparam(struct cmdq_cb_data *data)
{
	struct device *dev = NULL;
	struct dip_device *dip_dev = NULL;
	struct dip_frame_job *fjob = NULL;
	struct img_ipi_frameparam *ipi_fparam = NULL;

	if (!data) {
		dev_err(dev, "DIP got NULL in cmdq_cb_data,%s\n",
			__func__);
		return NULL;
	}

	if (data->sta != CMDQ_CB_NORMAL) {
		dev_warn(dev, "DIP got CMDQ CB (%d) without CMDQ_CB_NORMAL\n",
			 data->sta);
	}

	if (!data->data) {
		dev_err(dev, "DIP got NULL data in cmdq_cb_data,%s\n",
			__func__);
		return NULL;
	}

	fjob = mtk_dip_ipi_fparam_to_job(data->data);

	if (fjob->sequence == -1) {
		dev_err(dev, "Invalid cmdq_cb_data(%llx)\n",
			(unsigned long long)data);
		ipi_fparam = NULL;
	} else {
		ipi_fparam = &fjob->fparam.frameparam;
		dip_dev = dip_hw_ctx_to_dev((void *)ipi_fparam->drv_data);
		dev = &dip_dev->pdev->dev;
	}

	dev_dbg(dev, "framejob(0x%llx,seq:%d):\n",
		(unsigned long long)fjob, fjob->sequence);
	dev_dbg(dev, "idx(%d),no(%d),s(%d),n_in(%d),n_out(%d),drv(%llx)\n",
		fjob->fparam.frameparam.index,
		fjob->fparam.frameparam.frame_no,
		fjob->fparam.frameparam.state,
		fjob->fparam.frameparam.num_inputs,
		fjob->fparam.frameparam.num_outputs,
		(unsigned long long)fjob->fparam.frameparam.drv_data
	);

	return ipi_fparam;
}

/* Maybe in IRQ context of cmdq */
void dip_mdp_cb_func(struct cmdq_cb_data data)
{
	struct img_ipi_frameparam *frameparam;
	struct mtk_dip_hw_ctx *dip_ctx;
	struct mtk_mdpcb_work *mdpcb_work;

	frameparam = convert_to_fparam(&data);

	if (!frameparam) {
		dev_err(NULL, "%s return due to invalid cmdq_cb_data(%llx)",
			__func__, &data);
		return;
	}

	dip_ctx = (struct mtk_dip_hw_ctx *)frameparam->drv_data;

	mdpcb_work = kzalloc(sizeof(*mdpcb_work), GFP_ATOMIC);
	WARN_ONCE(!mdpcb_work, "frame_no(%d) is lost", frameparam->frame_no);
	if (!mdpcb_work)
		return;

	INIT_WORK(&mdpcb_work->frame_work, mdp_cb_worker);
	mdpcb_work->frameparams = frameparam;
	if (data.sta != CMDQ_CB_NORMAL)
		mdpcb_work->frameparams->state = FRAME_STATE_HW_TIMEOUT;

	queue_work(dip_ctx->mdpcb_workqueue, &mdpcb_work->frame_work);
}

static void dip_vpu_handler(void *data, unsigned int len, void *priv)
{
	struct img_frameparam *framejob;
	struct img_ipi_frameparam *frameparam;
	struct mtk_dip_hw_ctx *dip_ctx;
	struct dip_device *dip_dev;
	struct img_ipi_param *ipi_param;
	unsigned long flags;
	u32 num;

	WARN_ONCE(!data, "%s is failed due to NULL data\n", __func__);
	if (!data)
		return;

	ipi_param = (struct img_ipi_param *)data;
	frameparam = (struct img_ipi_frameparam *)ipi_param->frm_param.va;

	framejob = dip_create_framejob(frameparam->index);
	WARN_ONCE(!framejob, "frame_no(%d) is lost", frameparam->frame_no);
	if (!framejob)
		return;

	dip_ctx = (struct mtk_dip_hw_ctx *)frameparam->drv_data;
	dip_dev = container_of(dip_ctx, struct dip_device, dip_ctx);

	wake_up(&dip_ctx->composing_wq);
	memcpy(&framejob->frameparam, frameparam, sizeof(framejob->frameparam));
	num = atomic_dec_return(&dip_ctx->num_composing);

	spin_lock_irqsave(&dip_ctx->dip_gcejoblist.queuelock, flags);
	list_add_tail(&framejob->list_entry, &dip_ctx->dip_gcejoblist.queue);
	dip_ctx->dip_gcejoblist.queue_cnt++;
	spin_unlock_irqrestore(&dip_ctx->dip_gcejoblist.queuelock, flags);

	dev_dbg(&dip_dev->pdev->dev,
		"frame_no(%d) is back, composing num: %d\n",
		frameparam->frame_no, num);

	wake_up(&dip_ctx->dip_runner_thread.wq);
}

static int dip_runner_func(void *data)
{
	struct img_frameparam	*framejob;
	struct mtk_dip_hw_ctx	*dip_ctx;
	struct dip_device	*dip_dev;
	struct dip_user_id	*user_id;
	unsigned long		flags;
	bool			found;
	u32			queuecnt, num;
	int			ret;

	dip_ctx = (struct mtk_dip_hw_ctx *)data;
	dip_dev = container_of(dip_ctx, struct dip_device, dip_ctx);

	while (1) {
		spin_lock_irqsave(&dip_ctx->dip_gcejoblist.queuelock, flags);
		queuecnt = dip_ctx->dip_gcejoblist.queue_cnt;
		spin_unlock_irqrestore(&dip_ctx->dip_gcejoblist.queuelock,
				       flags);

		ret = wait_event_interruptible_timeout
			(dip_ctx->dip_runner_thread.wq,
			 queuecnt || kthread_should_stop(),
			 msecs_to_jiffies(DIP_COMPOSER_THREAD_TIMEOUT));

		if (kthread_should_stop())
			break;

		if (ret == 0) {
			/* Timeout */
			ret = -ETIME;
		} else if (ret == -ERESTARTSYS) {
			dev_err(&dip_dev->pdev->dev,
				"interrupted by a signal!\n");
		}

		if (queuecnt > 0) {
			spin_lock_irqsave(&dip_ctx->dip_gcejoblist.queuelock,
					  flags);
			framejob = list_first_entry
				(&dip_ctx->dip_gcejoblist.queue,
				 struct img_frameparam, list_entry);

			dip_ctx->dip_gcejoblist.queue_cnt--;
			list_del(&framejob->list_entry);
			spin_unlock_irqrestore
				(&dip_ctx->dip_gcejoblist.queuelock, flags);

			found = false;
			mutex_lock(&dip_ctx->dip_useridlist.queuelock);
			list_for_each_entry(user_id,
					    &dip_ctx->dip_useridlist.queue,
					    list_entry) {
				if (DIP_GET_ID(framejob->frameparam.index) ==
					user_id->id) {
					found = true;
					break;
				}
			}
			mutex_unlock(&dip_ctx->dip_useridlist.queuelock);

			if (!found) {
				dev_err(&dip_dev->pdev->dev,
					"frame_no(%d) index: %x is abnormal\n",
					framejob->frameparam.frame_no,
					framejob->frameparam.index);
				/* Due to error index, DIP driver could NOT  */
				/* notify the V4L2 common driver to  */
				/* return buffer */
				dip_free_framejob(framejob);
				continue;
			}

			mutex_lock(&dip_ctx->dip_useridlist.queuelock);
			if (user_id->state == DIP_STATE_STREAMOFF) {
				mutex_unlock
					(&dip_ctx->dip_useridlist.queuelock);

				framejob->frameparam.state =
					FRAME_STATE_STREAMOFF;
				call_mtk_dip_ctx_finish(dip_dev,
							&framejob->frameparam);
				mutex_lock(&dip_ctx->dip_useridlist.queuelock);
				user_id->num--;
				mutex_unlock
					(&dip_ctx->dip_useridlist.queuelock);

				dev_dbg(&dip_dev->pdev->dev,
					"user_id(%x) streamoff, current num:%d, frame_no(%d) flushed\n",
					user_id->id, user_id->num,
					framejob->frameparam.frame_no);

				dip_free_framejob(framejob);
				continue;
			}
			mutex_unlock(&dip_ctx->dip_useridlist.queuelock);

			dev_dbg(&dip_dev->pdev->dev,
				"MDP Run frame_no(%d) and the rest joblist count: %d\n",
				framejob->frameparam.frame_no,
				dip_ctx->dip_gcejoblist.queue_cnt);

			/* Call MDP/GCE API to do HW excecution
			 * Pass the framejob to MDP driver
			 */
			framejob->frameparam.state = FRAME_STATE_COMPOSING;

			mdp_cmdq_sendtask
				(dip_ctx->mdp_pdev,
				 (struct img_config *)
					framejob->frameparam.config_data.va,
				 &framejob->frameparam, NULL, false,
				 dip_mdp_cb_func,
				 (void *)&framejob->frameparam);

			num = atomic_inc_return(&dip_ctx->num_running);
			dev_dbg(&dip_dev->pdev->dev,
				"MDP Running num: %d\n", num);
		}

	};
	dev_dbg(&dip_dev->pdev->dev,
		"Runner thread terminated\n");

	return 0;
}

static void dip_submit_worker(struct work_struct *work)
{
	struct mtk_dip_submit_work *dip_submit_work =
		container_of(work, struct mtk_dip_submit_work, frame_work);

	struct mtk_dip_hw_ctx  *dip_ctx = dip_submit_work->dip_ctx;
	struct mtk_dip_work *dip_work;
	struct dip_device *dip_dev;
	struct dip_subframe *buf;
	struct img_ipi_param ipi_param;
	u32 len, num;
	int ret;

	dip_dev = container_of(dip_ctx, struct dip_device, dip_ctx);

	dev_dbg(&dip_dev->pdev->dev, "%s: work(%p)start\n",
		__func__, dip_submit_work);

	num  = atomic_read(&dip_ctx->num_composing);

	mutex_lock(&dip_ctx->dip_worklist.queuelock);
	dip_work = list_first_entry(&dip_ctx->dip_worklist.queue,
				    struct mtk_dip_work, list_entry);
	mutex_unlock(&dip_ctx->dip_worklist.queuelock);

	mutex_lock(&dip_ctx->dip_useridlist.queuelock);
	if (dip_work->user_id->state == DIP_STATE_STREAMOFF) {
		mutex_unlock(&dip_ctx->dip_useridlist.queuelock);

		dip_work->frameparams.state = FRAME_STATE_STREAMOFF;
		call_mtk_dip_ctx_finish(dip_dev, &dip_work->frameparams);

		mutex_lock(&dip_ctx->dip_useridlist.queuelock);
		dip_work->user_id->num--;
		dev_dbg(&dip_dev->pdev->dev,
			"user_id(%x) is streamoff and num: %d, frame_no(%d) index: %x\n",
			dip_work->user_id->id, dip_work->user_id->num,
			dip_work->frameparams.frame_no,
			dip_work->frameparams.index);
		mutex_unlock(&dip_ctx->dip_useridlist.queuelock);

		goto free_work_list;
	}
	mutex_unlock(&dip_ctx->dip_useridlist.queuelock);

	while (num >= DIP_COMPOSING_MAX_NUM) {
		ret = wait_event_interruptible_timeout
			(dip_ctx->composing_wq,
			 (num < DIP_COMPOSING_MAX_NUM),
			 msecs_to_jiffies(DIP_COMPOSING_WQ_TIMEOUT));

		if (ret == -ERESTARTSYS)
			dev_err(&dip_dev->pdev->dev,
				"interrupted by a signal!\n");
		else if (ret == 0)
			dev_dbg(&dip_dev->pdev->dev,
				"timeout frame_no(%d), num: %d\n",
				dip_work->frameparams.frame_no, num);
		else
			dev_dbg(&dip_dev->pdev->dev,
				"wakeup frame_no(%d), num: %d\n",
				dip_work->frameparams.frame_no, num);

		num = atomic_read(&dip_ctx->num_composing);
	};

	mutex_lock(&dip_ctx->dip_freebufferlist.queuelock);
	if (list_empty(&dip_ctx->dip_freebufferlist.queue)) {
		mutex_unlock(&dip_ctx->dip_freebufferlist.queuelock);

		dev_err(&dip_dev->pdev->dev,
			"frame_no(%d) index: %x no free buffer: %d\n",
			dip_work->frameparams.frame_no,
			dip_work->frameparams.index,
			dip_ctx->dip_freebufferlist.queue_cnt);

		/* Call callback to notify V4L2 common framework
		 * for failure of enqueue
		 */
		dip_work->frameparams.state = FRAME_STATE_ERROR;
		call_mtk_dip_ctx_finish(dip_dev, &dip_work->frameparams);

		mutex_lock(&dip_ctx->dip_useridlist.queuelock);
		dip_work->user_id->num--;
		mutex_unlock(&dip_ctx->dip_useridlist.queuelock);

		goto free_work_list;
	}

	buf = list_first_entry(&dip_ctx->dip_freebufferlist.queue,
			       struct dip_subframe,
			       list_entry);
	list_del(&buf->list_entry);
	dip_ctx->dip_freebufferlist.queue_cnt--;
	mutex_unlock(&dip_ctx->dip_freebufferlist.queuelock);

	mutex_lock(&dip_ctx->dip_usedbufferlist.queuelock);
	list_add_tail(&buf->list_entry, &dip_ctx->dip_usedbufferlist.queue);
	dip_ctx->dip_usedbufferlist.queue_cnt++;
	mutex_unlock(&dip_ctx->dip_usedbufferlist.queuelock);

	memcpy(&dip_work->frameparams.subfrm_data,
	       &buf->buffer, sizeof(buf->buffer));

	memset((char *)buf->buffer.va, 0, DIP_SUB_FRM_SZ);

	memcpy(&dip_work->frameparams.config_data,
	       &buf->config_data, sizeof(buf->config_data));

	memset((char *)buf->config_data.va, 0, DIP_COMP_SZ);

	if (dip_work->frameparams.tuning_data.pa == 0) {
		dev_dbg(&dip_dev->pdev->dev,
			"frame_no(%d) has no tuning_data\n",
			dip_work->frameparams.frame_no);

		memcpy(&dip_work->frameparams.tuning_data,
		       &buf->tuning_buf, sizeof(buf->tuning_buf));

		memset((char *)buf->tuning_buf.va, 0, DIP_TUNING_SZ);
		/* When user enqueued without tuning buffer,
		 * it would use driver internal buffer.
		 * So, tuning_data.va should be 0
		 */
		dip_work->frameparams.tuning_data.va = 0;
	}

	dip_work->frameparams.drv_data = (u64)dip_ctx;
	dip_work->frameparams.state = FRAME_STATE_COMPOSING;

	dip_work->frameparams.self_data.va = buf->frameparam.va;
	dip_work->frameparams.self_data.pa = buf->frameparam.pa;

	memcpy((void *)buf->frameparam.va, &dip_work->frameparams,
	       sizeof(dip_work->frameparams));

	ipi_param.usage = IMG_IPI_FRAME;
	ipi_param.frm_param.va = buf->frameparam.va;
	ipi_param.frm_param.pa = buf->frameparam.pa;
	ret = dip_send(dip_ctx->vpu_pdev, SCP_IPI_DIP,
		       (void *)&ipi_param, sizeof(ipi_param), 0);

	if (ret)
		dev_dbg(&dip_dev->pdev->dev, "%s: send SCP_IPI_DIP_FRAME failed %d\n",
			__func__, ret);

	num = atomic_inc_return(&dip_ctx->num_composing);

free_work_list:

	mutex_lock(&dip_ctx->dip_worklist.queuelock);
	list_del(&dip_work->list_entry);
	dip_ctx->dip_worklist.queue_cnt--;
	len = dip_ctx->dip_worklist.queue_cnt;
	mutex_unlock(&dip_ctx->dip_worklist.queuelock);

	dev_dbg(&dip_dev->pdev->dev,
		"frame_no(%d) index: %x, worklist count: %d, composing num: %d\n",
		dip_work->frameparams.frame_no, dip_work->frameparams.index,
		len, num);

	kfree(dip_work);
	kfree(work);
}

static void dip_setclock(struct dip_device *dip_dev, bool enable)
{
	if (enable) {
		dev_dbg(&dip_dev->pdev->dev, "CCF:prepare_enable clk\n");
		dip_enable_ccf_clock(dip_dev);
	} else {
		dev_dbg(&dip_dev->pdev->dev, "CCF:disable_unprepare clk\n");
		dip_disable_ccf_clock(dip_dev);
	}
}

int dip_open_context(struct dip_device *dip_dev)
{
	u32 i;
	phys_addr_t scp_mem_pa;
	u64 scp_mem_va;
	int ret = 0;
	struct mtk_dip_hw_ctx *dip_ctx;

	dip_ctx = &dip_dev->dip_ctx;

	dip_ctx->mdp_pdev = mdp_get_plat_device(dip_dev->pdev);
	if (!dip_ctx->mdp_pdev) {
		dev_dbg(&dip_dev->pdev->dev, "Failed to get MDP device\n");
		return -EINVAL;
	}

	init_waitqueue_head(&dip_ctx->dip_runner_thread.wq);

	/*  All lists in DIP initialization */
	INIT_LIST_HEAD(&dip_ctx->dip_gcejoblist.queue);
	spin_lock_init(&dip_ctx->dip_gcejoblist.queuelock);
	dip_ctx->dip_gcejoblist.queue_cnt = 0;

	INIT_LIST_HEAD(&dip_ctx->dip_freebufferlist.queue);
	mutex_init(&dip_ctx->dip_freebufferlist.queuelock);
	dip_ctx->dip_freebufferlist.queue_cnt = 0;

	INIT_LIST_HEAD(&dip_ctx->dip_usedbufferlist.queue);
	mutex_init(&dip_ctx->dip_usedbufferlist.queuelock);
	dip_ctx->dip_usedbufferlist.queue_cnt = 0;

	dip_ctx->mdpcb_workqueue =
		create_singlethread_workqueue("mdp_callback");
	if (!dip_ctx->mdpcb_workqueue) {
		dev_err(&dip_dev->pdev->dev,
			"unable to alloc mdpcb workqueue\n");
		ret = -ENOMEM;
		goto err_alloc_mdpcb_wq;
	}

	dip_ctx->composer_wq =
		create_singlethread_workqueue("dip_composer");
	if (!dip_ctx->composer_wq) {
		dev_err(&dip_dev->pdev->dev,
			"unable to alloc composer workqueue\n");
		ret = -ENOMEM;
		goto err_alloc_composer_wq;
	}
	init_waitqueue_head(&dip_ctx->composing_wq);
	init_waitqueue_head(&dip_ctx->flushing_wq);

	INIT_LIST_HEAD(&dip_ctx->dip_worklist.queue);
	mutex_init(&dip_ctx->dip_worklist.queuelock);
	dip_ctx->dip_worklist.queue_cnt = 0;

	INIT_LIST_HEAD(&dip_ctx->dip_useridlist.queue);
	mutex_init(&dip_ctx->dip_useridlist.queuelock);
	dip_ctx->dip_useridlist.queue_cnt = 0;

	dip_ctx->dip_runner_thread.thread =
		kthread_run(dip_runner_func, (void *)dip_ctx, "dip_runner");

	if (IS_ERR(dip_ctx->dip_runner_thread.thread)) {
		dev_err(&dip_dev->pdev->dev, "unable to alloc workqueue\n");
		ret = PTR_ERR(dip_ctx->dip_runner_thread.thread);
		dip_ctx->dip_runner_thread.thread = NULL;
		goto err_create_thread;
	}

	scp_mem_va = scp_get_reserve_mem_virt(SCP_DIP_MEM_ID);
	scp_mem_pa = scp_get_reserve_mem_phys(SCP_DIP_MEM_ID);
	dip_ctx->scp_workingbuf_addr = scp_mem_pa + DIP_SCP_WORKINGBUF_OFFSET;
	dev_dbg(&dip_dev->pdev->dev,
		"scp_mem_va: %llx, pa: %llx\n", scp_mem_va, (u64)scp_mem_pa);

	scp_ipi_register(dip_ctx->vpu_pdev, SCP_IPI_DIP, dip_vpu_handler, NULL);

	for (i = 0; i < DIP_SUB_FRM_DATA_NUM; i++) {
		u32 size_align;
		struct dip_subframe *buf;
		struct sg_table *sgt;
		struct page **pages;
		u32 npages, j;

		buf = kzalloc(sizeof(*buf), GFP_KERNEL);
		if (!buf) {
			ret = -ENOMEM;
			goto err_create_thread;
		}

		/* Total: 0 ~ 72 KB
		 * SubFrame: 0 ~ 16 KB
		 */
		buf->buffer.pa = scp_mem_pa + i * DIP_FRM_SZ;
		buf->buffer.va = scp_mem_va + i * DIP_FRM_SZ;

		/* Tuning: 16 ~ 48 KB */
		buf->tuning_buf.pa = buf->buffer.pa + DIP_TUNING_OFFSET;
		buf->tuning_buf.va = buf->buffer.va + DIP_TUNING_OFFSET;

		/* Config_data: 48 ~ 72 KB */
		buf->config_data.pa = buf->buffer.pa + DIP_COMP_OFFSET;
		buf->config_data.va = buf->buffer.va + DIP_COMP_OFFSET;

		/* Frame parameters: 72 ~ 76 KB */
		buf->frameparam.pa = buf->buffer.pa + DIP_FRAMEPARAM_OFFSET;
		buf->frameparam.va = buf->buffer.va + DIP_FRAMEPARAM_OFFSET;

		/* get iova */
		npages = (DIP_SUB_FRM_SZ + DIP_TUNING_SZ) >> PAGE_SHIFT;
		pages = kmalloc_array(npages,
				      sizeof(struct page *),
				      GFP_KERNEL);
		if (!pages) {
			kfree(buf);
			ret = -ENOMEM;
			goto err_create_thread;
		}

		sgt = &buf->table;
		for (j = 0; j < npages; j++)
			pages[j] =
				phys_to_page(buf->buffer.pa + j * PAGE_SIZE);

		size_align = round_up(DIP_SUB_FRM_SZ + DIP_TUNING_SZ,
				      PAGE_SIZE);
		ret = sg_alloc_table_from_pages(sgt, pages, npages,
						0, size_align, GFP_KERNEL);
		if (ret < 0) {
			dev_err(&dip_dev->pdev->dev,
				"failed to get sgt from pages.\n");
			ret = -ENOMEM;
			kfree(pages);
			kfree(buf);
			goto err_create_thread;
		}

		dma_map_sg_attrs(&dip_dev->pdev->dev, sgt->sgl, sgt->nents,
				 DMA_BIDIRECTIONAL, DMA_ATTR_SKIP_CPU_SYNC);
		buf->buffer.iova = sg_dma_address(buf->table.sgl);
		buf->tuning_buf.iova = buf->buffer.iova +
			DIP_TUNING_OFFSET;

		dev_dbg(&dip_dev->pdev->dev,
			"buf pa (%d): %x, %x\n", i,
			buf->buffer.pa,
			buf->buffer.iova);

		dev_dbg(&dip_dev->pdev->dev,
			"config_data pa (%d): %x, %llx\n", i,
			buf->config_data.pa,
			buf->config_data.va);

		dev_dbg(&dip_dev->pdev->dev,
			"tuning_buf pa (%d): %x, %x\n", i,
			buf->tuning_buf.pa,
			buf->tuning_buf.iova);

		dev_dbg(&dip_dev->pdev->dev,
			"frameparam pa (%d): %x, %llx\n", i,
			buf->frameparam.pa,
			buf->frameparam.va);

		list_add_tail(&buf->list_entry,
			      &dip_ctx->dip_freebufferlist.queue);
		dip_ctx->dip_freebufferlist.queue_cnt++;
		kfree(pages);
	}

	atomic_set(&dip_ctx->dip_state, DIP_STATE_OPENED);
	return 0;

err_create_thread:
	mutex_destroy(&dip_ctx->dip_useridlist.queuelock);
	mutex_destroy(&dip_ctx->dip_worklist.queuelock);
	mutex_destroy(&dip_ctx->dip_usedbufferlist.queuelock);
	mutex_destroy(&dip_ctx->dip_freebufferlist.queuelock);

err_alloc_composer_wq:
	destroy_workqueue(dip_ctx->composer_wq);

err_alloc_mdpcb_wq:
	destroy_workqueue(dip_ctx->mdpcb_workqueue);

	return ret;
}

int dip_release_context(struct dip_device *dip_dev)
{
	u32 i = 0;
	struct dip_subframe *buf, *tmpbuf;
	struct mtk_dip_work *dip_work, *tmp_work;
	struct dip_user_id  *dip_userid, *tmp_id;
	struct mtk_dip_hw_ctx *dip_ctx;

	dip_ctx = &dip_dev->dip_ctx;
	dev_dbg(&dip_dev->pdev->dev, "composer work queue = %d\n",
		dip_ctx->dip_worklist.queue_cnt);

	list_for_each_entry_safe(dip_work, tmp_work,
				 &dip_ctx->dip_worklist.queue,
				 list_entry) {
		list_del(&dip_work->list_entry);
		dev_dbg(&dip_dev->pdev->dev, "dip work frame no: %d\n",
			dip_work->frameparams.frame_no);
		kfree(dip_work);
		dip_ctx->dip_worklist.queue_cnt--;
	}

	if (dip_ctx->dip_worklist.queue_cnt != 0)
		dev_dbg(&dip_dev->pdev->dev,
			"dip_worklist is not empty (%d)\n",
			dip_ctx->dip_worklist.queue_cnt);

	list_for_each_entry_safe(dip_userid, tmp_id,
				 &dip_ctx->dip_useridlist.queue,
				 list_entry) {
		list_del(&dip_userid->list_entry);
		dev_dbg(&dip_dev->pdev->dev, "dip user id: %x\n",
			dip_userid->id);
		kfree(dip_userid);
		dip_ctx->dip_useridlist.queue_cnt--;
	}

	if (dip_ctx->dip_useridlist.queue_cnt != 0)
		dev_dbg(&dip_dev->pdev->dev,
			"dip_useridlist is not empty (%d)\n",
			dip_ctx->dip_useridlist.queue_cnt);

	flush_workqueue(dip_ctx->mdpcb_workqueue);
	destroy_workqueue(dip_ctx->mdpcb_workqueue);
	dip_ctx->mdpcb_workqueue = NULL;

	flush_workqueue(dip_ctx->composer_wq);
	destroy_workqueue(dip_ctx->composer_wq);
	dip_ctx->composer_wq = NULL;

	atomic_set(&dip_ctx->num_composing, 0);
	atomic_set(&dip_ctx->num_running, 0);

	kthread_stop(dip_ctx->dip_runner_thread.thread);
	dip_ctx->dip_runner_thread.thread = NULL;

	atomic_set(&dip_ctx->dip_user_cnt, 0);
	atomic_set(&dip_ctx->dip_stream_cnt, 0);
	atomic_set(&dip_ctx->dip_enque_cnt, 0);
	atomic_set(&dip_ctx->dip_state, 0);

	/* All the buffer should be in the freebufferlist when release */
	list_for_each_entry_safe(buf, tmpbuf,
				 &dip_ctx->dip_freebufferlist.queue,
				 list_entry) {
		struct sg_table *sgt = &buf->table;

		dev_dbg(&dip_dev->pdev->dev,
			"buf pa (%d): %x\n", i, buf->buffer.pa);
		dip_ctx->dip_freebufferlist.queue_cnt--;
		dma_unmap_sg_attrs(&dip_dev->pdev->dev, sgt->sgl,
				   sgt->orig_nents,
				   DMA_BIDIRECTIONAL, DMA_ATTR_SKIP_CPU_SYNC);
		sg_free_table(sgt);
		list_del(&buf->list_entry);
		kfree(buf);
		buf = NULL;
		i++;
	}

	if (dip_ctx->dip_freebufferlist.queue_cnt != 0 &&
	    i != DIP_SUB_FRM_DATA_NUM)
		dev_err(&dip_dev->pdev->dev,
			"dip_freebufferlist is not empty (%d/%d)\n",
			dip_ctx->dip_freebufferlist.queue_cnt, i);

	mutex_destroy(&dip_ctx->dip_useridlist.queuelock);
	mutex_destroy(&dip_ctx->dip_worklist.queuelock);
	mutex_destroy(&dip_ctx->dip_usedbufferlist.queuelock);
	mutex_destroy(&dip_ctx->dip_freebufferlist.queuelock);

	return 0;
}

static int mtk_dip_flush_by_id(struct platform_device *pdev,
			       u16 id,
			       struct dip_user_id *user_id)
{
	struct mtk_dip_hw_ctx	*dip_ctx;
	struct dip_device	*dip_dev;

	u32			num, err_cnt;
	int			ret;

	dip_dev = get_dip_device(&pdev->dev);
	dip_ctx = &dip_dev->dip_ctx;

	err_cnt = 0;
	do {
		mutex_lock(&dip_ctx->dip_useridlist.queuelock);
		num = user_id->num;
		mutex_unlock(&dip_ctx->dip_useridlist.queuelock);

		ret = wait_event_interruptible_timeout
			(dip_ctx->flushing_wq,
			 (num == 0),
			 msecs_to_jiffies(DIP_FLUSHING_WQ_TIMEOUT));

		if (ret == -ERESTARTSYS)
			dev_err(&dip_dev->pdev->dev,
				"interrupted by a signal! num: %d\n", num);
		else if (ret == 0)
			dev_dbg(&dip_dev->pdev->dev,
				"timeout num: %d\n", num);
		else
			dev_dbg(&dip_dev->pdev->dev,
				"wakeup  num: %d\n", num);

		err_cnt++;

		if (num > 0 && err_cnt >= DIP_MAX_ERR_COUNT) {
			dev_err(&dip_dev->pdev->dev,
				"Flushing is aborted num: %d, err_cnt: %d\n",
				num, err_cnt);
			return -EINVAL;
		}

	} while (num > 0);

	dev_dbg(&dip_dev->pdev->dev, "Flushing is done num: %d\n", num);
	return 0;
}

int mtk_dip_open(struct platform_device *pdev)
{
	int ret = 0;
	s32 usercount;
	struct dip_device *dip_dev;
	struct mtk_dip_hw_ctx *dip_ctx;
	struct img_ipi_param ipi_param;
	phandle rproc_phandle;

	if (!pdev) {
		dev_err(&dip_dev->pdev->dev, "platform device is NULL\n");
		return -EINVAL;
	}

	dip_dev = get_dip_device(&pdev->dev);
	dip_ctx = &dip_dev->dip_ctx;
	dev_dbg(&dip_dev->pdev->dev, "open dip_dev = 0x%p\n", dip_dev);

	usercount = atomic_inc_return(&dip_dev->dip_ctx.dip_user_cnt);

	if (usercount == 1) {
		struct img_ipi_frameparam frameparam;

		dip_ctx->vpu_pdev = scp_get_pdev(dip_dev->pdev);
		if (!dip_ctx->vpu_pdev) {
			dev_err(&dip_dev->pdev->dev,
				"Failed to get VPU device\n");
			return -EINVAL;
		}

		if (of_property_read_u32(pdev->dev.of_node, "mediatek,scp",
					 &rproc_phandle)) {
			dev_err(&dip_dev->pdev->dev,
				"Could not get scp device\n");
			return  -EINVAL;
		}

		dip_ctx->rproc_handle = rproc_get_by_phandle(rproc_phandle);

		if (!dip_ctx->rproc_handle) {
			dev_err(&dip_dev->pdev->dev,
				"Could not get DIP's rproc_handle\n");
			return  -EINVAL;
		}

		dev_info(&pdev->dev, "DIP rproc_phandle: %llx",
			 (unsigned long long)dip_ctx->rproc_handle);

		ret = rproc_boot(dip_ctx->rproc_handle);

		if (ret < 0) {
			/*
			 * Return 0 if downloading firmware successfully,
			 * otherwise it is failed
			 */
			dev_err(&dip_dev->pdev->dev,
				"rproc_boot failed: %d", ret);
			return -EINVAL;
		}

		/* Enable clock */
		dip_setclock(dip_dev, true);

		/* DIP HW INIT */
		memset(&frameparam, 0, sizeof(frameparam));
		/* SCP only support 32bits address */
		frameparam.drv_data = (u64)dip_ctx;
		frameparam.state = FRAME_STATE_INIT;
		ipi_param.usage = IMG_IPI_INIT;
		dip_send(dip_ctx->vpu_pdev, SCP_IPI_DIP,
			 (void *)&ipi_param, sizeof(ipi_param), 0);
		ret = dip_open_context(dip_dev);
	}

	dev_dbg(&dip_dev->pdev->dev, "usercount = %d\n", usercount);
	return ret;
}
EXPORT_SYMBOL(mtk_dip_open);

int mtk_dip_release(struct platform_device *pdev)
{
	int ret = 0;
	struct dip_device *dip_dev;

	if (!pdev) {
		dev_err(&dip_dev->pdev->dev, "platform device is NULL\n");
		return -EINVAL;
	}

	dip_dev = get_dip_device(&pdev->dev);

	dev_dbg(&dip_dev->pdev->dev, "release dip_dev = 0x%p\n", dip_dev);

	if (atomic_dec_and_test(&dip_dev->dip_ctx.dip_user_cnt)) {
		dip_release_context(dip_dev);
		dip_setclock(dip_dev, false);
	}
	dev_dbg(&dip_dev->pdev->dev, "usercount = %d\n",
		atomic_read(&dip_dev->dip_ctx.dip_user_cnt));

	return ret;
}
EXPORT_SYMBOL(mtk_dip_release);

int mtk_dip_streamon(struct platform_device *pdev, u16 id)
{
	struct dip_device *dip_dev;
	struct dip_user_id *user_id;
	struct mtk_dip_hw_ctx *dip_ctx;
	s32 count, len;

	dip_dev = get_dip_device(&pdev->dev);
	dip_ctx = &dip_dev->dip_ctx;

	if (atomic_read(&dip_ctx->dip_state) == DIP_STATE_INIT) {
		dev_dbg(&dip_dev->pdev->dev,
			"%s id: %x failed due to incomplete open\n",
			__func__, id);
		return -EBUSY;
	}

	count = atomic_inc_return(&dip_ctx->dip_stream_cnt);

	dev_dbg(&dip_dev->pdev->dev, "%s id: %x\n", __func__, id);

	user_id = kzalloc(sizeof(*user_id), GFP_KERNEL);
	if (!user_id)
		return -ENOMEM;

	user_id->id = id;
	user_id->state = DIP_STATE_STREAMON;

	mutex_lock(&dip_ctx->dip_useridlist.queuelock);
	list_add_tail(&user_id->list_entry, &dip_ctx->dip_useridlist.queue);
	dip_ctx->dip_useridlist.queue_cnt++;
	len = dip_ctx->dip_useridlist.queue_cnt;
	mutex_unlock(&dip_ctx->dip_useridlist.queuelock);

	dev_dbg(&dip_dev->pdev->dev,
		"stream count = %d,  id: %x len: %d\n", count, id, len);

	return 0;
}
EXPORT_SYMBOL(mtk_dip_streamon);

int mtk_dip_streamoff(struct platform_device *pdev, u16 id)
{
	struct dip_device  *dip_dev;
	struct dip_user_id *user_id;
	struct mtk_dip_hw_ctx *dip_ctx;
	s32 count = -1;
	bool found = false;
	int ret;

	dip_dev = get_dip_device(&pdev->dev);
	dip_ctx = &dip_dev->dip_ctx;
	dev_dbg(&dip_dev->pdev->dev, "streamoff id (%x)\n", id);

	mutex_lock(&dip_ctx->dip_useridlist.queuelock);
	list_for_each_entry(user_id,
			    &dip_ctx->dip_useridlist.queue, list_entry) {
		if (user_id->id == id) {
			user_id->state = DIP_STATE_STREAMOFF;
			found = true;
			break;
		}
	}
	mutex_unlock(&dip_ctx->dip_useridlist.queuelock);

	if (found) {
		ret = mtk_dip_flush_by_id(pdev, id, user_id);
		if (ret != 0) {
			dev_err(&dip_dev->pdev->dev,
				"stream id(%x) streamoff error: %d\n",
				id, ret);
			WARN_ON(1);
		}

		mutex_lock(&dip_ctx->dip_useridlist.queuelock);
		list_del(&user_id->list_entry);
		dip_ctx->dip_useridlist.queue_cnt--;
		dev_dbg(&dip_dev->pdev->dev,
			"stream id(%x) user_id count: %d\n",
			id, dip_ctx->dip_useridlist.queue_cnt);
		mutex_unlock(&dip_ctx->dip_useridlist.queuelock);

		kfree(user_id);
		user_id = NULL;
		count = atomic_dec_return(&dip_ctx->dip_stream_cnt);

		dev_dbg(&dip_dev->pdev->dev, "stream id(%x) count = %d\n",
			id, count);
	} else {
		dev_dbg(&dip_dev->pdev->dev,
			"stream id(%x) is not found\n", id);
	}

	if (count < 0)
		return -EINVAL;

	return 0;
}
EXPORT_SYMBOL(mtk_dip_streamoff);

int mtk_dip_enqueue(struct platform_device *pdev,
		    struct img_ipi_frameparam *frameparams)
{
	struct mtk_dip_work	*framework = NULL;
	struct mtk_dip_hw_ctx	*dip_ctx = NULL;
	struct dip_device	*dip_dev = NULL;
	struct dip_user_id	*user_id = NULL;
	struct mtk_dip_submit_work *submit_work;

	bool	found = false;
	u32	tmpcount;
	int ret;

	dip_dev = get_dip_device(&pdev->dev);
	dip_ctx = &dip_dev->dip_ctx;

	dev_dbg(&dip_dev->pdev->dev, "%s index: %x",
		__func__, frameparams->index);

	mutex_lock(&dip_ctx->dip_useridlist.queuelock);
	list_for_each_entry(user_id, &dip_ctx->dip_useridlist.queue,
			    list_entry) {
		if (DIP_GET_ID(frameparams->index) == user_id->id) {
			user_id->num++;
			dev_dbg(&dip_dev->pdev->dev,
				"user_id(%x) is found and current num: %d\n",
				user_id->id, user_id->num);
			found = true;
			break;
		}
	}
	mutex_unlock(&dip_ctx->dip_useridlist.queuelock);

	if (!found) {
		dev_err(&dip_dev->pdev->dev,
			"user_id(%x) can NOT be found, index: %x\n",
			DIP_GET_ID(frameparams->index),
			frameparams->index);
		return -EINVAL;
	}

	framework = kzalloc(sizeof(*framework), GFP_KERNEL);
	if (!framework)
		return -ENOMEM;

	memcpy(&framework->frameparams, frameparams, sizeof(*frameparams));
	framework->frameparams.state = FRAME_STATE_INIT;
	framework->frameparams.frame_no =
		atomic_inc_return(&dip_ctx->dip_enque_cnt);
	framework->user_id = user_id;

	mutex_lock(&dip_dev->dip_ctx.dip_worklist.queuelock);
	list_add_tail(&framework->list_entry, &dip_ctx->dip_worklist.queue);
	dip_ctx->dip_worklist.queue_cnt++;
	tmpcount = dip_ctx->dip_worklist.queue_cnt;
	mutex_unlock(&dip_ctx->dip_worklist.queuelock);
	dev_dbg(&dip_dev->pdev->dev, "frame_no(%d) into worklist count: %d\n",
		framework->frameparams.frame_no, tmpcount);

	submit_work = kzalloc(sizeof(*submit_work), GFP_KERNEL);
	INIT_WORK(&submit_work->frame_work, dip_submit_worker);
	submit_work->dip_ctx = dip_ctx;
	ret = queue_work(dip_ctx->composer_wq, &submit_work->frame_work);

	if (!ret) {
		dev_dbg(&dip_dev->pdev->dev,
			"frame_no(%d) queue_work failed, already on a queue\n",
			framework->frameparams.frame_no, ret);

		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL(mtk_dip_enqueue);

static int mtk_dip_probe(struct platform_device *pdev)
{
	struct mtk_isp_dip_drv_data *dip_drv;
	struct dip_device *dip_dev;
	struct mtk_dip_hw_ctx *dip_ctx;
	struct device_node *node;
	struct platform_device *larb_pdev;

	int ret = 0;

	dev_info(&pdev->dev, "E. DIP driver probe.\n");

	dip_drv = devm_kzalloc(&pdev->dev, sizeof(*dip_drv), GFP_KERNEL);
	dev_set_drvdata(&pdev->dev, dip_drv);
	dip_dev = &dip_drv->dip_dev;

	if (!dip_dev)
		return -ENOMEM;

	dev_info(&pdev->dev, "Created dip_dev = 0x%p\n", dip_dev);

	dip_dev->pdev = pdev;
	dip_ctx = &dip_dev->dip_ctx;

	node = of_parse_phandle(pdev->dev.of_node, "mediatek,larb", 0);
	if (!node) {
		dev_err(&pdev->dev, "no mediatek,larb found");
		return -EINVAL;
	}
	larb_pdev = of_find_device_by_node(node);
	if (!larb_pdev) {
		dev_err(&pdev->dev, "no mediatek,larb device found");
		return -EINVAL;
	}
	dip_dev->larb_dev = &larb_pdev->dev;

	/*CCF: Grab clock pointer (struct clk*) */
	dip_dev->dip_clk.DIP_IMG_LARB5 = devm_clk_get(&pdev->dev,
						      "DIP_CG_IMG_LARB5");
	dip_dev->dip_clk.DIP_IMG_DIP = devm_clk_get(&pdev->dev,
						    "DIP_CG_IMG_DIP");
	if (IS_ERR(dip_dev->dip_clk.DIP_IMG_LARB5)) {
		dev_err(&pdev->dev, "cannot get DIP_IMG_LARB5 clock\n");
		return PTR_ERR(dip_dev->dip_clk.DIP_IMG_LARB5);
	}
	if (IS_ERR(dip_dev->dip_clk.DIP_IMG_DIP)) {
		dev_err(&pdev->dev, "cannot get DIP_IMG_DIP clock\n");
		return PTR_ERR(dip_dev->dip_clk.DIP_IMG_DIP);
	}

	pm_runtime_enable(&pdev->dev);

	atomic_set(&dip_ctx->dip_user_cnt, 0);
	atomic_set(&dip_ctx->dip_stream_cnt, 0);
	atomic_set(&dip_ctx->dip_enque_cnt, 0);
	atomic_set(&dip_ctx->dip_state, 0);

	atomic_set(&dip_ctx->num_composing, 0);
	atomic_set(&dip_ctx->num_running, 0);

	dip_ctx->dip_worklist.queue_cnt = 0;

	ret = mtk_dip_ctx_dip_v4l2_init(pdev,
					&dip_drv->isp_preview_dev,
					&dip_drv->isp_capture_dev,
					&dip_drv->isp_reprocess_dev);

	if (ret)
		dev_err(&pdev->dev, "v4l2 init failed: %d\n", ret);

	dev_info(&pdev->dev, "X. DIP driver probe.\n");

	return ret;
}

static int mtk_dip_remove(struct platform_device *pdev)
{
	struct mtk_isp_dip_drv_data *drv_data =
		dev_get_drvdata(&pdev->dev);

	if (drv_data) {
		mtk_dip_dev_core_release(pdev, &drv_data->isp_preview_dev);
		mtk_dip_dev_core_release(pdev, &drv_data->isp_capture_dev);
		mtk_dip_dev_core_release(pdev, &drv_data->isp_reprocess_dev);
	}

	pm_runtime_disable(&pdev->dev);

	return 0;
}

static int __maybe_unused mtk_dip_pm_suspend(struct device *dev)
{
	struct dip_device *dip = get_dip_device(dev);

	if (atomic_read(&dip->dip_ctx.dip_user_cnt) > 0) {
		dip_setclock(dip, false);
		dev_dbg(&dip->pdev->dev, "Disable clock\n");
	}

	return 0;
}

static int __maybe_unused mtk_dip_pm_resume(struct device *dev)
{
	struct dip_device *dip = get_dip_device(dev);

	if (atomic_read(&dip->dip_ctx.dip_user_cnt) > 0) {
		dip_setclock(dip, true);
		dev_dbg(&dip->pdev->dev, "Enable clock\n");
	}

	return 0;
}

static int __maybe_unused mtk_dip_suspend(struct device *dev)
{
	if (pm_runtime_suspended(dev))
		return 0;

	return mtk_dip_pm_suspend(dev);
}

static int __maybe_unused mtk_dip_resume(struct device *dev)
{
	if (pm_runtime_suspended(dev))
		return 0;

	return mtk_dip_pm_resume(dev);
}

static const struct dev_pm_ops mtk_dip_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(mtk_dip_suspend, mtk_dip_resume)
	SET_RUNTIME_PM_OPS(mtk_dip_suspend, mtk_dip_resume, NULL)
};

static struct platform_driver mtk_dip_driver = {
	.probe   = mtk_dip_probe,
	.remove  = mtk_dip_remove,
	.driver  = {
		.name  = DIP_DEV_NAME,
		.owner = THIS_MODULE,
		.of_match_table = dip_of_ids,
		.pm     = &mtk_dip_pm_ops,
	}
};

module_platform_driver(mtk_dip_driver);

MODULE_DESCRIPTION("Camera DIP driver");
MODULE_LICENSE("GPL");
