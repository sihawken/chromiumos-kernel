// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Seraph Huang <seraph.huang@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

#include <linux/atomic.h>
#include <linux/kthread.h>
#include <linux/platform_data/mtk_scp.h>
#include <linux/remoteproc.h>
#include <linux/sched.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/vmalloc.h>

#include "mtk_cam.h"
#include "mtk_cam-vpu.h"
#include "mtk_vpu.h"

static void isp_composer_dma_sg_init(struct mtk_isp_p1_ctx *isp_ctx)
{
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(isp_ctx);
	struct platform_device *pdev = p1_dev->pdev;
	u32 size, size_align;
	struct sg_table *sgt;
	int n_pages = 0, i = 0, r = 0;
	struct page **pages = NULL;

	isp_ctx->scp_mem_iova = 0;
	isp_ctx->scp_mem_va = (void *)scp_get_reserve_mem_virt(SCP_ISP_MEM_ID);
	isp_ctx->scp_mem_pa = scp_get_reserve_mem_phys(SCP_ISP_MEM_ID);
	size = (u32)scp_get_reserve_mem_size(SCP_ISP_MEM_ID);

	dev_dbg(&pdev->dev, "isp scp mem: va:0x%llx, pa:0x%llx sz:0x%x\n",
		isp_ctx->scp_mem_va, isp_ctx->scp_mem_pa, size);

	if (isp_ctx->scp_mem_va != 0 && size > 0)
		memset((void *)isp_ctx->scp_mem_va, 0, size);

	/* get iova address */
	sgt = &isp_ctx->sgtable;
	sg_alloc_table(sgt, 1, GFP_KERNEL);

	size_align = round_up(size, PAGE_SIZE);
	n_pages = size_align >> PAGE_SHIFT;

	pages = kmalloc_array(n_pages, sizeof(struct page *),
			      GFP_KERNEL);

	for (i = 0; i < n_pages; i++)
		pages[i] = phys_to_page(isp_ctx->scp_mem_pa + i * PAGE_SIZE);

	r = sg_alloc_table_from_pages(sgt, pages, n_pages,
				      0, size_align, GFP_KERNEL);

	if (r) {
		dev_err(&pdev->dev, "failed to get alloca sg table\n");
		kfree(pages);
		return;
	}

	dma_map_sg_attrs(&pdev->dev, sgt->sgl, sgt->nents,
			 DMA_BIDIRECTIONAL, DMA_ATTR_SKIP_CPU_SYNC);
	isp_ctx->scp_mem_iova = sg_dma_address(sgt->sgl);
	kfree(pages);
}

static void isp_composer_deinit(struct mtk_isp_p1_ctx *isp_ctx)
{
	struct mtk_isp_queue_work *ipi_job, *tmp_ipi_job;

	list_for_each_entry_safe(ipi_job, tmp_ipi_job,
				 &isp_ctx->composer_txlist.queue,
				 list_entry) {
		list_del(&ipi_job->list_entry);
		kfree(ipi_job);
		atomic_dec(&isp_ctx->composer_txlist.queue_cnt);
	}

	list_for_each_entry_safe(ipi_job, tmp_ipi_job,
				 &isp_ctx->composer_eventlist.queue,
				 list_entry) {
		list_del(&ipi_job->list_entry);
		kfree(ipi_job);
		atomic_dec(&isp_ctx->composer_eventlist.queue_cnt);
	}

	atomic_set(&isp_ctx->ipi_occupied, 0);
	atomic_set(&isp_ctx->composing_frame, 0);
	atomic_set(&isp_ctx->vpu_state, VPU_ISP_STATE_INVALID);

	mutex_destroy(&isp_ctx->composer_tx_lock);
	sg_free_table(&isp_ctx->sgtable);

	isp_ctx->composer_event_thread.thread = NULL;

	if (!!isp_ctx->composer_tx_thread.thread) {
		kthread_stop(isp_ctx->composer_tx_thread.thread);
		wake_up_interruptible(&isp_ctx->composer_tx_thread.wq);
		isp_ctx->composer_tx_thread.thread = NULL;
	}

	isp_ctx->composer_deinit_donecb(isp_ctx);
}

