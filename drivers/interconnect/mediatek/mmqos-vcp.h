/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2025 MediaTek Inc.
 * Author: Kyrie Wu <kyrie.wu@mediatek.com>
 */

#ifndef __MMQOS_VCP_H__
#define __MMQOS_VCP_H__

#include "mmqos-global.h"
#include "mmqos-mtk.h"
#include "mmqos-vcp-memory.h"

#define IPI_TIMEOUT_MS	(200U)
#define VCP_TEST_NUM	(100)
#define PIN_OUT_SIZE_MMQOS      2

#if IS_ENABLED(CONFIG_MTK_MMQOS_VCP)
int mmqos_vcp_init_thread(void *data);
bool mmqos_is_init_done(void);
int mmqos_vcp_ipi_send(const u8 func, const u8 idx, u32 *data);
int mtk_mmqos_enable_vcp(const bool enable);
#else
inline int mmqos_vcp_init_thread(void *data)
{
	return -EINVAL;
}

inline bool mmqos_is_init_done(void)
{
	return false;
}

inline int mmqos_vcp_ipi_send(const u8 func, const u8 idx, u32 *data)
{
	return -EINVAL;
}

int mtk_mmqos_enable_vcp(const bool enable)
{
	return -EINVAL;
}
#endif /* CONFIG_MTK_MMQOS_VCP*/

struct mmqos_ipi_data {
	u8 func;
	u8 idx;
	u8 ack;
	u32 base;
};

enum vcp_log_flag {
	LOG_OFF = 0,
	LOG_VMMRC = BIT(0),
	LOG_TEST = BIT(1),
	LOG_BW = BIT(2),
	LOG_SMI = BIT(3),
	LOG_PROFILE = BIT(4),
	LOG_DEBUG_ON = BIT(5),
	LOG_ALL_ON = BIT(0) | BIT(1) | BIT(2) | BIT(3) | BIT(4) | BIT(5),
};

enum ipi_func_id {
	FUNC_MMQOS_INIT,
	FUNC_TEST,
	FUNC_SYNC_STATE,
	FUNC_NUM
};

#endif /* MMQOS_VCP_H */
