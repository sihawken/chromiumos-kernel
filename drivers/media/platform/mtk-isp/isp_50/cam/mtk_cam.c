// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Ryan Yu <ryan.yu@mediatek.com>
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
#include <linux/cdev.h>
#include <linux/compat.h>
#include <linux/fs.h>
#include <linux/interrupt.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/ktime.h>
#include <linux/module.h>
#include <linux/of_platform.h>
#include <linux/of_irq.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/platform_data/mtk_scp.h>
#include <linux/pm_runtime.h>
#include <linux/remoteproc.h>
#include <linux/sched/clock.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/videodev2.h>
#include <linux/vmalloc.h>

#include "mtk_cam.h"
#include "mtk_cam-regs.h"
#include "mtk_cam-v4l2.h"
#include "mtk_cam-ctx.h"
#include "mtk_vpu.h"

static const struct of_device_id mtk_isp_of_ids[] = {
	{.compatible = "mediatek,mt8183-camisp",},
	{}
};
MODULE_DEVICE_TABLE(of, mtk_isp_of_ids);

/* list of clocks required by isp cam */
static const char * const mtk_isp_clks[] = {
	"CAMSYS_CAM_CGPDN", "CAMSYS_CAMTG_CGPDN"
};

static void isp_dumpdmastat(struct isp_device *isp_dev)
{
	dev_err(isp_dev->dev,
		"IMGO:0x%x, RRZO:0x%x, AAO=0x%x, AFO=0x%x, LMVO=0x%x\n",
		readl(isp_dev->regs + REG_IMGO_ERR_STAT),
		readl(isp_dev->regs + REG_RRZO_ERR_STAT),
		readl(isp_dev->regs + REG_AAO_ERR_STAT),
		readl(isp_dev->regs + REG_AFO_ERR_STAT),
		readl(isp_dev->regs + REG_LMVO_ERR_STAT));
	dev_err(isp_dev->dev,
		"LCSO=0x%x, PSO=0x%x, FLKO=0x%x, BPCI:0x%x, LSCI=0x%x\n",
		readl(isp_dev->regs + REG_LCSO_ERR_STAT),
		readl(isp_dev->regs + REG_PSO_ERR_STAT),
		readl(isp_dev->regs + REG_FLKO_ERR_STAT),
		readl(isp_dev->regs + REG_BPCI_ERR_STAT),
		readl(isp_dev->regs + REG_LSCI_ERR_STAT));
}

static void mtk_isp_notify(struct mtk_isp_p1_ctx *isp_ctx,
			   unsigned int frame_id,
			   unsigned int request_id,
			   enum mtk_cam_ctx_frame_data_state state)
{
	struct mtk_isp_p1_drv_data *drv_data = p1_ctx_to_drv(isp_ctx);
	struct device *dev = &drv_data->p1_dev.pdev->dev;
	struct mtk_cam_ctx_finish_param fram_param;

	fram_param.frame_id = frame_id;
	fram_param.state = state;
	fram_param.sequence = request_id;
	dev_dbg(dev, "frame_id(%d) sequence(%d)\n",
		fram_param.frame_id,
		fram_param.sequence);
	mtk_cam_ctx_core_job_finish(&drv_data->cam_dev.ctx, &fram_param);
}

