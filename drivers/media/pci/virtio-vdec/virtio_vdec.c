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
#include <linux/virtio_vdec.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-event.h>
#include <media/v4l2-ioctl.h>
#include <media/v4l2-mem2mem.h>
#include <media/videobuf2-dma-sg.h>
#include <media/videobuf2-vmalloc.h>
#define VIRTIO_VDEC_NAME "virtio_vdec"
#define VIRTIO_VDEC_DEVELOP

#define DST_QUEUE_OFF_BASE (1 << 30)

/* TODO(keiichiw): Remove vdec_debug. We should use dev_debug instead. */
#define vdec_debug(fmt, args...)                                               \
	pr_info("%s: %d: " fmt, __func__, __LINE__, ##args)

#define vdec_err(virt_vdev, fmt, args...)                                      \
	dev_err(&virt_vdev->dec_vdev.dev, "%s:%d " fmt, __func__, __LINE__,    \
		##args)

#define buftype2str(typ)                                                       \
	buf_type == VIRTIO_VDEC_GUEST_REQ_BUFFER_TYPE_BITSTREAM ?              \
		"BITSTREAM" :                                                  \
		"FRAME"

/* TODO(keiichiw): Only for debugging. Will be removed */
#define mutex_lock(x)                                                          \
	do {                                                                   \
		vdec_debug("Want lock: %s", #x);                               \
		mutex_lock(x);                                                 \
		vdec_debug("Got lock: %s", #x);                                \
	} while (0)

#define mutex_unlock(x)                                                        \
	do {                                                                   \
		mutex_unlock(x);                                               \
		vdec_debug("Released lock: %s", #x);                           \
	} while (0)

/**
 * Utility functions for debugging
 * TODO(keiichiw): The following functions are only for development.
 * I will remove them after everything starts working.
 */
/* The caller must make sure that str points a 5-bytes consecutive memories */
static char *debug_fourcc2str(u32 fourcc, char *str)
{
	char a = fourcc & 0xFF;
	char b = (fourcc >> 8) & 0xFF;
	char c = (fourcc >> 16) & 0xFF;
	char d = (fourcc >> 24) & 0xFF;

	snprintf(str, 5, "%c%c%c%c", a, b, c, d);
	return str;
}

static void debug_v4l2_format(const struct v4l2_format *f)
{
	int i;
	char fourcc[5] = { 0 }; /* only for debug printing */

	debug_fourcc2str(f->fmt.pix_mp.pixelformat, fourcc);

	vdec_debug("v4l2_format {");
	vdec_debug("  type: %d", f->type);
	vdec_debug("  pix_mp: %s", fourcc);
	vdec_debug("  width: %d", f->fmt.pix_mp.width);
	vdec_debug("  height: %d", f->fmt.pix_mp.height);
	vdec_debug("  num_planes: %d", f->fmt.pix_mp.num_planes);
	for (i = 0; i < f->fmt.pix_mp.num_planes; ++i) {
		vdec_debug("    plane[%d] (sizeimage: %d, bytesperline: %d)", i,
			   f->fmt.pix_mp.plane_fmt[i].sizeimage,
			   f->fmt.pix_mp.plane_fmt[i].bytesperline);
	}
	vdec_debug("}");
}

static void debug_vdec_host_req_print(const struct virtio_vdec_host_req *req)
{
	static const char *const req2str[] = {
		"OPEN",
		"SET_BUFFER_COUNT",
		"REGISTER_BUFFER",
		"BITSTREAM_BUFFER",
		"STREAM_INFO",
		"FRAME_BUFFER",
		"DRAINED",
		"FLUSHED",
		"CLOSE",
		"EOS",
	};

	vdec_debug("incoming host_req: {");

	switch (req->type) {
	case VIRTIO_VDEC_HOST_REQ_UNDEFINED:
		vdec_debug("  type : UNDEFINED");
		break;
	case VIRTIO_VDEC_HOST_REQ_QUERY:
		vdec_debug("  type : QUERY");
		break;
	case VIRTIO_VDEC_HOST_REQ_NOTIFY_GLOBAL_ERROR:
		vdec_debug("  type : NOTIFY_GLOBAL_ERROR");
		break;
	default:
		if (req->type >= VIRTIO_VDEC_HOST_REQ_OPEN &&
		    req->type <= VIRTIO_VDEC_HOST_REQ_EOS)
			vdec_debug("  type : %s",
				   req2str[req->type - VIRTIO_VDEC_HOST_REQ_OPEN]);
		else
			vdec_debug("  type : unknown(0x%x)\nBUG!!!!", req->type);
	}

	switch (req->type) {
	case VIRTIO_VDEC_GUEST_REQ_QUERY: {
		int i;
		char fourcc[5] = { 0 };
		const struct virtio_vdec_host_req_query *req_query =
			&req->query;

		vdec_debug("  host_req_query {");
		vdec_debug("    bitstream_formats:");
		for (i = 0; i < ARRAY_SIZE(req_query->bitstream_formats); ++i) {
			if (!req_query->bitstream_formats[i].mask)
				continue;
			debug_fourcc2str(req_query->bitstream_formats[i].fourcc,
					 fourcc);
			vdec_debug("      (%d): %s", i, fourcc);
		}
		vdec_debug("    frame_formats:");
		for (i = 0; i < ARRAY_SIZE(req_query->frame_formats); ++i) {
			if (!req_query->frame_formats[i].mask)
				continue;
			debug_fourcc2str(req_query->frame_formats[i].fourcc,
					 fourcc);
			vdec_debug("      (%d): %s", i, fourcc);
		}
		vdec_debug("  }");
		break;
	}
	default:
		break;
	}
	vdec_debug("  result: %u", req->result);
	vdec_debug("}");
}

/**
 * struct vdec_host_req_subscription - Used to specify a host request to be
 * waited for.
 */
struct vdec_host_req_subscription {
	struct list_head list;
	struct completion completion;
	u32 type;
	u32 instance_id;

	int result;
};

#define DEFINE_SUBSCRIPTION(name, req, id)                                     \
	struct vdec_host_req_subscription name = {                             \
		.type = VIRTIO_VDEC_HOST_REQ_##req,                            \
		.instance_id = id,                                             \
	}

#define DEFINE_SUBSCRIPTION_QUERY(name) DEFINE_SUBSCRIPTION(name, QUERY, 0)
#define DEFINE_SUBSCRIPTION_OPEN(name, id) DEFINE_SUBSCRIPTION(name, OPEN, id)
#define DEFINE_SUBSCRIPTION_CLOSE(name, id) DEFINE_SUBSCRIPTION(name, CLOSE, id)
#define DEFINE_SUBSCRIPTION_SET_BUFFER_COUNT(name, id)                         \
	DEFINE_SUBSCRIPTION(name, SET_BUFFER_COUNT, id)
#define DEFINE_SUBSCRIPTION_FLUSHED(name, id)                                  \
	DEFINE_SUBSCRIPTION(name, FLUSHED, id)

static bool
virtvdec_match_host_req_subscription(struct virtio_vdec_host_req *req,
				     struct vdec_host_req_subscription *sub)
{
	if (req->type != sub->type)
		return false;
	switch (req->type) {
	case VIRTIO_VDEC_HOST_REQ_QUERY:
		/*
		 * No need to check instance_id for
		 * VIRTIO_VDEC_HOST_REQ_QUERY.
		 */
		vdec_debug("HOST_REQ_QUERY arrived");
		return true;
	case VIRTIO_VDEC_HOST_REQ_OPEN:
		vdec_debug("HOST_REQ_OPEN arrived");
		return req->instance_id == sub->instance_id;
	case VIRTIO_VDEC_HOST_REQ_CLOSE:
		vdec_debug("HOST_REQ_CLOSE arrived");
		return req->instance_id == sub->instance_id;
	case VIRTIO_VDEC_HOST_REQ_SET_BUFFER_COUNT:
		vdec_debug("HOST_REQ_SET_BUFFER arrived");
		return req->instance_id == sub->instance_id;
	case VIRTIO_VDEC_HOST_REQ_FLUSHED:
		vdec_debug("HOST_REQ_FLUSHED arrived");
		return req->instance_id == sub->instance_id;
	default:
		vdec_debug("HOST_REQ_%d arrived", req->type);
		return false;
	}
}

/**
 * struct virtio_vdec - VirtIO video decode driver data.
 *
 * @vdec_host_req_subscriptions: list of vdec_host_req_subscription.
 * @vdec_context_list: list of virtvdec_ctx.
 * @instance_count: number of instances created so far.
 *
 * TODO(keiichiw): More comments for other fields.
 */
struct virtio_vdec {
	struct virtio_device *virt_dev;
	struct video_device dec_vdev;
	struct v4l2_device v4l2_dev;
	struct virtio_vdec_format_desc
		bitstream_formats[VIRTIO_VDEC_NUM_FORMATS];
	struct virtio_vdec_format_desc frame_formats[VIRTIO_VDEC_NUM_FORMATS];
	/* lock for video device and  vb2 queue */
	struct mutex vdec_lock;
	/* Input Queue: Host -> Guest */
	struct virtqueue *vq_in;
	struct mutex vq_in_lock;
	struct work_struct vq_in_work;
	/* Output Queue: Guest -> Host */
	struct virtqueue *vq_out;
	struct mutex vq_out_lock;
	struct work_struct vq_out_work;

	wait_queue_head_t out_waitq;

	struct list_head vdec_host_req_subscriptions;
	struct list_head vdec_context_list;

	int instance_count;
};

/**
 * enum virtio_vdec_state - State of V4L2 stateful video decoder
 */
enum virtio_vdec_state {
	INITIALIZING = 0,
	CAPTURE_SETUP,
	STOPPED,
	DECODING,
	RES_CHANGE,
	DRAINING,
	DRAINED,
	SEEK,
	/*
	 * TODO(keiichiw): If the driver gets into the ERROR state,
	 * any operation from the user should be declined.
	 */
	ERROR,
};

static void debug_print_state(enum virtio_vdec_state state)
{
	static const char *const state2str[] = {
		"INITIALIZING", "CAPTURE_SETUP", "STOPPED",
		"DECODING",     "RES_CHANGE",    "DRAINING",
		"DRAIN",	"SEEK",		 "ERROR",
	};

	if (state >= 0 && state < ARRAY_SIZE(state2str))
		vdec_debug("STATE: %s", state2str[state]);
	else
		vdec_debug("BUG: invalid state: %d", state);
}

/**
 * struct virtvdec_ctx - Context (instance) private data.
 *
 * @fh:		V4L2 file handler.
 * @dev:		Driver data to which the context belongs.
 * @hdl:		Control handler.
 *
 * @src_fmt:		V4L2 pixel format of active source format.
 * @dst_fmt:		V4L2 pixel format of active destination format.
 *
 * @instance_id:	ID for decoder instance_id.
 *
 * TODO(keiichiw): more comments for other members.
 */
struct virtvdec_ctx {
	struct list_head list;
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
	u32 min_frame_buffer_count;
	u32 max_frame_buffer_count;
	/* For reqbufs */
	struct vb2_queue src_vbq;
	struct list_head src_queue;
	struct vb2_queue dst_vbq;
	struct list_head dst_queue;
	bool has_host_session; // true if open request was already succeeded
	int instance_id;

	/* Controls */
	struct v4l2_ctrl_handler ctrl_handler;

	/*
	 * Store one CAPTURE buffer to notify DRAINED to the user.
	 *
	 * Note: the value of VIRTIO_VDEC_DRAINED_NOTIFICATION_BUFFER_INDEX must
	 * be 0 since there is no guarantee how many buffers the client will
	 * enqueue.
	 *
	 * TODO(tfiga, keiichiw): Any better solution?
	 */
#define VIRTIO_VDEC_DRAINED_NOTIFICATION_BUFFER_INDEX 0
	struct vb2_buffer *drained_notification_buf;

	/*
	 * If VIRTIO_VDEC_HOST_REQ_DRAINED comes when wait_drained is true,
	 * drained_notification_buf will be returned with V4L2_BUF_FLAG_LAST.
	 */
	bool wait_drained;

	/* Sets of resource handles registered to the host */
	struct list_head registered_outbuf_handles;
	struct list_head registered_capbuf_handles;

#define VIRTIO_VDEC_MAX_BUFFER_COUNT 32
	/* Mapping from an buffer index to handle */
	/* We assume that 0 is an invalid handle? */
	u32 outbuf_resource_handle[VIRTIO_VDEC_MAX_BUFFER_COUNT];
	u32 capbuf_resource_handle[VIRTIO_VDEC_MAX_BUFFER_COUNT];

	/* Mapping from an buffer index to vb2_buffer */
	struct vb2_buffer *vb2_output_buffers[VIRTIO_VDEC_MAX_BUFFER_COUNT];
	struct vb2_buffer *vb2_capture_buffers[VIRTIO_VDEC_MAX_BUFFER_COUNT];
};

struct virtio_vdec_buf {
	struct vb2_v4l2_buffer vb;
	struct list_head list;
};

static inline struct virtio_vdec_buf *
virtvdec_to_virtio_vdec_buf(struct vb2_buffer *buf)
{
	return container_of(to_vb2_v4l2_buffer(buf), struct virtio_vdec_buf,
			    vb);
}

static struct virtvdec_ctx *virtvdec_get_context(struct virtio_vdec *const dev,
						 const int instance_id)
{
	struct virtvdec_ctx *ctx, *next;

	WARN_ON(!mutex_is_locked(&dev->vdec_lock));

	list_for_each_entry_safe(ctx, next, &dev->vdec_context_list, list) {
		if (ctx->instance_id == instance_id)
			return ctx;
	}

	return NULL;
}

static void virtvdec_del_context(struct virtio_vdec *const dev,
				 const int instance_id)
{
	struct virtvdec_ctx *ctx, *next;

	WARN_ON(!mutex_is_locked(&dev->vdec_lock));

	list_for_each_entry_safe(ctx, next, &dev->vdec_context_list, list) {
		if (ctx->instance_id == instance_id) {
			list_del_init(&ctx->list);
			mutex_unlock(&dev->vdec_lock);
			return;
		}
	}

	//vdec_err(dev, "A session with instance_id %d doesn't exist",
	//instance_id);
}

static int virtvdec_initialize_instance_id(struct virtvdec_ctx *ctx)
{
	struct virtio_vdec *dev = ctx->dev;

	WARN_ON(!mutex_is_locked(&dev->vdec_lock));

	ctx->instance_id = dev->instance_count;
	dev->instance_count += 1;
	list_add_tail(&ctx->list, &dev->vdec_context_list);

	return 0;
}

static struct virtvdec_ctx *virtvdec_fh_to_ctx(struct v4l2_fh *fh)
{
	struct virtvdec_ctx *ctx = container_of(fh, struct virtvdec_ctx, fh);
	return ctx;
}

/**
 * Utilities
 */
static struct virtio_vdec_format_desc *
virtvdec_find_format(struct virtio_vdec *dev, u32 fourcc, bool bitstream_format)
{
	struct virtio_vdec_format_desc *formats;
	int i;

	if (bitstream_format)
		formats = dev->bitstream_formats;
	else
		formats = dev->frame_formats;

	for (i = 0; i < VIRTIO_VDEC_NUM_FORMATS; i++) {
		struct virtio_vdec_format_desc *fmt = &formats[i];

		if (fmt->mask == 0)
			continue;
		if (fmt->fourcc == fourcc) {
			if (bitstream_format)
				return fmt;
			/*
			 * Check if this raw format the format is compatible
			 * with the currently set coded format.
			 */

			/*
			 * TODO(keiichiw): This comment out must be removed.
			 * if (ctx->vdec_src_fmt->mask & BIT(i))
			 */
			return fmt;
		}
	}
	return NULL;
}

/**
 * Utilities for vdec_host_req_subscription.
 *
 * These functions are used for synchronous requests.
 * One subscription is expected to be matched with exactly one host request.
 */
static void virtvdec_host_req_subscribe(struct virtio_vdec *dev,
					struct vdec_host_req_subscription *sub)
{
	WARN_ON(!mutex_is_locked(&dev->vdec_lock));

	init_completion(&sub->completion);

	list_add_tail(&sub->list, &dev->vdec_host_req_subscriptions);
}

static void virtvdec_host_req_wait(struct virtio_vdec *dev,
				   struct vdec_host_req_subscription *sub)
{
	WARN_ON(!mutex_is_locked(&dev->vdec_lock));

	mutex_unlock(&dev->vdec_lock);
	wait_for_completion(&sub->completion);
	mutex_lock(&dev->vdec_lock);
}

/**
 * Virtqueue operations
 */
static int virtvdec_process_host_req_query(struct virtio_vdec *dev,
					   struct virtio_vdec_host_req *req)
{
	WARN_ON(!mutex_is_locked(&dev->vdec_lock));

	if (req->result != VIRTIO_VDEC_HOST_REQ_RESULT_SUCCESS) {
		vdec_err(dev, "Failed to query to the host : %d", req->result);
		return req->result;
	}

	memcpy(dev->bitstream_formats, &req->query.bitstream_formats,
	       sizeof(dev->bitstream_formats));
	memcpy(dev->frame_formats, &req->query.frame_formats,
	       sizeof(dev->frame_formats));

	return 0;
}

static void virtvdec_set_capture_format(struct virtvdec_ctx *ctx,
					struct v4l2_pix_format_mplane *pix_mp)
{
	int i;

	for (i = 0; i < pix_mp->num_planes; ++i) {
		pix_mp->plane_fmt[i].bytesperline = pix_mp->width;
		pix_mp->plane_fmt[i].sizeimage =
			pix_mp->plane_fmt[i].bytesperline * pix_mp->height;

		/*
		 * All of multiplanar formats we support have chroma
		 * planes subsampled by 2.
		 *
		 * TODO(keiichiw): This can be wrong for some formats like YUV420.
		 * We might be able to a helper for this computation.
		 * https://lore.kernel.org/lkml/cover.8ec406bf8f4f097e9dc909d5aac466556822f592.1555487650.git-series.maxime.ripard@bootlin.com/
		 */
		if (i != 0)
			pix_mp->plane_fmt[i].sizeimage /= 2;
	}

	ctx->dst_fmt = *pix_mp;
}

static int
virtvdec_process_host_req_stream_info(struct virtio_vdec *dev,
				      struct virtio_vdec_host_req *h_req)
{
	struct virtvdec_ctx *ctx;
	struct virtio_vdec_host_req_stream_info *info = &h_req->stream_info;
	struct v4l2_pix_format_mplane pix_mp = {};

	static const struct v4l2_event event = {
		.type = V4L2_EVENT_SOURCE_CHANGE,
		.u.src_change.changes = V4L2_EVENT_SRC_CH_RESOLUTION
	};

	WARN_ON(!mutex_is_locked(&dev->vdec_lock));

	ctx = virtvdec_get_context(dev, h_req->instance_id);
	if (!ctx) {
		vdec_err(
			dev,
			"Invalid instance_id passed from the host for stream_info: %d",
			h_req->instance_id);
		return -EINVAL;
	}

	/* Store stream information */
	/* Only support MPLANE */
	pix_mp = ctx->dst_fmt;
	pix_mp.pixelformat = info->raw_fourcc;
	pix_mp.width = info->fb_width;
	pix_mp.height = info->fb_height;

	/* num_planes */
	/*
	 * TODO(keiichiw): Is it okay to hard-code this?
	 * Also which NV12 or NV12M should we use? (this is host-side's problem, though)
	 */
	if (pix_mp.pixelformat == V4L2_PIX_FMT_NV12 ||
	    pix_mp.pixelformat == V4L2_PIX_FMT_NV12M)
		pix_mp.num_planes = 2;
	else if (pix_mp.pixelformat == V4L2_PIX_FMT_YVU420)
		pix_mp.num_planes = 3;
	else {
		vdec_err(dev, "Unknown pixel format: %d", pix_mp.pixelformat);
		return -EINVAL;
	}

	virtvdec_set_capture_format(ctx, &pix_mp);

	ctx->min_frame_buffer_count = info->min_frame_buffer_count;
	ctx->max_frame_buffer_count = info->max_frame_buffer_count;
	ctx->crop.c.left = info->crop.left;
	ctx->crop.c.top = info->crop.top;
	ctx->crop.c.width = info->crop.width;
	ctx->crop.c.height = info->crop.height;

	if (ctx->state == INITIALIZING)
		ctx->state = CAPTURE_SETUP;

	v4l2_event_queue_fh(&ctx->fh, &event);

	return 0;
}

static void virtvdec_vb2_buffer_done(struct virtvdec_ctx *ctx,
				     bool output_buffer, int buffer_id,
				     u64 timestamp)
{
	struct vb2_buffer *vb;

	WARN_ON(!mutex_is_locked(&ctx->dev->vdec_lock));

	if (output_buffer)
		vb = ctx->vb2_output_buffers[buffer_id];
	else
		vb = ctx->vb2_capture_buffers[buffer_id];

	if (buffer_id < 0 || VIRTIO_VDEC_MAX_BUFFER_COUNT <= buffer_id) {
		vdec_err(ctx->dev, "invalid buffer_id for %s buffer: %d",
			 output_buffer ? "OUTPUT" : "CAPTURE", buffer_id);
		return;
	}

	if (!vb) {
		vdec_err(ctx->dev, "empty %s buffer: %d",
			 output_buffer ? "OUTPUT" : "CAPTURE", buffer_id);
		return;
	}

	vb->timestamp = timestamp * NSEC_PER_SEC;
	vb2_buffer_done(vb, VB2_BUF_STATE_DONE);
}

static int virtvdec_lookup_index_from_handle(struct virtvdec_ctx *ctx,
					     bool output_buffer, int handle)
{
	u32 *handle_table;
	int i;

	WARN_ON(!mutex_is_locked(&ctx->dev->vdec_lock));

	if (output_buffer)
		handle_table = ctx->outbuf_resource_handle;
	else
		handle_table = ctx->capbuf_resource_handle;

	for (i = 0; i < VIRTIO_VDEC_MAX_BUFFER_COUNT; ++i) {
		if (handle_table[i] == handle)
			return i;
	}

	vdec_err(ctx->dev, "Invalid handle for %s: %d",
		 output_buffer ? "OUTPUT" : "CAPTURE", handle);

	return -1;
}

static int virtvdec_process_host_req_buffer(struct virtio_vdec *dev,
					    struct virtio_vdec_host_req *h_req,
					    bool output_buffer)
{
	struct virtvdec_ctx *ctx;
	u32 index;
	u64 timestamp;
	struct list_head *queue;
	struct virtio_vdec_buf *cur, *next;

	WARN_ON(!mutex_is_locked(&dev->vdec_lock));

	vdec_debug("Host request for %s buffer",
		   output_buffer ? "OUTPUT" : "CAPTURE");

	ctx = virtvdec_get_context(dev, h_req->instance_id);
	if (!ctx) {
		vdec_err(dev, "Invalid instance_id: %d", h_req->instance_id);
		return -EINVAL;
	}

	vdec_debug("ctx found: id=%d", h_req->instance_id);

	if (output_buffer) {
		index = virtvdec_lookup_index_from_handle(
			ctx, true, h_req->bitstream_buffer.handle);
		timestamp = 0; /* Don't need timestamp for OUTPUT buffer*/
		queue = &ctx->src_queue;

		vdec_debug("delete from src_queue");
	} else {
		/* TODO(keiichiw): Assuming a same handle is used for all planes */
		index = virtvdec_lookup_index_from_handle(
			ctx, false, h_req->frame_buffer.handles[0]);
		timestamp = h_req->frame_buffer.cookie;
		queue = &ctx->dst_queue;

		vdec_debug("delete from dst_queue");
	}

	list_for_each_entry_safe(cur, next, queue, list) {
		if (cur->vb.vb2_buf.index == index) {
			list_del_init(&cur->list);
			break;
		}
	}

	virtvdec_vb2_buffer_done(ctx, output_buffer, index, timestamp);

	return 0;
}

static int virtvdec_process_host_req_drained(struct virtio_vdec *dev,
					     struct virtio_vdec_host_req *h_req)
{
	struct virtvdec_ctx *ctx;

	WARN_ON(!mutex_is_locked(&dev->vdec_lock));

	ctx = virtvdec_get_context(dev, h_req->instance_id);
	if (!ctx) {
		vdec_err(dev, "DRAINED notified for invalid instance_id: %d",
			 h_req->instance_id);
		return -EINVAL;
	}

	if (!ctx->wait_drained)
		return 0;
	ctx->wait_drained = false;

	if (!ctx->drained_notification_buf) {
		vdec_err(dev,
			 "drained_notification_buf is not stored: instance=%d",
			 h_req->instance_id);
		return -EINVAL;
	}

	to_vb2_v4l2_buffer(ctx->drained_notification_buf)->flags |=
		V4L2_BUF_FLAG_LAST;
	ctx->drained_notification_buf->planes[0].bytesused = 0;
	vb2_buffer_done(ctx->drained_notification_buf, VB2_BUF_STATE_DONE);

	list_del(&virtvdec_to_virtio_vdec_buf(ctx->drained_notification_buf)
			  ->list);
	ctx->drained_notification_buf = NULL;

	ctx->state = DRAINED;

	vdec_debug("Notified DRAINED");
	return 0;
}

static int virtvdec_process_host_req(struct virtio_vdec *dev,
				     struct virtio_vdec_host_req *req)
{
	WARN_ON(!mutex_is_locked(&dev->vdec_lock));

	debug_vdec_host_req_print(req);

	if (req->result) {
		struct virtvdec_ctx *ctx;

		vdec_err(dev, "Error notified from the host: %d", req->type);

		ctx = virtvdec_get_context(dev, req->instance_id);
		if (!ctx)
			return -EINVAL;

		/* TODO(b/139331471): Proper error handling */
		ctx->state = ERROR;
	}

	switch (req->type) {
	case VIRTIO_VDEC_HOST_REQ_QUERY:
		return virtvdec_process_host_req_query(dev, req);
	case VIRTIO_VDEC_HOST_REQ_STREAM_INFO:
		return virtvdec_process_host_req_stream_info(dev, req);
	case VIRTIO_VDEC_HOST_REQ_BITSTREAM_BUFFER:
		return virtvdec_process_host_req_buffer(dev, req,
							true /* OUTPUT */);
	case VIRTIO_VDEC_HOST_REQ_FRAME_BUFFER:
		return virtvdec_process_host_req_buffer(dev, req,
							false /* CAPTURE */);
	case VIRTIO_VDEC_HOST_REQ_DRAINED:
		return virtvdec_process_host_req_drained(dev, req);
	case VIRTIO_VDEC_HOST_REQ_OPEN:
	case VIRTIO_VDEC_HOST_REQ_CLOSE:
	case VIRTIO_VDEC_HOST_REQ_SET_BUFFER_COUNT:
	case VIRTIO_VDEC_HOST_REQ_REGISTER_BUFFER:
	case VIRTIO_VDEC_HOST_REQ_FLUSHED:
		/* Do nothing */
		return 0;
	default:
		vdec_err(dev, "Got an unknown host request from the host: %d",
			 req->type);
		return -EINVAL;
	}
}

/**
 * virtvdec_check_subscription - Call complete() if the incoming request is
 * subscribed.
 */
static void virtvdec_check_subscription(struct virtio_vdec *dev,
					struct virtio_vdec_host_req *req,
					int result)
{
	struct vdec_host_req_subscription *sub, *next;

	WARN_ON(!mutex_is_locked(&dev->vdec_lock));

	list_for_each_entry_safe(sub, next, &dev->vdec_host_req_subscriptions,
				  list) {
		if (virtvdec_match_host_req_subscription(req, sub)) {
			sub->result = result;
			complete(&sub->completion);
			list_del(&sub->list);
			break;
		}
	}
}

static int virtvdec_vq_add_inbuf(struct virtqueue *vq,
				 struct virtio_vdec_host_req *buffer)
{
	struct scatterlist sg[1];

	sg_init_one(sg, buffer, sizeof(*buffer));
	return virtqueue_add_inbuf(vq, sg, ARRAY_SIZE(sg), buffer, GFP_KERNEL);
}

static void virtvdec_vq_in_work_handler(struct work_struct *work)
{
	struct virtio_vdec *dev;
	u32 len;
	struct virtio_vdec_host_req *req;
	bool kick_vq = false;

	dev = container_of(work, struct virtio_vdec, vq_in_work);

	mutex_lock(&dev->vdec_lock);
	mutex_lock(&dev->vq_in_lock);
	vdec_debug("start processing host_req");
	while ((req = virtqueue_get_buf(dev->vq_in, &len)) != NULL) {
		int ret;

		mutex_unlock(&dev->vq_in_lock);
		ret = virtvdec_process_host_req(dev, req);
		virtvdec_check_subscription(dev, req, ret);
		mutex_lock(&dev->vq_in_lock);
		/* Reuse the inqueue entry */
		WARN_ON(virtvdec_vq_add_inbuf(dev->vq_in, req) < 0);
		kick_vq = true;
	}
	if (kick_vq)
		virtqueue_kick(dev->vq_in);

	mutex_unlock(&dev->vq_in_lock);
	mutex_unlock(&dev->vdec_lock);
}

static void virtvdec_vq_in_cb(struct virtqueue *vq)
{
	struct virtio_vdec *dev = vq->vdev->priv;

	schedule_work(&dev->vq_in_work);
}

static void virtvdec_vq_out_work_handler(struct work_struct *work)
{
	struct virtio_vdec *dev =
		container_of(work, struct virtio_vdec, vq_out_work);
	struct virtio_vdec_guest_req *req;
	u32 len;
	bool wake_waitq = false;

	mutex_lock(&dev->vq_out_lock);
	while ((req = virtqueue_get_buf(dev->vq_out, &len)) != NULL) {
		wake_waitq = true;
		kfree(req);
	}
	mutex_unlock(&dev->vq_out_lock);

	if (wake_waitq)
		wake_up_interruptible_all(&dev->out_waitq);
}

static void virtvdec_vq_out_cb(struct virtqueue *vq)
{
	struct virtio_vdec *dev = vq->vdev->priv;

	/*
	 * TODO(keiichiw): Optimization idea
	 * - Invoke wake_up_interruptible_all(&dev->out_waitq) here.
	 * - Call virtqueue_get_buf() in virtvdec_send_request()
	 *
	 * cf. crrev.com/c/1585741/18/drivers/media/pci/virtio-vdec/virtio_vdec.c#937
	 */

	schedule_work(&dev->vq_out_work);
}

/* Expose virtqueue entries to the host as many as possible */
static int virtvdec_init_inqueue(struct virtio_vdec *dev)
{
	struct virtio_vdec_host_req *buffer;
	int ret;

	mutex_lock(&dev->vq_in_lock);

	while (dev->vq_in->num_free > 0) {
		buffer = devm_kzalloc(&dev->virt_dev->dev, sizeof(*buffer),
				      GFP_KERNEL);
		if (!buffer) {
			ret = -ENOMEM;
			goto clear_queue;
		}
		ret = virtvdec_vq_add_inbuf(dev->vq_in, buffer);
		if (ret) {
			vdec_err(
				dev,
				"virtio_vdec: failed to give inbuf to host: %d\n",
				ret);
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

/*
 * Enqueue a request to the virtqueue. If it fails, free |req| and return a
 * non-zero value.
 */
static int virtvdec_send_request(struct virtio_vdec *dev,
				 struct virtio_vdec_guest_req *req)
{
	struct scatterlist sg[1];
	int ret;

	WARN_ON(!mutex_is_locked(&dev->vdec_lock));

	mutex_lock(&dev->vq_out_lock);

	vdec_debug("req: size=%ld, fourcc=%d", sizeof(*req),
		   req->open.coded_fourcc);

	sg_init_one(sg, req, sizeof(*req));
	while ((ret = virtqueue_add_outbuf(dev->vq_out, sg, ARRAY_SIZE(sg), req,
					   GFP_KERNEL)) == -ENOSPC) {
		mutex_unlock(&dev->vq_out_lock);
		if (!wait_event_timeout(
			    dev->out_waitq,
			    atomic_read((atomic_t *)&dev->vq_out->num_free),
			    HZ)) {
			vdec_debug("failed to send Virtqueue req: -EBUSY");
			return -EBUSY;
		}
		mutex_lock(&dev->vq_out_lock);
	}

	if (ret) {
		vdec_debug("failed to send virtqueue req: %d", ret);
		goto error;
	}

	virtqueue_kick(dev->vq_out);
	mutex_unlock(&dev->vq_out_lock);
	return 0;

error:
	kfree(req);
	mutex_unlock(&dev->vq_out_lock);
	return ret;
}

/*
 * virtvdec_allocate_guest_req
 * Allocates and initialize virtio_vdec_guest_req struct. Returns NULL if it
 * failed to allocate the memory.
 */
static struct virtio_vdec_guest_req *
virtvdec_allocate_guest_req(const int type, const int instance_id)
{
	struct virtio_vdec_guest_req *req;

	req = kzalloc(sizeof(*req), GFP_KERNEL);
	if (!req)
		return NULL;

	req->type = type;
	req->instance_id = instance_id;

	return req;
}

static int virtvdec_send_request_query(struct virtio_vdec *dev)
{
	struct virtio_vdec_guest_req *req;

	vdec_debug("Send request: QUERY");
	req = virtvdec_allocate_guest_req(VIRTIO_VDEC_GUEST_REQ_QUERY, 0);
	if (req == NULL)
		return -ENOMEM;
	return virtvdec_send_request(dev, req);
}

static int virtvdec_send_request_open(struct virtvdec_ctx *ctx)
{
	struct virtio_vdec_guest_req *req;
	char fourcc[5] = { 0 }; /* only for debug printing */

	debug_fourcc2str(ctx->src_fmt.pixelformat, fourcc);
	vdec_debug("Send request: OPEN: id=%d, fourcc=%s", ctx->instance_id,
		   fourcc);

	req = virtvdec_allocate_guest_req(VIRTIO_VDEC_GUEST_REQ_OPEN,
					  ctx->instance_id);
	if (req == NULL)
		return -ENOMEM;

	req->open.coded_fourcc = ctx->src_fmt.pixelformat;

	return virtvdec_send_request(ctx->dev, req);
}

static int virtvdec_send_request_close(const struct virtvdec_ctx *ctx)
{
	struct virtio_vdec_guest_req *req;

	vdec_debug("Send request: CLOSE: id=%d", ctx->instance_id);

	req = virtvdec_allocate_guest_req(VIRTIO_VDEC_GUEST_REQ_CLOSE,
					  ctx->instance_id);
	if (req == NULL)
		return -ENOMEM;

	return virtvdec_send_request(ctx->dev, req);
}

static int virtvdec_send_request_set_buffer_count(struct virtvdec_ctx *ctx,
						  int buffer_type,
						  int buffer_count)
{
	struct virtio_vdec_guest_req *req;
	struct virtio_vdec_guest_req_set_buffer_count *req_set_bc;

	vdec_debug("Send request: SET_BUFFER_COUNT: id=%d, type=%d, count=%d",
		   ctx->instance_id, buffer_type, buffer_count);

	req = virtvdec_allocate_guest_req(
		VIRTIO_VDEC_GUEST_REQ_SET_BUFFER_COUNT, ctx->instance_id);
	if (req == NULL)
		return -ENOMEM;

	req_set_bc = &req->set_buffer_count;
	req_set_bc->type = buffer_type;
	req_set_bc->buffer_count = buffer_count;

	return virtvdec_send_request(ctx->dev, req);
}

static int virtvdec_get_dma_buf_handle(struct vb2_buffer *vb, u32 *handle)
{
	struct sg_table *sgt;
	int ret = 0;

	sgt = vb2_dma_sg_plane_desc(vb, 0);
	if (IS_ERR(sgt))
		return PTR_ERR(sgt);

	if (sgt->nents != 1)
		return -EINVAL;

	*handle = sg_dma_address(sgt->sgl);

	return ret;
}

static int virtvdec_send_request_register_buffer(struct virtvdec_ctx *ctx,
						 const int buf_type,
						 struct vb2_buffer *vb,
						 const u32 handle)
{
	struct virtio_vdec_guest_req *req;
	struct virtio_vdec_guest_req_register_buffer *req_buf;
	int i;

	vdec_debug("Send request: REGISTER_BUFFER %s: id=%d, index=%d",
		   buftype2str(buf_type), ctx->instance_id, vb->index);

	req = virtvdec_allocate_guest_req(VIRTIO_VDEC_GUEST_REQ_REGISTER_BUFFER,
					  ctx->instance_id);
	if (req == NULL)
		return -ENOMEM;

	req_buf = &req->register_buffer;
	req_buf->type = buf_type;

	req_buf->num_planes = vb->num_planes;
	for (i = 0; i < vb->num_planes; ++i) {
		req_buf->planes[i].handle = handle;
		req_buf->planes[i].length = vb->planes[i].length;

		/*
		 * Always use 0 for offset here.
		 * The offsets passed from the client are used in bitstream/frame requests
		 */
		req_buf->planes[i].offset = 0;
	}

	return virtvdec_send_request(ctx->dev, req);
}

static int virtvdec_send_request_ack_stream_info(struct virtvdec_ctx *ctx)
{
	struct virtio_vdec_guest_req *req;

	vdec_debug("Send request: ACK_STREAM_INFO: id=%d", ctx->instance_id);

	req = virtvdec_allocate_guest_req(VIRTIO_VDEC_GUEST_REQ_ACK_STREAM_INFO,
					  ctx->instance_id);
	if (req == NULL)
		return -ENOMEM;

	return virtvdec_send_request(ctx->dev, req);
}

static int virtvdec_send_request_bitstream_buffer(struct virtvdec_ctx *ctx,
						  struct vb2_buffer *vb)
{
	struct virtio_vdec_guest_req *req;
	struct virtio_vdec_guest_req_bitstream_buffer *bb;

	req = virtvdec_allocate_guest_req(
		VIRTIO_VDEC_GUEST_REQ_BITSTREAM_BUFFER, ctx->instance_id);
	if (req == NULL)
		return -ENOMEM;

	bb = &req->bitstream_buffer;
	bb->handle = ctx->outbuf_resource_handle[vb->index];
	bb->offset = vb->planes[0].data_offset;
	bb->length = vb->planes[0].bytesused;
	bb->cookie = vb->timestamp / NSEC_PER_SEC;

	vdec_debug("Send request: BITSTREAM_BUFFER: id=%d, handle=%d offset=%d length=%d, cookie=%lld",
		   ctx->instance_id, bb->handle, bb->offset, bb->length,
		   bb->cookie);

	return virtvdec_send_request(ctx->dev, req);
}

static int virtvdec_send_request_frame_buffer(struct virtvdec_ctx *ctx,
					      struct vb2_buffer *vb)
{
	struct virtio_vdec_guest_req *req;
	struct virtio_vdec_guest_req_frame_buffer *frame_buffer;
	struct v4l2_pix_format_mplane *dst_fmt = &ctx->dst_fmt;
	int handle;
	int i;

	WARN_ON(!mutex_is_locked(&ctx->dev->vdec_lock));

	vdec_debug("Send request: FRAME_BUFFER: id=%d, index=%d",
		   ctx->instance_id, vb->index);

	req = virtvdec_allocate_guest_req(VIRTIO_VDEC_GUEST_REQ_FRAME_BUFFER,
					  ctx->instance_id);
	if (req == NULL)
		return -ENOMEM;

	frame_buffer = &req->frame_buffer;
	handle = ctx->capbuf_resource_handle[vb->index];

	for (i = 0; i < dst_fmt->num_planes; ++i) {
		frame_buffer->planes[i].handle = handle;
		frame_buffer->planes[i].offset = vb->planes[i].data_offset;
		frame_buffer->planes[i].stride = dst_fmt->width;
		// We don't use length for framebuffer request
		//frame_buffer->planes[i].length = vb2_get_plane_payload(vb, i);
	}

	return virtvdec_send_request(ctx->dev, req);
}

static int virtvdec_send_request_drain(struct virtvdec_ctx *ctx)
{
	struct virtio_vdec_guest_req *req;

	vdec_debug("Send request: DRAIN: id=%d", ctx->instance_id);

	req = virtvdec_allocate_guest_req(VIRTIO_VDEC_GUEST_REQ_DRAIN,
					  ctx->instance_id);
	if (req == NULL)
		return -ENOMEM;

	return virtvdec_send_request(ctx->dev, req);
}

static int virtvdec_send_request_flush(struct virtvdec_ctx *ctx)
{
	struct virtio_vdec_guest_req *req;

	vdec_debug("Send request: FLUSH: id=%d", ctx->instance_id);

	req = virtvdec_allocate_guest_req(VIRTIO_VDEC_GUEST_REQ_FLUSH,
					  ctx->instance_id);
	if (req == NULL)
		return -ENOMEM;

	return virtvdec_send_request(ctx->dev, req);
}

/**
 * Video decoding controls
 */
static struct virtio_vdec_format_desc *
virtvdec_get_default_format(struct virtio_vdec *const dev,
			    const bool bitstream_format)
{
	int i;
	struct virtio_vdec_format_desc *formats;

	if (bitstream_format)
		formats = dev->bitstream_formats;
	else
		formats = dev->frame_formats;
	for (i = 0; i < VIRTIO_VDEC_NUM_FORMATS; ++i) {
		if (formats[i].mask)
			return &formats[i];
	}
	vdec_debug("default format not find: %d", bitstream_format);
	return NULL;
}

static int virtvdec_vidioc_querycap(struct file *file, void *priv,
				    struct v4l2_capability *cap)
{
	strlcpy(cap->driver, VIRTIO_VDEC_NAME, sizeof(cap->driver));
	strlcpy(cap->card, "virtio video decoder", sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info), "PCI: virtio-vdec");
	return 0;
}

static int virtvdec_vidioc_enum_framesizes(struct file *file, void *prov,
					   struct v4l2_frmsizeenum *fsize)
{
	struct virtio_vdec *dev = video_drvdata(file);
	struct virtio_vdec_format_desc *fmt;

	if (fsize->index != 0) {
		vdec_debug("invalid frame size index (expected 0, got %d)\n",
			   fsize->index);
		return -EINVAL;
	}
	fmt = virtvdec_find_format(dev, fsize->pixel_format, true);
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

static int virtvdec_vidioc_enum_fmt(struct file *file, struct v4l2_fmtdesc *f,
				    bool bitstream_format)
{
	struct virtio_vdec *dev = video_drvdata(file);
	const struct virtio_vdec_format_desc *formats;
	const struct virtio_vdec_format_desc *fmt;
	int i, j = 0;

	if (bitstream_format)
		formats = dev->bitstream_formats;
	else
		formats = dev->frame_formats;
	for (i = 0; i < VIRTIO_VDEC_NUM_FORMATS; ++i) {
		if (!formats[i].mask)
			continue;
		if (j == f->index) {
			fmt = &formats[i];
			f->pixelformat = fmt->fourcc;
			f->flags = 0;
			if (bitstream_format)
				f->flags |= V4L2_FMT_FLAG_COMPRESSED;
			return 0;
		}
		++j;
	}
	return -EINVAL;
}

static int virtvdec_vidioc_enum_fmt_vid_cap(struct file *file, void *priv,
					    struct v4l2_fmtdesc *f)
{
	return virtvdec_vidioc_enum_fmt(file, f, false);
}

static int virtvdec_vidioc_enum_fmt_vid_out(struct file *file, void *priv,
					    struct v4l2_fmtdesc *f)
{
	return virtvdec_vidioc_enum_fmt(file, f, true);
}

static int virtvdec_vidioc_fmt_vid_cap_mplane(struct file *file, void *priv,
					      struct v4l2_format *f)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(priv);

	if (ctx->state == INITIALIZING) {
		/*
		 * TODO(keiichiw):
		 * Though -EACCES should be returned here, the current user
		 * program doesn't accept it.
		 */
		return 0;
	}

	f->fmt.pix_mp = ctx->dst_fmt;

	debug_v4l2_format(f);

	return 0;
}

static int virtvdec_vidioc_s_fmt_vid_cap_mplane(struct file *file, void *priv,
						struct v4l2_format *f)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(priv);
	struct v4l2_pix_format_mplane *pix_mp = &f->fmt.pix_mp;

	debug_v4l2_format(f);

	/* TODO(keiichiw): Need to check state is DECODING? */
	/* TODO(keiichiw): Call try_fmt_vid_cap_mplane? */

	virtvdec_set_capture_format(ctx, pix_mp);

	return 0;
}

static int virtvdec_vidioc_g_fmt_vid_out_mplane(struct file *file, void *priv,
						struct v4l2_format *f)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(priv);

	f->type = ctx->vdec_src_fmt->fourcc;
	f->fmt.pix_mp = ctx->src_fmt;

	debug_v4l2_format(f);
	return 0;
}

static int virtvdec_vidioc_try_fmt_vid_out_mplane(struct file *file, void *priv,
						  struct v4l2_format *f)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(priv);
	const struct virtio_vdec_format_desc *fmt;
	struct v4l2_pix_format_mplane *pix_mp;

	pix_mp = &f->fmt.pix_mp;

	fmt = virtvdec_find_format(ctx->dev, pix_mp->pixelformat, true);
	if (!fmt) {
		vdec_err(ctx->dev, "failed to try output format\n");
		return -EINVAL;
	}

	return 0;
}

static int virtvdec_vidioc_s_fmt_vid_out_mplane(struct file *file, void *priv,
						struct v4l2_format *f)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(priv);
	struct v4l2_pix_format_mplane *pix_mp = &f->fmt.pix_mp;
	int ret;

	debug_v4l2_format(f);

	if (ctx->state != INITIALIZING) {
		vdec_err(ctx->dev,
			 "Dynamic resolution change is not supported");
		return -EINVAL;
	}

	ret = virtvdec_vidioc_try_fmt_vid_out_mplane(file, priv, f);
	if (ret)
		return ret;
	ctx->vdec_src_fmt =
		virtvdec_find_format(ctx->dev, pix_mp->pixelformat, true);
	ctx->src_fmt = *pix_mp;

	return 0;
}

static int virtvdec_vidioc_g_selection(struct file *file, void *priv,
				       struct v4l2_selection *s)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(priv);

	if (V4L2_TYPE_IS_OUTPUT(s->type))
		return -EINVAL;

	/* TODO(keiichiw): Should we check s->target? */

	s->r.width = ctx->crop.c.width;
	s->r.height = ctx->crop.c.height;
	s->r.top = ctx->crop.c.top;
	s->r.left = ctx->crop.c.left;

	return 0;
}

static int virtvdec_send_request_open_sync(struct virtvdec_ctx *ctx)
{
	DEFINE_SUBSCRIPTION_OPEN(sub, ctx->instance_id);
	int ret;

	virtvdec_host_req_subscribe(ctx->dev, &sub);
	ret = virtvdec_send_request_open(ctx);
	if (ret) {
		vdec_err(ctx->dev, "failed to send open request");
		return ret;
	}
	virtvdec_host_req_wait(ctx->dev, &sub);

	return sub.result;
}

static int virtvdec_open_session(struct virtvdec_ctx *ctx)
{
	struct virtio_vdec *dev = ctx->dev;
	int ret;

	WARN_ON(!mutex_is_locked(&dev->vdec_lock));

	/* initialize ctx->instance_id first */
	ret = virtvdec_initialize_instance_id(ctx);
	if (ret)
		return ret;

	ret = virtvdec_send_request_open_sync(ctx);
	if (!ret)
		ctx->has_host_session = true;

	return ret;
}

static int virtvdec_close_session(struct virtvdec_ctx *ctx)
{
	DEFINE_SUBSCRIPTION_CLOSE(sub, ctx->instance_id);
	int ret;

	WARN_ON(!mutex_is_locked(&ctx->dev->vdec_lock));

	/*
	 * TODO(keiichiw):
	 * - initialize fields in ctx
	 * - free all allocated memories
	 **/

	if (!ctx->has_host_session)
		return 0;

	virtvdec_host_req_subscribe(ctx->dev, &sub);
	ret = virtvdec_send_request_close(ctx);
	if (ret)
		return ret;

	virtvdec_host_req_wait(ctx->dev, &sub);
	ctx->has_host_session = false;

	return sub.result;
}

static int virtvdec_vidioc_reqbufs(struct file *file, void *priv,
				   struct v4l2_requestbuffers *rb)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(priv);
	int buffer_type;
	struct vb2_queue *vbq;
	int ret;

	WARN_ON(!mutex_is_locked(&ctx->dev->vdec_lock));

	debug_print_state(ctx->state);

	vdec_debug("!!REQBUFS(%s): count %d, min_c %d, max_c %d",
		   V4L2_TYPE_IS_OUTPUT(rb->type) ? "OUTPUT" : "CAPTURE",
		   rb->count, ctx->min_frame_buffer_count,
		   ctx->max_frame_buffer_count);

	if (V4L2_TYPE_IS_OUTPUT(rb->type)) {
		vdec_debug("REQBUFS(OUTPUT)");
		buffer_type = VIRTIO_VDEC_GUEST_REQ_BUFFER_TYPE_BITSTREAM;
		vbq = &ctx->src_vbq;
	} else {
		vdec_debug("REQBUFS(CAPTURE)");
		buffer_type = VIRTIO_VDEC_GUEST_REQ_BUFFER_TYPE_FRAME;
		vbq = &ctx->dst_vbq;

		vdec_debug("REQBUFS: count %d, min_c %d, max_c %d", rb->count,
			   ctx->min_frame_buffer_count,
			   ctx->max_frame_buffer_count);

		if (0 < rb->count && rb->count < ctx->min_frame_buffer_count)
			rb->count = ctx->min_frame_buffer_count;

		/*
		 * TODO(keiichiw): Check max_frame_buffer_count?
		 * But, Chrome doesn't have this limitation.
		 */
	}

	if (rb->count == 0) {
		ctx->wait_drained = false;

		if (ctx->state != INITIALIZING) {
			WARN_ON(!ctx->has_host_session);

			ret = virtvdec_close_session(ctx);
			if (ret) {
				vdec_err(
					ctx->dev,
					"Failed to close host-side session : %d",
					ret);
				return ret;
			}
		}

		ctx->state = INITIALIZING;

		return vb2_reqbufs(vbq, rb);
	}

	if (!ctx->has_host_session) {
		ret = virtvdec_open_session(ctx);
		if (ret)
			return ret;
	}

	if (V4L2_TYPE_IS_OUTPUT(rb->type) || ctx->state == CAPTURE_SETUP) {
		DEFINE_SUBSCRIPTION_SET_BUFFER_COUNT(sub, ctx->instance_id);
		int buf_count;

		virtvdec_host_req_subscribe(ctx->dev, &sub);

		/* In case of CAPTURE, save one buffer for
		   VIRTIO_VDEC_DRAINED_NOTIFICATION_BUFFER_INDEX */
		if (V4L2_TYPE_IS_OUTPUT(rb->type))
			buf_count = rb->count;
		else
			buf_count = rb->count - 1;

		ret = virtvdec_send_request_set_buffer_count(ctx, buffer_type,
							     buf_count);
		if (ret)
			return ret;
		virtvdec_host_req_wait(ctx->dev, &sub);
		if (sub.result)
			return sub.result;
	}

	return vb2_reqbufs(vbq, rb);
}

static int virtvdec_vidioc_querybuf(struct file *file, void *priv,
				    struct v4l2_buffer *buf)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(priv);
	int ret;

	if (V4L2_TYPE_IS_OUTPUT(buf->type)) {
		ret = vb2_querybuf(&ctx->src_vbq, buf);
	} else {
		ret = vb2_querybuf(&ctx->dst_vbq, buf);
		buf->m.planes[0].m.mem_offset += DST_QUEUE_OFF_BASE;
		buf->m.offset += DST_QUEUE_OFF_BASE;
	}
	if (ret)
		vdec_err(ctx->dev, "QUERYBUF for type %d failed\n", buf->type);
	return ret;
}

