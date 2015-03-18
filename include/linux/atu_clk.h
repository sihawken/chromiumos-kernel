/*
 * Atu Clock Header File
 *
 * Copyright (C) 2015 Imagination Technologies Ltd.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 */

#ifndef _ATU_CLK_H
#define _ATU_CLK_H

#include <linux/time.h>
#include <linux/types.h>

struct cyclecounter;

extern u64 atu_get_current_time(void);
extern int frc_cnt_to_atu(u32 frccnt, u64 *patu);
extern int atu_to_frc_cnt(u64 atu_val, u32 *pfrc_cnt);
extern int relative_atu_to_frc_cnt(u64 atu, u32 *pfrc, u64 min_nsec);
extern int atu_timecounter_register(struct cyclecounter *pcc);
extern int atu_timecounter_unregister(struct cyclecounter *pcc);

#endif /* _ATU_CLK_H */
