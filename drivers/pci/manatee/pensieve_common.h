/*
   pensieve_common.h
	- Common state for the PCI device.

   Copyright 2021  Abhishek Bhardwaj <abhishekbh@chromium.org>

   This program is free software: you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation, either version 3 of the License, or
   (at your option) any later version.
   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.
   You should have received a copy of the GNU General Public License
   along with this program.  If not, see <http://www.gnu.org/licenses/>.  
 */

#ifndef PENSIEVE_COMMON_H
#define PENSIEVE_COMMON_H

#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/idr.h>
#include <linux/spinlock.h>
#include <linux/types.h>

#define DRIVER_NAME "pensieve"

#define PENSIEVE_VENDOR_ID 0x1AE0
#define PENSIEVE_DEVICE_ID 0x1234

struct pensieve_driver_priv {
        // BARs for the PCI device.
	u8 __iomem *hwmem;

	// Maps a UID to kernel memory allocated in response to
	// |PENSIEVE_IOCTL_SEND|.
	struct idr kernel_mem_map;

	struct cdev cdev;

        int dev_major;

        struct device *pensieve_device;
        struct class *pensieve_class;

	spinlock_t lock;
};

struct pensieve_driver_priv* get_driver_data(void);

#endif
