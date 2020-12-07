/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#ifndef __APUSYS_APU_CMD_H__
#define __APUSYS_APU_CMD_H__

#define FLAG_SUBGRAPH_FD_MAP (1UL << 31)

#define HDR_FLAG_MASK_POWER_SAVE (1ULL << 0)
#define HDR_FLAG_MASK_FENCE_EXEC (1ULL << 1)
#define HDR_FLAG_MASK_MULTI (3ULL << 62)
#define HDR_FLAG_MASK_STATUS_OFS (2)
#define HDR_FlAG_MASK_STATUS_BMP (0xFULL << HDR_FLAG_MASK_STATUS_OFS)

enum {
	HDR_FLAG_EXEC_STATUS_OK = 0,
	HDR_FLAG_EXEC_STATUS_ABORT = 1,
	HDR_FLAG_EXEC_STATUS_HWERROR = 2,
};

struct apu_cmd_hdr {
	unsigned long long magic;
	unsigned long long uid;
	unsigned char version;
	unsigned char priority;
	unsigned short hard_limit;
	unsigned short soft_limit;
	unsigned short pid;
	unsigned long long flags;
	unsigned int num_sc;
	unsigned int ofs_scr_list;     // successor list offset
	unsigned int ofs_pdr_cnt_list; // predecessor count list offset
	unsigned int scofs_list_entry; // subcmd offset's list offset
} __attribute__((__packed__));

struct apu_fence_hdr {
	unsigned long long fd;
	unsigned int total_time;
	unsigned int status;
} __attribute__((__packed__));

#endif
