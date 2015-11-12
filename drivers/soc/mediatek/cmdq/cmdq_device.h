/*
 * Copyright (c) 2015 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef __CMDQ_DEVICE_H__
#define __CMDQ_DEVICE_H__

#include <linux/device.h>
#include <linux/platform_device.h>

#include "cmdq_def.h"

struct cmdq_context;

struct cmdq_device {
	void __iomem	*base_va;
	unsigned long	base_pa;
	u32		irq;
};

int cmdq_dev_init(struct cmdq_context *cqctx);
void cmdq_dev_deinit(struct cmdq_context *cqctx);

#endif	/* __CMDQ_DEVICE_H__ */

