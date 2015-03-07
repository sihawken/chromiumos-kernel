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

#ifndef _TAS5717_H
#define _TAS5717_H

#include <sound/pcm.h>

#define TAS5717_FORMATS			(SNDRV_PCM_FMTBIT_S32_LE | \
					 SNDRV_PCM_FMTBIT_S24_LE | \
					 SNDRV_PCM_FMTBIT_S16_LE)

/* device registers */
#define TAS5717_SDI_REG			0x04
#define TAS5717_SDI_FMT_SHIFT		24
#define TAS5717_SDI_FMT_MASK		(0x0f << TAS5717_SDI_FMT_SHIFT)

#define TAS5717_SYS_CTRL_2_REG		0x05
#define TAS5717_SYS_CTRL_2_SDN_SHIFT	(24 + 6)
#define TAS5717_SYS_CTRL_2_SDN_MASK	(0x01 << TAS5717_SYS_CTRL_2_SDN_SHIFT)

#define TAS5717_SOFT_MUTE_REG		0x06
#define TAS5717_SOFT_MUTE_CH_SHIFT	24
#define TAS5717_SOFT_MUTE_CH_MASK	(0x07 << TAS5717_SOFT_MUTE_CH_SHIFT)

#define TAS5717_MVOL_REG		0x07
#define TAS5717_CH1_VOL_REG		0x08
#define TAS5717_CH2_VOL_REG		0x09
#define TAS5717_VOL_SHIFT		16

#define TAS5717_OSC_TRIM_REG		0x1b
#define TAS5717_OSC_TRIM_SHIFT		24
#define TAS5717_OSC_TRIM_MASK		(0xff << TAS5717_OSC_TRIM_SHIFT)

#endif /* _TAS5717_H */
