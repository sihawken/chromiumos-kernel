/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#ifndef __CMDQ_SEC_MAILBOX_H__
#define __CMDQ_SEC_MAILBOX_H__

#define CMDQ_INVALID_THREAD		(-1)
#define CMDQ_MAX_TASK_IN_SECURE_THREAD	(16)
#define CMDQ_SEC_IRQ_THREAD		(15)

/* max value of CMDQ_THR_EXEC_CMD_CNT (value starts from 0) */
#ifdef CMDQ_USE_LARGE_MAX_COOKIE
#define CMDQ_MAX_COOKIE_VALUE           (0xFFFFFFFF)
#else
#define CMDQ_MAX_COOKIE_VALUE           (0xFFFF)
#endif


#define CMDQ_GET_ADDR_HIGH(addr)	((u32)((addr >> 16) & GENMASK(31, 0)))
#define CMDQ_ADDR_LOW_BIT		BIT(1)
#define CMDQ_GET_ADDR_LOW(addr)		((u16)(addr & GENMASK(15, 0)) | CMDQ_ADDR_LOW_BIT)

/* error code for sec CMDQ */
#define CMDQ_ERR_NULL_SEC_CTX_HANDLE	(6000)
#define CMDQ_ERR_SEC_CTX_SETUP		(6001)

/* Thread that are high-priority (display threads) */
#define CMDQ_MAX_SECURE_THREAD_COUNT	(CMDQ_MAX_SECURE_THREAD_ID - CMDQ_MIN_SECURE_THREAD_ID)

/* This define should sync with cmdq_sec_def.h in secure world */
enum CMDQ_THREAD_ID {
	CMDQ_MIN_SECURE_THREAD_ID	= 8,

	CMDQ_DISP_SECURE_THREAD_ID	= 8,
	CMDQ_SUB_DISP_SECURE_THREAD_ID	= 9,
	CMDQ_TEST_SECURE_THREAD_ID	= 10, // only use in CMDQ UT
	CMDQ_MDP_SECURE_THREAD_ID	= 11,
	CMDQ_MDP1_SECURE_THREAD_ID	= 12,

	CMDQ_MAX_SECURE_THREAD_ID	= 13,

	CMDQ_IWC_NORM_SECURE_THREAD_ID	= 15,
	CMDQ_MAX_THREAD_COUNT		= 32,
};

/*
 * inter-world communication state
 */
enum CMDQ_IWC_STATE_ENUM {
	IWC_INIT,
	IWC_CONTEXT_INITED,
	IWC_WSM_ALLOCATED,
	IWC_SES_OPENED,
	IWC_SES_ON_TRANSACTED,

	IWC_END_OF_ENUM,
};

u8 cmdq_sec_get_shift_pa(struct mbox_chan *chan);

#endif