static int isp_composer_tx_work(void *data)
{
	struct mtk_isp_p1_ctx *isp_ctx = (struct mtk_isp_p1_ctx *)data;
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(isp_ctx);
	struct platform_device *pdev = p1_dev->pdev;
	struct mtk_isp_queue_work *isp_composer_work, *tmp_ipi_job;
	struct isp_queue *composer_txlist = &isp_ctx->composer_txlist;
	int ret;

	while (1) {
		ret = wait_event_interruptible
			(isp_ctx->composer_tx_thread.wq,
			 (atomic_read(&composer_txlist->queue_cnt) > 0 &&
			 atomic_read(&isp_ctx->ipi_occupied) < 4 &&
			 atomic_read(&isp_ctx->composing_frame) < 3) ||
			 atomic_read(&isp_ctx->cmd_queued) > 0 ||
			 kthread_should_stop());

		if (kthread_should_stop())
			break;

		if (ret == ERESTARTSYS) {
			dev_err(&pdev->dev, "interrupted by a signal!\n");
			continue;
		}

		spin_lock(&composer_txlist->lock);
		if (atomic_read(&isp_ctx->cmd_queued) > 0) {
			list_for_each_entry_safe(isp_composer_work, tmp_ipi_job,
						 &composer_txlist->queue,
						 list_entry) {
				if (isp_composer_work->type == VPU_ISP_CMD) {
					dev_dbg(&pdev->dev, "Found a cmd\n");
					break;
				}
			}
		} else {
			if (atomic_read(&isp_ctx->composing_frame) >=
				ISP_FRAME_COMPOSING_MAX_NUM) {
				spin_unlock(&composer_txlist->lock);
				continue;
			}
			isp_composer_work =
			    list_first_entry_or_null
				(&composer_txlist->queue,
				 struct mtk_isp_queue_work,
				 list_entry);
		}

		list_del(&isp_composer_work->list_entry);
		atomic_dec(&composer_txlist->queue_cnt);
		spin_unlock(&composer_txlist->lock);

		if (atomic_read(&isp_ctx->vpu_state) == VPU_ISP_STATE_INVALID) {
			dev_err(&pdev->dev,
				"ignore IPI type: %d, SCP state %d!\n",
				isp_composer_work->type,
				atomic_read(&isp_ctx->vpu_state));
			kfree(isp_composer_work);
			continue;
		}
		if (isp_composer_work->type == VPU_ISP_CMD) {
			mutex_lock(&isp_ctx->composer_tx_lock);
			scp_ipi_send
				(p1_dev->vpu_pdev,
				 SCP_IPI_ISP_CMD,
				 &isp_composer_work->cmd,
				 sizeof(isp_composer_work->cmd),
				 0);
			mutex_unlock(&isp_ctx->composer_tx_lock);
			atomic_dec(&isp_ctx->cmd_queued);
			atomic_inc(&isp_ctx->ipi_occupied);
			dev_dbg(&pdev->dev,
				"%s cmd id %d sent, %d ipi buf occupied",
				__func__,
				isp_composer_work->cmd.cmd_id,
				atomic_read(&isp_ctx->ipi_occupied));
		} else if (isp_composer_work->type == VPU_ISP_FRAME) {
			mutex_lock(&isp_ctx->composer_tx_lock);
			scp_ipi_send
				(p1_dev->vpu_pdev,
				 SCP_IPI_ISP_FRAME,
				 &isp_composer_work->frameparams,
				 sizeof(isp_composer_work->frameparams),
				 0);
			mutex_unlock(&isp_ctx->composer_tx_lock);
			atomic_inc(&isp_ctx->ipi_occupied);
			atomic_inc(&isp_ctx->composing_frame);
			dev_dbg(&pdev->dev,
				"%s frame %d sent, %d ipi, %d CQ bufs occupied",
				__func__,
				isp_composer_work->frameparams.frame_seq_no,
				atomic_read(&isp_ctx->ipi_occupied),
				atomic_read(&isp_ctx->composing_frame));
		} else {
			dev_err(&pdev->dev,
				"ignore IPI type: %d!\n",
				isp_composer_work->type);
			kfree(isp_composer_work);
			continue;
		}
		kfree(isp_composer_work);
	}
	return ret;
}

