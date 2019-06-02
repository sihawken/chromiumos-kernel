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

#ifndef _MTK_DIP_HW_H_
#define _MTK_DIP_HW_H_

#include <linux/clk.h>
#include "mtk-img-ipi.h"

#define DIP_COMPOSER_THREAD_TIMEOUT	16U
#define DIP_COMPOSING_MAX_NUM		3
#define DIP_MAX_ERR_COUNT		188U
#define DIP_FLUSHING_WQ_TIMEOUT		(16U * DIP_MAX_ERR_COUNT)

#define DIP_FRM_SZ			(76 * 1024)
#define DIP_SUB_FRM_SZ			(16 * 1024)
#define DIP_TUNING_SZ			(32 * 1024)
#define DIP_COMP_SZ			(24 * 1024)
#define DIP_FRAMEPARAM_SZ		(4 * 1024)

#define DIP_TUNING_OFFSET		DIP_SUB_FRM_SZ
#define DIP_COMP_OFFSET			(DIP_TUNING_OFFSET + DIP_TUNING_SZ)
#define DIP_FRAMEPARAM_OFFSET		(DIP_COMP_OFFSET + DIP_COMP_SZ)
#define DIP_SUB_FRM_DATA_NUM		48
#define DIP_SCP_WORKINGBUF_OFFSET	(5 * 1024 * 1024)

#define MTK_DIP_CLK_NUM 2

enum STREAM_TYPE_ENUM {
	STREAM_UNKNOWN,
	STREAM_BITBLT,
	STREAM_GPU_BITBLT,
	STREAM_DUAL_BITBLT,
	STREAM_2ND_BITBLT,
	STREAM_ISP_IC,
	STREAM_ISP_VR,
	STREAM_ISP_ZSD,
	STREAM_ISP_IP,
	STREAM_ISP_VSS,
	STREAM_ISP_ZSD_SLOW,
	STREAM_WPE,
	STREAM_WPE2,
};

enum mtk_dip_hw_user_state {
	DIP_STATE_INIT	= 0,
	DIP_STATE_OPENED,
	DIP_STATE_STREAMON,
	DIP_STATE_STREAMOFF
};

struct mtk_dip_hw_working_buf {
	phys_addr_t paddr;
	void *vaddr;
	dma_addr_t isp_daddr;
};

struct mtk_dip_hw_subframe {
	struct mtk_dip_hw_working_buf buffer;
	int size;
	struct mtk_dip_hw_working_buf config_data;
	struct mtk_dip_hw_working_buf tuning_buf;
	struct mtk_dip_hw_working_buf frameparam;
	struct list_head list_entry;
};

struct mtk_dip_hw_queue {
	struct list_head queue;
	spinlock_t queuelock; /* protect queue and queue_cnt */
	u32 queue_cnt;
};

enum frame_state {
	FRAME_STATE_INIT = 0,
	FRAME_STATE_COMPOSING,
	FRAME_STATE_RUNNING,
	FRAME_STATE_DONE,
	FRAME_STATE_STREAMOFF,
	FRAME_STATE_ERROR,
	FRAME_STATE_HW_TIMEOUT
};

struct mtk_dip_hw {
	struct clk_bulk_data clks[MTK_DIP_CLK_NUM];
	struct mtk_dip_hw_queue dip_freebufferlist;
	struct mtk_dip_hw_queue dip_usedbufferlist;
	struct workqueue_struct *composer_wq;
	struct workqueue_struct *mdp_wq;
	wait_queue_head_t working_buf_wq;
	wait_queue_head_t flushing_wq;
	atomic_t num_composing;	/* increase after ipi */
	/* increase after calling MDP driver */
	atomic_t num_running;
	/*MDP/GCE callback workqueue */
	struct workqueue_struct *mdpcb_workqueue;
	/* for MDP driver  */
	struct platform_device *mdp_pdev;
	/* for SCP driver  */
	struct platform_device *scp_pdev;
	struct rproc *rproc_handle;
	dma_addr_t scp_workingbuf_addr;
	struct mtk_dip_hw_subframe working_buf[DIP_SUB_FRM_DATA_NUM];
	/* increase after enqueue */
	atomic_t dip_enque_cnt;
	/* increase after stream on, decrease when stream off */
	atomic_t dip_stream_cnt;
	/* increase after open, decrease when close */
	atomic_t dip_user_cnt;
	/* driver internal state */
	atomic_t dip_state;
	/* To serialize request opertion to DIP co-procrosser and hadrware */
	struct mutex hw_op_lock;
	/* To restrict the max number of request be send to SCP */
	struct semaphore sem;
};

static inline void
mtk_dip_wbuf_to_ipi_img_sw_addr(struct img_sw_addr *ipi_addr,
				struct mtk_dip_hw_working_buf *wbuf)
{
	ipi_addr->va = (u64)wbuf->vaddr;
	ipi_addr->pa = (u32)wbuf->paddr;
}

static inline void
mtk_dip_wbuf_to_ipi_img_addr(struct img_addr *ipi_addr,
			     struct mtk_dip_hw_working_buf *wbuf)
{
	ipi_addr->va = (u64)wbuf->vaddr;
	ipi_addr->pa = (u32)wbuf->paddr;
	ipi_addr->iova = (u32)wbuf->isp_daddr;
}

static inline void
mtk_dip_wbuf_to_ipi_tuning_addr(struct tuning_addr *ipi_addr,
				struct mtk_dip_hw_working_buf *wbuf)
{
	ipi_addr->pa = (u32)wbuf->paddr;
	ipi_addr->iova = (u32)wbuf->isp_daddr;
}

int mtk_dip_hw_connect(struct mtk_dip_hw *dip_hw);
void mtk_dip_hw_disconnect(struct mtk_dip_hw *dip_hw);
int mtk_dip_hw_working_buf_pool_init(struct mtk_dip_hw *dip_hw);
void mtk_dip_hw_working_buf_pool_release(struct mtk_dip_hw *dip_hw);

#endif /* _MTK_DIP_HW_H_ */