static int virtvdec_vidioc_qbuf(struct file *file, void *priv,
				struct v4l2_buffer *buf)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(priv);

	vdec_debug("QBUF: %s: index=%d, fd=%d",
		   V4L2_TYPE_IS_OUTPUT(buf->type) ? "OUTPUT" : "CAPTURE",
		   buf->index, buf->m.planes[0].m.fd);

	if (V4L2_TYPE_IS_OUTPUT(buf->type))
		return vb2_qbuf(&ctx->src_vbq,
				ctx->dev->dec_vdev.v4l2_dev->mdev, buf);
	else
		return vb2_qbuf(&ctx->dst_vbq,
				ctx->dev->dec_vdev.v4l2_dev->mdev, buf);
}

static int virtvdec_vidioc_dqbuf(struct file *file, void *priv,
				 struct v4l2_buffer *buf)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(priv);
	int ret;

	if (V4L2_TYPE_IS_OUTPUT(buf->type))
		ret = vb2_dqbuf(&ctx->src_vbq, buf, file->f_flags & O_NONBLOCK);
	else
		ret = vb2_dqbuf(&ctx->dst_vbq, buf, file->f_flags & O_NONBLOCK);

	if (ret)
		return ret;

	if (!V4L2_TYPE_IS_OUTPUT(buf->type) &&
	    !(buf->flags & V4L2_BUF_FLAG_LAST)) {
		int i;

		for (i = 0; i < ctx->dst_fmt.num_planes; ++i) {
			buf->m.planes[i].bytesused =
				ctx->dst_fmt.plane_fmt[i].sizeimage;
		}
	}

	return 0;
}