static int isp_composer_rx_work(void *data)
{
	struct mtk_isp_p1_ctx *isp_ctx = (struct mtk_isp_p1_ctx *)data;
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(data);
	struct platform_device *pdev = p1_dev->pdev;
	struct mtk_isp_scp_p1_cmd *ipi_msg;
	struct isp_scp_p1_param *cmdjob;
	struct isp_queue *eventlist = &isp_ctx->composer_eventlist;
	int ret, ipi_queue_occupied;
	unsigned long flags;
	u8 ack_cmd_id;

	while (1) {
		if (atomic_read(&eventlist->queue_cnt) == 0) {
			ret = wait_event_interruptible
				(isp_ctx->composer_event_thread.wq,
				 atomic_read(&eventlist->queue_cnt) > 0);
			if (ret == 0)
				ret = -ETIME;
			else if (-ERESTARTSYS == ret)
				dev_err(&pdev->dev,
					"interrupted by a signal!\n");
		}
		spin_lock_irqsave(&eventlist->lock, flags);
		cmdjob =
		    list_first_entry(&eventlist->queue,
				     struct isp_scp_p1_param, list_entry);
		if (!cmdjob) {
			spin_unlock_irqrestore
				(&eventlist->lock, flags);
			dev_err(&pdev->dev, "null work\n", __func__);
			continue;
		}
		atomic_dec(&eventlist->queue_cnt);
		list_del(&cmdjob->list_entry);
		spin_unlock_irqrestore(&eventlist->lock,
				       flags);

		ipi_msg = &cmdjob->cmd;
		switch (ipi_msg->cmd_id) {
		case ISP_CMD_VPU_STATE:
			atomic_set(&isp_ctx->vpu_state,
				   ipi_msg->cmd_data[0]);
			break;
		case ISP_CMD_ACK:
			ipi_queue_occupied =
				atomic_dec_return(&isp_ctx->ipi_occupied);
			if (ipi_queue_occupied >= ISP_COMPOSING_MAX_NUM)
				wake_up_interruptible
					(&isp_ctx->composer_tx_thread.wq);

			ack_cmd_id = ipi_msg->ack_info.cmd_id;
			if (ack_cmd_id == ISP_CMD_FRAME_ACK) {
				dev_dbg(&pdev->dev,
					"%s frame %d ack\n",
					__func__,
					ipi_msg->ack_info.frame_seq_no);
				atomic_set(&isp_ctx->composed_frame_id,
					   ipi_msg->ack_info.frame_seq_no);
			} else {
				dev_dbg(&pdev->dev, "%s cmd id: %d",
					__func__,
					ack_cmd_id);
				if (ack_cmd_id == ISP_CMD_DEINIT) {
					isp_composer_deinit(isp_ctx);
					kfree(cmdjob);
					return -1;
				}
			}
			break;
		default:
			break;
		};
		kfree(cmdjob);
	}
	return ret;
}

static void isp_composer_handler(void *data, unsigned int len, void *priv)
{
	struct isp_p1_device *p1_dev;
	struct platform_device *pdev;
	struct mtk_isp_p1_ctx *isp_ctx;
	struct isp_scp_p1_param *cmdparam;
	struct mtk_isp_scp_p1_cmd *ipi_msg_ptr;
	unsigned long flags;

	if (WARN_ONCE(len != sizeof(cmdparam->cmd),
		      "%s is failed due to incorrect length\n", __func__))
		return;

	ipi_msg_ptr = (struct mtk_isp_scp_p1_cmd *)data;

	cmdparam = kzalloc(sizeof(*cmdparam), GFP_ATOMIC);
	memcpy(&cmdparam->cmd, data, sizeof(cmdparam->cmd));
	isp_ctx = (struct mtk_isp_p1_ctx *)ipi_msg_ptr->drv_data;
	p1_dev = p1_ctx_to_dev(isp_ctx);
	pdev = p1_dev->pdev;

	spin_lock_irqsave(&isp_ctx->composer_eventlist.lock, flags);
	list_add_tail(&cmdparam->list_entry,
		      &isp_ctx->composer_eventlist.queue);
	atomic_inc(&isp_ctx->composer_eventlist.queue_cnt);
	spin_unlock_irqrestore(&isp_ctx->composer_eventlist.lock, flags);

	wake_up_interruptible(&isp_ctx->composer_event_thread.wq);
}

