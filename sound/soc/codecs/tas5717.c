/*
 * TAS5717/TAS5719 amplifier audio driver
 *
 * Copyright (C) 2015 The Chromium OS Authors
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/gpio.h>
#include <linux/i2c.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of_gpio.h>
#include <linux/regmap.h>
#include <linux/stddef.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>
#include <sound/tlv.h>

#include "tas5717.h"

struct tas5717_private {
	struct regmap		*regmap;
	struct clk		*mclk;
	unsigned int		format;
	enum snd_soc_bias_level	bias_level;
	int			reset_gpio;
	int			pdn_gpio;
};

/*
 * TAS5717 uses variable-length registers, some up to 20 bytes long, which
 * are not very well-tolerated by regmap.  These registers are not currently
 * supported by the driver:
 *
 *   0x26 - 0x39: Biquad filters 1BQ, 9BQ (20 bytes per register)
 *   0x3b - 0x3f: Dynamic range compression (8 bytes per register)
 *   0x51 - 0x52: Output mixer (8 bytes per register)
 *   0x58 - 0x5f: Biquad filter 2BQ (20 bytes per register)
 *
 * This leaves us with a mix of 8/16/32-bit registers.  With a little care,
 * we can safely perform all transactions using 32-bit reads and writes.
 * For instance:
 *
 * Register 0x06 (Soft mute) is 1 byte long.
 * Register 0x07 (Master volume) is 2 bytes long.
 * Register 0x08 (Channel 1 vol) is 2 bytes long.
 *
 * A 32-bit read from address 0x06 will return register 0x06 in bits 31:24,
 * register 0x07 in bits 23:8, and the MSB of register 0x08 in bits 7:0.
 *
 * A 32-bit write to address 0x06 will write register 0x06 from bits 31:24,
 * register 0x07 from bits 23:8, and DISCARD bits 7:0 (per page 27 of the
 * datasheet) because register 0x08 requires 16 bits of data.
 *
 * The fact that reads/writes to an 8-bit or 16-bit register N will overlap
 * with register (N+1) means that regmap caching cannot be used.
 */
static bool tas5717_always_volatile(struct device *dev, unsigned int reg)
{
	return true;
}

static int tas5717_set_sysclk(struct snd_soc_dai *dai,
			      int clk_id, unsigned int freq, int dir)
{
	/*
	 * Datasheet pg 21: "The DAP can autodetect and set the internal
	 * clock-control logic to the appropriate settings for all supported
	 * clock rates as defined in the clock control register."
	 */
	return 0;
}

static int tas5717_digital_mute(struct snd_soc_dai *dai, int mute)
{
	struct tas5717_private *priv = snd_soc_codec_get_drvdata(dai->codec);

	return regmap_update_bits(priv->regmap,
				  TAS5717_SOFT_MUTE_REG,
				  TAS5717_SOFT_MUTE_CH_MASK,
				  mute ? TAS5717_SOFT_MUTE_CH_MASK : 0);
}

static int tas5717_set_dai_fmt(struct snd_soc_dai *dai, unsigned int format)
{
	struct tas5717_private *priv = snd_soc_codec_get_drvdata(dai->codec);

	priv->format = format;

	return 0;
}

static int tas5717_hw_params(struct snd_pcm_substream *substream,
			     struct snd_pcm_hw_params *params,
			     struct snd_soc_dai *dai)
{
	struct tas5717_private *priv = snd_soc_codec_get_drvdata(dai->codec);
	u32 val;

	switch (priv->format & SND_SOC_DAIFMT_FORMAT_MASK) {
	case SND_SOC_DAIFMT_RIGHT_J:
		val = 0x00;
		break;
	case SND_SOC_DAIFMT_I2S:
		val = 0x03;
		break;
	case SND_SOC_DAIFMT_LEFT_J:
		val = 0x06;
		break;
	default:
		return -EINVAL;
	}

