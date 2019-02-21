// SPDX-License-Identifier: GPL-2.0
/*
 * Virtio Video Decoder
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
#include <linux/fs.h>
#include <linux/module.h>
#include <linux/net.h>
#include <linux/nsproxy.h>
#include <linux/pci_ids.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/socket.h>
#include <linux/videodev2.h>
#include <linux/vm_sockets.h>

#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-event.h>
#include <media/v4l2-ioctl.h>
#include <media/v4l2-mem2mem.h>
#include <media/videobuf2-vmalloc.h>

#include <linux/virtio_config.h>
#include <linux/virtio_ids.h>
#include <linux/virtio_pci.h>
#include <linux/virtio_ring.h>
#include <linux/virtio_vdec.h>

#define VIRTIO_VDEC_NAME "virtio_vdec"

/* TODO(keiichiw): Remove vdec_debug. We should use dev_debug instead. */
#define vdec_debug(fmt, args...)                                               \
	pr_err("%s: %d: " fmt, __func__, __LINE__, ##args)

#define vdec_err(virt_vdev, fmt, args...)                                      \
	dev_err(&virt_vdev->dec_vdev.dev, "%s:%d " fmt, __func__, __LINE__,    \
		##args)

/**
 * Utility functions for debugging
 * TODO(keiichiw): The following functions are only for development.
 * I will remove them after everything starts working.
 */
static inline char *fourcc2str(u32 fourcc, char *str)
{
	char a = fourcc & 0xFF;
	char b = (fourcc >> 8) & 0xFF;
	char c = (fourcc >> 16) & 0xFF;
	char d = (fourcc >> 24) & 0xFF;

	snprintf(str, strlen(str), "%c%c%c%c", a, b, c, d);

	return str;
}

static void print_vdec_host_req(struct virtio_vdec_host_req *req)
{
	int i;
	char fourcc[5];

	vdec_debug("host_req: {");
	vdec_debug("  type  : %u", req->type);
	vdec_debug("  result: %u", req->result);
	if (req->type == VIRTIO_VDEC_GUEST_REQ_QUERY) {
		struct virtio_vdec_host_req_query *req_query = &req->query;

		vdec_debug("  host_req_query {");
		vdec_debug("    coded_formats:");
		for (i = 0; i < VIRTIO_VDEC_NUM_FORMATS; ++i) {
			if (!req_query->coded_formats[i].mask)
				continue;
			fourcc2str(req_query->coded_formats[i].fourcc, fourcc);
			vdec_debug("      (%d): %s", i, fourcc);
		}
		vdec_debug("    raw_formats:");
		for (i = 0; i < VIRTIO_VDEC_NUM_FORMATS; ++i) {
			if (!req_query->raw_formats[i].mask)
				continue;
			fourcc2str(req_query->raw_formats[i].fourcc, fourcc);
			vdec_debug("      (%d): %s", i, fourcc);
		}
		vdec_debug("  }");
	} else {
		vdec_debug("  unsupported reqonse type");
	}
	vdec_debug("}");
}

/**
 * struct host_req_subscription - Used to specify a host request to be waited
 * for.
 */
struct host_req_subscription {
	struct list_head list;
	struct completion completion;
	/* Information to identify host requests */
	u32 type;
	u32 instance_id;

	/* For VIRTIO_VDEC_HOST_REQ_SET_BUFFER_COUNT and
	 * VIRTIO_VDEC_HOST_REQ_REGISTER_BUFFER */
	u32 buffer_type;
	/* For VIRTIO_VDEC_HOST_REQ_REGISTER_BUFFER */
	u32 buffer_index;
};

void init_host_req_subscription_query(struct host_req_subscription *sub)
{
	sub->type = VIRTIO_VDEC_HOST_REQ_QUERY;
}

void init_host_req_subscription_open(struct host_req_subscription *sub,
				     u32 instance_id)
{
	sub->type = VIRTIO_VDEC_HOST_REQ_OPEN;
	sub->instance_id = instance_id;
}

void init_host_req_subscription_set_buffer_count(
	struct host_req_subscription *sub, u32 instance_id, u32 buffer_type)
{
	sub->type = VIRTIO_VDEC_HOST_REQ_SET_BUFFER_COUNT;
	sub->instance_id = instance_id;
	sub->buffer_type = buffer_type;
}

void init_host_req_subscription_register_buffer(
	struct host_req_subscription *sub, u32 instance_id, u32 buffer_type,
	u32 index)
{
	sub->type = VIRTIO_VDEC_HOST_REQ_REGISTER_BUFFER;
	sub->instance_id = instance_id;
	sub->buffer_type = buffer_type;
	sub->buffer_index = index;
}

static bool match_host_req_subscription(struct virtio_vdec_host_req *req,
					struct host_req_subscription *sub)
{
	bool ret = false;

	if (req->type != sub->type)
		return false;

	/* No need to check instance_id for VIRTIO_VDEC_HOST_REQ_QUERY.  */
	switch (req->type) {
	case VIRTIO_VDEC_HOST_REQ_QUERY:
		return true;
	case VIRTIO_VDEC_HOST_REQ_OPEN:
		return req->instance_id == sub->instance_id;
	case VIRTIO_VDEC_HOST_REQ_SET_BUFFER_COUNT:
		ret = req->instance_id == sub->instance_id;
		ret &= req->register_buffer.type == sub->buffer_type;
		return ret;
	case VIRTIO_VDEC_HOST_REQ_REGISTER_BUFFER:
		ret = req->instance_id == sub->instance_id;
		ret &= req->register_buffer.type == sub->buffer_type;
		ret &= req->register_buffer.index == sub->buffer_index;
		return ret;
	default:
		break;
	}

	return ret;
}

/**
 * Prototype declarations
 */
struct virtio_vdec_ctx;
struct virtio_vdec;
static int vdec_send_request(struct virtio_vdec *dev,
			     struct virtio_vdec_guest_req *req);
static int vdec_send_request_ack_stream_info(struct virtio_vdec_ctx *ctx);

/**
 * struct virtio_vdec - VirtIO video decode driver data.
 */
struct virtio_vdec {
	struct virtio_device *virt_dev;
	struct video_device dec_vdev;
	struct v4l2_device v4l2_dev;

	struct virtio_vdec_format_desc coded_formats[VIRTIO_VDEC_NUM_FORMATS];
	struct virtio_vdec_format_desc raw_formats[VIRTIO_VDEC_NUM_FORMATS];

	struct mutex vq_locks[VIRTIO_VDEC_QUEUE_COUNT];
	struct virtqueue *vqs[VIRTIO_VDEC_QUEUE_COUNT];
	struct work_struct in_vq_work;
	struct work_struct out_vq_work;

	struct mutex vdec_lock;

	struct list_head
		host_req_subscriptions; /* a list of host_req_subscription */

	u32 buffer_count;

#define VIRTIO_VDEC_MAX_INSTANCE_NUM 10
	struct virtio_vdec_ctx *instance2ctx[VIRTIO_VDEC_MAX_INSTANCE_NUM];
};

/**
 * enum virtio_vdec_state - State of V4L2 stateful video decoder
 */
enum virtio_vdec_state {
	INITIALIZATION,
	CAPTURE_SETUP,
	STOPPED,
	DECODING,
	RES_CHANGE,
	EOS,
	DRAIN,
	SEEK,
	/*
	 * TODO(keiichiw): If the driver gets into the ERROR state,
	 * any operation from the user should be declined.
	 */
	ERROR,
};


/**
 * struct virtio_vdec_ctx - Context (instance) private data.
 *
 * @fh:		V4L2 file handler.
 * @dev:		Driver data to which the context belongs.
 * @hdl:		Control handler.
 *
 * @src_fmt:		V4L2 pixel format of active source format.
 * @dst_fmt:		V4L2 pixel format of active destination format.
 *
 * @instance_id	ID for decoder instance_id.
 *
 * TODO(keiichiw): more comments for other members.
 */
struct virtio_vdec_ctx {
	struct v4l2_fh fh;
	struct virtio_vdec *dev;
	struct v4l2_ctrl_handler hdl;

	enum virtio_vdec_state state;

	/* Format info */
	struct v4l2_pix_format_mplane src_fmt;
	struct virtio_vdec_format_desc *vdec_src_fmt;
	struct v4l2_pix_format_mplane dst_fmt;
	struct virtio_vdec_format_desc *vdec_dst_fmt;

	/* Stream info */
	struct v4l2_crop crop;
	u32 fb_width;
	u32 fb_height;
	u32 min_frame_buffer_count;
	u32 max_frame_buffer_count;


	/* For reqbufs */
	u32 bitstream_buffer_count;

	struct vb2_queue src_vbq;
	struct vb2_queue dst_vbq;

	u32 instance_id;
};

static inline struct virtio_vdec_ctx *file2ctx(struct file *file)
{
	return container_of(file->private_data, struct virtio_vdec_ctx, fh);
}

static int initialize_instance_id(struct virtio_vdec_ctx *ctx)
{
	int i;
	struct virtio_vdec *dev = ctx->dev;

	mutex_lock(&dev->vdec_lock);
	for (i = 0; i < VIRTIO_VDEC_MAX_INSTANCE_NUM; ++i) {
		if (dev->instance2ctx[i] == NULL)
			break;
	}
	if (i != VIRTIO_VDEC_MAX_INSTANCE_NUM)
		dev->instance2ctx[i] = ctx;
	mutex_unlock(&dev->vdec_lock);

	if (i == VIRTIO_VDEC_MAX_INSTANCE_NUM) {
		vdec_err(dev, "too many sessions already created");
		return -ENOMEM;
	}

	ctx->instance_id = i;

	return 0;
}

/**
 * Utilities
 */

static struct virtio_vdec_format_desc *
find_format(struct virtio_vdec_ctx *ctx, u32 fourcc, bool coded_format)
{
	struct virtio_vdec *dev = ctx->dev;
	struct virtio_vdec_format_desc *formats;
	struct virtio_vdec_format_desc *fmt;
	int i;

	if (coded_format)
		formats = dev->coded_formats;
	else
		formats = dev->raw_formats;

	for (i = 0; i < VIRTIO_VDEC_NUM_FORMATS; i++) {
		fmt = &formats[i];
		if (fmt->mask == 0)
			continue;

		if (fmt->fourcc == fourcc) {
			if (coded_format)
				return fmt;

			/*
			 * Check if this raw format the format is compatible
			 * with the currently set coded format.
			 */
			if (ctx->vdec_src_fmt->mask & (1 << i))
				return fmt;
		}
	}

	return NULL;
}

/**
 * Utilities for host_req_subscription.
 *
 * These functions are used for synchronous requests.
 */
static inline void register_subscription(struct virtio_vdec *dev,
					 struct host_req_subscription *sub)
{
	struct mutex *vq_lock = &dev->vq_locks[VIRTIO_VDEC_VQ_IN];

	init_completion(&sub->completion);
	mutex_lock(vq_lock);
	list_add_tail(&sub->list, &dev->host_req_subscriptions);
	mutex_unlock(vq_lock);
}

static inline void
wait_for_subscribed_request(struct host_req_subscription *sub)
{
	wait_for_completion(&sub->completion);
}

/**
 * Virtqueue operations
 */
static void process_host_req_query(struct virtio_vdec *dev,
				   struct virtio_vdec_host_req *req)
{
	struct mutex *vq_lock = &dev->vq_locks[VIRTIO_VDEC_VQ_IN];

	if (req->result != VIRTIO_VDEC_HOST_REQ_RESULT_SUCCESS) {
		vdec_err(dev, "Failed to query to the host : %d", req->result);
		return;
	}

	mutex_lock(vq_lock);
	memcpy(dev->coded_formats, &req->query.coded_formats,
	       sizeof(dev->coded_formats));
	memcpy(dev->raw_formats, &req->query.raw_formats,
	       sizeof(dev->raw_formats));
	mutex_unlock(vq_lock);
}

/*
// TODO(keiichiw): unused?
static struct virtio_vdec_ctx *get_vdec_context(struct virtio_vdec *dev,
						int instance_id)
{
	struct virtio_vdec_ctx *ctx;
	mutex_lock(&dev->vdec_lock);
	if (instance_id < 0 || VIRTIO_VDEC_MAX_INSTANCE_NUM < instance_id
	    || dev->instance2ctx[instance_id] == NULL) {
		vdec_err(dev, "invalid instance id: %d", instance_id);
		ctx = NULL;
	} else {
		ctx = dev->instance2ctx[instance_id];
	}
	mutex_unlock(&dev->vdec_lock);

	return ctx;
}
*/

static void process_host_req_stream_info(struct virtio_vdec *dev,
					 struct virtio_vdec_host_req *h_req)
{
	struct virtio_vdec_ctx *ctx;
	struct virtio_vdec_host_req_stream_info *info = &h_req->stream_info;

	/* Store stream information */
	ctx->fb_width = info->fb_width;
	ctx->fb_height = info->fb_height;
	ctx->min_frame_buffer_count = info->min_frame_buffer_count;
	ctx->max_frame_buffer_count = info->max_frame_buffer_count;
	ctx->crop.c.left = info->crop.left;
	ctx->crop.c.top = info->crop.top;
	ctx->crop.c.width = info->crop.width;
	ctx->crop.c.height = info->crop.height;

	/* Ack */
	vdec_send_request_ack_stream_info(ctx);
}

static void process_host_req(struct virtio_vdec *dev,
			     struct virtio_vdec_host_req *req)
{
	vdec_debug("process_host_req");
	print_vdec_host_req(req);
	switch (req->type) {
	case VIRTIO_VDEC_HOST_REQ_QUERY:
		process_host_req_query(dev, req);
		break;
	case VIRTIO_VDEC_HOST_REQ_STREAM_INFO:
		process_host_req_stream_info(dev, req);
		break;
	case VIRTIO_VDEC_HOST_REQ_OPEN:
	case VIRTIO_VDEC_HOST_REQ_SET_BUFFER_COUNT:
	case VIRTIO_VDEC_HOST_REQ_REGISTER_BUFFER:
		/* Do nothing */
		break;
	default:
		vdec_err(dev, "Got an unknown host request from the host: %d",
			 req->type);
	}
}

/**
 *  check_subscription - Call complete() if the incoming request is subscribed.
 */
static void check_subscription_locked(struct virtio_vdec *dev,
				      struct virtio_vdec_host_req *req)
{
	struct host_req_subscription *sub, *next;

	list_for_each_entry_safe(sub, next, &dev->host_req_subscriptions, list)
	{
		if (match_host_req_subscription(req, sub)) {
			complete(&sub->completion);
			list_del(&sub->list);
			return;
		}
	}
}

static int vq_add_inbuf_locked(struct virtqueue *vq,
			       struct virtio_vdec_host_req *buffer)
{
	int ret;
	struct scatterlist sg[1];

	sg_init_one(sg, buffer, sizeof(*buffer));

	ret = virtqueue_add_inbuf(vq, sg, 1, buffer, GFP_KERNEL);
	if (ret) {
		pr_warn("virtwl: failed to give inbuf to host: %d\n", ret);
		return ret;
	}

	return 0;
}

static void vq_in_work_handler(struct work_struct *work)
{
	struct virtio_vdec *dev =
		container_of(work, struct virtio_vdec, in_vq_work);
	struct virtqueue *vq = dev->vqs[VIRTIO_VDEC_VQ_IN];
	struct mutex *vq_lock = &dev->vq_locks[VIRTIO_VDEC_VQ_IN];
	u32 len;
	struct virtio_vdec_host_req *req;
	bool kick_vq = false;

	vdec_debug("Hi");

	mutex_lock(vq_lock);
	while ((req = virtqueue_get_buf(vq, &len)) != NULL) {
		int ret;

		mutex_unlock(vq_lock);
		process_host_req(dev, req);
		mutex_lock(vq_lock);

		check_subscription_locked(dev, req);

		/* Reuse the inqueue entry */
		ret = vq_add_inbuf_locked(vq, req);

		if (ret) {
			vdec_err(dev, "failed to return inbuf to host: %d\n",
				 ret);
			kfree(req);
			continue;
		}

		kick_vq = true;
	}

	if (kick_vq)
		virtqueue_kick(vq);

	mutex_unlock(vq_lock);
}

static void vq_out_work_handler(struct work_struct *work)
{
	struct virtio_vdec *dev =
		container_of(work, struct virtio_vdec, out_vq_work);
	struct virtqueue *vq = dev->vqs[VIRTIO_VDEC_VQ_OUT];
	struct mutex *vq_lock = &dev->vq_locks[VIRTIO_VDEC_VQ_OUT];
	u32 len;
	struct virtio_vdec_guest_req *req;

	vdec_debug("Hi");

	mutex_lock(vq_lock);
	while ((req = virtqueue_get_buf(vq, &len)) != NULL) {
		mutex_unlock(vq_lock);
		kfree(req);
		mutex_lock(vq_lock);
	}
	mutex_unlock(vq_lock);
}

static void vq_in_cb(struct virtqueue *vq)
{
	struct virtio_vdec *dev = vq->vdev->priv;

	vdec_debug("Hi");
	schedule_work(&dev->in_vq_work);
}

/* Expose virtqueue entries to the host as many as possible */
static int init_inqueue_locked(struct virtqueue *vq)
{
	struct virtio_vdec_host_req *buffer;
	int ret = 0;

	while (vq->num_free > 0) {
		buffer = kzalloc(sizeof(*buffer), GFP_KERNEL);
		if (!buffer) {
			ret = -ENOMEM;
			goto clear_queue;
		}

		ret = vq_add_inbuf_locked(vq, buffer);
		if (ret) {
			vdec_debug(
				"virtio_vdec: failed to give inbuf to host: %d\n",
				ret);
			goto clear_queue;
		}
	}

	return 0;

clear_queue:
	while ((buffer = virtqueue_detach_unused_buf(vq)))
		kfree(buffer);
	return ret;
}

/**
 * Send
 */

static int vdec_send_request(struct virtio_vdec *dev,
			     struct virtio_vdec_guest_req *req)
{
	struct scatterlist sg[1];
	struct virtqueue *vq = dev->vqs[VIRTIO_VDEC_VQ_OUT];
	struct mutex *vq_lock = &dev->vq_locks[VIRTIO_VDEC_VQ_OUT];
	int ret = 0;

	sg_init_one(sg, req, sizeof(*req));

	mutex_lock(vq_lock);

	ret = virtqueue_add_outbuf(vq, sg, 1, req, GFP_KERNEL);

	/* TODO(keiichiw): Don't return -EAGAIN. Defer the queuing instead */
	if (ret == -ENOSPC) {
		mutex_unlock(vq_lock);
		return -EAGAIN;
	}

	if (ret) {
		mutex_unlock(vq_lock);
		return ret;
	}

	virtqueue_kick(vq);
	mutex_unlock(vq_lock);

	schedule_work(&dev->out_vq_work);

	return 0;
}

static int vdec_send_request_query(struct virtio_vdec *dev)
{
	struct virtio_vdec_guest_req *req;
	int ret = 0;

	/* req will be freed in vq_out_work_handler */
	req = kzalloc(sizeof(*req), GFP_KERNEL);
	if (!req)
		return -ENOMEM;

	req->type = VIRTIO_VDEC_GUEST_REQ_QUERY;

	ret = vdec_send_request(dev, req);
	if (ret)
		kfree(req);

	return ret;
}

static int vdec_send_request_open(struct virtio_vdec_ctx *ctx)
{
	struct virtio_vdec_guest_req *req;
	int ret = 0;

	/* req will be freed in vq_out_work_handler */
	req = kzalloc(sizeof(*req), GFP_KERNEL);
	if (!req)
		return -ENOMEM;

	req->type = VIRTIO_VDEC_GUEST_REQ_OPEN;
	req->instance_id = ctx->instance_id;

	ret = vdec_send_request(ctx->dev, req);
	if (ret)
		kfree(req);

	return ret;
}

static int vdec_send_request_set_buffer_count(struct virtio_vdec_ctx *ctx,
					      int buffer_type, int buffer_count)
{
	struct virtio_vdec_guest_req *req;
	struct virtio_vdec_guest_req_set_buffer_count *req_set_bc;
	int ret;

	/* req will be freed in vq_out_work_handler */
	req = kzalloc(sizeof(*req), GFP_KERNEL);
	if (!req)
		return -ENOMEM;

	req->type = VIRTIO_VDEC_GUEST_REQ_SET_BUFFER_COUNT;
	req->instance_id = ctx->instance_id;

	req_set_bc = &req->set_buffer_count;
	req_set_bc->type = buffer_type;
	req_set_bc->buffer_count = buffer_count;

	ret = vdec_send_request(ctx->dev, req);
	if (ret)
		kfree(req);

	return ret;
}

static int
vdec_send_request_register_buffer_bitstream(struct virtio_vdec_ctx *ctx,
					    int index)
{
	struct virtio_vdec_guest_req *req;
	struct virtio_vdec_guest_req_register_buffer *req_buf;
	int ret;

	/* req will be freed in vq_out_work_handler */
	req = kzalloc(sizeof(*req), GFP_KERNEL);
	if (!req)
		return -ENOMEM;

	req->type = VIRTIO_VDEC_GUEST_REQ_REGISTER_BUFFER;
	req->instance_id = ctx->instance_id;

	req_buf = &req->register_buffer;
	req_buf->type = VIRTIO_VDEC_GUEST_REQ_BUFFER_TYPE_BITSTREAM;
	req_buf->index = index;

	/*
	 * TODO(keiichiw): Support multiple planes.
	 */
	req_buf->num_planes = 1;
	req_buf->planes[0].handle = 0; /* TODO: Is it okay to set 0? */
	req_buf->planes[0].offset = 0;
	req_buf->planes[0].length = 0;

	ret = vdec_send_request(ctx->dev, req);
	if (ret)
		kfree(req);

	return ret;
}

static int vdec_send_request_ack_stream_info(struct virtio_vdec_ctx *ctx)
{
	struct virtio_vdec_guest_req *req;
	int ret = 0;

	/* req will be freed in vq_out_work_handler */
	req = kzalloc(sizeof(*req), GFP_KERNEL);
	if (!req)
		return -ENOMEM;

	req->type = VIRTIO_VDEC_GUEST_REQ_ACK_STREAM_INFO;
	req->instance_id = ctx->instance_id;

	ret = vdec_send_request(ctx->dev, req);
	if (ret)
		kfree(req);

	return ret;
}


/**
 * Video decoding controls
 */


static struct virtio_vdec_format_desc *
get_default_format(struct virtio_vdec *dev, bool coded_format)
{
	struct virtio_vdec_format_desc *formats;
	int i;

	if (coded_format)
		formats = dev->coded_formats;
	else
		formats = dev->raw_formats;

	for (i = 0; i < VIRTIO_VDEC_NUM_FORMATS; ++i) {
		if (formats[i].mask)
			return &formats[i];
	}

	return NULL;
}

static int vidioc_querycap(struct file *file, void *priv,
			   struct v4l2_capability *cap)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);

	strlcpy(cap->driver, VIRTIO_VDEC_NAME, sizeof(cap->driver));
	strlcpy(cap->card, "virtio video decoder", sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info), "PCI: virtio-vdec");

	cap->device_caps = ctx->dev->dec_vdev.device_caps;
	cap->capabilities = cap->device_caps | V4L2_CAP_DEVICE_CAPS;

	return 0;
}

