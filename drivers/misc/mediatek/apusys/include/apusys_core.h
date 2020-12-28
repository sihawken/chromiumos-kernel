/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */
#ifndef __APUSYS_CORE_H__
#define __APUSYS_CORE_H__

#include "mdw_drv.h"

struct apusys_core_info {
	struct dentry *dbg_root;
};

/* declare init/exit func at other module */
int apusys_post_init(void);
void apusys_post_exit(void);
int apu_power_drv_init(struct apusys_core_info *info);
void apu_power_drv_exit(void);
int apu_ctrl_rpmsg_init(struct apusys_core_info *info);
void apu_ctrl_rpmsg_exit(void);
int mdw_init(struct apusys_core_info *info);
void mdw_exit(void);
int mem_alloc_init(struct apusys_core_info *info);
void mem_alloc_exit(void);

/*
 * init function at other modulses
 * call init function in order at apusys.ko init stage
 */
static int (*apusys_init_func[])(struct apusys_core_info *) = {
	apu_power_drv_init,
	apu_ctrl_rpmsg_init,
};

/*
 * exit function at other modulses
 * call exit function in order at apusys.ko exit stage
 */
static void (*apusys_exit_func[])(void) = {
	apu_ctrl_rpmsg_exit,
	apu_power_drv_exit,
};

/*
 * init function at other modulses
 * call init function in order at apusys.ko init stage
 */
static int (*apusys_post_init_func[])(struct apusys_core_info *) = {
	mem_alloc_init,
	mdw_init,
};

/*
 * exit function at other modulses
 * call exit function in order at apusys.ko exit stage
 */

static void (*apusys_post_exit_func[])(void) = {
	mdw_exit,
	mem_alloc_exit,
};

#endif
