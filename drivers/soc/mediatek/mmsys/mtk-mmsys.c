// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2014 MediaTek Inc.
 * Author: James Liao <jamesjj.liao@mediatek.com>
 */

#include <linux/device.h>
#include <linux/io.h>
#include <linux/of_device.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/soc/mediatek/mtk-mmsys.h>
#include <linux/soc/mediatek/mtk-cmdq.h>

#include "mt8192-mmsys.h"

struct mtk_mmsys_driver_data {
	const char *clk_driver;
	const struct mtk_mmsys_conn_funcs *funcs;
	const unsigned int *mdp_isp_ctrl;
	const u32 *mdp_mmsys_configs;
	const unsigned int mdp_num_mmsys_configs;
	bool vppsys;
	bool has_gce_client_reg;
};

struct mtk_mmsys {
	void __iomem *regs;
	const struct mtk_mmsys_driver_data *data;
	struct cmdq_client_reg cmdq_base;
	phys_addr_t addr;
};

static const struct mtk_mmsys_driver_data mt2701_mmsys_driver_data = {
	.clk_driver = "clk-mt2701-mm",
	.funcs = &mt2701_mmsys_funcs,
};

static const struct mtk_mmsys_driver_data mt2712_mmsys_driver_data = {
	.clk_driver = "clk-mt2712-mm",
	.funcs = &mt2701_mmsys_funcs,
};

static const struct mtk_mmsys_driver_data mt6779_mmsys_driver_data = {
	.clk_driver = "clk-mt6779-mm",
	.funcs = &mt2701_mmsys_funcs,
};

static const struct mtk_mmsys_driver_data mt6797_mmsys_driver_data = {
	.clk_driver = "clk-mt6797-mm",
	.funcs = &mt2701_mmsys_funcs,
};

static const struct mtk_mmsys_driver_data mt8173_mmsys_driver_data = {
	.clk_driver = "clk-mt8173-mm",
	.funcs = &mt2701_mmsys_funcs,
};

static const struct mtk_mmsys_driver_data mt8183_mmsys_driver_data = {
	.clk_driver = "clk-mt8183-mm",
	.funcs = &mt8183_mmsys_funcs,
};

static const struct mtk_mmsys_driver_data mt8192_mmsys_driver_data = {
	.clk_driver = "clk-mt8192-mm",
	.funcs = &mt8192_mmsys_funcs,
};

static const struct mtk_mmsys_driver_data mt8192_mdpsys_driver_data = {
	.clk_driver = "clk-mt8192-mdp",
	.funcs = &mt8192_mmsys_funcs,
	.mdp_isp_ctrl = mmsys_mt8192_mdp_isp_ctrl_table,
	.has_gce_client_reg = true,
};

void mtk_mmsys_ddp_connect(struct device *dev,
			   enum mtk_ddp_comp_id cur,
			   enum mtk_ddp_comp_id next)
{
	struct mtk_mmsys *mmsys = dev_get_drvdata(dev);
	const struct mtk_mmsys_conn_funcs *funcs = mmsys->data->funcs;

	if (!funcs)
		return;

	if (funcs->mout_en)
		funcs->mout_en(mmsys->regs, cur, next, true);

	if (funcs->sout_sel)
		funcs->sout_sel(mmsys->regs, cur, next);

	if (funcs->sel_in)
		funcs->sel_in(mmsys->regs, cur, next, true);

	if (funcs->ovl_mout_en)
		funcs->ovl_mout_en(mmsys->regs, cur, next, true);
}
EXPORT_SYMBOL_GPL(mtk_mmsys_ddp_connect);

void mtk_mmsys_ddp_disconnect(struct device *dev,
			      enum mtk_ddp_comp_id cur,
			      enum mtk_ddp_comp_id next)
{
	struct mtk_mmsys *mmsys = dev_get_drvdata(dev);
	const struct mtk_mmsys_conn_funcs *funcs = mmsys->data->funcs;

	if (!funcs)
		return;

	if (funcs->mout_en)
		funcs->mout_en(mmsys->regs, cur, next, false);

	if (funcs->sel_in)
		funcs->sel_in(mmsys->regs, cur, next, false);

	if (funcs->ovl_mout_en)
		funcs->ovl_mout_en(mmsys->regs, cur, next, false);
}
EXPORT_SYMBOL_GPL(mtk_mmsys_ddp_disconnect);

void mtk_mmsys_mdp_isp_ctrl(struct device *dev, struct mmsys_cmdq_cmd *cmd,
			    enum mtk_mdp_comp_id id)
{
	struct mtk_mmsys *mmsys = dev_get_drvdata(dev);
	const unsigned int *isp_ctrl = mmsys->data->mdp_isp_ctrl;
	u32 offset;

