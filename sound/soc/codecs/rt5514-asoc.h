/*
 * rt5514.h  --  RT5514 ALSA SoC audio driver
 *
 * Copyright 2015 Realtek Microelectronics
 * Author: Oder Chiou <oder_chiou@realtek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#ifndef __RT5514_H__
#define __RT5514_H__

#define RT5514_DEVICE_ID			0x6311

#define RT5514_PLL_INP_MAX			40000000
#define RT5514_PLL_INP_MIN			256000
#define RT5514_PLL_N_MAX			0x1ff
#define RT5514_PLL_K_MAX			0x1f
#define RT5514_PLL_M_MAX			0xf

/* System Clock Source */
enum {
	RT5514_SCLK_S_MCLK,
	RT5514_SCLK_S_PLL1,
};

/* PLL1 Source */
enum {
	RT5514_PLL1_S_MCLK,
	RT5514_PLL1_S_BCLK,
};

struct rt5514_pll_code {
	bool m_bp;
	bool k_bp;
	int m_code;
	int n_code;
	int k_code;
};

struct rt5514_priv {
	struct snd_soc_codec *codec;
	struct regmap *regmap, *regmap_physical;

	int aif_pu;
	int sysclk;
	int sysclk_src;
	int lrck;
	int bclk;
	int master;
	int pll_src;
	int pll_in;
	int pll_out;

	int dsp_mode;
};

#endif /* __RT5514_H__ */
