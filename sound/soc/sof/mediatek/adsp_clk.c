// SPDX-License-Identifier: GPL-2.0

/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/pm_runtime.h>
#include <linux/clk.h>
#include "adsp_clk.h"
#include "adsp_helper.h"

struct clk *clk_handle[ADSP_CLK_NUM];

int platform_parse_clock(struct device *dev)
{
	clk_handle[CLK_TOP_DSP_SEL] = devm_clk_get(dev, "dsp_sel");
	if (IS_ERR(clk_handle[CLK_TOP_DSP_SEL])) {
		dev_info(dev, "clk_get(\"dsp_sel\") failed\n");
		return PTR_ERR(clk_handle[CLK_TOP_DSP_SEL]);
	}

	clk_handle[CLK_TOP_CLK26M] = devm_clk_get(dev, "clk26m_ck");
	if (IS_ERR(clk_handle[CLK_TOP_CLK26M])) {
		dev_info(dev, "clk_get(\"clk26m_ck\") failed\n");
		return PTR_ERR(clk_handle[CLK_TOP_CLK26M]);
	}

	clk_handle[CLK_TOP_AUDIO_LOCAL_BUS_SEL] = devm_clk_get(dev, "audio_local_bus");
	if (IS_ERR(clk_handle[CLK_TOP_AUDIO_LOCAL_BUS_SEL])) {
		dev_info(dev, "clk_get(\"audio_local_bus\") failed\n");
		return PTR_ERR(clk_handle[CLK_TOP_AUDIO_LOCAL_BUS_SEL]);
	}

	clk_handle[CLK_TOP_MAINPLL_D7_D2] = devm_clk_get(dev, "mainpll_d7_d2");
	if (IS_ERR(clk_handle[CLK_TOP_MAINPLL_D7_D2])) {
		dev_info(dev, "clk_get(\"mainpll_d7_d2\") failed\n");
		return PTR_ERR(clk_handle[CLK_TOP_MAINPLL_D7_D2]);
	}

	clk_handle[CLK_SCP_ADSP_AUDIODSP] = devm_clk_get(dev, "scp_adsp_audiodsp");
	if (IS_ERR(clk_handle[CLK_SCP_ADSP_AUDIODSP])) {
		dev_info(dev, "clk_get(\"scp_adsp_audiodsp\") failed\n");
		return PTR_ERR(clk_handle[CLK_SCP_ADSP_AUDIODSP]);
	}

	clk_handle[CLK_TOP_AUDIO_H_SEL] = devm_clk_get(dev, "audio_h_sel");
	if (IS_ERR(clk_handle[CLK_TOP_AUDIO_H_SEL])) {
		dev_info(dev, "clk_get(\"audio_h_sel\") failed\n");
		return PTR_ERR(clk_handle[CLK_TOP_AUDIO_H_SEL]);
	}

	return 0;
}

int adsp_enable_clock(struct device *dev)
{
	int ret = 0;

	ret = clk_prepare_enable(clk_handle[CLK_TOP_MAINPLL_D7_D2]);
	if (ret) {
		dev_info(dev, "%s clk_prepare_enable(mainpll_d7_d2) fail %d\n",
		       __func__, ret);
		return ret;
	}

	ret = clk_prepare_enable(clk_handle[CLK_TOP_DSP_SEL]);
	if (ret) {
		dev_info(dev, "%s clk_prepare_enable(dsp_sel) fail %d\n",
		       __func__, ret);
		return ret;
	}

	ret = clk_prepare_enable(clk_handle[CLK_TOP_AUDIO_LOCAL_BUS_SEL]);
	if (ret) {
		dev_info(dev, "%s clk_prepare_enable(audio_local_bus) fail %d\n",
		       __func__, ret);
		return ret;
	}

	ret = clk_prepare_enable(clk_handle[CLK_SCP_ADSP_AUDIODSP]);
	if (ret) {
		dev_info(dev, "%s clk_prepare_enable(scp_adsp_audiodsp) fail %d\n",
		       __func__, ret);
		return ret;
	}

	ret = clk_prepare_enable(clk_handle[CLK_TOP_AUDIO_H_SEL]);
	if (ret) {
		dev_info(dev, "%s clk_prepare_enable(audio_h_sel) fail %d\n",
		       __func__, ret);
		return ret;
	}

	return ret;
}

void adsp_disable_clock(struct device *dev)
{
	clk_disable_unprepare(clk_handle[CLK_TOP_AUDIO_H_SEL]);
	clk_disable_unprepare(clk_handle[CLK_SCP_ADSP_AUDIODSP]);
	clk_disable_unprepare(clk_handle[CLK_TOP_AUDIO_LOCAL_BUS_SEL]);
	clk_disable_unprepare(clk_handle[CLK_TOP_DSP_SEL]);
	clk_disable_unprepare(clk_handle[CLK_TOP_MAINPLL_D7_D2]);
}

int adsp_default_clk_init(struct device *dev, int enable)
{
	int ret = 0;

	dev_info(dev, "%s: %s\n", __func__, enable ? "on" : "off");

	if (enable) {
		ret = clk_set_parent(clk_handle[CLK_TOP_DSP_SEL],
					     clk_handle[CLK_TOP_CLK26M]);
		if (ret) {
			dev_info(dev, "failed to set dsp_sel to clk26m: %d\n", ret);
			goto TAIL;
		}

		ret = clk_set_parent(clk_handle[CLK_TOP_AUDIO_LOCAL_BUS_SEL],
					     clk_handle[CLK_TOP_MAINPLL_D7_D2]);
		if (ret) {
			dev_info(dev, "failed to set audio_local_bus to mainpll_d7_d2: %d\n", ret);
			goto TAIL;
		}

		ret = adsp_enable_clock(dev);
		if (ret) {
			dev_info(dev, "failed to adsp_enable_clock: %d\n", ret);
			goto TAIL;
		}
	} else {
		adsp_disable_clock(dev);
	}

TAIL:
	return ret;
}

void adsp_pm_register_early(struct device *dev)
{
	pm_runtime_enable(dev);
}

void adsp_pm_unregister_last(struct device *dev)
{
	pm_runtime_disable(dev);
}

int adsp_power_enable(struct device *dev)
{
	return pm_runtime_get_sync(dev);
}

int adsp_power_disable(struct device *dev)
{
	return pm_runtime_put_sync(dev);
}

