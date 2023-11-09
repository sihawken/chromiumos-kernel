// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019-2023 MediaTek Inc.
 */

#include "mtk_dp_hdcp2.h"
#include "mtk_dp_reg.h"
#include "ca/tlcDpHdcp.h"
#include "mtk_dp_hdcp.h"
#include "mtk_dp.h"
#include <linux/regmap.h>

#define DPTXHDCPFUNC(fmt, arg...)		\
	pr_info("[DPTXHDCP][%s line:%d]"pr_fmt(fmt), __func__, __LINE__, ##arg)

#define DPTXHDCPMSG(fmt, arg...)                                  \
		pr_info("[DPTXHDCP]"pr_fmt(fmt), ##arg)

struct hdcp2_info_tx {
	u8 rtx[HDCP2_RTX_SIZE];
	u8 tx_caps[HDCP2_TXCAPS_SIZE];
	u8 ekpub_km[HDCP2_EKPUBKM_SIZE];
	u8 eks[HDCP2_EDKEYKS_SIZE];
	u8 v_prime[HDCP2_VPRIME_SIZE];
	u8 rn[HDCP2_RN_SIZE];
	u8 riv[HDCP2_RIV_SIZE];
	u8 seq_num_M[HDCP2_SEQ_NUM_M_SIZE];
	u8 k[HDCP2_K_SIZE];
	u8 stream_ID_type[HDCP2_STREAMID_TYPE_SIZE];
};

struct hdcp2_info_rx {
	u8 cert[HDCP2_CERTRX_SIZE];
	u8 rrx[HDCP2_RRX_SIZE];
	u8 rx_caps[HDCP2_RXCAPS_SIZE];
	u8 rx_info[HDCP2_RXINFO_SIZE];
	u8 ekh_km[HDCP2_EKHKM_SIZE];
	u8 v_prime[HDCP2_VPRIME_SIZE];
	u8 m_prime[HDCP2_REP_MPRIME_SIZE];
	u8 h_prime[HDCP2_HPRIME_SIZE];
	u8 l_prime[HDCP2_LPRIME_SIZE];
	u8 recv_ID_list[HDCP2_MAX_DEVICE_COUNT * HDCP2_RECVID_SIZE];
	u8 seq_num_v[HDCP2_SEQ_NUM_V_SIZE];
};

struct hdcp2_info_tx hdcp_tx;
struct hdcp2_info_rx hdcp_rx;

u8 t_rtx[HDCP2_RTX_SIZE] = {
	0x18, 0xfa, 0xe4, 0x20, 0x6a, 0xfb, 0x51, 0x49
};

u8 t_tx_caps[HDCP2_TXCAPS_SIZE] = {
	0x02, 0x00, 0x00
};

u8 t_rn[HDCP2_RN_SIZE] = {
	0x32, 0x75, 0x3e, 0xa8, 0x78, 0xa6, 0x38, 0x1c
};

u8 t_riv[HDCP2_RIV_SIZE] = {
	0x40, 0x2b, 0x6b, 0x43, 0xc5, 0xe8, 0x86, 0xd8
};

struct HDCP2_HANDLER {
	u8 main_state;
	u8 sub_state;
	u8 down_stream_dev_cnt;
	u8 HDCP_RX_ver;
	bool send_AKE_init:1;
	bool get_recv_ID_list:1;
	bool stored_km:1;
	bool send_LC_init:1;
	bool send_ACK:1;
	bool sink_is_repeater:1;
	bool recv_msg:1;
	bool send_pair:1;
	u32 seq_num_V_cnt;
	u32 retry_cnt;
};

struct HDCP2_HANDLER hdcp_handler;
struct HDCP2_PAIRING_INFO stored_pairing_info;
static u32 pre_time;

static void mtk_dp_hdcp2x_update_bits(struct mtk_hdcp_info *hdcp_info, u32 offset, u32 val,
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

void HDCP_TX_cmm_dump_hex(const char *name, const unsigned char *data, int len)
{
	int pos = 0;

	if (!data || len <= 0)
		return;

	pr_info("----Start Dump:%s %d---\n", name, len);

	while (pos < len) {
		pr_info("[%d]|0x%x\n", pos, data[pos]);
		pos++;
	}

	pr_info("--------END---------\n");
}

void HDCP_TX_HDCP2_set_state(u8 main_state, u8 sub_state)
{
	hdcp_handler.main_state = main_state;
	hdcp_handler.sub_state = sub_state;
}

void HDCP_TX_HDCP2_set_auth_pass(struct mtk_hdcp_info *hdcp_info, bool enable)
{
	if (enable) {
		mtk_dp_hdcp2x_update_bits(hdcp_info, MTK_DP_TRANS_P0_3400, BIT(11), BIT(11));
		mtk_dp_hdcp2x_update_bits(hdcp_info, MTK_DP_TRANS_P0_34A4, BIT(4), BIT(4));
	} else {
		mtk_dp_hdcp2x_update_bits(hdcp_info, MTK_DP_TRANS_P0_3400, 0, BIT(11));
		mtk_dp_hdcp2x_update_bits(hdcp_info, MTK_DP_TRANS_P0_34A4, 0, BIT(4));
	}
}

void HDCP_TX_HDCP2_enable_auth(struct mtk_hdcp_info *hdcp_info, bool enable)
{
	DPTXHDCPFUNC();
	HDCP_TX_HDCP2_set_auth_pass(hdcp_info, enable);
	if (enable) {
		u32 version = HDCP_V2_3;

		if (hdcp_rx.rx_info[1] & BIT(0))
			version = HDCP_V1;
		else if (hdcp_rx.rx_info[1] & BIT(1))
			version = HDCP_V2;

		tee_hdcp_enable_encrypt(enable, version);
		mtk_dp_hdcp2x_update_bits(hdcp_info, MTK_DP_ENC0_P0_3000, BIT(5), BIT(5));
	} else {
		tee_hdcp_enable_encrypt(enable, HDCP_NONE);
		mtk_dp_hdcp2x_update_bits(hdcp_info, MTK_DP_ENC0_P0_3000, 0, BIT(5));
	}
}

int HDCP_TX_HDCP2_init(struct mtk_hdcp_info *hdcp_info)
{
	int err_code = HDCP_ERR_NONE;

	DPTXHDCPFUNC();

	memset(&hdcp_tx, 0, sizeof(struct hdcp2_info_tx));
	memset(&hdcp_rx, 0, sizeof(struct hdcp2_info_rx));
	memcpy(hdcp_tx.rtx, t_rtx, HDCP2_RTX_SIZE);
	memcpy(hdcp_tx.tx_caps, t_tx_caps, HDCP2_TXCAPS_SIZE);
	memcpy(hdcp_tx.rn, t_rn, HDCP2_RN_SIZE);
	memcpy(hdcp_tx.riv, t_riv, HDCP2_RIV_SIZE);

	memset(&hdcp_handler, 0, sizeof(struct HDCP2_HANDLER));
	memset(&stored_pairing_info, 0, sizeof(struct HDCP2_PAIRING_INFO));

	pre_time = 0;
	HDCP_TX_HDCP2_enable_auth(hdcp_info, false);

	return err_code;
}

void mdrv_DP_TX_HDCP2_rest_variable(struct mtk_hdcp_info *hdcp_info)
{
	hdcp_info->hdcp2_info.read_certrx = false;
	hdcp_info->hdcp2_info.read_H_prime = false;
	hdcp_info->hdcp2_info.read_pairing = false;
	hdcp_info->hdcp2_info.read_L_prime = false;
	hdcp_info->hdcp2_info.ks_exchange_done = false;
	hdcp_info->hdcp2_info.read_V_prime = false;
}

void mhal_DP_TX_HDCP2_fill_stream_type(struct mtk_hdcp_info *hdcp_info, u8 uc_type)
{
	mtk_dp_hdcp2x_update_bits(hdcp_info, MTK_DP_TRANS_P0_34D0, uc_type, 0xff);
}

bool HDCP_TX_HDCP2_inc_seq_num_m(void)
{
	u8 i = 0;
	u32 temp_value = 0;

	for (i = 0; i < HDCP2_SEQ_NUM_M_SIZE; i++)
		temp_value |= hdcp_tx.seq_num_M[i] << (i * 8);

	if (temp_value == 0xFFFFFF)
		return false;

	temp_value++;

	for (i = 0; i < HDCP2_SEQ_NUM_M_SIZE; i++)
		hdcp_tx.seq_num_M[i] =
			(temp_value & ((u32)0xFF << (i * 8))) >> (i * 8);
	return true;
}

bool HDCP_TX_HDCP2_process_rep_auth_stream_manage(struct mtk_hdcp_info *hdcp_info)
{
	bool ret = false;

	hdcp_tx.k[0] = 0x00;
	hdcp_tx.k[1] = 0x01;

	hdcp_tx.stream_ID_type[0] = 0x00; //Payload ID
	hdcp_tx.stream_ID_type[1] = hdcp_info->hdcp2_info.stream_ID_type;

	ret = HDCP_TX_HDCP2_inc_seq_num_m();

	return ret;
}

bool HDCP_TX_HDCP2_recv_rep_auth_send_recv_ID_list(struct mtk_hdcp_info *hdcp_info)
{
	bool ret = false;
	u8 *buffer = NULL;
	u32 len = 0, len_recv_ID_list = 0;

	len_recv_ID_list =
		hdcp_info->hdcp2_info.device_count * HDCP2_RECVID_SIZE;
	len = len_recv_ID_list + HDCP2_RXINFO_SIZE + HDCP2_SEQ_NUM_V_SIZE;
	buffer = kmalloc(len, GFP_KERNEL);
	if (!buffer) {
		pr_err("Out of Memory\n");
		return ret;
	}

	memcpy(buffer, hdcp_rx.recv_ID_list, len_recv_ID_list);
	memcpy(buffer + len_recv_ID_list, hdcp_rx.rx_info, HDCP2_RXINFO_SIZE);
	memcpy(buffer + len_recv_ID_list + HDCP2_RXINFO_SIZE,
	       hdcp_rx.seq_num_v, HDCP2_SEQ_NUM_V_SIZE);

	if (tee_hdcp2_compute_compare_v(buffer, len,
					hdcp_rx.v_prime, hdcp_tx.v_prime) == RET_COMPARE_PASS) {
		ret = true;
		DPTXHDCPMSG("V' is PASS!!\n");
	} else {
		DPTXHDCPMSG("V' is FAIL!!\n");
	}

	kfree(buffer);
	return ret;
}

bool HDCP_TX_HDCP2_recv_rep_auth_stream_ready(struct mtk_hdcp_info *hdcp_info)
{
	bool ret = false;
	u8 *buffer = NULL;
	u32 len = 0;

	len = HDCP2_STREAMID_TYPE_SIZE + HDCP2_SEQ_NUM_M_SIZE;
	buffer = kmalloc(len, GFP_KERNEL);
	if (!buffer) {
		pr_err("Out of Memory\n");
		return ret;
	}

	memcpy(buffer, hdcp_tx.stream_ID_type, HDCP2_STREAMID_TYPE_SIZE);
	memcpy(buffer + HDCP2_STREAMID_TYPE_SIZE, hdcp_tx.seq_num_M,
	       HDCP2_SEQ_NUM_M_SIZE);

	if (tee_hdcp2_compute_compare_m(buffer, len, hdcp_rx.m_prime)
		== RET_COMPARE_PASS) {
		ret = true;
		DPTXHDCPMSG("M' is PASS!!\n");
	} else {
		DPTXHDCPMSG("M' is FAIL!!\n");
	}

	kfree(buffer);
	return ret;
}

bool HDCP_TX_HDCP2_check_seq_num_v(struct mtk_hdcp_info *hdcp_info)
{
	if ((hdcp_rx.seq_num_v[0] == 0x00 &&
	     hdcp_rx.seq_num_v[1] == 0x00 &&
			hdcp_rx.seq_num_v[2] == 0x00) &&
		hdcp_handler.seq_num_V_cnt > 0xFFFFFF) {
		DPTXHDCPMSG("SeqNumV Rollover!\n");
		return false;
	}

	if ((hdcp_rx.seq_num_v[0]
		!= (u8)((hdcp_handler.seq_num_V_cnt & 0xFF0000) >> 16)) ||
			(hdcp_rx.seq_num_v[1]
		!= (u8)((hdcp_handler.seq_num_V_cnt & 0x00FF00) >> 8)) ||
			(hdcp_rx.seq_num_v[2]
		!= (u8)((hdcp_handler.seq_num_V_cnt & 0x0000FF)))) {
		DPTXHDCPMSG("Invalid Seq_num_V!\n");
		return false;
	}

	hdcp_handler.seq_num_V_cnt++;
	return true;
}

void HDCP_TX_HDCP2_ERR_handle(int err_msg, int line)
{
	pr_err("MainState:%d; SubState:%d;\n", hdcp_handler.main_state,
	       hdcp_handler.sub_state);

	switch (err_msg) {
	case HDCP_ERR_UNKNOWN_STATE:
		pr_err("Unknown State, line:%d\n", line);
		HDCP_TX_HDCP2_set_state(HDCP2_MS_H1P1, HDCP2_MSG_AUTH_FAIL);
		break;

	case HDCP_ERR_SEND_MSG_FAIL:
		pr_err("Send Msg Fail, line:%d\n", line);
		HDCP_TX_HDCP2_set_state(HDCP2_MS_A0F0, HDCP2_MSG_ZERO);
		break;
	case HDCP_ERR_RESPONSE_TIMEROUT:
		pr_err("Response Timeout, line:%d!\n", line);
		HDCP_TX_HDCP2_set_state(HDCP2_MS_A0F0, HDCP2_MSG_ZERO);
		break;

	case HDCP_ERR_PROCESS_FAIL:
		pr_err("Process Fail, line:%d!\n", line);
		HDCP_TX_HDCP2_set_state(HDCP2_MS_A0F0, HDCP2_MSG_ZERO);
		break;

	default:
		pr_err("NO ERROR!");
		break;
	}
}

bool HDCP_TX_HDCP2_read_msg(struct mtk_hdcp_info *hdcp_info, u8 cmd_ID)
{
	bool ret = false;
	u8 size = 0;

	switch (cmd_ID) {
	case HDCP2_MSG_AKE_SEND_CERT:
		drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_CERT_RX_OFFSET, hdcp_rx.cert,
				 HDCP2_CERTRX_SIZE);
		drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_RRX_OFFSET, hdcp_rx.rrx,
				 HDCP2_RRX_SIZE);
		drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_RX_CAPS_OFFSET, hdcp_rx.rx_caps,
				 HDCP2_RXCAPS_SIZE);

		hdcp_info->hdcp2_info.read_certrx = false;
		hdcp_handler.recv_msg = true;
		ret = true;
		DPTXHDCPMSG("HDCP2_MSG_AKE_SEND_CERT\n");
		break;

	case HDCP2_MSG_AKE_SEND_H_PRIME:
		drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_HPRIME_OFFSET, hdcp_rx.h_prime,
				 HDCP2_HPRIME_SIZE);

		hdcp_info->hdcp2_info.read_H_prime = false;
		hdcp_handler.recv_msg = true;
		ret = true;

		DPTXHDCPMSG("HDCP2_MSG_AKE_SEND_H_PRIME\n");
		break;

	case HDCP2_MSG_AKE_SEND_PAIRING_INFO:
		drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_EKH_KM_RD_OFFSET, hdcp_rx.ekh_km,
				 HDCP2_EKHKM_SIZE);
		hdcp_info->hdcp2_info.read_pairing = false;
		hdcp_handler.recv_msg = true;
		ret = true;
		DPTXHDCPMSG("HDCP2_MSG_AKE_SEND_PAIRING_INFO\n");
		break;

	case HDCP2_MSG_LC_SEND_L_PRIME:
		drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_LPRIME_OFFSET, hdcp_rx.l_prime,
				 HDCP2_LPRIME_SIZE);

		hdcp_info->hdcp2_info.read_L_prime = false;
		hdcp_handler.recv_msg = true;
		ret = true;
		DPTXHDCPMSG("HDCP2_MSG_LC_SEND_L_PRIME\n");
		break;

	case HDCP2_MSG_REPAUTH_SEND_RECVID_LIST:
		drm_dp_dpcd_read(hdcp_info->aux,
				 DP_HDCP_2_2_REG_RXINFO_OFFSET,
			hdcp_rx.rx_info,
			HDCP2_RXINFO_SIZE);
		hdcp_info->hdcp2_info.device_count =
			((hdcp_rx.rx_info[1] & 0xf0) >> 4)
				| ((hdcp_rx.rx_info[0] & BIT(0)) << 4);

		drm_dp_dpcd_read(hdcp_info->aux,
				 DP_HDCP_2_2_REG_SEQ_NUM_V_OFFSET,
			hdcp_rx.seq_num_v,
			HDCP2_SEQ_NUM_V_SIZE);
		drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_VPRIME_OFFSET,
				 hdcp_rx.v_prime,
			HDCP2_VPRIME_SIZE);
		drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_RECV_ID_LIST_OFFSET,
				 hdcp_rx.recv_ID_list,
			hdcp_info->hdcp2_info.device_count
				* HDCP2_RECVID_SIZE);

		hdcp_info->hdcp2_info.read_V_prime = false;
		hdcp_handler.recv_msg = true;
		ret = true;
		DPTXHDCPMSG("HDCP2_MSG_REPAUTH_SEND_RECVID_LIST\n");
		break;

	case HDCP2_MSG_REPAUTH_STREAM_READY:
		size = drm_dp_dpcd_read(hdcp_info->aux,
					DP_HDCP_2_2_REG_MPRIME_OFFSET,
			hdcp_rx.m_prime,
			HDCP2_REP_MPRIME_SIZE);

		if (size == HDCP2_REP_MPRIME_SIZE)
			hdcp_handler.recv_msg = true;
		ret = true;
		DPTXHDCPMSG("HDCP2_MSG_REPAUTH_STREAM_READY\n");
		break;

	default:
		DPTXHDCPMSG("Invalid DPTX_HDCP2_OffSETADDR_ReadMessage !\n");
		break;
	}

	return ret;
}

