/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __MTK_DISP_MERGE_H__
#define __MTK_DISP_MERGE_H__

enum mtk_merge_mode {
	MTK_DISP_MERGE_10_10_1PI_2PO_BUF_MODE = 6,
	MTK_DISP_MERGE_10_10_2PI_2PO_BUF_MODE = 8,
	MTK_DISP_MERGE_11_10_1PI_2PO_MERGE = 18,
};

struct mtk_disp_merge_config {
	enum mtk_merge_mode mode;
	unsigned int in_w[2];
	unsigned int out_w[2];
	unsigned int in_h;
};

#endif // __MTK_DISP_MERGE_H__

