/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Ping-Hsun Wu <ping-hsun.wu@mediatek.com>
 */

#ifndef __MDP_PLATFORM_H__
#define __MDP_PLATFORM_H__

#include "mtk-mdp3-comp.h"


/* Platform options */
#define ESL_SETTING			1
#define RDMA_SUPPORT_10BIT		1
#define RDMA0_RSZ1_SRAM_SHARING		1
#define RDMA_UPSAMPLE_REPEAT_ONLY	1
#define RSZ_DISABLE_DCM_SMALL_TILE	0
#define WROT_FILTER_CONSTRAINT		0
#define WROT0_DISP_SRAM_SHARING		0

#define MM_MUTEX_MOD_OFFSET	0x30
#define MM_MUTEX_SOF_OFFSET	0x2c

#endif  /* __MDP_PLATFORM_H__ */

