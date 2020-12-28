/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#ifndef __APUSYS_MDW_CMD_H__
#define __APUSYS_MDW_CMD_H__

#include "apu_cmd.h"
#include "mdw_mem.h"
#include "mdw_msg.h"

struct mdw_apu_cmd {
	struct file *file; // Fence sync file
	uint32_t size;
	uint32_t ofs;
	uint64_t kid;
	struct mdw_mem buf;
	struct apu_cmd_hdr *u_hdr;
	struct apu_fence_hdr *uf_hdr;

	pid_t pid;
	pid_t tgid;

	uint64_t start_ts_ns; // create time at ap

	struct list_head u_item; // to usr list
	struct list_head d_item; // to dev list
	struct mdw_usr *usr; // usr
	struct mutex mtx;

	struct mdw_ipi_msg_sync s_msg; // for ipi
};

struct mdw_apu_cmd *mdw_cmd_create(int fd, uint32_t size, uint32_t ofs);
int mdw_cmd_delete(struct mdw_apu_cmd *c);

#endif
