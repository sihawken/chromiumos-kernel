// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include "mtk_dp_hdcp1x.h"
#include "mtk_dp_reg.h"
#include "ca/tlcDpHdcp.h"
#include "mtk_dp_hdcp.h"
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

static u32 gdwPreTime;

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

void mhal_DPTx_HDCP1X_StartCipher(struct mtk_hdcp_info *hdcp_info, bool bEnable)
{
	if (bEnable) {
		mtk_dp_hdcp1x_update_bits(hdcp_info, MTK_DP_TRANS_P0_3480,
				REQ_BLOCK_CIPHER_AUTH, REQ_BLOCK_CIPHER_AUTH);
		mtk_dp_hdcp1x_update_bits(hdcp_info, MTK_DP_TRANS_P0_3480,
				KM_GENERATED, KM_GENERATED);
	} else {
		mtk_dp_hdcp1x_update_bits(hdcp_info, MTK_DP_TRANS_P0_3480, 0, KM_GENERATED);
		mtk_dp_hdcp1x_update_bits(hdcp_info, MTK_DP_TRANS_P0_3480, 0, REQ_BLOCK_CIPHER_AUTH);
	}
}

bool mhal_DPTx_HDCP1X_GetTxR0Available(struct mtk_hdcp_info *hdcp_info)
{
	bool R0Available;

	if (mtk_dp_hdcp1x_read(hdcp_info, MTK_DP_TRANS_P0_34A4) & BIT(12))
		R0Available = true;
	else
		R0Available = false;

	return R0Available;
}

void mhal_DPTx_HDCP1X_SetTxRepeater(struct mtk_hdcp_info *hdcp_info, bool bEnable)
{
	if (bEnable)
		mtk_dp_hdcp1x_update_bits(hdcp_info, MTK_DP_TRANS_P0_34A4, BIT(15), BIT(15));
	else
		mtk_dp_hdcp1x_update_bits(hdcp_info, MTK_DP_TRANS_P0_34A4, 0,  BIT(15));

#ifdef IF_ZERO
	if (hdcp_info->hdcp1x_info.bRepeater) {
		u8 temp;

		temp = BIT(0);//REAUTHENTICATION_ENABLE_IRQ_HPD
		drm_dp_dpcd_write(hdcp_info->aux, DPCD_6803B, &temp, 1);
	}
#endif
}

void mdrv_DPTx_HDCP1X_SetStartAuth(struct mtk_hdcp_info *hdcp_info, bool bEnable)
{
	hdcp_info->hdcp1x_info.bEnable = bEnable;
	if (bEnable) {
		hdcp_info->bAuthStatus = AUTH_INIT;
		hdcp_info->hdcp1x_info.MainStates = HDCP1X_MainState_A0;
		hdcp_info->hdcp1x_info.SubStates = HDCP1X_SubFSM_IDLE;
	} else {
		hdcp_info->bAuthStatus = AUTH_ZERO;
		hdcp_info->hdcp1x_info.MainStates = HDCP1X_MainState_H2;
		hdcp_info->hdcp1x_info.SubStates = HDCP1X_SubFSM_IDLE;
		tee_hdcp_enableEncrypt(false, HDCP_NONE);
		mhal_DPTx_HDCP1X_StartCipher(hdcp_info, false);
		tee_hdcp1x_softRst();
	}

	hdcp_info->hdcp1x_info.uRetryCount = 0;
}

bool mdrv_DPTx_HDCP1x_Support(struct mtk_hdcp_info *hdcp_info)
{
	u8 bTempBuffer[2];

	drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_BCAPS, bTempBuffer, 0x1);

	hdcp_info->hdcp1x_info.bEnable = bTempBuffer[0x0] & BIT(0);
	hdcp_info->hdcp1x_info.bRepeater = (bTempBuffer[0x0] & BIT(1)) >> 1;

	pr_info("HDCP1.3 CAPABLE: %d, Reapeater: %d\n",
		hdcp_info->hdcp1x_info.bEnable,
		hdcp_info->hdcp1x_info.bRepeater);

	if (!hdcp_info->hdcp1x_info.bEnable)
		return false;

	if (tee_addDevice(HDCP_VERSION_1X) != RET_SUCCESS) {
		pr_err("HDCP TA has some error\n");
		hdcp_info->hdcp1x_info.bEnable = false;
	}

	return hdcp_info->hdcp1x_info.bEnable;
}

