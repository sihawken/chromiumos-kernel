// SPDX-License-Identifier: (GPL-2.0-only OR BSD-3-Clause)
//
// This file is provided under a dual BSD/GPLv2 license.  When using or
// redistributing this file, you may do so under either license.
//
// Copyright(c) 2023 Intel Corporation. All rights reserved.
//
// Author: Brent Lu <brent.lu@intel.com>
//
// DAI clock layer to support explicit clock control in machine driver.
//

#include <linux/clk-provider.h>
#include <linux/clkdev.h>
#include <sound/sof/dai.h>
#include "../sof-priv.h"
#include "shim.h"


struct hda_dai_clk_data {
	struct clk_hw hw;
	struct snd_sof_dev *sdev;
	int clk_id;
};

#define to_clk_data(_hw) container_of(_hw, struct hda_dai_clk_data, hw)

static int hda_dai_clk_req(struct snd_sof_dev *sdev,
			   struct hda_dai_clk_data *clk_data, int enable)
{
	struct sof_ipc_pm_clk_req clk_req;
	struct sof_ipc_reply reply;
	int ret;

	memset(&clk_req, 0, sizeof(clk_req));

	/* set IPC DAI clock control */
	clk_req.hdr.size = sizeof(clk_req);
	clk_req.hdr.cmd = SOF_IPC_GLB_DAI_MSG | SOF_IPC_PM_CLK_REQ;

	clk_req.clk_id = clk_data->clk_id;
	clk_req.clk_en = enable ? 1 : 0;

	dev_dbg(sdev->dev, "clkreq: %s %s, clk_id 0x%x\n",
		clk_req.clk_en ? "enable" : "disable", clk_data->hw.init->name,
		clk_req.clk_id);

	/* send IPC to the DSP */
	ret = sof_ipc_tx_message(sdev->ipc, clk_req.hdr.cmd, &clk_req,
				 clk_req.hdr.size, &reply, sizeof(reply));
	if (ret < 0) {
		dev_err(sdev->dev, "failed to control DAI clock %d\n",
			clk_req.clk_id);
		return ret;
	}

	return 0;
}

static int hda_dai_clk_prepare(struct clk_hw *hw)
{
	struct hda_dai_clk_data *clk_data = to_clk_data(hw);

	return hda_dai_clk_req(clk_data->sdev, clk_data, 1);
}

static void hda_dai_clk_unprepare(struct clk_hw *hw)
{
	struct hda_dai_clk_data *clk_data = to_clk_data(hw);

	hda_dai_clk_req(clk_data->sdev, clk_data, 0);
}

static const struct clk_ops hda_dai_clk_ops = {
	.prepare = hda_dai_clk_prepare,
	.unprepare = hda_dai_clk_unprepare,
};

int hda_register_dai_clocks(struct snd_sof_dev *sdev)
{
	struct snd_sof_pdata *pdata = sdev->pdata;
	const struct sof_dev_desc *desc = pdata->desc;
	const struct sof_intel_dsp_desc *chip =
		(const struct sof_intel_dsp_desc *)desc->chip_info;
	struct device *dev = sdev->dev;
	struct hda_dai_clk_data *clk_data;
	struct clk_hw *hw;
	char *clk_name;
	int i, j, ret;

	for (i = 0; i < chip->ssp_count; i++) {
		for (j = 0; j < SOF_DAI_INTEL_CLK_NUM; j++) {
			struct clk_init_data init = {};
			char prefix;

			clk_data = devm_kzalloc(dev, sizeof(*clk_data), GFP_KERNEL);
			if (!clk_data)
				return -ENOMEM;

			switch (j) {
			case SOF_DAI_INTEL_CLK_MCLK:
				prefix = 'm';
				break;
			case SOF_DAI_INTEL_CLK_BCLK:
				prefix = 'b';
				break;
			default:
				return -EINVAL;
			}

			clk_name = devm_kasprintf(dev, GFP_KERNEL, "ssp%d_%cclk",
						  i, prefix);
			if (!clk_name)
				return -ENOMEM;

			clk_data->sdev = sdev;
			clk_data->clk_id = i << SOF_DAI_INTEL_DAI_INDEX_SHIFT;
			clk_data->clk_id |= j << SOF_DAI_INTEL_CLK_SHIFT;

			init.name = clk_name;
			init.ops = &hda_dai_clk_ops;
			init.flags = 0; /* rate change not supported */
			init.parent_names = NULL;
			init.num_parents = 0;

			hw = &clk_data->hw;
			hw->init = &init;

			ret = devm_clk_hw_register(dev, hw);
			if (ret) {
				dev_err(dev, "failed to register clk %s, ret %d\n",
					init.name, ret);
				return ret;
			}

			if (dev->of_node)
				ret = devm_of_clk_add_hw_provider(dev,
								  of_clk_hw_simple_get,
								  hw);
			else
				ret = devm_clk_hw_register_clkdev(dev, hw,
								  init.name,
								  dev_name(dev));

			if (ret) {
				dev_err(dev, "failed to register clkdev %s, ret %d\n",
					init.name, ret);
				return ret;
			}

			dev_dbg(dev, "clkreg: register %s, clk_id 0x%x\n",
				clk_data->hw.init->name, clk_data->clk_id);
		}
	}

	return 0;
}

