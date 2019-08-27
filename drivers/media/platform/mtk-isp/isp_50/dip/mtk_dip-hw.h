/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 *
 * Author: Frederic Chen <frederic.chen@mediatek.com>
 *         Holmes Chiou <holmes.chiou@mediatek.com>
 *
 */

#ifndef _MTK_DIP_HW_H_
#define _MTK_DIP_HW_H_

#include <linux/clk.h>
#include "mtk-img-ipi.h"

#define DIP_COMPOSING_MAX_NUM		3

#define MTK_DIP_CLK_NUM			2

#define DIP_FRM_SZ			(84 * 1024)
#define DIP_SUB_FRM_SZ			(20 * 1024)
#define DIP_TUNING_SZ			(32 * 1024)
#define DIP_COMP_SZ			(28 * 1024)
#define DIP_FRAMEPARAM_SZ		(4 * 1024)

#define DIP_TUNING_OFFSET		DIP_SUB_FRM_SZ
#define DIP_COMP_OFFSET			(DIP_TUNING_OFFSET + DIP_TUNING_SZ)
#define DIP_FRAMEPARAM_OFFSET		(DIP_COMP_OFFSET + DIP_COMP_SZ)
#define DIP_SUB_FRM_DATA_NUM		32
#define DIP_SCP_WORKINGBUF_OFFSET	(5 * 1024 * 1024)
#define DIP_V4l2_META_BUF_OFFSET	(DIP_SCP_WORKINGBUF_OFFSET + \
					 DIP_SUB_FRM_DATA_NUM * DIP_FRM_SZ)

#define FRAME_STATE_INIT		0
#define FRAME_STATE_HW_TIMEOUT		1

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

struct mtk_dip_hw_working_buf {
	dma_addr_t scp_daddr;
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

struct mtk_dip_hw_working_buf_list {
	struct list_head list;
	u32 cnt;
	spinlock_t lock; /* protect the list and cnt */
};

#endif /* _MTK_DIP_HW_H_ */

