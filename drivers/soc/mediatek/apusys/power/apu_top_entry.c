// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/device.h>
#include <linux/module.h>
#include <linux/platform_device.h>

#include "apu_top_entry.h"

int g_apupw_drv_ver;

static int __init apu_top_entry_init(void)
{
	int ret = 0;

	ret |= apu_top_3_init();
	return ret;
}

static void __exit apu_top_entry_exit(void)
{
	apu_top_3_exit();
}

module_init(apu_top_entry_init);
module_exit(apu_top_entry_exit);
MODULE_LICENSE("GPL");