static int virtvdec_vidioc_expbuf(struct file *file, void *priv,
				  struct v4l2_exportbuffer *eb)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(priv);
	int ret;

	if (V4L2_TYPE_IS_OUTPUT(eb->type))
		ret = vb2_expbuf(&ctx->src_vbq, eb);
	else
		ret = vb2_expbuf(&ctx->dst_vbq, eb);

	if (ret)
		vdec_err(ctx->dev, "EXPBUF for type %d failed\n", eb->type);
	return ret;
}

static int virtvdec_vidioc_streamon(struct file *file, void *priv,
				    enum v4l2_buf_type type)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(priv);
	int ret;

	if (V4L2_TYPE_IS_OUTPUT(type))
		ret = vb2_streamon(&ctx->src_vbq, type);
	else {
		if (ctx->state == STOPPED) {
			ctx->state = DECODING;
		} else if (ctx->state == CAPTURE_SETUP) {
			ctx->state = DECODING;
			ret = virtvdec_send_request_ack_stream_info(ctx);
			if (ret) {
				vdec_err(ctx->dev,
					 "failed to send AckStreamInfo");
				return ret;
			}
		}
		ret = vb2_streamon(&ctx->dst_vbq, type);
	}
	if (ret)
		vdec_err(ctx->dev, "STREAMON for type %d failed\n", type);
	return ret;
}

