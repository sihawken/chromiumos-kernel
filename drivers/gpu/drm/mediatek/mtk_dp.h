/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019-2023 MediaTek Inc.
 */

#ifndef _MTK_DP_H_
#define _MTK_DP_H_

#include "mtk_dp_hdcp.h"

void mtk_dp_update_protection_status(struct mtk_hdcp_info *hdcp_info, bool protect);

void mtk_dp_re_authentication(struct mtk_hdcp_info *hdcp_info);

#endif /* _MTK_DP_H_ */
