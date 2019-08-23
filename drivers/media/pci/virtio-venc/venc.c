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

#include <linux/delay.h>
#include <linux/dma-buf.h>
#include <linux/fs.h>
#include <linux/module.h>
#include <linux/net.h>
#include <linux/pci_ids.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/videodev2.h>
#include <linux/virtio_config.h>
#include <linux/virtio_ids.h>
#include <linux/virtio_pci.h>
#include <linux/virtio_ring.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-event.h>
#include <media/v4l2-ioctl.h>
#include <media/v4l2-mem2mem.h>
#include <media/videobuf2-dma-sg.h>
#include <media/videobuf2-vmalloc.h>

#include "venc.h"
#include "venc_ctx.h"
#include "venc_guest_messages.h"
#include "venc_guest_send.h"
#include "venc_host_messages.h"

#define venc_debug(fmt, args...)                                               \
	pr_debug("%s:%d: " fmt, __func__, __LINE__, ##args)
#define venc_err(fmt, args...) pr_err("%s:%d: " fmt, __func__, __LINE__, ##args)

static void
venc_host_msg_subscription_init(struct virtio_venc *dev,
				struct venc_host_msg_subscription *sub,
				unsigned int type, unsigned int session_id)
{
	WARN_ON(!mutex_is_locked(&dev->venc_lock));
	memset(sub, 0, sizeof(*sub));
	sub->type = type;
	sub->session_id = session_id;
	init_completion(&sub->completion);
	list_add_tail(&sub->list_entry, &dev->host_msg_subscriptions);
}

static void
venc_host_msg_subscription_wait(struct virtio_venc *dev,
				struct venc_host_msg_subscription *sub)
{
	WARN_ON(!mutex_is_locked(&dev->venc_lock));
	mutex_unlock(&dev->venc_lock);
	wait_for_completion(&sub->completion);
	mutex_lock(&dev->venc_lock);
}

static void venc_host_msg_subscription_notify(struct virtio_venc *dev,
					      struct venc_host_msg *msg)
{
	struct venc_host_msg_subscription *sub, *next;
	WARN_ON(!mutex_is_locked(&dev->venc_lock));
	list_for_each_entry_safe (sub, next, &dev->host_msg_subscriptions,
				  list_entry) {
		if (msg->type == sub->type &&
		    msg->session_id == sub->session_id) {
			complete(&sub->completion);
			list_del(&sub->list_entry);
			break;
		}
	}
}

static int start_session(struct virtio_venc *dev, struct venc_ctx *ctx);
static int stop_session(struct virtio_venc *dev, struct venc_ctx *ctx);

static int venc_queue_setup(struct vb2_queue *q, unsigned int *num_buffers,
			    unsigned int *num_planes, unsigned int sizes[],
			    struct device *alloc_devs[])
{
	struct venc_ctx *ctx = fh_to_ctx(q->drv_priv);
	struct virtio_venc *dev = ctx->dev;
	struct v4l2_pix_format_mplane *format;
	unsigned int i;

	WARN_ON(!mutex_is_locked(&dev->venc_lock));

	switch (q->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		format = &ctx->src_format;
		break;

	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		format = &ctx->dst_format;
		break;

	default:
		return -EINVAL;
	}

	if (*num_buffers < 1)
		*num_buffers = 1;
	else if (*num_buffers > VIDEO_MAX_FRAME)
		*num_buffers = VIDEO_MAX_FRAME;

	*num_planes = format->num_planes;
	for (i = 0; i < *num_planes; ++i) {
		sizes[i] = format->plane_fmt[i].sizeimage;
		if (q->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
			venc_debug("output plane size[%d]: %d", i, sizes[i]);
		} else {
			venc_debug("capture plane size[%d]: %d", i, sizes[i]);
		}
	}
	return 0;
}

static int venc_buf_prepare(struct vb2_buffer *vb)
{
	struct venc_buf *buf = vb_to_buf(vb);
	struct vb2_queue *q = vb->vb2_queue;
	struct venc_ctx *ctx = fh_to_ctx(q->drv_priv);
	struct v4l2_pix_format_mplane *saved_format;
	struct venc_buf **bufs;

	switch (q->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		saved_format = &ctx->src_format;
		bufs = (struct venc_buf **)&ctx->src_bufs;
		break;

	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		saved_format = &ctx->dst_format;
		bufs = (struct venc_buf **)&ctx->dst_bufs;
		break;

	default:
		return -EINVAL;
	}

	// TODO(alexlau): Investigate if this (and other checks) are already done
	// in vb2_qbuf.
	if (saved_format->num_planes != vb->num_planes) {
		return -EINVAL;
	}

	// A buffer with the same index was previously queued.
	// TODO(alexlau): Is this allowed?
	if (bufs[vb->index]) {
		return -EINVAL;
	}

	buf->buffer_id = ctx->next_buffer_id;
	ctx->next_buffer_id++;

	bufs[vb->index] = buf;

	return 0;
}

static void venc_buf_finish(struct vb2_buffer *vb)
{
	struct venc_buf *buf = vb_to_buf(vb);
	struct vb2_queue *q = vb->vb2_queue;
	struct venc_ctx *ctx = fh_to_ctx(q->drv_priv);
	struct virtio_venc *dev = ctx->dev;
	struct venc_buf **bufs;

	WARN_ON(!mutex_is_locked(&dev->venc_lock));

	venc_debug("venc_buf_finish type=%u index=%u", q->type, vb->index);

	switch (q->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		bufs = (struct venc_buf **)&ctx->src_bufs;
		break;

	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		bufs = (struct venc_buf **)&ctx->dst_bufs;
		break;

	default:
		venc_err("unknown queue type");
		return;
	}

	// The buffer should already have been removed when vb2_buffer_done was
	// called.
	if (bufs[vb->index] == buf) {
		venc_err("Buffer at index was still in the array, removing!",
			 vb->index);
		bufs[vb->index] = NULL;
		return;
	}
}

static int get_dma_buf_handle(struct vb2_buffer *vb, unsigned int plane_index,
			      u32 *handle)
{
	struct sg_table *sgt;
	sgt = vb2_dma_sg_plane_desc(vb, plane_index);
	if (IS_ERR(sgt))
		return PTR_ERR(sgt);
	if (sgt->nents != 1)
		return -EINVAL;
	*handle = sg_dma_address(sgt->sgl);
	return 0;
}

static int send_queue_buffer_message_locked(struct virtio_venc *dev,
					    struct venc_ctx *ctx,
					    struct venc_buf *buf)
{
	struct vb2_buffer *vb = buf_to_vb(buf);
	unsigned int i;
	unsigned int buffer_type;
	unsigned int num_planes;
	unsigned int plane_handles[VENC_GUEST_NUM_PLANES];
	unsigned int plane_offsets[VENC_GUEST_NUM_PLANES];
	unsigned int plane_lengths[VENC_GUEST_NUM_PLANES];

	WARN_ON(!mutex_is_locked(&dev->venc_lock));

	venc_debug("send_queue_buffer_locked %u", buf->buffer_id);

	switch (vb->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		buffer_type = VENC_GUEST_BUFFER_TYPE_SRC;
		break;
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		buffer_type = VENC_GUEST_BUFFER_TYPE_DST;
		break;
	default:
		venc_err("unknown queue type");
		return -EINVAL;
	}

	num_planes = vb->num_planes;
	if (num_planes == 0) {
		venc_err("no planes");
		return -EINVAL;
	}

	for (i = 0; i < num_planes; i++) {
		get_dma_buf_handle(vb, i, &plane_handles[i]);
		plane_offsets[i] = vb->planes[i].data_offset;
		plane_lengths[i] = vb->planes[i].length;
	}

	return venc_guest_send_msg_queue_buffer(dev, ctx->session_id,
						buf->buffer_id, buffer_type,
						num_planes, plane_handles,
						plane_offsets, plane_lengths);
}

static void venc_buf_queue(struct vb2_buffer *vb)
{
	struct vb2_queue *q = vb->vb2_queue;
	struct venc_ctx *ctx = fh_to_ctx(q->drv_priv);
	struct virtio_venc *dev = ctx->dev;
	int ret;
	venc_debug("venc_buf_queue type=%u index=%u", q->type, vb->index);

	if (!ctx->session_id) {
		venc_err("Tried to queue buffer %u with no session id",
			 vb->index);
		return;
	}

	ret = send_queue_buffer_message_locked(dev, ctx, vb_to_buf(vb));
	if (ret) {
		venc_err("failed to send queue buffer message: %d", ret);
		return;
	}
}

static int venc_start_streaming(struct vb2_queue *q, unsigned int count)
{
	struct venc_ctx *ctx = fh_to_ctx(q->drv_priv);
	struct virtio_venc *dev = ctx->dev;

	venc_debug("venc_start_streaming count=%u", count);

	// Start session if necessary.  This could be a restart after STREAMOFF was
	// previously called.
	return start_session(dev, ctx);
}

static void venc_stop_streaming(struct vb2_queue *q)
{
	struct venc_ctx *ctx = fh_to_ctx(q->drv_priv);
	struct virtio_venc *dev = ctx->dev;
	struct venc_buf **bufs;
	struct venc_buf *buf;
	unsigned int buffer_type;
	unsigned int i;
	int ret;

	venc_debug("venc_stop_streaming");

	switch (q->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		bufs = (struct venc_buf **)&ctx->src_bufs;
		buffer_type = VENC_GUEST_BUFFER_TYPE_SRC;
		break;

	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		bufs = (struct venc_buf **)&ctx->dst_bufs;
		buffer_type = VENC_GUEST_BUFFER_TYPE_DST;
		break;

	default:
		venc_err("unknown queue type");
		return;
	}

	for (i = 0; i < VB2_MAX_FRAME; i++) {
		buf = bufs[i];
		if (buf == NULL)
			continue;
		bufs[i] = NULL;
		vb2_buffer_done(buf_to_vb(buf), VB2_BUF_STATE_ERROR);
	}

	ret = stop_session(dev, ctx);
	if (ret) {
		venc_err("Failed to stop session: error %d", ret);
	}
}

static const struct vb2_ops venc_queue_ops = {
	.queue_setup = venc_queue_setup,
	.wait_prepare = vb2_ops_wait_prepare,
	.wait_finish = vb2_ops_wait_finish,
	.buf_prepare = venc_buf_prepare,
	.buf_finish = venc_buf_finish,
	.buf_queue = venc_buf_queue,
	.start_streaming = venc_start_streaming,
	.stop_streaming = venc_stop_streaming,
};

static int setup_format(struct v4l2_pix_format_mplane *fmt,
			struct venc_host_format_desc *desc)
{
	WARN_ON(fmt->pixelformat != desc->fourcc);

	// TODO(alexlau): Round up
	if (fmt->width < desc->width.min) {
		fmt->width = desc->width.min;
	} else if (fmt->width > desc->width.max) {
		fmt->width = desc->width.max;
	}
	if (fmt->height < desc->height.min) {
		fmt->height = desc->height.min;
	} else if (fmt->height > desc->height.max) {
		fmt->height = desc->height.max;
	}

	switch (fmt->pixelformat) {
	case V4L2_PIX_FMT_YUV420:
	case V4L2_PIX_FMT_YUV420M:
	case V4L2_PIX_FMT_YVU420:
	case V4L2_PIX_FMT_YVU420M:
		fmt->num_planes = 3;
		fmt->plane_fmt[0].sizeimage = fmt->width * fmt->height;
		fmt->plane_fmt[0].bytesperline = fmt->width;
		fmt->plane_fmt[1].sizeimage = fmt->width * fmt->height / 4;
		fmt->plane_fmt[1].bytesperline = fmt->width / 2;
		fmt->plane_fmt[2].sizeimage = fmt->width * fmt->height / 4;
		fmt->plane_fmt[2].bytesperline = fmt->width / 2;
		break;

	case V4L2_PIX_FMT_NV12:
	case V4L2_PIX_FMT_NV12M:
	case V4L2_PIX_FMT_NV21:
	case V4L2_PIX_FMT_NV21M:
		fmt->num_planes = 2;
		fmt->plane_fmt[0].sizeimage = fmt->width * fmt->height;
		fmt->plane_fmt[0].bytesperline = fmt->width;
		fmt->plane_fmt[1].sizeimage = fmt->width * fmt->height / 2;
		fmt->plane_fmt[1].bytesperline = fmt->width;
		break;

	case V4L2_PIX_FMT_H264:
	case V4L2_PIX_FMT_VP8:
	case V4L2_PIX_FMT_VP9:
		fmt->num_planes = 1;
		fmt->plane_fmt[0].sizeimage = fmt->width * fmt->height * 3;
		break;

	default:
		return -EINVAL;
	}

	return 0;
}

static int init_format_defaults(struct v4l2_pix_format_mplane *fmt,
				struct venc_host_format_desc *desc)
{
	memset(fmt, 0, sizeof(struct v4l2_pix_format_mplane));
	fmt->pixelformat = desc->fourcc;
	fmt->width = desc->width.min;
	fmt->height = desc->height.min;
	return setup_format(fmt, desc);
}

static int file_open(struct file *file)
{
	struct virtio_venc *dev = video_drvdata(file);
	struct venc_ctx *ctx = NULL;
	struct vb2_queue *q;
	int ret;

	venc_debug("file_open");

	/* Initialize ctx */
	ctx = kzalloc(sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;

	v4l2_fh_init(&ctx->fh, video_devdata(file));
	file->private_data = &ctx->fh;
	v4l2_fh_add(&ctx->fh);
	ctx->dev = dev;

	if (!dev->num_raw_formats || !dev->num_coded_formats)
		return -EIO;

	init_format_defaults(&ctx->src_format, &dev->raw_formats[0]);
	ctx->src_crop.width = ctx->src_format.width;
	ctx->src_crop.height = ctx->src_format.height;

	init_format_defaults(&ctx->dst_format, &dev->coded_formats[0]);

	INIT_LIST_HEAD(&ctx->src_queue);
	INIT_LIST_HEAD(&ctx->dst_queue);

	q = &ctx->vq_src;
	q->type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	q->drv_priv = &ctx->fh;
	q->io_modes = VB2_DMABUF;
	q->lock = &dev->venc_lock;
	q->ops = &venc_queue_ops;
	q->mem_ops = &vb2_dma_sg_memops;
	q->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_COPY;
	q->buf_struct_size = sizeof(struct venc_buf);
	q->dev = &dev->virt_dev->dev;
	ret = vb2_queue_init(q);
	if (ret) {
		venc_err("Failed to initialize OUTPUT queue: %d", ret);
		goto error;
	}

	q = &ctx->vq_dst;
	q->type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	q->drv_priv = &ctx->fh;
	q->io_modes = VB2_DMABUF;
	q->lock = &dev->venc_lock;
	q->ops = &venc_queue_ops;
	q->mem_ops = &vb2_dma_sg_memops;
	q->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_COPY;
	q->buf_struct_size = sizeof(struct venc_buf);
	q->dev = &dev->virt_dev->dev;
	ret = vb2_queue_init(q);
	if (ret) {
		venc_err("Failed to initialize CAPTURE queue: %d", ret);
		goto error;
	}

	list_add_tail(&ctx->list_entry, &dev->contexts);
	return 0;

error:
	kfree(ctx);
	return ret;
}

static int file_release(struct file *file)
{
	struct venc_ctx *ctx = fh_to_ctx(file->private_data);
	list_del(&ctx->list_entry);
	v4l2_fh_del(&ctx->fh);
	v4l2_fh_exit(&ctx->fh);
	kfree(ctx);
	return 0;
}

static __poll_t file_poll(struct file *file, poll_table *wait)
{
	return POLLERR;
}

static const struct v4l2_file_operations v4l2_file_ops = {
	.owner = THIS_MODULE,
	.open = file_open,
	.release = file_release,
	.unlocked_ioctl = video_ioctl2,
	.poll = file_poll,
};

static void vq_in_cb(struct virtqueue *vq)
{
	struct virtio_venc *dev = vq->vdev->priv;
	schedule_work(&dev->vq_in_work);
}

static void process_host_msg_query_resp_locked(struct virtio_venc *dev,
					       struct venc_host_msg *msg)
{
	int i;
	int num_formats;
	struct venc_host_msg_query_resp *query_resp;
	struct venc_host_format_desc *format;

	venc_debug("process_host_msg_query_resp_locked");

	query_resp = &msg->body.query_resp;

	memset(dev->coded_formats, 0, sizeof(dev->coded_formats));
	memset(dev->raw_formats, 0, sizeof(dev->raw_formats));

	num_formats = 0;
	for (i = 0; i < VENC_HOST_NUM_FORMATS; i++) {
		format = &query_resp->raw_formats[i];
		if (format->fourcc && format->mask && format->width.min &&
		    format->width.max && format->width.step &&
		    format->height.min && format->height.max &&
		    format->height.step) {
			memcpy(&dev->raw_formats[num_formats++], format,
			       sizeof(struct venc_host_format_desc));
		}
	}
	dev->num_raw_formats = num_formats;

	num_formats = 0;
	for (i = 0; i < VENC_HOST_NUM_FORMATS; i++) {
		format = &query_resp->coded_formats[i];
		if (format->fourcc && format->mask && format->width.min &&
		    format->width.max && format->width.step &&
		    format->height.min && format->height.max &&
		    format->height.step) {
			memcpy(&dev->coded_formats[num_formats++], format,
			       sizeof(struct venc_host_format_desc));
		}
	}
	dev->num_coded_formats = num_formats;

	venc_debug(
		"process_host_msg_query_resp_locked: Got %u raw formats and %u coded formats",
		dev->num_raw_formats, dev->num_coded_formats);

	venc_host_msg_subscription_notify(dev, msg);
}

static struct venc_ctx *get_ctx_locked(struct virtio_venc *dev,
				       unsigned int session_id)
{
	struct venc_ctx *ctx, *next;
	WARN_ON(!mutex_is_locked(&dev->venc_lock));
	list_for_each_entry_safe (ctx, next, &dev->contexts, list_entry) {
		if (ctx->session_id == session_id)
			return ctx;
	}
	return NULL;
}

static void
process_host_msg_start_session_resp_locked(struct virtio_venc *dev,
					   struct venc_host_msg *msg)
{
	struct venc_ctx *ctx = get_ctx_locked(dev, msg->session_id);

	venc_debug("process_host_msg_start_session_resp_locked");

	if (!ctx) {
		// It's possible the file was closed already.
		venc_err("Failed to find context with session id %u",
			 msg->session_id);
		return;
	}

	if (msg->result == 0) {
		venc_debug("Successfully started session %u.", msg->session_id);
	} else {
		venc_debug("Failed to start session %u.", msg->session_id);
		ctx->session_id = 0;
	}

	venc_host_msg_subscription_notify(dev, msg);
}

static void process_host_msg_processed_buffer_locked(struct virtio_venc *dev,
						     struct venc_host_msg *msg)
{
	struct venc_host_msg_processed_buffer *processed_buffer =
		&msg->body.processed_buffer;
	struct venc_ctx *ctx = get_ctx_locked(dev, msg->session_id);
	struct venc_buf **bufs = (struct venc_buf **)&ctx->src_bufs;
	struct venc_buf *buf = NULL;
	struct vb2_buffer *vb;
	unsigned int i;

	venc_debug(
		"process_host_msg_processed_buffer_locked buffer_type=%u id=%u",
		processed_buffer->buffer_type, processed_buffer->buffer_id);

	if (!ctx) {
		// It's possible the file was closed already.
		venc_err("Failed to find context with session id %u",
			 msg->session_id);
		return;
	}

	if (msg->result != 0) {
		venc_err("Received processed buffer error %d", msg->result);
		return;
	}

	switch (processed_buffer->buffer_type) {
	case VENC_GUEST_BUFFER_TYPE_SRC:
		bufs = (struct venc_buf **)&ctx->src_bufs;
		break;
	case VENC_GUEST_BUFFER_TYPE_DST:
		bufs = (struct venc_buf **)&ctx->dst_bufs;
		break;
	default:
		venc_err("Unknown buffer type: %u",
			 processed_buffer->buffer_type);
		break;
	}

	for (i = 0; i < VB2_MAX_FRAME; i++) {
		if (bufs[i] == NULL)
			continue;
		if (bufs[i]->buffer_id != processed_buffer->buffer_id) {
			continue;
		}
		buf = bufs[i];

		// Clear the buffer since we'll be calling vb2_buffer_done.
		bufs[i] = NULL;

		break;
	}

	if (buf == NULL) {
		venc_err(
			"Received processed buffer message but no such buffer with id %u",
			processed_buffer->buffer_id);
		return;
	}

	vb = buf_to_vb(buf);

	if (processed_buffer->buffer_type == VENC_GUEST_BUFFER_TYPE_DST) {
		vb->timestamp = processed_buffer->timestamp;
		vb->planes[0].bytesused = processed_buffer->bytesused;
	}

	vb2_buffer_done(vb, VB2_BUF_STATE_DONE);
}

static void process_host_msg_stop_session_resp_locked(struct virtio_venc *dev,
						      struct venc_host_msg *msg)
{
	struct venc_ctx *ctx = get_ctx_locked(dev, msg->session_id);

	venc_debug("process_host_msg_stop_session_resp_locked");

	if (!ctx) {
		// It's possible the file was closed already.
		venc_err("Failed to find context with session id %u",
			 msg->session_id);
		return;
	}

	if (msg->result == 0) {
		venc_debug("Successfully stopped session %u.", msg->session_id);
	} else {
		venc_debug("Failed to stop session %u: error %u",
			   msg->session_id, msg->result);
		ctx->session_id = 0;
	}

	venc_host_msg_subscription_notify(dev, msg);
}

static void process_host_msg_locked(struct virtio_venc *dev,
				    struct venc_host_msg *msg)
{
	WARN_ON(!mutex_is_locked(&dev->venc_lock));

	switch (msg->type) {
	case VENC_HOST_MSG_TYPE_QUERY_RESP:
		process_host_msg_query_resp_locked(dev, msg);
		break;
	case VENC_HOST_MSG_TYPE_START_SESSION_RESP:
		process_host_msg_start_session_resp_locked(dev, msg);
		break;
	case VENC_HOST_MSG_TYPE_PROCESSED_BUFFER:
		process_host_msg_processed_buffer_locked(dev, msg);
		break;
	case VENC_HOST_MSG_TYPE_STOP_SESSION_RESP:
		process_host_msg_stop_session_resp_locked(dev, msg);
		break;
	default:
		venc_err("Unknown message type %d", msg->type);
	}
}

static int vq_add_inbuf_locked(struct virtqueue *vq,
			       struct venc_host_msg *buffer)
{
	struct scatterlist sg[1];
	sg_init_one(sg, buffer, sizeof(*buffer));
	return virtqueue_add_inbuf(vq, sg, ARRAY_SIZE(sg), buffer, GFP_KERNEL);
}

static void vq_in_work_handler(struct work_struct *work)
{
	struct virtio_venc *dev;
	u32 len;
	struct venc_host_msg *msg;
	bool kick_vq = false;
	dev = container_of(work, struct virtio_venc, vq_in_work);
	mutex_lock(&dev->venc_lock);
	mutex_lock(&dev->vq_in_lock);
	while ((msg = virtqueue_get_buf(dev->vq_in, &len)) != NULL) {
		int ret;
		mutex_unlock(&dev->vq_in_lock);
		process_host_msg_locked(dev, msg);
		/* check_subscription_locked(dev, req); */
		mutex_lock(&dev->vq_in_lock);
		/* Reuse the inqueue entry */
		ret = vq_add_inbuf_locked(dev->vq_in, msg);
		if (ret) {
			venc_err("failed to return inbuf to the host: %d\n",
				 ret);
			continue;
		}
		kick_vq = true;
	}
	if (kick_vq)
		virtqueue_kick(dev->vq_in);
	mutex_unlock(&dev->vq_in_lock);
	mutex_unlock(&dev->venc_lock);
}

static void vq_out_cb(struct virtqueue *vq)
{
	// TODO(alexlau)
}

static void vq_out_work_handler(struct work_struct *work)
{
	// TODO(alexlau)
}

static int init_virtqueues(struct virtio_device *vdev, struct virtio_venc *dev)
{
	vq_callback_t *callbacks[] = { vq_in_cb, vq_out_cb };
	static const char *const names[] = { "in", "out" };
	struct virtqueue *vqs[2];
	int ret;

	ret = virtio_find_vqs(vdev, 2, vqs, callbacks, names, NULL);
	if (ret) {
		venc_err("virtio_find_vqs failed: %d", ret);
		return ret;
	}
	dev->vq_in = vqs[0];
	dev->vq_out = vqs[1];

	mutex_init(&dev->vq_in_lock);
	mutex_init(&dev->vq_out_lock);

	INIT_WORK(&dev->vq_in_work, vq_in_work_handler);
	INIT_WORK(&dev->vq_out_work, vq_out_work_handler);

	init_waitqueue_head(&dev->out_waitq);

	return 0;
}

static int vidioc_querycap(struct file *file, void *priv,
			   struct v4l2_capability *cap)
{
	strlcpy(cap->driver, "virtio_venc", sizeof(cap->driver));
	strlcpy(cap->card, "virtio video encoder", sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info), "PCI: virtio-venc");
	cap->device_caps = video_devdata(file)->device_caps;
	return 0;
}

static int vidioc_enum_fmt(struct file *file, void *priv,
			   struct v4l2_fmtdesc *f)
{
	struct virtio_venc *dev = video_drvdata(file);
	struct venc_host_format_desc *formats;
	unsigned int num_formats;
	unsigned int flags;

	switch (f->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		formats = dev->raw_formats;
		num_formats = dev->num_raw_formats;
		flags = 0;
		break;
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		formats = dev->coded_formats;
		num_formats = dev->num_coded_formats;
		flags |= V4L2_FMT_FLAG_COMPRESSED;
		break;
	default:
		return -EINVAL;
	}

	if (f->index >= num_formats) {
		return -EINVAL;
	}

	f->pixelformat = formats[f->index].fourcc;
	f->flags = flags;

	return 0;
}

static int vidioc_g_fmt(struct file *file, void *priv, struct v4l2_format *f)
{
	struct venc_ctx *ctx = fh_to_ctx(priv);
	switch (f->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		f->fmt.pix_mp = ctx->src_format;
		break;
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		f->fmt.pix_mp = ctx->dst_format;
		break;
	default:
		return -EINVAL;
	}
	return 0;
}

static int vidioc_try_fmt(struct file *file, void *priv, struct v4l2_format *f)
{
	struct venc_ctx *ctx = fh_to_ctx(priv);
	struct virtio_venc *dev = ctx->dev;
	struct v4l2_pix_format_mplane *pix_mp = &f->fmt.pix_mp;

	unsigned int num_formats;
	struct venc_host_format_desc *formats;
	struct venc_host_format_desc *format;

	unsigned int i;

	switch (f->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		num_formats = dev->num_raw_formats;
		formats = dev->raw_formats;
		break;
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		num_formats = dev->num_coded_formats;
		formats = dev->coded_formats;
		break;
	default:
		return -EINVAL;
	}

	for (i = 0; i < num_formats; i++) {
		format = &formats[i];
		if (pix_mp->pixelformat != format->fourcc) {
			continue;
		}
		return setup_format(pix_mp, format);
	}

	// Requested pixel format is not supported.
	return init_format_defaults(pix_mp, &formats[0]);
}

static int vidioc_s_fmt(struct file *file, void *priv, struct v4l2_format *f)
{
	struct venc_ctx *ctx = fh_to_ctx(priv);
	struct v4l2_pix_format_mplane *pix_mp = &f->fmt.pix_mp;
	struct v4l2_pix_format_mplane *saved_format;
	int ret;

	/* Change not allowed if any queue is streaming. */
	if (vb2_is_streaming(&ctx->vq_src) || vb2_is_streaming(&ctx->vq_dst)) {
		venc_err("vidioc_s_fmt: already streaming");
		ret = -EBUSY;
		goto out;
	}

	switch (f->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		/*
		 * Pixel format change is not allowed when the other queue has
		 * buffers allocated.
		 */
		if (vb2_is_busy(&ctx->vq_dst) &&
		    pix_mp->pixelformat != ctx->src_format.pixelformat) {
			venc_err("vidioc_s_fmt: pixel format change error 1");
			ret = -EBUSY;
			goto out;
		}

		saved_format = &ctx->src_format;

		ret = vidioc_try_fmt(file, priv, f);
		if (ret) {
			venc_err("vidioc_try_fmt failed 1");
			goto out;
		}

		/* Reset crop rectangle. */
		ctx->src_crop.width = pix_mp->width;
		ctx->src_crop.height = pix_mp->height;

		break;
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		/*
		 * Pixel format change is not allowed when the other queue has
		 * buffers allocated.
		 */
		if (vb2_is_busy(&ctx->vq_src) &&
		    pix_mp->pixelformat != ctx->dst_format.pixelformat) {
			venc_err("vidioc_s_fmt: pixel format change error 2");
			ret = -EBUSY;
			goto out;
		}

		saved_format = &ctx->dst_format;

		ret = vidioc_try_fmt(file, priv, f);
		if (ret) {
			venc_err("vidioc_try_fmt failed 1");
			goto out;
		}

		break;
	default:
		venc_err("vidioc_try_fmt unkonwn type error");
		ret = -EINVAL;
		goto out;
	}

	memcpy(saved_format, pix_mp, sizeof(struct v4l2_pix_format_mplane));

out:
	return ret;
}

static int start_session(struct virtio_venc *dev, struct venc_ctx *ctx)
{
	unsigned int new_session_id;
	int ret;
	struct venc_host_msg_subscription sub;
	unsigned int i;
	struct venc_buf **bufs;

	WARN_ON(!mutex_is_locked(&dev->venc_lock));

	// Session already exists.
	if (ctx->session_id)
		return 0;

	// Queues aren't setup, no need to start yet.
	if (ctx->src_min_num_buffers == 0 || ctx->dst_min_num_buffers == 0)
		return 0;

	dev->next_session_id += 1;
	new_session_id = dev->next_session_id;

	venc_host_msg_subscription_init(dev, &sub,
					VENC_HOST_MSG_TYPE_START_SESSION_RESP,
					new_session_id);

	ret = venc_guest_send_msg_start_session(
		dev, new_session_id, &ctx->src_format, ctx->src_min_num_buffers,
		&ctx->dst_format, ctx->dst_min_num_buffers);
	if (ret)
		goto out;

	ctx->session_id = new_session_id;

	venc_host_msg_subscription_wait(dev, &sub);

	if (ctx->session_id != new_session_id) {
		// Starting session failed.
		venc_debug("start_session: failed to start session %u",
			   new_session_id);
		ret = -EIO;
		goto out;
	}

	venc_debug("start_session: started session %u", new_session_id);

	// Iterate through both queues and send out any buffers that were pre-queued.
	bufs = (struct venc_buf **)&ctx->src_bufs;
	for (i = 0; i < VB2_MAX_FRAME; i++) {
		if (bufs[i] == NULL) {
			continue;
		}
		ret = send_queue_buffer_message_locked(dev, ctx, bufs[i]);
		if (ret) {
			venc_err("Failed to send pre-queued src buffer %u", i);
			goto out;
		}
	}

	bufs = (struct venc_buf **)&ctx->dst_bufs;
	for (i = 0; i < VB2_MAX_FRAME; i++) {
		if (bufs[i] == NULL) {
			continue;
		}
		ret = send_queue_buffer_message_locked(dev, ctx, bufs[i]);
		if (ret) {
			venc_err("Failed to send pre-queued dst buffer %u", i);
			goto out;
		}
	}

out:
	return ret;
}

static int stop_session(struct virtio_venc *dev, struct venc_ctx *ctx)
{
	unsigned int session_id;
	int ret;
	struct venc_host_msg_subscription sub;

	WARN_ON(!mutex_is_locked(&dev->venc_lock));

	session_id = ctx->session_id;
	if (session_id == 0)
		return 0;

	// Note that the buffers in src_bufs and dst_bufs aren't cleared here.
	// They are cleared when STREAMOFF is called for the respective queue.

	venc_host_msg_subscription_init(
		dev, &sub, VENC_HOST_MSG_TYPE_STOP_SESSION_RESP, session_id);
	ret = venc_guest_send_msg_stop_session(dev, session_id);
	if (ret)
		return ret;
	venc_host_msg_subscription_wait(dev, &sub);

	ctx->session_id = 0;
	venc_debug("stop_session: stopped session %u", session_id);

	return 0;
}

static int vidioc_reqbufs(struct file *file, void *priv,
			  struct v4l2_requestbuffers *rb)
{
	int ret;
	struct venc_ctx *ctx = fh_to_ctx(priv);
	struct virtio_venc *dev = ctx->dev;

	struct vb2_queue *q;
	// TODO(alexlau): Figure out valid values.
	unsigned int min_count;
	unsigned int max_count;
	unsigned int *min_num_buffers;

	switch (rb->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		q = &ctx->vq_src;
		min_count = 1;
		max_count = 16;
		min_num_buffers = &ctx->src_min_num_buffers;
		break;
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		q = &ctx->vq_dst;
		min_count = 4;
		max_count = 16;
		min_num_buffers = &ctx->dst_min_num_buffers;
		break;
	default:
		venc_debug("invalid queue type");
		return -EINVAL;
	}

	if (rb->count > 0) {
		if (max_count > VB2_MAX_FRAME) {
			venc_err("invalid max count: %u", max_count);
			max_count = VB2_MAX_FRAME;
		}

		if (rb->count < min_count)
			rb->count = min_count;
		else if (rb->count > max_count)
			rb->count = max_count;

		venc_debug("vidioc_reqbufs: Set to %u", rb->count);

		ret = vb2_reqbufs(q, rb);
		if (ret) {
			venc_debug("FAILED vb2_reqbufs: %d", ret);
			return ret;
		}

		*min_num_buffers = rb->count;

		ret = start_session(dev, ctx);
	} else {
		ret = vb2_reqbufs(q, rb);
		if (ret) {
			return ret;
		}

		*min_num_buffers = 0;

		ret = stop_session(dev, ctx);
	}

	return ret;
}

static int vidioc_querybuf(struct file *file, void *priv,
			   struct v4l2_buffer *buf)
{
	struct venc_ctx *ctx = fh_to_ctx(priv);
	struct vb2_queue *q;
	switch (buf->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		q = &ctx->vq_src;
		break;
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		q = &ctx->vq_dst;
		break;
	default:
		return -EINVAL;
	}
	return vb2_querybuf(q, buf);
}

static int vidioc_qbuf(struct file *file, void *priv, struct v4l2_buffer *buf)
{
	struct venc_ctx *ctx = fh_to_ctx(priv);
	struct virtio_venc *dev = ctx->dev;
	struct vb2_queue *q;
	switch (buf->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		q = &ctx->vq_src;
		break;
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		q = &ctx->vq_dst;
		break;
	default:
		return -EINVAL;
	}
	return vb2_qbuf(q, dev->enc_vdev.v4l2_dev->mdev, buf);
}

static int vidioc_dqbuf(struct file *file, void *priv, struct v4l2_buffer *buf)
{
	struct venc_ctx *ctx = fh_to_ctx(priv);
	struct vb2_queue *q;
	switch (buf->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		q = &ctx->vq_src;
		break;
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		q = &ctx->vq_dst;
		break;
	default:
		return -EINVAL;
	}

	return vb2_dqbuf(q, buf, file->f_flags & O_NONBLOCK);
}

static int vidioc_streamon(struct file *file, void *priv,
			   enum v4l2_buf_type type)
{
	struct venc_ctx *ctx = fh_to_ctx(priv);
	struct vb2_queue *q;
	switch (type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		q = &ctx->vq_src;
		break;
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		q = &ctx->vq_dst;
		break;
	default:
		return -EINVAL;
	}

	return vb2_streamon(q, type);
}

static int vidioc_streamoff(struct file *file, void *priv,
			    enum v4l2_buf_type type)
{
	struct venc_ctx *ctx = fh_to_ctx(priv);
	struct vb2_queue *q;

	switch (type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		q = &ctx->vq_src;
		break;
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		q = &ctx->vq_dst;
		break;
	default:
		return -EINVAL;
	}

	return vb2_streamoff(q, type);
}

static const struct v4l2_ioctl_ops ioctl_ops = {
	.vidioc_querycap = vidioc_querycap,
	.vidioc_enum_fmt_vid_cap = vidioc_enum_fmt,
	.vidioc_enum_fmt_vid_out = vidioc_enum_fmt,
	.vidioc_g_fmt_vid_cap_mplane = vidioc_g_fmt,
	.vidioc_g_fmt_vid_out_mplane = vidioc_g_fmt,
	.vidioc_s_fmt_vid_cap_mplane = vidioc_s_fmt,
	.vidioc_s_fmt_vid_out_mplane = vidioc_s_fmt,
	.vidioc_try_fmt_vid_cap_mplane = vidioc_try_fmt,
	.vidioc_try_fmt_vid_out_mplane = vidioc_try_fmt,
	/* .vidioc_g_selection = vidioc_g_selection, */
	.vidioc_reqbufs = vidioc_reqbufs,
	.vidioc_querybuf = vidioc_querybuf,
	.vidioc_qbuf = vidioc_qbuf,
	/* .vidioc_expbuf = vidioc_expbuf, */
	.vidioc_dqbuf = vidioc_dqbuf,
	.vidioc_streamon = vidioc_streamon,
	.vidioc_streamoff = vidioc_streamoff,
	/* .vidioc_encoder_cmd = vidioc_encoder_cmd, */
	/* .vidioc_try_encoder_cmd = vidioc_try_encoder_cmd, */
	/* .vidioc_subscribe_event = vidioc_subscribe_event, */
	/* .vidioc_unsubscribe_event = v4l2_event_unsubscribe, */
};

static int init_inqueue(struct virtio_venc *dev)
{
	struct venc_host_msg *buffer;
	int ret;
	mutex_lock(&dev->vq_in_lock);
	while (dev->vq_in->num_free > 0) {
		buffer = devm_kzalloc(&dev->virt_dev->dev, sizeof(*buffer),
				      GFP_KERNEL);
		if (!buffer) {
			ret = -ENOMEM;
			goto clear_queue;
		}
		ret = vq_add_inbuf_locked(dev->vq_in, buffer);
		if (ret) {
			venc_err("vq_add_inbuf_locked failed: %d", ret);
			goto clear_queue;
		}
	}
	mutex_unlock(&dev->vq_in_lock);
	return 0;
clear_queue:
	while ((buffer = virtqueue_detach_unused_buf(dev->vq_in)))
		kfree(buffer);
	mutex_unlock(&dev->vq_in_lock);
	return ret;
}

static int send_initial_query_message_locked(struct virtio_venc *dev)
{
	int ret;
	struct venc_host_msg_subscription sub;
	venc_debug("send_initial_query_locked");

	WARN_ON(!mutex_is_locked(&dev->venc_lock));

	venc_host_msg_subscription_init(dev, &sub,
					VENC_HOST_MSG_TYPE_QUERY_RESP,
					VENC_GUEST_SESSION_ID_NONE);

	ret = venc_guest_send_msg_query(dev);
	if (ret)
		return ret;

	venc_host_msg_subscription_wait(dev, &sub);
	return 0;
}

static int venc_probe(struct virtio_device *virt_dev)
{
	int ret;
	struct virtio_venc *dev;
	struct video_device *vid_dev;

	venc_debug("venc_probe");

	dev = devm_kzalloc(&virt_dev->dev, sizeof(*dev), GFP_KERNEL);
	if (!dev)
		return -ENOMEM;
	virt_dev->priv = dev;
	dev->virt_dev = virt_dev;

	INIT_LIST_HEAD(&dev->host_msg_subscriptions);

	INIT_LIST_HEAD(&dev->contexts);

	mutex_init(&dev->venc_lock);
	vid_dev = &dev->enc_vdev;
	strlcpy(vid_dev->name, "virtio-venc", sizeof(vid_dev->name));
	vid_dev->v4l2_dev = &dev->v4l2_dev;
	vid_dev->fops = &v4l2_file_ops;
	vid_dev->device_caps = V4L2_CAP_VIDEO_M2M_MPLANE | V4L2_CAP_STREAMING;
	vid_dev->vfl_dir = VFL_DIR_M2M;
	vid_dev->ioctl_ops = &ioctl_ops;
	vid_dev->lock = &dev->venc_lock;
	vid_dev->release = video_device_release_empty;
	video_set_drvdata(vid_dev, dev);

	ret = init_virtqueues(virt_dev, dev);
	if (ret)
		return ret;

	ret = init_inqueue(dev);
	if (ret) {
		return ret;
	}
	virtio_device_ready(virt_dev);
	virtqueue_kick(dev->vq_in);

	mutex_lock(&dev->venc_lock);
	ret = send_initial_query_message_locked(dev);
	mutex_unlock(&dev->venc_lock);
	if (ret)
		return ret;

	dma_coerce_mask_and_coherent(&virt_dev->dev, DMA_BIT_MASK(64));

	/* Register */
	ret = v4l2_device_register(&virt_dev->dev, &dev->v4l2_dev);
	if (ret)
		return ret;

	ret = video_register_device(vid_dev, VFL_TYPE_GRABBER, 0);
	if (ret)
		goto unregister_v4l2_device;

	v4l2_info(&dev->v4l2_dev, "Device registered as /dev/video%d\n",
		  vid_dev->num);

	return 0;

unregister_v4l2_device:
	v4l2_device_unregister(&dev->v4l2_dev);
	mutex_destroy(&dev->venc_lock);
	return ret;
}

static void venc_remove(struct virtio_device *virt_dev)
{
	// TODO(alexlau)
}

static struct virtio_device_id id_table[] = {
	{ VIRTIO_ID_VENC, VIRTIO_DEV_ANY_ID },
	{ 0 },
};

static struct virtio_driver virtio_venc_driver = {
	.driver.name = KBUILD_MODNAME,
	.driver.owner = THIS_MODULE,
	.id_table = id_table,
	.probe = venc_probe,
	.remove = venc_remove,
};

module_virtio_driver(virtio_venc_driver);
MODULE_DEVICE_TABLE(virtio, id_table);
MODULE_DESCRIPTION("virtio video encoder");
MODULE_AUTHOR("Google");
MODULE_LICENSE("GPL v2");