bool mdrv_DPTx_HDCP1X_irq(struct mtk_hdcp_info *hdcp_info)
{
	u8 RxStatus = 0;
	u8 ClearCpirq = BIT(2);

	drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_BSTATUS, &RxStatus,
			DP_HDCP1_BSTATUS_SIZE);
	pr_info("CP_IRQ Bstatus:0x%x\n", RxStatus);
	if (RxStatus & BIT(1)) {
		pr_info("R0'_AVAILABLE Ready!\n");
		hdcp_info->hdcp1x_info.bR0Read = true;
	}

	if (RxStatus & BIT(0)) {
		pr_info("KSV_READY Ready!\n");
		hdcp_info->hdcp1x_info.bKSV_READY = true;
	}

	if (RxStatus & BIT(2) || RxStatus & BIT(3)) {
		pr_info("Re-Auth HDCP1X!\n");
		mdrv_DPTx_HDCP1X_SetStartAuth(hdcp_info, true);
		mdrv_DPTx_reAuthentication(hdcp_info);
	}

	drm_dp_dpcd_write(hdcp_info->aux, DP_DEVICE_SERVICE_IRQ_VECTOR, &ClearCpirq, 0x1);

	return true;
}

bool mdrv_DPTx_HDCP1X_Init(struct mtk_hdcp_info *hdcp_info)
{
	u8 i;

	hdcp_info->hdcp1x_info.bKSV_READY = false;
	hdcp_info->hdcp1x_info.bR0Read = false;
	hdcp_info->hdcp1x_info.ubBstatus = 0x00;
	for (i = 0; i < 5; i++) {
		hdcp_info->hdcp1x_info.ubBksv[i] = 0x00;
		hdcp_info->hdcp1x_info.ubAksv[i] = 0x00;
	}

	for (i = 0; i < 5; i++)
		hdcp_info->hdcp1x_info.ubV[i] = 0x00;

	hdcp_info->hdcp1x_info.ubBinfo[0] = 0x00;
	hdcp_info->hdcp1x_info.ubBinfo[1] = 0x00;
	hdcp_info->hdcp1x_info.bMAX_CASCADE = false;
	hdcp_info->hdcp1x_info.bMAX_DEVS = false;
	hdcp_info->hdcp1x_info.ubDEVICE_COUNT = 0x00;

	tee_hdcp_enableEncrypt(false, HDCP_NONE);
	mhal_DPTx_HDCP1X_StartCipher(hdcp_info, false);
	tee_hdcp1x_softRst();

	return true;
}

bool mdrv_DPTx_HDCP1X_ReadSinkBksv(struct mtk_hdcp_info *hdcp_info)
{
	u8 pReadBuffer[5], i;

	if (hdcp_info->hdcp1x_info.bEnable) {
		drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_BKSV, pReadBuffer, 5);

		for (i = 0; i < 5; i++) {
			hdcp_info->hdcp1x_info.ubBksv[i]
				= pReadBuffer[i];
			pr_info("Bksv = 0x%x\n", pReadBuffer[i]);
		}
	}

	return true;
}

bool mdrv_DPTx_HDCP1X_CheckSinkKSVReady(struct mtk_hdcp_info *hdcp_info)
{
	u8 pReadBuffer;

	drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_BSTATUS, &pReadBuffer, 1);

	hdcp_info->hdcp1x_info.bKSV_READY
		= (pReadBuffer & BIT(0))  ? true : false;

	return hdcp_info->hdcp1x_info.bKSV_READY;
}

