/*
 * Copyright (c) 2014 MediaTek Inc.
 * Author: Jie Qiu <jie.qiu@mediatek.com>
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
#include <linux/slab.h>
#include <linux/kernel.h>
#include <linux/spinlock.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/atomic.h>
#include <linux/hdmi-not.h>
#include "mtk_hdmi_regs.h"
#include <mtk_hdmi_hdcp.h>

enum hdcp_state {
	HDCP_STA_INACTIVE = 0,
	HDCP_STA_INIT_AUTH,
	HDCP_STA_CMP_R0,
	HDCP_STA_CMP_RI,
	HDCP_STA_READ_KSV_LIST,
	HDCP_STA_CMP_V,
};

#define HDCP_KEY_SIZE	288
#define HDCP_AN_SIZE	8
#define HDCP_KEY_KSV_SIZE 5
#define HDCP_RI_SIZE 2

#define HDCP_PORT	0x74

#define BKSV_REG 0x00
#define RI_REG	0x08
#define AKSV_REG 0x10
#define AN_REG	0x18
#define REPEATER_V_REG 0x20

#define BCAPS	0x40
#define BCAPS_ADDR_RDY BIT(5)
#define BCAPS_RPTR BIT(6)

#define DEV_CNT 0x41
#define MAX_DEV_EXCEEDE BIT(7)

#define BSTATUS 0x42
#define MAX_CASCADE_EXCEEDED BIT(3)

#define KSV_FIFO_REG 0x43

#define MAX_RI_CMP_CNT 3
#define MAX_KSV_LIST_CHECK_CNT 56

#define DELAY_TIME_DEFAULT (jiffies + HZ * 200 / 1000)

struct mtk_hdcp {
	atomic_t enable;
	spinlock_t lock;/**/
	enum hdcp_state stat;
	u8 ri_cmp_cnt;
	u8 k_list_check_cnt;
	bool rx_repeater;
	struct timer_list timer;
	u8 key[HDCP_KEY_SIZE];
	u8 aksv[HDCP_KEY_KSV_SIZE];
	struct mtk_hdmi *hdmi;
};

static inline struct mtk_hdcp *hdmi_to_hdcp(struct mtk_hdmi *hdmi)
{
	return (struct mtk_hdcp *)hdmi->hdcp;
}

static u32 hdmi_read(struct mtk_hdmi *hdmi, u32 offset)
{
	return readl(hdmi->regs + offset);
}

static void hdmi_read_data(struct mtk_hdmi *hdmi, u32 offset, u8 *buf, u8 size)
{
	int i = 0;

	for (i = 0; i < size; i++)
		*(buf + i) = hdmi_read(hdmi, offset + i * 4);
}

static void hdmi_write(struct mtk_hdmi *hdmi, u32 offset, u32 val)
{
	writel(val, hdmi->regs + offset);
}

static void hdmi_write_data(struct mtk_hdmi *hdmi, u32 offset, u8 *buf, u8 size)
{
	int i = 0;

	for (i = 0; i < size; i++)
		hdmi_write(hdmi, offset + i * 4, *(buf + i));
}

static void hdmi_mask(struct mtk_hdmi *hdmi, u32 offset, u32 val, u32 mask)
{
	u32 tmp = hdmi_read(hdmi, offset) & ~mask;

	tmp |= (val & mask);
	hdmi_write(hdmi, offset, tmp);
}

static bool ri_ready(struct mtk_hdmi *hdmi)
{
	u32 hdcp_sta;

	hdcp_sta = hdmi_read(hdmi, GRL_HDCP_STA);
	return (hdcp_sta & HDCP_STA_RI_RDY) == HDCP_STA_RI_RDY;
}

