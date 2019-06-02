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

#include <linux/device.h>
#include <linux/dma-iommu.h>
#include <linux/freezer.h>
#include <linux/platform_data/mtk_scp.h>
#include <linux/pm_runtime.h>
#include <linux/remoteproc.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/wait.h>
#include "mtk-mdp3-cmdq.h"
#include "mtk_dip-dev.h"
#include "mtk_dip-hw.h"

static inline struct mtk_dip_hw *get_dip_device(struct device *dev)
{
	struct mtk_dip_dev *dip_dev = dev_get_drvdata(dev);

	if (dip_dev)
		return &dip_dev->dip_hw;
	else
		return NULL;
}

static void call_mtk_dip_pipe_finish(struct mtk_dip_request *req)
{
	struct mtk_dip_dev *dip_dev = req->dip_pipe->dip_dev;
	struct mtk_dip_pipe *dip_pipe = req->dip_pipe;
	struct img_ipi_frameparam *iparam = &req->img_fparam.frameparam;
	enum vb2_buffer_state vbf_state;
	int pipe_id = mtk_dip_pipe_get_pipe_from_job_id(iparam->index);
	int ret;

	if (iparam->state == FRAME_STATE_ERROR)
		vbf_state = VB2_BUF_STATE_ERROR;
	else
		vbf_state = VB2_BUF_STATE_DONE;

	dev_dbg(&dip_dev->pdev->dev,
		"%s: ready to return buffers,pipe(%d),pipe_job_id(%d)\n",
		__func__, pipe_id, iparam->index);

	pm_runtime_put_autosuspend(&dip_pipe->dip_dev->pdev->dev);
	ret = mtk_dip_pipe_job_finish(dip_pipe, iparam->index, vbf_state);
	if (ret)
		dev_dbg(&dip_dev->pdev->dev, "%s: finish CB failed(%d)\n",
			__func__, ret);
}

int mtk_dip_hw_working_buf_pool_init(struct mtk_dip_hw *dip_hw)
{
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(dip_hw);
	dma_addr_t scp_daddr = scp_get_reserve_mem_phys(SCP_DIP_MEM_ID);
	void *scp_mem_va = (void *)scp_get_reserve_mem_virt(SCP_DIP_MEM_ID);
	int i;

	INIT_LIST_HEAD(&dip_hw->dip_freebufferlist.queue);
	spin_lock_init(&dip_hw->dip_freebufferlist.queuelock);
	dip_hw->dip_freebufferlist.queue_cnt = 0;

	INIT_LIST_HEAD(&dip_hw->dip_usedbufferlist.queue);
	spin_lock_init(&dip_hw->dip_usedbufferlist.queuelock);
	dip_hw->dip_usedbufferlist.queue_cnt = 0;

	init_waitqueue_head(&dip_hw->working_buf_wq);
	dip_hw->scp_workingbuf_addr = scp_daddr + DIP_SCP_WORKINGBUF_OFFSET;
	dev_dbg(&dip_dev->pdev->dev,
		"%s: scp_mem_va(%p) ,pa(%pad)\n", __func__, scp_mem_va,
		&scp_daddr);

	for (i = 0; i < DIP_SUB_FRM_DATA_NUM; i++) {
		u32 size_align;
		struct mtk_dip_hw_subframe *buf = &dip_hw->working_buf[i];

		/*
		 * Total: 0 ~ 72 KB
		 * SubFrame: 0 ~ 16 KB
		 */
		buf->buffer.paddr = scp_daddr + i * DIP_FRM_SZ;
		buf->buffer.vaddr = scp_mem_va + i * DIP_FRM_SZ;

		/* Tuning: 16 ~ 48 KB */
		buf->tuning_buf.paddr = buf->buffer.paddr + DIP_TUNING_OFFSET;
		buf->tuning_buf.vaddr = buf->buffer.vaddr + DIP_TUNING_OFFSET;

		/* Config_data: 48 ~ 72 KB */
		buf->config_data.paddr = buf->buffer.paddr + DIP_COMP_OFFSET;
		buf->config_data.vaddr = buf->buffer.vaddr + DIP_COMP_OFFSET;

		/* Frame parameters: 72 ~ 76 KB */
		buf->frameparam.paddr =
			buf->buffer.paddr + DIP_FRAMEPARAM_OFFSET;
		buf->frameparam.vaddr =
			buf->buffer.vaddr + DIP_FRAMEPARAM_OFFSET;

		/* get iova */
		size_align = round_up(DIP_SUB_FRM_SZ + DIP_TUNING_SZ,
				      PAGE_SIZE);
		buf->buffer.isp_daddr =
			dma_map_page_attrs(&dip_dev->pdev->dev,
					   phys_to_page(buf->buffer.paddr),
					   0, size_align,
					   DMA_BIDIRECTIONAL,
					   DMA_ATTR_SKIP_CPU_SYNC);
		if (!buf->buffer.isp_daddr)
			return -ENOMEM;

		buf->size = size_align;
		buf->tuning_buf.isp_daddr =
			buf->buffer.isp_daddr + DIP_TUNING_OFFSET;

		dev_dbg(&dip_dev->pdev->dev,
			"%s: buf(%d), pa(%pa), iova(%pad)\n",
			__func__, i, &buf->buffer.paddr,
			&buf->buffer.isp_daddr);

		dev_dbg(&dip_dev->pdev->dev,
			"%s: config_data(%d), pa(%pa), va(%p)\n",
			__func__, i, &buf->config_data.paddr,
			buf->config_data.vaddr);

		dev_dbg(&dip_dev->pdev->dev,
			"%s: tuning_buf(%d), pa(%pa), iova(%pad)\n",
			__func__, i, &buf->tuning_buf.paddr,
			&buf->tuning_buf.isp_daddr);

		dev_dbg(&dip_dev->pdev->dev,
			"%s: frameparam(%d), pa(%pa), va(%p)\n",
			__func__, i, &buf->frameparam.paddr,
			buf->frameparam.vaddr);

		list_add_tail(&buf->list_entry,
			      &dip_hw->dip_freebufferlist.queue);
		dip_hw->dip_freebufferlist.queue_cnt++;
	}

	return 0;
}

