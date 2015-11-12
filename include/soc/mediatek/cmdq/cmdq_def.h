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

#ifndef __CMDQ_DEF_H__
#define __CMDQ_DEF_H__

#include <linux/kernel.h>

enum cmdq_scenario {
	CMDQ_SCENARIO_PRIMARY_DISP,
	CMDQ_SCENARIO_SUB_DISP,
	CMDQ_MAX_SCENARIO_COUNT
};

enum cmdq_hw_thread_priority {
	CMDQ_THR_PRIO_NORMAL = 0, /* nomral (low) priority */
	CMDQ_THR_PRIO_DISPLAY_CONFIG = 3, /* display config (high) priority */
	CMDQ_THR_PRIO_MAX = 7, /* maximum possible priority */
};

/* called after task done */
typedef int(*cmdq_async_flush_cb) (void *data);

#endif	/* __CMDQ_DEF_H__ */

