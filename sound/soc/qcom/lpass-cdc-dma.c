// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2021 The Linux Foundation. All rights reserved.
 *
 * lpass-cdc-dma.c -- ALSA SoC WCD -CPU DAI driver for QTi LPASS WCD
 */

#include <linux/clk.h>
#include <linux/module.h>
#include <sound/soc.h>
#include <sound/soc-dai.h>

#include "lpass-lpaif-reg.h"
#include "lpass.h"

static void __get_dmactl_handle(struct snd_pcm_substream *substream, struct snd_soc_dai *dai,
					struct lpaif_dmactl **dmactl, int *id)
{
	struct snd_soc_pcm_runtime *soc_runtime = asoc_substream_to_rtd(substream);
	struct snd_soc_dai *cpu_dai = asoc_rtd_to_cpu(soc_runtime, 0);
	struct lpass_data *drvdata = snd_soc_dai_get_drvdata(dai);
	struct snd_pcm_runtime *rt = substream->runtime;
	struct lpass_pcm_data *pcm_data = rt->private_data;
	struct lpass_variant *v = drvdata->variant;
	int dir = substream->stream;
	unsigned int dai_id = cpu_dai->driver->id;

	if (dir == SNDRV_PCM_STREAM_PLAYBACK) {
		*dmactl = drvdata->rxtx_rd_dmactl;
		*id = pcm_data->dma_ch;
	} else {
		if (dai_id == LPASS_CDC_DMA_TX3) {
			*dmactl = drvdata->rxtx_wr_dmactl;
			*id = pcm_data->dma_ch - v->rxtx_wrdma_channel_start;
		} else if (dai_id == LPASS_CDC_DMA_VA_TX0) {
			*dmactl = drvdata->va_wr_dmactl;
			*id = pcm_data->dma_ch - v->va_wrdma_channel_start;
		}
	}
}

static int __lpass_platform_codec_intf_init(struct snd_soc_dai *dai,
					 struct snd_pcm_substream *substream)
{
	struct snd_soc_pcm_runtime *soc_runtime = asoc_substream_to_rtd(substream);
	struct snd_soc_dai *cpu_dai = asoc_rtd_to_cpu(soc_runtime, 0);
	struct lpaif_dmactl *dmactl;
	int dir = substream->stream;
	int ret, id, codec_intf;
	unsigned int dai_id = cpu_dai->driver->id;

	if (dir == SNDRV_PCM_STREAM_PLAYBACK)
		codec_intf = LPASS_CDC_DMA_RX0_INTERFACE;
	else
		codec_intf = LPASS_CDC_DMA_INTERFACE(dai_id);

	__get_dmactl_handle(substream, dai, &dmactl, &id);

	ret = regmap_fields_write(dmactl->codec_intf, id, codec_intf);
	if (ret) {
		dev_err(soc_runtime->dev,
			"error writing to dmactl codec_intf reg field: %d\n", ret);
		return ret;
	}
	ret = regmap_fields_write(dmactl->codec_fs_sel, id, 0x0);
	if (ret) {
		dev_err(soc_runtime->dev,
			"error writing to dmactl codec_fs_sel reg field: %d\n", ret);
		return ret;
	}
	ret = regmap_fields_write(dmactl->codec_fs_delay, id, 0x0);
	if (ret) {
		dev_err(soc_runtime->dev,
			"error writing to dmactl codec_fs_delay reg field: %d\n", ret);
		return ret;
	}
	ret = regmap_fields_write(dmactl->codec_pack, id, 0x1);
	if (ret) {
		dev_err(soc_runtime->dev,
			"error writing to dmactl codec_pack reg field: %d\n", ret);
		return ret;
	}
	ret = regmap_fields_write(dmactl->codec_enable, id, LPAIF_DMACTL_ENABLE_ON);
	if (ret) {
		dev_err(soc_runtime->dev,
			"error writing to dmactl codec_enable reg field: %d\n", ret);
		return ret;
	}
	return 0;
}