static int vidioc_enum_framesizes(struct file *file, void *prov,
				  struct v4l2_frmsizeenum *fsize)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	struct virtio_vdec_format_desc *fmt;

	if (fsize->index != 0) {
		vdec_debug("invalid frame size index (expected 0, got %d)\n",
			   fsize->index);
		return -EINVAL;
	}

	fmt = find_format(ctx, fsize->pixel_format, true);
	if (!fmt) {
		vdec_debug("unsupported bitstream format (%08x)\n",
			   fsize->pixel_format);
		return -EINVAL;
	}

	fsize->type = V4L2_FRMSIZE_TYPE_STEPWISE;

	fsize->stepwise.min_width = fmt->width.min;
	fsize->stepwise.max_width = fmt->width.max;
	fsize->stepwise.step_width = fmt->width.step;

	fsize->stepwise.min_height = fmt->height.min;
	fsize->stepwise.max_height = fmt->height.max;
	fsize->stepwise.step_height = fmt->height.step;

	return 0;
}

static int vidioc_enum_fmt(struct file *file, struct v4l2_fmtdesc *f,
			   bool coded_format)
{
	struct virtio_vdec *dev = file2ctx(file)->dev;
	const struct virtio_vdec_format_desc *formats;
	const struct virtio_vdec_format_desc *fmt;
	int i, j = 0;

	if (coded_format)
		formats = dev->coded_formats;
	else
		formats = dev->raw_formats;

	for (i = 0; i < VIRTIO_VDEC_NUM_FORMATS; ++i) {
		if (!formats[i].mask)
			continue;

		if (j == f->index) {
			fmt = &formats[i];
			f->pixelformat = fmt->fourcc;

			f->flags = 0;
			if (coded_format)
				f->flags |= V4L2_FMT_FLAG_COMPRESSED;

			return 0;
		}

		++j;
	}

	return -EINVAL;
}

