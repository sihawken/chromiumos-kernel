/*
 * Copyright (c) 2015 MediaTek Inc.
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

#ifndef __CMDQ_REG_H__
#define __CMDQ_REG_H__

#include <asm/cacheflush.h>
#include <linux/io.h>

#include "cmdq_device.h"

#define CMDQ_CURR_IRQ_STATUS_OFFSET	0x010
#define CMDQ_CURR_LOADED_THR_OFFSET	0x018
#define CMDQ_THR_SLOT_CYCLES_OFFSET	0x030
#define CMDQ_THR_EXEC_CYCLES_OFFSET	0x034
#define CMDQ_THR_TIMEOUT_TIMER_OFFSET	0x038
#define CMDQ_BUS_CONTROL_TYPE_OFFSET	0x040

#define CMDQ_SYNC_TOKEN_ID_OFFSET	0x060
#define CMDQ_SYNC_TOKEN_VAL_OFFSET	0x064
#define CMDQ_SYNC_TOKEN_UPD_OFFSET	0x068

#define CMDQ_GPR_SHIFT			0x004
#define CMDQ_GPR_OFFSET			0x080

#define CMDQ_THR_SHIFT			0x080
#define CMDQ_THR_WARM_RESET_OFFSET	0x100
#define CMDQ_THR_ENABLE_TASK_OFFSET	0x104
#define CMDQ_THR_SUSPEND_TASK_OFFSET	0x108
#define CMDQ_THR_CURR_STATUS_OFFSET	0x10c
#define CMDQ_THR_IRQ_STATUS_OFFSET	0x110
#define CMDQ_THR_IRQ_ENABLE_OFFSET	0x114
#define CMDQ_THR_CURR_ADDR_OFFSET	0x120
#define CMDQ_THR_END_ADDR_OFFSET	0x124
#define CMDQ_THR_EXEC_CNT_OFFSET	0x128
#define CMDQ_THR_WAIT_TOKEN_OFFSET	0x130
#define CMDQ_THR_CFG_OFFSET		0x140
#define CMDQ_THR_PREFETCH_OFFSET	0x144
#define CMDQ_THR_INST_CYCLES_OFFSET	0x150
#define CMDQ_THR_INST_THRESX_OFFSET	0x154
#define CMDQ_THR_STATUS_OFFSET		0x18c

#define CMDQ_APXGPT2_COUNT		0x10008028	/* each count is 76ns */

static inline u32 cmdq_reg_readl_offset(void __iomem *base,
					u32 offset)
{
	return readl(base + offset);
}

static inline u32 cmdq_reg_read1_calc_offset(void __iomem *base,
					     u32 offset,
					     u32 idx)
{
	return readl(base + offset + CMDQ_THR_SHIFT * idx);
}

static inline void cmdq_reg_writel_offset(u32 val,
					  void __iomem *base,
					  u32 offset)
{
	writel(val, base + offset);
}

static inline void cmdq_reg_writel_calc_offset(u32 val,
					       void __iomem *base,
					       u32 offset,
					       u32 idx)
{
	writel(val, base + offset + CMDQ_THR_SHIFT * idx);
}

#endif	/* __CMDQ_REG_H__ */
