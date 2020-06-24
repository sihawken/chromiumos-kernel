// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2020, The Linux Foundation. All rights reserved.
 *
 * lpass-sc7180.c -- ALSA SoC platform-machine driver for QTi LPASS
 */

#include <linux/clk.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <dt-bindings/sound/sc7180-lpass.h>
#include <sound/pcm.h>
#include <sound/soc.h>

#include "lpass-lpaif-reg.h"
#include "lpass.h"

static struct snd_soc_dai_driver sc7180_lpass_cpu_dai_driver[] = {
	[MI2S_PRIMARY] = {
		.id = MI2S_PRIMARY,
		.name = "Primary MI2S",
		.playback = {
			.stream_name = "Primary Playback",
			.formats	= SNDRV_PCM_FMTBIT_S16,
			.rates = SNDRV_PCM_RATE_48000,
			.rate_min	= 48000,
			.rate_max	= 48000,
			.channels_min	= 2,
			.channels_max	= 2,
		},
		.capture = {
			.stream_name = "Primary Capture",
			.formats = SNDRV_PCM_FMTBIT_S16,
			.rates = SNDRV_PCM_RATE_48000,
			.rate_min	= 48000,
			.rate_max	= 48000,
			.channels_min	= 2,
			.channels_max	= 2,
		},
		.probe	= &asoc_qcom_lpass_cpu_dai_probe,
		.ops    = &asoc_qcom_lpass_cpu_dai_ops,
	},

	[MI2S_SECONDARY] = {
		.id = MI2S_SECONDARY,
		.name = "Secondary MI2S",
		.playback = {
			.stream_name = "Secondary Playback",
			.formats	= SNDRV_PCM_FMTBIT_S16,
			.rates = SNDRV_PCM_RATE_48000,
			.rate_min	= 48000,
			.rate_max	= 48000,
			.channels_min	= 2,
			.channels_max	= 2,
		},
		.probe	= &asoc_qcom_lpass_cpu_dai_probe,
		.ops    = &asoc_qcom_lpass_cpu_dai_ops,
	},
};

static int sc7180_init_dmactl_bitfields(struct lpaif_dmactl *dmactl,
					 struct regmap *map,
					 unsigned int reg)
{
	struct reg_field bursten = DMACTL_BURSTEN_V2_FLD(reg);
	struct reg_field wpscnt = DMACTL_WPSCNT_V2_FLD(reg);
	struct reg_field fifowm = DMACTL_FIFOWM_V2_FLD(reg);
	struct reg_field intf = DMACTL_AUDINTF_V2_FLD(reg);
	struct reg_field enable = DMACTL_ENABLE_V2_FLD(reg);
	struct reg_field dyncclk = DMACTL_DYNCLK_V2_FLD(reg);

	dmactl->bursten = regmap_field_alloc(map, bursten);
	dmactl->wpscnt = regmap_field_alloc(map, wpscnt);
	dmactl->fifowm = regmap_field_alloc(map, fifowm);
	dmactl->intf = regmap_field_alloc(map, intf);
	dmactl->enable = regmap_field_alloc(map, enable);
	dmactl->dyncclk = regmap_field_alloc(map, dyncclk);

	if (IS_ERR(dmactl->bursten) || IS_ERR(dmactl->wpscnt) ||
	    IS_ERR(dmactl->fifowm) || IS_ERR(dmactl->intf) ||
	    IS_ERR(dmactl->enable) || IS_ERR(dmactl->dyncclk))
		return -EINVAL;

	return 0;
}

static void sc7180_free_dmactl_bitfields(struct lpaif_dmactl *dmactl)
{
	regmap_field_free(dmactl->bursten);
	regmap_field_free(dmactl->wpscnt);
	regmap_field_free(dmactl->fifowm);
	regmap_field_free(dmactl->intf);
	regmap_field_free(dmactl->enable);
	regmap_field_free(dmactl->dyncclk);
}

static int sc7180_lpass_alloc_dma_channel(struct lpass_data *drvdata,
					   int direction)
{
	struct lpass_variant *v = drvdata->variant;
	int chan = 0;

	if (direction == SNDRV_PCM_STREAM_PLAYBACK) {
		chan = find_first_zero_bit(&drvdata->dma_ch_bit_map,
					v->rdma_channels);

		if (chan >= v->rdma_channels)
			return -EBUSY;
	} else {
		chan = find_next_zero_bit(&drvdata->dma_ch_bit_map,
					v->wrdma_channel_start +
					v->wrdma_channels,
					v->wrdma_channel_start);

		if (chan >=  v->wrdma_channel_start + v->wrdma_channels)
			return -EBUSY;
	}

	set_bit(chan, &drvdata->dma_ch_bit_map);

	return chan;
}

static int sc7180_lpass_free_dma_channel(struct lpass_data *drvdata, int chan)
{
	clear_bit(chan, &drvdata->dma_ch_bit_map);

	return 0;
}

static int sc7180_init_i2sctl_bitfields(struct device *dev, struct lpaif_i2sctl *i2sctl,
					struct regmap *map, unsigned int reg)
{
	struct reg_field loopback = I2SCTL_LOOPBACK_V2_FLD(reg);
	struct reg_field spken = I2SCTL_SPKEN_V2_FLD(reg);
	struct reg_field spkmode = I2SCTL_SPKMODE_V2_FLD(reg);
	struct reg_field spkmono = I2SCTL_SPKMONO_V2_FLD(reg);
	struct reg_field micen = I2SCTL_MICEN_V2_FLD(reg);
	struct reg_field micmode = I2SCTL_MICMODE_V2_FLD(reg);
	struct reg_field micmono = I2SCTL_MICMONO_V2_FLD(reg);
	struct reg_field wssrc = I2SCTL_WSSRC_V2_FLD(reg);
	struct reg_field bitwidth = I2SCTL_BITWIDTH_V2_FLD(reg);