int isp_composer_init(struct mtk_isp_p1_ctx *isp_ctx)
{
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(isp_ctx);
	struct platform_device *pdev = p1_dev->pdev;
	int ret;

	atomic_set(&isp_ctx->vpu_state, VPU_ISP_STATE_INVALID);

	scp_ipi_register(p1_dev->vpu_pdev,
			 SCP_IPI_ISP_CMD,
			 isp_composer_handler,
			 NULL);

	if (!isp_ctx->composer_tx_thread.thread) {
		mutex_init(&isp_ctx->composer_tx_lock);
		init_waitqueue_head(&isp_ctx->composer_tx_thread.wq);
		INIT_LIST_HEAD(&isp_ctx->composer_txlist.queue);
		spin_lock_init(&isp_ctx->composer_txlist.lock);
		isp_ctx->composer_tx_thread.thread =
			kthread_run(isp_composer_tx_work, (void *)isp_ctx,
				    "isp_composer_tx");
		if (IS_ERR(isp_ctx->composer_tx_thread.thread)) {
			dev_err(&pdev->dev, "unable to alloc workqueue\n");
			ret = PTR_ERR(isp_ctx->composer_tx_thread.thread);
			isp_ctx->composer_tx_thread.thread = NULL;
			return ret;
		}
	}
	atomic_set(&isp_ctx->composer_txlist.queue_cnt, 0);

	if (!isp_ctx->composer_event_thread.thread) {
		init_waitqueue_head(&isp_ctx->composer_event_thread.wq);
		INIT_LIST_HEAD(&isp_ctx->composer_eventlist.queue);
		spin_lock_init(&isp_ctx->composer_eventlist.lock);
		isp_ctx->composer_event_thread.thread =
			kthread_run(isp_composer_rx_work, (void *)isp_ctx,
				    "isp_composer_rx");
		if (IS_ERR(isp_ctx->composer_event_thread.thread)) {
			dev_err(&pdev->dev, "unable to alloc workqueue\n");
			ret = PTR_ERR(isp_ctx->composer_event_thread.thread);
			isp_ctx->composer_event_thread.thread = NULL;
			return ret;
		}
	}
	atomic_set(&isp_ctx->composer_eventlist.queue_cnt, 0);

	atomic_set(&isp_ctx->ipi_occupied, 0);
	atomic_set(&isp_ctx->composing_frame, 0);
	atomic_set(&isp_ctx->vpu_state, VPU_ISP_STATE_BOOTING);
	atomic_set(&isp_ctx->cmd_queued, 0);
	return ret;
}

void isp_composer_enqueue(struct mtk_isp_p1_ctx *isp_ctx,
			  void *data,
			  enum mtk_isp_vpu_ipi_type type)
{
	struct mtk_isp_queue_work *isp_composer_work = NULL;
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(isp_ctx);
	struct platform_device *pdev = p1_dev->pdev;

