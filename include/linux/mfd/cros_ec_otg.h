/*
 * cros_ec_pd - Chrome OS EC Power Delivery Device Driver
 *
 * Copyright (C) 2015 Google, Inc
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

#ifndef __LINUX_MFD_CROS_EC_OTG_H
#define __LINUX_MFD_CROS_EC_OTG_H

#include <linux/mfd/cros_ec_commands.h>

enum cros_ec_otg_data_role {
	DATA_ROLE_UFP = 0,
	DATA_ROLE_DFP = 1
};

struct cros_ec_otg_data {
	struct device *dev;

	struct delayed_work work;
	struct workqueue_struct *workqueue;

	int num_ports;
};



#endif /* __LINUX_MFD_CROS_EC_OTG_H */
