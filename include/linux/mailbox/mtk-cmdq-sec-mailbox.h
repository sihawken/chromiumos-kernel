/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#ifndef __MTK_CMDQ_SEC_MAILBOX_H__
#define __MTK_CMDQ_SEC_MAILBOX_H__

#include <linux/kernel.h>

#include <linux/mailbox/mtk-cmdq-mailbox.h>
#include <linux/mailbox/mtk-cmdq-sec-iwc-common.h>
#include <linux/mailbox/mtk-cmdq-sec-tee.h>
#include <linux/soc/mediatek/mtk-cmdq.h>

#define CMDQ_INVALID_THREAD		(-1)
#define CMDQ_MAX_TASK_IN_SECURE_THREAD	(16)
#define CMDQ_SEC_IRQ_THREAD		(15)

/* This define should sync with cmdq_sec_def.h in secure world */
#define CMDQ_MIN_SECURE_THREAD_ID	(8)
#define CMDQ_MAX_SECURE_THREAD_ID	(10)
#define CMDQ_MAX_SECURE_THREAD_COUNT	(CMDQ_MAX_SECURE_THREAD_ID - CMDQ_MIN_SECURE_THREAD_ID)

/* Max value of CMDQ_THR_EXEC_CMD_CNT (value starts from 0) */
#define CMDQ_MAX_COOKIE_VALUE           (0xffff)

enum cmdq_sec_scenario {
	CMDQ_SEC_PRIMARY_DISP		= 1,
	CMDQ_SEC_SUB_DISP		= 4,
	CMDQ_SEC_PRIMARY_DISP_DISABLE	= 18,
	CMDQ_SEC_SUB_DISP_DISABLE	= 19,

	CMDQ_MAX_SEC_COUNT	/* keep in the end */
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

/*
 * Address metadata, used to translate secure buffer PA
 * related instruction in secure world.
 */
struct cmdq_sec_data {
	u32 addrMetadataCount;	/* [IN] count of element in addrList */
	u64 addrMetadatas;		/* [IN] array of iwcCmdqAddrMetadata_t */
	u32 addrMetadataMaxCount;	/* [Reserved] */

	enum cmdq_sec_scenario scenario;

	u64 enginesNeedDAPC;
	u64 enginesNeedPortSecurity;

	/*
	 * [Reserved]
	 * This is task index in thread's tasklist for CMDQ driver usage.
	 * Not for client. -1 means not in tasklist.
	 */
	s32 waitCookie;
	/* [Reserved] reset HW thread in secure world */
	bool resetExecCnt;

	/* [OUT] response */
	s32 response;
	struct iwcCmdqSecStatus_t sec_status;
};

s32 cmdq_sec_insert_backup_cookie(struct cmdq_pkt *pkt);
s32 cmdq_sec_pkt_set_data(struct cmdq_pkt *pkt, const u64 dapc_engine,
			  const u64 port_sec_engine, const enum cmdq_sec_scenario scenario);
s32 cmdq_sec_pkt_write(struct cmdq_pkt *pkt, u32 addr, u64 base,
		       const enum cmdq_iwc_addr_metadata_type type,
		       const u32 offset, const u32 size, const u32 port);

#endif /* __MTK_CMDQ_SEC_MAILBOX_H__ */
