// SPDX-License-Identifier: GPL-2.0

/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/pm_runtime.h>
#include <linux/clk.h>
#include "adsp_clk.h"
#include "adsp_helper.h"

struct clk *clk_handle[ADSP_CLK_NUM];

/*
enum ADSP_CLK_ID {
	CLK_SCP_ADSP_AUDIODSP,
	CLK_TOP_ADSP_SEL,
	CLK_TOP_CLK26M,
	CLK_TOP_ADSPLL,
	CLK_TOP_SCP_SELL,
	ADSP_CLK_NUM
};
*/

int platform_parse_clock(struct device *dev)
{
	clk_handle[CLK_SCP_ADSP_AUDIODSP] = devm_clk_get(dev, "clk_scp_adsp_adiodsp");
	if (IS_ERR(clk_handle[CLK_SCP_ADSP_AUDIODSP])) {
		dev_info(dev, "clk_get(\"clk_scp_adsp_adiodsp\") failed\n");
		return PTR_ERR(clk_handle[CLK_SCP_ADSP_AUDIODSP]);
	}

	clk_handle[CLK_TOP_ADSP_SEL] = devm_clk_get(dev, "clk_top_adsp_sel");
	if (IS_ERR(clk_handle[CLK_TOP_ADSP_SEL])) {
		dev_info(dev, "clk_get(\"clk_top_adsp_sel\") failed\n");
		return PTR_ERR(clk_handle[CLK_TOP_ADSP_SEL]);
	}

	clk_handle[CLK_TOP_CLK26M] = devm_clk_get(dev, "clk_clk26m");
	if (IS_ERR(clk_handle[CLK_TOP_CLK26M])) {
		dev_info(dev, "clk_get(\"clk_clk26m\") failed\n");
		return PTR_ERR(clk_handle[CLK_TOP_CLK26M]);
	}

	clk_handle[CLK_TOP_ADSPLL] = devm_clk_get(dev, "clk_top_adsppll");
	if (IS_ERR(clk_handle[CLK_TOP_ADSPLL])) {
		dev_info(dev, "clk_get(\"clk_top_adsppll\") failed\n");
		return PTR_ERR(clk_handle[CLK_TOP_ADSPLL]);
	}

	clk_handle[CLK_TOP_SCP_SELL] = devm_clk_get(dev, "clk_top_scp_sel");
	if (IS_ERR(clk_handle[CLK_TOP_SCP_SELL])) {
		dev_info(dev, "clk_get(\"clk_top_scp_sel\") failed\n");
		return PTR_ERR(clk_handle[CLK_TOP_SCP_SELL]);
	}

	return 0;
}


int adsp_enable_scp_clock(struct device *dev){
	int ret = 0;
	ret = clk_prepare_enable(clk_handle[CLK_TOP_ADSP_SEL]);
	if (ret) {
		dev_info(dev, "%s clk_prepare_enable(clk_top_adsp_sel) fail %d\n",
		       __func__, ret);
		return ret;
	}

	return ret;
}


int adsp_enable_clock(struct device *dev)
{
	int ret = 0;
/*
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
*/
	return ret;
}

void adsp_disable_clock(struct device *dev)
{
	clk_disable_unprepare(clk_handle[CLK_SCP_ADSP_AUDIODSP]);
	adsp_power_disable(dev);
	clk_disable_unprepare(clk_handle[CLK_TOP_ADSP_SEL]);
}

int adsp_default_clk_init(struct device *dev, int enable)
{
	int ret = 0;

	dev_info(dev, "%s: %s \n", __func__, enable ? "on" : "off");

	if (enable) {

		ret = clk_prepare_enable(clk_handle[CLK_TOP_SCP_SELL]);
		if (ret) {
			dev_info(dev, "%s clk_prepare_enable(clk_top_scp_sell) fail %d\n",
				   __func__, ret);
			adsp_power_disable(dev);
			goto TAIL;
		}

		ret = clk_prepare_enable(clk_handle[CLK_SCP_ADSP_AUDIODSP]);
		if (ret) {
			dev_info(dev, "%s clk_prepare_enable(clk_scp_adsp_adiodsp) fail %d\n",
				   __func__, ret);
			adsp_power_disable(dev);
			goto TAIL;
		}

		ret = clk_set_parent(clk_handle[CLK_TOP_ADSP_SEL],
					     clk_handle[CLK_TOP_ADSPLL]);
		if (ret) {
			dev_info(dev, "clk_set_parent(clk_top_adsp_sel-%x)\n",CLK_TOP_ADSPLL, ret);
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

