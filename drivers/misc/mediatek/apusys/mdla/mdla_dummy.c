// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/module.h>

#include "apusys_core.h"

int mdla_init(struct apusys_core_info *info)
{
	return 0;
}

void mdla_exit(void)
{
	return;
}

MODULE_AUTHOR("SS5");
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("MDLA driver");
