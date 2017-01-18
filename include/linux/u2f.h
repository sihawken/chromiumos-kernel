/*
 * Copyright 2017 Google Inc.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation, version 2 of the
 * License.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef __U2F_H__
#define __U2F_H__

#include <linux/types.h>

/*
 * Transfer an APDU-framed message from the U2F HID transport layer
 * return <0 on failure, output buffer's byte count on success.
 */
typedef int (*u2f_msg_fn)(void *data, size_t buf_size, void *buffer,
			  size_t tx_len);

struct u2f_data {
	u16 vendor_id;
	u16 product_id;
	u2f_msg_fn u2f_msg;
};

#endif /* __U2F_H__ */
