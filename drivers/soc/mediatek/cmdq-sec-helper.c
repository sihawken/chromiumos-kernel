// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#include <linux/soc/mediatek/mtk-cmdq.h>
#include <linux/soc/mediatek/cmdq-sec.h>
#include <linux/mailbox/cmdq-sec-mailbox.h>

#define ADDR_METADATA_MAX_COUNT_ORIGIN	(8)

#define CMDQ_IMMEDIATE_VALUE		(0)
#define CMDQ_REG_TYPE			(1)

static s32 cmdq_sec_realloc_addr_list(struct cmdq_pkt *pkt, const u32 count)
{
	struct cmdq_sec_data *sec_data = (struct cmdq_sec_data *)pkt->sec_data;
	void *prev = (void *)(unsigned long)sec_data->addrMetadatas, *curr;

	if (count <= sec_data->addrMetadataMaxCount)
		return 0;

	curr = kcalloc(count, sizeof(*sec_data), GFP_KERNEL);
	if (!curr)
		return -ENOMEM;

	if (count && sec_data->addrMetadatas)
		memcpy(curr, prev, sizeof(*sec_data) * sec_data->addrMetadataMaxCount);

	kfree(prev);

	sec_data->addrMetadatas = (u64)curr;
	sec_data->addrMetadataMaxCount = count;
	return 0;
}

static s32 cmdq_sec_check_sec(struct cmdq_pkt *pkt)
{
	struct cmdq_sec_data *sec_data;

	if (pkt->sec_data)
		return 0;

	sec_data = kzalloc(sizeof(*sec_data), GFP_KERNEL);
	if (!sec_data)
		return -ENOMEM;

	pkt->sec_data = (void *)sec_data;

	return 0;
}

static s32 cmdq_sec_append_metadata(struct cmdq_pkt *pkt,
				    const enum CMDQ_IWC_ADDR_METADATA_TYPE type,
				    const u64 base, const u32 offset, const u32 size,
				    const u32 port)
{
	struct cmdq_sec_data *sec_data;
	struct cmdq_sec_addr_meta *meta;
	s32 idx, max, ret;

	pr_debug("[%s %d] pkt:%p type:%u base:%#llx offset:%#x size:%#x port:%#x",
		__func__, __LINE__, pkt, type, base, offset, size, port);

	ret = cmdq_sec_check_sec(pkt);
	if (ret < 0)
		return ret;

	sec_data = (struct cmdq_sec_data *)pkt->sec_data;
	idx = sec_data->addrMetadataCount;
	if (idx >= CMDQ_IWC_MAX_ADDR_LIST_LENGTH) {
		pr_err("idx:%u reach over:%u", idx, CMDQ_IWC_MAX_ADDR_LIST_LENGTH);
		return -EFAULT;
	}

	if (!sec_data->addrMetadataMaxCount)
		max = ADDR_METADATA_MAX_COUNT_ORIGIN;
	else if (idx >= sec_data->addrMetadataMaxCount)
		max = sec_data->addrMetadataMaxCount * 2;
	else
		max = sec_data->addrMetadataMaxCount;

	ret = cmdq_sec_realloc_addr_list(pkt, max);
	if (ret)
		return ret;

	if (!sec_data->addrMetadatas) {
		pr_info("addrMetadatas is missing");

		meta = kzalloc(sizeof(*meta), GFP_KERNEL);
		if (!meta)
			return -ENOMEM;

		sec_data->addrMetadatas = (u64)(void *)meta;
	}
	meta = (struct cmdq_sec_addr_meta *)(unsigned long)sec_data->addrMetadatas;

	meta[idx].instrIndex = pkt->cmd_buf_size / CMDQ_INST_SIZE - 1;
	meta[idx].type = type;
	meta[idx].baseHandle = base;
	meta[idx].offset = offset;
	meta[idx].size = size;
	meta[idx].port = port;
	sec_data->addrMetadataCount += 1;
	return 0;
}

s32 cmdq_sec_pkt_set_data(struct cmdq_pkt *pkt, const u64 dapc_engine,
			  const u64 port_sec_engine, const enum CMDQ_SEC_SCENARIO scenario)
{
	struct cmdq_sec_data *sec_data;
	s32 ret;

	if (!pkt) {
		pr_err("invalid pkt:%p", pkt);
		return -EINVAL;
	}

	ret = cmdq_sec_check_sec(pkt);
	if (ret < 0)
		return ret;

	pr_debug("[%s %d] pkt:%p sec_data:%p dapc:%llu port_sec:%llu scen:%u",
		__func__, __LINE__, pkt, pkt->sec_data, dapc_engine, port_sec_engine, scenario);

	sec_data = (struct cmdq_sec_data *)pkt->sec_data;
	sec_data->enginesNeedDAPC |= dapc_engine;
	sec_data->enginesNeedPortSecurity |= port_sec_engine;
	sec_data->scenario = scenario;

	return 0;
}
EXPORT_SYMBOL(cmdq_sec_pkt_set_data);

s32 cmdq_sec_pkt_write(struct cmdq_pkt *pkt, u32 addr, u64 base,
		       const enum CMDQ_IWC_ADDR_METADATA_TYPE type,
		       const u32 offset, const u32 size, const u32 port)
{
	s32 ret;

	ret = cmdq_pkt_assign(pkt, CMDQ_THR_SPR_IDX0, addr);
	if (ret)
		return ret;

	ret = cmdq_pkt_write_s_reg_value(pkt, CMDQ_THR_SPR_IDX0, (u32)base);
	if (ret)
		return ret;

	return cmdq_sec_append_metadata(pkt, type, base, offset, size, port);
}
EXPORT_SYMBOL(cmdq_sec_pkt_write);