bool mdrv_DPTx_HDCP1X_CheckSinkCap(struct mtk_hdcp_info *hdcp_info)
{
	u8  pReadBuffer[0x2];

	drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_BCAPS, pReadBuffer, 1);

	hdcp_info->hdcp1x_info.bRepeater
		= (pReadBuffer[0] & BIT(1)) ? true : false;

	return true;
}


bool mdrv_DPTx_HDCP1X_ReadSinkBinfo(struct mtk_hdcp_info *hdcp_info)
{
	u8 pReadBuffer[2];

	drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_BINFO, pReadBuffer, 2);

	hdcp_info->hdcp1x_info.ubBinfo[0] = pReadBuffer[0];
	hdcp_info->hdcp1x_info.ubBinfo[1] = pReadBuffer[1];
	hdcp_info->hdcp1x_info.bMAX_CASCADE
		= (pReadBuffer[1] & BIT(3)) ? true:false;
	hdcp_info->hdcp1x_info.bMAX_DEVS
		= (pReadBuffer[0] & BIT(7)) ? true:false;
	hdcp_info->hdcp1x_info.ubDEVICE_COUNT = pReadBuffer[0] & 0x7F;

	pr_info("HDCP Binfo MAX_CASCADE_EXCEEDED = %d\n",
		hdcp_info->hdcp1x_info.bMAX_CASCADE);
	pr_info("HDCP Binfo DEPTH = %d\n", pReadBuffer[1] & 0x07);
	pr_info("HDCP Binfo MAX_DEVS_EXCEEDED = %d\n",
		hdcp_info->hdcp1x_info.bMAX_DEVS);
	pr_info("HDCP Binfo DEVICE_COUNT = %d\n",
		hdcp_info->hdcp1x_info.ubDEVICE_COUNT);
	return true;
}

bool mdrv_DPTx_HDCP1X_ReadSinkKSV(struct mtk_hdcp_info *hdcp_info,
	u8 ucDevCount)
{
	u8 i;
	u8 times = ucDevCount / 3;
	u8 remain = ucDevCount % 3;

	if (times > 0) {
		for (i = 0; i < times; i++)
			drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_KSV_FIFO,
				hdcp_info->hdcp1x_info.ubKSVFIFO + i*15,
				15);
	}

	if (remain > 0)
		drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_KSV_FIFO,
			hdcp_info->hdcp1x_info.ubKSVFIFO + times*15,
			remain * 5);

	pr_info("HDCP Read ksvfifo = %x\n",	hdcp_info->hdcp1x_info.ubKSVFIFO[0]);
	pr_info("HDCP Read ksvfifo = %x\n",	hdcp_info->hdcp1x_info.ubKSVFIFO[1]);
	pr_info("HDCP Read ksvfifo = %x\n",	hdcp_info->hdcp1x_info.ubKSVFIFO[2]);
	pr_info("HDCP Read ksvfifo = %x\n",	hdcp_info->hdcp1x_info.ubKSVFIFO[3]);
	pr_info("HDCP Read ksvfifo = %x\n",	hdcp_info->hdcp1x_info.ubKSVFIFO[4]);

	return true;
}

bool mdrv_DPTx_HDCP1X_ReadSinkSHA_V(struct mtk_hdcp_info *hdcp_info)
{
	u8 pReadBuffer[4], i, j;

	for (i = 0; i < 5; i++) {
		drm_dp_dpcd_read(hdcp_info->aux,
			0x68014 + (i * 4), pReadBuffer, 4);
		for (j = 0; j < 4; j++) {
			hdcp_info->hdcp1x_info.ubV[(i * 4) + j]
				= pReadBuffer[3 - j];
			pr_info("HDCP Read sink V = %x\n",
				hdcp_info->hdcp1x_info.ubV[(i * 4) + j]);
		}
	}

	return true;
}