	/* Direct link */
	if (id == MDP_COMP_CAMIN) {
		/* Reset MDP_DL_ASYNC_TX */
		if (isp_ctrl[ISP_REG_MMSYS_SW0_RST_B]) {
			offset = isp_ctrl[ISP_REG_MMSYS_SW0_RST_B];
			MM_REG_WRITE_MASK(cmd, mmsys->cmdq_base.subsys, mmsys->addr,
					    offset, 0x0,
					    isp_ctrl[ISP_BIT_MDP_DL_ASYNC_TX]);
			MM_REG_WRITE_MASK(cmd, mmsys->cmdq_base.subsys, mmsys->addr, offset,
					    isp_ctrl[ISP_BIT_MDP_DL_ASYNC_TX],
					    isp_ctrl[ISP_BIT_MDP_DL_ASYNC_TX]);
		}

		/* Reset MDP_DL_ASYNC_RX */
		if (isp_ctrl[ISP_REG_MMSYS_SW1_RST_B]) {
			offset = isp_ctrl[ISP_REG_MMSYS_SW1_RST_B];
			MM_REG_WRITE_MASK(cmd, mmsys->cmdq_base.subsys, mmsys->addr,
					    offset, 0x0,
					    isp_ctrl[ISP_BIT_MDP_DL_ASYNC_RX]);
			MM_REG_WRITE_MASK(cmd, mmsys->cmdq_base.subsys, mmsys->addr,
						offset,
					    isp_ctrl[ISP_BIT_MDP_DL_ASYNC_RX],
					    isp_ctrl[ISP_BIT_MDP_DL_ASYNC_RX]);
		}

		/* Enable sof mode */
		if (isp_ctrl[ISP_REG_ISP_RELAY_CFG_WD]) {
			offset = isp_ctrl[ISP_REG_ISP_RELAY_CFG_WD];
			MM_REG_WRITE_MASK(cmd, mmsys->cmdq_base.subsys, mmsys->addr,
					    offset, 0x0,
					    isp_ctrl[ISP_BIT_NO_SOF_MODE]);
		}
	}

	if (id == MDP_COMP_CAMIN2) {
		/* Reset MDP_DL_ASYNC2_TX */
		if (isp_ctrl[ISP_REG_MMSYS_SW0_RST_B]) {
			offset = isp_ctrl[ISP_REG_MMSYS_SW0_RST_B];
			MM_REG_WRITE_MASK(cmd, mmsys->cmdq_base.subsys, mmsys->addr,
					    offset, 0x0,
					    isp_ctrl[ISP_BIT_MDP_DL_ASYNC_TX2]);
			MM_REG_WRITE_MASK(cmd, mmsys->cmdq_base.subsys, mmsys->addr, offset,
					    isp_ctrl[ISP_BIT_MDP_DL_ASYNC_TX2],
					    isp_ctrl[ISP_BIT_MDP_DL_ASYNC_TX2]);
		}

		/* Reset MDP_DL_ASYNC2_RX */
		if (isp_ctrl[ISP_REG_MMSYS_SW1_RST_B]) {
			offset = isp_ctrl[ISP_REG_MMSYS_SW1_RST_B];
			MM_REG_WRITE_MASK(cmd, mmsys->cmdq_base.subsys, mmsys->addr,
					    offset, 0x0,
					    isp_ctrl[ISP_BIT_MDP_DL_ASYNC_RX2]);
			MM_REG_WRITE_MASK(cmd, mmsys->cmdq_base.subsys, mmsys->addr,
					    offset, isp_ctrl[ISP_BIT_MDP_DL_ASYNC_RX2],
					    isp_ctrl[ISP_BIT_MDP_DL_ASYNC_RX2]);
		}

		/* Enable sof mode */
		if (isp_ctrl[ISP_REG_IPU_RELAY_CFG_WD]) {
			offset = isp_ctrl[ISP_REG_IPU_RELAY_CFG_WD];
			MM_REG_WRITE_MASK(cmd, mmsys->cmdq_base.subsys, mmsys->addr,
					    offset, 0x0,
					    isp_ctrl[ISP_BIT_NO_SOF_MODE]);
		}
	}
}
EXPORT_SYMBOL_GPL(mtk_mmsys_mdp_isp_ctrl);

void mtk_mmsys_mdp_camin_ctrl(struct device *dev, struct mmsys_cmdq_cmd *cmd,
			      enum mtk_mdp_comp_id id, u32 camin_w, u32 camin_h)
{
	struct mtk_mmsys *mmsys = dev_get_drvdata(dev);
	const unsigned int *isp_ctrl = mmsys->data->mdp_isp_ctrl;
	u32 offset;