static int virtvdec_vidioc_streamoff(struct file *file, void *priv,
				     enum v4l2_buf_type type)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(priv);
	int ret;

	vdec_debug("streamoff: type=%d", type);

	if (V4L2_TYPE_IS_OUTPUT(type))
		ret = vb2_streamoff(&ctx->src_vbq, type);
	else
		ret = vb2_streamoff(&ctx->dst_vbq, type);

	if (ret)
		vdec_err(ctx->dev, "STREAMOFF for type %d failed\n", type);
	return ret;
}

static int
virtvdec_vidioc_subscribe_event(struct v4l2_fh *fh,
				const struct v4l2_event_subscription *sub)
{
	switch (sub->type) {
	case V4L2_EVENT_EOS:
		return v4l2_event_subscribe(fh, sub, 2, NULL);
	case V4L2_EVENT_SOURCE_CHANGE:
		return v4l2_src_change_event_subscribe(fh, sub);
	default:
		return -EINVAL;
	}
}

static int virtvdec_vidioc_try_decoder_cmd(struct file *file, void *priv,
					   struct v4l2_decoder_cmd *cmd)
{
	switch (cmd->cmd) {
	case V4L2_DEC_CMD_START:
	case V4L2_DEC_CMD_STOP:
		return 0;
	default:
		return -EINVAL;
	}
}

