// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include "mtk_dp_hdcp1x.h"
#include "mtk_dp_reg.h"
#include "ca/tlcDpHdcp.h"
#include "mtk_dp_hdcp.h"
#include "mtk_dp.h"
#include <linux/regmap.h>

//Please replace AKSV and Key0~Key39 with your product key.
u8 DPTX_HDCP1X_KEY_REAL[289] = {
	//Need add AKSV(5Bytes) (The format can refer to P77 of HDCP SPEC1_1)
		//For Example
		//0x14, 0xf7, 0x61, 0x03, 0xb7,
	//dummy(3Bytes)
	0x00, 0x00, 0x00,
	//Key0 ~ Key39 (The format can refer to P77 of HDCP SPEC1_1)
		//For Example
		//0x69, 0x1e, 0x13, 0x8f, 0x58, 0xa4, 0x4d,	// Key 0
		//...
		//0x41, 0x20, 0x56, 0xb4, 0xbb, 0x73, 0x25,	// Key 39
	//Ln_seed(1Byte)
	0x00
};

static u32 pre_time;

static u32 mtk_dp_hdcp1x_read(struct mtk_hdcp_info *hdcp_info, u32 offset)
{
	u32 read_val;
	int ret;

	ret = regmap_read(hdcp_info->regs, offset, &read_val);
	if (ret) {
		pr_err("Failed to read register 0x%x: %d\n", offset, ret);
		return 0;
	}

	return read_val;
}

static void mtk_dp_hdcp1x_update_bits(struct mtk_hdcp_info *hdcp_info, u32 offset, u32 val,
				      u32 mask)
{
	int ret;

	ret = regmap_update_bits(hdcp_info->regs, offset, mask, val);
	if (ret)
		pr_err("Failed to update register 0x%x with value 0x%x, mask 0x%x: %d\n",
		       offset, val, mask, ret);
}

static u32 get_system_time(void)
{
	u32 tms = (u32)((sched_clock() / 1000000) % 1000000);
	return tms;
}

static u32 get_time_diff(u32 pre_time)
{
	u32 post_time = get_system_time();

	if (pre_time > post_time)
		return ((1000000 - pre_time) + post_time);
	else
		return (post_time - pre_time);
}

void mhal_DP_TX_HDCP1X_start_cipher(struct mtk_hdcp_info *hdcp_info, bool enable)
{
	if (enable) {
		mtk_dp_hdcp1x_update_bits(hdcp_info, MTK_DP_TRANS_P0_3480,
					  REQ_BLOCK_CIPHER_AUTH, REQ_BLOCK_CIPHER_AUTH);
		mtk_dp_hdcp1x_update_bits(hdcp_info, MTK_DP_TRANS_P0_3480,
					  KM_GENERATED, KM_GENERATED);
	} else {
		mtk_dp_hdcp1x_update_bits(hdcp_info, MTK_DP_TRANS_P0_3480, 0, KM_GENERATED);
		mtk_dp_hdcp1x_update_bits(hdcp_info, MTK_DP_TRANS_P0_3480, 0,
					  REQ_BLOCK_CIPHER_AUTH);
	}
}

bool mhal_DP_TX_HDCP1X_get_TX_R0_available(struct mtk_hdcp_info *hdcp_info)
{
	bool R0_available;

	if (mtk_dp_hdcp1x_read(hdcp_info, MTK_DP_TRANS_P0_34A4) & BIT(12))
		R0_available = true;
	else
		R0_available = false;

	return R0_available;
}

void mhal_DP_TX_HDCP1X_set_TX_repeater(struct mtk_hdcp_info *hdcp_info, bool enable)
{
	if (enable)
		mtk_dp_hdcp1x_update_bits(hdcp_info, MTK_DP_TRANS_P0_34A4, BIT(15), BIT(15));
	else
		mtk_dp_hdcp1x_update_bits(hdcp_info, MTK_DP_TRANS_P0_34A4, 0,  BIT(15));

#ifdef IF_ZERO
	if (hdcp_info->hdcp1x_info.repeater) {
		u8 temp;

		temp = BIT(0);//REAUTHENTICATION_ENABLE_IRQ_HPD
		drm_dp_dpcd_write(hdcp_info->aux, DPCD_6803B, &temp, 1);
	}
#endif
}