static int vidioc_enum_fmt_vid_cap_mplane(struct file *file, void *priv,
					  struct v4l2_fmtdesc *f)
{
	return vidioc_enum_fmt(file, f, false);
}

static int vidioc_enum_fmt_vid_out_mplane(struct file *file, void *priv,
					  struct v4l2_fmtdesc *f)
{
	return vidioc_enum_fmt(file, f, true);
}

static int vidioc_g_fmt_vid_cap_mplane(struct file *file, void *priv,
				       struct v4l2_format *f)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);

	if (ctx->state == INITIALIZATION)
		return -EACCES;

	vdec_debug("f->type = %d\n", f->type);

	f->fmt.pix_mp = ctx->dst_fmt;
	return 0;
}

static int vidioc_g_fmt_vid_out_mplane(struct file *file, void *priv,
				       struct v4l2_format *f)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);

	vdec_debug("f->type = %d\n", f->type);

	f->fmt.pix_mp = ctx->src_fmt;
	return 0;
}

static void calculate_plane_sizes(const struct virtio_vdec_format_desc *src_fmt,
				  const struct virtio_vdec_format_desc *dst_fmt,
				  struct v4l2_pix_format_mplane *pix_fmt_mp)
{
	/*
	 * TODO(keiichiw):
	 * This implementation is just a copy&paste from rockchip's driver.
	 * So, this is definitely incorrect.
	 * Calculation here should be similar to one in minigbm.
	 * e.g. i915_bo_create
	 */

