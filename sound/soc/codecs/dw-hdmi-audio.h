/*
 * dw-hdmi-audio.h -- DW HDMI ALSA SoC Audio driver
 *
 * Copyright 2011-2012 DesignerWare Products
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#ifndef _DW_HDMI_AUDIO_H
#define _DW_HDMI_AUDIO_H

int dw_hdmi_jack_detect(struct snd_soc_codec *codec_dai,
			struct snd_soc_jack *jack);

#endif
