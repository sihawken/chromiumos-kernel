/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#ifndef __MTK_CMDQ_SEC_H__
#define __MTK_CMDQ_SEC_H__

#include <linux/kernel.h>
#include <linux/soc/mediatek/mtk-cmdq.h>
#include <linux/mailbox/mtk-cmdq-sec-mailbox.h>
#include <linux/mailbox/mtk-cmdq-sec-iwc-common.h>

enum cmdq_sec_scenario {
	CMDQ_SEC_PRIMARY_DISP		= 1,
	CMDQ_SEC_SUB_DISP		= 4,
	CMDQ_SEC_PRIMARY_DISP_DISABLE	= 18,
	CMDQ_SEC_SUB_DISP_DISABLE	= 19,

	CMDQ_MAX_SEC_COUNT	/* keep in the end */
};

/*
 * address metadata, used to translate secure buffer PA
 * related instruction in secure world
 */

struct cmdq_sec_data {
	uint32_t addrMetadataCount;	/* [IN] count of element in addrList */
	uint64_t addrMetadatas;		/* [IN] array of iwcCmdqAddrMetadata_t */
	uint32_t addrMetadataMaxCount;	/* [Reserved] */

	enum cmdq_sec_scenario scenario;

	uint64_t enginesNeedDAPC;
	uint64_t enginesNeedPortSecurity;

	/*
	 * [Reserved]
	 * This is task index in thread's tasklist for CMDQ driver usage.
	 * Not for client. -1 means not in tasklist.
	 */
	int32_t waitCookie;
	/* [Reserved] reset HW thread in secure world */
	bool resetExecCnt;

	/* [OUT] response */
	s32 response;
	struct iwcCmdqSecStatus_t sec_status;
};

s32 cmdq_sec_pkt_set_data(struct cmdq_pkt *pkt, const u64 dapc_engine,
			  const u64 port_sec_engine, const enum cmdq_sec_scenario scenario);
s32 cmdq_sec_pkt_write(struct cmdq_pkt *pkt, u32 addr, u64 base,
		       const enum cmdq_iwc_addr_metadata_type type,
		       const u32 offset, const u32 size, const u32 port);

#endif /* __MTK_CMDQ_SEC_H__ */