bool mdrv_DPTx_HDCP1X_AuthWithRepeater(struct mtk_hdcp_info *hdcp_info)
{
	bool ret = false;
	u8 *buffer = NULL;
	u32 len = 0;

	if (hdcp_info->hdcp1x_info.ubDEVICE_COUNT > HDCP1X_REP_MAXDEVS) {
		pr_err("HDCP Repeater: %d DEVs!\n",
			hdcp_info->hdcp1x_info.ubDEVICE_COUNT);
		return false;
	}

	mdrv_DPTx_HDCP1X_ReadSinkKSV(hdcp_info,
		hdcp_info->hdcp1x_info.ubDEVICE_COUNT);
	mdrv_DPTx_HDCP1X_ReadSinkSHA_V(hdcp_info);

	len = hdcp_info->hdcp1x_info.ubDEVICE_COUNT * 5 + 2;
	buffer = kmalloc(len, GFP_KERNEL);
	if (!buffer) {
		pr_err("Out of Memory\n");
		return false;
	}

	memcpy(buffer, hdcp_info->hdcp1x_info.ubKSVFIFO, len - 2);
	memcpy(buffer + (len - 2), hdcp_info->hdcp1x_info.ubBinfo, 2);
	if (tee_hdcp1x_ComputeCompareV(buffer,
		len,
		hdcp_info->hdcp1x_info.ubV) == RET_COMPARE_PASS) {
		pr_info("Check V' PASS\n");
		ret = true;
	} else
		pr_info("Check V' Fail\n");

	kfree(buffer);
	return ret;
}

bool mdrv_DPTx_HDCP1X_VerifyBksv(struct mtk_hdcp_info *hdcp_info)
{
	int i, j, k = 0;
	u8 ksv;

	for (i = 0; i < 5; i++) {
		ksv = hdcp_info->hdcp1x_info.ubBksv[i];
		for (j = 0; j < 8; j++)
			k += (ksv >> j) & 0x01;
	}

	if (k != 20) {
		pr_err("Check BKSV 20'1' 20'0' Fail\n");
		return false;
	}

	return true;
}