	int i;
	int num_planes, depth, align;
	u32 dim_width = DIV_ROUND_UP(pix_fmt_mp->width, src_fmt->width.step);
	u32 dim_height = DIV_ROUND_UP(pix_fmt_mp->height, src_fmt->height.step);

	vdec_debug("fmt - w: %d, h: %d, block - w: %d, h: %d\n",
		   pix_fmt_mp->width, pix_fmt_mp->height, dim_width,
		   dim_height);

	/*  TODO(keiichiw): Should we get these values from host-size? */
	num_planes = 1;
	depth = 1;
	align = dst_fmt->width.step;
	for (i = 0; i < num_planes; ++i) {
		pix_fmt_mp->plane_fmt[i].bytesperline =
			dim_width * align * depth / 8;
		pix_fmt_mp->plane_fmt[i].sizeimage =
			pix_fmt_mp->plane_fmt[i].bytesperline * dim_height
			* align;

		if (i != 0)
			pix_fmt_mp->plane_fmt[i].sizeimage /= 2;
	}
}

static int vidioc_try_fmt_vid_cap_mplane(struct file *file, void *priv,
					 struct v4l2_format *f)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	const struct virtio_vdec_format_desc *fmt;
	struct v4l2_pix_format_mplane *pix_fmt_mp = &f->fmt.pix_mp;
	char str[5];

	if (ctx->state == INITIALIZATION)
		return -EACCES;

	vdec_debug("%s\n", fourcc2str(f->fmt.pix_mp.pixelformat, str));


	fmt = find_format(ctx, pix_fmt_mp->pixelformat, false);
	if (!fmt) {
		vdec_err(ctx->dev, "failed to try capture format\n");

		/*
		 * TODO(keiichiw):
		 * it's not allowed to return an error here.
		 * The received format struct must be adjusted to
		 * something that is valid, ideally as close a
		 * possible to what was given.
		 */

		return -EINVAL;
	}

	/* TODO(keiichiw): Do we want a check for num_planes?
	 *
	 * if (fmt->num_planes != pix_fmt_mp->num_planes) {
	 *      vdec_err("plane number mismatches on capture format\n");
	 *      return -EINVAL;
	 * }
	 */

	/* Limit to hardware min/max. */
	pix_fmt_mp->width =
		clamp(pix_fmt_mp->width, ctx->vdec_src_fmt->width.min,
		      ctx->vdec_src_fmt->width.max);
	pix_fmt_mp->height =
		clamp(pix_fmt_mp->height, ctx->vdec_src_fmt->height.min,
		      ctx->vdec_src_fmt->height.max);

	/* Round up to macroblocks. */
	pix_fmt_mp->width =
		round_up(pix_fmt_mp->width, ctx->vdec_src_fmt->width.step);
	pix_fmt_mp->height =
		round_up(pix_fmt_mp->height, ctx->vdec_src_fmt->height.step);

	/* Fill in remaining fields. */
	calculate_plane_sizes(ctx->vdec_src_fmt, ctx->vdec_dst_fmt, pix_fmt_mp);

	return 0;
}