void mdrv_DP_TX_HDCP1X_set_start_auth(struct mtk_hdcp_info *hdcp_info, bool enable)
{
	hdcp_info->hdcp1x_info.enable = enable;

	if (enable) {
		hdcp_info->auth_status = AUTH_INIT;
		hdcp_info->hdcp1x_info.main_states = HDCP1X_main_state_A0;
		hdcp_info->hdcp1x_info.sub_states = HDCP1X_sub_FSM_IDLE;
	} else {
		hdcp_info->auth_status = AUTH_ZERO;
		hdcp_info->hdcp1x_info.main_states = HDCP1X_main_state_H2;
		hdcp_info->hdcp1x_info.sub_states = HDCP1X_sub_FSM_IDLE;
		tee_hdcp_enable_encrypt(false, HDCP_NONE);
		mhal_DP_TX_HDCP1X_start_cipher(hdcp_info, false);
		tee_hdcp1x_soft_rst();
	}

	hdcp_info->hdcp1x_info.retry_count = 0;
}

bool mdrv_DP_TX_HDCP1x_support(struct mtk_hdcp_info *hdcp_info)
{
	u8 temp_buffer[2];

	drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_BCAPS, temp_buffer, 0x1);

	hdcp_info->hdcp1x_info.enable = temp_buffer[0x0] & BIT(0);
	hdcp_info->hdcp1x_info.repeater = (temp_buffer[0x0] & BIT(1)) >> 1;

	pr_info("HDCP1.3 CAPABLE: %d, Reapeater: %d\n",
		hdcp_info->hdcp1x_info.enable,
		hdcp_info->hdcp1x_info.repeater);

	if (!hdcp_info->hdcp1x_info.enable)
		return false;

	if (tee_add_device(HDCP_VERSION_1X) != RET_SUCCESS) {
		pr_err("HDCP TA has some error\n");
		hdcp_info->hdcp1x_info.enable = false;
	}

	return hdcp_info->hdcp1x_info.enable;
}

bool mdrv_DP_TX_HDCP1X_irq(struct mtk_hdcp_info *hdcp_info)
{
	u8 rx_status = 0;
	u8 clear_cp_irq = BIT(2);

	drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_BSTATUS, &rx_status,
			 DP_HDCP1_BSTATUS_SIZE);
	pr_info("CP_IRQ Bstatus:0x%x\n", rx_status);
	if (rx_status & BIT(1)) {
		pr_info("R0'_AVAILABLE Ready!\n");
		hdcp_info->hdcp1x_info.R0_read = true;
	}

	if (rx_status & BIT(0)) {
		pr_info("KSV_READY Ready!\n");
		hdcp_info->hdcp1x_info.ksv_ready = true;
	}

	if (rx_status & BIT(2) || rx_status & BIT(3)) {
		pr_info("Re-Auth HDCP1X!\n");
		mdrv_DP_TX_HDCP1X_set_start_auth(hdcp_info, true);
		mdrv_DP_TX_re_authentication(hdcp_info);
	}

	drm_dp_dpcd_write(hdcp_info->aux, DP_DEVICE_SERVICE_IRQ_VECTOR, &clear_cp_irq, 0x1);

	return true;
}

bool mdrv_DP_TX_HDCP1X_init(struct mtk_hdcp_info *hdcp_info)
{
	u8 i;

	hdcp_info->hdcp1x_info.ksv_ready = false;
	hdcp_info->hdcp1x_info.R0_read = false;
	hdcp_info->hdcp1x_info.b_status = 0x00;
	for (i = 0; i < 5; i++) {
		hdcp_info->hdcp1x_info.b_ksv[i] = 0x00;
		hdcp_info->hdcp1x_info.a_ksv[i] = 0x00;
	}

	for (i = 0; i < 5; i++)
		hdcp_info->hdcp1x_info.v[i] = 0x00;

	hdcp_info->hdcp1x_info.b_info[0] = 0x00;
	hdcp_info->hdcp1x_info.b_info[1] = 0x00;
	hdcp_info->hdcp1x_info.MAX_CASCADE = false;
	hdcp_info->hdcp1x_info.MAX_DEVS = false;
	hdcp_info->hdcp1x_info.DEVICE_COUNT = 0x00;

	tee_hdcp_enable_encrypt(false, HDCP_NONE);
	mhal_DP_TX_HDCP1X_start_cipher(hdcp_info, false);
	tee_hdcp1x_soft_rst();

	return true;
}

