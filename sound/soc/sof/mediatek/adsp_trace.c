// SPDX-License-Identifier: (GPL-2.0-only OR BSD-3-Clause)
//
// Copyright 2021 Mediatek
//
// Author: YC Hung <yc.hung@mediatek.com>
//
// trace interface for audio DSP on mt8192


#include <linux/module.h>
#include <sound/sof.h>
#include <sound/sof/xtensa.h>
#include "adsp_ipc.h"
#include "adsp_reg.h"
#include "adsp_helper.h"
#include "adsp_clk.h"
#include "adsp_helper.h"

#include "../ops.h"
#include "../sof-audio.h"


int mt8192_dsp_trace_init(struct snd_sof_dev *sdev, u32 *stream_tag)
{
	// TODO
	//struct device *dev = sdev->dev;
	//struct adsp_priv *priv = sdev->pdata->hw_pdata;
	int ret = 0;
	return ret;
}

int mt8192_dsp_trace_release(struct snd_sof_dev *sdev)
{
	// TODO
	return -ENODEV;
}

int mt8192_dsp_trace_trigger(struct snd_sof_dev *sdev, int cmd)
{
	// TODO
	return 0;
}