static int virtvdec_vidioc_decoder_cmd(struct file *file, void *priv,
				       struct v4l2_decoder_cmd *cmd)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(priv);
	int ret;

	ret = virtvdec_vidioc_try_decoder_cmd(file, priv, cmd);
	if (ret)
		return ret;

	switch (cmd->cmd) {
	case V4L2_DEC_CMD_START:
		ctx->state = DECODING;
		/* TODO(keiichiw): Do something more? */

		return 0;
	case V4L2_DEC_CMD_STOP:
		ctx->state = DRAINING;

		if (!vb2_is_streaming(&ctx->src_vbq))
			vdec_debug("Output stream is off. No need to drain.");

		if (!vb2_is_streaming(&ctx->dst_vbq))
			vdec_debug("Capture stream is off. No need to drain.");

		ctx->wait_drained = true;
		ret = virtvdec_send_request_drain(ctx);
		if (ret)
			vdec_err(ctx->dev, "failed to send drain request: %d",
				 ret);
		return ret;
	default:
		return -EINVAL;
	}
}

static const struct v4l2_ioctl_ops virtvdec_ioctl_dec_ops = {
	.vidioc_querycap = virtvdec_vidioc_querycap,
	.vidioc_enum_framesizes = virtvdec_vidioc_enum_framesizes,
	.vidioc_enum_fmt_vid_cap = virtvdec_vidioc_enum_fmt_vid_cap,
	.vidioc_enum_fmt_vid_out = virtvdec_vidioc_enum_fmt_vid_out,
	.vidioc_g_fmt_vid_cap_mplane = virtvdec_vidioc_fmt_vid_cap_mplane,
	.vidioc_g_fmt_vid_out_mplane = virtvdec_vidioc_g_fmt_vid_out_mplane,
	.vidioc_try_fmt_vid_cap_mplane = virtvdec_vidioc_fmt_vid_cap_mplane,
	.vidioc_try_fmt_vid_out_mplane = virtvdec_vidioc_try_fmt_vid_out_mplane,
	.vidioc_s_fmt_vid_cap_mplane = virtvdec_vidioc_s_fmt_vid_cap_mplane,
	.vidioc_s_fmt_vid_out_mplane = virtvdec_vidioc_s_fmt_vid_out_mplane,
	.vidioc_g_selection = virtvdec_vidioc_g_selection,
	.vidioc_reqbufs = virtvdec_vidioc_reqbufs,
	.vidioc_querybuf = virtvdec_vidioc_querybuf,
	.vidioc_qbuf = virtvdec_vidioc_qbuf,
	.vidioc_dqbuf = virtvdec_vidioc_dqbuf,
	.vidioc_expbuf = virtvdec_vidioc_expbuf,
	.vidioc_streamon = virtvdec_vidioc_streamon,
	.vidioc_streamoff = virtvdec_vidioc_streamoff,
	.vidioc_subscribe_event = virtvdec_vidioc_subscribe_event,
	.vidioc_unsubscribe_event = v4l2_event_unsubscribe,

	.vidioc_decoder_cmd = virtvdec_vidioc_decoder_cmd,
	.vidioc_try_decoder_cmd = virtvdec_vidioc_try_decoder_cmd,
};