bool mdrv_DP_TX_HDCP1X_read_sink_b_ksv(struct mtk_hdcp_info *hdcp_info)
{
	u8 read_buffer[5], i;

	if (hdcp_info->hdcp1x_info.enable) {
		drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_BKSV, read_buffer, 5);

		for (i = 0; i < 5; i++) {
			hdcp_info->hdcp1x_info.b_ksv[i] =
				read_buffer[i];
			pr_info("Bksv = 0x%x\n", read_buffer[i]);
		}
	}

	return true;
}

bool mdrv_DP_TX_HDCP1X_check_sink_KSV_ready(struct mtk_hdcp_info *hdcp_info)
{
	u8 read_buffer;

	drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_BSTATUS, &read_buffer, 1);

	hdcp_info->hdcp1x_info.ksv_ready =
		(read_buffer & BIT(0))  ? true : false;

	return hdcp_info->hdcp1x_info.ksv_ready;
}

bool mdrv_DP_TX_HDCP1X_check_sink_cap(struct mtk_hdcp_info *hdcp_info)
{
	u8  read_buffer[0x2];

	drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_BCAPS, read_buffer, 1);

	hdcp_info->hdcp1x_info.repeater =
		(read_buffer[0] & BIT(1)) ? true : false;

	return true;
}

bool mdrv_DP_TX_HDCP1X_read_sink_b_info(struct mtk_hdcp_info *hdcp_info)
{
	u8 read_buffer[2];

	drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_BINFO, read_buffer, 2);

	hdcp_info->hdcp1x_info.b_info[0] = read_buffer[0];
	hdcp_info->hdcp1x_info.b_info[1] = read_buffer[1];
	hdcp_info->hdcp1x_info.MAX_CASCADE =
		(read_buffer[1] & BIT(3)) ? true : false;
	hdcp_info->hdcp1x_info.MAX_DEVS =
		(read_buffer[0] & BIT(7)) ? true : false;
	hdcp_info->hdcp1x_info.DEVICE_COUNT = read_buffer[0] & 0x7F;

	pr_info("HDCP Binfo MAX_CASCADE_EXCEEDED = %d\n",
		hdcp_info->hdcp1x_info.MAX_CASCADE);
	pr_info("HDCP Binfo DEPTH = %d\n", read_buffer[1] & 0x07);
	pr_info("HDCP Binfo MAX_DEVS_EXCEEDED = %d\n",
		hdcp_info->hdcp1x_info.MAX_DEVS);
	pr_info("HDCP Binfo DEVICE_COUNT = %d\n",
		hdcp_info->hdcp1x_info.DEVICE_COUNT);
	return true;
}

bool mdrv_DP_TX_HDCP1X_read_sink_KSV(struct mtk_hdcp_info *hdcp_info,
				     u8 dev_count)
{
	u8 i;
	u8 times = dev_count / 3;
	u8 remain = dev_count % 3;

	if (times > 0) {
		for (i = 0; i < times; i++)
			drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_KSV_FIFO,
					 hdcp_info->hdcp1x_info.KSVFIFO + i * 15,
				15);
	}

	if (remain > 0)
		drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_KSV_FIFO,
				 hdcp_info->hdcp1x_info.KSVFIFO + times * 15,
			remain * 5);

	pr_info("HDCP Read ksvfifo = %x\n",	hdcp_info->hdcp1x_info.KSVFIFO[0]);
	pr_info("HDCP Read ksvfifo = %x\n",	hdcp_info->hdcp1x_info.KSVFIFO[1]);
	pr_info("HDCP Read ksvfifo = %x\n",	hdcp_info->hdcp1x_info.KSVFIFO[2]);
	pr_info("HDCP Read ksvfifo = %x\n",	hdcp_info->hdcp1x_info.KSVFIFO[3]);
	pr_info("HDCP Read ksvfifo = %x\n",	hdcp_info->hdcp1x_info.KSVFIFO[4]);

	return true;
}