static int ddc_read(struct mtk_hdmi *hdmi, u16 addr,
		    u8 offset, u8 *data, u16 len)
{
	int ret;
	int retry = 5;
	struct i2c_msg msgs[] = {
		{
		 .addr = addr >> 1,
		 .flags = 0,
		 .len = 1,
		 .buf = &offset,
		 }, {
		     .addr = addr >> 1,
		     .flags = I2C_M_RD,
		     .len = len,
		     .buf = data,
		     }
	};

retry:
	ret = i2c_transfer(hdmi->ddc_adpt, msgs, 2);

	retry--;
	if (ret == 2)
		ret = 0;
	else if (retry > 0)
		goto retry;
	else
		ret = -EIO;
	return ret;
}

#define HDCP_DDC_WRITE_MAX_BYTE_NUM 32

static int ddc_write(struct mtk_hdmi *hdmi, u16 addr,
		     u8 offset, u8 *data, u16 data_len)
{
	int rc;
	int retry = 10;
	u8 buf[HDCP_DDC_WRITE_MAX_BYTE_NUM];
	struct i2c_msg msgs[] = {
		{
		 .addr = addr >> 1,
		 .flags = 0,
		 .len = 1,
		 }
	};

	if (data_len > (HDCP_DDC_WRITE_MAX_BYTE_NUM - 1)) {
		dev_err(hdmi->dev, "%s: write size too big\n", __func__);
		return -ERANGE;
	}

	buf[0] = offset;
	memcpy(&buf[1], data, data_len);
	msgs[0].buf = buf;
	msgs[0].len = data_len + 1;
retry:
	rc = i2c_transfer(hdmi->ddc_adpt, msgs, 1);

	retry--;
	if (rc == 1)
		rc = 0;
	else if (retry > 0)
		goto retry;
	else
		rc = -EIO;

	return rc;
}

static bool ri_equal(struct mtk_hdmi *hdmi)
{
	u8 ri_a[HDCP_RI_SIZE];
	u8 ri_b[HDCP_RI_SIZE];

	hdmi_read_data(hdmi, GRL_HDCP_RI_0, ri_a, sizeof(ri_a));
	ddc_read(hdmi, HDCP_PORT, RI_REG, ri_b, sizeof(ri_b));

	return memcmp(ri_a, ri_b, sizeof(ri_a)) ? false : true;
}

static void hdcp_modify_stat(struct mtk_hdcp *hdcp, enum hdcp_state new_stat)
{
	unsigned long flags;

	spin_lock_irqsave(&hdcp->lock, flags);
	hdcp->stat = new_stat;
	spin_unlock_irqrestore(&hdcp->lock, flags);
}