static void isp_deque_work_queue(struct work_struct *work)
{
	struct mtk_isp_queue_job *isp_composer_work =
	    container_of(work, struct mtk_isp_queue_job, frame_work);
	struct isp_device *isp_dev = isp_composer_work->isp_dev;
	struct isp_p1_device *p1_dev = get_p1_device(isp_dev->dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct device *dev = isp_dev->dev;
	struct mtk_cam_ctx *dev_ctx = &(p1_ctx_to_drv(isp_ctx))->cam_dev.ctx;
	struct mtk_cam_dev_stat_event_data event_data;
	struct mtk_isp_queue_job *framejob, *tmp;
	unsigned long flags;
	int request_num = isp_composer_work->request_num;

	/* Pull dequeue work of irq event or ready frame */
	spin_lock_irqsave(&isp_ctx->p1_dequeue_list.lock, flags);
	isp_composer_work =
			list_first_entry
				(&isp_ctx->p1_dequeue_list.queue,
				 struct mtk_isp_queue_job,
				 list_entry);
	list_del(&isp_composer_work->list_entry);
	isp_ctx->p1_dequeue_list.queue_cnt--;
	spin_unlock_irqrestore(&isp_ctx->p1_dequeue_list.lock, flags);

	/* Notify specific HW events to user space */
	if ((isp_composer_work->irq_status & (VS_INT_ST | SW_PASS1_DON_ST)) |
		(isp_composer_work->dma_status & (AFO_DONE_ST))) {
		event_data.frame_number = isp_dev->sof_count;
		event_data.irq_status_mask = isp_composer_work->irq_status;
		event_data.dma_status_mask = isp_composer_work->dma_status;
		mtk_cam_ctx_queue_event_dev_state(dev_ctx,
						  &event_data);
		dev_dbg(dev, "event IRQ(0x%x) DMA(0x%x) is sent\n",
			event_data.irq_status_mask,
			event_data.dma_status_mask);
	}

    /* Only handle SW_PASS1_DONE_ST ISR event */
	if (!(isp_composer_work->irq_status & SW_PASS1_DON_ST)) {
		kfree(isp_composer_work);
		return;
	}

	/* Match dequeue work and enqueue frame */
	spin_lock(&isp_ctx->p1_enqueue_list.lock);
	list_for_each_entry_safe(framejob, tmp, &isp_ctx->p1_enqueue_list.queue,
				 list_entry) {
		dev_dbg(dev, "%s req_num=%d, isp_composer_work->req_num=%d\n",
			__func__, framejob->request_num, request_num);
		/* Match by the en-queued request number */
		if (framejob->request_num == request_num) {
			/* Pass to user space */
			mtk_isp_notify(isp_ctx,
				       framejob->frame_id,
				       framejob->request_num,
				       MTK_CAM_CTX_FRAME_DATA_DONE);
			isp_ctx->p1_enqueue_list.queue_cnt--;
			dev_dbg(dev,
				"frame(request_num=%d) is finished, queue_cnt(%d)\n",
				framejob->request_num,
				isp_ctx->p1_enqueue_list.queue_cnt);

			/* remove only when frame ready */
			list_del(&framejob->list_entry);
			kfree(framejob);
			break;
		} else if (framejob->request_num < request_num) {
			/* Pass to user space for frame drop */
			mtk_isp_notify(isp_ctx,
				       framejob->frame_id,
				       framejob->request_num,
				       MTK_CAM_CTX_FRAME_DATA_ERROR);
			isp_ctx->p1_enqueue_list.queue_cnt--;
			dev_dbg(dev, "frame(request_num=%d) drop, queue_cnt(%d)\n",
				framejob->request_num,
				isp_ctx->p1_enqueue_list.queue_cnt);

			/* remove only drop frame */
			list_del(&framejob->list_entry);
			kfree(framejob);
		}
	}
	kfree(isp_composer_work);
	spin_unlock(&isp_ctx->p1_enqueue_list.lock);
}

static int irq_handle_sof(struct isp_device *isp_dev,
			  dma_addr_t base_addr,
			  unsigned int frame_num)
{
	unsigned int cq_addr_index;
	struct isp_p1_device *p1_dev = get_p1_device(isp_dev->dev);
	int cq_num = atomic_read(&p1_dev->isp_ctx.composed_frame_id);

	if (cq_num > frame_num) {
		cq_addr_index = frame_num % CQ_BUFFER_COUNT;

		writel(base_addr +
			(phys_addr_t)(CQ_ADDRESS_OFFSET * cq_addr_index),
			isp_dev->regs + REG_CQ_THR0_BASEADDR);
		dev_dbg(isp_dev->dev,
			"SOF_INT_ST cq_num:%d, frame_num:%d cq_addr:%d",
			cq_num, frame_num, cq_addr_index);
	} else {
		dev_dbg(isp_dev->dev,
			"SOF_INT_ST cq_num:%d, frame_num:%d",
			cq_num, frame_num);
	}

	isp_dev->sof_count += 1;

	return cq_num;
}

static int irq_handle_notify_event(struct isp_device *isp_dev,
				   unsigned int irqstatus,
				   unsigned int dmastatus)
{
	struct isp_p1_device *p1_dev = get_p1_device(isp_dev->dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct mtk_isp_queue_job *isp_composer_work = NULL;
	unsigned long flags;

	isp_composer_work = kzalloc(sizeof(*isp_composer_work), GFP_ATOMIC);

	isp_composer_work->isp_dev = isp_dev;
	isp_composer_work->request_num = isp_dev->current_frame;
	isp_composer_work->irq_status = (irqstatus & INT_ST_MASK_CAM);
	isp_composer_work->dma_status = (dmastatus & DMA_ST_MASK_CAM);

	spin_lock_irqsave(&isp_ctx->p1_dequeue_list.lock, flags);
	list_add_tail(&isp_composer_work->list_entry,
		      &isp_ctx->p1_dequeue_list.queue);
	isp_ctx->p1_dequeue_list.queue_cnt++;
	INIT_WORK(&isp_composer_work->frame_work, isp_deque_work_queue);
	queue_work(isp_ctx->p1_dequeue_workq, &isp_composer_work->frame_work);
	spin_unlock_irqrestore(&isp_ctx->p1_dequeue_list.lock, flags);

	dev_dbg(isp_dev->dev,
		"%s notify IRQ status (0x%x) DMA status (0x%x) for req_num: %d\n",
		__func__,
		isp_composer_work->irq_status,
		isp_composer_work->dma_status,
		isp_composer_work->request_num);

	return 0;
}

irqreturn_t isp_irq_cam(int irq, void *data)
{
	struct isp_device *isp_dev = (struct isp_device *)data;
	struct isp_p1_device *p1_dev = get_p1_device(isp_dev->dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct device *dev = isp_dev->dev;
	unsigned int cardinalnum = 0, cq_num = 0, hw_frame_num = 0;
	unsigned int irqstatus, errstatus, warnstatus, dmastatus;
	unsigned long flags;
	int stream_on = atomic_read(&isp_ctx->isp_stream_cnt);

	/* Check the streaming is off or not */
	if (stream_on == 0)
		return IRQ_HANDLED;

	cardinalnum = isp_dev->isp_hw_module - ISP_CAM_A_IDX;

	spin_lock_irqsave(&isp_dev->spinlock_irq, flags);
	irqstatus = readl(isp_dev->regs + REG_CTL_RAW_INT_STAT);
	dmastatus =	readl(isp_dev->regs + REG_CTL_RAW_INT2_STAT);
	hw_frame_num = readl(isp_dev->regs + REG_HW_FRAME_NUM);
	spin_unlock_irqrestore(&isp_dev->spinlock_irq, flags);

    /* Ignore unnecessary IRQ */
	if (irqstatus == 0)
		return IRQ_HANDLED;

	errstatus = irqstatus & INT_ST_MASK_CAM_ERR;
	warnstatus = irqstatus & INT_ST_MASK_CAM_WARN;
	irqstatus = irqstatus & INT_ST_MASK_CAM;

	/* sof , done order chech . */
	spin_lock_irqsave(&isp_dev->spinlock_irq, flags);
	if ((irqstatus & HW_PASS1_DON_ST) && (irqstatus & SOF_INT_ST)) {
		dev_warn(dev,
			 "isp sof_don block, %d\n",
			 isp_dev->sof_count);

		/* notify IRQ event and enque ready frame */
		irq_handle_notify_event(isp_dev, irqstatus, dmastatus);
		isp_dev->current_frame = hw_frame_num;
	} else {
		if (irqstatus & SOF_INT_ST)
			isp_dev->current_frame = hw_frame_num;

		if ((irqstatus & INT_ST_MASK_CAM) ||
		    (dmastatus & DMA_ST_MASK_CAM))
			irq_handle_notify_event(isp_dev, irqstatus, dmastatus);
	}
	spin_unlock_irqrestore(&isp_dev->spinlock_irq, flags);

	if (irqstatus & SOF_INT_ST)
		cq_num = irq_handle_sof(isp_dev, isp_ctx->scp_mem_iova,
					hw_frame_num);

	if (irqstatus & SW_PASS1_DON_ST) {
		int num = atomic_read(&isp_ctx->num_frame_composing);

		if (num > 0) {
			atomic_dec_return(&isp_ctx->num_frame_composing);
			dev_dbg(dev, "SW_PASS1_DON_ST queued frame:%d\n", num);
			/* Notify TX thread to send if TX frame is blocked */
			if (num >= ISP_FRAME_COMPOSING_MAX_NUM)
				wake_up_interruptible
					(&isp_ctx->composer_tx_thread.wq);
		}
	}

	/* check ISP error status */
	if (errstatus) {
		dev_err(dev,
			"raw_int_err:0x%x/0x%x, raw_int3_err:0x%x\n",
			irqstatus, warnstatus, errstatus);

		/* show DMA errors in detail */
		if (errstatus & DMA_ERR_ST)
			isp_dumpdmastat(isp_dev);
	}

	if (irqstatus & INT_ST_LOG_MASK_CAM)
		dev_dbg(dev, IRQ_STAT_STR,
			'A' + cardinalnum,
			isp_dev->sof_count,
			irqstatus,
			dmastatus,
			hw_frame_num,
			cq_num);
	return IRQ_HANDLED;
}

static int enable_sys_clock(struct isp_p1_device *p1_dev)
{
	struct device *dev = &p1_dev->pdev->dev;
	int ret;

	dev_info(dev, "- %s dev id:%d\n", __func__, dev->id);

	ret = clk_bulk_prepare_enable(p1_dev->isp_clk.num_clks,
				      p1_dev->isp_clk.clk_list);
	if (ret < 0)
		goto clk_err;
	return 0;
clk_err:
	dev_err(dev, "cannot pre-en isp_cam clock:%d\n", ret);
	clk_bulk_disable_unprepare(p1_dev->isp_clk.num_clks,
				   p1_dev->isp_clk.clk_list);
	return ret;
}

static void disable_sys_clock(struct isp_p1_device *p1_dev)
{
	struct device *dev = &p1_dev->pdev->dev;

	dev_info(dev, "- %s dev id:%d\n", __func__, dev->id);
	clk_bulk_disable_unprepare(p1_dev->isp_clk.num_clks,
				   p1_dev->isp_clk.clk_list);
}

static int mtk_isp_probe(struct platform_device *pdev)
{
	struct mtk_isp_p1_drv_data *drv_data;
	struct isp_p1_device *p1_dev = NULL;
	struct mtk_isp_p1_ctx *isp_ctx;
	struct isp_device *isp_dev = NULL;
	struct device *dev = &pdev->dev;
	struct resource *res = NULL;
	int ret;
	int i = 0;

	/* Allocate context */
	drv_data = devm_kzalloc(dev, sizeof(*drv_data), GFP_KERNEL);
	if (!drv_data)
		return -ENOMEM;

	dev_set_drvdata(dev, drv_data);
	p1_dev = &drv_data->p1_dev;
	isp_ctx = &p1_dev->isp_ctx;
	p1_dev->pdev = pdev;
	p1_dev->isp_devs =
		devm_kzalloc(dev,
			     sizeof(struct isp_device) * ISP_DEV_NODE_NUM,
			     GFP_KERNEL);
	if (!p1_dev->isp_devs)
		return -ENOMEM;

	/* iomap registers */
	for (i = ISP_CAMSYS_CONFIG_IDX; i < ISP_DEV_NODE_NUM; i++) {
		isp_dev = &p1_dev->isp_devs[i];
		isp_dev->isp_hw_module = i;
		isp_dev->dev = dev;
		res = platform_get_resource(pdev, IORESOURCE_MEM, i);
		isp_dev->regs = devm_ioremap_resource(dev, res);

		dev_info(dev, "cam%u, map_addr=0x%lx\n",
			 i, (unsigned long)isp_dev->regs);

		if (!isp_dev->regs)
			return PTR_ERR(isp_dev->regs);

		/* support IRQ from ISP_CAM_A_IDX */
		if (i >= ISP_CAM_A_IDX) {
			/* reg & interrupts index is shifted with 1  */
			isp_dev->irq = platform_get_irq(pdev, i - 1);
			if (isp_dev->irq > 0) {
				ret = devm_request_irq(dev, isp_dev->irq,
						       isp_irq_cam,
						       IRQF_SHARED,
						       dev_driver_string(dev),
						       (void *)isp_dev);
				if (ret) {
					dev_err(dev,
						"request_irq fail, dev(%s) irq=%d\n",
						dev->of_node->name,
						isp_dev->irq);
					return ret;
				}
				dev_info(dev, "Registered irq=%d, ISR: %s\n",
					 isp_dev->irq, dev_driver_string(dev));
			}
		}
		spin_lock_init(&isp_dev->spinlock_irq);
	}

	p1_dev->isp_clk.num_clks = ARRAY_SIZE(mtk_isp_clks);
	p1_dev->isp_clk.clk_list =
		devm_kcalloc(dev,
			     p1_dev->isp_clk.num_clks,
			     sizeof(*p1_dev->isp_clk.clk_list),
			     GFP_KERNEL);
	if (!p1_dev->isp_clk.clk_list)
		return -ENOMEM;

	for (i = 0; i < p1_dev->isp_clk.num_clks; ++i)
		p1_dev->isp_clk.clk_list->id = mtk_isp_clks[i];

	ret = devm_clk_bulk_get(dev,
				p1_dev->isp_clk.num_clks,
				p1_dev->isp_clk.clk_list);
	if (ret) {
		dev_err(dev, "cannot get isp cam clock:%d\n", ret);
		return ret;
	}

	/* initialize the v4l2 common part */
	ret = mtk_cam_dev_core_init(pdev, &drv_data->cam_dev);
	if (ret)
		return ret;

	spin_lock_init(&isp_ctx->p1_enqueue_list.lock);
	spin_lock_init(&isp_ctx->p1_dequeue_list.lock);
	atomic_set(&p1_dev->isp_ctx.isp_user_cnt, 0);
	pm_runtime_enable(dev);

	return 0;
}

static int mtk_isp_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mtk_isp_p1_drv_data *drv_data = dev_get_drvdata(dev);

	pm_runtime_disable(dev);
	mtk_cam_dev_core_release(pdev, &drv_data->cam_dev);

	return 0;
}

static int mtk_isp_suspend(struct device *dev)
{
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct isp_device *isp_dev;
	unsigned int reg_val;
	int usercount, module;

	module = p1_dev->isp_ctx.isp_hw_module;
	usercount = atomic_read(&p1_dev->isp_ctx.isp_user_cnt);

	dev_dbg(dev, "- %s:%d\n", __func__, usercount);

	/* If no user count, no further action */
	if (!usercount)
		return 0;

	isp_dev = &p1_dev->isp_devs[module];
	reg_val = readl(isp_dev->regs + REG_TG_VF_CON);
	if (reg_val & VFDATA_EN_BIT) {
		dev_dbg(dev, "Cam:%d suspend, disable VF\n", module);
		/* disable VF */
		writel((reg_val & (~VFDATA_EN_BIT)),
		       isp_dev->regs + REG_TG_VF_CON);
		/*
		 * After VF enable, The TG frame count will be reset to 0;
		 */
		reg_val = readl(isp_dev->regs + REG_TG_SEN_MODE);
		writel((reg_val & (~CMOS_EN_BIT)),
		       isp_dev->regs +  + REG_TG_SEN_MODE);
	}

	disable_sys_clock(p1_dev);

	return 0;
}

static int mtk_isp_resume(struct device *dev)
{
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct isp_device *isp_dev;
	unsigned int reg_val;
	int module, usercount, streamon;

	module = p1_dev->isp_ctx.isp_hw_module;
	usercount = atomic_read(&p1_dev->isp_ctx.isp_user_cnt);

	dev_dbg(dev, "- %s:%d\n", __func__, usercount);

	/* If no user count, no further action */
	if (!usercount)
		return 0;

	enable_sys_clock(p1_dev);

	streamon = atomic_read(&p1_dev->isp_ctx.isp_stream_cnt);
	if (streamon) {
		isp_dev = &p1_dev->isp_devs[module];
		dev_dbg(dev, "Cam:%d resume,enable VF\n", module);
		/* Enable CMOS */
		reg_val = readl(isp_dev->regs + REG_TG_SEN_MODE);
		writel((reg_val | CMOS_EN_BIT),
		       isp_dev->regs + REG_TG_SEN_MODE);
		/* Enable VF */
		reg_val = readl(isp_dev->regs + REG_TG_VF_CON);
		writel((reg_val | VFDATA_EN_BIT),
		       isp_dev->regs + REG_TG_VF_CON);
	}
	return 0;
}

static int isp_init_context(struct isp_p1_device *p1_dev)
{
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	int i;

	isp_ctx->p1_dequeue_workq =
		create_singlethread_workqueue("isp_dequeue");
	if (!isp_ctx->p1_dequeue_workq)
		return -ENOMEM;

	INIT_LIST_HEAD(&isp_ctx->p1_enqueue_list.queue);
	isp_ctx->p1_enqueue_list.queue_cnt = 0;

	INIT_LIST_HEAD(&isp_ctx->p1_dequeue_list.queue);
	isp_ctx->p1_dequeue_list.queue_cnt = 0;

	for (i = 0; i < ISP_DEV_NODE_NUM; i++)
		spin_lock_init(&p1_dev->isp_devs[i].spinlock_irq);

	spin_lock_init(&isp_ctx->p1_enqueue_list.lock);
	spin_lock_init(&isp_ctx->p1_dequeue_list.lock);
	spin_lock_init(&isp_ctx->composer_txlist.lock);
	spin_lock_init(&isp_ctx->composer_eventlist.lock);

	return 0;
}

static int isp_uninit_context(struct isp_p1_device *p1_dev)
{
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct mtk_isp_queue_job *framejob, *tmp_framejob;
	unsigned long flags;

	flush_workqueue(isp_ctx->p1_dequeue_workq);
	destroy_workqueue(isp_ctx->p1_dequeue_workq);
	isp_ctx->p1_dequeue_workq = NULL;

	spin_lock_irq(&isp_ctx->p1_enqueue_list.lock);
	list_for_each_entry_safe(framejob, tmp_framejob,
				 &isp_ctx->p1_enqueue_list.queue, list_entry) {
		list_del(&framejob->list_entry);
		kfree(framejob);
	}
	isp_ctx->p1_enqueue_list.queue_cnt = 0;
	spin_unlock_irq(&isp_ctx->p1_enqueue_list.lock);

	spin_lock_irqsave(&isp_ctx->p1_dequeue_list.lock, flags);
	list_for_each_entry_safe(framejob, tmp_framejob,
				 &isp_ctx->p1_dequeue_list.queue, list_entry) {
		list_del(&framejob->list_entry);
		kfree(framejob);
	}
	isp_ctx->p1_dequeue_list.queue_cnt = 0;
	spin_unlock_irqrestore(&isp_ctx->p1_dequeue_list.lock, flags);

	atomic_set(&isp_ctx->isp_user_cnt, 0);
	atomic_set(&isp_ctx->isp_stream_cnt, 0);

	return 0;
}

/* Utility functions */
static unsigned int get_sensor_pixel_id(unsigned int fmt)
{
	switch (fmt) {
	case MEDIA_BUS_FMT_SBGGR8_1X8:
	case MEDIA_BUS_FMT_SBGGR10_1X10:
	case MEDIA_BUS_FMT_SBGGR12_1X12:
	case MEDIA_BUS_FMT_SBGGR14_1X14:
		return raw_pxl_id_b;
	case MEDIA_BUS_FMT_SGBRG8_1X8:
	case MEDIA_BUS_FMT_SGBRG10_1X10:
	case MEDIA_BUS_FMT_SGBRG12_1X12:
	case MEDIA_BUS_FMT_SGBRG14_1X14:
		return raw_pxl_id_gb;
	case MEDIA_BUS_FMT_SGRBG8_1X8:
	case MEDIA_BUS_FMT_SGRBG10_1X10:
	case MEDIA_BUS_FMT_SGRBG12_1X12:
	case MEDIA_BUS_FMT_SGRBG14_1X14:
		return raw_pxl_id_gr;
	case MEDIA_BUS_FMT_SRGGB8_1X8:
	case MEDIA_BUS_FMT_SRGGB10_1X10:
	case MEDIA_BUS_FMT_SRGGB12_1X12:
	case MEDIA_BUS_FMT_SRGGB14_1X14:
		return raw_pxl_id_r;
	default:
		return raw_pxl_id_b;
	}
}

static unsigned int get_sensor_fmt(unsigned int fmt)
{
	switch (fmt) {
	case MEDIA_BUS_FMT_SBGGR8_1X8:
	case MEDIA_BUS_FMT_SGBRG8_1X8:
	case MEDIA_BUS_FMT_SGRBG8_1X8:
	case MEDIA_BUS_FMT_SRGGB8_1X8:
		return img_fmt_bayer8;
	case MEDIA_BUS_FMT_SBGGR10_1X10:
	case MEDIA_BUS_FMT_SGBRG10_1X10:
	case MEDIA_BUS_FMT_SGRBG10_1X10:
	case MEDIA_BUS_FMT_SRGGB10_1X10:
		return img_fmt_bayer10;
	case MEDIA_BUS_FMT_SBGGR12_1X12:
	case MEDIA_BUS_FMT_SGBRG12_1X12:
	case MEDIA_BUS_FMT_SGRBG12_1X12:
	case MEDIA_BUS_FMT_SRGGB12_1X12:
		return img_fmt_bayer12;
	case MEDIA_BUS_FMT_SBGGR14_1X14:
	case MEDIA_BUS_FMT_SGBRG14_1X14:
	case MEDIA_BUS_FMT_SGRBG14_1X14:
	case MEDIA_BUS_FMT_SRGGB14_1X14:
		return img_fmt_bayer14;
	default:
		return img_fmt_unknown;
	}
}

static unsigned int get_img_fmt(unsigned int fourcc)
{
	switch (fourcc) {
	case V4L2_PIX_FMT_MTISP_B8:
		return img_fmt_bayer8;
	case V4L2_PIX_FMT_MTISP_F8:
		return img_fmt_fg_bayer8;
	case V4L2_PIX_FMT_MTISP_B10:
		return img_fmt_bayer10;
	case V4L2_PIX_FMT_MTISP_F10:
		return img_fmt_fg_bayer10;
	case V4L2_PIX_FMT_MTISP_B12:
		return img_fmt_bayer12;
	case V4L2_PIX_FMT_MTISP_F12:
		return img_fmt_fg_bayer12;
	case V4L2_PIX_FMT_MTISP_B14:
		return img_fmt_bayer14;
	case V4L2_PIX_FMT_MTISP_F14:
		return img_fmt_fg_bayer14;
	default:
		return img_fmt_unknown;
	}
}

static unsigned int get_pixel_byte(unsigned int fourcc)
{
	switch (fourcc) {
	case V4L2_PIX_FMT_MTISP_U8:
	case V4L2_PIX_FMT_MTISP_B8:
	case V4L2_PIX_FMT_MTISP_F8:
		return 8;
	case V4L2_PIX_FMT_MTISP_U10:
	case V4L2_PIX_FMT_MTISP_B10:
	case V4L2_PIX_FMT_MTISP_F10:
		return 10;
	case V4L2_PIX_FMT_MTISP_U12:
	case V4L2_PIX_FMT_MTISP_B12:
	case V4L2_PIX_FMT_MTISP_F12:
		return 12;
	case V4L2_PIX_FMT_MTISP_U14:
	case V4L2_PIX_FMT_MTISP_B14:
	case V4L2_PIX_FMT_MTISP_F14:
		return 14;
	default:
		return 10;
	}
}

static unsigned int query_imgo_pix_mode_align_size(unsigned int size,
						   unsigned int pix_mode)
{
	switch (pix_mode) {
	case default_pixel_mode:
	case four_pixel_mode:
		return ALIGN(size, 8);
	case two_pixel_mode:
		return ALIGN(size, 4);
	case one_pixel_mode:
		return ALIGN(size, 2);
	default:
		break;
	}
	return 0;
}

static unsigned int query_rrzo_pix_mode_align_size(unsigned int size,
						   unsigned int pix_mode,
						   unsigned int img_format)
{
	switch (pix_mode) {
	case default_pixel_mode:
	case four_pixel_mode:
		return ALIGN(size, 16);
	case two_pixel_mode:
		return ALIGN(size, 8);
	case one_pixel_mode:
		if (img_format == img_fmt_fg_bayer10)
			return ALIGN(size, 4);
		else
			return ALIGN(size, 8);
	default:
		return ALIGN(size, 16);
	}
	return 0;
}

static bool query_imgo_constraint(struct device *dev,
				  unsigned int img_width,
				  unsigned int img_format,
				  u8 pix_mode,
				  unsigned int *stride)
{
	img_width = ALIGN(img_width, 4);

	switch (img_format) {
	case img_fmt_bayer8:
		*stride = img_width;
		break;
	case img_fmt_bayer10:
		*stride = ALIGN(DIV_ROUND_UP(img_width * 10, 8), 2);
		break;
	case img_fmt_bayer12:
		*stride = ALIGN(DIV_ROUND_UP(img_width * 12, 8), 2);
		break;
	default:
		*stride = 0;
		dev_err(dev, "no support img_format(0x%0x)", img_format);
		return false;
	}

	/* expand stride, instead of shrink width */
	*stride = query_imgo_pix_mode_align_size(*stride, pix_mode);

	dev_dbg(dev,
		"%s: img_width(%d), img_format(0x%0x), pix_mode(%d), stride(%d)\n",
		__func__, img_width, img_format, pix_mode, *stride);
	return true;
}

static bool query_rrzo_constraint(struct device *dev,
				  unsigned int img_width,
				  unsigned int img_format,
				  u8 pix_mode,
				  unsigned int *stride)
{
	img_width = ALIGN(img_width, 4);
	*stride = DIV_ROUND_UP(img_width * 3, 2);

	switch (img_format) {
	case img_fmt_fg_bayer10:
		*stride = DIV_ROUND_UP(*stride * 10, 8);
		break;
	case img_fmt_fg_bayer12:
		*stride = DIV_ROUND_UP(*stride * 12, 8);
		break;
	default:
		*stride = 0;
		dev_dbg(dev, "rrzo no support img_format(%d)",
			img_format);
		return false;
	}

	/* expand stride, instead of shrink width */
	*stride = query_rrzo_pix_mode_align_size(*stride, pix_mode,
						 img_format);

	dev_dbg(dev,
		"%s: img_width(%d), img_format(0x%0x), pix_mode(%d), stride(%d)\n",
		__func__, img_width, img_format, pix_mode, *stride);
	return true;
}

static void composer_deinit_done_cb(void *data)
{
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(data);

	disable_sys_clock(p1_dev);
	/* Notify PM */
	pm_runtime_put_sync(&p1_dev->pdev->dev);
}

/* ISP P1 interface functions */
int mtk_isp_open(struct device *dev,
		 struct mtk_cam_ctx_open_param *param)
{
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	s32 usercount = atomic_inc_return(&isp_ctx->isp_user_cnt);
	phandle rproc_phandle;
	int ret;

	isp_ctx->enabled_dma_ports = param->enabled_dma_ports;

	dev_dbg(dev,
		"open isp_dev = 0x%p, usercount=%d, enabled_dma_ports(0x%x)\n",
		p1_dev, usercount, isp_ctx->enabled_dma_ports);

	if (usercount == 1) {
		p1_dev->vpu_pdev = scp_get_pdev(p1_dev->pdev);
		if (of_property_read_u32(dev->of_node, "mediatek,scp",
					 &rproc_phandle))
			dev_err(dev, "Could not get scp device\n");

		p1_dev->rproc_handle = rproc_get_by_phandle(rproc_phandle);
		dev_dbg(dev, "p1_dev rproc_phandle: %llx",
			 (unsigned long long)p1_dev->rproc_handle);
		if (!p1_dev->rproc_handle)
			dev_err(dev, "Could not get rproc_handle\n");

		rproc_boot(p1_dev->rproc_handle);
		ret = rproc_boot(p1_dev->rproc_handle);
		if (ret < 0) {
			/*
			 * Return 0 if downloading firmware successfully,
			 * otherwise it is failed
			 */
			dev_err(dev,
				"vpu_load_firmware failed\n");
			return -EINVAL;
		}

		isp_init_context(p1_dev);
		/* Notify PM */
		pm_runtime_get_sync(dev);

		if (isp_composer_init(isp_ctx) < 0) {
			dev_err(dev, "isp_composer_init fail\n");
			return -1;
		}

		/* ISP HW INIT */
		isp_ctx->isp_hw_module = ISP_CAM_B_IDX;
		/* Use pure RAW as default HW path */
		isp_ctx->isp_raw_path = ISP_PURE_RAW_PATH;
		isp_composer_hw_init(isp_ctx);
	} else {
		ret = 0;
	}
	dev_dbg(dev, "usercount = %d\n", usercount);
	return ret;
}
EXPORT_SYMBOL(mtk_isp_open);

int mtk_isp_release(struct device *dev)
{
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;

	if (atomic_dec_and_test(&p1_dev->isp_ctx.isp_user_cnt)) {
		isp_composer_hw_deinit(isp_ctx, composer_deinit_done_cb);
		isp_uninit_context(p1_dev);
	}

	/* Clear the frame counters to avoid block IPI commands sending */
	atomic_set(&isp_ctx->num_frame_composing, 0);

	dev_dbg(dev, "%s usercount = %d\n", __func__,
		atomic_read(&p1_dev->isp_ctx.isp_user_cnt));

	return 0;
}
EXPORT_SYMBOL(mtk_isp_release);

int mtk_isp_streamon(struct device *dev)
{
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct mtk_cam_ctx *dev_ctx = &(p1_ctx_to_drv(isp_ctx))->cam_dev.ctx;
	struct p1_config_param config_param;
	struct mtk_cam_dev *cam_dev = mtk_cam_ctx_to_dev(dev_ctx);
	struct mtk_cam_io_connection *cio = &cam_dev->cio;
	struct v4l2_subdev_format sd_format;
	int sensor_ret, sd_width, sd_height;
	s32 count;
	int enable_dma;

	p1_dev->isp_devs[isp_ctx->isp_hw_module].current_frame = 0;
	p1_dev->isp_devs[isp_ctx->isp_hw_module].sof_count = 0;

	dev_dbg(dev, "isp_hw_module(%d) g_fmt on failed(%d)\n",
		isp_ctx->isp_hw_module, sensor_ret);

	isp_ctx->isp_frame_cnt = 1;
	atomic_set(&isp_ctx->composed_frame_id, 0);

	/* Config CQ */
	enable_dma = isp_ctx->enabled_dma_ports;

	/* sensor config */
	sd_format.which = V4L2_SUBDEV_FORMAT_ACTIVE;
	sensor_ret = v4l2_subdev_call(cio->sensor,
				      pad, get_fmt, NULL, &sd_format);

	if (sensor_ret) {
		dev_dbg(dev, "sensor(%s) g_fmt on failed(%d)\n",
			cio->sensor->entity.name, sensor_ret);
		return -EPERM;
	}

	dev_dbg(dev,
		"sensor get_fmt ret=%d, w=%d, h=%d, code=0x%x, field=%d, color=%d\n",
		sensor_ret, sd_format.format.width, sd_format.format.height,
		sd_format.format.code, sd_format.format.field,
		sd_format.format.colorspace);

	config_param.cfg_in_param.continuous = 0x1;
	config_param.cfg_in_param.subsample = 0x0;
	/* fix to one pixel mode in default */
	config_param.cfg_in_param.pixel_mode = one_pixel_mode;
	/* support noraml pattern in default */
	config_param.cfg_in_param.data_pattern = 0x0;

	config_param.cfg_in_param.crop.left = 0x0;
	config_param.cfg_in_param.crop.top = 0x0;

	config_param.cfg_in_param.raw_pixel_id =
		get_sensor_pixel_id(sd_format.format.code);
	config_param.cfg_in_param.img_fmt =
		get_sensor_fmt(sd_format.format.code);
	config_param.cfg_in_param.crop.width = sd_format.format.width;
	config_param.cfg_in_param.crop.height = sd_format.format.height;
	sd_width = sd_format.format.width;
	sd_height = sd_format.format.height;

	if ((enable_dma & R_IMGO) == R_IMGO) {
		unsigned int stride = 0;
		struct mtk_cam_ctx_queue imgo_ctx_queue =
			dev_ctx->queue[MTK_CAM_CTX_P1_MAIN_STREAM_OUT];

		config_param.cfg_main_param.pure_raw = isp_ctx->isp_raw_path;
		config_param.cfg_main_param.pure_raw_pack = 1;
		config_param.cfg_main_param.bypass = 0;

		config_param.cfg_main_param.output.img_fmt =
			get_img_fmt(imgo_ctx_queue.fmt.pix_mp.pixelformat);
		config_param.cfg_main_param.output.pixel_byte =
			get_pixel_byte(imgo_ctx_queue.fmt.pix_mp.pixelformat);
		config_param.cfg_main_param.output.size.w =
			imgo_ctx_queue.fmt.pix_mp.width;
		config_param.cfg_main_param.output.size.h =
			imgo_ctx_queue.fmt.pix_mp.height;

		query_imgo_constraint
			(dev,
			 config_param.cfg_main_param.output.size.w,
			 config_param.cfg_main_param.output.img_fmt,
			 config_param.cfg_in_param.pixel_mode,
			 &stride);
		config_param.cfg_main_param.output.size.stride = stride;
		config_param.cfg_main_param.output.size.xsize = stride;

		config_param.cfg_main_param.output.crop.left = 0x0;
		config_param.cfg_main_param.output.crop.top = 0x0;

		config_param.cfg_main_param.output.crop.width = sd_width;
		config_param.cfg_main_param.output.crop.height = sd_height;

		WARN_ONCE(imgo_ctx_queue.fmt.pix_mp.width > sd_width ||
			  imgo_ctx_queue.fmt.pix_mp.height > sd_height,
			  "img out:%d:%d in:%d:%d",
			  imgo_ctx_queue.fmt.pix_mp.width,
			  sd_width,
			  imgo_ctx_queue.fmt.pix_mp.height,
			  sd_height);

		dev_dbg(dev,
			"imgo pixel_byte:%d img_fmt:0x%x raw:%d\n",
			config_param.cfg_main_param.output.pixel_byte,
			config_param.cfg_main_param.output.img_fmt,
			config_param.cfg_main_param.pure_raw);
		dev_dbg(dev,
			"imgo param:size=(%0dx%0d),stride:%d,xsize:%d,crop=(%0dx%0d)\n",
			config_param.cfg_main_param.output.size.w,
			config_param.cfg_main_param.output.size.h,
			config_param.cfg_main_param.output.size.stride,
			config_param.cfg_main_param.output.size.xsize,
			config_param.cfg_main_param.output.crop.width,
			config_param.cfg_main_param.output.crop.height);
	} else {
		config_param.cfg_main_param.bypass = 1;
	}

	if ((enable_dma & R_RRZO) == R_RRZO) {
		unsigned int stride = 0;
		struct mtk_cam_ctx_queue rrzo_ctx_queue =
			dev_ctx->queue[MTK_CAM_CTX_P1_PACKED_BIN_OUT];

		config_param.cfg_resize_param.bypass = 0;
		config_param.cfg_resize_param.output.img_fmt =
			get_img_fmt(rrzo_ctx_queue.fmt.pix_mp.pixelformat);
		config_param.cfg_resize_param.output.pixel_byte =
			get_pixel_byte(rrzo_ctx_queue.fmt.pix_mp.pixelformat);
		config_param.cfg_resize_param.output.size.w =
					rrzo_ctx_queue.fmt.pix_mp.width;
		config_param.cfg_resize_param.output.size.h =
					rrzo_ctx_queue.fmt.pix_mp.height;

		query_rrzo_constraint
			(dev,
			 config_param.cfg_resize_param.output.size.w,
			 config_param.cfg_resize_param.output.img_fmt,
			 config_param.cfg_in_param.pixel_mode,
			 &stride);
		config_param.cfg_resize_param.output.size.stride = stride;
		config_param.cfg_resize_param.output.size.xsize = stride;

		config_param.cfg_resize_param.output.crop.left = 0x0;
		config_param.cfg_resize_param.output.crop.top = 0x0;
		config_param.cfg_resize_param.output.crop.width = sd_width;
		config_param.cfg_resize_param.output.crop.height = sd_height;

		WARN_ONCE(rrzo_ctx_queue.fmt.pix_mp.width > sd_width ||
			  rrzo_ctx_queue.fmt.pix_mp.height > sd_height,
			  "rrz out:%d:%d in:%d:%d",
			  rrzo_ctx_queue.fmt.pix_mp.width,
			  sd_width,
			  rrzo_ctx_queue.fmt.pix_mp.height,
			  sd_height);

		dev_dbg(dev, "rrzo pixel_byte:%d img_fmt:0x%x\n",
			config_param.cfg_resize_param.output.pixel_byte,
			config_param.cfg_resize_param.output.img_fmt);
		dev_dbg(dev,
			"rrzo param:size:=(%0dx%0d),stride:%d,xsize:%d,crop=(%0dx%0d)\n",
			config_param.cfg_resize_param.output.size.w,
			config_param.cfg_resize_param.output.size.h,
			config_param.cfg_resize_param.output.size.stride,
			config_param.cfg_resize_param.output.size.xsize,
			config_param.cfg_resize_param.output.crop.width,
			config_param.cfg_resize_param.output.crop.height);
	} else {
		config_param.cfg_resize_param.bypass = 1;
	}

	/* Configure meta DMAs info. */
	config_param.cfg_meta_param.enabled_meta_dmas = enable_dma;

	isp_composer_hw_config(isp_ctx, &config_param);

	/* Stream on */
	count = atomic_inc_return(&isp_ctx->isp_stream_cnt);
	dev_dbg(dev, "%s count:%d\n", __func__, count);
	isp_composer_stream(isp_ctx, 1);
	return 0;
}
EXPORT_SYMBOL(mtk_isp_streamon);

int mtk_isp_streamoff(struct device *dev)
{
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	s32 count;

	count = atomic_dec_return(&isp_ctx->isp_stream_cnt);
	dev_dbg(dev, "%s stream count:%d\n", __func__, count);

	/* Clear the frame counters to avoid block IPI commands sending */
	atomic_set(&isp_ctx->num_frame_composing, 0);
	isp_composer_stream(isp_ctx, 0);

	return 0;
}
EXPORT_SYMBOL(mtk_isp_streamoff);

int mtk_isp_enqueue(struct device *dev,
		    struct mtk_cam_ctx_start_param *frameparamsbase)
{
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct p1_frame_param frameparams;
	struct mtk_isp_queue_job *framejob;
	struct mtk_cam_ctx_buffer **bundle_buffers;
	u32 i;

	framejob = kzalloc(sizeof(*framejob), GFP_ATOMIC);
	memset(framejob, 0, sizeof(*framejob));
	bundle_buffers = &frameparamsbase->frame_bundle->buffers[0];
	memset(&frameparams, 0, sizeof(frameparams));

	if (bundle_buffers[MTK_CAM_CTX_P1_META_IN_0]) {
		frameparams.tuning_addr.iova =
			bundle_buffers[MTK_CAM_CTX_P1_META_IN_0]->daddr;
		frameparams.tuning_addr.pa =
			bundle_buffers[MTK_CAM_CTX_P1_META_IN_0]->paddr;
		dev_dbg(dev, "tuning_addr.pa:0x%x iova:0x%x\n",
			frameparams.tuning_addr.pa,
			frameparams.tuning_addr.iova);
	}

	/* Image output */
	if (bundle_buffers[MTK_CAM_CTX_P1_MAIN_STREAM_OUT]) {
		frameparams.frame_num = isp_ctx->isp_frame_cnt++;
		frameparams.sof_idx =
			p1_dev->isp_devs[isp_ctx->isp_hw_module].sof_count;

		dev_dbg(dev, "sof(%d), frame_num(%d)\n",
			frameparams.sof_idx,
			frameparams.frame_num);

		frameparams.img_dma_buffers[0].buffer.iova =
			bundle_buffers[MTK_CAM_CTX_P1_MAIN_STREAM_OUT]->daddr;
		frameparams.img_dma_buffers[0].buffer.pa =
			bundle_buffers[MTK_CAM_CTX_P1_MAIN_STREAM_OUT]->paddr;
		dev_dbg(dev, "main stream address pa:0x%x iova:0x%x\n",
			frameparams.img_dma_buffers[0].buffer.pa,
			frameparams.img_dma_buffers[0].buffer.iova);
	}

	framejob->frame_id = frameparamsbase->frame_bundle->id;
	framejob->request_num = frameparams.frame_num;

	spin_lock(&isp_ctx->p1_enqueue_list.lock);
	list_add_tail(&framejob->list_entry, &isp_ctx->p1_enqueue_list.queue);
	isp_ctx->p1_enqueue_list.queue_cnt++;
	spin_unlock(&isp_ctx->p1_enqueue_list.lock);

	/* Resize output */
	if (bundle_buffers[MTK_CAM_CTX_P1_PACKED_BIN_OUT]) {
		frameparams.img_dma_buffers[1].buffer.iova =
			bundle_buffers[MTK_CAM_CTX_P1_PACKED_BIN_OUT]->daddr;
		frameparams.img_dma_buffers[1].buffer.pa =
			bundle_buffers[MTK_CAM_CTX_P1_PACKED_BIN_OUT]->paddr;
		dev_dbg(dev, "packed out address:0x%x iova:0x%x\n",
			frameparams.img_dma_buffers[1].buffer.pa,
			frameparams.img_dma_buffers[1].buffer.iova);
	}

	/* Meta output DMAs */
	for (i = 0; i < MAX_META_DMA_NODES; i++) {
		if (bundle_buffers[MTK_CAM_CTX_P1_META_OUT_0 + i]) {
			frameparams.meta_addrs[i].iova =
			  bundle_buffers[MTK_CAM_CTX_P1_META_OUT_0 + i]->daddr;
			frameparams.meta_addrs[i].pa =
			  bundle_buffers[MTK_CAM_CTX_P1_META_OUT_0 + i]->paddr;
		} else {
			frameparams.meta_addrs[i].iova = 0;
			frameparams.meta_addrs[i].pa = 0;
		}
	}

	isp_composer_enqueue(isp_ctx, &frameparams, VPU_ISP_FRAME);
	dev_dbg(dev, "bundle id(0x%x) frame_num(%d) is queued cnt:(%d)\n",
		frameparamsbase->frame_bundle->id,
		frameparams.frame_num,
		isp_ctx->p1_enqueue_list.queue_cnt);

	return 0;
}
EXPORT_SYMBOL(mtk_isp_enqueue);

static const struct dev_pm_ops mtk_isp_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(mtk_isp_suspend, mtk_isp_resume)
	SET_RUNTIME_PM_OPS(mtk_isp_suspend, mtk_isp_resume, NULL)
};

static struct platform_driver mtk_isp_driver = {
	.probe   = mtk_isp_probe,
	.remove  = mtk_isp_remove,
	.driver  = {
		.name  = ISP_DEV_NAME,
		.of_match_table = mtk_isp_of_ids,
		.pm     = &mtk_isp_pm_ops,
	}
};

module_platform_driver(mtk_isp_driver);

MODULE_DESCRIPTION("Camera ISP driver");
MODULE_LICENSE("GPL");