bool mdrv_DP_TX_HDCP1X_read_sink_SHA_V(struct mtk_hdcp_info *hdcp_info)
{
	u8 read_buffer[4], i, j;

	for (i = 0; i < 5; i++) {
		drm_dp_dpcd_read(hdcp_info->aux,
				 0x68014 + (i * 4), read_buffer, 4);
		for (j = 0; j < 4; j++) {
			hdcp_info->hdcp1x_info.v[(i * 4) + j] =
				read_buffer[3 - j];
			pr_info("HDCP Read sink V = %x\n",
				hdcp_info->hdcp1x_info.v[(i * 4) + j]);
		}
	}

	return true;
}

bool mdrv_DP_TX_HDCP1X_auth_with_repeater(struct mtk_hdcp_info *hdcp_info)
{
	bool ret = false;
	u8 *buffer = NULL;
	u32 len = 0;

	if (hdcp_info->hdcp1x_info.DEVICE_COUNT > HDCP1X_REP_MAXDEVS) {
		pr_err("HDCP Repeater: %d DEVs!\n",
		       hdcp_info->hdcp1x_info.DEVICE_COUNT);
		return false;
	}

	mdrv_DP_TX_HDCP1X_read_sink_KSV(hdcp_info,
					hdcp_info->hdcp1x_info.DEVICE_COUNT);
	mdrv_DP_TX_HDCP1X_read_sink_SHA_V(hdcp_info);

	len = hdcp_info->hdcp1x_info.DEVICE_COUNT * 5 + 2;
	buffer = kmalloc(len, GFP_KERNEL);
	if (!buffer) {
		pr_err("Out of Memory\n");
		return false;
	}

	memcpy(buffer, hdcp_info->hdcp1x_info.KSVFIFO, len - 2);
	memcpy(buffer + (len - 2), hdcp_info->hdcp1x_info.b_info, 2);
	if (tee_hdcp1x_compute_compare_v(buffer, len, hdcp_info->hdcp1x_info.v)
		== RET_COMPARE_PASS) {
		pr_info("Check V' PASS\n");
		ret = true;
	} else {
		pr_info("Check V' Fail\n");
	}

	kfree(buffer);
	return ret;
}

bool mdrv_DP_TX_HDCP1X_verify_b_ksv(struct mtk_hdcp_info *hdcp_info)
{
	int i, j, k = 0;
	u8 ksv;

	for (i = 0; i < 5; i++) {
		ksv = hdcp_info->hdcp1x_info.b_ksv[i];
		for (j = 0; j < 8; j++)
			k += (ksv >> j) & 0x01;
	}

	if (k != 20) {
		pr_err("Check BKSV 20'1' 20'0' Fail\n");
		return false;
	}

	return true;
}

bool mdrv_DP_TX_HDCP1X_write_a_ksv(struct mtk_hdcp_info *hdcp_info)
{
	u8 temp;
	int i, k, j;

	tee_get_aksv(hdcp_info->hdcp1x_info.a_ksv);
	drm_dp_dpcd_write(hdcp_info->aux, DP_AUX_HDCP_AKSV,
			  hdcp_info->hdcp1x_info.a_ksv, 5);

	for (i = 0, k = 0; i < 5; i++) {
		temp = hdcp_info->hdcp1x_info.a_ksv[i];

		for (j = 0; j < 8; j++)
			k += (temp >> j) & 0x01;
		pr_info("Aksv 0x%x\n", temp);
	}

	if (k != 20) {
		pr_err("Check AKSV 20'1' 20'0' Fail\n");
		return false;
	}

	return true;
}

void mdrv_DP_TX_HDCP1X_write_an(struct mtk_hdcp_info *hdcp_info)
{
	u8 an_value[0x8] = {//on DP Spec p99
		0x03, 0x04, 0x07, 0x0C, 0x13, 0x1C, 0x27, 0x34};

	tee_hdcp1x_set_tx_an(an_value);
	drm_dp_dpcd_write(hdcp_info->aux, DP_AUX_HDCP_AN, an_value, 8);
	mdelay(5);
}