static int vidioc_try_fmt_vid_out_mplane(struct file *file, void *priv,
					 struct v4l2_format *f)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	const struct virtio_vdec_format_desc *fmt;
	struct v4l2_pix_format_mplane *pix_fmt_mp = &f->fmt.pix_mp;
	char str[5];

	vdec_debug("%s\n", fourcc2str(f->fmt.pix_mp.pixelformat, str));

	fmt = find_format(ctx, pix_fmt_mp->pixelformat, true);
	if (!fmt) {
		vdec_err(ctx->dev, "failed to try output format\n");
		return -EINVAL;
	}

	if (pix_fmt_mp->plane_fmt[0].sizeimage == 0) {
		vdec_err(ctx->dev,
			 "sizeimage of output format must be given\n");
		return -EINVAL;
	}

	pix_fmt_mp->plane_fmt[0].bytesperline = 0;
	return 0;
}

static void reset_dst_fmt(struct virtio_vdec_ctx *ctx)
{
	struct virtio_vdec *dev = ctx->dev;
	struct virtio_vdec_format_desc *vdec_src_fmt = ctx->vdec_src_fmt;
	struct v4l2_pix_format_mplane *dst_fmt = &ctx->dst_fmt;

	ctx->vdec_dst_fmt = get_default_format(dev, false);

	memset(dst_fmt, 0, sizeof(*dst_fmt));

	dst_fmt->width = vdec_src_fmt->width.min;
	dst_fmt->height = vdec_src_fmt->height.min;
	dst_fmt->pixelformat = ctx->vdec_dst_fmt->fourcc;
	dst_fmt->num_planes = 1; /*  TODO(keiichiw): dummy */

	calculate_plane_sizes(vdec_src_fmt, ctx->vdec_dst_fmt, dst_fmt);
}

