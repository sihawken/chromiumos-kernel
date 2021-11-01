/* SPDX-License-Identifier: GPL-2.0 */
/*
 * mt8195-realtek-common.h  --
 *	Mediatek 8195 realtek common header for machine driver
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

#define RT5682S_CODEC_DAI	"rt5682s-aif1"
#define RT5682S_DEV0_NAME	"rt5682s.2-001a"

#define RT1011_CODEC_DAI	"rt1011-aif"
#define RT1011_DEV0_NAME	"rt1011.2-0038"
#define RT1011_DEV1_NAME	"rt1011.2-0039"

extern const struct snd_soc_ops mt8195_rt5682_etdm_ops;
extern const struct snd_soc_ops mt8195_rt1011_etdm_ops;

int mt8195_etdm_rt_hw_params_fixup(struct snd_soc_pcm_runtime *rtd,
				   struct snd_pcm_hw_params *params);
int mt8195_rt5682_init(struct snd_soc_pcm_runtime *rtd);
void mt8195_rt1011_codec_conf(struct snd_soc_card *card);

#endif
