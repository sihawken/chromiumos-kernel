/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __MTK_HDCP_H__
#define __MTK_HDCP_H__

#include <linux/types.h>
#include <drm/drm_dp_helper.h>

struct HDCP1X_INFO {
	bool bEnable;
	bool bRepeater;
	bool bR0Read;
	bool bKSV_READY;
	bool bMAX_CASCADE;
	bool bMAX_DEVS;
	u8 ubBstatus;
	u8 ubBksv[5];
	u8 ubAksv[5];
	u8 ubV[20];
	u8 ubBinfo[2];
	u8 ubKSVFIFO[5*127];
	u8 ubDEVICE_COUNT;
	u8 uRetryCount;
	int MainStates;
	int SubStates;
};

struct HDCP2_INFO {
	bool bEnable;
	bool bRepeater;
	bool bReadcertrx;
	bool bReadHprime;
	bool bReadPairing;
	bool bReadLprime;
	bool bksExchangeDone;
	bool bReadVprime;
	u8 uRetryCount;
	u8 uDeviceCount;
	u8 uStreamIDType;
};

struct mtk_hdcp_info {
	u8 bAuthStatus;
	struct drm_dp_aux *aux;
	struct regmap *regs;
	struct HDCP1X_INFO hdcp1x_info;
	struct HDCP2_INFO hdcp2_info;
};

enum HDCP_RESULT {
	AUTH_ZERO = 0,
	AUTH_INIT = 1,
	AUTH_PASS = 2,
	AUTH_FAIL = 3,
};

#endif

