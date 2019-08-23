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

#include "venc.h"
#include "venc_guest_send.h"
#include "venc_guest_messages.h"

static int venc_send_msg(struct virtio_venc *dev, struct venc_guest_msg *msg)
{
	struct scatterlist sg[1];
	int ret;

	WARN_ON(!mutex_is_locked(&dev->venc_lock));

	mutex_lock(&dev->vq_out_lock);

	sg_init_one(sg, msg, sizeof(*msg));
	while ((ret = virtqueue_add_outbuf(dev->vq_out, sg, ARRAY_SIZE(sg), msg,
					   GFP_KERNEL)) == -ENOSPC) {
		mutex_unlock(&dev->vq_out_lock);
		if (!wait_event_timeout(
			    dev->out_waitq,
			    atomic_read((atomic_t *)&dev->vq_out->num_free),
			    HZ)) {
			return -EBUSY;
		}
		mutex_lock(&dev->vq_out_lock);
	}

	if (ret)
		goto error;

	virtqueue_kick(dev->vq_out);
	mutex_unlock(&dev->vq_out_lock);
	return 0;

error:
	kfree(msg);
	mutex_unlock(&dev->vq_out_lock);
	return ret;
}

static int allocate_guest_msg(struct venc_guest_msg **ret)
{
	struct venc_guest_msg *msg = kzalloc(sizeof(*msg), GFP_KERNEL);
	if (!msg)
		return -ENOMEM;
	*ret = msg;
	return 0;
}

int venc_guest_send_msg_query(struct virtio_venc *dev)
{
	struct venc_guest_msg *msg;
	int ret;

	ret = allocate_guest_msg(&msg);
	if (ret)
		return ret;

	msg->type = VENC_GUEST_MSG_TYPE_QUERY;
	msg->session_id = VENC_GUEST_SESSION_ID_NONE;

	return venc_send_msg(dev, msg);
}

int venc_guest_send_msg_queue_buffer(
	struct virtio_venc *dev, unsigned int session_id,
	unsigned int buffer_id, unsigned int buffer_type,
	unsigned int num_planes, unsigned int *plane_handles,
	unsigned int *plane_offsets, unsigned int *plane_lengths)
{
	struct venc_guest_msg *msg;
	struct venc_guest_msg_queue_buffer *qb;
	struct venc_guest_plane_buffer_desc *p;
	int i;
	int ret;

	ret = allocate_guest_msg(&msg);
	if (ret)
		return ret;

	msg->type = VENC_GUEST_MSG_TYPE_QUEUE_BUFFER;
	msg->session_id = session_id;

	qb = &msg->body.queue_buffer;
	qb->buffer_id = buffer_id;
	qb->buffer_type = buffer_type;
	qb->num_planes = num_planes;

	for (i = 0; i < num_planes; i++) {
		p = &qb->planes[i];
		p->handle = plane_handles[i];
		p->offset = plane_offsets[i];
		p->length = plane_lengths[i];
	}

	return venc_send_msg(dev, msg);
}

int venc_guest_send_msg_start_session(struct virtio_venc *dev,
				      unsigned int session_id,
				      struct v4l2_pix_format_mplane *src_format,
				      unsigned int num_src_buffers,
				      struct v4l2_pix_format_mplane *dst_format,
				      unsigned int num_dst_buffers)
{
	struct venc_guest_msg *msg;
	struct venc_guest_queue_format_desc *f;
	int i;
	int ret;

	ret = allocate_guest_msg(&msg);
	if (ret)
		return ret;

	msg->type = VENC_GUEST_MSG_TYPE_START_SESSION;
	msg->session_id = session_id;

	f = &msg->body.start_session.src_format;
	f->fourcc = src_format->pixelformat;
	f->width = src_format->width;
	f->height = src_format->height;
	f->num_planes = src_format->num_planes;
	for (i = 0; i < src_format->num_planes; i++) {
		f->plane_format[i].bytesperline =
			src_format->plane_fmt[i].bytesperline;
		f->plane_format[i].sizeimage =
			src_format->plane_fmt[i].sizeimage;
	}
	msg->body.start_session.src_min_buffers = num_src_buffers;

	f = &msg->body.start_session.dst_format;
	f->fourcc = dst_format->pixelformat;
	f->width = dst_format->width;
	f->height = dst_format->height;
	f->num_planes = dst_format->num_planes;
	for (i = 0; i < dst_format->num_planes; i++) {
		f->plane_format[i].bytesperline =
			dst_format->plane_fmt[i].bytesperline;
		f->plane_format[i].sizeimage =
			dst_format->plane_fmt[i].sizeimage;
	}
	msg->body.start_session.dst_min_buffers = num_dst_buffers;

	return venc_send_msg(dev, msg);
}

int venc_guest_send_msg_stop_session(struct virtio_venc *dev,
				     unsigned int session_id)
{
	struct venc_guest_msg *msg;
	int ret;

	ret = allocate_guest_msg(&msg);
	if (ret)
		return ret;

	msg->type = VENC_GUEST_MSG_TYPE_STOP_SESSION;
	msg->session_id = session_id;

	return venc_send_msg(dev, msg);
}