bool HDCP_TX_HDCP2_write_msg(struct mtk_hdcp_info *hdcp_info, u8 cmd_ID)
{
	bool ret = false;

	switch (cmd_ID) {
	case HDCP2_MSG_AKE_INIT:
		tee_hdcp2_soft_rst();
		drm_dp_dpcd_write(hdcp_info->aux, DP_HDCP_2_2_REG_RTX_OFFSET, hdcp_tx.rtx,
				  HDCP2_RTX_SIZE);
		drm_dp_dpcd_write(hdcp_info->aux, DP_HDCP_2_2_REG_TXCAPS_OFFSET, hdcp_tx.tx_caps,
				  HDCP2_TXCAPS_SIZE);

		ret = true;
		DPTXHDCPMSG("HDCP2_MSG_AKE_Init !\n");
		break;

	case HDCP2_MSG_AKE_NO_STORED_KM:
		drm_dp_dpcd_write(hdcp_info->aux, DP_HDCP_2_2_REG_EKPUB_KM_OFFSET,
				  hdcp_tx.ekpub_km, HDCP2_EKPUBKM_SIZE);

		ret = true;

		DPTXHDCPMSG("HDCP2_MSG_AKE_NO_STORED_KM !\n");
		break;

	case HDCP2_MSG_AKE_STORED_KM:
		drm_dp_dpcd_write(hdcp_info->aux, DP_HDCP_2_2_REG_EKH_KM_WR_OFFSET,
				  stored_pairing_info.ekh_KM, HDCP2_EKHKM_SIZE);
		drm_dp_dpcd_write(hdcp_info->aux, DP_HDCP_2_2_REG_M_OFFSET,
				  stored_pairing_info.M, HDCP2_M_SIZE);

		ret = true;

		DPTXHDCPMSG("DPTX_HDCP2_MSG_AKE_STORED_KM !\n");
		break;

	case HDCP2_MSG_LC_INIT:
		drm_dp_dpcd_write(hdcp_info->aux,
				  DP_HDCP_2_2_REG_RN_OFFSET,
			hdcp_tx.rn,
			HDCP2_RN_SIZE);

		hdcp_info->hdcp2_info.read_L_prime = true;
		ret = true;

		DPTXHDCPMSG("HDCP2_MSG_LC_INIT !\n");
		break;

	case HDCP2_MSG_SKE_SEND_EKS:
		drm_dp_dpcd_write(hdcp_info->aux,
				  DP_HDCP_2_2_REG_EDKEY_KS_OFFSET,
			hdcp_tx.eks,
			HDCP2_EDKEYKS_SIZE);
		drm_dp_dpcd_write(hdcp_info->aux,
				  DP_HDCP_2_2_REG_RIV_OFFSET,
			hdcp_tx.riv,
			HDCP2_RIV_SIZE);

		hdcp_info->hdcp2_info.ks_exchange_done = true;

		ret = true;
		DPTXHDCPMSG("HDCP2_MSG_SKE_SEND_EKS !\n");
		break;

	case HDCP2_MSG_STREAM_TYPE:
		drm_dp_dpcd_write(hdcp_info->aux,
				  DP_HDCP_2_2_REG_STREAM_TYPE_OFFSET,
			hdcp_info->hdcp_content_type,
			HDCP2_STREAM_TYPE_SIZE);

		ret = true;
		DPTXHDCPMSG("HDCP2_MSG_DP_STREAM_TYPE !\n");
		break;

	case HDCP2_MSG_REPAUTH_SEND_ACK:
		drm_dp_dpcd_write(hdcp_info->aux,
				  DP_HDCP_2_2_REG_V_OFFSET,
			hdcp_tx.v_prime,
			HDCP2_VPRIME_SIZE);

		ret = true;
		DPTXHDCPMSG("HDCP2_MSG_SEND_ACK !\n");
		break;

	case HDCP2_MSG_REPAUTH_STREAM_MANAGE:
		drm_dp_dpcd_write(hdcp_info->aux,
				  DP_HDCP_2_2_REG_SEQ_NUM_M_OFFSET,
			hdcp_tx.seq_num_M,
			HDCP2_SEQ_NUM_M_SIZE);
		drm_dp_dpcd_write(hdcp_info->aux,
				  DP_HDCP_2_2_REG_K_OFFSET,
			hdcp_tx.k,
			HDCP2_K_SIZE);
		drm_dp_dpcd_write(hdcp_info->aux,
				  DP_HDCP_2_2_REG_STREAM_ID_TYPE_OFFSET,
			hdcp_tx.stream_ID_type,
			HDCP2_STREAMID_TYPE_SIZE);

		mhal_DP_TX_HDCP2_fill_stream_type(hdcp_info,
						  hdcp_info->hdcp2_info.stream_ID_type);

		ret = true;
		DPTXHDCPMSG("HDCP2_MSG_STREAM_MANAGE !\n");
		break;

	default:
		DPTXHDCPMSG("Invalid HDCP2_OffSETADDR_WriteMessage !\n");
		break;
	}

	return ret;
}