/**
 * Device operations
 */
static int virtvdec_queue_setup(struct vb2_queue *vq, unsigned int *num_buffers,
				unsigned int *num_planes, unsigned int sizes[],
				struct device *alloc_devs[])
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(vq->drv_priv);
	struct v4l2_pix_format_mplane *fmt;
	int i;

	switch (vq->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		fmt = &ctx->src_fmt;
		break;
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		fmt = &ctx->dst_fmt;
		break;
	default:
		vdec_err(ctx->dev, "Unsupported buffer type: %d", vq->type);
		return -EINVAL;
	}

	if (*num_buffers < 1)
		*num_buffers = 1;

	if (*num_buffers > VIDEO_MAX_FRAME)
		*num_buffers = VIDEO_MAX_FRAME;

	*num_planes = fmt->num_planes;

	for (i = 0; i < *num_planes; ++i) {
		sizes[i] = fmt->plane_fmt[i].sizeimage;
		vdec_debug("plane size[%d]: %d", i, sizes[i]);
	}

	return 0;
}

struct virtvdec_registered_handle {
	u32 handle;
	struct list_head list;
};

static bool virtvdec_handle_registered(const struct list_head* registered_handles, u32 handle)
{
	struct virtvdec_registered_handle *cur, *next;

	list_for_each_entry_safe(cur, next, registered_handles, list) {
		if (cur->handle == handle)
			return true;
	}

	return false;
}

static int virtvdec_buf_prepare(struct vb2_buffer *vb)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(vb->vb2_queue->drv_priv);
	struct list_head *registered_handles;
	u32 handle;
	u32 *handle_table;
	u32 virtio_buf_type;
	int ret;

	WARN_ON(!mutex_is_locked(&ctx->dev->vdec_lock));

	ret = virtvdec_get_dma_buf_handle(vb, &handle);
	if (ret) {
		vdec_err(
			ctx->dev,
			"failed to get DMA-buf handle for OUTPUT buffer %d: %d",
			vb->index, ret);
		return ret;
	}

	vdec_debug("buf_prepare: %s: index=%d, handle=%d",
		   V4L2_TYPE_IS_OUTPUT(vb->vb2_queue->type) ? "OUTPUT" :
							      "CAPTURE",
		   vb->index, handle);

	if (V4L2_TYPE_IS_OUTPUT(vb->vb2_queue->type)) {
		registered_handles = &ctx->registered_outbuf_handles;
		handle_table = ctx->outbuf_resource_handle;
		virtio_buf_type = VIRTIO_VDEC_GUEST_REQ_BUFFER_TYPE_BITSTREAM;
	} else {
		registered_handles = &ctx->registered_capbuf_handles;
		handle_table = ctx->capbuf_resource_handle;
		virtio_buf_type = VIRTIO_VDEC_GUEST_REQ_BUFFER_TYPE_FRAME;
	}

	/* Register a resource handle to the host if it's unused so far */
	if (!virtvdec_handle_registered(registered_handles, handle)) {
		struct virtvdec_registered_handle *registered_handle;

		vdec_debug("Register %s buffer: %d",
			   V4L2_TYPE_IS_OUTPUT(vb->vb2_queue->type) ? "OUTPUT" :
								      "CAPTURE",
			   vb->index);
		ret = virtvdec_send_request_register_buffer(
			ctx, virtio_buf_type, vb, handle);
		if (ret) {
			vdec_err(ctx->dev,
				 "failed to register buffer: %d/%d %d",
				 ctx->instance_id, vb->index, handle);
			return ret;
		}

		/* Remember that |handle| is registered */
		registered_handle = devm_kzalloc(&ctx->dev->virt_dev->dev, sizeof(*registered_handle),
				      GFP_KERNEL);
		registered_handle->handle = handle;
		list_add_tail(&registered_handle->list, registered_handles);
	}

	/* Update the mapping from a index to resource handle */
	if (handle != handle_table[vb->index]) {
		int i;

		/* Invalidate obsolete entries in the table */
		for (i = 0; i < VIRTIO_VDEC_MAX_BUFFER_COUNT; ++i)
			if (handle_table[i] == handle)
				handle_table[i] = 0;

		handle_table[vb->index] = handle;
	}

	return 0;
}

