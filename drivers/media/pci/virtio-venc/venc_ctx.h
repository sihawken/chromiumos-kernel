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

#ifndef _LINUX_VIRTIO_VENC_VENC_CTX_H
#define _LINUX_VIRTIO_VENC_VENC_CTX_H

#include <linux/mutex.h>
#include <linux/virtio.h>
#include <linux/workqueue.h>
#include <media/v4l2-device.h>

struct virtio_venc;

struct venc_buf {
	struct vb2_v4l2_buffer b;
	unsigned int buffer_id;
};

struct venc_ctx {
	struct virtio_venc *dev;
	struct v4l2_fh fh;
	struct list_head list_entry;

	struct v4l2_pix_format_mplane src_format;
	unsigned int src_min_num_buffers;
	struct v4l2_pix_format_mplane dst_format;
	unsigned int dst_min_num_buffers;

	struct vb2_queue vq_src;
	struct list_head src_queue;
	// TODO(alexlau): Support crop.
	struct v4l2_rect src_crop;

	struct vb2_queue vq_dst;
	struct list_head dst_queue;

	unsigned int session_id;
	unsigned int next_buffer_id;

	struct venc_buf *src_bufs[VB2_MAX_FRAME];
	struct venc_buf *dst_bufs[VB2_MAX_FRAME];
};

static inline struct venc_ctx *fh_to_ctx(struct v4l2_fh *fh)
{
	return container_of(fh, struct venc_ctx, fh);
}

static inline struct venc_buf *vb_to_buf(struct vb2_buffer *vb)
{
	return (struct venc_buf *)vb;
}

static inline struct vb2_buffer *buf_to_vb(struct venc_buf *buf)
{
	return (struct vb2_buffer *)buf;
}

#endif