static int vidioc_s_fmt_vid_cap_mplane(struct file *file, void *priv,
				       struct v4l2_format *f)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	struct v4l2_pix_format_mplane *pix_fmt_mp = &f->fmt.pix_mp;
	int ret;

	/*  TODO(keiichiw): Change not allowed if this queue is streaming */

	/*
	 * TODO(keiichiw): Pixel format change is not allowed when the
	 * other queue has buffers allocated.
	 */

	ret = vidioc_try_fmt_vid_cap_mplane(file, priv, f);
	if (ret)
		return ret;

	/* TODO(keiichiw): How to notify the new pixel format to the host? */
	ctx->vdec_dst_fmt = find_format(ctx, pix_fmt_mp->pixelformat, false);
	ctx->dst_fmt = *pix_fmt_mp;

	return 0;
}

static int vidioc_s_fmt_vid_out_mplane(struct file *file, void *priv,
				       struct v4l2_format *f)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	struct v4l2_pix_format_mplane *pix_fmt_mp = &f->fmt.pix_mp;
	int ret;

	/*  TODO(keiichiw): Change not allowed if any queue is streaming. */

	/*
	 * TODO(keiichiw): Pixel format change is not allowed when the
	 * other queue has buffers allocated.
	 */
	ret = vidioc_try_fmt_vid_out_mplane(file, priv, f);
	if (ret)
		return ret;

	ctx->vdec_src_fmt = find_format(ctx, pix_fmt_mp->pixelformat, true);
	ctx->src_fmt = *pix_fmt_mp;

	/*
	 * TODO(keiichiw): The following comment was copied from
	 * rockchip_vpu_dec.c.
	 * Is it valid also on our driver?
	 *
	 * Current raw format might have become invalid with newly
	 * selected codec, so reset it to default just to be safe and
	 * keep internal driver state sane. User is mandated to set
	 * the raw format again after we return, so we don't need
	 * anything smarter.
	 *
	 */
	reset_dst_fmt(ctx);

	return 0;
}

static int vidioc_g_crop(struct file *file, void *fh, struct v4l2_crop *c)
{
	/* TODO(keiichiw): Implement */
	struct virtio_vdec_ctx *ctx = file2ctx(file);

	if (ctx->state == INITIALIZATION) {
		vdec_err(ctx->dev, "Frame info not ready");
		return -EINVAL;
	}

	c->c = ctx->crop.c;

	vdec_debug("Crop: (%d, %d) -> (%u, %u)", c->c.left, c->c.top,
		   c->c.width, c->c.height);

	return 0;
}


/**
 * Allocates a bitstream buffer and returns a tag for the buffer.
 */
static int allocate_bitstream_buffer(struct virtio_vdec_ctx *ctx)
{
	/*
	 * TODO(keiichiw): Allocate a buffer via virtio-gpu.
	 *
	 * How to calculate the size of the buffer?
	 */

	return 0;
}

static int vidioc_reqbufs_out(struct virtio_vdec_ctx *ctx,
			      struct v4l2_requestbuffers *rb)
{
	struct virtio_vdec *dev = ctx->dev;
	struct host_req_subscription sub;
	struct vb2_queue *vbq = &ctx->src_vbq;
	int ret;
	int i;

	if (ctx->state != INITIALIZATION)
		return -EAGAIN;

	/* Open host-side decoder session */
	ret = initialize_instance_id(ctx);
	if (ret)
		return ret;

	init_host_req_subscription_open(&sub, ctx->instance_id);
	register_subscription(dev, &sub);

	ret = vdec_send_request_open(ctx);
	if (ret)
		return ret;

	wait_for_subscribed_request(&sub);

	/* Allocate bitstream buffer */
	if (rb->count == 0)
		return vb2_reqbufs(vbq, rb);

