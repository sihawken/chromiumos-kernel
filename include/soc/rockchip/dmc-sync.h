/*
 * Copyright (C) 2014 Google, Inc.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

#ifndef __SOC_ROCKCHIP_DMC_SYNC_H
#define __SOC_ROCKCHIP_DMC_SYNCH

#include <linux/notifier.h>

enum dmc_sync_op {
	SYNC_LOCK = 0,
	SYNC_WAIT,
	SYNC_UNLOCK,
};

enum dmc_enable_op {
	DMC_ENABLE = 0,
	DMC_DISABLE,
};

extern void rockchip_dmc_inc_wait(void);
extern void rockchip_dmc_dec_wait(void);
extern void rockchip_dmc_lock(void);
extern void rockchip_dmc_wait(void);
extern void rockchip_dmc_unlock(void);
extern void rockchip_dmc_enable(void);
extern void rockchip_dmc_disable(void);
extern int rockchip_dmc_register_sync_notifier(struct notifier_block *nb);
extern int rockchip_dmc_unregister_sync_notifier(struct notifier_block *nb);
extern int rockchip_dmc_register_enable_notifier(struct notifier_block *nb);
extern int rockchip_dmc_unregister_enable_notifier(struct notifier_block *nb);


#endif /* __SOC_ROCKCHIP_RK3288_DMC_SYNC_H */
