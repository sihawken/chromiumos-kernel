/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#ifndef __MTK_CMDQ_SEC_MAILBOX_H__
#define __MTK_CMDQ_SEC_MAILBOX_H__

#define CMDQ_INVALID_THREAD		(-1)
#define CMDQ_MAX_TASK_IN_SECURE_THREAD	(16)
#define CMDQ_SEC_IRQ_THREAD		(15)

/* Thread that are high-priority (display threads) */
#define CMDQ_MAX_SECURE_THREAD_COUNT	(CMDQ_MAX_SECURE_THREAD_ID - CMDQ_MIN_SECURE_THREAD_ID)
/* Max value of CMDQ_THR_EXEC_CMD_CNT (value starts from 0) */
#define CMDQ_MAX_COOKIE_VALUE           (0xffff)

/* This define should sync with cmdq_sec_def.h in secure world */
enum CMDQ_THREAD_ID {
	CMDQ_MIN_SECURE_THREAD_ID	= 8,

	CMDQ_DISP_SECURE_THREAD_ID	= 8,
	CMDQ_SUB_DISP_SECURE_THREAD_ID	= 9,

	CMDQ_MAX_SECURE_THREAD_ID	= 10,

	CMDQ_MAX_THREAD_COUNT		= 32,
};

/* Inter-world communication state */
enum cmdq_iwc_state_enum {
	IWC_INIT,
	IWC_CONTEXT_INITED,
	IWC_WSM_ALLOCATED,
	IWC_SES_OPENED,
	IWC_SES_ON_TRANSACTED,

	IWC_STATE_END_OF_ENUM,
};
#endif /* __MTK_CMDQ_SEC_MAILBOX_H__ */
