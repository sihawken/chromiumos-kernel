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

#ifndef __CMDQ_PLATFORM_H__
#define __CMDQ_PLATFORM_H__

#include "cmdq_core.h"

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

/* get lsb for subsys encoding in arg_a (range: 0 - 31) */
#define CMDQ_SUBSYS_LSB	16

/* events related functions */
const char *cmdq_event_get_name(enum cmdq_event event);
void cmdq_event_reset(struct cmdq_context *cqctx);

/* subsys related functions */
int cmdq_subsys_base_addr_to_id(u32 base_addr);
u32 cmdq_subsys_id_to_base_addr(int id);
const char *cmdq_subsys_base_addr_to_grp_name(u32 base_addr);

/* gce capability */
bool cmdq_core_support_sync_non_suspendable(void);

/* scenario related functions */
bool cmdq_core_should_enable_prefetch(enum cmdq_scenario scenario);
int cmdq_core_get_thread_index_from_scenario(enum cmdq_scenario scenario);

/* module related functions */
const char *cmdq_core_module_from_event_id(enum cmdq_event event);
const char *cmdq_core_parse_module_from_reg_addr(u32 reg_addr);

/* debug */
bool cmdq_core_should_profile(enum cmdq_scenario scenario);
void cmdq_core_print_event_seq(struct seq_file *m, struct cmdq_context *cqctx);

/* cmdq_rec related functions */
u64 cmdq_rec_flag_from_scenario(struct cmdq_context *cqctx,
				enum cmdq_scenario scn);

#endif	/* __CMDQ_PLATFORM_H__ */
