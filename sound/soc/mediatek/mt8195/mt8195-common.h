/* SPDX-License-Identifier: GPL-2.0 */
/*
 * mt8195-common.h  --  Mediatek 8195 common header for machine driver
 *
 * Copyright (c) 2021 MediaTek Inc.
 * Author: Trevor Wu <trevor.wu@mediatek.com>
 */

#ifndef _MT_8195_COMMON_H_
#define _MT_8195_COMMON_H_

struct mt8195_priv {
	struct device_node *platform_node;
	struct device_node *hdmi_node;
	struct device_node *dp_node;
	struct snd_soc_jack headset_jack;
	struct snd_soc_jack dp_jack;
	struct snd_soc_jack hdmi_jack;
};

extern const struct snd_soc_ops mt8195_hdmitx_dptx_playback_ops;
extern const struct snd_soc_ops mt8195_dptx_ops;
extern const struct snd_soc_ops mt8195_playback_ops;
extern const struct snd_soc_ops mt8195_capture_ops;
extern const struct dev_pm_ops mt8195_pm_ops;

int mt8195_mt6359_init(struct snd_soc_pcm_runtime *rtd);
int mt8195_dptx_codec_init(struct snd_soc_pcm_runtime *rtd);
int mt8195_hdmi_codec_init(struct snd_soc_pcm_runtime *rtd);
int mt8195_dptx_hw_params_fixup(struct snd_soc_pcm_runtime *rtd,
				struct snd_pcm_hw_params *params);

#endif
