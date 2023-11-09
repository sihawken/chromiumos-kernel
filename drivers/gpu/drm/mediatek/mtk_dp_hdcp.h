/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019-2023 MediaTek Inc.
 */

#ifndef _MTK_DP_HDCP_H_
#define _MTK_DP_HDCP_H_

#include <linux/types.h>
#include <drm/display/drm_dp_helper.h>
#include <linux/sched/clock.h>

struct HDCP1X_INFO {
	bool enable;
	bool repeater;
	bool R0_read;
	bool ksv_ready;
	bool MAX_CASCADE;
	bool MAX_DEVS;
	u8 b_status;
	u8 b_ksv[5];
	u8 a_ksv[5];
	u8 v[20];
	u8 b_info[2];
	u8 KSVFIFO[5 * 127];
	u8 DEVICE_COUNT;
	u8 retry_count;
	int main_states;
	int sub_states;
};

struct HDCP2_INFO {
	bool enable;
	bool repeater;
	bool read_certrx;
	bool read_H_prime;
	bool read_pairing;
	bool read_L_prime;
	bool ks_exchange_done;
	bool read_V_prime;
	u8 retry_count;
	u8 device_count;
	u8 stream_ID_type;
};

struct mtk_hdcp_info {
	u8 auth_status;
	unsigned int hdcp_content_type;
	unsigned int content_protection;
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

#endif /* _MTK_DP_HDCP_H_ */
