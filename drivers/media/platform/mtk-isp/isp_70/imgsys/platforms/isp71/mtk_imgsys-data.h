/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 *
 * Author: Frederic Chen <frederic.chen@mediatek.com>
 *         Holmes Chiou <holmes.chiou@mediatek.com>
 *
 */

#ifndef _MTK_IMGSYS_DATA_H_
#define _MTK_IMGSYS_DATA_H_

#include "mtk_imgsys-modops.h"
#include "mtk_imgsys-of.h"
#include "mtk_imgsys-plat.h"
#include "mtk_imgsys_v4l2_vnode.h"

void init_imgsys_pipeline(const struct cust_data *data);

/* imgsys_data is a keyword, please don't rename */
const struct cust_data imgsys_data = {
	.clks = imgsys_isp71_clks,
	.clk_num = MTK_IMGSYS_CLK_NUM,
	.module_pipes = module_pipe,
	.mod_num = MTK_IMGSYS_MODULE_VNUM,
	.pipe_settings = pipe_settings,
	.pipe_num = ARRAY_SIZE(pipe_settings),
	.imgsys_modules = imgsys_isp7_modules,
};
#endif /* _MTK_IMGSYS_DATA_H_ */

