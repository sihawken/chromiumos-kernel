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

#ifndef _LINUX_VIRTIO_VENC_VENC_GUEST_SEND_H
#define _LINUX_VIRTIO_VENC_VENC_GUEST_SEND_H

struct virtio_venc;
struct v4l2_pix_format_mplane;

int venc_guest_send_msg_query(struct virtio_venc *dev);

int venc_guest_send_msg_start_session(struct virtio_venc *dev,
				      unsigned int session_id,
				      struct v4l2_pix_format_mplane *src_format,
				      unsigned int num_src_buffers,
				      struct v4l2_pix_format_mplane *dst_format,
				      unsigned int num_dst_buffers);

int venc_guest_send_msg_queue_buffer(
	struct virtio_venc *dev, unsigned int session_id,
	unsigned int buffer_id, unsigned int buffer_type,
	unsigned int num_planes, unsigned int *plane_handles,
	unsigned int *plane_offsets, unsigned int *plane_lengths);

int venc_guest_send_msg_stop_session(struct virtio_venc *dev,
				     unsigned int session_id);
#endif
