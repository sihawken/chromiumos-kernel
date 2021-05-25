/* SPDX-License-Identifier: GPL-2.0 */

/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef ADSP_CLK_H
#define ADSP_CLK_H

enum ADSP_CLK_ID {
	CLK_TOP_DSP_SEL,
	CLK_TOP_CLK26M,
	CLK_TOP_AUDIO_LOCAL_BUS_SEL,
	CLK_TOP_MAINPLL_D7_D2,
	CLK_SCP_ADSP_AUDIODSP,
	CLK_TOP_AUDIO_H_SEL,
	ADSP_CLK_NUM
};

extern int platform_parse_clock(struct device *dev);
extern int adsp_default_clk_init(struct device *dev, int enable);
extern void adsp_pm_register_early(struct device *dev);
extern void adsp_pm_unregister_last(struct device *dev);
extern int adsp_power_enable(struct device *dev);
extern int adsp_power_disable(struct device *dev);
int adsp_enable_clock(struct device *dev);
void adsp_disable_clock(struct device *dev);
#endif /* ADSP_CLK_H */
