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
#include "cmdq_def.h"
#include "cmdq_event.h"

/* gce capability */
bool cmdq_core_support_sync_non_suspendable(void);

/* scenario related functions */
bool cmdq_core_should_enable_prefetch(enum cmdq_scenario scenario);
int cmdq_core_get_thread_index_from_scenario(enum cmdq_scenario scenario);

/* module related functions */
const char *cmdq_core_module_from_event_id(enum cmdq_event event,
					   u32 inst_a, u32 inst_b);
const char *cmdq_core_parse_module_from_reg_addr(u32 reg_addr);

/* clock related functions */
int cmdq_core_enable_gce_clock_locked_impl(struct cmdq_context *cqctx,
					   bool enable);

/* debug */
bool cmdq_core_should_profile(enum cmdq_scenario scenario);
void cmdq_core_print_event_seq(struct seq_file *m, struct cmdq_context *cqctx);

/* cmdq_rec related functions */
u64 cmdq_rec_flag_from_scenario(struct cmdq_context *cqctx,
				enum cmdq_scenario scn);

#endif	/* __CMDQ_PLATFORM_H__ */
