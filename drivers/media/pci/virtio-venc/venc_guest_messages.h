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

#ifndef _LINUX_VIRTIO_VENC_VENC_GUEST_REQUESTS_H
#define _LINUX_VIRTIO_VENC_VENC_GUEST_REQUESTS_H

#include <linux/types.h>

#define VENC_GUEST_MSG_TYPE_QUERY 1
#define VENC_GUEST_MSG_TYPE_START_SESSION 2
#define VENC_GUEST_MSG_TYPE_QUEUE_BUFFER 3
#define VENC_GUEST_MSG_TYPE_STOP_SESSION 4

#define VENC_GUEST_NUM_PLANES 3

#define VENC_GUEST_BUFFER_TYPE_SRC 1
#define VENC_GUEST_BUFFER_TYPE_DST 2

#define VENC_GUEST_SESSION_ID_NONE 0

struct venc_guest_msg_query {
	__le32 reserved[2];
};

struct venc_guest_queue_plane_format_desc {
	__le32 bytesperline;
	__le32 sizeimage;
};

struct venc_guest_queue_format_desc {
	__le32 fourcc;
	__le32 width;
	__le32 height;
	__le32 num_planes;
	struct venc_guest_queue_plane_format_desc
		plane_format[VENC_GUEST_NUM_PLANES];
};

struct venc_guest_msg_start_session {
	struct venc_guest_queue_format_desc src_format;
	__le32 src_min_buffers;
	struct venc_guest_queue_format_desc dst_format;
	__le32 dst_min_buffers;
};

struct venc_guest_msg_stop_session {
	__le32 reserved[2];
};

struct venc_guest_plane_buffer_desc {
	__le32 handle;
	__le32 offset;
	__le32 length;
	__le32 reserved;
};

struct venc_guest_msg_queue_buffer {
	__le32 buffer_id;
	__le32 buffer_type;
	__le64 timestamp;
	__le32 num_planes;
	__le32 reserved;
	struct venc_guest_plane_buffer_desc planes[VENC_GUEST_NUM_PLANES];
};

union venc_guest_msg_body {
	struct venc_guest_msg_query query;
	struct venc_guest_msg_start_session start_session;
	struct venc_guest_msg_queue_buffer queue_buffer;
	struct venc_guest_msg_stop_session stop_session;
};

struct venc_guest_msg {
	__le32 type;
	__le32 session_id;
	__le32 reserved[2];
	union venc_guest_msg_body body;
};

#endif
