/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Helper library for property access on the Wilco EC.
 *
 * Copyright 2019 Google LLC
 *
 * A Property is typically a data item that is stored to NVRAM
 * by the EC. Each of these data items has an index associated
 * with it known as the Property ID (PID). Properties may have
 * variable lengths, up to a max of WILCO_EC_PROPERTY_MAX_SIZE
 * bytes. Properties can be simple integers, or they may be more
 * complex binary data.
 */

#include <linux/platform_data/wilco-ec.h>

#define WILCO_EC_PROPERTY_MAX_SIZE	4

/*
 * Properties are accessed with an subcommand, or "op". OP_GET
 * requests the property from the EC. OP_SET and OP_SYNC do the
 * exact same thing from our perspective: save a property. Only
 * one of them works for a given property, so each property uses
 * either OP_GET and OP_SET, or OP_GET and OP_SYNC.
 */
enum get_set_sync_op {
	OP_GET = 0,
	OP_SET = 1,
	OP_SYNC = 4
};


/**
 * struct ec_property_get_msg - Message to retrieve a property.
 * @property_id: PID of property to retrieve.
 * @length: number of bytes received, set by wilco_ec_get_property().
 * @data: actual property data, set by wilco_ec_get_property().
 */
struct ec_property_get_msg {
	u32 property_id;
	int length;
	u8 data[WILCO_EC_PROPERTY_MAX_SIZE];
};

/**
 * struct ec_property_set_msg - Message to save a property.
 * @op: Which subcommand to use, either OP_SET or OP_SYNC
 * @property_id: PID of property to save.
 * @length: number of bytes to save, must not exceed WILCO_EC_PROPERTY_MAX_SIZE.
 * @data: actual property data.
 */
struct ec_property_set_msg {
	enum get_set_sync_op op;
	u32 property_id;
	int length;
	u8 data[WILCO_EC_PROPERTY_MAX_SIZE];
};

/* Both of these will return 0 on success, negative error code on failure */
int wilco_ec_get_property(struct wilco_ec_device *ec,
			  struct ec_property_get_msg *prop_msg);
int wilco_ec_set_property(struct wilco_ec_device *ec,
			  struct ec_property_set_msg *prop_msg);

/* Both of these will return 0 on success, negative error code on failure */
int wilco_ec_get_byte_property(struct wilco_ec_device *ec, u32 property_id,
			       u8 *val);
int wilco_ec_set_byte_property(struct wilco_ec_device *ec, u32 property_id,
			       u8 val);