	if (!ctx->vdec_src_fmt || !ctx->vdec_dst_fmt) {
		vdec_err(ctx->dev, "No format is set");
		return -EINVAL;
	}

	/* Notify the number of buffers that will be registered */
	init_host_req_subscription_set_buffer_count(
		&sub, ctx->instance_id,
		VIRTIO_VDEC_GUEST_REQ_BUFFER_TYPE_BITSTREAM);
	register_subscription(dev, &sub);

	ret = vdec_send_request_set_buffer_count(
		ctx, VIRTIO_VDEC_GUEST_REQ_BUFFER_TYPE_BITSTREAM, rb->count);
	if (ret)
		return ret;
	wait_for_subscribed_request(&sub);

	ctx->bitstream_buffer_count = rb->count;

	/* Allocate and register bitstream buffers */
	for (i = 0; i < rb->count; ++i) {
		/* Allocate a bitstream buffer */
		ret = allocate_bitstream_buffer(ctx);
		if (ret) {
			vdec_err(ctx->dev,
				 "Failed to allocate bitstream buffer");
			return ret;
		}

		/* Register the allocated buffer */
		init_host_req_subscription_register_buffer(
			&sub, ctx->instance_id,
			VIRTIO_VDEC_GUEST_REQ_BUFFER_TYPE_BITSTREAM, i);
		register_subscription(dev, &sub);

		ret = vdec_send_request_register_buffer_bitstream(ctx, i);
		if (ret)
			return ret;

		wait_for_subscribed_request(&sub);
	}

	return vb2_reqbufs(vbq, rb);
}

static int vidioc_reqbufs_cap(struct virtio_vdec_ctx *ctx,
			      struct v4l2_requestbuffers *rb)
{
	return 0;
}

static int vidioc_reqbufs(struct file *file, void *priv,
			  struct v4l2_requestbuffers *rb)
{

	struct virtio_vdec_ctx *ctx = file2ctx(file);
	int ret;

	if (V4L2_TYPE_IS_OUTPUT(rb->type))
		ret = vidioc_reqbufs_out(ctx, rb);
	else
		ret = vidioc_reqbufs_cap(ctx, rb);

	if (ret)
		vdec_err(ctx->dev, "REQBUFS for type %d failed\n", rb->type);
	else
		vdec_debug("Allocated %d buffers for type %d\n", rb->count,
			   rb->type);

	return ret;
}

static int vidioc_querybuf(struct file *file, void *priv,
			   struct v4l2_buffer *buf)
{
	/*  TODO(keiichiw): implement */
	return 0;
}

static int vidioc_qbuf(struct file *file, void *priv, struct v4l2_buffer *buf)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	struct vb2_queue *vq = &ctx->src_vbq;

	if (ctx->state != INITIALIZATION && ctx->state != DECODING) {
		dev_err(&ctx->dev->virt_dev->dev,
			"cannot qbuf in this state: %d\n", ctx->state);
		return -EAGAIN;
	}
	/*
	 * TODO(keiichiw): implement
	 * Send
	 * - VIRTIO_VDEC_GUEST_REQ_BITSTREAM_BUFFER (OUTPUT)
	 * - VIRTIO_VDEC_GUEST_REQ_FRAME_BUFFER (CAPTURE)
	 */
	return vb2_qbuf(vq, buf);
}

static int vidioc_dqbuf(struct file *file, void *priv, struct v4l2_buffer *buf)
{
	/*  TODO(keiichiw): implement */
	return 0;
}

static int vidioc_expbuf(struct file *file, void *priv,
			 struct v4l2_exportbuffer *eb)
{
	/*  TODO(keiichiw): implement */
	return 0;
}

static int vidioc_streamon(struct file *file, void *priv,
			   enum v4l2_buf_type type)
{
	/*
	 * TODO(keiichiw):
	 * - Execute waiting qbuf requests
	 *
	 * In the prototype implementation, we don't have to implement this
	 * because we can assume users call streamon before calling qbuf.
	 */

	struct virtio_vdec_ctx *ctx = file2ctx(file);

	if (ctx->state == CAPTURE_SETUP)
		ctx->state = DECODING;

	return 0;
}

static int vidioc_streamoff(struct file *file, void *priv,
			    enum v4l2_buf_type type)
{
	/*  TODO(keiichiw): implement */
	return 0;
}

static const struct v4l2_ioctl_ops virtio_vdec_ioctl_dec_ops = {
	.vidioc_querycap = vidioc_querycap,
	.vidioc_enum_framesizes = vidioc_enum_framesizes,
	.vidioc_enum_fmt_vid_cap_mplane = vidioc_enum_fmt_vid_cap_mplane,
	.vidioc_enum_fmt_vid_out_mplane = vidioc_enum_fmt_vid_out_mplane,
	.vidioc_g_fmt_vid_cap_mplane = vidioc_g_fmt_vid_cap_mplane,
	.vidioc_g_fmt_vid_out_mplane = vidioc_g_fmt_vid_out_mplane,
	.vidioc_try_fmt_vid_cap_mplane = vidioc_try_fmt_vid_cap_mplane,
	.vidioc_try_fmt_vid_out_mplane = vidioc_try_fmt_vid_out_mplane,
	.vidioc_s_fmt_vid_cap_mplane = vidioc_s_fmt_vid_cap_mplane,
	.vidioc_s_fmt_vid_out_mplane = vidioc_s_fmt_vid_out_mplane,
	.vidioc_g_crop = vidioc_g_crop,
	.vidioc_reqbufs = vidioc_reqbufs,
	.vidioc_querybuf = vidioc_querybuf,
	.vidioc_qbuf = vidioc_qbuf,
	.vidioc_dqbuf = vidioc_dqbuf,
	.vidioc_expbuf = vidioc_expbuf,
	.vidioc_streamon = vidioc_streamon,
	.vidioc_streamoff = vidioc_streamoff,
};

/**
 * Device operations
 */

