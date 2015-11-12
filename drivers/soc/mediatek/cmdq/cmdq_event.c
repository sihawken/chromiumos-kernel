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

#include "cmdq_core.h"
#include "cmdq_event.h"
#include "cmdq_reg.h"

struct cmdq_event_name {
	enum cmdq_event	event;
	char		*name;
};

static struct cmdq_event_name g_event_name[] = {
	/* Display start of frame events */
	{CMDQ_EVENT_DISP_OVL0_SOF, "CMDQ_EVENT_DISP_OVL0_SOF",},
	{CMDQ_EVENT_DISP_OVL1_SOF, "CMDQ_EVENT_DISP_OVL1_SOF",},
	{CMDQ_EVENT_DISP_RDMA0_SOF, "CMDQ_EVENT_DISP_RDMA0_SOF",},
	{CMDQ_EVENT_DISP_RDMA1_SOF, "CMDQ_EVENT_DISP_RDMA1_SOF",},
	{CMDQ_EVENT_DISP_RDMA2_SOF, "CMDQ_EVENT_DISP_RDMA2_SOF",},
	{CMDQ_EVENT_DISP_WDMA0_SOF, "CMDQ_EVENT_DISP_WDMA0_SOF",},
	{CMDQ_EVENT_DISP_WDMA1_SOF, "CMDQ_EVENT_DISP_WDMA1_SOF",},
	/* Display end of frame events */
	{CMDQ_EVENT_DISP_OVL0_EOF, "CMDQ_EVENT_DISP_OVL0_EOF",},
	{CMDQ_EVENT_DISP_OVL1_EOF, "CMDQ_EVENT_DISP_OVL1_EOF",},
	{CMDQ_EVENT_DISP_RDMA0_EOF, "CMDQ_EVENT_DISP_RDMA0_EOF",},
	{CMDQ_EVENT_DISP_RDMA1_EOF, "CMDQ_EVENT_DISP_RDMA1_EOF",},
	{CMDQ_EVENT_DISP_RDMA2_EOF, "CMDQ_EVENT_DISP_RDMA2_EOF",},
	{CMDQ_EVENT_DISP_WDMA0_EOF, "CMDQ_EVENT_DISP_WDMA0_EOF",},
	{CMDQ_EVENT_DISP_WDMA1_EOF, "CMDQ_EVENT_DISP_WDMA1_EOF",},
	/* Mutex end of frame events */
	{CMDQ_EVENT_MUTEX0_STREAM_EOF, "CMDQ_EVENT_MUTEX0_STREAM_EOF",},
	{CMDQ_EVENT_MUTEX1_STREAM_EOF, "CMDQ_EVENT_MUTEX1_STREAM_EOF",},
	{CMDQ_EVENT_MUTEX2_STREAM_EOF, "CMDQ_EVENT_MUTEX2_STREAM_EOF",},
	{CMDQ_EVENT_MUTEX3_STREAM_EOF, "CMDQ_EVENT_MUTEX3_STREAM_EOF",},
	{CMDQ_EVENT_MUTEX4_STREAM_EOF, "CMDQ_EVENT_MUTEX4_STREAM_EOF",},
	/* Display underrun events */
	{CMDQ_EVENT_DISP_RDMA0_UNDERRUN, "CMDQ_EVENT_DISP_RDMA0_UNDERRUN",},
	{CMDQ_EVENT_DISP_RDMA1_UNDERRUN, "CMDQ_EVENT_DISP_RDMA1_UNDERRUN",},
	{CMDQ_EVENT_DISP_RDMA2_UNDERRUN, "CMDQ_EVENT_DISP_RDMA2_UNDERRUN",},
	/* Keep this at the end of HW events */
	{CMDQ_MAX_HW_EVENT_COUNT, "CMDQ_MAX_HW_EVENT_COUNT",},

	/*
	 * GPR access tokens (for HW register backup)
	 * There are 15 32-bit GPR, 3 GPR form a set
	 * (64-bit for address, 32-bit for value)
	 */
	{CMDQ_SYNC_TOKEN_GPR_SET_0, "CMDQ_SYNC_TOKEN_GPR_SET_0",},
	{CMDQ_SYNC_TOKEN_GPR_SET_1, "CMDQ_SYNC_TOKEN_GPR_SET_1",},
	{CMDQ_SYNC_TOKEN_GPR_SET_2, "CMDQ_SYNC_TOKEN_GPR_SET_2",},
	{CMDQ_SYNC_TOKEN_GPR_SET_3, "CMDQ_SYNC_TOKEN_GPR_SET_3",},
	{CMDQ_SYNC_TOKEN_GPR_SET_4, "CMDQ_SYNC_TOKEN_GPR_SET_4",},

	{CMDQ_SYNC_TOKEN_MAX, "CMDQ_SYNC_TOKEN_MAX",},	/* event id is 9 bit */
	{CMDQ_SYNC_TOKEN_INVALID, "CMDQ_SYNC_TOKEN_INVALID",},
};

const char *cmdq_core_get_event_name(enum cmdq_event event)
{
	int i;
	int num = sizeof(g_event_name) / sizeof(g_event_name[0]);

	for (i = 0; i < num; ++i) {
		if (g_event_name[i].event == event)
			return g_event_name[i].name;
	}

	return "CMDQ_EVENT_UNKNOWN";
}

void cmdq_core_reset_hw_events(struct cmdq_context *cqctx)
{
	int i;
	int num = sizeof(g_event_name) / sizeof(g_event_name[0]) - 1;
		/* -1 for invalid */
	void __iomem *gce_base_va = cqctx->cqdev.base_va;

	/* set all defined events to 0 */
	for (i = 0; i < num; ++i) {
		u32 val;

		val = CMDQ_SYNC_TOKEN_MAX & g_event_name[i].event;
		cmdq_reg_writel_offset(val, gce_base_va,
				       CMDQ_SYNC_TOKEN_UPD_OFFSET);
	}

	/*
	 * However, GPR are resource flags,
	 * by default they should be 1.
	 */
	cmdq_core_set_event(gce_base_va, CMDQ_SYNC_TOKEN_GPR_SET_0);
	cmdq_core_set_event(gce_base_va, CMDQ_SYNC_TOKEN_GPR_SET_1);
	cmdq_core_set_event(gce_base_va, CMDQ_SYNC_TOKEN_GPR_SET_2);
	cmdq_core_set_event(gce_base_va, CMDQ_SYNC_TOKEN_GPR_SET_3);
	cmdq_core_set_event(gce_base_va, CMDQ_SYNC_TOKEN_GPR_SET_4);
}