void mtk_dip_hw_working_buf_pool_release(struct mtk_dip_hw *dip_hw)
{
	/* All the buffer should be in the freebufferlist when release */
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(dip_hw);
	u32 i;

	if (dip_hw->dip_usedbufferlist.queue_cnt)
		dev_warn(&dip_dev->pdev->dev,
			 "%s: dip_usedbufferlist is not empty (%d/%d)\n",
			__func__, dip_hw->dip_usedbufferlist.queue_cnt, i);

	for (i = 0; i < DIP_SUB_FRM_DATA_NUM; i++) {
		struct mtk_dip_hw_subframe *buf = &dip_hw->working_buf[i];

		dev_dbg(&dip_dev->pdev->dev, "%s: buf(%d) pa(%pa)\n",
			__func__, i, &buf->buffer.paddr);
		dma_unmap_page_attrs(&dip_dev->pdev->dev, buf->buffer.isp_daddr,
				     buf->size, DMA_BIDIRECTIONAL,
				     DMA_ATTR_SKIP_CPU_SYNC);
	}
}

static void mtk_dip_hw_working_buf_free(struct mtk_dip_hw *dip_hw,
					struct mtk_dip_hw_subframe *working_buf)
{
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(dip_hw);

	if (!working_buf)
		return;

	spin_lock(&dip_hw->dip_usedbufferlist.queuelock);
	list_del(&working_buf->list_entry);
			dip_hw->dip_usedbufferlist.queue_cnt--;
	dev_dbg(&dip_dev->pdev->dev,
		"%s: Free used buffer(%pa)\n",
		__func__, &working_buf->buffer.paddr);
	spin_unlock(&dip_hw->dip_usedbufferlist.queuelock);

	spin_lock(&dip_hw->dip_freebufferlist.queuelock);
	list_add_tail(&working_buf->list_entry,
		      &dip_hw->dip_freebufferlist.queue);
	dip_hw->dip_freebufferlist.queue_cnt++;
	spin_unlock(&dip_hw->dip_freebufferlist.queuelock);
}

