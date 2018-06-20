/*
 * wilco_ec - Access to the Chrome OS Wilco Embedded Controller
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

#ifndef __WILCO_EC_H__
#define __WILCO_EC_H__

#include <linux/device.h>

/* Max number of bytes in protocol data payload */
#define EC_PROTO_DATA_LEN 32

struct wilco_ec_device {
	struct device *dev;
	struct mutex lock;

	/* Input and output buffers */
	u8 *request_data;
	u8 *response_data;
	size_t request_len;
	size_t response_len;

	/* IO ports used for the mailbox protocol */
	struct resource *io_command;
	struct resource *io_data;
	struct resource *io_packet;
};

extern struct attribute_group wilco_ec_attr_group;
extern struct bin_attribute wilco_ec_attr_raw;

/**
 * wilco_ec_send_command
 *
 * Send a command request to the EC and receive the response.
 *
 * @ec:            Wilco EC device
 * @command:       Command to execute
 * @request_data:  Request data buffer
 * @request_len:   Number of bytes in request data buffer
 * @response_data: Response data buffer
 * @response_len:  Number of bytes in response data buffer
 * @ignore_len:    Ignore bytes of response data at start
 *
 * @return number of bytes received, negative error code on failure
 */
int wilco_ec_send_command(
	struct wilco_ec_device *ec, u8 command,
	const u8 *request_data, size_t request_len,
	u8 *response_data, size_t response_len,
	int ignore_len);

/**
 * wilco_ec_simple_command
 *
 * Send a basic EC command with a one byte parameter, ignoring the
 * first byte of returned data because that is the common behavior.
 *
 * @ec:      Wilco EC device
 * @command: Command to execute
 * @param:   Command parameter to send
 * @data:    Response data buffer
 * @len:     Number of bytes in response data buffer
 *
 * @return number of bytes received, negative error code on failure
 */
static inline int wilco_ec_simple_command(
	struct wilco_ec_device *ec, u8 command,
	u8 param, u8 *data, size_t len)
{
	return wilco_ec_send_command(ec, command, &param,
				     sizeof(param), data, len, 1);
}

#endif /* __WILCO_EC_H__ */
