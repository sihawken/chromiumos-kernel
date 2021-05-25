/* SPDX-License-Identifier: BSD-3-Clause
 *
 * Copyright 2021 Mediatek
 *
 * Author: Bo Pan <bo.pan@mediatek.com>
 */

#ifndef __IPC_DAI_MEDIATEK_H__
#define __IPC_DAI_MEDIATEK_H__

//#include <linux/types.h>
#include <sound/sof/header.h>

struct sof_ipc_dai_afe_params {
	struct sof_ipc_hdr hdr;

	uint32_t channels;
	uint32_t rate;
	uint32_t format;
	uint32_t stream_id;

	uint32_t reserved[4]; /* reserve for future */
} __attribute__((packed));

#endif /* __IPC_DAI_MEDIATEK_H__ */