bool mdrv_DP_TX_HDCP1X_check_R0(struct mtk_hdcp_info *hdcp_info)
{
	u8 temp_value[2];
	u8 retry_count = 0;
	bool sink_R0_available = false;

	if (!mhal_DP_TX_HDCP1X_get_TX_R0_available(hdcp_info)) {
		pr_err("HDCP ERR: R0 No Available\n");
		return false;
	}

	if (!hdcp_info->hdcp1x_info.R0_read) {
		drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_BSTATUS, temp_value, 1);
		sink_R0_available =
			((temp_value[0x0] & BIT(1)) == BIT(1)) ? true : false;

		if (!sink_R0_available) {
			drm_dp_dpcd_read(hdcp_info->aux,
					 DP_AUX_HDCP_BSTATUS, temp_value, 1);
			sink_R0_available =
				((temp_value[0x0] & BIT(1)) == BIT(1))
					? true : false;

			if (!sink_R0_available)
				return false;
		}
	}

	while (retry_count < 3) {
		drm_dp_dpcd_read(hdcp_info->aux,
				 DP_AUX_HDCP_RI_PRIME, temp_value, 2);

		if (tee_compare_r0(temp_value, 2) == RET_COMPARE_PASS)
			return true;

		pr_info("R0 check FAIL:Rx_R0=0x%x%x\n",
			temp_value[0x1], temp_value[0x0]);
		mdelay(5);

		retry_count++;
	}
	return false;
}

void mdrv_DP_TX_HDCP1X_state_rst(struct mtk_hdcp_info *hdcp_info)
{
	pr_info("Before State Reset:(M : S)= (%d, %d)",
		hdcp_info->hdcp1x_info.main_states,
		hdcp_info->hdcp1x_info.sub_states);
	hdcp_info->hdcp1x_info.main_states = HDCP1X_main_state_A0;
	hdcp_info->hdcp1x_info.sub_states = HDCP1X_sub_FSM_IDLE;
}