static void hdcp_service(unsigned long data)
{
	struct mtk_hdcp *hdcp = (struct mtk_hdcp *)data;
	struct mtk_hdmi *hdmi = (struct mtk_hdmi *)hdcp->hdmi;

	switch (hdcp->stat) {
	case HDCP_STA_INIT_AUTH:
		{
			u8 bcaps;
			int i;
			u8 an[HDCP_AN_SIZE];
			u8 bksv[HDCP_KEY_KSV_SIZE];

			hdmi_write(hdmi, GRL_HDCP_CTL, HDCP_CTL_CP_RSTB);
			mdelay(2);
			hdmi_write(hdmi, GRL_HDCP_CTL, 0);
			hdmi_mask(hdmi, GRL_CFG1, 0, CFG1_HDCP_CTL0_ZERO);
			hdmi_mask(hdmi, GRL_CFG1, CFG1_HDCP_DBG, CFG1_HDCP_DBG);
			hdmi_mask(hdmi, GRL_HDCP_CTL, HDCP_CTL_HK, HDCP_CTL_HK);
			hdmi_mask(hdmi, GRL_HDCP_CTL, HDCP_CTL_EN, HDCP_CTL_EN);

			ddc_read(hdmi, HDCP_PORT, BCAPS, &bcaps, 1);
			hdcp->rx_repeater = bcaps & BCAPS_RPTR ? true : false;
			hdmi_mask(hdmi, GRL_HDCP_CTL,
				  hdcp->rx_repeater ? HDCP_CTL_RX_RPTR : 0,
				  HDCP_CTL_RX_RPTR);

			hdmi_mask(hdmi, GRL_HDCP_CTL, HDCP_CTL_AN, HDCP_CTL_AN);
			hdmi_read_data(hdmi, GRL_WR_ANO, an, sizeof(an));
			ddc_write(hdmi, HDCP_PORT, AN_REG, an, sizeof(an));

			ddc_write(hdmi, HDCP_PORT, AKSV_REG,
				  hdcp->aksv, sizeof(hdcp->aksv));
			ddc_read(hdmi, HDCP_PORT, BKSV_REG, bksv, sizeof(bksv));
			hdmi_write_data(hdmi, GRL_WR_BKSV0, bksv, sizeof(bksv));
			for (i = 0; i < 40; i++) {
				/* gcpu_kp_set(i, hdcp->key[i * 7]); */
				hdmi_mask(hdmi, GRL_CFG4, 0, CFG4_AES_KEY_LOAD);
				udelay(255);
				hdmi_mask(hdmi, GRL_CFG3, i,
					  CFG3_AES_KEY_INDEX_MASK |
					  CFG3_KSV_LOAD_START);
				hdmi_mask(hdmi, GRL_CFG4, CFG4_AES_KEY_LOAD,
					  CFG4_AES_KEY_LOAD);
				udelay(255);
				hdmi_mask(hdmi, GRL_CFG4, 0, CFG4_AES_KEY_LOAD);
			}
			hdcp_modify_stat(hdcp, HDCP_STA_CMP_R0);
		}
		break;
	case HDCP_STA_CMP_R0:
		{
			bool equal;

			if (!ri_ready(hdmi)) {
				dev_dbg(hdmi->dev, "r0 not ready\n");
				hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
				break;
			}

			equal = ri_equal(hdmi);
			if (!equal && hdcp->ri_cmp_cnt >= MAX_RI_CMP_CNT) {
				dev_err(hdmi->dev, "r0 not equal\n");
				hdcp->ri_cmp_cnt = 0;
				hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
				break;
			}

			if (!equal) {
				dev_dbg(hdmi->dev, "r0 not equal\n");
				hdcp->ri_cmp_cnt++;
				break;
			}

			hdmi_mask(hdmi, GRL_CFG1, 0, CFG1_HDCP_DBG);
			hdmi_mask(hdmi, GRL_HDCP_CTL, HDCP_CTL_ENC_EN,
				  HDCP_CTL_ENC_EN);
			hdmi_mask(hdmi, GRL_CFG1, CFG1_HDCP_CTL0_ZERO,
				  CFG1_HDCP_CTL0_ZERO);
			hdcp->ri_cmp_cnt = 0;
			if (hdcp->rx_repeater)
				hdcp_modify_stat(hdcp, HDCP_STA_READ_KSV_LIST);
			else
				hdcp_modify_stat(hdcp, HDCP_STA_CMP_RI);
		}
		break;

	case HDCP_STA_CMP_RI:
		{
			bool equal;

			if (!ri_ready(hdmi)) {
				dev_dbg(hdmi->dev, "ri not ready\n");
				break;
			}

			equal = ri_equal(hdmi);
			if (!equal && hdcp->ri_cmp_cnt >= MAX_RI_CMP_CNT) {
				dev_err(hdmi->dev, "ri not equal\n");
				hdcp->ri_cmp_cnt = 0;
				hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
			}

			if (!equal) {
				dev_dbg(hdmi->dev, "ri not equal\n");
				hdcp->ri_cmp_cnt++;
				break;
			}

			hdcp->ri_cmp_cnt = 0;
		}
		break;

	case HDCP_STA_READ_KSV_LIST:
		{
			u8 bcaps;
			u8 bstat;
			u8 dev_cnt;
			u8 sha_buf[20];
			u8 *ksv_list;
			int i;

			ddc_read(hdmi, HDCP_PORT, BCAPS,
				 &bcaps, sizeof(bcaps));

			if (!(bcaps & BCAPS_ADDR_RDY) &&
			    hdcp->k_list_check_cnt >= MAX_KSV_LIST_CHECK_CNT) {
				dev_err(hdmi->dev, "ksv list not ready\n");
				hdcp->k_list_check_cnt = 0;
				hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
				break;
			}

			if (!(bcaps & BCAPS_ADDR_RDY)) {
				dev_dbg(hdmi->dev, "ksv list not ready\n");
				hdcp->k_list_check_cnt++;
				break;
			}

			dev_dbg(hdmi->dev, "ksv list ready\n");
			hdcp->k_list_check_cnt = 0;

			ddc_read(hdmi, HDCP_PORT, BSTATUS,
				 &bstat, sizeof(bstat));
			if (bstat & MAX_CASCADE_EXCEEDED) {
				dev_err(hdmi->dev, "MAX_CASCADE_EXCEEDED\n");
				hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
				break;
			}

			ddc_read(hdmi, HDCP_PORT, DEV_CNT,
				 &dev_cnt, sizeof(dev_cnt));
			if (dev_cnt & MAX_DEV_EXCEEDE) {
				dev_err(hdmi->dev, "MAX_DEV_EXCEEDE\n");
				hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
				break;
			}

			if (!dev_cnt) {
				ksv_list = kzalloc(dev_cnt * HDCP_KEY_KSV_SIZE,
						   GFP_KERNEL);
				if (!ksv_list)
					break;
			}
			ddc_read(hdmi, HDCP_PORT, KSV_FIFO_REG,
				 ksv_list, dev_cnt * HDCP_KEY_KSV_SIZE);

			memset(sha_buf, 0, sizeof(sha_buf));
			ddc_read(hdmi, HDCP_PORT,
				 REPEATER_V_REG, sha_buf,
				      sizeof(sha_buf));

			for (i = 0; i < dev_cnt * HDCP_KEY_KSV_SIZE; i++)
				hdmi_write(hdmi, GRL_KSVLIST,
					   *(ksv_list + i));
			hdmi_write(hdmi, GRL_KSVLIST, bstat);
			hdmi_write(hdmi, GRL_KSVLIST, dev_cnt);
			for (i = 0; i < sizeof(sha_buf); i++)
				hdmi_write(hdmi, GRL_REPEATER_HASH,
					   *(sha_buf + i));
			hdmi_mask(hdmi, GRL_HDCP_CTL, HDCP_CTL_SHA_EN,
				  HDCP_CTL_SHA_EN);

			if (!dev_cnt)
				kfree(ksv_list);

			hdcp_modify_stat(hdcp, HDCP_STA_CMP_V);
		}
		break;

	case HDCP_STA_CMP_V:
		{
			u32 hdcp_sta;

			hdcp_sta = hdmi_read(hdmi, GRL_HDCP_STA);
			if ((hdcp_sta & HDCP_STA_V_RDY) &&
			    (hdcp_sta & HDCP_STA_V_MATCH))
				hdcp_modify_stat(hdcp, HDCP_STA_CMP_RI);
			else
				hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
		}
		break;

	default:
		break;
	}

	if (hdcp->stat == HDCP_STA_CMP_V)
		mod_timer(&hdcp->timer, jiffies + HZ * 500 / 1000);

	if (hdcp->stat != HDCP_STA_INACTIVE)
		mod_timer(&hdcp->timer, DELAY_TIME_DEFAULT);
}

