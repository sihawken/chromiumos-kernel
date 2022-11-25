// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include "mtk_dp_hdcp2.h"
#include "mtk_dp_reg.h"
#include "ca/tlcDpHdcp.h"
#include "mtk_dp_hdcp.h"
#include <linux/regmap.h>

#define DPTXHDCPFUNC(fmt, arg...)		\
	pr_info("[DPTXHDCP][%s line:%d]"pr_fmt(fmt), __func__, __LINE__, ##arg)

#define DPTXHDCPMSG(fmt, arg...)                                  \
		pr_info("[DPTXHDCP]"pr_fmt(fmt), ##arg)

struct hdcp2_info_tx {
	u8 rtx[HDCP2_RTX_SIZE];
	u8 txCaps[HDCP2_TXCAPS_SIZE];
	u8 Ekpub_km[HDCP2_EKPUBKM_SIZE];
	u8 Eks[HDCP2_EDKEYKS_SIZE];
	u8 VPrime[HDCP2_VPRIME_SIZE];
	u8 rn[HDCP2_RN_SIZE];
	u8 riv[HDCP2_RIV_SIZE];
	u8 seq_num_M[HDCP2_SEQ_NUM_M_SIZE];
	u8 k[HDCP2_K_SIZE];
	u8 u8StreamIDType[HDCP2_STREAMID_TYPE_SIZE];
};

struct hdcp2_info_rx {
	u8 cert[HDCP2_CERTRX_SIZE];
	u8 rrx[HDCP2_RRX_SIZE];
	u8 rxCaps[HDCP2_RXCAPS_SIZE];
	u8 rxInfo[HDCP2_RXINFO_SIZE];
	u8 Ekh_km[HDCP2_EKHKM_SIZE];
	u8 VPrime[HDCP2_VPRIME_SIZE];
	u8 MPrime[HDCP2_REP_MPRIME_SIZE];
	u8 HPrime[HDCP2_HPRIME_SIZE];
	u8 LPrime[HDCP2_LPRIME_SIZE];
	u8 RecvIDList[HDCP2_MAX_DEVICE_COUNT * HDCP2_RECVID_SIZE];
	u8 u8SeqNumV[HDCP2_SEQ_NUM_V_SIZE];
};

struct hdcp2_info_tx rhdcp_tx;
struct hdcp2_info_rx rhdcp_rx;

u8 g_u8LC128_real[16] = {
	// need add LC128(16Bytes)
};

u8 t_kpubdcp_real[385] = {
	//add DCP LLC Public Key (HDCP22 SPEC p73)
};

u8 t_rtx[HDCP2_RTX_SIZE] = {
	0x18, 0xfa, 0xe4, 0x20, 0x6a, 0xfb, 0x51, 0x49
};

u8 t_txCaps[HDCP2_TXCAPS_SIZE] = {
	0x02, 0x00, 0x00
};

u8 t_rn[HDCP2_RN_SIZE] = {
	0x32, 0x75, 0x3e, 0xa8, 0x78, 0xa6, 0x38, 0x1c
};

u8 t_riv[HDCP2_RIV_SIZE] = {
	0x40, 0x2b, 0x6b, 0x43, 0xc5, 0xe8, 0x86, 0xd8
};

struct HDCP2_HANDLER {
	u8 u8MainState;
	u8 u8SubState;
	u8 u8DownStreamDevCnt;
	u8 u8HDCPRxVer;
	bool bSendAKEInit:1;
	bool bGetRecvIDList:1;
	bool bStoredKm:1;
	bool bSendLCInit:1;
	bool bSendACK:1;
	bool bSinkIsRepeater:1;
	bool bRecvMsg:1;
	bool bSendPair:1;
	u32 u32SeqNumVCnt;
	u32 u8RetryCnt;
};

struct HDCP2_HANDLER g_stHdcpHandler;
struct HDCP2_PAIRING_INFO g_stStoredPairingInfo;
static u32 g_u32PreTime;

static void mtk_dp_hdcp2x_update_bits(struct mtk_hdcp_info *hdcp_info, u32 offset, u32 val,
			       u32 mask)
{
	int ret;

	ret = regmap_update_bits(hdcp_info->regs, offset, mask, val);
	if (ret)
		pr_err("Failed to update register 0x%x with value 0x%x, mask 0x%x: %d\n",
			offset, val, mask, ret);
}

static u32 getSystemTime(void)
{
	u32 tms = (u32)((sched_clock() / 1000000) % 1000000);
	return tms;
}

static u32 getTimeDiff(u32 dwPreTime)
{
	u32 dwPostTime = getSystemTime();

	if (dwPreTime > dwPostTime)
		return ((1000000 - dwPreTime) + dwPostTime);
	else
		return (dwPostTime - dwPreTime);
}

void HDCPTx_cmmDumpHex(const char *pName, const unsigned char *data, int len)
{
	int pos = 0;

	if (data == NULL || len <= 0)
		return;

	pr_info("----Start Dump:%s %d---\n", pName, len);

	while (pos < len) {
		pr_info("[%d]|0x%x\n", pos, data[pos]);
		pos++;
	}

	pr_info("--------END---------\n");
}


void HDCPTx_Hdcp2SetState(u8 u8MainState, u8 u8SubState)
{
	g_stHdcpHandler.u8MainState = u8MainState;
	g_stHdcpHandler.u8SubState = u8SubState;
}

void HDCPTx_Hdcp2xSetAuthPass(struct mtk_hdcp_info *hdcp_info, bool bEnable)
{
	if (bEnable) {
		mtk_dp_hdcp2x_update_bits(hdcp_info, MTK_DP_TRANS_P0_3400, BIT(11), BIT(11));
		mtk_dp_hdcp2x_update_bits(hdcp_info, MTK_DP_TRANS_P0_34A4, BIT(4), BIT(4));
	} else {
		mtk_dp_hdcp2x_update_bits(hdcp_info, MTK_DP_TRANS_P0_3400, 0, BIT(11));
		mtk_dp_hdcp2x_update_bits(hdcp_info, MTK_DP_TRANS_P0_34A4, 0, BIT(4));
	}
}

void HDCPTx_Hdcp2EnableAuth(struct mtk_hdcp_info *hdcp_info, bool bEnable)
{
	DPTXHDCPFUNC();
	HDCPTx_Hdcp2xSetAuthPass(hdcp_info, bEnable);
	if (bEnable) {
		uint32_t version = HDCP_V2_3;

		if (rhdcp_rx.rxInfo[1] & BIT(0))
			version = HDCP_V1;
		else if (rhdcp_rx.rxInfo[1] & BIT(1))
			version = HDCP_V2;

		tee_hdcp_enableEncrypt(bEnable, version);
	} else
		tee_hdcp_enableEncrypt(bEnable, HDCP_NONE);
}

int HDCPTx_Hdcp2Init(struct mtk_hdcp_info *hdcp_info)
{
	int enErrCode = HDCP_ERR_NONE;

	DPTXHDCPFUNC();

	memset(&rhdcp_tx, 0, sizeof(struct hdcp2_info_tx));
	memset(&rhdcp_rx, 0, sizeof(struct hdcp2_info_rx));
	memcpy(rhdcp_tx.rtx, t_rtx, HDCP2_RTX_SIZE);
	memcpy(rhdcp_tx.txCaps, t_txCaps, HDCP2_TXCAPS_SIZE);
	memcpy(rhdcp_tx.rn, t_rn, HDCP2_RN_SIZE);
	memcpy(rhdcp_tx.riv, t_riv, HDCP2_RIV_SIZE);

	memset(&g_stHdcpHandler, 0, sizeof(struct HDCP2_HANDLER));
	memset(&g_stStoredPairingInfo, 0, sizeof(struct HDCP2_PAIRING_INFO));

	g_u32PreTime = 0;
	HDCPTx_Hdcp2EnableAuth(hdcp_info, false);

	return enErrCode;
}

void mdrv_DPTx_HDCP2_RestVariable(struct mtk_hdcp_info *hdcp_info)
{
	hdcp_info->hdcp2_info.bReadcertrx = false;
	hdcp_info->hdcp2_info.bReadHprime = false;
	hdcp_info->hdcp2_info.bReadPairing = false;
	hdcp_info->hdcp2_info.bReadLprime = false;
	hdcp_info->hdcp2_info.bksExchangeDone = false;
	hdcp_info->hdcp2_info.bReadVprime = false;
}

void mhal_DPTx_HDCP2_FillStreamType(struct mtk_hdcp_info *hdcp_info, u8 ucType)
{
	mtk_dp_hdcp2x_update_bits(hdcp_info, MTK_DP_TRANS_P0_34D0, ucType, 0xff);
}

bool HDCPTx_Hdcp2xIncSeqNumM(void)
{
	u8 i = 0;
	u32 u32TempValue = 0;

	for (i = 0; i < HDCP2_SEQ_NUM_M_SIZE; i++)
		u32TempValue |= rhdcp_tx.seq_num_M[i] << (i*8);

	if (u32TempValue == 0xFFFFFF)
		return false;

	u32TempValue++;

	for (i = 0; i < HDCP2_SEQ_NUM_M_SIZE; i++)
		rhdcp_tx.seq_num_M[i]
			= (u32TempValue & ((u32)0xFF << (i*8))) >> (i*8);
	return true;
}

bool HDCPTx_Hdcp2ProcessRepAuthStreamManage(struct mtk_hdcp_info *hdcp_info)
{
	bool ret = false;

	rhdcp_tx.k[0] = 0x00;
	rhdcp_tx.k[1] = 0x01;

	rhdcp_tx.u8StreamIDType[0] = 0x00; //Payload ID
	rhdcp_tx.u8StreamIDType[1] = hdcp_info->hdcp2_info.uStreamIDType;

	ret = HDCPTx_Hdcp2xIncSeqNumM();

	return ret;
}


bool HDCPTx_Hdcp2RecvRepAuthSendRecvIDList(struct mtk_hdcp_info *hdcp_info)
{
	bool ret = false;
	uint8_t *buffer = NULL;
	uint32_t len = 0, len_RecvIDList = 0;

	len_RecvIDList
		= hdcp_info->hdcp2_info.uDeviceCount * HDCP2_RECVID_SIZE;
	len = len_RecvIDList + HDCP2_RXINFO_SIZE + HDCP2_SEQ_NUM_V_SIZE;
	buffer = kmalloc(len, GFP_KERNEL);
	if (!buffer) {
		pr_err("Out of Memory\n");
		return ret;
	}

	memcpy(buffer, rhdcp_rx.RecvIDList, len_RecvIDList);
	memcpy(buffer + len_RecvIDList, rhdcp_rx.rxInfo, HDCP2_RXINFO_SIZE);
	memcpy(buffer + len_RecvIDList + HDCP2_RXINFO_SIZE,
		rhdcp_rx.u8SeqNumV, HDCP2_SEQ_NUM_V_SIZE);

	if (tee_hdcp2_ComputeCompareV(buffer, len,
		rhdcp_rx.VPrime, rhdcp_tx.VPrime) == RET_COMPARE_PASS) {
		ret = true;
		DPTXHDCPMSG("V' is PASS!!\n");
	} else
		DPTXHDCPMSG("V' is FAIL!!\n");

	kfree(buffer);
	return ret;
}

bool HDCPTx_Hdcp2RecvRepAuthStreamReady(struct mtk_hdcp_info *hdcp_info)
{
	bool ret = false;
	uint8_t *buffer = NULL;
	uint32_t len = 0;

	len = HDCP2_STREAMID_TYPE_SIZE + HDCP2_SEQ_NUM_M_SIZE;
	buffer = kmalloc(len, GFP_KERNEL);
	if (!buffer) {
		pr_err("Out of Memory\n");
		return ret;
	}

	memcpy(buffer, rhdcp_tx.u8StreamIDType, HDCP2_STREAMID_TYPE_SIZE);
	memcpy(buffer + HDCP2_STREAMID_TYPE_SIZE, rhdcp_tx.seq_num_M,
		HDCP2_SEQ_NUM_M_SIZE);

	if (tee_hdcp2_ComputeCompareM(buffer, len, rhdcp_rx.MPrime)
		== RET_COMPARE_PASS) {
		ret = true;
		DPTXHDCPMSG("M' is PASS!!\n");
	} else
		DPTXHDCPMSG("M' is FAIL!!\n");

	kfree(buffer);
	return ret;
}

bool HDCPTx_Hdcp2CheckSeqNumV(struct mtk_hdcp_info *hdcp_info)
{
	if (((rhdcp_rx.u8SeqNumV[0] == 0x00)
			&& (rhdcp_rx.u8SeqNumV[1] == 0x00)
			&& (rhdcp_rx.u8SeqNumV[2] == 0x00))
		&& g_stHdcpHandler.u32SeqNumVCnt > 0xFFFFFF) {
		DPTXHDCPMSG("SeqNumV Rollover!\n");
		return false;
	}

	if ((rhdcp_rx.u8SeqNumV[0]
		!= (u8)((g_stHdcpHandler.u32SeqNumVCnt & 0xFF0000) >> 16))
			|| (rhdcp_rx.u8SeqNumV[1]
		!= (u8)((g_stHdcpHandler.u32SeqNumVCnt & 0x00FF00) >> 8))
			|| (rhdcp_rx.u8SeqNumV[2]
		!= (u8)((g_stHdcpHandler.u32SeqNumVCnt & 0x0000FF)))) {
		DPTXHDCPMSG("Invalid Seq_num_V!\n");
		return false;
	}

	g_stHdcpHandler.u32SeqNumVCnt++;
	return true;
}

void HDCPTx_ERRHandle(int errMsg, int line)
{
	pr_err("MainState:%d; SubState:%d;\n", g_stHdcpHandler.u8MainState,
		g_stHdcpHandler.u8SubState);

	switch (errMsg) {
	case HDCP_ERR_UNKNOWN_STATE:
		pr_err("Unknown State, line:%d\n", line);
		HDCPTx_Hdcp2SetState(HDCP2_MS_H1P1, HDCP2_MSG_AUTH_FAIL);
		break;

	case HDCP_ERR_SEND_MSG_FAIL:
		pr_err("Send Msg Fail, line:%d\n", line);
		HDCPTx_Hdcp2SetState(HDCP2_MS_A0F0, HDCP2_MSG_ZERO);
		break;
	case HDCP_ERR_RESPONSE_TIMEROUT:
		pr_err("Response Timeout, line:%d!\n", line);
		HDCPTx_Hdcp2SetState(HDCP2_MS_A0F0, HDCP2_MSG_ZERO);
		break;

	case HDCP_ERR_PROCESS_FAIL:
		pr_err("Process Fail, line:%d!\n", line);
		HDCPTx_Hdcp2SetState(HDCP2_MS_A0F0, HDCP2_MSG_ZERO);
		break;

	default:
		pr_err("NO ERROR!");
		break;
	}
}

bool HDCPTx_ReadMsg(struct mtk_hdcp_info *hdcp_info, u8 u8CmdID)
{
	bool bRet = false;
	uint8_t size = 0;

	switch (u8CmdID) {
	case HDCP2_MSG_AKE_SEND_CERT:
		drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_CERT_RX_OFFSET, rhdcp_rx.cert,
			HDCP2_CERTRX_SIZE);
		drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_RRX_OFFSET, rhdcp_rx.rrx,
			HDCP2_RRX_SIZE);
		drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_RX_CAPS_OFFSET, rhdcp_rx.rxCaps,
			HDCP2_RXCAPS_SIZE);

		hdcp_info->hdcp2_info.bReadcertrx = false;
		g_stHdcpHandler.bRecvMsg = true;
		bRet = true;
		DPTXHDCPMSG("HDCP2_MSG_AKE_SEND_CERT\n");
		break;

	case HDCP2_MSG_AKE_SEND_H_PRIME:
		drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_HPRIME_OFFSET, rhdcp_rx.HPrime,
			HDCP2_HPRIME_SIZE);
		hdcp_info->hdcp2_info.bReadHprime = false;
		g_stHdcpHandler.bRecvMsg = true;
		bRet = true;

		DPTXHDCPMSG("HDCP2_MSG_AKE_SEND_H_PRIME\n");
		break;

	case HDCP2_MSG_AKE_SEND_PAIRING_INFO:
		drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_EKH_KM_RD_OFFSET, rhdcp_rx.Ekh_km,
			HDCP2_EKHKM_SIZE);
		hdcp_info->hdcp2_info.bReadPairing = false;
		g_stHdcpHandler.bRecvMsg = true;
		bRet = true;
		DPTXHDCPMSG("HDCP2_MSG_AKE_SEND_PAIRING_INFO\n");
		break;

	case HDCP2_MSG_LC_SEND_L_PRIME:
		drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_LPRIME_OFFSET, rhdcp_rx.LPrime,
			HDCP2_LPRIME_SIZE);

		hdcp_info->hdcp2_info.bReadLprime = false;
		g_stHdcpHandler.bRecvMsg = true;
		bRet = true;
		DPTXHDCPMSG("HDCP2_MSG_LC_SEND_L_PRIME\n");
		break;

	case HDCP2_MSG_REPAUTH_SEND_RECVID_LIST:
		drm_dp_dpcd_read(hdcp_info->aux,
			DP_HDCP_2_2_REG_RXINFO_OFFSET,
			rhdcp_rx.rxInfo,
			HDCP2_RXINFO_SIZE);
		hdcp_info->hdcp2_info.uDeviceCount
			= ((rhdcp_rx.rxInfo[1] & 0xf0) >> 4)
				| ((rhdcp_rx.rxInfo[0] & BIT(0)) << 4);

		drm_dp_dpcd_read(hdcp_info->aux,
			DP_HDCP_2_2_REG_SEQ_NUM_V_OFFSET,
			rhdcp_rx.u8SeqNumV,
			HDCP2_SEQ_NUM_V_SIZE);
		drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_VPRIME_OFFSET,
			rhdcp_rx.VPrime,
			HDCP2_VPRIME_SIZE);
		drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_RECV_ID_LIST_OFFSET,
			rhdcp_rx.RecvIDList,
			hdcp_info->hdcp2_info.uDeviceCount
				* HDCP2_RECVID_SIZE);

		hdcp_info->hdcp2_info.bReadVprime = false;
		g_stHdcpHandler.bRecvMsg = true;
		bRet = true;
		DPTXHDCPMSG("HDCP2_MSG_REPAUTH_SEND_RECVID_LIST\n");
		break;

	case HDCP2_MSG_REPAUTH_STREAM_READY:
		size = drm_dp_dpcd_read(hdcp_info->aux,
			DP_HDCP_2_2_REG_MPRIME_OFFSET,
			rhdcp_rx.MPrime,
			HDCP2_REP_MPRIME_SIZE);

		if (size == HDCP2_REP_MPRIME_SIZE)
			g_stHdcpHandler.bRecvMsg = true;
		bRet = true;
		DPTXHDCPMSG("HDCP2_MSG_REPAUTH_STREAM_READY\n");
		break;

	default:
		DPTXHDCPMSG("Invalid DPTX_HDCP2_OffSETADDR_ReadMessage !\n");
		break;
	}

	return bRet;
}

