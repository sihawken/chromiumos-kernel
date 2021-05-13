/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Copyright 2021 Mediatek
 *
 * Header file for the DSP IPC implementation
 */

#ifndef ADSP_IPC_H
#define ADSP_IPC_H

#include <linux/device.h>
#include <linux/types.h>
#include <linux/mailbox_controller.h>
#include <linux/mailbox_client.h>
#include <sound/sof.h>
#include <sound/sof/ipc-mtk.h>
#include "adsp_reg.h"
#include "../ops.h"

struct mtk_adsp_ipi;

struct mtk_adsp_ipi_ops {
	void (*handle_recv)(struct mtk_adsp_ipi *ipc);
};

struct mtk_adsp_ipi {
	struct mbox_client cl;
	struct mbox_chan *chan;
	struct mtk_adsp_ipi_ops *ops;
	void *private_data;
};

struct adsp_mbox_ch_info {
	u32 id;
	u32 ipi_op_val;
	struct mt8192_priv *priv;
};

int mt8192_ipi_init(struct snd_sof_dev *sdev);
int mt8192_get_window_offset(struct snd_sof_dev *sdev, u32 id);
int mt8192_get_mailbox_offset(struct snd_sof_dev *sdev);
int mt8192_send_msg(struct snd_sof_dev *sdev, struct snd_sof_ipc_msg *msg);
#endif /* ADSP_IPC_H */
