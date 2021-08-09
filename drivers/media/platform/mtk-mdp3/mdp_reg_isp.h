/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 * Author: Ping-Hsun Wu <ping-hsun.wu@mediatek.com>
 */

#ifndef __MDP_REG_ISP_H__
#define __MDP_REG_ISP_H__

#define MMSYS_SW0_RST_B               0x140
#define MMSYS_SW1_RST_B               0x144
#define MDP_ASYNC_CFG_WD              0x934
#define MDP_ASYNC_IPU_CFG_WD          0x93C
#define ISP_RELAY_CFG_WD              0x994
#define IPU_RELAY_CFG_WD              0x9a0

/* MASK */
#define MMSYS_SW0_RST_B_MASK          0xffffffff
#define MMSYS_SW1_RST_B_MASK          0xffffffff
#define MDP_ASYNC_CFG_WD_MASK         0xffffffff
#define MDP_ASYNC_IPU_CFG_WD_MASK     0xffffffff
#define ISP_RELAY_CFG_WD_MASK         0xffffffff
#define IPU_RELAY_CFG_WD_MASK         0xffffffff

#endif  // __MMSYS_CONFIG_H__
