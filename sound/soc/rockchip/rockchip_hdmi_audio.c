/*
 * rockchip-hdmi-card.c
 *
 * ROCKCHIP ALSA SoC DAI driver for HDMI audio on rockchip processors.
 * Copyright (c) 2014, ROCKCHIP CORPORATION. All rights reserved.
 * Authors: Yakir Yang <ykk@rock-chips.com>
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.*
 *
 */
#include <linux/module.h>
#include <linux/platform_device.h>

#include <sound/soc.h>
#include <sound/pcm.h>
#include <sound/jack.h>
#include <sound/core.h>
#include <sound/pcm_params.h>

#include "rockchip_i2s.h"
#define DRV_NAME "rockchip-hdmi-audio"

int dw_hdmi_jack_detect(struct snd_soc_codec *codec_dai,
			struct snd_soc_jack *jack);

struct hdmi_audio_private {
	struct snd_soc_jack headset_jack;
};

static int rockchip_hdmi_link_hw_params(struct snd_pcm_substream *substream,
					struct snd_pcm_hw_params *params)
{
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_dai *cpu_dai = rtd->cpu_dai;
	unsigned int dai_fmt = rtd->dai_link->dai_fmt;
	int mclk, ret;

	switch (params_rate(params)) {
	case 8000:
	case 16000:
	case 24000:
	case 32000:
	case 48000:
	case 64000:
	case 96000:
		mclk = 12288000;
		break;
	case 11025:
	case 22050:
	case 44100:
	case 88200:
		mclk = 11289600;
		break;
	default:
		return -EINVAL;
	}

	ret = snd_soc_dai_set_fmt(cpu_dai, dai_fmt);
	if (ret < 0) {
		dev_err(cpu_dai->dev, "failed to set cpu_dai fmt.\n");
		return ret;
	}

	ret = snd_soc_dai_set_sysclk(cpu_dai, 0, mclk, SND_SOC_CLOCK_OUT);
	if (ret < 0) {
		dev_err(cpu_dai->dev, "failed to set cpu_dai sysclk.\n");
		return ret;
	}

	return 0;
}

static int hdmi_init(struct snd_soc_pcm_runtime *runtime)
{
	struct snd_soc_codec *codec = runtime->codec;
	struct snd_soc_card *card = runtime->card;
	struct hdmi_audio_private *drv = snd_soc_card_get_drvdata(card);

	/* Enable headphone jack detection */
	snd_soc_jack_new(codec, "HDMI Headset Jack",
			 SND_JACK_HEADPHONE | SND_JACK_MICROPHONE,
			 &drv->headset_jack);

	return dw_hdmi_jack_detect(codec, &drv->headset_jack);
}

static struct snd_soc_ops hdmi_dailink_ops = {
	.hw_params = rockchip_hdmi_link_hw_params,
};

static struct snd_soc_dai_link hdmi_dailink = {
	.name = "RockchipHDMI",
	.stream_name = "RockchipHDMI",
	.codec_dai_name = "dw-hdmi-hifi",
	.init = hdmi_init,
	.ops = &hdmi_dailink_ops,
	.dai_fmt = SND_SOC_DAIFMT_I2S | SND_SOC_DAIFMT_NB_NF |
		   SND_SOC_DAIFMT_CBS_CFS,
};

static struct snd_soc_card snd_soc_rockchip_hdmi = {
	.name = "RockchipHDMI",
	.owner = THIS_MODULE,
	.dai_link = &hdmi_dailink,
	.num_links = 1,
};

static int rockchip_hdmi_probe(struct platform_device *pdev)
{
	struct snd_soc_card *card = &snd_soc_rockchip_hdmi;
	struct device_node *np = pdev->dev.of_node;
	struct hdmi_audio_private *drv;
	int ret;

	drv = devm_kzalloc(&pdev->dev, sizeof(*drv), GFP_KERNEL);
	if (!drv)
		return -ENOMEM;

	card->dev = &pdev->dev;
	platform_set_drvdata(pdev, &card);
	snd_soc_card_set_drvdata(card, drv);

	hdmi_dailink.codec_of_node = of_parse_phandle(np, "audio-codec", 0);
	if (!hdmi_dailink.codec_of_node) {
		dev_err(&pdev->dev, "Property 'audio-codec' missing !\n");
		return -EINVAL;
	}

	hdmi_dailink.cpu_of_node = of_parse_phandle(np, "audio-cpu", 0);
	if (!hdmi_dailink.cpu_of_node) {
		dev_err(&pdev->dev, "Property 'audio-cpu' missing !\n");
		return -EINVAL;
	}

	hdmi_dailink.platform_of_node = hdmi_dailink.cpu_of_node;

	ret = snd_soc_register_card(card);
	if (ret) {
		dev_err(&pdev->dev, "snd_soc_register_card failed (%d)\n", ret);
		card->dev = NULL;
		return ret;
	}

	dev_info(&pdev->dev, "hdmi audio init success.\n");

	return 0;
}

static int rockchip_hdmi_remove(struct platform_device *pdev)
{
	struct snd_soc_card *card = platform_get_drvdata(pdev);

	snd_soc_unregister_card(card);
	platform_set_drvdata(pdev, NULL);
	card->dev = NULL;

	return 0;
}

static const struct of_device_id rockchip_hdmi_audio_of_match[] = {
	{ .compatible = "rockchip,rk3288-hdmi-audio", },
	{},
};

static struct platform_driver rockchip_hdmi_driver = {
	.driver = {
		.name = DRV_NAME,
		.owner = THIS_MODULE,
		.of_match_table = rockchip_hdmi_audio_of_match,
	},
	.probe = rockchip_hdmi_probe,
	.remove = rockchip_hdmi_remove,
};
module_platform_driver(rockchip_hdmi_driver);

MODULE_AUTHOR("Yakir Yang <ykk@rock-chips.com>");
MODULE_DESCRIPTION("Rockchip HDMI Audio ASoC Interface");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:" DRV_NAME);
MODULE_DEVICE_TABLE(of, rockchip_hdmi_audio_of_match);