static struct mtk_dip_hw_subframe*
mtk_dip_hw_working_buf_alloc(struct mtk_dip_hw *dip_hw)
{
	struct mtk_dip_hw_subframe *working_buf;

	spin_lock(&dip_hw->dip_freebufferlist.queuelock);
	if (list_empty(&dip_hw->dip_freebufferlist.queue)) {
		spin_unlock(&dip_hw->dip_freebufferlist.queuelock);
		return NULL;
	}

	working_buf = list_first_entry(&dip_hw->dip_freebufferlist.queue,
				       struct mtk_dip_hw_subframe, list_entry);
	list_del(&working_buf->list_entry);
	dip_hw->dip_freebufferlist.queue_cnt--;
	spin_unlock(&dip_hw->dip_freebufferlist.queuelock);

	spin_lock(&dip_hw->dip_usedbufferlist.queuelock);
	list_add_tail(&working_buf->list_entry,
		      &dip_hw->dip_usedbufferlist.queue);
	dip_hw->dip_usedbufferlist.queue_cnt++;
	spin_unlock(&dip_hw->dip_usedbufferlist.queuelock);

	return working_buf;
}

static void mtk_dip_notify(struct mtk_dip_request *req)
{
	struct mtk_dip_hw *dip_hw = &req->dip_pipe->dip_dev->dip_hw;
	struct mtk_dip_dev *dip_dev = req->dip_pipe->dip_dev;
	struct img_ipi_frameparam *frameparam = &req->img_fparam.frameparam;
	u32 num;

	frameparam->state = FRAME_STATE_DONE;
	mtk_dip_hw_working_buf_free(dip_hw, req->working_buf);
	req->working_buf = NULL;
	wake_up(&dip_hw->working_buf_wq);
	call_mtk_dip_pipe_finish(req);
	wake_up(&dip_hw->flushing_wq);

	dev_dbg(&dip_dev->pdev->dev,
		"%s: frame_no(%d) is finished\n",
		__func__, req->img_fparam.frameparam.frame_no);

	num = atomic_dec_return(&dip_hw->num_running);
	dev_dbg(&dip_dev->pdev->dev, "%s: running cnt(%d)\n", __func__, num);
}

static void mdp_cb_timeout_worker(struct work_struct *work)
{
	struct mtk_dip_request *req = mtk_dip_hw_mdpcb_work_to_req(work);
	struct img_ipi_param ipi_param;

	dev_dbg(&req->dip_pipe->dip_dev->pdev->dev,
		"%s: send frame no(%d) HW timeout dbg IPI\n",
		__func__, req->img_fparam.frameparam.frame_no);

	ipi_param.usage = IMG_IPI_DEBUG;
	scp_ipi_send(req->dip_pipe->dip_dev->dip_hw.scp_pdev, SCP_IPI_DIP,
		     (void *)&ipi_param, sizeof(ipi_param), 0);
	mtk_dip_notify(req);
}

/* Maybe in IRQ context of cmdq */
static void dip_mdp_cb_func(struct cmdq_cb_data data)
{
	struct mtk_dip_request *req;
	struct mtk_dip_dev *dip_dev;

	if (!data.data) {
		pr_err("%s: data->data is NULL\n",
		       __func__);
		return;
	}

	req = data.data;
	dip_dev = req->dip_pipe->dip_dev;

	dev_dbg(&dip_dev->pdev->dev, "%s: req(%p), idx(%d), no(%d), s(%d), n_in(%d), n_out(%d)\n",
		__func__,
		req,
		req->img_fparam.frameparam.index,
		req->img_fparam.frameparam.frame_no,
		req->img_fparam.frameparam.state,
		req->img_fparam.frameparam.num_inputs,
		req->img_fparam.frameparam.num_outputs);

	if (data.sta != CMDQ_CB_NORMAL) {
		dev_err(&dip_dev->pdev->dev, "%s: frame no(%d) HW timeout\n",
			__func__, req->img_fparam.frameparam.frame_no);
		req->img_fparam.frameparam.state = FRAME_STATE_HW_TIMEOUT;
		INIT_WORK(&req->mdpcb_work, mdp_cb_timeout_worker);
		queue_work(req->dip_pipe->dip_dev->dip_hw.mdpcb_workqueue,
			   &req->mdpcb_work);
	} else {
		mtk_dip_notify(req);
	}
}

