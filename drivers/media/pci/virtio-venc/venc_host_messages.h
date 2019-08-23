// SPDX-License-Identifier: GPL-2.0
/*
 * Virtio Video Encoder
 *
 * Copyright 2019 Google LLC.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */

#ifndef _LINUX_VIRTIO_VENC_VENC_HOST_REQUESTS_H
#define _LINUX_VIRTIO_VENC_VENC_HOST_REQUESTS_H

#include <linux/types.h>

#define VENC_HOST_MSG_TYPE_QUERY_RESP 1
#define VENC_HOST_MSG_TYPE_START_SESSION_RESP 2
#define VENC_HOST_MSG_TYPE_PROCESSED_BUFFER 3
#define VENC_HOST_MSG_TYPE_STOP_SESSION_RESP 4

#define VENC_HOST_MSG_RESULT_SUCCESS 0
#define VENC_HOST_MSG_RESULT_ERROR_UNKNOWN 1

#define VENC_HOST_NUM_FORMATS 32

struct venc_range {
	__le32 min;
	__le32 max;
	__le32 step;
};

struct venc_host_format_desc {
	__le32 fourcc;
	// Not all coded formats can be used with all raw formats and vice
	// versa. Describe the supported combinations using a bitmask.
	// For coded formats: Bit (1 << N) corresponds to raw_formats[N].
	// For raw formats: Bit (1 << N) corresponds to coded_formats[N].
	__le32 mask; // entry invalid if 0
	// For coded formats: Stream coded resolution.
	// For raw formats: Frame buffer resolution.
	struct venc_range width;
	struct venc_range height;
};

struct venc_host_msg_query_resp {
	struct venc_host_format_desc coded_formats[VENC_HOST_NUM_FORMATS];
	struct venc_host_format_desc raw_formats[VENC_HOST_NUM_FORMATS];
};

struct venc_host_msg_start_session_resp {
	__le32 reserved[2];
};

struct venc_host_msg_stop_session_resp {
	__le32 reserved[2];
};

struct venc_host_msg_processed_buffer {
	__le32 buffer_type;
	__le32 buffer_id;
	__le64 timestamp;
	__le32 bytesused;
	__le32 reserved;
};

union venc_host_msg_body {
	struct venc_host_msg_query_resp query_resp;
	struct venc_host_msg_start_session_resp start_session_resp;
	struct venc_host_msg_processed_buffer processed_buffer;
	struct venc_host_msg_stop_session_resp stop_session_resp;
};

struct venc_host_msg {
	__le32 type;
	__le32 result;
	__le32 session_id;
	__le32 reserved; /* for 64-bit alignment */
	union venc_host_msg_body body;
};

#endif