bool HDCPTx_WriteMsg(struct mtk_hdcp_info *hdcp_info, u8 u8CmdID)
{
	bool bRet = false;

	switch (u8CmdID) {
	case HDCP2_MSG_AKE_INIT:
		tee_hdcp2_softRst();
		drm_dp_dpcd_write(hdcp_info->aux, DP_HDCP_2_2_REG_RTX_OFFSET, rhdcp_tx.rtx,
			HDCP2_RTX_SIZE);
		drm_dp_dpcd_write(hdcp_info->aux, DP_HDCP_2_2_REG_TXCAPS_OFFSET, rhdcp_tx.txCaps,
			HDCP2_TXCAPS_SIZE);

		bRet = true;
		DPTXHDCPMSG("HDCP2_MSG_AKE_Init !\n");
		break;

	case HDCP2_MSG_AKE_NO_STORED_KM:
		drm_dp_dpcd_write(hdcp_info->aux, DP_HDCP_2_2_REG_EKPUB_KM_OFFSET, rhdcp_tx.Ekpub_km,
			HDCP2_EKPUBKM_SIZE);

		bRet = true;

		DPTXHDCPMSG("HDCP2_MSG_AKE_NO_STORED_KM !\n");
		break;

	case HDCP2_MSG_AKE_STORED_KM:
		drm_dp_dpcd_write(hdcp_info->aux, DP_HDCP_2_2_REG_EKH_KM_WR_OFFSET,
			g_stStoredPairingInfo.u8EkhKM, HDCP2_EKHKM_SIZE);
		drm_dp_dpcd_write(hdcp_info->aux, DP_HDCP_2_2_REG_M_OFFSET,
			g_stStoredPairingInfo.u8M, HDCP2_M_SIZE);

		bRet = true;

		DPTXHDCPMSG("DPTX_HDCP2_MSG_AKE_STORED_KM !\n");
		break;

	case HDCP2_MSG_LC_INIT:
		drm_dp_dpcd_write(hdcp_info->aux,
			DP_HDCP_2_2_REG_RN_OFFSET,
			rhdcp_tx.rn,
			HDCP2_RN_SIZE);

		hdcp_info->hdcp2_info.bReadLprime = true;
		bRet = true;

		DPTXHDCPMSG("HDCP2_MSG_LC_INIT !\n");
		break;

	case HDCP2_MSG_SKE_SEND_EKS:
		drm_dp_dpcd_write(hdcp_info->aux,
			DP_HDCP_2_2_REG_EDKEY_KS_OFFSET,
			rhdcp_tx.Eks,
			HDCP2_EDKEYKS_SIZE);
		drm_dp_dpcd_write(hdcp_info->aux,
			DP_HDCP_2_2_REG_RIV_OFFSET,
			rhdcp_tx.riv,
			HDCP2_RIV_SIZE);

		hdcp_info->hdcp2_info.bksExchangeDone = true;

		bRet = true;
		DPTXHDCPMSG("HDCP2_MSG_SKE_SEND_EKS !\n");
		break;

	case HDCP2_MSG_REPAUTH_SEND_ACK:
		drm_dp_dpcd_write(hdcp_info->aux,
			DP_HDCP_2_2_REG_V_OFFSET,
			rhdcp_tx.VPrime,
			HDCP2_VPRIME_SIZE);

		bRet = true;
		DPTXHDCPMSG("HDCP2_MSG_SEND_ACK !\n");
		break;

	case HDCP2_MSG_REPAUTH_STREAM_MANAGE:
		drm_dp_dpcd_write(hdcp_info->aux,
			DP_HDCP_2_2_REG_SEQ_NUM_M_OFFSET,
			rhdcp_tx.seq_num_M,
			HDCP2_SEQ_NUM_M_SIZE);
		drm_dp_dpcd_write(hdcp_info->aux,
			DP_HDCP_2_2_REG_K_OFFSET,
			rhdcp_tx.k,
			HDCP2_K_SIZE);
		drm_dp_dpcd_write(hdcp_info->aux,
			DP_HDCP_2_2_REG_STREAM_ID_TYPE_OFFSET,
			rhdcp_tx.u8StreamIDType,
			HDCP2_STREAMID_TYPE_SIZE);

		mhal_DPTx_HDCP2_FillStreamType(hdcp_info,
			hdcp_info->hdcp2_info.uStreamIDType);

		bRet = true;
		DPTXHDCPMSG("HDCP2_MSG_STREAM_MANAGE !\n");
		break;

	default:
		DPTXHDCPMSG("Invalid HDCP2_OffSETADDR_WriteMessage !\n");
		break;
	}

	return bRet;

}