static int hdmi_hpd_event(struct notifier_block *nb,
			  unsigned long action, void *data)
{
	struct hdmi_event_base *base = (struct hdmi_event_base *)data;
	struct device *hdmi_dev = base->source;
	struct mtk_hdcp *hdcp;
	struct mtk_hdmi *hdmi;

	hdmi = dev_get_drvdata(hdmi_dev);
	hdcp = (struct mtk_hdcp *)hdmi->hdcp;

	if (action == HDMI_CONNECTED && atomic_read(&hdcp->enable)) {
		hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
		mod_timer(&hdcp->timer, DELAY_TIME_DEFAULT);
	}

	if (action == HDMI_DISCONNECTED)
		hdcp_modify_stat(hdcp, HDCP_STA_INACTIVE);

	return 0;
}

static struct notifier_block hdmi_notifier = {
	.notifier_call = hdmi_hpd_event,
};

static ssize_t hdcp_key_store(struct device *dev, struct device_attribute *attr,
			      const char *buf, size_t count)
{
	struct mtk_hdmi *hdmi = dev_get_drvdata(dev);
	struct mtk_hdcp *hdcp;
	unsigned long flags;

	hdcp = hdmi_to_hdcp(hdmi);
	if (count != sizeof(hdcp->key)) {
		dev_err(hdmi->dev, "set hdcp key error!\n");
		return -EINVAL;
	}

	spin_lock_irqsave(&hdcp->lock, flags);
	memcpy(hdcp->key, buf, count);
	spin_unlock_irqrestore(&hdcp->lock, flags);

	return count;
}