static void virtvdec_buf_queue_core(struct vb2_buffer *vb)
{
	struct vb2_queue *vq = vb->vb2_queue;
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(vq->drv_priv);
	struct virtio_vdec_buf *buf = virtvdec_to_virtio_vdec_buf(vb);
	int ret;

	WARN_ON(!mutex_is_locked(&ctx->dev->vdec_lock));

	vdec_debug("Hi: index=%d", vb->index);
	debug_print_state(ctx->state);

	if (V4L2_TYPE_IS_OUTPUT(vb->vb2_queue->type)) { /* OUTPUT buffer */
		list_add_tail(&buf->list, &ctx->src_queue);

		vdec_debug("Send virtio request for OUTPUT buffer: %d",
			   vb->index);
		ret = virtvdec_send_request_bitstream_buffer(ctx, vb);

		if (ret)
			vdec_err(ctx->dev,
				 "failed to send request_bitstream_buffer: %d",
				 ret);
	} else { /* CAPTURE buffer */
		if (ctx->state == DECODING || ctx->state == DRAINING)
			pr_warn("buf_queue_core: %d", ctx->state);

		list_add_tail(&buf->list, &ctx->dst_queue);

		if (vb->index ==
		    VIRTIO_VDEC_DRAINED_NOTIFICATION_BUFFER_INDEX) {
			ctx->drained_notification_buf = vb;
			return;
		}

		vdec_debug("Send virtio request for CAPTURE buffer: %d",
			   vb->index);
		ret = virtvdec_send_request_frame_buffer(ctx, vb);
		if (ret)
			vdec_err(ctx->dev,
				 "failed to send request_frame_buffer");
	}
}

static void virtvdec_buf_queue(struct vb2_buffer *vb)
{
	struct vb2_queue *vq = vb->vb2_queue;
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(vq->drv_priv);

	WARN_ON(!mutex_is_locked(&ctx->dev->vdec_lock));

	vdec_debug("Hi: vb->index=%d", vb->index);

	virtvdec_buf_queue_core(vb);
	switch (vq->type) {
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		ctx->vb2_capture_buffers[vb->index] = vb;
		return;
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		ctx->vb2_output_buffers[vb->index] = vb;
		return;
	default:
		vdec_err(ctx->dev, "Unsupported buffer type: %d", vq->type);
	}
}

static int virtvdec_start_streaming(struct vb2_queue *vq, unsigned int count)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(vq->drv_priv);

	if (ctx->state == CAPTURE_SETUP)
		ctx->state = DECODING;
	return 0;
}

static void virtvdec_stop_streaming(struct vb2_queue *vq)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(vq->drv_priv);
	bool unsupported = false;
	LIST_HEAD(queue);
	DEFINE_SUBSCRIPTION_FLUSHED(sub, ctx->instance_id);
	int i, ret;
	u32 *handle_table;
	struct list_head *registered_handles;

	vdec_debug("STOP_STREAMING for %s at state %d",
		   V4L2_TYPE_IS_OUTPUT(vq->type) ? "OUTPUT" : "CAPTURE",
		   ctx->state);

	/* Check decoder state. */
	debug_print_state(ctx->state);
	if (V4L2_TYPE_IS_OUTPUT(vq->type) && ctx->state != STOPPED) {
		vdec_err(ctx->dev,
			 "stop_streaming for %s at state %d isn't supported",
			 V4L2_TYPE_IS_OUTPUT(vq->type) ? "OUTPUT" : "CAPTURE",
			 ctx->state);
		return;
	}

	switch (vq->type) {
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		list_splice_init(&ctx->dst_queue, &queue);
		unsupported = (&ctx->src_queue != ctx->src_queue.next);

		registered_handles = &ctx->registered_capbuf_handles;
		handle_table = ctx->capbuf_resource_handle;
		break;

	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		list_splice_init(&ctx->src_queue, &queue);
		unsupported = (&ctx->dst_queue != ctx->dst_queue.next);

		registered_handles = &ctx->registered_outbuf_handles;
		handle_table = ctx->outbuf_resource_handle;
		break;
	default:
		break;
	}

	/*
	 * TODO(keiichiw):
	 * While users can call stop_streaming for each buffer, virtio-vdec's
	 * DRAIN affects both buffers in the host side.
	 * So, ideally, we need to enqueue buffers that is accidentally drained
	 * to the opposite side. (maybe in host-side?)
	 * cf.
	 * http://crrev.com/c/1585741/18/drivers/media/pci/virtio-vdec/virtio_vdec.c#1850
	 */
	if (unsupported)
		vdec_err(
			ctx->dev,
			"Unsupported the case where the opposite buffer isn't empty: %d",
			vq->type);

	/* Empty registered buffers */
	for (i = 0; i < VIRTIO_VDEC_MAX_BUFFER_COUNT; ++i)
		handle_table[i] = 0;

	while (!list_empty(registered_handles)) {
		struct virtvdec_registered_handle *rh =
			list_first_entry(registered_handles,
					 struct virtvdec_registered_handle,
					 list);

		list_del(&rh->list);
		devm_kfree(&ctx->dev->virt_dev->dev, rh);
	}

	/* Send FLUSH request and wait for the response. */
	/* TODO(keiichiw): If no buffer is pending, this FLUSH request can be skipped. */
	virtvdec_host_req_subscribe(ctx->dev, &sub);
	ret = virtvdec_send_request_flush(ctx);
	// TODO(keiichiw): Should the driver enter the error state?
	if (ret)
		vdec_err(ctx->dev, "Failed to send FLUSH request: %d", ret);

	// TODO(keiichiw): If sub.result!=0, should the driver enter the error state?
	virtvdec_host_req_wait(ctx->dev, &sub);

	while (!list_empty(&queue)) {
		struct virtio_vdec_buf *b =
			list_first_entry(&queue, struct virtio_vdec_buf,
					 list);

		for (i = 0; i < b->vb.vb2_buf.num_planes; i++)
			vb2_set_plane_payload(&b->vb.vb2_buf, i, 0);
		vdec_debug("buffer_done");
		vb2_buffer_done(&b->vb.vb2_buf, VB2_BUF_STATE_ERROR);
		list_del(&b->list);
		devm_kfree(&ctx->dev->virt_dev->dev, b);
	}

	if (V4L2_TYPE_IS_OUTPUT(vq->type)) {
		if (ctx->state == STOPPED)
			ctx->state = SEEK;
	} else {
		ctx->state = STOPPED;
	}
}

static const struct vb2_ops virtvdec_qops = {
	.queue_setup = virtvdec_queue_setup,
	.buf_prepare = virtvdec_buf_prepare,
	.buf_queue = virtvdec_buf_queue,
	.start_streaming = virtvdec_start_streaming,
	.stop_streaming = virtvdec_stop_streaming,
	.wait_prepare = vb2_ops_wait_prepare,
	.wait_finish = vb2_ops_wait_finish,
};

static int virtvdec_init_vb2_queue(struct vb2_queue *q,
				   struct virtvdec_ctx *ctx,
				   enum v4l2_buf_type type)
{
	q->type = type;
	q->io_modes = VB2_DMABUF;
	q->lock = &ctx->dev->vdec_lock;
	q->ops = &virtvdec_qops;
	q->mem_ops = &vb2_dma_sg_memops;
	q->drv_priv = &ctx->fh;
	q->buf_struct_size = sizeof(struct virtio_vdec_buf);
	q->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_COPY;
	q->dev = &ctx->dev->virt_dev->dev;
	return vb2_queue_init(q);
}

static void
virtvdec_init_v4l2_fmt(const struct virtio_vdec_format_desc *const vdec_fmt,
		       struct v4l2_pix_format_mplane *const v4l2_fmt)
{
	memset(v4l2_fmt, 0, sizeof(*v4l2_fmt));

	v4l2_fmt->pixelformat = vdec_fmt->fourcc;
	/* TODO(keiichiw): Is it okay to use max? */
	v4l2_fmt->width = vdec_fmt->width.max;
	v4l2_fmt->height = vdec_fmt->height.max;
}

static int virtvdec_init_ctx(struct virtio_vdec *const dev,
			     struct virtvdec_ctx *const ctx)
{
	int ret;

	ctx->state = INITIALIZING;
	/* Initialize src/dst formats */
	ctx->vdec_src_fmt = virtvdec_get_default_format(dev, true);
	virtvdec_init_v4l2_fmt(ctx->vdec_src_fmt, &ctx->src_fmt);
	ctx->vdec_dst_fmt = virtvdec_get_default_format(dev, false);
	virtvdec_init_v4l2_fmt(ctx->vdec_dst_fmt, &ctx->dst_fmt);
	ctx->has_host_session = false;
	ret = virtvdec_init_vb2_queue(&ctx->src_vbq, ctx,
				      V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE);
	if (ret) {
		vdec_err(dev, "failed to initialize OUTPUT buffer");
		return ret;
	}
	ret = virtvdec_init_vb2_queue(&ctx->dst_vbq, ctx,
				      V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE);
	if (ret) {
		vdec_err(dev, "failed to initialize CAPTURE buffer");
		return ret;
	}