	/* Config for direct link */
	if (id == MDP_COMP_CAMIN) {
		if (isp_ctrl[ISP_REG_MDP_ASYNC_CFG_WD]) {
			offset = isp_ctrl[ISP_REG_MDP_ASYNC_CFG_WD];
			MM_REG_WRITE_MASK(cmd, mmsys->cmdq_base.subsys, mmsys->addr,
					    offset, (camin_h << 16) + camin_w,
					    0x3FFF3FFF);
		}

		if (isp_ctrl[ISP_REG_ISP_RELAY_CFG_WD]) {
			offset = isp_ctrl[ISP_REG_ISP_RELAY_CFG_WD];
			MM_REG_WRITE_MASK(cmd, mmsys->cmdq_base.subsys, mmsys->addr,
					    offset, (camin_h << 16) + camin_w,
					    0x3FFF3FFF);
		}
	}
	if (id == MDP_COMP_CAMIN2) {
		if (isp_ctrl[ISP_REG_MDP_ASYNC_IPU_CFG_WD]) {
			offset = isp_ctrl[ISP_REG_MDP_ASYNC_IPU_CFG_WD];
			MM_REG_WRITE_MASK(cmd, mmsys->cmdq_base.subsys, mmsys->addr,
					    offset, (camin_h << 16) + camin_w,
					    0x3FFF3FFF);
		}
		if (isp_ctrl[ISP_REG_IPU_RELAY_CFG_WD]) {
			offset = isp_ctrl[ISP_REG_IPU_RELAY_CFG_WD];
			MM_REG_WRITE_MASK(cmd, mmsys->cmdq_base.subsys, mmsys->addr,
					    offset, (camin_h << 16) + camin_w,
					    0x3FFF3FFF);
		}
	}
}
EXPORT_SYMBOL_GPL(mtk_mmsys_mdp_camin_ctrl);

void mtk_mmsys_mdp_write_config(struct device *dev,
			 struct mmsys_cmdq_cmd *cmd,
			 u32 alias_id, u32 value, u32 mask)
{
	struct mtk_mmsys *mmsys = dev_get_drvdata(dev);
	const u32 *configs = mmsys->data->mdp_mmsys_configs;

	MM_REG_WRITE_MASK(cmd, mmsys->cmdq_base.subsys, mmsys->addr,
			  configs[alias_id], value, mask);
}
EXPORT_SYMBOL_GPL(mtk_mmsys_mdp_write_config);

void mtk_mmsys_write_reg_by_cmdq(struct device *dev,
			 struct mmsys_cmdq_cmd *cmd,
			 u32 offset, u32 value, u32 mask)
{
	struct mtk_mmsys *mmsys = dev_get_drvdata(dev);

	MM_REG_WRITE_MASK(cmd, mmsys->cmdq_base.subsys, mmsys->addr,
			  offset, value, mask);
}
EXPORT_SYMBOL_GPL(mtk_mmsys_write_reg_by_cmdq);

static int mtk_mmsys_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct platform_device *clks;
	struct platform_device *drm;
	struct mtk_mmsys *mmsys;
	struct resource res;
	int ret;

	mmsys = devm_kzalloc(dev, sizeof(*mmsys), GFP_KERNEL);
	if (!mmsys)
		return -ENOMEM;

	mmsys->regs = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(mmsys->regs)) {
		ret = PTR_ERR(mmsys->regs);
		dev_err(dev, "Failed to ioremap mmsys registers: %d\n", ret);
		return ret;
	}

	mmsys->data = of_device_get_match_data(&pdev->dev);
	platform_set_drvdata(pdev, mmsys);

	if (of_address_to_resource(dev->of_node, 0, &res) < 0)
		mmsys->addr = 0L;
	else
		mmsys->addr = res.start;

	if (mmsys->data->has_gce_client_reg) {
		ret = cmdq_dev_get_client_reg(dev, &mmsys->cmdq_base, 0);
		if (ret) {
			dev_err(dev, "No mediatek,gce-client-reg!\n");
			return ret;
		}
	}

	clks = platform_device_register_data(&pdev->dev, mmsys->data->clk_driver,
					     PLATFORM_DEVID_AUTO, NULL, 0);
	if (IS_ERR(clks))
		return PTR_ERR(clks);

	drm = platform_device_register_data(&pdev->dev, "mediatek-drm",
					    PLATFORM_DEVID_AUTO, NULL, 0);
	if (IS_ERR(drm)) {
		platform_device_unregister(clks);
		return PTR_ERR(drm);
	}

	return 0;
}

static const struct of_device_id of_match_mtk_mmsys[] = {
	{
		.compatible = "mediatek,mt2701-mmsys",
		.data = &mt2701_mmsys_driver_data,
	},
	{
		.compatible = "mediatek,mt2712-mmsys",
		.data = &mt2712_mmsys_driver_data,
	},
	{
		.compatible = "mediatek,mt6779-mmsys",
		.data = &mt6779_mmsys_driver_data,
	},
	{
		.compatible = "mediatek,mt6797-mmsys",
		.data = &mt6797_mmsys_driver_data,
	},
	{
		.compatible = "mediatek,mt8173-mmsys",
		.data = &mt8173_mmsys_driver_data,
	},
	{
		.compatible = "mediatek,mt8183-mmsys",
		.data = &mt8183_mmsys_driver_data,
	},
	{
		.compatible = "mediatek,mt8192-mmsys",
		.data = &mt8192_mmsys_driver_data,
	},
	{
		.compatible = "mediatek,mt8192-mdpsys",
		.data = &mt8192_mdpsys_driver_data,
	},
	{ }
};

static struct platform_driver mtk_mmsys_drv = {
	.driver = {
		.name = "mtk-mmsys",
		.of_match_table = of_match_mtk_mmsys,
	},
	.probe = mtk_mmsys_probe,
};

builtin_platform_driver(mtk_mmsys_drv);
