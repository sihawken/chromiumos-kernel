/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Common state for the PCI device.
 *
 * Copyright (C) 2021 Google, Inc.
 *
 * Author: Abhishek Bhardwaj <abhishekbh@chromium.org>
 */

#ifndef PENSIEVE_COMMON_H_
#define PENSIEVE_COMMON_H_

#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/mutex.h>
#include <linux/types.h>

#define DRIVER_NAME "pensieve"

#define PENSIEVE_VENDOR_ID 0x1AE0
#define PENSIEVE_DEVICE_ID 0x1234

struct pensieve_driver_priv {
	// BARs for the PCI device.
	u8 __iomem *hwmem;

	struct cdev cdev;

	int dev_major;

	u64 next_mem_id;

	struct device *pensieve_device;
	struct class *pensieve_class;

	struct mutex lock;
};

struct pensieve_driver_priv *get_driver_data(void);

#endif
