/* SPDX-License-Identifier: (GPL-2.0-only OR BSD-3-Clause) */
/*
 *Copyright(c) 2021 Mediatek
 *
 * Author: Bo Pan <bo.pan@mediatek.com>
 */

#ifndef __IPC_DAI_MEDIATEK_H__
#define __IPC_DAI_MEDIATEK_H__

//#include <linux/types.h>
#include <sound/sof/header.h>

struct sof_ipc_dai_afe_params {
	struct sof_ipc_hdr hdr;

	u32 channels;
	u32 rate;
	u32 format;
	u32 stream_id;

	u32 reserved[4]; /* reserve for future */
} __packed;

#endif /* __IPC_DAI_MEDIATEK_H__ */

