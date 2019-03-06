/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (C) 2018 MediaTek Inc.
 * Author: Holmes Chiou <holmes.chiou@mediatek.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

#ifndef __MTK_DIP_CORE_H
#define __MTK_DIP_CORE_H

#include <linux/clk.h>

#include "mtk-img-ipi.h"
#include "mtk_dip-dev.h"

enum dip_user_state {
	DIP_STATE_INIT	= 0,
	DIP_STATE_STREAMON,
	DIP_STATE_STREAMOFF
};

struct dip_frame_job {
	struct img_frameparam fparam;
	int sequence;
};

struct dip_user_id {
	struct list_head list_entry;
	u16 id;
	u32 num;
	u16 state;
};

struct dip_subframe {
	struct img_addr buffer;
	struct sg_table table;
	struct img_sw_addr config_data;
	struct img_addr tuning_buf;
	struct img_sw_addr frameparam;
	struct list_head list_entry;
};

struct dip_queue {
	struct list_head queue;
	struct mutex queuelock; /* protect queue and queue_cnt */
	u32 queue_cnt;
};

struct dip_joblist {
	struct list_head queue;
	spinlock_t queuelock; /* protect queue and queue_cnt */
	u32 queue_cnt;
};

struct dip_thread {
	struct task_struct *thread;
	wait_queue_head_t wq;
};

struct mtk_dip_work {
	struct list_head	    list_entry;
	struct img_ipi_frameparam   frameparams;
	struct dip_user_id          *user_id;
};

struct mtk_dip_submit_work {
	struct work_struct          frame_work;
	struct mtk_dip_hw_ctx          *dip_ctx;
};

struct mtk_mdpcb_work {
	struct work_struct		frame_work;
	struct img_ipi_frameparam	*frameparams;
};

struct DIP_CLK_STRUCT {
	struct clk *DIP_IMG_LARB5;
	struct clk *DIP_IMG_DIP;
};

struct mtk_dip_hw_ctx {
	struct dip_joblist dip_gcejoblist;
	struct dip_queue dip_freebufferlist;
	struct dip_queue dip_usedbufferlist;

	struct dip_thread dip_runner_thread;

	struct dip_queue dip_useridlist;
	struct dip_queue dip_worklist;
	struct workqueue_struct *composer_wq;
	struct mtk_dip_submit_work submit_work;
	wait_queue_head_t composing_wq;
	wait_queue_head_t flushing_wq;
	atomic_t num_composing;	/* increase after ipi */

	/* increase after calling MDP driver */
	atomic_t num_running;

	/*MDP/GCE callback workqueue */
	struct workqueue_struct *mdpcb_workqueue;

	/* for MDP driver  */
	struct platform_device *mdp_pdev;

	/* for VPU driver  */
	struct platform_device *vpu_pdev;
	struct rproc *rproc_handle;

	phys_addr_t scp_workingbuf_addr;

	/* increase after enqueue */
	atomic_t dip_enque_cnt;
	/* increase after Stream ON, decrease when Stream OFF */
	atomic_t dip_stream_cnt;
	/* increase after open, decrease when close */
	atomic_t dip_user_cnt;
};

struct dip_device {
	struct platform_device *pdev;

	struct DIP_CLK_STRUCT dip_clk;

	struct device *larb_dev;

	dev_t dip_devno;
	struct cdev   dip_cdev;
	struct class *dip_class;

	struct mtk_dip_hw_ctx dip_ctx;
};

struct mtk_isp_dip_drv_data {
	struct mtk_dip_dev isp_preview_dev;
	struct mtk_dip_dev isp_capture_dev;
	struct dip_device dip_dev;
};

static inline struct dip_device *get_dip_device(struct device *dev)
{
	struct mtk_isp_dip_drv_data *drv_data =
		dev_get_drvdata(dev);
	if (drv_data)
		return &drv_data->dip_dev;
	else
		return NULL;
}

static inline void frame_param_ipi_to_ctx(struct img_ipi_frameparam *iparam,
					  struct mtk_dip_ctx_finish_param
					  *fparam)
{
	if (!iparam || !fparam) {
		pr_err("frame conversion failed, iparam and fparam can't be NULL\n");
		return;
	}

	fparam->frame_id = iparam->index;
	fparam->timestamp = iparam->timestamp;
	fparam->state = iparam->state;
}

#define dip_dev_to_drv(__dip_dev) \
	container_of(__dip_dev, \
	struct mtk_isp_dip_drv_data, dip_dev)

#define dip_hw_ctx_to_dev(__hw_ctx) \
	container_of(__hw_ctx, \
	struct dip_device, dip_ctx)

#define mtk_dip_fparam_to_job(__fparam) \
	container_of(__fparam,\
	struct dip_frame_job, fparam)

#define mtk_dip_ipi_fparam_to_job(__ipi_fparam) \
	container_of(__ipi_fparam, \
	struct dip_frame_job, \
	fparam.frameparam)

#endif /* __MTK_DIP_CORE_H */