static void dip_runner_func(struct work_struct *work)
{
	struct mtk_dip_request *req = mtk_dip_hw_mdp_work_to_req(work);
	struct mtk_dip_dev *dip_dev = req->dip_pipe->dip_dev;
	struct img_config *config_data =
		(struct img_config *)req->img_fparam.frameparam.config_data.va;
	u32 num;

	/*
	 * Call MDP/GCE API to do HW excecution
	 * Pass the framejob to MDP driver
	 */
	req->img_fparam.frameparam.state = FRAME_STATE_COMPOSING;
	num = atomic_inc_return(&dip_dev->dip_hw.num_running);
	dev_dbg(&dip_dev->pdev->dev,
		"%s,MDP running num(%d)\n", __func__, num);
	mdp_cmdq_sendtask(dip_dev->dip_hw.mdp_pdev,
			  config_data,
			  &req->img_fparam.frameparam,
			  NULL,
			  false,
			  dip_mdp_cb_func,
			  req);
}

static void dip_scp_handler(void *data, unsigned int len, void *priv)
{
	struct mtk_dip_pipe_job_info *pipe_job_info;
	struct mtk_dip_pipe *dip_pipe;
	int pipe_id;
	struct mtk_dip_request *req;
	struct img_ipi_frameparam *frameparam;
	struct mtk_dip_dev *dip_dev = (struct mtk_dip_dev *)priv;
	struct mtk_dip_hw *dip_hw = &dip_dev->dip_hw;
	struct img_ipi_param *ipi_param;
	u32 num;
	int ret;

	if (WARN_ONCE(!data, "%s: failed due to NULL data\n", __func__))
		return;

	ipi_param = (struct img_ipi_param *)data;

	if (ipi_param->usage != IMG_IPI_FRAME) {
		dev_dbg(&dip_dev->pdev->dev,
			"%s: recevied SCP_IPI_DIP ACK, ipi_param.usage(%d)\n",
			__func__, ipi_param->usage);
		return;
	}

	frameparam = (struct img_ipi_frameparam *)ipi_param->frm_param.va;
	pipe_id = mtk_dip_pipe_get_pipe_from_job_id(frameparam->index);
	dip_pipe = mtk_dip_dev_get_pipe(dip_dev, pipe_id);

	if (!dip_pipe) {
		dev_warn(&dip_dev->pdev->dev,
			 "%s: get invalid img_ipi_frameparam index(%d) from firmware\n",
			 __func__, frameparam->frame_no);
		return;
	}

	pipe_job_info =	mtk_dip_pipe_get_running_job_info(dip_pipe,
							  frameparam->index);

	if (WARN_ONCE(!pipe_job_info, "%s: frame_no(%d) is lost\n",
		      __func__, frameparam->frame_no))
		return;

	req = mtk_dip_pipe_job_info_to_req(pipe_job_info);
	memcpy(&req->img_fparam.frameparam, frameparam,
	       sizeof(req->img_fparam.frameparam));
	num = atomic_dec_return(&dip_hw->num_composing);
	down(&dip_hw->sem);

	dev_dbg(&dip_dev->pdev->dev,
		"%s: frame_no(%d) is back, composing num(%d)\n",
		__func__, frameparam->frame_no, num);

	INIT_WORK(&req->mdp_work, dip_runner_func);
	ret = queue_work(dip_hw->mdp_wq, &req->mdp_work);
	if (!ret) {
		dev_dbg(&dip_dev->pdev->dev,
			"frame_no(%d) queue_work failed to mdp_wq: %d\n",
			frameparam->frame_no, ret);
	}
}

static bool
mtk_dip_hw_is_working_buf_allocated(struct mtk_dip_request *req)
{
	req->working_buf =
		mtk_dip_hw_working_buf_alloc(&req->dip_pipe->dip_dev->dip_hw);

	if (!req->working_buf) {
		dev_dbg(&req->dip_pipe->dip_dev->pdev->dev,
			"%s:%s:req(%p): no free working buffer available\n",
			__func__, req->dip_pipe->desc->name, req);
		return false;
	}

	return true;
}

