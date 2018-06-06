/* Common logging utilities for the Gasket driver framework.
 *
 * Copyright (C) 2018 Google, Inc.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/pci.h>
#include <linux/printk.h>

#ifndef _GASKET_LOGGING_H_
#define _GASKET_LOGGING_H_

/* TODO(crbug.com/830049): Remove these or use a #define flag to conditionally
 * use them.
 */

/* Base macro; other logging can/should be built on top of this. */
#define gasket_dev_log(level, device, pci_dev, format, arg...)

/* "No-device" logging macros. */
#define gasket_nodev_log(level, format, arg...)

#define gasket_nodev_debug(format, arg...)

#define gasket_nodev_info(format, arg...)

#define gasket_nodev_warn(format, arg...)

#define gasket_nodev_error(format, arg...)

/* gasket_dev logging macros */
#define gasket_log_info(gasket_dev, format, arg...)

#define gasket_log_warn(gasket_dev, format, arg...)

#define gasket_log_error(gasket_dev, format, arg...)

#define gasket_log_debug(gasket_dev, format, arg...)

#endif