static int virtio_vdec_open(struct file *file)
{
	struct virtio_vdec *dev = video_drvdata(file);
	struct virtio_vdec_ctx *ctx = NULL;
	struct v4l2_ctrl_handler *hdl;

	/* Initialize ctx */
	ctx = kzalloc(sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;

	v4l2_fh_init(&ctx->fh, video_devdata(file));
	file->private_data = &ctx->fh;

	/*  hdl */
	ctx->dev = dev;
	hdl = &ctx->hdl;
	v4l2_ctrl_handler_init(hdl, 4);
	if (hdl->error) {
		v4l2_ctrl_handler_free(hdl);
		kfree(ctx);
		return hdl->error;
	}
	ctx->fh.ctrl_handler = hdl;
	v4l2_ctrl_handler_setup(hdl);
	v4l2_fh_add(&ctx->fh);

	ctx->state = INITIALIZATION;

	/* Initialize src/dst formats */
	ctx->vdec_src_fmt = get_default_format(dev, true);
	ctx->vdec_dst_fmt = get_default_format(dev, false);

	return 0;
}

static const struct v4l2_file_operations virtio_vdec_fops = {
	.owner = THIS_MODULE,
	.open = virtio_vdec_open,
	/* .release = virtio_vdec_release, */
	.unlocked_ioctl = video_ioctl2,
	/* .poll = virtio_vdec_poll, */
	/* .mmap = virtio_vdec_mmap, */
};

static int fill_supported_format(struct virtio_vdec *dev)
{
	struct host_req_subscription sub;
	int ret;

	init_host_req_subscription_query(&sub);
	register_subscription(dev, &sub);

	ret = vdec_send_request_query(dev);
	if (ret)
		return ret;

	wait_for_subscribed_request(&sub);

	return 0;
}

static int virtvdec_probe(struct virtio_device *virt_dev)
{
	int i;
	int ret;
	struct virtio_vdec *dev;
	struct video_device *vid_dev;
	vq_callback_t *vq_callbacks[] = {vq_in_cb, NULL};
	static const char *const vq_names[] = {"in", "out"};

	dev = devm_kzalloc(&virt_dev->dev, sizeof(*dev), GFP_KERNEL);
	if (!dev)
		return -ENOMEM;

	virt_dev->priv = dev;
	dev->virt_dev = virt_dev;

	/* Initialize counters */
	dev->buffer_count = 0;
	for (i = 0; i < VIRTIO_VDEC_MAX_INSTANCE_NUM; ++i)
		dev->instance2ctx[i] = NULL;

	/*  Initialize video device (mimic go2001 driver in v3.14) */
	mutex_init(&dev->vdec_lock);

	vid_dev = &dev->dec_vdev;
	strlcpy(vid_dev->name, "virtio-vdec", sizeof(vid_dev->name));
	vid_dev->v4l2_dev = &dev->v4l2_dev;
	vid_dev->fops = &virtio_vdec_fops;
	vid_dev->device_caps = V4L2_CAP_VIDEO_M2M_MPLANE | V4L2_CAP_STREAMING;
	vid_dev->vfl_dir = VFL_DIR_M2M;
	vid_dev->ioctl_ops = &virtio_vdec_ioctl_dec_ops;
	vid_dev->lock = &dev->vdec_lock;
	vid_dev->release = video_device_release_empty;
	video_set_drvdata(vid_dev, dev);

	/*  Initialize Virtio device */
	for (i = 0; i < VIRTIO_VDEC_QUEUE_COUNT; i++)
		mutex_init(&dev->vq_locks[i]);

	ret = virtio_find_vqs(virt_dev, 2, dev->vqs, vq_callbacks, vq_names,
			      NULL);
	if (ret) {
		dev_err(&virt_dev->dev,
			"failed to find virtio vdec queues: %d\n", ret);
		return ret;
	}

	INIT_WORK(&dev->in_vq_work, vq_in_work_handler);
	INIT_WORK(&dev->out_vq_work, vq_out_work_handler);
	INIT_LIST_HEAD(&dev->host_req_subscriptions);

	/* lock is unneeded as we have unique ownership here */
	ret = init_inqueue_locked(dev->vqs[VIRTIO_VDEC_VQ_IN]);
	if (ret) {
		dev_err(&virt_dev->dev, "failed to fill in virtqueue: %d", ret);
		return ret;
	}

	virtio_device_ready(virt_dev);
	virtqueue_kick(dev->vqs[VIRTIO_VDEC_VQ_IN]);

	/* Query capability via virtio */
	ret = fill_supported_format(dev);
	if (ret)
		return ret;

	/* Register */
	ret = v4l2_device_register(&virt_dev->dev, &dev->v4l2_dev);
	if (ret) {
		dev_err(&virt_dev->dev, "failed registering V4L2 device\n");
		return ret;
	}

	ret = video_register_device(vid_dev, VFL_TYPE_GRABBER, 0);
	if (ret)
		goto unregister_v4l2_device;

	v4l2_info(&dev->v4l2_dev, "Device registered as /dev/video%d\n",
		  vid_dev->num);

	return 0;

unregister_v4l2_device:
	v4l2_device_unregister(&dev->v4l2_dev);
	mutex_destroy(&dev->vdec_lock);
	return ret;
}

static void virtvdec_remove(struct virtio_device *virt_dev)
{
	/* TODO(keiichiw): implement */
}

static struct virtio_device_id id_table[] = {
	{VIRTIO_ID_VDEC, VIRTIO_DEV_ANY_ID},
	{0},
};

static struct virtio_driver virtio_vdec_driver = {
	.driver.name = KBUILD_MODNAME,
	.driver.owner = THIS_MODULE,
	.id_table = id_table,
	.probe = virtvdec_probe,
	.remove = virtvdec_remove,
};

module_virtio_driver(virtio_vdec_driver);
MODULE_DEVICE_TABLE(virtio, id_table);
MODULE_DESCRIPTION("Virtio video decode driver");
MODULE_AUTHOR("Keiichi Watanabe <keiichiw@chromium.org>");
MODULE_LICENSE("GPL");