int HDCP_TX_HDCP2_FSM(struct mtk_hdcp_info *hdcp_info)
{
	static u32 timeout_value;
	int err_code = HDCP_ERR_NONE;
	static u8 pre_main;
	static u8 pre_sub;
	bool stored = false;

	if (pre_main != hdcp_handler.main_state ||
	    hdcp_handler.sub_state != pre_sub) {
		DPTXHDCPMSG("Port(M : S)= (%d, %d)", hdcp_handler.main_state,
			    hdcp_handler.sub_state);
		pre_main = hdcp_handler.main_state;
		pre_sub = hdcp_handler.sub_state;
	}

	switch (hdcp_handler.main_state) {
	case HDCP2_MS_H1P1:
		switch (hdcp_handler.sub_state) {
		case HDCP2_MSG_ZERO:
			break;
		case HDCP2_MSG_AUTH_FAIL:
			pr_err("HDCP2.x Authentication Fail\n");
			HDCP_TX_HDCP2_enable_auth(hdcp_info, false);
			hdcp_info->auth_status = AUTH_FAIL;
			break;
		default:
			err_code = HDCP_ERR_UNKNOWN_STATE;
			HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
			break;
		}
		break;
	case HDCP2_MS_A0F0:
		switch (hdcp_handler.sub_state) {
		case HDCP2_MSG_ZERO:
			if (hdcp_info->hdcp2_info.enable) {
				HDCP_TX_HDCP2_init(hdcp_info);
				HDCP_TX_HDCP2_set_state(HDCP2_MS_A1F1,
							HDCP2_MSG_ZERO);
				DPTXHDCPMSG("Sink Support Hdcp2x!\n");
			} else {
				HDCP_TX_HDCP2_set_state(HDCP2_MS_H1P1,
							HDCP2_MSG_AUTH_FAIL);
				DPTXHDCPMSG("Sink Doesn't Support Hdcp2x!\n");
			}
			break;

		default:
			err_code = HDCP_ERR_UNKNOWN_STATE;
			HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
			break;
		}
		break;

	case HDCP2_MS_A1F1:
		switch (hdcp_handler.sub_state) {
		case HDCP2_MSG_ZERO:
			if (hdcp_info->hdcp2_info.retry_count
				< HDCP2_TX_RETRY_CNT) {
				hdcp_info->hdcp2_info.retry_count++;
				HDCP_TX_HDCP2_set_state(HDCP2_MS_A1F1,
							HDCP2_MSG_AKE_INIT);
			} else {
				HDCP_TX_HDCP2_set_state(HDCP2_MS_H1P1,
							HDCP2_MSG_AUTH_FAIL);
				pr_err("Try Max Count\n");
			}
			break;

		case HDCP2_MSG_AKE_INIT:
			if (!HDCP_TX_HDCP2_write_msg(hdcp_info, HDCP2_MSG_AKE_INIT)) {
				err_code = HDCP_ERR_SEND_MSG_FAIL;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}
			mdrv_DP_TX_HDCP2_rest_variable(hdcp_info);
			hdcp_info->hdcp2_info.read_certrx = true;

			hdcp_handler.send_AKE_init = true;
			HDCP_TX_HDCP2_set_state(HDCP2_MS_A1F1,
						HDCP2_MSG_AKE_SEND_CERT);
			pre_time = get_system_time();
			break;

		case HDCP2_MSG_AKE_SEND_CERT:
			if (get_time_diff(pre_time) < HDCP2_AKESENDCERT_WDT) {
				msleep(20);
				break;
			}
			if (hdcp_info->hdcp2_info.read_certrx)
				HDCP_TX_HDCP2_read_msg(hdcp_info, HDCP2_MSG_AKE_SEND_CERT);

			if (!hdcp_handler.recv_msg)
				break;

			if (tee_ake_certificate(hdcp_rx.cert,
						&stored,
				stored_pairing_info.M,
				stored_pairing_info.ekh_KM)
				!= RET_COMPARE_PASS) {
				err_code = HDCP_ERR_PROCESS_FAIL;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}

			hdcp_handler.stored_km = stored;
			hdcp_handler.recv_msg = false;
			HDCP_TX_HDCP2_set_state(HDCP2_MS_A1F1,
						hdcp_handler.stored_km ?
					HDCP2_MSG_AKE_STORED_KM :
					HDCP2_MSG_AKE_NO_STORED_KM);
			break;

		case HDCP2_MSG_AKE_NO_STORED_KM:
			DPTXHDCPMSG("4. Get Km, derive Ekpub(km)\n");

			tee_enc_rsaes_oaep(hdcp_tx.ekpub_km);
			/* Prepare ekpub_km to send */
			if (!HDCP_TX_HDCP2_write_msg(hdcp_info,
						     HDCP2_MSG_AKE_NO_STORED_KM)) {
				err_code = HDCP_ERR_SEND_MSG_FAIL;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}

			HDCP_TX_HDCP2_set_state(HDCP2_MS_A1F1,
						HDCP2_MSG_AKE_SEND_H_PRIME);
			timeout_value = HDCP2_AKESENDHPRIME_NO_STORED_WDT;
			hdcp_handler.recv_msg = false;
			pre_time = get_system_time();
			break;
		case HDCP2_MSG_AKE_STORED_KM:
			/* Prepare ekh_km & M to send */
			if (!HDCP_TX_HDCP2_write_msg(hdcp_info, HDCP2_MSG_AKE_STORED_KM)) {
				err_code = HDCP_ERR_SEND_MSG_FAIL;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}

			err_code = HDCP_ERR_NONE;
			HDCP_TX_HDCP2_set_state(HDCP2_MS_A1F1,
						HDCP2_MSG_AKE_SEND_H_PRIME);
			timeout_value = HDCP2_AKESENDHPRIME_STORED_WDT;
			hdcp_handler.recv_msg = false;
			pre_time = get_system_time();
			break;

		case HDCP2_MSG_AKE_SEND_H_PRIME:
			if (hdcp_info->hdcp2_info.read_H_prime) {
				HDCP_TX_HDCP2_read_msg(hdcp_info,
						       HDCP2_MSG_AKE_SEND_H_PRIME);
				}
			if (get_time_diff(pre_time) > timeout_value) {
				err_code = HDCP_ERR_RESPONSE_TIMEROUT;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}

			if (!hdcp_handler.recv_msg)
				break;

			if (tee_ake_H_prime(hdcp_tx.rtx,
					    hdcp_rx.rrx,
				hdcp_rx.rx_caps,
				hdcp_tx.tx_caps,
				hdcp_rx.h_prime,
				HDCP2_HPRIME_SIZE) != RET_COMPARE_PASS) {
				if (hdcp_handler.stored_km)
					tee_clear_paring();
				err_code = HDCP_ERR_PROCESS_FAIL;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}

			if (hdcp_handler.stored_km)
				HDCP_TX_HDCP2_set_state(HDCP2_MS_A2F2,
							HDCP2_MSG_LC_INIT);
			else
				HDCP_TX_HDCP2_set_state(HDCP2_MS_A1F1,
							HDCP2_MSG_AKE_SEND_PAIRING_INFO);

			pre_time = get_system_time();
			hdcp_handler.recv_msg = false;
			break;

		case HDCP2_MSG_AKE_SEND_PAIRING_INFO:
			if (hdcp_info->hdcp2_info.read_pairing)
				HDCP_TX_HDCP2_read_msg(hdcp_info,
						       HDCP2_MSG_AKE_SEND_PAIRING_INFO);

			/* Ekh_Km must be available less than 200ms, Give mode time for some Rx */
			if (get_time_diff(pre_time) >	HDCP2_AKESENDPAIRINGINFO_WDT * 2) {
				err_code = HDCP_ERR_RESPONSE_TIMEROUT;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}

			if (!hdcp_handler.recv_msg)
				break;

			/* Store m, km, Ekh(km) */
			tee_ake_paring(hdcp_rx.ekh_km);

			hdcp_handler.send_pair = true;
			hdcp_handler.recv_msg = false;
			HDCP_TX_HDCP2_set_state(HDCP2_MS_A2F2, HDCP2_MSG_LC_INIT);
			pre_time = get_system_time();
			break;

		default:
			err_code = HDCP_ERR_UNKNOWN_STATE;
			HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
			break;
		}
		break;

	case HDCP2_MS_A2F2:
		switch (hdcp_handler.sub_state) {
		case HDCP2_MSG_LC_INIT:
			/* prepare Rn to send */
			if (!HDCP_TX_HDCP2_write_msg(hdcp_info, HDCP2_MSG_LC_INIT)) {
				err_code = HDCP_ERR_SEND_MSG_FAIL;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}
			hdcp_handler.send_LC_init = true;

			HDCP_TX_HDCP2_set_state(HDCP2_MS_A2F2,
						HDCP2_MSG_LC_SEND_L_PRIME);
			pre_time = get_system_time();
			break;

		case HDCP2_MSG_LC_SEND_L_PRIME:
			if (get_time_diff(pre_time) < HDCP2_LCSENDLPRIME_WDT)
				break;

			if (hdcp_info->hdcp2_info.read_L_prime)
				HDCP_TX_HDCP2_read_msg(hdcp_info,
						       HDCP2_MSG_LC_SEND_L_PRIME);

			if (!hdcp_handler.recv_msg)
				break;

			if (tee_lc_L_prime(hdcp_tx.rn,
					   hdcp_rx.l_prime,
				HDCP2_LPRIME_SIZE) != RET_COMPARE_PASS) {
				err_code = HDCP_ERR_PROCESS_FAIL;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}

			DPTXHDCPMSG("L' is PASS!!\n");
			hdcp_handler.recv_msg = false;
			HDCP_TX_HDCP2_set_state(HDCP2_MS_A3F3, HDCP2_MSG_ZERO);
			pre_time = get_system_time();
			break;

		default:
			err_code = HDCP_ERR_UNKNOWN_STATE;
			HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
			break;
		}
		break;

	case HDCP2_MS_A3F3:
		switch (hdcp_handler.sub_state) {
		case HDCP2_MSG_ZERO:
			tee_ske_enc_ks(hdcp_tx.riv, hdcp_tx.eks);

			if (!HDCP_TX_HDCP2_write_msg(hdcp_info, HDCP2_MSG_SKE_SEND_EKS)) {
				err_code = HDCP_ERR_SEND_MSG_FAIL;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}

			if (!hdcp_info->hdcp2_info.repeater)
				HDCP_TX_HDCP2_write_msg(hdcp_info, HDCP2_MSG_STREAM_TYPE);

			HDCP_TX_HDCP2_set_state(HDCP2_MS_A3F3,
						HDCP2_MSG_SKE_SEND_EKS);
			pre_time = get_system_time();
			break;

		case HDCP2_MSG_SKE_SEND_EKS:
			if (get_time_diff(pre_time) >= HDCP2_ENC_EN_TIMER) {
				HDCP_TX_HDCP2_set_state(HDCP2_MS_A4F4,
							HDCP2_MSG_ZERO);
			}
			break;

		default:
			err_code = HDCP_ERR_UNKNOWN_STATE;
			HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
			break;
		}
		break;

	case HDCP2_MS_A4F4:
		switch (hdcp_handler.sub_state) {
		case HDCP2_MSG_ZERO:
			if (!hdcp_info->hdcp2_info.repeater) {
				HDCP_TX_HDCP2_set_state(HDCP2_MS_A5F5,
							HDCP2_MSG_AUTH_DONE);
			} else {
				HDCP_TX_HDCP2_set_state(HDCP2_MS_A6F6,
							HDCP2_MSG_REPAUTH_SEND_RECVID_LIST);
				hdcp_handler.recv_msg = false;
				pre_time = get_system_time();
			}

			break;
		default:
			err_code = HDCP_ERR_UNKNOWN_STATE;
			HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
			break;
		}
		break;

	case HDCP2_MS_A5F5:
		switch (hdcp_handler.sub_state) {
		case HDCP2_MSG_ZERO:
			break;
		case HDCP2_MSG_AUTH_DONE:
			DPTXHDCPMSG("HDCP2.x Authentication done.\n");
			hdcp_info->auth_status = AUTH_PASS;
			hdcp_info->hdcp2_info.retry_count = 0;
			HDCP_TX_HDCP2_set_state(HDCP2_MS_A5F5, HDCP2_MSG_ZERO);
			HDCP_TX_HDCP2_enable_auth(hdcp_info, true);
			mtk_dp_update_protection_status(hdcp_info, true);
			break;
		default:
			err_code = HDCP_ERR_UNKNOWN_STATE;
			HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
			break;
		}
		break;
	case HDCP2_MS_A6F6:
		switch (hdcp_handler.sub_state) {
		case HDCP2_MSG_REPAUTH_SEND_RECVID_LIST:
			if (hdcp_info->hdcp2_info.read_V_prime)
				HDCP_TX_HDCP2_read_msg(hdcp_info,
						       HDCP2_MSG_REPAUTH_SEND_RECVID_LIST);

			if (get_time_diff(pre_time)
				> HDCP2_REPAUTHSENDRECVID_WDT) {
				err_code = HDCP_ERR_RESPONSE_TIMEROUT;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}

			if (!hdcp_handler.recv_msg)
				break;

			pre_time = get_system_time();
			hdcp_handler.recv_msg = false;
			HDCP_TX_HDCP2_set_state(HDCP2_MS_A7F7,
						HDCP2_MSG_REPAUTH_VERIFY_RECVID_LIST);

			break;

		default:
			err_code = HDCP_ERR_UNKNOWN_STATE;
			HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
			break;
		}
		break;

	case HDCP2_MS_A7F7:
		switch (hdcp_handler.sub_state) {
		case HDCP2_MSG_REPAUTH_VERIFY_RECVID_LIST:
			if ((hdcp_rx.rx_info[1] & (BIT(2) | BIT(3))) != 0) {
				pr_err("DEVS_EXCEEDED or CASCADE_EXCEDDED!\n");
				err_code = HDCP_ERR_PROCESS_FAIL;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}

			/* check seqNumV here */
			if (!HDCP_TX_HDCP2_check_seq_num_v(hdcp_info)) {
				err_code = HDCP_ERR_PROCESS_FAIL;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}

			if (!HDCP_TX_HDCP2_recv_rep_auth_send_recv_ID_list(hdcp_info)) {
				err_code = HDCP_ERR_PROCESS_FAIL;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}

			HDCP_TX_HDCP2_set_state(HDCP2_MS_A8F8,
						HDCP2_MSG_REPAUTH_SEND_ACK);

			break;

		default:
			err_code = HDCP_ERR_UNKNOWN_STATE;
			HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
			break;
		}
		break;

	case HDCP2_MS_A8F8:
		switch (hdcp_handler.sub_state) {
		case HDCP2_MSG_REPAUTH_SEND_ACK:
			if (!HDCP_TX_HDCP2_write_msg(hdcp_info,
						     HDCP2_MSG_REPAUTH_SEND_ACK)) {
				err_code = HDCP_ERR_SEND_MSG_FAIL;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}

			if (get_time_diff(pre_time) > HDCP2_REP_SEND_ACK) {
				err_code = HDCP_ERR_RESPONSE_TIMEROUT;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}

			HDCP_TX_HDCP2_set_state(HDCP2_MS_A9F9,
						HDCP2_MSG_REPAUTH_STREAM_MANAGE);
			hdcp_handler.retry_cnt = 0;
			break;
		default:
			err_code = HDCP_ERR_UNKNOWN_STATE;
			HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
			break;
		}
		break;

	case HDCP2_MS_A9F9:
		switch (hdcp_handler.sub_state) {
		case HDCP2_MSG_REPAUTH_STREAM_MANAGE:
			if (!HDCP_TX_HDCP2_process_rep_auth_stream_manage(hdcp_info)) {
				err_code = HDCP_ERR_PROCESS_FAIL;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}

			if (!HDCP_TX_HDCP2_write_msg(hdcp_info,
						     HDCP2_MSG_REPAUTH_STREAM_MANAGE)) {
				err_code = HDCP_ERR_SEND_MSG_FAIL;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}

			pre_time = get_system_time();
			hdcp_handler.recv_msg = false;
			HDCP_TX_HDCP2_set_state(HDCP2_MS_A9F9,
						HDCP2_MSG_REPAUTH_STREAM_READY);
			break;
		case HDCP2_MSG_REPAUTH_STREAM_READY:
			if (get_time_diff(pre_time)
				> HDCP2_REPAUTHSTREAMRDY_WDT / 2)
				HDCP_TX_HDCP2_read_msg(hdcp_info,
						       HDCP2_MSG_REPAUTH_STREAM_READY);
			else
				break;

			if (get_time_diff(pre_time)
					> HDCP2_REPAUTHSTREAMRDY_WDT) {
				err_code = HDCP_ERR_RESPONSE_TIMEROUT;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			} else if (!hdcp_handler.recv_msg) {
				if (hdcp_handler.retry_cnt
					>= HDCP2_STREAM_MANAGE_RETRY_CNT) {
					err_code = HDCP_ERR_RESPONSE_TIMEROUT;
					HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
					break;
				}

				hdcp_handler.retry_cnt++;

				HDCP_TX_HDCP2_set_state(HDCP2_MS_A9F9,
							HDCP2_MSG_REPAUTH_STREAM_READY);
				break;
			}

			if (!HDCP_TX_HDCP2_recv_rep_auth_stream_ready(hdcp_info)) {
				err_code = HDCP_ERR_PROCESS_FAIL;
				HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
				break;
			}

			HDCP_TX_HDCP2_set_state(HDCP2_MS_A5F5,
						HDCP2_MSG_AUTH_DONE);
			break;

		default:
			err_code = HDCP_ERR_UNKNOWN_STATE;
			HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
			break;
		}
		break;
	default:
		err_code = HDCP_ERR_UNKNOWN_STATE;
		HDCP_TX_HDCP2_ERR_handle(err_code, __LINE__);
		break;
	}

	return err_code;
}

