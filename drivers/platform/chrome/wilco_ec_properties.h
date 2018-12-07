/* SPDX-License-Identifier: GPL-2.0 */
/*
 * wilco_ec_properties - set/get properties of Wilco Embedded Controller
 *
 * Copyright 2018 Google LLC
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

#ifndef WILCO_EC_PROPERTIES_H
#define WILCO_EC_PROPERTIES_H

#include <linux/ctype.h>
#include <linux/kobject.h>
#include <linux/device.h>
#include "wilco_ec.h"
#include "wilco_ec_sysfs_util.h"

#define PID_GLOBAL_MIC_MUTE_LED			0x0676
#define PID_FN_LOCK				0x067b
#define PID_NIC					0x04ea
#define PID_EXT_USB_PORT_EN			0x0612
#define PID_WIRELESS_SW_WLAN			0x0620
#define PID_AUTO_BOOT_ON_TRINITY_DOCK_ATTACH	0x0725
#define PID_ICH_AZALIA_EN			0x0a07
#define PID_SIGN_OF_LIFE_KBBL			0x058f

/**
 * enum get_set_sync_op - three different subcommands for WILCO_EC_MSG_PROPERTY.
 *
 * OP_GET requests the property from the EC. OP_SET and OP_SYNC do the exact
 * same thing from our perspective, of saving a property.
 */
enum get_set_sync_op {
	OP_GET = 0,
	OP_SET = 1,
	OP_SYNC = 4
};

/**
 * struct property_attribute - A attribute representing an EC property
 * @kobj_attr: The underlying kobj_attr that is registered with sysfs
 * @levels_deep: Number of directories below GOOG000C:00 does this attr live
 * @pid: Property ID of this property
 * @op: Either OP_SET or OP_SYNC, whichever this property uses
 */
struct property_attribute {
	struct kobj_attribute kobj_attr;
	int levels_deep;
	u32 pid;
	enum get_set_sync_op op;
};

/**
 * get_ec_property() - Query a property from the EC
 * @ec: EC device to query
 * @property_id: Property ID
 * @result_length: Number of bytes expected in result
 * @result: Destination buffer for result
 *
 * Return: Number of bytes received, negative error code on failure.
 */
int get_ec_property(struct wilco_ec_device *ec, u32 property_id,
		    u8 result_length, u8 *result);

/**
 * set_ec_property() - Set a property on EC
 * @ec: EC device to use
 * @op: either OP_SET or OP_SYNC
 * @property_id: Property ID
 * @length: Number of bytes of args
 * @data: Buffer of args
 *
 * Return: Number of bytes received, negative error code on failure
 */
int set_ec_property(struct wilco_ec_device *ec, enum get_set_sync_op op,
		    u32 property_id, u8 length, u8 *data);

/**
 * get_boolean_ec_property() - Get a boolean property from EC.
 * @dev: EC device to use
 * @property_id: Property ID
 * @result: Destination buffer to be filled, either "0" or "1" in ASCII
 *
 * Return: Number or bytes copied into result, negative error code on failure.
 */
ssize_t get_boolean_ec_property(struct device *dev, u32 property_id,
				u8 *result);

/**
 * set_boolean_ec_property() - Set a boolean property on EC
 * @dev: EC device to use
 * @op: either OP_SET or OP_SYNC
 * @property_id: Property ID
 * @buf: Source buffer of ASCII string, parseable by kstrtobool()
 * @count: Number of bytes in input buffer
 *
 * Return: Number of bytes consumed from input buffer (all of them),
 *         negative error code on failure.
 */
ssize_t set_boolean_ec_property(struct device *dev, enum get_set_sync_op op,
				u32 property_id, const char *buf, size_t count);

/**
 * wilco_ec_bool_prop_show() - Get a boolean property from the EC
 * @kobj: Kobject representing the directory this attribute lives within
 * @attr: Attribute stored within relevant "struct property_attribute"
 * @buf: Source buffer of ASCII string, parseable by kstrtobool()
 *
 * Return: Number bytes consumed from input buf, negative error code on failure.
 */
ssize_t wilco_ec_bool_prop_show(struct kobject *kobj,
				struct kobj_attribute *attr, char *buf);

/**
 * wilco_ec_bool_prop_store() - Store a boolean property on the EC
 * @kobj: Kobject representing the directory this attribute lives within
 * @attr: Attribute stored within relevant "struct property_attribute"
 * @buf: Destination buffer to be filled, either "0" or "1" in ASCII
 * @count: Number of bytes in input buffer
 *
 * Return: Number bytes consumed from input buf, negative error code on failure.
 */
ssize_t wilco_ec_bool_prop_store(struct kobject *kobj,
				 struct kobj_attribute *attr, const char *buf,
				 size_t count);

#define BOOL_PROP_KOBJ_ATTR_RW(_name)					\
__ATTR(_name, 0644, wilco_ec_bool_prop_show, wilco_ec_bool_prop_store)

#define BOOL_PROP_KOBJ_ATTR_WO(_name)					\
__ATTR(_name, 0200, NULL, wilco_ec_bool_prop_store)

#define BOOLEAN_PROPERTY_RW_ATTRIBUTE(_op, _ld, _var, _name, _pid)	\
struct property_attribute _var = {					\
	.kobj_attr = BOOL_PROP_KOBJ_ATTR_RW(_name),			\
	.levels_deep = _ld,						\
	.pid = _pid,							\
	.op = _op,							\
}

#define BOOLEAN_PROPERTY_WO_ATTRIBUTE(_op, _ld, _var, _name, _pid)	\
struct property_attribute _var = {					\
	.kobj_attr = BOOL_PROP_KOBJ_ATTR_WO(_name),			\
	.levels_deep = _ld,						\
	.pid = _pid,							\
	.op = _op,							\
}

#endif /* WILCO_EC_PROPERTIES_H */