static void dip_submit_worker(struct work_struct *work)
{
	struct mtk_dip_request *req = mtk_dip_hw_fw_work_to_req(work);
	struct mtk_dip_hw *dip_hw = &req->dip_pipe->dip_dev->dip_hw;
	struct mtk_dip_dev *dip_dev = req->dip_pipe->dip_dev;
	struct img_ipi_param ipi_param;
	struct mtk_dip_hw_subframe *buf;
	int ret;

	dev_dbg(&dip_dev->pdev->dev,
		"%s: to send frame_no(%d),num(%d)\n",
		__func__, req->img_fparam.frameparam.frame_no,
		atomic_read(&dip_hw->num_composing));

	wait_event_freezable(dip_hw->working_buf_wq,
			     mtk_dip_hw_is_working_buf_allocated(req));
	up(&dip_hw->sem);

	dev_dbg(&dip_dev->pdev->dev,
		"%s: wakeup frame_no(%d),num(%d)\n",
		__func__, req->img_fparam.frameparam.frame_no,
		atomic_read(&dip_hw->num_composing));

	buf = req->working_buf;
	mtk_dip_wbuf_to_ipi_img_addr(&req->img_fparam.frameparam.subfrm_data,
				     &buf->buffer);
	memset(buf->buffer.vaddr, 0, DIP_SUB_FRM_SZ);
	mtk_dip_wbuf_to_ipi_img_sw_addr(&req->img_fparam.frameparam.config_data,
					&buf->config_data);
	memset(buf->config_data.vaddr, 0, DIP_COMP_SZ);

	if (!req->img_fparam.frameparam.tuning_data.present) {
		/*
		 * When user enqueued without tuning buffer,
		 * it would use driver internal buffer.
		 */
		dev_dbg(&dip_dev->pdev->dev,
			"%s: frame_no(%d) has no tuning_data\n",
			__func__, req->img_fparam.frameparam.frame_no);

		mtk_dip_wbuf_to_ipi_tuning_addr
				(&req->img_fparam.frameparam.tuning_data,
				 &buf->tuning_buf);
		memset(buf->tuning_buf.vaddr, 0, DIP_TUNING_SZ);
	}

	req->img_fparam.frameparam.state = FRAME_STATE_COMPOSING;
	mtk_dip_wbuf_to_ipi_img_sw_addr(&req->img_fparam.frameparam.self_data,
					&buf->frameparam);
	memcpy(buf->frameparam.vaddr, &req->img_fparam.frameparam,
	       sizeof(req->img_fparam.frameparam));

	ipi_param.usage = IMG_IPI_FRAME;
	mtk_dip_wbuf_to_ipi_img_sw_addr(&ipi_param.frm_param,
					&buf->frameparam);
	ret = scp_ipi_send(dip_hw->scp_pdev, SCP_IPI_DIP, &ipi_param,
			   sizeof(ipi_param), 0);
	if (ret)
		dev_dbg(&dip_dev->pdev->dev, "%s: send SCP_IPI_DIP_FRAME failed %d\n",
			__func__, ret);

	atomic_inc(&dip_hw->num_composing);

	dev_dbg(&dip_dev->pdev->dev,
		"%s: frame_no(%d),idx(0x%x), composing num(%d)\n",
		__func__, req->img_fparam.frameparam.frame_no,
		req->img_fparam.frameparam.index,
		atomic_read(&dip_hw->num_composing));
}