void mdrv_DP_TX_HDCP2_set_start_auth(struct mtk_hdcp_info *hdcp_info, bool enable)
{
	hdcp_info->hdcp2_info.enable = enable;

	if (enable) {
		hdcp_info->auth_status = AUTH_INIT;
		HDCP_TX_HDCP2_set_state(HDCP2_MS_A0F0, HDCP2_MSG_ZERO);
	} else {
		hdcp_info->auth_status = AUTH_ZERO;
		HDCP_TX_HDCP2_set_state(HDCP2_MS_H1P1, HDCP2_MSG_ZERO);
		HDCP_TX_HDCP2_enable_auth(hdcp_info, false);
	}

	hdcp_info->hdcp2_info.retry_count = 0;
}

bool mdrv_DP_TX_HDCP2_support(struct mtk_hdcp_info *hdcp_info)
{
	u8 temp_buffer[3];

	drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_RX_CAPS_OFFSET, temp_buffer, 0x3);

	if ((temp_buffer[2] & BIT(1)) && temp_buffer[0] == 0x02) {
		hdcp_info->hdcp2_info.enable = true;
		hdcp_info->hdcp2_info.repeater = temp_buffer[2] & BIT(0);
	} else {
		hdcp_info->hdcp2_info.enable = false;
	}

	DPTXHDCPMSG("HDCP.2x CAPABLE: %d, Reapeater: %d\n",
		    hdcp_info->hdcp2_info.enable,
		hdcp_info->hdcp2_info.repeater);

	if (!hdcp_info->hdcp2_info.enable)
		return false;

	if (tee_add_device(HDCP_VERSION_2X) != RET_SUCCESS) {
		pr_err("HDCP TA has some error\n");
		hdcp_info->hdcp2_info.enable = false;
	}

	return hdcp_info->hdcp2_info.enable;
}

