/*
 * linux/sound/soc/codecs/nau8825.h
 *
 * Copyright 2015 Nuvoton Technology Corp.
 * Author: Meng-Huang Kuo <mhkuo@nuvoton.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#ifndef _NAU8825_H
#define _NAU8825_H

#include <sound/nau8825_plat.h>

#define NAU8825_RESET					0x00
#define NAU8825_ENA_CTRL				0x01
#define NAU8825_CLK_EN					0x02
#define NAU8825_CLK_DIVIDER				0x03
#define NAU8825_FL_1					0x04
#define NAU8825_FL_2					0x05
#define NAU8825_FL_3					0x06
#define NAU8825_FL_4					0x07
#define NAU8825_FL_5					0x08
#define NAU8825_FL_6					0x09
#define NAU8825_HEADSET_CTRL			0x0C
#define NAU8825_JACK_DET_CTRL			0x0D
#define NAU8825_IRQ_SETTING_1			0x0F
#define NAU8825_IRQ_STATUS				0x10
#define NAU8825_IRQ_CLEAR				0x11
#define NAU8825_IRQ_SETTING				0x12
#define NAU8825_SAR_ADC					0x13
#define NAU8825_VDET_COEFFICIENT		0x14
#define NAU8825_VDET_THRESHOLD_1		0x15
#define NAU8825_VDET_THRESHOLD_2		0x16
#define NAU8825_GPIO2_CTRL				0x1A
#define NAU8825_I2S_PCM_CTRL_1			0x1C
#define NAU8825_I2S_PCM_CTRL_2			0x1D
#define NAU8825_ADC_RATE				0x2B
#define NAU8825_DAC_CTRL1				0x2C
#define NAU8825_DAC_CTRL2				0x2D
#define NAU8825_ADC_DGAIN_CTRL			0x30
#define NAU8825_DAC_MUTE_CTRL			0x31
#define NAU8825_HSVOL_CTRL				0x32
#define NAU8825_DACL_CTRL				0x33
#define NAU8825_DACR_CTRL				0x34
#define NAU8825_CLASS_G_CTRL			0x50
#define NAU8825_SAR_ADC_OUTPUT			0x59
#define NAU8825_BIAS_ADJ				0x66
#define NAU8825_ANALOG_CTRL2			0x6A
#define NAU8825_ANALOG_ADC_1			0x71
#define NAU8825_ANALOG_ADC_2			0x72
#define NAU8825_DAC_CTRL				0x73
#define NAU8825_MIC_BIAS				0x74
#define NAU8825_BOOST					0x76
#define NAU8825_POWER_UP_CTRL			0x7F
#define NAU8825_CHARGE_BUMP				0x80
#define NAU8825_MAX_REGISTER			0xFF

/* reg. NAU8825_I2S_PCM_CTRL_1 (0x1C) */
#define NAU8825_I2S_BP_MASK			(0x1 << 7)
#define NAU8825_I2S_BP_INV			(0x1 << 7)
#define NAU8825_I2S_PCMB_MASK		(0x1 << 6)
#define NAU8825_I2S_PCMB_EN			(0x1 << 6)
#define NAU8825_I2S_DL_MASK			(0x3 << 2)
#define NAU8825_I2S_DF_MASK				0x3
#define NAU8825_I2S_DF_RIGHT			0x0
#define NAU8825_I2S_DF_LEFT				0x1
#define NAU8825_I2S_DF_I2S				0x2
#define NAU8825_I2S_DF_PCM_A			0x3
#define NAU8825_I2S_DF_PCM_B			0x3

/* reg. NAU8825_I2S_PCM_CTRL_2 (0x1D) */
#define NAU8825_I2S_MS_MASK			(0x1 << 3)

/* reg. NAU8825_ADC_DGAIN_CTRL (0x30) */
#define NAU8825_ADC_DGAIN_SFT			0

/* reg. NAU8825_DAC_MUTE_CTRL (0x31) */
#define NAU8825_SOFT_MUTE_MASK		(0x1 << 13)
#define NAU8825_SOFT_MUTE_EN		(0x1 << 13)
#define NAU8825_SOFT_MUTE_DIS		(0x0 << 13)

/* reg. NAU8825_HSVOL_CTRL (0x32) */
#define NAU8825_R_MUTE				(0x1 << 15)
#define NAU8825_R_MUTE_SFT				15
#define NAU8825_L_MUTE				(0x1 << 14)
#define NAU8825_L_MUTE_SFT				14
#define NAU8825_L_HSVOL_SFT				6
#define NAU8825_R_HSVOL_SFT				0

/* reg. NAU8825_CLASS_G_CTRL (0x50) */
#define NAU8825_CLASS_G_RIGHT_SHIFT		2
#define NAU8825_CLASS_G_LEFT_SHIFT		1
#define NAU8825_CLASS_G_SHIFT			0

/* reg. NAU8825_BIAS_ADJ_2 (0x66) */
#define NAU8825_VMID_MASK			(0x1 << 6)
#define NAU8825_VMID_EN				(0x1 << 6)
#define NAU8825_VMID_DIS			(0x0 << 6)

/* reg. NAU8825_DAC_CTRL (0x73) */
#define NAU8825_DAC_R_SFT				13
#define NAU8825_DAC_L_SFT				12
#define NAU8825_DAC_CLK_R_SFT			9
#define NAU8825_DAC_CLK_L_SFT			8

/* reg. NAU8825_BOOST (0x76) */
#define NAU8825_G_BIAS_MASK			(0x1 << 12)
#define NAU8825_G_BIAS_SFT				12
#define NAU8825_G_BIAS_EN			(0x1 << 12)
#define NAU8825_G_BIAS_DIS			(0x0 << 12)

/* Volume Rescale */
#define NAU8825_VOL_RSCL_RANGE			0x36
#define NAU8825_ADC_VOL_RSCL_RANGE		0x256

/* Data format */
#define NAU8825_I2S_DL_16			(0x0 << 2)
#define NAU8825_I2S_DL_20			(0x1 << 2)
#define NAU8825_I2S_DL_24			(0x2 << 2)
#define NAU8825_I2S_DL_32			(0x3 << 2)

enum {
	NAU8825_INTERNALCLOCK = 0,
	NAU8825_MCLK,
};

#define NAU8825_RATES	SNDRV_PCM_RATE_8000_192000
#define NAU8825_FORMATS	(SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_S20_3LE \
			 | SNDRV_PCM_FMTBIT_S24_3LE | SNDRV_PCM_FMTBIT_S32_LE)

struct nau8825_priv {
	struct snd_soc_codec *codec;
	struct nau8825_platform_data pdata;
	struct regmap *regmap;
	struct i2c_client *i2c;
	struct snd_soc_jack *hp_jack;
	struct snd_soc_jack *mic_jack;
	struct delayed_work delayed_work;

	struct workqueue_struct *workqueue;
	struct mutex mutex;
	unsigned int irq;
	bool jd_status;
	bool bp_status;
	int	jack_type;
};
#endif	/* _NAU8825_H */