	val += (clamp(params_width(params), 16, 24) >> 2) - 4;

	return regmap_update_bits(priv->regmap, TAS5717_SDI_REG,
				  TAS5717_SDI_FMT_MASK,
				  val << TAS5717_SDI_FMT_SHIFT);
}

static int tas5717_set_shutdown(struct tas5717_private *priv, bool is_shutdown)
{
	return regmap_update_bits(priv->regmap, TAS5717_SYS_CTRL_2_REG,
		TAS5717_SYS_CTRL_2_SDN_MASK,
		is_shutdown ? TAS5717_SYS_CTRL_2_SDN_MASK : 0);
}

static int tas5717_set_bias_level(struct snd_soc_codec *codec,
				  enum snd_soc_bias_level level)
{
	struct tas5717_private *priv = snd_soc_codec_get_drvdata(codec);
	int ret, assert_pdn = 0;

	if (priv->bias_level == level)
		return 0;

	switch (level) {
	case SND_SOC_BIAS_PREPARE:
		if (!IS_ERR(priv->mclk)) {
			ret = clk_prepare_enable(priv->mclk);
			if (ret) {
				dev_err(codec->dev,
					"Failed to enable master clock\n");
				return ret;
			}
		}

		ret = tas5717_set_shutdown(priv, false);
		if (ret)
			return ret;
		break;
	case SND_SOC_BIAS_STANDBY:
		ret = tas5717_set_shutdown(priv, true);
		if (ret)
			return ret;

		if (!IS_ERR(priv->mclk))
			clk_disable_unprepare(priv->mclk);
		break;
	case SND_SOC_BIAS_ON:
		break;
	case SND_SOC_BIAS_OFF:
		/* Note that this kills I2C accesses. */
		assert_pdn = 1;
		break;
	}

	if (gpio_is_valid(priv->pdn_gpio))
		gpio_set_value(priv->pdn_gpio, !assert_pdn);

	priv->bias_level = level;
	return 0;
}

static const struct snd_soc_dai_ops tas5717_dai_ops = {
	.set_sysclk	= tas5717_set_sysclk,
	.set_fmt	= tas5717_set_dai_fmt,
	.hw_params	= tas5717_hw_params,
	.digital_mute	= tas5717_digital_mute,
};

static const unsigned int tas5717_volume_tlv[] = {
	TLV_DB_RANGE_HEAD(1),
	0, 0x3ff, TLV_DB_SCALE_ITEM(-10500, 125, 1),
};

static const struct snd_kcontrol_new tas5717_controls[] = {
	SOC_SINGLE_TLV("Master volume",
		       TAS5717_MVOL_REG, TAS5717_VOL_SHIFT, 0x3ff, 1,
		       tas5717_volume_tlv),
	SOC_DOUBLE_R_TLV("Speaker volume",
			 TAS5717_CH1_VOL_REG, TAS5717_CH2_VOL_REG,
			 TAS5717_VOL_SHIFT, 0x3ff, 1, tas5717_volume_tlv),
};

static const struct snd_soc_dapm_widget tas5717_dapm_widgets[] = {
SND_SOC_DAPM_OUTPUT("OUT_A"),
SND_SOC_DAPM_OUTPUT("OUT_B"),
SND_SOC_DAPM_OUTPUT("OUT_C"),
SND_SOC_DAPM_OUTPUT("OUT_D"),
};

static const struct snd_soc_dapm_route tas5717_dapm_routes[] = {
	{ "OUT_A", NULL, "Playback" },
	{ "OUT_B", NULL, "Playback" },
	{ "OUT_C", NULL, "Playback" },
	{ "OUT_D", NULL, "Playback" },
};

