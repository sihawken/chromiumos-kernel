// SPDX-License-Identifier: (GPL-2.0-only OR BSD-3-Clause)
//
// Copyright 2021 Mediatek
//
// Author: YC Hung <yc.hung@mediatek.com>
//
// trace interface for audio DSP on mt8195

#include <linux/module.h>
#include <sound/sof.h>
#include <sound/sof/xtensa.h>
#include "../ops.h"
#include "../sof-audio.h"

int mt8195_dsp_trace_init(struct snd_sof_dev *sdev, u32 *stream_tag)
{
	// TODO
	return 0;
}

int mt8195_dsp_trace_release(struct snd_sof_dev *sdev)
{
	// TODO
	return 0;
}

int mt8195_dsp_trace_trigger(struct snd_sof_dev *sdev, int cmd)
{
	// TODO
	return 0;
}
