/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2022 MediaTek Inc.
 */

#ifndef __DRV_CLK_MTK_RESET_H
#define __DRV_CLK_MTK_RESET_H

#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/reset-controller.h>
#include <linux/types.h>

struct mtk_clk_rst_data {
	struct reset_controller_dev rcdev;
	struct regmap *regmap;
	bool supported;
	u8 version;
	u32 reg_num;
	u16 reg_ofs;
};

enum mtk_reset_version {
	MTK_RST_V1 = 0,
	MTK_RST_V2,
	MTK_RST_MAX,
};

int mtk_clk_register_rst_ctrl(struct device_node *np,
			      struct mtk_clk_rst_data *clk_rst);
int mtk_clk_unregister_rst_ctrl(struct mtk_clk_rst_data *clk_rst);

#endif /* __DRV_CLK_MTK_RESET_H */
