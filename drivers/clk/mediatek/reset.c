// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2014 MediaTek Inc.
 */

#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/reset-controller.h>
#include <linux/slab.h>

#include "clk-mtk.h"

static int mtk_reset_assert_v1(struct reset_controller_dev *rcdev,
			       unsigned long id)
{
	struct mtk_clk_rst_data *data = container_of(rcdev,
						     struct mtk_clk_rst_data, rcdev);

	return regmap_update_bits(data->regmap,
				  data->reg_ofs + ((id / 32) << 2),
				  BIT(id % 32), ~0);
}

static int mtk_reset_deassert_v1(struct reset_controller_dev *rcdev,
				 unsigned long id)
{
	struct mtk_clk_rst_data *data = container_of(rcdev,
						     struct mtk_clk_rst_data, rcdev);

	return regmap_update_bits(data->regmap,
				  data->reg_ofs + ((id / 32) << 2),
				  BIT(id % 32), 0);
}

static int mtk_reset_assert_v2(struct reset_controller_dev *rcdev,
			       unsigned long id)
{
	struct mtk_clk_rst_data *data = container_of(rcdev,
						     struct mtk_clk_rst_data, rcdev);

	return regmap_write(data->regmap,
			    data->reg_ofs + ((id / 32) << 4),
			    BIT(id % 32));
}

static int mtk_reset_deassert_v2(struct reset_controller_dev *rcdev,
				 unsigned long id)
{
	struct mtk_clk_rst_data *data = container_of(rcdev,
						     struct mtk_clk_rst_data, rcdev);

	return regmap_write(data->regmap,
			    data->reg_ofs + ((id / 32) << 4) + 0x4,
			    BIT(id % 32));
}

static int mtk_reset_v1(struct reset_controller_dev *rcdev,
			unsigned long id)
{
	int ret;

	ret = mtk_reset_assert_v1(rcdev, id);
	if (ret)
		return ret;

	return mtk_reset_deassert_v1(rcdev, id);
}

static int mtk_reset_v2(struct reset_controller_dev *rcdev,
			unsigned long id)
{
	int ret;

	ret = mtk_reset_assert_v2(rcdev, id);
	if (ret)
		return ret;
	return mtk_reset_deassert_v2(rcdev, id);
}

static const struct reset_control_ops mtk_reset_ops_v1 = {
	.assert = mtk_reset_assert_v1,
	.deassert = mtk_reset_deassert_v1,
	.reset = mtk_reset_v1,
};

static const struct reset_control_ops mtk_reset_ops_v2 = {
	.assert = mtk_reset_assert_v2,
	.deassert = mtk_reset_deassert_v2,
	.reset = mtk_reset_v2,
};

static const struct reset_control_ops *rst_op[MTK_RST_MAX] = {
	[MTK_RST_V1] = &mtk_reset_ops_v1,
	[MTK_RST_V2] = &mtk_reset_ops_v2,
};

int mtk_clk_register_rst_ctrl(struct device_node *np,
			      struct mtk_clk_rst_data *clk_rst)
{
	struct regmap *regmap;
	int ret;

	if (!clk_rst) {
		pr_err("mtk clock reset data is NULL\n");
		return -EINVAL;
	}

	if (clk_rst->version >= MTK_RST_MAX) {
		pr_err("Error version number: %d\n", clk_rst->version);
		return -EINVAL;
	}

	regmap = device_node_to_regmap(np);
	if (IS_ERR(regmap)) {
		pr_err("Cannot find regmap for %pOF: %pe\n", np, regmap);
		return -EINVAL;
	}

	clk_rst->regmap = regmap;
	clk_rst->rcdev.owner = THIS_MODULE;
	clk_rst->rcdev.nr_resets = clk_rst->reg_num * 32;
	clk_rst->rcdev.ops = rst_op[clk_rst->version];
	clk_rst->rcdev.of_node = np;

	ret = reset_controller_register(&clk_rst->rcdev);
	if (ret) {
		pr_err("could not register reset controller: %d\n", ret);
		return -EINVAL;
	}

	return 0;
}

int mtk_clk_unregister_rst_ctrl(struct mtk_clk_rst_data *clk_rst)
{
	if (!clk_rst)
		return -EINVAL;

	reset_controller_register(&clk_rst->rcdev);

	return 0;
}

MODULE_LICENSE("GPL");
