/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Frederic Chen <frederic.chen@mediatek.com>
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

#ifndef __MTK_DIP_CTRL_H__
#define __MTK_DIP_CTRL_H__

#include <media/v4l2-ctrls.h>

#define V4L2_CID_PRIVATE_UT_NUM  (V4L2_CID_USER_BASE | 0x1001)
#define V4L2_CID_PRIVATE_SET_CTX_MODE_NUM \
	(V4L2_CID_PRIVATE_UT_NUM + 1)
#define V4L2_CID_PRIVATE_SET_BUFFER_USAGE \
	(V4L2_CID_PRIVATE_UT_NUM + 2)
#define V4L2_CID_MTK_DIP_MAX 100

#define MTK_DIP_COMMON_UTIL_UT_OPEN (0)
#define MTK_DIP_COMMON_UTIL_UT_CLOSE (1)
#define MTK_DIP_COMMON_UTIL_UT_START (2)
#define MTK_DIP_COMMON_UTIL_UT_STREAMON (3)
#define MTK_DIP_COMMON_UTIL_UT_STREAMOFF (4)

enum mtk_dip_v4l2_buffer_usage {
		MTK_DIP_V4l2_BUF_USAGE_DEFAULT = 0,
		MTK_DIP_V4l2_BUF_USAGE_FD,
		MTK_DIP_V4l2_BUF_USAGE_POSTPROC,
		MTK_DIP_V4l2_BUF_USAGE_NONE,
};

int mtk_dip_ctrl_init(struct mtk_dip_ctx *ctx);

#endif /*__MTK_DIP_CTRL_H__*/
