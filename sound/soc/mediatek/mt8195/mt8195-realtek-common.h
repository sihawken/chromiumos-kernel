/* SPDX-License-Identifier: GPL-2.0 */
/*
 * mt8195-realtek-common.h  --  Mediatek 8195 realtek common header for machine driver
 *
 * Copyright (c) 2021 MediaTek Inc.
 * Author: Trevor Wu <trevor.wu@mediatek.com>
 */

#ifndef _MT_8195_RT_COMMON_H_
#define _MT_8195_RT_COMMON_H_

#define RT1019_CODEC_DAI	"HiFi"
#define RT1019_DEV0_NAME	"rt1019p"

#define RT5682_CODEC_DAI	"rt5682-aif1"
#define RT5682_DEV0_NAME	"rt5682.2-001a"

extern const struct snd_soc_ops mt8195_rt5682_etdm_ops;

int mt8195_rt5682_init(struct snd_soc_pcm_runtime *rtd);
int mt8195_etdm_rt_hw_params_fixup(struct snd_soc_pcm_runtime *rtd,
				   struct snd_pcm_hw_params *params);
#endif

