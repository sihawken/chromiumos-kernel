/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#ifndef __APU_DPIDLE_H__
#define __APU_DPIDLE_H__

#include <linux/rpmsg.h>

void apu_dpidle_power_on_aputop(void);

int apu_dpidle_suspend(void);

int apu_dpidle_resume(void);

int apu_dpidle_init(struct rpmsg_device *rpdev);

void apu_dpidle_exit(void);

#endif /* __APU_DPIDLE_H__ */