bool mdrv_DPTx_HDCP1X_WriteAksv(struct mtk_hdcp_info *hdcp_info)
{
	u8 temp;
	int i, k, j;

	tee_getAksv(hdcp_info->hdcp1x_info.ubAksv);
	drm_dp_dpcd_write(hdcp_info->aux, DP_AUX_HDCP_AKSV,
		hdcp_info->hdcp1x_info.ubAksv, 5);

	for (i = 0, k = 0; i < 5; i++) {
		temp = hdcp_info->hdcp1x_info.ubAksv[i];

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

void mdrv_DPTx_HDCP1X_WriteAn(struct mtk_hdcp_info *hdcp_info)
{
	u8 ubAnValue[0x8] = {//on DP Spec p99
		0x03, 0x04, 0x07, 0x0C, 0x13, 0x1C, 0x27, 0x34};

	tee_hdcp1x_setTxAn(ubAnValue);
	drm_dp_dpcd_write(hdcp_info->aux, DP_AUX_HDCP_AN, ubAnValue, 8);
	mdelay(5);
}

bool mdrv_DPTx_HDCP1X_CheckR0(struct mtk_hdcp_info *hdcp_info)
{
	u8 ubTempValue[2];
	u8 uuRetryCount = 0;
	bool bSinkR0Available = false;

	if (!mhal_DPTx_HDCP1X_GetTxR0Available(hdcp_info)) {
		pr_err("HDCP ERR: R0 No Available\n");
		return false;
	}

	if (!hdcp_info->hdcp1x_info.bR0Read) {
		drm_dp_dpcd_read(hdcp_info->aux, DP_AUX_HDCP_BSTATUS, ubTempValue, 1);
		bSinkR0Available
			= ((ubTempValue[0x0] & BIT(1)) == BIT(1)) ? true : false;

		if (!bSinkR0Available) {
			drm_dp_dpcd_read(hdcp_info->aux,
				DP_AUX_HDCP_BSTATUS, ubTempValue, 1);
			bSinkR0Available
				= ((ubTempValue[0x0] & BIT(1)) == BIT(1))
					? true : false;

			if (!bSinkR0Available)
				return false;
		}
	}

	while (uuRetryCount < 3) {
		drm_dp_dpcd_read(hdcp_info->aux,
			DP_AUX_HDCP_RI_PRIME, ubTempValue, 2);

		if (tee_compareR0(ubTempValue, 2) == RET_COMPARE_PASS)
			return true;

		pr_info("R0 check FAIL:Rx_R0=0x%x%x\n",
			ubTempValue[0x1], ubTempValue[0x0]);
		mdelay(5);

		uuRetryCount++;
	}

	return false;
}

void mdrv_DPTx_HDCP1X_StateRst(struct mtk_hdcp_info *hdcp_info)
{
	pr_info("Before State Reset:(M : S)= (%d, %d)",
		hdcp_info->hdcp1x_info.MainStates,
		hdcp_info->hdcp1x_info.SubStates);
	hdcp_info->hdcp1x_info.MainStates = HDCP1X_MainState_A0;
	hdcp_info->hdcp1x_info.SubStates = HDCP1X_SubFSM_IDLE;
}

void mdrv_DPTx_HDCP1X_FSM(struct mtk_hdcp_info *hdcp_info)
{
	static int u8PreMain, u8PreSub;

	if ((u8PreMain != hdcp_info->hdcp1x_info.MainStates)
		|| (hdcp_info->hdcp1x_info.SubStates != u8PreSub)) {

		pr_info("HDCP1.x State(M : S)= (%d, %d)",
			hdcp_info->hdcp1x_info.MainStates,
			hdcp_info->hdcp1x_info.SubStates);
		u8PreMain = hdcp_info->hdcp1x_info.MainStates;
		u8PreSub = hdcp_info->hdcp1x_info.SubStates;
	}

	switch (hdcp_info->hdcp1x_info.MainStates) {
	case HDCP1X_MainState_H2:
		switch (hdcp_info->hdcp1x_info.SubStates) {
		case HDCP1X_SubFSM_IDLE:
			break;
		case HDCP1X_SubFSM_AuthFail:
			tee_hdcp_enableEncrypt(false, HDCP_NONE);
			pr_info("HDCP1.3 Authentication Fail\n");
			hdcp_info->bAuthStatus = AUTH_FAIL;
			hdcp_info->hdcp1x_info.MainStates
					= HDCP1X_MainState_H2;
			hdcp_info->hdcp1x_info.SubStates
					= HDCP1X_SubFSM_IDLE;
			break;

		default:
			pr_err("HDCP A0 Sub Invalid State\n");
			break;
		}

		break;
	case HDCP1X_MainState_A0:
		switch (hdcp_info->hdcp1x_info.SubStates) {
		case HDCP1X_SubFSM_IDLE:
			if (hdcp_info->hdcp1x_info.uRetryCount
				> HDCP1X_REAUNTH_COUNT) {
				pr_info("Too much retry!\n");
				hdcp_info->hdcp1x_info.MainStates
					= HDCP1X_MainState_H2;
				hdcp_info->hdcp1x_info.SubStates
					= HDCP1X_SubFSM_AuthFail;
			} else {
				mdrv_DPTx_HDCP1X_Init(hdcp_info);
				hdcp_info->hdcp1x_info.MainStates
					= HDCP1X_MainState_A0;
				hdcp_info->hdcp1x_info.SubStates
					= HDCP1X_SubFSM_CHECKHDCPCAPABLE;
			}

			break;
		case HDCP1X_SubFSM_CHECKHDCPCAPABLE:
			if (hdcp_info->hdcp1x_info.bEnable) {
				//tee_hdcp1x_setKey(DPTX_HDCP1X_KEY_REAL);
				hdcp_info->hdcp1x_info.uRetryCount++;
				hdcp_info->hdcp1x_info.MainStates
					= HDCP1X_MainState_A1;
				hdcp_info->hdcp1x_info.SubStates
					= HDCP1X_SubFSM_ExchangeKSV;
			} else
				mdrv_DPTx_HDCP1X_StateRst(hdcp_info);
			break;

		default:
			pr_err("HDCP A0 Sub Invalid State\n");
			break;
		}
		break;
	case HDCP1X_MainState_A1:
		switch (hdcp_info->hdcp1x_info.SubStates) {
		case HDCP1X_SubFSM_ExchangeKSV:
			mdrv_DPTx_HDCP1X_WriteAn(hdcp_info);
			if (mdrv_DPTx_HDCP1X_WriteAksv(hdcp_info)) {
				gdwPreTime = getSystemTime();
				hdcp_info->hdcp1x_info.MainStates
					= HDCP1X_MainState_A1;
				hdcp_info->hdcp1x_info.SubStates
					= HDCP1X_SubFSM_VerifyBksv;
			} else
				mdrv_DPTx_HDCP1X_StateRst(hdcp_info);
			break;

		case HDCP1X_SubFSM_VerifyBksv:
			mdrv_DPTx_HDCP1X_ReadSinkBksv(hdcp_info);
			mhal_DPTx_HDCP1X_SetTxRepeater(hdcp_info,
				hdcp_info->hdcp1x_info.bRepeater);

			if (getTimeDiff(gdwPreTime)
				< HDCP1X_BSTATUS_TIMEOUT_CNT) {
				gdwPreTime = getSystemTime();
				if (mdrv_DPTx_HDCP1X_VerifyBksv(hdcp_info)) {
					hdcp_info->hdcp1x_info.MainStates
						= HDCP1X_MainState_A2;
					hdcp_info->hdcp1x_info.SubStates
						= HDCP1X_SubFSM_Computation;
				} else {
					mdrv_DPTx_HDCP1X_StateRst(hdcp_info);
					pr_info("Invalid BKSV!!\n");
				}
			} else
				mdrv_DPTx_HDCP1X_StateRst(hdcp_info);
			break;

		default:
			pr_err("HDCP A1 Sub Invalid State\n");
			break;
		}
		break;

	case HDCP1X_MainState_A2:
		switch (hdcp_info->hdcp1x_info.SubStates) {
		case HDCP1X_SubFSM_Computation:
			tee_calculateLm(hdcp_info->hdcp1x_info.ubBksv);
			mhal_DPTx_HDCP1X_StartCipher(hdcp_info, true);
			hdcp_info->hdcp1x_info.MainStates
				= HDCP1X_MainState_A3;
			hdcp_info->hdcp1x_info.SubStates
				= HDCP1X_SubFSM_CheckR0;
			gdwPreTime = getSystemTime();
			break;

		default:
			pr_err("HDCP A2 Sub Invalid State\n");
			break;
		}
		break;

	case HDCP1X_MainState_A3:
		switch (hdcp_info->hdcp1x_info.SubStates) {
		case HDCP1X_SubFSM_CheckR0:
			//wait 100ms(at least) before check R0
			if (getTimeDiff(gdwPreTime) < HDCP1X_R0_WDT
				&& !hdcp_info->hdcp1x_info.bR0Read) {
				mdelay(10);
				break;
			}

			if (mdrv_DPTx_HDCP1X_CheckR0(hdcp_info)) {
				tee_hdcp_enableEncrypt(true, HDCP_V1);
				hdcp_info->hdcp1x_info.MainStates
					= HDCP1X_MainState_A5;
				hdcp_info->hdcp1x_info.SubStates
					= HDCP1X_SubFSM_IDLE;
			} else
				mdrv_DPTx_HDCP1X_StateRst(hdcp_info);

			break;

		default:
			pr_err("HDCP A3 Sub Invalid State!\n");
			break;
		}
		break;

	case HDCP1X_MainState_A4:
		switch (hdcp_info->hdcp1x_info.SubStates) {
		case HDCP1X_SubFSM_IDLE:
			break;
		case HDCP1X_SubFSM_AuthDone:
			pr_info("HDCP1X: Authentication done!\n");
			hdcp_info->hdcp1x_info.uRetryCount = 0;
			hdcp_info->bAuthStatus = AUTH_PASS;
			hdcp_info->hdcp1x_info.MainStates
						= HDCP1X_MainState_A4;
			hdcp_info->hdcp1x_info.SubStates
						= HDCP1X_SubFSM_IDLE;

			//unmute;
			break;

		default:
			break;
		}
		break;

	case HDCP1X_MainState_A5:
		switch (hdcp_info->hdcp1x_info.SubStates) {
		case HDCP1X_SubFSM_IDLE:
			mdrv_DPTx_HDCP1X_CheckSinkCap(hdcp_info);
			if (hdcp_info->hdcp1x_info.bRepeater) {
				pr_info("HDCP1X:Repeater!\n");
				gdwPreTime = getSystemTime();
				hdcp_info->hdcp1x_info.MainStates
					= HDCP1X_MainState_A6;
				hdcp_info->hdcp1x_info.SubStates
					= HDCP1X_SubFSM_PollingRdyBit;
			} else {
				pr_info("HDCP1X:No Repeater!\n");
				hdcp_info->hdcp1x_info.MainStates
						= HDCP1X_MainState_A4;
				hdcp_info->hdcp1x_info.SubStates
						= HDCP1X_SubFSM_AuthDone;
			}
			break;

		default:
			pr_err("Invalid State!\n");
			break;
		}
		break;

	case HDCP1X_MainState_A6:
		switch (hdcp_info->hdcp1x_info.SubStates) {
		case HDCP1X_SubFSM_PollingRdyBit:
			if (getTimeDiff(gdwPreTime) > HDCP1X_REP_RDY_WDT) {
				mdrv_DPTx_HDCP1X_StateRst(hdcp_info);
				break;
			}

			if (!hdcp_info->hdcp1x_info.bKSV_READY
				&& getTimeDiff(gdwPreTime)
					> HDCP1X_REP_RDY_WDT / 2)
				mdrv_DPTx_HDCP1X_CheckSinkKSVReady(hdcp_info);

			if (hdcp_info->hdcp1x_info.bKSV_READY) {
				mdrv_DPTx_HDCP1X_ReadSinkBinfo(hdcp_info);
				hdcp_info->hdcp1x_info.MainStates
					= HDCP1X_MainState_A7;
				hdcp_info->hdcp1x_info.SubStates
					= HDCP1X_SubFSM_AuthWithRepeater;
				hdcp_info->hdcp1x_info.bKSV_READY = false;
			}
			break;
		default:
			pr_err("Invalid State!\n");
			break;
		}
		break;

	case HDCP1X_MainState_A7:
		switch (hdcp_info->hdcp1x_info.SubStates) {
		case HDCP1X_SubFSM_AuthWithRepeater:
			if (hdcp_info->hdcp1x_info.bMAX_CASCADE ||
				hdcp_info->hdcp1x_info.bMAX_DEVS){
				pr_err("MAX CASCADE or MAX DEVS!\n");
				mdrv_DPTx_HDCP1X_StateRst(hdcp_info);
				break;
			}

			if (mdrv_DPTx_HDCP1X_AuthWithRepeater(hdcp_info)) {
				hdcp_info->hdcp1x_info.MainStates
						= HDCP1X_MainState_A4;
				hdcp_info->hdcp1x_info.SubStates
						= HDCP1X_SubFSM_AuthDone;
			} else
				mdrv_DPTx_HDCP1X_StateRst(hdcp_info);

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