int HDCPTx_Hdcp2FSM(struct mtk_hdcp_info *hdcp_info)
{
	static u32 u16TimeoutValue;
	int enErrCode = HDCP_ERR_NONE;
	static u8 u8PreMain;
	static u8 u8PreSub;
	bool bStored = false;

	if ((u8PreMain != g_stHdcpHandler.u8MainState)
		|| (g_stHdcpHandler.u8SubState != u8PreSub)) {

		DPTXHDCPMSG("Port(M : S)= (%d, %d)", g_stHdcpHandler.u8MainState,
			g_stHdcpHandler.u8SubState);
		u8PreMain = g_stHdcpHandler.u8MainState;
		u8PreSub = g_stHdcpHandler.u8SubState;
	}

	switch (g_stHdcpHandler.u8MainState) {
	case HDCP2_MS_H1P1:
		switch (g_stHdcpHandler.u8SubState) {
		case HDCP2_MSG_ZERO:
			break;
		case HDCP2_MSG_AUTH_FAIL:
			pr_err("HDCP2.x Authentication Fail\n");
			HDCPTx_Hdcp2EnableAuth(hdcp_info, false);
			hdcp_info->bAuthStatus = AUTH_FAIL;
			break;
		default:
			enErrCode = HDCP_ERR_UNKNOWN_STATE;
			HDCPTx_ERRHandle(enErrCode, __LINE__);
			break;
		}
		break;
	case HDCP2_MS_A0F0:
		switch (g_stHdcpHandler.u8SubState) {
		case HDCP2_MSG_ZERO:
			if (hdcp_info->hdcp2_info.bEnable) {
				HDCPTx_Hdcp2Init(hdcp_info);
				HDCPTx_Hdcp2SetState(HDCP2_MS_A1F1,
					HDCP2_MSG_ZERO);
				DPTXHDCPMSG("Sink Support Hdcp2x!\n");
			} else {
				HDCPTx_Hdcp2SetState(HDCP2_MS_H1P1,
					HDCP2_MSG_AUTH_FAIL);
				DPTXHDCPMSG("Sink Doesn't Support Hdcp2x!\n");
			}
			break;

		default:
			enErrCode = HDCP_ERR_UNKNOWN_STATE;
			HDCPTx_ERRHandle(enErrCode, __LINE__);
			break;
		}
		break;

	case HDCP2_MS_A1F1:
		switch (g_stHdcpHandler.u8SubState) {
		case HDCP2_MSG_ZERO:
			if (hdcp_info->hdcp2_info.uRetryCount
				< HDCP2_TX_RETRY_CNT) {
				//tee_hdcp2_setKey(t_kpubdcp_real,g_u8LC128_real);
				hdcp_info->hdcp2_info.uRetryCount++;
				HDCPTx_Hdcp2SetState(HDCP2_MS_A1F1,
					HDCP2_MSG_AKE_INIT);
			} else {
				HDCPTx_Hdcp2SetState(HDCP2_MS_H1P1,
					HDCP2_MSG_AUTH_FAIL);
				pr_err("Try Max Count\n");
			}
			break;

		case HDCP2_MSG_AKE_INIT:
			if (!HDCPTx_WriteMsg(hdcp_info, HDCP2_MSG_AKE_INIT)) {
				enErrCode = HDCP_ERR_SEND_MSG_FAIL;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			mdrv_DPTx_HDCP2_RestVariable(hdcp_info);
			hdcp_info->hdcp2_info.bReadcertrx = true;

			g_stHdcpHandler.bSendAKEInit = true;
			HDCPTx_Hdcp2SetState(HDCP2_MS_A1F1,
				HDCP2_MSG_AKE_SEND_CERT);
			g_u32PreTime = getSystemTime();
			break;

		case HDCP2_MSG_AKE_SEND_CERT:
			if (getTimeDiff(g_u32PreTime) < HDCP2_AKESENDCERT_WDT) {
				msleep(20);
				break;
			}

			if (hdcp_info->hdcp2_info.bReadcertrx) {
				pr_info("[DPTXHDCP] g_u32PreTime = %d, posttime = %d \n", g_u32PreTime, getSystemTime());
				HDCPTx_ReadMsg(hdcp_info, HDCP2_MSG_AKE_SEND_CERT);
				pr_info("[DPTXHDCP] g_u32PreTime = %d, posttime = %d \n", g_u32PreTime, getSystemTime());
			}

			pr_info("%s %s %d\n", __FILE__, __func__, __LINE__);
			pr_info("[DPTXHDCP] g_u32PreTime = %d, posttime = %d \n", g_u32PreTime, getSystemTime());
			pr_info("%s %s %d\n", __FILE__, __func__, __LINE__);
			if (!g_stHdcpHandler.bRecvMsg)
				break;

			if (tee_akeCertificate(rhdcp_rx.cert,
				&bStored,
				g_stStoredPairingInfo.u8M,
				g_stStoredPairingInfo.u8EkhKM)
				!= RET_COMPARE_PASS) {
				enErrCode = HDCP_ERR_PROCESS_FAIL;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			g_stHdcpHandler.bStoredKm = bStored;
			g_stHdcpHandler.bRecvMsg = false;
			HDCPTx_Hdcp2SetState(HDCP2_MS_A1F1,
				g_stHdcpHandler.bStoredKm ?
					HDCP2_MSG_AKE_STORED_KM :
					HDCP2_MSG_AKE_NO_STORED_KM);
			break;

		case HDCP2_MSG_AKE_NO_STORED_KM:
			DPTXHDCPMSG("4. Get Km, derive Ekpub(km)\n");

			tee_encRsaesOaep(rhdcp_tx.Ekpub_km);
			//prepare Ekpub_km to send
			if (!HDCPTx_WriteMsg(hdcp_info,
				HDCP2_MSG_AKE_NO_STORED_KM)) {
				enErrCode = HDCP_ERR_SEND_MSG_FAIL;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			HDCPTx_Hdcp2SetState(HDCP2_MS_A1F1,
				HDCP2_MSG_AKE_SEND_H_PRIME);
			u16TimeoutValue = HDCP2_AKESENDHPRIME_NO_STORED_WDT;
			g_stHdcpHandler.bRecvMsg = false;
			g_u32PreTime = getSystemTime();
			break;
		case HDCP2_MSG_AKE_STORED_KM:
			//prepare Ekh_km & M to send
			if (!HDCPTx_WriteMsg(hdcp_info, HDCP2_MSG_AKE_STORED_KM)) {
				enErrCode = HDCP_ERR_SEND_MSG_FAIL;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			enErrCode = HDCP_ERR_NONE;
			HDCPTx_Hdcp2SetState(HDCP2_MS_A1F1,
				HDCP2_MSG_AKE_SEND_H_PRIME);
			u16TimeoutValue = HDCP2_AKESENDHPRIME_STORED_WDT;
			g_stHdcpHandler.bRecvMsg = false;
			g_u32PreTime = getSystemTime();
			break;

		case HDCP2_MSG_AKE_SEND_H_PRIME:
			if (hdcp_info->hdcp2_info.bReadHprime)
				HDCPTx_ReadMsg(hdcp_info,
					HDCP2_MSG_AKE_SEND_H_PRIME);

			if (getTimeDiff(g_u32PreTime) > u16TimeoutValue) {
				enErrCode = HDCP_ERR_RESPONSE_TIMEROUT;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			if (!g_stHdcpHandler.bRecvMsg)
				break;

			if (tee_akeHPrime(rhdcp_tx.rtx,
				rhdcp_rx.rrx,
				rhdcp_rx.rxCaps,
				rhdcp_tx.txCaps,
				rhdcp_rx.HPrime,
				HDCP2_HPRIME_SIZE) != RET_COMPARE_PASS) {
				if (g_stHdcpHandler.bStoredKm)
					tee_clearParing();
				enErrCode = HDCP_ERR_PROCESS_FAIL;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			if (g_stHdcpHandler.bStoredKm)
				HDCPTx_Hdcp2SetState(HDCP2_MS_A2F2,
					HDCP2_MSG_LC_INIT);
			else
				HDCPTx_Hdcp2SetState(HDCP2_MS_A1F1,
					HDCP2_MSG_AKE_SEND_PAIRING_INFO);

			g_u32PreTime = getSystemTime();
			g_stHdcpHandler.bRecvMsg = false;
			break;

		case HDCP2_MSG_AKE_SEND_PAIRING_INFO:
			if (hdcp_info->hdcp2_info.bReadPairing)
				HDCPTx_ReadMsg(hdcp_info,
					HDCP2_MSG_AKE_SEND_PAIRING_INFO);

			/* Ekh_Km must be available less than 200ms, Give mode time for some Rx */
			if (getTimeDiff(g_u32PreTime) >	HDCP2_AKESENDPAIRINGINFO_WDT * 2) {
				enErrCode = HDCP_ERR_RESPONSE_TIMEROUT;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			if (!g_stHdcpHandler.bRecvMsg)
				break;

			// ... store m,km,Ekh(km)
			tee_akeParing(rhdcp_rx.Ekh_km);

			g_stHdcpHandler.bSendPair = true;
			g_stHdcpHandler.bRecvMsg = false;
			HDCPTx_Hdcp2SetState(HDCP2_MS_A2F2, HDCP2_MSG_LC_INIT);
			g_u32PreTime = getSystemTime();
			break;

		default:
			enErrCode = HDCP_ERR_UNKNOWN_STATE;
			HDCPTx_ERRHandle(enErrCode, __LINE__);
			break;
		}
		break;

	case HDCP2_MS_A2F2:
		switch (g_stHdcpHandler.u8SubState) {
		case HDCP2_MSG_LC_INIT:
			//prepare Rn to send
			if (!HDCPTx_WriteMsg(hdcp_info, HDCP2_MSG_LC_INIT)) {
				enErrCode = HDCP_ERR_SEND_MSG_FAIL;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}
			g_stHdcpHandler.bSendLCInit = true;

			HDCPTx_Hdcp2SetState(HDCP2_MS_A2F2,
				HDCP2_MSG_LC_SEND_L_PRIME);
			g_u32PreTime = getSystemTime();
			pr_info("%s %s %d\n", __FILE__, __func__, __LINE__);
			pr_info("[DPTXHDCP] HDCP2_MSG_LC_INIT g_u32PreTime = %d, posttime = %d \n", g_u32PreTime, getSystemTime());

			break;

		case HDCP2_MSG_LC_SEND_L_PRIME:
			if (getTimeDiff(g_u32PreTime) < HDCP2_LCSENDLPRIME_WDT)
					break;

			if (hdcp_info->hdcp2_info.bReadLprime)
				HDCPTx_ReadMsg(hdcp_info,
					HDCP2_MSG_LC_SEND_L_PRIME);

			pr_info("%s %s %d\n", __FILE__, __func__, __LINE__);
			pr_info("[DPTXHDCP] HDCP2_MSG_LC_SEND_L_PRIME g_u32PreTime = %d, posttime = %d \n", g_u32PreTime, getSystemTime());

			if (!g_stHdcpHandler.bRecvMsg)
				break;

			if (tee_lcLPrime(rhdcp_tx.rn,
				rhdcp_rx.LPrime,
				HDCP2_LPRIME_SIZE) != RET_COMPARE_PASS) {
				enErrCode = HDCP_ERR_PROCESS_FAIL;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			DPTXHDCPMSG("L' is PASS!!\n");
			g_stHdcpHandler.bRecvMsg = false;
			HDCPTx_Hdcp2SetState(HDCP2_MS_A3F3, HDCP2_MSG_ZERO);
			g_u32PreTime = getSystemTime();
			break;

		default:
			enErrCode = HDCP_ERR_UNKNOWN_STATE;
			HDCPTx_ERRHandle(enErrCode, __LINE__);
			break;
		}
		break;

	case HDCP2_MS_A3F3:
		switch (g_stHdcpHandler.u8SubState) {
		case HDCP2_MSG_ZERO:
			tee_skeEncKs(rhdcp_tx.riv, rhdcp_tx.Eks);

			if (!HDCPTx_WriteMsg(hdcp_info, HDCP2_MSG_SKE_SEND_EKS)) {
				enErrCode = HDCP_ERR_SEND_MSG_FAIL;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			HDCPTx_Hdcp2SetState(HDCP2_MS_A3F3,
				HDCP2_MSG_SKE_SEND_EKS);
			g_u32PreTime = getSystemTime();
			break;

		case HDCP2_MSG_SKE_SEND_EKS:
			if (getTimeDiff(g_u32PreTime) >= HDCP2_ENC_EN_TIMER) {
				HDCPTx_Hdcp2SetState(HDCP2_MS_A4F4,
					HDCP2_MSG_ZERO);
				//HDCPTx_Hdcp2EnableAuth(hdcp_info, true);
			}
			break;

		default:
			enErrCode = HDCP_ERR_UNKNOWN_STATE;
			HDCPTx_ERRHandle(enErrCode, __LINE__);
			break;
		}
		break;

	case HDCP2_MS_A4F4:
		switch (g_stHdcpHandler.u8SubState) {
		case HDCP2_MSG_ZERO:
			if (!hdcp_info->hdcp2_info.bRepeater)
				HDCPTx_Hdcp2SetState(HDCP2_MS_A5F5,
					HDCP2_MSG_AUTH_DONE);
			else {
				HDCPTx_Hdcp2SetState(HDCP2_MS_A6F6,
					HDCP2_MSG_REPAUTH_SEND_RECVID_LIST);
				g_stHdcpHandler.bRecvMsg = false;
				g_u32PreTime = getSystemTime();
			}

			break;
		default:
			enErrCode = HDCP_ERR_UNKNOWN_STATE;
			HDCPTx_ERRHandle(enErrCode, __LINE__);
			break;
		}
		break;

	case HDCP2_MS_A5F5:
		switch (g_stHdcpHandler.u8SubState) {
		case HDCP2_MSG_ZERO:
			break;
		case HDCP2_MSG_AUTH_DONE:
			DPTXHDCPMSG("HDCP2.x Authentication done.\n");
			hdcp_info->bAuthStatus = AUTH_PASS;
			hdcp_info->hdcp2_info.uRetryCount = 0;
			HDCPTx_Hdcp2SetState(HDCP2_MS_A5F5, HDCP2_MSG_ZERO);
			HDCPTx_Hdcp2EnableAuth(hdcp_info, true);
			break;
		default:
			enErrCode = HDCP_ERR_UNKNOWN_STATE;
			HDCPTx_ERRHandle(enErrCode, __LINE__);
			break;
		}
		break;
	case HDCP2_MS_A6F6:
		switch (g_stHdcpHandler.u8SubState) {
		case HDCP2_MSG_REPAUTH_SEND_RECVID_LIST:
			if (hdcp_info->hdcp2_info.bReadVprime)
				HDCPTx_ReadMsg(hdcp_info,
					HDCP2_MSG_REPAUTH_SEND_RECVID_LIST);

			if (getTimeDiff(g_u32PreTime)
				> HDCP2_REPAUTHSENDRECVID_WDT) {
				enErrCode = HDCP_ERR_RESPONSE_TIMEROUT;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			if (!g_stHdcpHandler.bRecvMsg)
				break;

			g_u32PreTime = getSystemTime();
			g_stHdcpHandler.bRecvMsg = false;
			HDCPTx_Hdcp2SetState(HDCP2_MS_A7F7,
				HDCP2_MSG_REPAUTH_VERIFY_RECVID_LIST);

			break;

		default:
			enErrCode = HDCP_ERR_UNKNOWN_STATE;
			HDCPTx_ERRHandle(enErrCode, __LINE__);
			break;
		}
		break;

	case HDCP2_MS_A7F7:
		switch (g_stHdcpHandler.u8SubState) {
		case HDCP2_MSG_REPAUTH_VERIFY_RECVID_LIST:
			if ((rhdcp_rx.rxInfo[1] & (BIT(2) | BIT(3))) != 0) {
				pr_err("DEVS_EXCEEDED or CASCADE_EXCEDDED!\n");
				enErrCode = HDCP_ERR_PROCESS_FAIL;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			//check seqNumV here;
			if (!HDCPTx_Hdcp2CheckSeqNumV(hdcp_info)) {
				enErrCode = HDCP_ERR_PROCESS_FAIL;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			if (!HDCPTx_Hdcp2RecvRepAuthSendRecvIDList(hdcp_info)) {
				enErrCode = HDCP_ERR_PROCESS_FAIL;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			HDCPTx_Hdcp2SetState(HDCP2_MS_A8F8,
				HDCP2_MSG_REPAUTH_SEND_ACK);

			break;

		default:
			enErrCode = HDCP_ERR_UNKNOWN_STATE;
			HDCPTx_ERRHandle(enErrCode, __LINE__);
			break;
		}
		break;

	case HDCP2_MS_A8F8:
		switch (g_stHdcpHandler.u8SubState) {
		case HDCP2_MSG_REPAUTH_SEND_ACK:
			if (!HDCPTx_WriteMsg(hdcp_info,
				HDCP2_MSG_REPAUTH_SEND_ACK)) {
				enErrCode = HDCP_ERR_SEND_MSG_FAIL;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			if (getTimeDiff(g_u32PreTime) > HDCP2_REP_SEND_ACK) {
				enErrCode = HDCP_ERR_RESPONSE_TIMEROUT;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			HDCPTx_Hdcp2SetState(HDCP2_MS_A9F9,
				HDCP2_MSG_REPAUTH_STREAM_MANAGE);
			g_stHdcpHandler.u8RetryCnt = 0;
			break;
		default:
			enErrCode = HDCP_ERR_UNKNOWN_STATE;
			HDCPTx_ERRHandle(enErrCode, __LINE__);
			break;
		}
		break;

	case HDCP2_MS_A9F9:
		switch (g_stHdcpHandler.u8SubState) {
		case HDCP2_MSG_REPAUTH_STREAM_MANAGE:
			if (!HDCPTx_Hdcp2ProcessRepAuthStreamManage(hdcp_info)) {
				enErrCode = HDCP_ERR_PROCESS_FAIL;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			if (!HDCPTx_WriteMsg(hdcp_info,
				HDCP2_MSG_REPAUTH_STREAM_MANAGE)) {
				enErrCode = HDCP_ERR_SEND_MSG_FAIL;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			g_u32PreTime = getSystemTime();
			g_stHdcpHandler.bRecvMsg = false;
			HDCPTx_Hdcp2SetState(HDCP2_MS_A9F9,
					HDCP2_MSG_REPAUTH_STREAM_READY);
			break;
		case HDCP2_MSG_REPAUTH_STREAM_READY:
			if (getTimeDiff(g_u32PreTime)
				> HDCP2_REPAUTHSTREAMRDY_WDT/2)
				HDCPTx_ReadMsg(hdcp_info,
					HDCP2_MSG_REPAUTH_STREAM_READY);
			else
				break;

			if (getTimeDiff(g_u32PreTime)
					> HDCP2_REPAUTHSTREAMRDY_WDT) {
				enErrCode = HDCP_ERR_RESPONSE_TIMEROUT;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			} else if (!g_stHdcpHandler.bRecvMsg) {
				if (g_stHdcpHandler.u8RetryCnt
					>= HDCP2_STREAM_MANAGE_RETRY_CNT) {
					enErrCode = HDCP_ERR_RESPONSE_TIMEROUT;
					HDCPTx_ERRHandle(enErrCode, __LINE__);
					break;
				} else
					g_stHdcpHandler.u8RetryCnt++;

				HDCPTx_Hdcp2SetState(HDCP2_MS_A9F9,
					HDCP2_MSG_REPAUTH_STREAM_READY);
				break;
			}

			if (!HDCPTx_Hdcp2RecvRepAuthStreamReady(hdcp_info)) {
				enErrCode = HDCP_ERR_PROCESS_FAIL;
				HDCPTx_ERRHandle(enErrCode, __LINE__);
				break;
			}

			HDCPTx_Hdcp2SetState(HDCP2_MS_A5F5,
				HDCP2_MSG_AUTH_DONE);
			break;

		default:
			enErrCode = HDCP_ERR_UNKNOWN_STATE;
			HDCPTx_ERRHandle(enErrCode, __LINE__);
			break;
		}
		break;
	default:
		enErrCode = HDCP_ERR_UNKNOWN_STATE;
		HDCPTx_ERRHandle(enErrCode, __LINE__);
		break;
	}

	return enErrCode;
}

void mdrv_DPTx_HDCP2_SetStartAuth(struct mtk_hdcp_info *hdcp_info, bool bEnable)
{
	hdcp_info->hdcp2_info.bEnable = bEnable;
	if (bEnable) {
		hdcp_info->bAuthStatus = AUTH_INIT;
		HDCPTx_Hdcp2SetState(HDCP2_MS_A0F0, HDCP2_MSG_ZERO);
	} else {
		hdcp_info->bAuthStatus = AUTH_ZERO;
		HDCPTx_Hdcp2SetState(HDCP2_MS_H1P1, HDCP2_MSG_ZERO);
		HDCPTx_Hdcp2EnableAuth(hdcp_info, false);
	}

	hdcp_info->hdcp2_info.uRetryCount = 0;
}

bool mdrv_DPTx_HDCP2_Support(struct mtk_hdcp_info *hdcp_info)
{
	uint8_t bTempBuffer[3];

	drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_RX_CAPS_OFFSET, bTempBuffer, 0x3);

	if ((bTempBuffer[2] & BIT(1)) && (bTempBuffer[0] == 0x02)) {
		hdcp_info->hdcp2_info.bEnable = true;
		hdcp_info->hdcp2_info.bRepeater = bTempBuffer[2] & BIT(0);
	} else
		hdcp_info->hdcp2_info.bEnable = false;

	DPTXHDCPMSG("HDCP.2x CAPABLE: %d, Reapeater: %d\n",
		hdcp_info->hdcp2_info.bEnable,
		hdcp_info->hdcp2_info.bRepeater);

	if (!hdcp_info->hdcp2_info.bEnable)
		return false;

	if (tee_addDevice(HDCP_VERSION_2X) != RET_SUCCESS) {
		pr_err("HDCP TA has some error\n");
		hdcp_info->hdcp2_info.bEnable = false;
	}

	return hdcp_info->hdcp2_info.bEnable;
}

bool mdrv_DPTx_HDCP2_irq(struct mtk_hdcp_info *hdcp_info)
{
	u8 RxStatus = 0;
	u8 ClearCpirq = BIT(2);

	drm_dp_dpcd_read(hdcp_info->aux, DP_HDCP_2_2_REG_RXSTATUS_OFFSET, &RxStatus,
		HDCP2_RXSTATUS_SIZE);

	DPTXHDCPMSG("HDCP2x RxStatus = 0x%x\n", RxStatus);
	if (RxStatus & BIT(0)) {
		DPTXHDCPMSG("READY_BIT0 Ready!\n");
		hdcp_info->hdcp2_info.bReadVprime = true;
	}

	if (RxStatus & BIT(1)) {
		DPTXHDCPMSG("H'_AVAILABLE Ready!\n");
		hdcp_info->hdcp2_info.bReadHprime = true;
	}

	if (RxStatus & BIT(2)) {
		DPTXHDCPMSG("PAIRING_AVAILABLE Ready!\n");
		hdcp_info->hdcp2_info.bReadPairing = true;
	}

	if (RxStatus & BIT(4) || RxStatus & BIT(3)) {
		DPTXHDCPMSG("Re-Auth HDCP2X!\n");
		mdrv_DPTx_HDCP2_SetStartAuth(hdcp_info, true);
		mdrv_DPTx_reAuthentication(hdcp_info);
	}

	drm_dp_dpcd_write(hdcp_info->aux, DP_DEVICE_SERVICE_IRQ_VECTOR, &ClearCpirq, 0x1);

	return true;
}