static int mtk_dip_hw_res_init(struct mtk_dip_hw *dip_hw)
{
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(dip_hw);
	int ret;

	dip_hw->mdp_pdev = mdp_get_plat_device(dip_dev->pdev);
	if (!dip_hw->mdp_pdev) {
		dev_dbg(&dip_dev->pdev->dev,
			"%s: failed to get MDP device\n",
			__func__);
		return -EINVAL;
	}

	dip_hw->mdpcb_workqueue =
		alloc_ordered_workqueue("%s",
					__WQ_LEGACY | WQ_MEM_RECLAIM |
					WQ_FREEZABLE,
					"mdp_callback");
	if (!dip_hw->mdpcb_workqueue) {
		dev_err(&dip_dev->pdev->dev,
			"%s: unable to alloc mdpcb workqueue\n", __func__);
		ret = -ENOMEM;
		goto destroy_mdpcb_wq;
	}

	dip_hw->composer_wq =
		alloc_ordered_workqueue("%s",
					__WQ_LEGACY | WQ_MEM_RECLAIM |
					WQ_FREEZABLE,
					"dip_composer");
	if (!dip_hw->composer_wq) {
		dev_err(&dip_dev->pdev->dev,
			"%s: unable to alloc composer workqueue\n", __func__);
		ret = -ENOMEM;
		goto destroy_dip_composer_wq;
	}

	dip_hw->mdp_wq =
		alloc_ordered_workqueue("%s",
					__WQ_LEGACY | WQ_MEM_RECLAIM |
					WQ_FREEZABLE,
					"dip_runner");
	if (!dip_hw->mdp_wq) {
		dev_err(&dip_dev->pdev->dev,
			"%s: unable to alloc dip_runner\n", __func__);
		ret = -ENOMEM;
		goto destroy_dip_runner_wq;
	}

	init_waitqueue_head(&dip_hw->flushing_wq);
	atomic_set(&dip_hw->dip_state, DIP_STATE_OPENED);

	return 0;

destroy_dip_runner_wq:
	destroy_workqueue(dip_hw->mdp_wq);

destroy_dip_composer_wq:
	destroy_workqueue(dip_hw->composer_wq);

destroy_mdpcb_wq:
	destroy_workqueue(dip_hw->mdpcb_workqueue);

	return ret;
}

static int mtk_dip_hw_res_release(struct mtk_dip_hw *dip_hw)
{
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(dip_hw);
	int count = atomic_read(&dip_hw->dip_stream_cnt);

	if (count != 0)
		dev_dbg(&dip_dev->pdev->dev,
			"%s: dip_hw->dip_stream_cnt is not empty(%d)\n",
			__func__, count);

	flush_workqueue(dip_hw->mdp_wq);
	destroy_workqueue(dip_hw->mdp_wq);
	dip_hw->mdp_wq = NULL;

	flush_workqueue(dip_hw->mdpcb_workqueue);
	destroy_workqueue(dip_hw->mdpcb_workqueue);
	dip_hw->mdpcb_workqueue = NULL;

	flush_workqueue(dip_hw->composer_wq);
	destroy_workqueue(dip_hw->composer_wq);
	dip_hw->composer_wq = NULL;

	atomic_set(&dip_hw->num_composing, 0);
	atomic_set(&dip_hw->num_running, 0);
	atomic_set(&dip_hw->dip_user_cnt, 0);
	atomic_set(&dip_hw->dip_stream_cnt, 0);
	atomic_set(&dip_hw->dip_enque_cnt, 0);
	atomic_set(&dip_hw->dip_state, 0);

	return 0;
}

static bool
mtk_dip_pipe_running_job_list_empty(struct mtk_dip_pipe *dip_pipe, int *num)
{
	spin_lock(&dip_pipe->job_lock);
	*num = dip_pipe->num_jobs;
	spin_unlock(&dip_pipe->job_lock);
	return !(*num);
}

static int mtk_dip_hw_flush_pipe_jobs(struct mtk_dip_pipe *dip_pipe)
{
	int num;
	int ret = wait_event_freezable_timeout
		(dip_pipe->dip_dev->dip_hw.flushing_wq,
		 mtk_dip_pipe_running_job_list_empty(dip_pipe, &num),
		 msecs_to_jiffies(DIP_FLUSHING_WQ_TIMEOUT));

	if (!ret && num) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s: flushing is aborted, num(%d)\n",
			__func__, num);
		return -EINVAL;
	}

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s: wakeup num(%d)\n", __func__, num);
	return 0;
}