static int lpass_wcd_daiops_startup(struct snd_pcm_substream *substream,
		struct snd_soc_dai *dai)
{
	struct lpass_data *drvdata = snd_soc_dai_get_drvdata(dai);
	int ret;

	ret = clk_bulk_prepare_enable(drvdata->cdc_num_clks, drvdata->cdc_clks);
	if (ret) {
		dev_err(dai->dev, "error in enabling cdc dma clks: %d\n", ret);
		return ret;
	}

	return 0;
}

static void lpass_wcd_daiops_shutdown(struct snd_pcm_substream *substream,
		struct snd_soc_dai *dai)
{
	struct lpass_data *drvdata = snd_soc_dai_get_drvdata(dai);

	clk_bulk_disable_unprepare(drvdata->cdc_num_clks, drvdata->cdc_clks);
}

static int lpass_wcd_daiops_hw_params(struct snd_pcm_substream *substream,
		struct snd_pcm_hw_params *params, struct snd_soc_dai *dai)
{
	struct snd_soc_pcm_runtime *soc_runtime = asoc_substream_to_rtd(substream);
	struct lpaif_dmactl *dmactl;
	unsigned int ret, regval;
	unsigned int channels = params_channels(params);
	int id;

	__get_dmactl_handle(substream, dai, &dmactl, &id);

	switch (channels) {
	case 1:
		regval = LPASS_CDC_DMA_INTF_ONE_CHANNEL;
		break;
	case 2:
		regval = LPASS_CDC_DMA_INTF_TWO_CHANNEL;
		break;
	case 4:
		regval = LPASS_CDC_DMA_INTF_FOUR_CHANNEL;
		break;
	case 6:
		regval = LPASS_CDC_DMA_INTF_SIX_CHANNEL;
		break;
	case 8:
		regval = LPASS_CDC_DMA_INTF_EIGHT_CHANNEL;
		break;
	default:
		dev_err(soc_runtime->dev, "invalid PCM config\n");
		return -EINVAL;
	}

	ret = regmap_fields_write(dmactl->codec_channel, id, regval);
	if (ret) {
		dev_err(soc_runtime->dev,
			"error writing to dmactl codec_channel reg field: %d\n", ret);
		return ret;
	}
	return 0;
}

static int lpass_wcd_daiops_trigger(struct snd_pcm_substream *substream,
		int cmd, struct snd_soc_dai *dai)
{
	struct snd_soc_pcm_runtime *soc_runtime = asoc_substream_to_rtd(substream);
	struct lpaif_dmactl *dmactl;
	int ret = 0, id;

	__get_dmactl_handle(substream, dai, &dmactl, &id);

	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_RESUME:
	case SNDRV_PCM_TRIGGER_PAUSE_RELEASE:
		__lpass_platform_codec_intf_init(dai, substream);
		break;
	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
	case SNDRV_PCM_TRIGGER_PAUSE_PUSH:
		ret = regmap_fields_write(dmactl->codec_enable, id, LPAIF_DMACTL_ENABLE_OFF);
		if (ret) {
			dev_err(soc_runtime->dev,
				"error writing to dmactl codec_enable reg: %d\n", ret);
			return ret;
		}

		break;
	}
	return ret;
}

const struct snd_soc_dai_ops asoc_qcom_lpass_wcd_dai_ops = {
	.startup	= lpass_wcd_daiops_startup,
	.shutdown	= lpass_wcd_daiops_shutdown,
	.hw_params	= lpass_wcd_daiops_hw_params,
	.trigger	= lpass_wcd_daiops_trigger,
};
EXPORT_SYMBOL_GPL(asoc_qcom_lpass_wcd_dai_ops);

MODULE_DESCRIPTION("QTi LPASS CDC DMA Driver");
MODULE_LICENSE("GPL v2");