	i2sctl->loopback = devm_regmap_field_alloc(dev, map, loopback);
	i2sctl->spken = devm_regmap_field_alloc(dev, map, spken);
	i2sctl->spkmode = devm_regmap_field_alloc(dev, map, spkmode);
	i2sctl->spkmono = devm_regmap_field_alloc(dev, map, spkmono);
	i2sctl->micen =	devm_regmap_field_alloc(dev, map, micen);
	i2sctl->micmode = devm_regmap_field_alloc(dev, map, micmode);
	i2sctl->micmono = devm_regmap_field_alloc(dev, map, micmono);
	i2sctl->wssrc = devm_regmap_field_alloc(dev, map, wssrc);
	i2sctl->bitwidth = devm_regmap_field_alloc(dev, map, bitwidth);

	if (IS_ERR(i2sctl->loopback) || IS_ERR(i2sctl->spken) ||
	    IS_ERR(i2sctl->spkmode) || IS_ERR(i2sctl->spkmono) ||
	    IS_ERR(i2sctl->micen) || IS_ERR(i2sctl->micmode) ||
	    IS_ERR(i2sctl->micmono) || IS_ERR(i2sctl->wssrc) ||
	    IS_ERR(i2sctl->bitwidth))
		return -EINVAL;

	return 0;
}

static int sc7180_lpass_init(struct platform_device *pdev)
{
	struct lpass_data *drvdata = platform_get_drvdata(pdev);
	struct lpass_variant *variant = drvdata->variant;
	struct device *dev = &pdev->dev;
	int ret, i;

	drvdata->clks = devm_kcalloc(dev, variant->num_clks,
				     sizeof(*drvdata->clks), GFP_KERNEL);
	drvdata->num_clks = variant->num_clks;

	for (i = 0; i < drvdata->num_clks; i++)
		drvdata->clks[i].id = variant->clk_name[i];

	ret = devm_clk_bulk_get(dev, drvdata->num_clks, drvdata->clks);
	if (ret) {
		dev_err(dev, "Failed to get clocks %d\n", ret);
		return ret;
	}

	ret = clk_bulk_prepare_enable(drvdata->num_clks, drvdata->clks);
	if (ret) {
		dev_err(dev, "sc7180 clk_enable failed\n");
		return ret;
	}

	return 0;
}

static int sc7180_lpass_exit(struct platform_device *pdev)
{
	struct lpass_data *drvdata = platform_get_drvdata(pdev);

	clk_bulk_disable_unprepare(drvdata->num_clks, drvdata->clks);

	return 0;
}

static struct lpass_variant sc7180_data = {
	.i2sctrl_reg_base	= 0x1000,
	.i2sctrl_reg_stride	= 0x1000,
	.i2s_ports		= 3,
	.irq_reg_base		= 0x9000,
	.irq_reg_stride		= 0x1000,
	.irq_ports		= 3,
	.rdma_reg_base		= 0xC000,
	.rdma_reg_stride	= 0x1000,
	.rdma_channels		= 5,
	.dmactl_audif_start	= 1,
	.wrdma_reg_base		= 0x18000,
	.wrdma_reg_stride	= 0x1000,
	.wrdma_channel_start	= 5,
	.wrdma_channels		= 4,
	.clk_name		= (const char*[]) {
				   "noc",
				   "audio-core",
				   "sysnoc_mport",
				},
	.num_clks		= 3,
	.dai_driver		= sc7180_lpass_cpu_dai_driver,
	.num_dai		= ARRAY_SIZE(sc7180_lpass_cpu_dai_driver),
	.dai_osr_clk_names      = (const char *[]) {
				   "mclk0",
				   "null",
				},
	.dai_bit_clk_names      = (const char *[]) {
				   "pri_ibit",
				   "sec_ibit",
				},
	.init			= sc7180_lpass_init,
	.exit			= sc7180_lpass_exit,
	.alloc_dma_channel	= sc7180_lpass_alloc_dma_channel,
	.free_dma_channel	= sc7180_lpass_free_dma_channel,
	.init_i2sctl_fields	= sc7180_init_i2sctl_bitfields,
	.init_dmactl_fields	= sc7180_init_dmactl_bitfields,
	.free_dmactl_fields	= sc7180_free_dmactl_bitfields,
};

static const struct of_device_id sc7180_lpass_cpu_device_id[] = {
	{.compatible = "qcom,lpass-cpu-sc7180", .data = &sc7180_data},
	{}
};

static struct platform_driver sc7180_lpass_cpu_platform_driver = {
	.driver = {
		.name = "sc7180-lpass-cpu",
		.of_match_table = of_match_ptr(sc7180_lpass_cpu_device_id),
	},
	.probe = asoc_qcom_lpass_cpu_platform_probe,
	.remove = asoc_qcom_lpass_cpu_platform_remove,
};

module_platform_driver(sc7180_lpass_cpu_platform_driver);

MODULE_DESCRIPTION("SC7180 LPASS CPU DRIVER");
MODULE_LICENSE("GPL v2");
