/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */
#ifndef APU_CORE_H
#define APU_CORE_H

struct apusys_core_info {
	struct dentry *dbg_root;
};

/* declare init/exit func at other module */
int apu_power_drv_init(struct apusys_core_info *info);
void apu_power_drv_exit(void);
int sw_logger_init(struct apusys_core_info *info);
void sw_logger_exit(void);
//int power_remote_init(struct apusys_core_info *info);
//void power_remote_exit(void);
int mdw_init(struct apusys_core_info *info);
void mdw_exit(void);
int apumem_init(struct apusys_core_info *info);
void apumem_exit(void);
int apu_rproc_init(struct apusys_core_info *info);
void apu_rproc_exit(void);

/*
 * init function at other modulses
 * call init function in order at apusys.ko init stage
 */
static int (*apusys_init_func[])(struct apusys_core_info *) = {
	apu_power_drv_init,
	sw_logger_init,
	//power_remote_init,
	apumem_init,
	mdw_init,
	apu_rproc_init,
};

/*
 * exit function at other modulses
 * call exit function in order at apusys.ko exit stage
 */
static void (*apusys_exit_func[])(void) = {
	apu_rproc_exit,
	mdw_exit,
	apumem_exit,
	//power_remote_exit,
	sw_logger_exit,
	apu_power_drv_exit,
};
#endif
