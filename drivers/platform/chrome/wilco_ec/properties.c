// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright 2019 Google LLC
 */

#include "properties.h"

struct ec_property_get_request {
	u8 property_id[4];
	u8 length;
} __packed;

struct ec_property_set_request {
	u8 property_id[4];
	u8 length;
	u8 data[WILCO_EC_PROPERTY_MAX_SIZE];
} __packed;

struct ec_property_response {
	u8 status;
	u8 op;
	u8 property_id[4];
	u8 length;
	u8 data[WILCO_EC_PROPERTY_MAX_SIZE];
} __packed;

/* Store a 32 bit property ID into an array or a field in a struct, LSB first */
static inline void fill_property_id(u32 property_id, u8 field[])
{
	field[0] =  property_id        & 0xff;
	field[1] = (property_id >> 8)  & 0xff;
	field[2] = (property_id >> 16) & 0xff;
	field[3] = (property_id >> 24) & 0xff;
}

int wilco_ec_get_property(struct wilco_ec_device *ec,
			  struct ec_property_get_msg *prop_msg)
{
	int ret;
	struct ec_property_get_request rq;
	struct ec_property_response rs;
	struct wilco_ec_message ec_msg;

	fill_property_id(prop_msg->property_id, (u8 *)&rq.property_id);
	rq.length = 0;

	ec_msg.type = WILCO_EC_MSG_PROPERTY;
	ec_msg.flags = WILCO_EC_FLAG_RAW;
	ec_msg.command = OP_GET;
	ec_msg.request_data = &rq;
	ec_msg.request_size = sizeof(rq);
	ec_msg.response_data = &rs;
	ec_msg.response_size = sizeof(rs);
	ret = wilco_ec_mailbox(ec, &ec_msg);
	if (ret < 0)
		return ret;

	if (rs.status)
		return -EIO;
	if (rs.op != OP_GET)
		return -EBADMSG;

	memcpy(prop_msg->data, &rs.data, rs.length);
	prop_msg->length = rs.length;

	return 0;
}

int wilco_ec_set_property(struct wilco_ec_device *ec,
			  struct ec_property_set_msg *prop_msg)
{
	int ret;
	struct ec_property_set_request rq;
	struct ec_property_response rs;
	struct wilco_ec_message ec_msg;

	fill_property_id(prop_msg->property_id, (u8 *)&rq.property_id);
	memcpy(&rq.data, prop_msg->data, prop_msg->length);
	rq.length = prop_msg->length;

	ec_msg.type = WILCO_EC_MSG_PROPERTY;
	ec_msg.flags = WILCO_EC_FLAG_RAW;
	ec_msg.command = prop_msg->op;
	ec_msg.request_data = &rq;
	ec_msg.request_size = sizeof(rq);
	ec_msg.response_data = &rs;
	ec_msg.response_size = sizeof(rs);
	ret = wilco_ec_mailbox(ec, &ec_msg);
	if (ret < 0)
		return ret;

	if (rs.status)
		return -EIO;
	if (rs.op != prop_msg->op)
		return -EBADMSG;
	if (rs.length != prop_msg->length)
		return -EBADMSG;

	return 0;
}

int wilco_ec_get_byte_property(struct wilco_ec_device *ec, u32 property_id,
			       u8 *val)
{
	struct ec_property_get_msg msg;
	int ret;

	msg.property_id = property_id;
	ret = wilco_ec_get_property(ec, &msg);
	if (ret)
		return ret;

	if (msg.length != 1)
		return -EBADMSG;

	*val = msg.data[0];

	return 0;
}

int wilco_ec_set_byte_property(struct wilco_ec_device *ec, u32 property_id,
			       u8 val)
{
	struct ec_property_set_msg msg;

	msg.property_id = property_id;
	msg.op = OP_SET;
	msg.data[0] = val;
	msg.length = 1;

	return wilco_ec_set_property(ec, &msg);
}
