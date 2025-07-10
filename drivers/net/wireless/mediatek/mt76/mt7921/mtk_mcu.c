/* SPDX-License-Identifier: ISC */
/* Copyright (C) 2022 - 2023 MediaTek Inc. */

#include <linux/firmware.h>
#include <linux/fs.h>
#include <linux/inet.h>
#include "mt7921.h"
#include "mcu.h"

#define log_path				"/usr/local/fwlog.bin"
#define FW_BIN_LOG_MAGIC_NUM	0x44D9C99A

#define MT_LPON_FRCR			MT_WF_LPON(0, 0x314)

struct ICS_AGG_HEADER {
	u16 rxByteCount;
	u16 frameCount:5;
	u16 reserved1:6;
	u16 pktType:5;
	u16 reserved2;
	u16 pseFid;
};

struct ICS_BIN_LOG_HDR {
	u32 u4MagicNum;
	u8 u1Version;
	u8 u1Rsv;
	u16 u2SerialID;
	u32 u4Timestamp;
	u16 u2MsgID;
	u16 u2Length;
};

static int fw_log_to_file(struct mt792x_dev *dev, u8 *pucData, u32 u4Size)
{
	struct file *pfile = NULL;
	loff_t pos = 0;

	pfile = filp_open(log_path, O_WRONLY|O_CREAT|O_APPEND, 0700);
	if (IS_ERR(pfile)) {
		return -1;
	}

	kernel_write(pfile, pucData, (size_t) u4Size, &pos);
	filp_close(pfile, NULL);

	return 0;
}

void mt7921_ics_log(struct mt792x_dev *dev, struct sk_buff *skb)
{
	struct ICS_AGG_HEADER *prIcsAggHeader;
	struct ICS_BIN_LOG_HDR *prIcsBinLogHeader;
	u32	u4Size;
	u8 *pucRecvBuff;

	prIcsAggHeader = (struct ICS_AGG_HEADER *)skb->data;
	u4Size = prIcsAggHeader->rxByteCount + sizeof(struct ICS_BIN_LOG_HDR);
	pucRecvBuff = kmalloc(u4Size, GFP_ATOMIC);

	if (pucRecvBuff) {
		memset(pucRecvBuff, 0, u4Size);
		/* prepare ICS header */
		prIcsBinLogHeader = (struct ICS_BIN_LOG_HDR *)pucRecvBuff;
		prIcsBinLogHeader->u4MagicNum = FW_BIN_LOG_MAGIC_NUM;
		prIcsBinLogHeader->u1Version = 1;
		prIcsBinLogHeader->u1Rsv = 0;
		prIcsBinLogHeader->u2SerialID = dev->fwlog_seq++;
		prIcsBinLogHeader->u4Timestamp = mt76_rr(dev, MT_LPON_FRCR);
		prIcsBinLogHeader->u2MsgID = PKT_TYPE_RX_FW_MONITOR;
		prIcsBinLogHeader->u2Length = prIcsAggHeader->rxByteCount;

		/* prepare ICS frame */
		memcpy(pucRecvBuff + sizeof(struct ICS_BIN_LOG_HDR),
			  prIcsAggHeader, prIcsAggHeader->rxByteCount);

		fw_log_to_file(dev, pucRecvBuff, u4Size);
		kfree(pucRecvBuff);
	}
	dev_kfree_skb(skb);
}
EXPORT_SYMBOL_GPL(mt7921_ics_log);

void mt7921_ics_worker(struct mt76_worker *w)
{
	struct sk_buff *skb;
	struct mt792x_dev *dev = container_of(w, struct mt792x_dev,
							ics_worker);

	while (!skb_queue_empty(&dev->ics_q)) {
		skb = skb_dequeue(&dev->ics_q);
		mt7921_ics_log(dev, skb);
	}
}

void mt7921_mcu_rx_ics(struct mt792x_dev *dev, struct sk_buff *skb)
{
	skb_queue_tail(&dev->ics_q, skb);
}
EXPORT_SYMBOL_GPL(mt7921_mcu_rx_ics);