bool mdrv_DP_TX_HDCP2_irq(struct mtk_hdcp_info *hdcp_info)
{
	u8 rx_status = 0;
	u8 clear_cp_irq = BIT(2);

	drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_RXSTATUS_OFFSET, &rx_status,
			 HDCP2_RXSTATUS_SIZE);

	if (rx_status & BIT(0)) {
		DPTXHDCPMSG("READY_BIT0 Ready!\n");
		hdcp_info->hdcp2_info.read_V_prime = true;
	}

	if (rx_status & BIT(1)) {
		DPTXHDCPMSG("H'_AVAILABLE Ready!\n");
		hdcp_info->hdcp2_info.read_H_prime = true;
	}

	if (rx_status & BIT(2)) {
		DPTXHDCPMSG("PAIRING_AVAILABLE Ready!\n");
		hdcp_info->hdcp2_info.read_pairing = true;
	}

	if (rx_status & BIT(4) || rx_status & BIT(3)) {
		DPTXHDCPMSG("Re-Auth HDCP2X!\n");
		mdrv_DP_TX_HDCP2_set_start_auth(hdcp_info, true);
		mtk_dp_re_authentication(hdcp_info);
	}

	drm_dp_dpcd_write(hdcp_info->aux, DP_DEVICE_SERVICE_IRQ_VECTOR, &clear_cp_irq, 0x1);

	return true;
}

