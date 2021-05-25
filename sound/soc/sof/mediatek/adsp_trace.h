/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Copyright 2021 Mediatek
 *
 * Header file for the DSP TRACE implementation
 */

#ifndef ADSP_TRACE_H
#define ADSP_TRACE_H

#include <linux/device.h>
#include <linux/types.h>
#include <linux/mailbox_controller.h>
#include <linux/mailbox_client.h>
#include <sound/sof.h>
#include <sound/sof/ipc-mtk.h>
#include "adsp_reg.h"
#include "../ops.h"

/*
 * Trace Control.
 */
int mt8195_dsp_trace_init(struct snd_sof_dev *sdev, u32 *stream_tag);
int mt8195_dsp_trace_release(struct snd_sof_dev *sdev);
int mt8195_dsp_trace_trigger(struct snd_sof_dev *sdev, int cmd);

#endif /* ADSP_IPC_H */