int mtk_dip_hw_connect(struct mtk_dip_hw *dip_hw)
{
	int ret;
	s32 usercount;
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(dip_hw);
	struct img_ipi_param ipi_param;
	phandle rproc_phandle;

	mutex_lock(&dip_hw->hw_op_lock);
	usercount = atomic_read(&dip_hw->dip_user_cnt);
	if (!usercount) {
		struct img_ipi_frameparam frameparam;

		dip_hw->scp_pdev = scp_get_pdev(dip_dev->pdev);
		if (!dip_hw->scp_pdev) {
			dev_err(&dip_dev->pdev->dev,
				"%s: failed to get scp device\n",
				__func__);

			goto err_unlock;
		}

		if (of_property_read_u32(dip_dev->pdev->dev.of_node,
					 "mediatek,scp",
					 &rproc_phandle)) {
			dev_err(&dip_dev->pdev->dev,
				"%s: could not get scp device\n",
				__func__);
			goto err_unlock;
		}

		dip_hw->rproc_handle = rproc_get_by_phandle(rproc_phandle);
		if (!dip_hw->rproc_handle) {
			dev_err(&dip_dev->pdev->dev,
				"%s: could not get DIP's rproc_handle\n",
				__func__);
			goto err_unlock;
		}

		pm_runtime_get_sync(&dip_dev->pdev->dev);
		scp_ipi_register(dip_hw->scp_pdev, SCP_IPI_DIP, dip_scp_handler,
				 dip_dev);
		memset(&frameparam, 0, sizeof(frameparam));
		/* SCP only support 32bits address */
		frameparam.state = FRAME_STATE_INIT;
		ipi_param.usage = IMG_IPI_INIT;
		ret = scp_ipi_send(dip_hw->scp_pdev, SCP_IPI_DIP,
				   (void *)&ipi_param, sizeof(ipi_param), 200);
		/*
		 * We will return error here once the SCP firmware support
		 * the init ACK. (It has not been supported now)
		 */
		if (ret)
			dev_dbg(&dip_dev->pdev->dev, "%s: send SCP_IPI_DIP_FRAME failed %d\n",
				__func__, ret);
		/* Workaround for CMDQ timeout */
		/* pm_runtime_put_autosuspend(&dip_dev->pdev->dev); */

		ret = mtk_dip_hw_res_init(dip_hw);
		if (ret)
			goto err_unlock;

	} else {
		ret = 0;
	}
	usercount = atomic_inc_return(&dip_hw->dip_user_cnt);
	mutex_unlock(&dip_hw->hw_op_lock);

	dev_dbg(&dip_dev->pdev->dev, "%s: dip_hw connected, usercount(%d)\n",
		__func__, usercount);

	return ret;
err_unlock:
	dev_dbg(&dip_dev->pdev->dev, "%s: dip_hw connect failed, usercount(%d)\n",
		__func__, usercount);
	mutex_unlock(&dip_hw->hw_op_lock);

	return -EINVAL;
}

void mtk_dip_hw_disconnect(struct mtk_dip_hw *dip_hw)
{
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(dip_hw);
	s32 usercount;
	int ret;

	mutex_lock(&dip_hw->hw_op_lock);
	usercount = atomic_read(&dip_hw->dip_user_cnt);
	if (usercount > 0 && atomic_dec_and_test(&dip_hw->dip_user_cnt)) {
		ret = mtk_dip_hw_res_release(dip_hw);
		if (ret)
			dev_err(&dip_dev->pdev->dev,
				"%s: Got some error(%d) when releasing hw resource\n",
				__func__, ret);
		/* Workaround for CMDQ timeout */
		pm_runtime_put_autosuspend(&dip_dev->pdev->dev);
	}
	mutex_unlock(&dip_hw->hw_op_lock);

	dev_dbg(&dip_dev->pdev->dev,
		"%s: dip_hw disconnected, usercount(%d)\n",
		__func__, atomic_read(&dip_hw->dip_user_cnt));
}

int mtk_dip_hw_streamon(struct mtk_dip_pipe *dip_pipe)
{
	int count;
	struct mtk_dip_dev *dip_dev = dip_pipe->dip_dev;

	mutex_lock(&dip_pipe->lock);
	if (atomic_read(&dip_dev->dip_hw.dip_state) == DIP_STATE_INIT) {
		dev_dbg(&dip_dev->pdev->dev,
			"%s: %s: failed due to incomplete open id(%d)\n",
			__func__, dip_pipe->desc->name,
			dip_pipe->desc->id);
		return -EBUSY;
	}

	count = atomic_inc_return(&dip_dev->dip_hw.dip_stream_cnt);
	dev_dbg(&dip_dev->pdev->dev,
		"%s:%s: stream id(%d), count(%d)\n", __func__,
		__func__, dip_pipe->desc->name, dip_pipe->desc->id,
		count);

	dip_pipe->streaming = 1;
	mtk_dip_pipe_try_enqueue(dip_pipe);
	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s:%d: start hw\n",
		__func__, dip_pipe->desc->name,
		dip_pipe->desc->id);
	mutex_unlock(&dip_pipe->lock);

	return 0;
}