	isp_composer_work = kzalloc(sizeof(*isp_composer_work), GFP_KERNEL);
	isp_composer_work->type = type;
	switch (type) {
	case VPU_ISP_CMD:
		memcpy(&isp_composer_work->cmd, data,
		       sizeof(isp_composer_work->cmd));

		spin_lock(&isp_ctx->composer_txlist.lock);
		list_add_tail(&isp_composer_work->list_entry,
			      &isp_ctx->composer_txlist.queue);
		atomic_inc(&isp_ctx->composer_txlist.queue_cnt);
		spin_unlock(&isp_ctx->composer_txlist.lock);

		dev_dbg(&pdev->dev, "Enq ipi cmd id:%d\n",
			isp_composer_work->cmd.cmd_id);
		atomic_inc(&isp_ctx->cmd_queued);
		wake_up_interruptible(&isp_ctx->composer_tx_thread.wq);
		break;
	case VPU_ISP_FRAME:
		memcpy(&isp_composer_work->frameparams, data,
		       sizeof(isp_composer_work->frameparams));

		spin_lock(&isp_ctx->composer_txlist.lock);
		list_add_tail(&isp_composer_work->list_entry,
			      &isp_ctx->composer_txlist.queue);
		atomic_inc(&isp_ctx->composer_txlist.queue_cnt);
		spin_unlock(&isp_ctx->composer_txlist.lock);

		dev_dbg(&pdev->dev, "Enq ipi frame_num:%d\n",
			isp_composer_work->frameparams.frame_seq_no);
		wake_up_interruptible(&isp_ctx->composer_tx_thread.wq);
		break;
	default:
		dev_err(&pdev->dev, "Unknown ipi type(%d)\n", type);
		break;
	}
}

void isp_composer_hw_init(struct mtk_isp_p1_ctx *isp_ctx)
{
	struct img_buffer frameparam;
	struct mtk_isp_scp_p1_cmd composer_tx_cmd;

	isp_ctx->isp_hw_module = ISP_CAM_B_IDX;
	isp_composer_dma_sg_init(isp_ctx);
	frameparam.pa = (u32)isp_ctx->scp_mem_pa;
	frameparam.iova = (u32)isp_ctx->scp_mem_iova;

	composer_tx_cmd.cmd_id = ISP_CMD_INIT;
	composer_tx_cmd.drv_data = (__u64)isp_ctx;
	composer_tx_cmd.frameparam.hw_module = isp_ctx->isp_hw_module;
	memcpy(&composer_tx_cmd.frameparam.cq_addr,
	       &frameparam, sizeof(struct img_buffer));
	isp_composer_enqueue(isp_ctx, &composer_tx_cmd, VPU_ISP_CMD);
}

void isp_composer_hw_config(struct mtk_isp_p1_ctx *isp_ctx,
			    struct p1_config_param *config_param)
{
	struct mtk_isp_scp_p1_cmd composer_tx_cmd;

	memset(&composer_tx_cmd, 0, sizeof(composer_tx_cmd));
	composer_tx_cmd.cmd_id = ISP_CMD_CONFIG;
	composer_tx_cmd.drv_data = (__u64)isp_ctx;
	memcpy(&composer_tx_cmd.cmd_data[0],
	       config_param,
	       sizeof(struct p1_config_param));
	isp_composer_enqueue(isp_ctx, &composer_tx_cmd, VPU_ISP_CMD);
}

void isp_composer_stream(struct mtk_isp_p1_ctx *isp_ctx, int on)
{
	struct mtk_isp_scp_p1_cmd composer_tx_cmd;

	memset(&composer_tx_cmd, 0, sizeof(composer_tx_cmd));
	composer_tx_cmd.cmd_id = ISP_CMD_STREAM;
	composer_tx_cmd.drv_data = (__u64)isp_ctx;
	memcpy(&composer_tx_cmd.cmd_data[0], &on, sizeof(on));
	isp_composer_enqueue(isp_ctx, &composer_tx_cmd, VPU_ISP_CMD);
}

void isp_composer_hw_deinit(struct mtk_isp_p1_ctx *isp_ctx,
			    void (*donecb)(void *data))
{
	int dummy_val = 0;
	struct mtk_isp_scp_p1_cmd composer_tx_cmd;

	memset(&composer_tx_cmd, 0, sizeof(composer_tx_cmd));
	composer_tx_cmd.cmd_id = ISP_CMD_DEINIT;
	composer_tx_cmd.drv_data = (__u64)isp_ctx;
	memcpy(&composer_tx_cmd.cmd_data[0], &dummy_val, sizeof(dummy_val));
	isp_ctx->composer_deinit_donecb = donecb;
	isp_composer_enqueue(isp_ctx, &composer_tx_cmd, VPU_ISP_CMD);
}
