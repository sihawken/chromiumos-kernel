/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 *
 * Author: Christopher Chen <christopher.chen@mediatek.com>
 *
 */

#ifndef _MTK_IMGSYS_PLAT_H_
#define _MTK_IMGSYS_PLAT_H_

#include <linux/clk.h>

struct clk_bulk_data imgsys_isp71_clks[] = {
	{
		.id = "IMGSYS_CG_IMG_TRAW0",
	},
	{
		.id = "IMGSYS_CG_IMG_TRAW1",
	},
	{
		.id =  "IMGSYS_CG_VCORE_GALS",
	},
	{
		.id = "IMGSYS_CG_IMG_DIP0",
	},
	{
		.id = "IMGSYS_CG_IMG_WPE0",
	},
	{
		.id = "IMGSYS_CG_IMG_WPE1",
	},
	{
		.id = "DIP_CG_IMG_DIP",
	},
	{
		.id = "DIP_NR_DIP_NR",
	},
	{
		.id = "WPE_CG_WPE_EIS",
	},
	{
		.id = "WPE_CG_WPE_TNR",
	},
	{
		.id = "ME_CG_IPE",
	},
	{
		.id = "ME_CG_IPE_TOP",
	},
	{
		.id = "ME_CG",
	},
	{
		.id = "IPE_DHZE_CG",
	},
};

#define MTK_IMGSYS_CLK_NUM	ARRAY_SIZE(imgsys_isp71_clks)

#endif /* _MTK_IMGSYS_PLAT_H_ */