void mdrv_DP_TX_HDCP1X_FSM(struct mtk_hdcp_info *hdcp_info)
{
	static int pre_main, pre_sub;

	if (pre_main != hdcp_info->hdcp1x_info.main_states ||
	    hdcp_info->hdcp1x_info.sub_states != pre_sub) {
		pr_info("HDCP1.x State(M : S)= (%d, %d)",
			hdcp_info->hdcp1x_info.main_states,
			hdcp_info->hdcp1x_info.sub_states);
		pre_main = hdcp_info->hdcp1x_info.main_states;
		pre_sub = hdcp_info->hdcp1x_info.sub_states;
	}

	switch (hdcp_info->hdcp1x_info.main_states) {
	case HDCP1X_main_state_H2:
		switch (hdcp_info->hdcp1x_info.sub_states) {
		case HDCP1X_sub_FSM_IDLE:
			break;
		case HDCP1X_sub_FSM_auth_fail:
			tee_hdcp_enable_encrypt(false, HDCP_NONE);
			pr_info("HDCP1.3 Authentication Fail\n");
			hdcp_info->auth_status = AUTH_FAIL;
			hdcp_info->hdcp1x_info.main_states =
					HDCP1X_main_state_H2;
			hdcp_info->hdcp1x_info.sub_states =
					HDCP1X_sub_FSM_IDLE;
			break;

		default:
			pr_err("HDCP A0 Sub Invalid State\n");
			break;
		}

		break;
	case HDCP1X_main_state_A0:
		switch (hdcp_info->hdcp1x_info.sub_states) {
		case HDCP1X_sub_FSM_IDLE:
			if (hdcp_info->hdcp1x_info.retry_count
				> HDCP1X_REAUNTH_COUNT) {
				pr_info("Too much retry!\n");
				hdcp_info->hdcp1x_info.main_states =
					HDCP1X_main_state_H2;
				hdcp_info->hdcp1x_info.sub_states =
					HDCP1X_sub_FSM_auth_fail;
			} else {
				mdrv_DP_TX_HDCP1X_init(hdcp_info);
				hdcp_info->hdcp1x_info.main_states =
					HDCP1X_main_state_A0;
				hdcp_info->hdcp1x_info.sub_states =
					HDCP1X_sub_FSM_CHECKHDCPCAPABLE;
			}

			break;
		case HDCP1X_sub_FSM_CHECKHDCPCAPABLE:
			if (hdcp_info->hdcp1x_info.enable) {
				hdcp_info->hdcp1x_info.retry_count++;
				hdcp_info->hdcp1x_info.main_states =
					HDCP1X_main_state_A1;
				hdcp_info->hdcp1x_info.sub_states =
					HDCP1X_sub_FSM_exchange_KSV;
			} else {
				mdrv_DP_TX_HDCP1X_state_rst(hdcp_info);
			}
			break;

		default:
			pr_err("HDCP A0 Sub Invalid State\n");
			break;
		}
		break;
	case HDCP1X_main_state_A1:
		switch (hdcp_info->hdcp1x_info.sub_states) {
		case HDCP1X_sub_FSM_exchange_KSV:
			mdrv_DP_TX_HDCP1X_write_an(hdcp_info);
			if (mdrv_DP_TX_HDCP1X_write_a_ksv(hdcp_info)) {
				pre_time = get_system_time();
				hdcp_info->hdcp1x_info.main_states =
					HDCP1X_main_state_A1;
				hdcp_info->hdcp1x_info.sub_states =
					HDCP1X_sub_FSM_verify_bksv;
			} else {
				mdrv_DP_TX_HDCP1X_state_rst(hdcp_info);
			}
			break;

		case HDCP1X_sub_FSM_verify_bksv:
			mdrv_DP_TX_HDCP1X_read_sink_b_ksv(hdcp_info);
			mhal_DP_TX_HDCP1X_set_TX_repeater(hdcp_info,
							  hdcp_info->hdcp1x_info.repeater);

			if (get_time_diff(pre_time)
				< HDCP1X_BSTATUS_TIMEOUT_CNT) {
				pre_time = get_system_time();
				if (mdrv_DP_TX_HDCP1X_verify_b_ksv(hdcp_info)) {
					hdcp_info->hdcp1x_info.main_states =
						HDCP1X_main_state_A2;
					hdcp_info->hdcp1x_info.sub_states =
						HDCP1X_sub_FSM_computation;
				} else {
					mdrv_DP_TX_HDCP1X_state_rst(hdcp_info);
					pr_info("Invalid BKSV!!\n");
				}
			} else {
				mdrv_DP_TX_HDCP1X_state_rst(hdcp_info);
				}
			break;

		default:
			pr_err("HDCP A1 Sub Invalid State\n");
			break;
		}
		break;

	case HDCP1X_main_state_A2:
		switch (hdcp_info->hdcp1x_info.sub_states) {
		case HDCP1X_sub_FSM_computation:
			tee_calculate_lm(hdcp_info->hdcp1x_info.b_ksv);
			mhal_DP_TX_HDCP1X_start_cipher(hdcp_info, true);
			hdcp_info->hdcp1x_info.main_states =
				HDCP1X_main_state_A3;
			hdcp_info->hdcp1x_info.sub_states =
				HDCP1X_sub_FSM_check_R0;
			pre_time = get_system_time();
			break;

		default:
			pr_err("HDCP A2 Sub Invalid State\n");
			break;
		}
		break;

	case HDCP1X_main_state_A3:
		switch (hdcp_info->hdcp1x_info.sub_states) {
		case HDCP1X_sub_FSM_check_R0:
			/*wait 100ms(at least) before check R0*/
			if (get_time_diff(pre_time) < HDCP1X_R0_WDT &&
			    !hdcp_info->hdcp1x_info.R0_read) {
				mdelay(10);
				break;
			}

			if (mdrv_DP_TX_HDCP1X_check_R0(hdcp_info)) {
				tee_hdcp_enable_encrypt(true, HDCP_V1);
				hdcp_info->hdcp1x_info.main_states =
					HDCP1X_main_state_A5;
				hdcp_info->hdcp1x_info.sub_states =
					HDCP1X_sub_FSM_IDLE;
			} else {
				mdrv_DP_TX_HDCP1X_state_rst(hdcp_info);
			}

			break;

		default:
			pr_err("HDCP A3 Sub Invalid State!\n");
			break;
		}
		break;

	case HDCP1X_main_state_A4:
		switch (hdcp_info->hdcp1x_info.sub_states) {
		case HDCP1X_sub_FSM_IDLE:
			break;
		case HDCP1X_sub_FSM_auth_done:
			pr_info("HDCP1X: Authentication done!\n");
			hdcp_info->hdcp1x_info.retry_count = 0;
			hdcp_info->auth_status = AUTH_PASS;
			hdcp_info->hdcp1x_info.main_states =
						HDCP1X_main_state_A4;
			hdcp_info->hdcp1x_info.sub_states =
						HDCP1X_sub_FSM_IDLE;

			//unmute;
			break;

		default:
			break;
		}
		break;

	case HDCP1X_main_state_A5:
		switch (hdcp_info->hdcp1x_info.sub_states) {
		case HDCP1X_sub_FSM_IDLE:
			mdrv_DP_TX_HDCP1X_check_sink_cap(hdcp_info);
			if (hdcp_info->hdcp1x_info.repeater) {
				pr_info("HDCP1X:Repeater!\n");
				pre_time = get_system_time();
				hdcp_info->hdcp1x_info.main_states =
					HDCP1X_main_state_A6;
				hdcp_info->hdcp1x_info.sub_states =
					HDCP1X_sub_FSM_polling_rdy_bit;
			} else {
				pr_info("HDCP1X:No Repeater!\n");
				hdcp_info->hdcp1x_info.main_states =
						HDCP1X_main_state_A4;
				hdcp_info->hdcp1x_info.sub_states =
						HDCP1X_sub_FSM_auth_done;
			}
			break;

		default:
			pr_err("Invalid State!\n");
			break;
		}
		break;

	case HDCP1X_main_state_A6:
		switch (hdcp_info->hdcp1x_info.sub_states) {
		case HDCP1X_sub_FSM_polling_rdy_bit:
			if (get_time_diff(pre_time) > HDCP1X_REP_RDY_WDT) {
				mdrv_DP_TX_HDCP1X_state_rst(hdcp_info);
				break;
			}

			if (!hdcp_info->hdcp1x_info.ksv_ready &&
			    get_time_diff(pre_time)
					> HDCP1X_REP_RDY_WDT / 2)
				mdrv_DP_TX_HDCP1X_check_sink_KSV_ready(hdcp_info);

			if (hdcp_info->hdcp1x_info.ksv_ready) {
				mdrv_DP_TX_HDCP1X_read_sink_b_info(hdcp_info);
				hdcp_info->hdcp1x_info.main_states =
					HDCP1X_main_state_A7;
				hdcp_info->hdcp1x_info.sub_states =
					HDCP1X_sub_FSM_auth_with_repeater;
				hdcp_info->hdcp1x_info.ksv_ready = false;
			}
			break;
		default:
			pr_err("Invalid State!\n");
			break;
		}
		break;

	case HDCP1X_main_state_A7:
		switch (hdcp_info->hdcp1x_info.sub_states) {
		case HDCP1X_sub_FSM_auth_with_repeater:
			if (hdcp_info->hdcp1x_info.MAX_CASCADE ||
			    hdcp_info->hdcp1x_info.MAX_DEVS){
				pr_err("MAX CASCADE or MAX DEVS!\n");
				mdrv_DP_TX_HDCP1X_state_rst(hdcp_info);
				break;
			}

			if (mdrv_DP_TX_HDCP1X_auth_with_repeater(hdcp_info)) {
				hdcp_info->hdcp1x_info.main_states =
						HDCP1X_main_state_A4;
				hdcp_info->hdcp1x_info.sub_states =
						HDCP1X_sub_FSM_auth_done;
			} else {
				mdrv_DP_TX_HDCP1X_state_rst(hdcp_info);
			}

			break;

		default:
			pr_err("Invalid State!\n");
			break;
		}
		break;

	default:
		break;
	}
}

