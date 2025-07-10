/* SPDX-License-Identifier: ISC */
/* Copyright (C) 2022 MediaTek Inc. */
#include <linux/firmware.h>
#include <linux/fs.h>
#include <linux/inet.h>
#include "mt7925.h"
#include "mcu.h"
#include "mac.h"

#define ICS_LOG_PATH			"/usr/local/fwlog.bin"
#define ICS_BIN_LOG_MAGIC_NUM   0x44D9C99A

enum {
	UNI_ICS_SETTING = 0x0,
};

struct ICS_BIN_LOG_HDR {
	u32 u4MagicNum;
	u8  ucVer;
	u8  ucRsv;
	u16 u2SeqNo;
	u32 u4Timestamp;
	u16 u2MsgID;
	u16 u2Length;
};

struct ICS_AGG_HEADER {
	u16 rxByteCount;
	u16 frameCount:5;
	u16 reserved1:6;
	u16 pktType:5;
	u16 reserved2;
	u16 pseFid;
};

struct ics_conf {
	uint8_t ucCmdVer;
	uint8_t ucAction;
	uint16_t u2CmdLen;
	uint8_t ucModule;
	uint8_t ucFilter;
	uint8_t ucOperation;
	uint8_t aucPadding0;
	uint16_t ucCondition[7];
	uint8_t aucPadding1[62];
};

struct ics_req {
	uint8_t aucReserved[4];
	uint8_t aucTlvBuffer[0];
} __packed;

struct ics_tlv {
	uint16_t u2Tag;
	uint16_t u2Length;
	/* ics specific part */
	uint8_t ucCmdVer;
	uint8_t ucAction;
	uint16_t u2CmdLen;
	uint8_t ucModule;
	uint8_t ucFilter;
	uint8_t ucOperation;
	uint8_t aucPadding0;
	uint16_t ucCondition[7];
	uint8_t aucPadding1[62];
} __packed;

int mt7925_mcu_enable_ics(struct mt792x_dev *dev, u64 val)
{
	struct mt76_phy *phy = &dev->mphy;
	struct mt76_dev *mdev = phy->dev;
	struct ics_conf conf;
	struct ics_req *hdr;
	struct ics_tlv *ics;
	struct sk_buff *skb;
	struct tlv *tlv;
	int max_len, err;

	if (((val >> 36) & 0xf) != 2) {
		dev_err(mdev->dev, "ICS cmd format error\n");
		return 0;
	}

	conf.ucModule = (val >> 36) & 0xf; // 2:ICS
	conf.ucAction = (val >> 32) & 0xf; // 0:Stop, 1:Start
	conf.ucFilter = (val >> 28) & 0xf; // N/A
	conf.ucOperation = (val >> 24) & 0xf; // N/A
	conf.ucCondition[0] = (val >> 20) & 0xf; // 0:TX, 1:RX, 2:TRX
	conf.ucCondition[1] = (val >> 16) & 0xf; // BAND
	conf.ucCondition[2] = (val >> 12) & 0xf; // N/A
	conf.ucCondition[3] = (val >> 8) & 0xf; // N/A
	conf.ucCondition[4] = (val >> 4) & 0xf; // N/A
	conf.ucCondition[5] = (val >> 0) & 0xf; // N/A
	conf.ucCondition[6] = 0; // N/A
	max_len = sizeof(*hdr) + sizeof(*ics);
	skb = mt76_mcu_msg_alloc(mdev, NULL, max_len);

	if (!skb)
		return -ENOMEM;

	hdr = (struct ics_req *)skb_put(skb, sizeof(*hdr));
	tlv = mt76_connac_mcu_add_tlv(skb, UNI_ICS_SETTING, sizeof(*ics));
	ics = (struct ics_tlv *)tlv;
	ics->ucAction = conf.ucAction;
	ics->ucModule = conf.ucModule;
	ics->ucFilter = conf.ucFilter;
	ics->ucOperation = conf.ucOperation;
	memcpy(&ics->ucCondition, &conf.ucCondition, sizeof(ics->ucCondition));

	//MT76_DBG("MCU_UNI_CMD(ICS)\n");
	err = mt76_mcu_skb_send_msg(mdev, skb, MCU_UNI_CMD(ICS), false);

	if (err < 0)
		return err;

	if (conf.ucAction) {
		mt76_worker_enable(&dev->ics_worker);
	} else {
		if (!skb_queue_empty(&dev->ics_q))
			mt76_worker_schedule(&dev->ics_worker);
		mt76_worker_disable(&dev->ics_worker);
	}

	return 0;
}

static int fw_log_to_file(struct mt792x_dev *dev, u8 *data, u32 len)
{
	struct file *p = NULL;
	loff_t pos = 0;
	p = filp_open(ICS_LOG_PATH, O_WRONLY|O_CREAT|O_APPEND, 0700);
	if (IS_ERR(p)) {
		return -1;
	}
	kernel_write(p, data, (size_t) len, &pos);
	filp_close(p, NULL);
	return 0;
}

void mt7925_ics_log(struct mt792x_dev *dev, struct sk_buff *skb)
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
		prIcsBinLogHeader->u4MagicNum = ICS_BIN_LOG_MAGIC_NUM;
		prIcsBinLogHeader->ucVer = 1;
		prIcsBinLogHeader->ucRsv = 0;
		prIcsBinLogHeader->u2SeqNo = dev->fwlog_seq++;
		prIcsBinLogHeader->u4Timestamp = 0;
		prIcsBinLogHeader->u2MsgID = PKT_TYPE_ICS;
		prIcsBinLogHeader->u2Length = prIcsAggHeader->rxByteCount;
		/* prepare ICS frame */
		memcpy(pucRecvBuff + sizeof(struct ICS_BIN_LOG_HDR),
			   prIcsAggHeader, prIcsAggHeader->rxByteCount);
		fw_log_to_file(dev, pucRecvBuff, u4Size);
		kfree(pucRecvBuff);
	}

	dev_kfree_skb(skb);
}

void mt7925_ics_worker(struct mt76_worker *w)
{
	struct sk_buff *skb;
	struct mt792x_dev *dev = container_of(w, struct mt792x_dev,
					      ics_worker);

	while (!skb_queue_empty(&dev->ics_q)) {
		skb = skb_dequeue(&dev->ics_q);
		mt7925_ics_log(dev, skb);
	}
}

void mt7925_mcu_rx_ics(struct mt792x_dev *dev, struct sk_buff *skb)
{
	skb_queue_tail(&dev->ics_q, skb);
}