	INIT_LIST_HEAD(&ctx->src_queue);
	INIT_LIST_HEAD(&ctx->dst_queue);
	INIT_LIST_HEAD(&ctx->registered_outbuf_handles);
	INIT_LIST_HEAD(&ctx->registered_capbuf_handles);

	return 0;
}

struct virtvdec_ctrl {
	u32 id;
	s32 min;
	s32 max;
	s32 step;
	s32 def;
};

static struct virtvdec_ctrl virtvdec_dec_ctrls[] = {
	{
		.id = V4L2_CID_MIN_BUFFERS_FOR_CAPTURE,
		.min = 1,
		.max = 32,
		.step = 1,
		.def = 8,
	},
};

static int virtvdec_g_volatile_ctrl(struct v4l2_ctrl *ctrl)
{
	return 0;
}

static const struct v4l2_ctrl_ops virtvdec_ctrl_ops = {
	.g_volatile_ctrl = virtvdec_g_volatile_ctrl,
};

static int virtvdec_init_ctrl_handler(struct virtvdec_ctx *ctx)
{
	struct v4l2_ctrl_handler *hdl = &ctx->ctrl_handler;
	int num_ctrls;
	int i;
	int ret;

	num_ctrls = ARRAY_SIZE(virtvdec_dec_ctrls);
	ret = v4l2_ctrl_handler_init(hdl, num_ctrls);
	if (ret)
		return ret;

	for (i = 0; i < num_ctrls; ++i) {
		struct virtvdec_ctrl *ctrl = &virtvdec_dec_ctrls[i];

		v4l2_ctrl_new_std(hdl, &virtvdec_ctrl_ops, ctrl->id, ctrl->min,
				  ctrl->max, ctrl->step, ctrl->def);
	}

	ret = hdl->error;
	if (ret) {
		v4l2_ctrl_handler_free(hdl);
		return ret;
	}

	ctx->fh.ctrl_handler = hdl;
	return v4l2_ctrl_handler_setup(hdl);
}

static int virtvdec_open(struct file *file)
{
	struct virtio_vdec *dev = video_drvdata(file);
	struct virtvdec_ctx *ctx = NULL;
	int ret;

	/* Initialize ctx */
	ctx = kzalloc(sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;
	v4l2_fh_init(&ctx->fh, video_devdata(file));
	file->private_data = &ctx->fh;
	v4l2_fh_add(&ctx->fh);

	ctx->dev = dev;

	/*  Control_handler */
	ret = virtvdec_init_ctrl_handler(ctx);
	if (ret) {
		vdec_err(dev, "failed to initialize control handler");
		goto error;
	}

	ret = virtvdec_init_ctx(dev, ctx);
	if (ret) {
		vdec_err(dev, "failed to initialize ctx");
		goto error;
	}
	return 0;

error:
	kfree(ctx);
	return ret;
}

static int virtvdec_release(struct file *file)
{
	struct virtio_vdec *dev = video_drvdata(file);
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(file->private_data);
	int ret;

	mutex_lock(&dev->vdec_lock);

	ret = virtvdec_close_session(ctx);

	v4l2_ctrl_handler_free(&ctx->ctrl_handler);
	virtvdec_del_context(dev, ctx->instance_id);
	kfree(ctx);

	mutex_unlock(&dev->vdec_lock);
	return ret;
}

static __poll_t virtvdec_poll(struct file *file, poll_table *wait)
{
	struct virtvdec_ctx *ctx = virtvdec_fh_to_ctx(file->private_data);
	struct vb2_queue *src_q, *dst_q;
	struct vb2_buffer *src_vb = NULL, *dst_vb = NULL;
	unsigned int rc = 0;
	unsigned long flags;

	src_q = &ctx->src_vbq;
	dst_q = &ctx->dst_vbq;

	/*
	 * There has to be at least one buffer queued on each queued_list, which
	 * means either in driver already or waiting for driver to claim it
	 * and start processing.
	 */
	if ((!vb2_is_streaming(src_q) || list_empty(&src_q->queued_list)) &&
	    (!vb2_is_streaming(dst_q) || list_empty(&dst_q->queued_list))) {
		vdec_debug(
			"src q streaming %d, dst q streaming %d, src list empty(%d), dst list empty(%d)\n",
			src_q->streaming, dst_q->streaming,
			list_empty(&src_q->queued_list),
			list_empty(&dst_q->queued_list));
		return POLLERR;
	}

	poll_wait(file, &ctx->fh.wait, wait);
	poll_wait(file, &src_q->done_wq, wait);
	poll_wait(file, &dst_q->done_wq, wait);

	if (v4l2_event_pending(&ctx->fh))
		rc |= POLLPRI;

	spin_lock_irqsave(&src_q->done_lock, flags);

	if (!list_empty(&src_q->done_list))
		src_vb = list_first_entry(&src_q->done_list, struct vb2_buffer,
					  done_entry);

	if (src_vb && (src_vb->state == VB2_BUF_STATE_DONE ||
		       src_vb->state == VB2_BUF_STATE_ERROR))
		rc |= POLLOUT | POLLWRNORM;

	spin_unlock_irqrestore(&src_q->done_lock, flags);

	spin_lock_irqsave(&dst_q->done_lock, flags);

	if (!list_empty(&dst_q->done_list))
		dst_vb = list_first_entry(&dst_q->done_list, struct vb2_buffer,
					  done_entry);

	if (dst_vb && (dst_vb->state == VB2_BUF_STATE_DONE ||
		       dst_vb->state == VB2_BUF_STATE_ERROR))
		rc |= POLLIN | POLLRDNORM;

	spin_unlock_irqrestore(&dst_q->done_lock, flags);

	return rc;
}

static const struct v4l2_file_operations virtvdec_fops = {
	.owner = THIS_MODULE,
	.open = virtvdec_open,
	.release = virtvdec_release,
	.unlocked_ioctl = video_ioctl2,
	.poll = virtvdec_poll,
};

static int virtvdec_fill_supported_format(struct virtio_vdec *dev)
{
	DEFINE_SUBSCRIPTION_QUERY(sub);
	int ret;

	WARN_ON(!mutex_is_locked(&dev->vdec_lock));

	virtvdec_host_req_subscribe(dev, &sub);
	ret = virtvdec_send_request_query(dev);
	if (ret)
		return ret;
	virtvdec_host_req_wait(dev, &sub);
	return sub.result;
}

static int virtvdec_init_virtqueues(struct virtio_device *vdev,
				    struct virtio_vdec *dev)
{
	vq_callback_t *callbacks[] = { virtvdec_vq_in_cb, virtvdec_vq_out_cb };
	static const char *const names[] = { "in", "out" };
	struct virtqueue *vqs[2];
	int ret;

	/* Initialize virtqueues */
	ret = virtio_find_vqs(vdev, 2, vqs, callbacks, names, NULL);
	if (ret) {
		dev_err(&vdev->dev, "failed to find virtio vdec queues: %d",
			ret);
		return ret;
	}
	dev->vq_in = vqs[0];
	dev->vq_out = vqs[1];

	mutex_init(&dev->vq_in_lock);
	mutex_init(&dev->vq_out_lock);

	INIT_WORK(&dev->vq_in_work, virtvdec_vq_in_work_handler);
	INIT_WORK(&dev->vq_out_work, virtvdec_vq_out_work_handler);

	init_waitqueue_head(&dev->out_waitq);

	return 0;
}

static int virtvdec_probe(struct virtio_device *virt_dev)
{
	int ret;
	struct virtio_vdec *dev;
	struct video_device *vid_dev;

	dev = devm_kzalloc(&virt_dev->dev, sizeof(*dev), GFP_KERNEL);
	if (!dev)
		return -ENOMEM;
	virt_dev->priv = dev;
	dev->virt_dev = virt_dev;
	/* Initialize counters */
	dev->instance_count = 1;

	mutex_init(&dev->vdec_lock);
	vid_dev = &dev->dec_vdev;
	strlcpy(vid_dev->name, "virtio-vdec", sizeof(vid_dev->name));
	vid_dev->v4l2_dev = &dev->v4l2_dev;
	vid_dev->fops = &virtvdec_fops;
	vid_dev->device_caps = V4L2_CAP_VIDEO_M2M_MPLANE | V4L2_CAP_STREAMING;
	vid_dev->vfl_dir = VFL_DIR_M2M;
	vid_dev->ioctl_ops = &virtvdec_ioctl_dec_ops;
	vid_dev->lock = &dev->vdec_lock;
	vid_dev->release = video_device_release_empty;
	video_set_drvdata(vid_dev, dev);

	/*  Initialize Virtio device */
	ret = virtvdec_init_virtqueues(virt_dev, dev);
	if (ret)
		return ret;

	INIT_LIST_HEAD(&dev->vdec_host_req_subscriptions);
	INIT_LIST_HEAD(&dev->vdec_context_list);

	ret = virtvdec_init_inqueue(dev);
	if (ret) {
		dev_err(&virt_dev->dev, "failed to fill in virtqueue: %d", ret);
		return ret;
	}
	virtio_device_ready(virt_dev);
	virtqueue_kick(dev->vq_in);

	mutex_lock(&dev->vdec_lock);
	ret = virtvdec_fill_supported_format(dev);
	mutex_unlock(&dev->vdec_lock);
	if (ret)
		return ret;

	dma_coerce_mask_and_coherent(&virt_dev->dev, DMA_BIT_MASK(64));

	/* Register */
	ret = v4l2_device_register(&virt_dev->dev, &dev->v4l2_dev);
	if (ret) {
		dev_err(&virt_dev->dev, "failed registering V4L2 device\n");
		return ret;
	}

	ret = video_register_device(vid_dev, VFL_TYPE_GRABBER, 0);
	if (ret) {
		dev_err(&virt_dev->dev, "failed registering video device: %d\n",
			ret);
		goto unregister_v4l2_device;
	}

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
	{ VIRTIO_ID_VDEC, VIRTIO_DEV_ANY_ID },
	{ 0 },
};

static struct virtio_driver virtvdec_driver = {
	.driver.name = KBUILD_MODNAME,
	.driver.owner = THIS_MODULE,
	.id_table = id_table,
	.probe = virtvdec_probe,
	.remove = virtvdec_remove,
};

module_virtio_driver(virtvdec_driver);
MODULE_DEVICE_TABLE(virtio, id_table);
MODULE_DESCRIPTION("Virtio video decoder driver");
MODULE_AUTHOR("Keiichi Watanabe <keiichiw@chromium.org>");
MODULE_LICENSE("GPL v2");