static const struct snd_soc_codec_driver tas5717_codec = {
	.controls = tas5717_controls,
	.num_controls = ARRAY_SIZE(tas5717_controls),

	.set_bias_level = tas5717_set_bias_level,
	.suspend_bias_off = true,

	.dapm_widgets = tas5717_dapm_widgets,
	.num_dapm_widgets = ARRAY_SIZE(tas5717_dapm_widgets),
	.dapm_routes = tas5717_dapm_routes,
	.num_dapm_routes = ARRAY_SIZE(tas5717_dapm_routes),
};

static const struct regmap_config tas5717_regmap = {
	.reg_bits = 8,
	.val_bits = 32,
	.volatile_reg = &tas5717_always_volatile,
};

static struct snd_soc_dai_driver tas5717_dai = {
	.name = "tas5717-hifi",
	.playback = {
		.stream_name = "Playback",
		.channels_min = 2,
		.channels_max = 2,
		.rates = SNDRV_PCM_RATE_8000_48000,
		.formats = TAS5717_FORMATS, },
	.ops = &tas5717_dai_ops,
};

static int tas5717_i2c_probe(struct i2c_client *client,
			     const struct i2c_device_id *id)
{
	struct tas5717_private *priv;
	struct device *dev = &client->dev;

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;
	i2c_set_clientdata(client, priv);

	priv->mclk = devm_clk_get(dev, "mclk");
	if (PTR_ERR(priv->mclk) == -EPROBE_DEFER)
		return -EPROBE_DEFER;

	priv->regmap = devm_regmap_init_i2c(client, &tas5717_regmap);
	if (IS_ERR(priv->regmap))
		return PTR_ERR(priv->regmap);

	priv->pdn_gpio = of_get_named_gpio(dev->of_node, "pdn-gpio", 0);
	if (gpio_is_valid(priv->pdn_gpio)) {
		if (devm_gpio_request(dev, priv->pdn_gpio,
				      "TAS5717 Power down")) {
			dev_err(dev, "could not request PDN GPIO\n");
			return -EINVAL;
		}
		gpio_direction_output(priv->pdn_gpio, 1);
	}

	priv->reset_gpio = of_get_named_gpio(dev->of_node, "reset-gpio", 0);
	if (gpio_is_valid(priv->reset_gpio)) {
		if (devm_gpio_request(dev, priv->reset_gpio, "TAS5717 Reset")) {
			dev_err(dev, "could not request reset GPIO\n");
			return -EINVAL;
		}
		gpio_direction_output(priv->reset_gpio, 0);
		usleep_range(100, 200);
		gpio_set_value(priv->reset_gpio, 1);
		usleep_range(12000, 20000);
	}

	priv->bias_level = SND_SOC_BIAS_STANDBY;

	if (regmap_update_bits(priv->regmap, TAS5717_OSC_TRIM_REG,
			       TAS5717_OSC_TRIM_MASK, 0) ||
	    tas5717_set_shutdown(priv, true))
		return -EIO;

	return snd_soc_register_codec(&client->dev, &tas5717_codec,
				      &tas5717_dai, 1);
}

static int tas5717_i2c_remove(struct i2c_client *client)
{
	snd_soc_unregister_codec(&client->dev);

	return 0;
}

static const struct of_device_id tas5717_of_match[] = {
	{ .compatible = "ti,tas5717", },
	{ }
};
MODULE_DEVICE_TABLE(of, tas5717_of_match);

static const struct i2c_device_id tas5717_i2c_id[] = {
	{ "tas5717", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, tas5717_i2c_id);

static struct i2c_driver tas5717_i2c_driver = {
	.driver = {
		.name = "tas5717",
		.owner = THIS_MODULE,
		.of_match_table = of_match_ptr(tas5717_of_match),
	},
	.probe = tas5717_i2c_probe,
	.remove = tas5717_i2c_remove,
	.id_table = tas5717_i2c_id,
};

module_i2c_driver(tas5717_i2c_driver);

MODULE_DESCRIPTION("ASoC TAS5717 driver");
MODULE_AUTHOR("Kevin Cernekee <cernekee@chromium.org>");
MODULE_LICENSE("GPL");
