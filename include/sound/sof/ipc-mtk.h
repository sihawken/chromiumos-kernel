// SPDX-License-Identifier: (GPL-2.0-only OR BSD-3-Clause)
//
// Copyright 2021 Mediatek
//

#ifndef __INCLUDE_SOUND_SOF_IPC_MTK_H__
#define __INCLUDE_SOUND_SOF_IPC_MTK_H__

#include <sound/sof/header.h>

struct sof_ipc_test {
	struct sof_ipc_reply rhdr;
	int count;
} __packed;

struct sof_ipi_test_msg {
	struct sof_ipc_cmd_hdr hdr;
	u32 count;
} __packed;

#endif