int mtk_dip_hw_streamoff(struct mtk_dip_pipe *dip_pipe)
{
	struct mtk_dip_dev *dip_dev = dip_pipe->dip_dev;
	struct mtk_dip_pipe_job_info *job_info;
	struct mtk_dip_pipe_job_info *tmp_job_info;
	s32 count;
	int ret;

	mutex_lock(&dip_pipe->lock);
	dev_dbg(&dip_dev->pdev->dev,
		"%s:%s: streamoff, removing all running jobs\n",
		__func__, dip_pipe->desc->name);

	spin_lock(&dip_pipe->job_lock);
	list_for_each_entry_safe(job_info, tmp_job_info,
				 &dip_pipe->pipe_job_running_list,
				 list) {
		struct mtk_dip_request *req =
			mtk_dip_pipe_job_info_to_req(job_info);
		int i;

		dev_dbg(&dip_dev->pdev->dev,
			"%s: DIP not run frame_no(%d), stream was off\n",
			__func__, req->img_fparam.frameparam.frame_no);

		pm_runtime_put_autosuspend(&dip_pipe->dip_dev->pdev->dev);

		for (i = 0; i < MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM; i++) {
			struct mtk_dip_dev_buffer *dev_buf =
							job_info->buf_map[i];
			struct mtk_dip_video_device *node;

			if (!dev_buf)
				continue;

			node = mtk_dip_vbq_to_node
					(dev_buf->vbb.vb2_buf.vb2_queue);
			vb2_buffer_done(&dev_buf->vbb.vb2_buf,
					VB2_BUF_STATE_ERROR);
			dev_dbg(&dip_dev->pdev->dev,
				"%s:%s: return buf, idx(%d), state(%d)\n",
				dip_pipe->desc->name,
				node->desc->name,
				dev_buf->vbb.vb2_buf.index,
				VB2_BUF_STATE_ERROR);
		}
		dip_pipe->num_jobs--;
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: finish pipe-job, id(%d), vb state(%d), num of jobs(%d)\n",
			__func__, dip_pipe->desc->name, job_info->id,
			VB2_BUF_STATE_ERROR, dip_pipe->num_jobs);
		list_del(&job_info->list);
	}
	spin_unlock(&dip_pipe->job_lock);

	ret = mtk_dip_hw_flush_pipe_jobs(dip_pipe);
	if (ret != 0) {
		dev_err(&dip_dev->pdev->dev,
			"%s:%s: mtk_dip_hw_flush_pipe_jobs err(%d)\n",
			__func__, dip_pipe->desc->name, ret);
		WARN_ON(1);
	}

	count = atomic_dec_return(&dip_dev->dip_hw.dip_stream_cnt);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s: finish pipe-job, stream id(%d), cnt(%d)\n",
		__func__, dip_pipe->desc->name, dip_pipe->desc->id, count);

	dip_pipe->streaming = 0;
	mutex_unlock(&dip_pipe->lock);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s:%d: stop hw\n",
		__func__, dip_pipe->desc->name,
		dip_pipe->desc->id);
	return 0;
}

void mtk_dip_hw_enqueue(struct mtk_dip_hw *dip_hw,
			struct mtk_dip_request *req)
{
	struct img_ipi_frameparam *frameparams = &req->img_fparam.frameparam;
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(dip_hw);
	int ret;

	mtk_dip_pipe_ipi_params_config(req);
	frameparams->state = FRAME_STATE_INIT;
	frameparams->frame_no =
		atomic_inc_return(&dip_hw->dip_enque_cnt);

	dev_dbg(&dip_dev->pdev->dev,
		"%s: hw job id(%d), frame_no(%d) into worklist\n",
		__func__, frameparams->index, frameparams->frame_no);

	INIT_WORK(&req->fw_work, dip_submit_worker);
	pm_runtime_get_sync(&dip_dev->pdev->dev);
	ret = queue_work(dip_hw->composer_wq, &req->fw_work);
	if (!ret)
		dev_dbg(&dip_dev->pdev->dev,
			"frame_no(%d) queue_work failed, already on a queue\n",
			frameparams->frame_no, ret);
}
