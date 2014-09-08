/*
 * Copyright (C) 2014 Google, Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef _DRV_CROS_EC_DEV_H_
#define _DRV_CROS_EC_DEV_H_

struct cros_ec_device;

/*
 * struct cros_ec_dev - ChromeOS EC device entry point
 *
 * @ec_name: name of EC device (e.g. 'cros-ec', 'cros-pd', ...)
 * @vdev: Device pointer for virtual comms device
 * @cdev: Character device structure for virtual comms device
 * @ec_dev: cros_ec_device structure to talk to the physical device
 * @id: device id, used as minor number.
 */
struct cros_ec_dev {
	const char *ec_name;
	struct device *vdev;
	struct cdev cdev;
	struct cros_ec_device *ec_dev;
	u16 cmd_offset;
	int id;
};


void ec_dev_sysfs_init(struct cros_ec_dev *);
void ec_dev_sysfs_remove(struct cros_ec_dev *);

void ec_dev_lightbar_init(struct cros_ec_dev *);
void ec_dev_lightbar_remove(struct cros_ec_dev *);

#endif	/* _DRV_CROS_EC_DEV_H_ */