static DEVICE_ATTR(hdcp_key, S_IWUSR, NULL, hdcp_key_store);

int mtk_hdmi_hdcp_enable(struct mtk_hdmi *hdmi)
{
	struct mtk_hdcp *hdcp;

	hdcp = hdmi_to_hdcp(hdmi);
	atomic_set(&hdcp->enable, true);
	hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
	return mod_timer(&hdcp->timer, DELAY_TIME_DEFAULT);
}
EXPORT_SYMBOL(mtk_hdmi_hdcp_enable);

int mtk_hdmi_hdcp_disable(struct mtk_hdmi *hdmi)
{
	struct mtk_hdcp *hdcp;

	hdcp = hdmi_to_hdcp(hdmi);
	atomic_set(&hdcp->enable, false);
	hdcp_modify_stat(hdcp, HDCP_STA_INACTIVE);
	return 0;
}
EXPORT_SYMBOL(mtk_hdmi_hdcp_disable);

int mtk_hdmi_hdcp_init(struct mtk_hdmi *hdmi)
{
	struct mtk_hdcp *hdcp;
	int ret;

	hdcp = devm_kzalloc(hdmi->dev, sizeof(*hdcp), GFP_KERNEL);
	if (!hdcp)
		return -ENOMEM;

	init_timer(&hdcp->timer);
	hdcp->timer.expires = DELAY_TIME_DEFAULT;
	hdcp->timer.data = (unsigned long)hdcp;
	hdcp->timer.function = hdcp_service;

	spin_lock_init(&hdcp->lock);
	hdcp->hdmi = hdmi;
	atomic_set(&hdcp->enable, false);
	hdmi->hdcp = (unsigned long)hdcp;

	ret = device_create_file(hdmi->conn.kdev, &dev_attr_hdcp_key);
	if (ret) {
		del_timer_sync(&hdcp->timer);
		dev_err(hdmi->dev, "create hdcp attribute failed\n");
		return ret;
	}

	ret = hdmi_register_notifier(&hdmi_notifier);
	if (ret) {
		del_timer_sync(&hdcp->timer);
		device_remove_file(hdmi->dev, &dev_attr_hdcp_key);
		dev_err(hdmi->dev, "register hdcp notifier failed\n");
		return ret;
	}

	return 0;
}
EXPORT_SYMBOL(mtk_hdmi_hdcp_init);

void mtk_hdmi_hdcp_exit(struct mtk_hdmi *hdmi)
{
	struct mtk_hdcp *hdcp;

	hdcp = hdmi_to_hdcp(hdmi);
	del_timer_sync(&hdcp->timer);
	device_remove_file(hdmi->dev, &dev_attr_hdcp_key);
	hdmi_unregister_notifier(&hdmi_notifier);
}
EXPORT_SYMBOL(mtk_hdmi_hdcp_exit);
