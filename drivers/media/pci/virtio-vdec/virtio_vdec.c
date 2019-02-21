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
#include <linux/vm_sockets.h>
#include <linux/videodev2.h>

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

static void print_vdec_resp(struct virtio_vdec_resp *resp)
{
	int i;
	char fourcc[5];

	vdec_debug("response: {");
	vdec_debug("  type  : %u", resp->type);
	vdec_debug("  result: %u", resp->result);
	if (resp->type == VIRTIO_VDEC_REQ_QUERY) {
		struct virtio_vdec_resp_query *resp_query = &resp->query;

		vdec_debug("  resp_query {");
		vdec_debug("    coded_formats:");
		for (i = 0; i < VIRTIO_VDEC_NUM_FORMATS; ++i) {
			if (!resp_query->coded_formats[i].mask)
				continue;
			fourcc2str(resp_query->coded_formats[i].fourcc, fourcc);
			vdec_debug("      (%d): %s", i, fourcc);
		}
		vdec_debug("    raw_formats:");
		for (i = 0; i < VIRTIO_VDEC_NUM_FORMATS; ++i) {
			if (!resp_query->raw_formats[i].mask)
				continue;
			fourcc2str(resp_query->raw_formats[i].fourcc, fourcc);
			vdec_debug("      (%d): %s", i, fourcc);
		}
		vdec_debug("  }");
	} else {
		vdec_debug("  unsupported response type");
	}
	vdec_debug("}");
}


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

	wait_queue_head_t in_waitq;

	struct mutex vdec_lock;

	/*
	 * resp_completion is used to store completion for the response
	 * from the host when the communication should be blocking.
	 */
	struct completion *resp_completion;
};

static inline struct virtio_vdec *to_vd_device(struct virtio_device *virt_dev)
{
	return container_of(virt_dev, struct virtio_vdec, virt_dev);
}

/**
 * struct virtio_vdec_ctx - Context (instance) private data.
 *
 * @fh:		V4L2 file handler.
 * @dev:		Driver data to which the context belongs.
 * @hdl:		Control handler.
 *
 * @src_fmt:		V4L2 pixel format of active source format.
 * @dst_fmt:		V4L2 pixel format of active destination format.
 */
struct virtio_vdec_ctx {
	struct v4l2_fh fh;
	struct virtio_vdec *dev;
	struct v4l2_ctrl_handler hdl;

	/* Format info */
	struct v4l2_pix_format_mplane src_fmt;
	struct virtio_vdec_format_desc *vdec_src_fmt;
	struct v4l2_pix_format_mplane dst_fmt;
	struct virtio_vdec_format_desc *vdec_dst_fmt;
};

static inline struct virtio_vdec_ctx *file2ctx(struct file *file)
{
	return container_of(file->private_data, struct virtio_vdec_ctx, fh);
}

/**
 * Virtqueue operations
 */
static void process_response_query(struct virtio_vdec *vdec,
				   struct virtio_vdec_resp *resp)
{
	if (resp->result != VIRTIO_VDEC_RESP_RESULT_SUCCESS) {
		vdec_err(vdec, "Failed to get response for query: %d",
			 resp->result);
		return;
	}

	memcpy(vdec->coded_formats, &resp->query.coded_formats,
	       sizeof(vdec->coded_formats));
	memcpy(vdec->raw_formats, &resp->query.raw_formats,
	       sizeof(vdec->raw_formats));
}

static void process_response(struct virtio_vdec *vdec,
			     struct virtio_vdec_resp *resp)
{
	vdec_debug("process_response");
	print_vdec_resp(resp);
	switch (resp->type) {
	case VIRTIO_VDEC_REQ_QUERY:
		process_response_query(vdec, resp);
		break;
	default:
		vdec_err(vdec, "Got an unknown response from the host: %d",
			 resp->type);
	}
	kfree(resp);
}

static void vq_in_cb(struct virtqueue *vq)
{
	struct virtio_vdec *vd = vq->vdev->priv;

	vdec_debug("Hi");
	schedule_work(&vd->in_vq_work);
}

static void vq_in_work_handler(struct work_struct *work)
{
	struct virtio_vdec *vdec =
		container_of(work, struct virtio_vdec, in_vq_work);
	struct virtqueue *vq = vdec->vqs[VIRTIO_VDEC_VQ_IN];
	struct mutex *vq_lock = &vdec->vq_locks[VIRTIO_VDEC_VQ_IN];
	unsigned int len;
	bool wake_waitq = false;
	struct virtio_vdec_resp *resp;

	vdec_debug("Hi");

	mutex_lock(vq_lock);
	while ((resp = virtqueue_get_buf(vq, &len)) != NULL) {
		wake_waitq = true;
		process_response(vdec, resp);
	}
	mutex_unlock(vq_lock);

	if (wake_waitq)
		wake_up_interruptible_all(&vdec->in_waitq);

	complete(vdec->resp_completion);
}

static void vq_out_cb(struct virtqueue *vq)
{
	vdec_debug("Hi");
	/* Do nothing */
}

static int vq_return_inbuf_locked(struct virtqueue *vq, void *buffer)
{
	int ret;
	struct scatterlist sg[1];

	sg_init_one(sg, buffer, PAGE_SIZE);

	ret = virtqueue_add_inbuf(vq, sg, 1, buffer, GFP_KERNEL);
	if (ret) {
		vdec_debug("virtio_vdec: failed to give inbuf to host: %d\n",
			   ret);
		return ret;
	}

	return 0;
}

static int vq_fill_locked(struct virtqueue *vq)
{
	void *buffer;
	int ret = 0;

	while (vq->num_free > 0) {
		buffer = kmalloc(PAGE_SIZE, GFP_KERNEL);
		if (!buffer) {
			ret = -ENOMEM;
			goto clear_queue;
		}

		ret = vq_return_inbuf_locked(vq, buffer);
		if (ret)
			goto clear_queue;
	}

	return 0;

clear_queue:
	while ((buffer = virtqueue_detach_unused_buf(vq)))
		kfree(buffer);
	return ret;
}

/**
 * expose_vq_buf - expose an input/output buffer to other end.
 * This is a wrapper for virtqueue_add_inbuf and virtqueue_add_outbuf.
 */
static int expose_vq_buf(struct virtio_vdec *vd, struct scatterlist *sg,
			 struct completion *finish_completion, bool in_buffer)
{
	struct virtqueue *vq;
	struct mutex *vq_lock = &vd->vq_locks[VIRTIO_VDEC_VQ_OUT];
	int ret = 0;

	mutex_lock(vq_lock);

	if (in_buffer) {
		vq = vd->vqs[VIRTIO_VDEC_VQ_IN];
		ret = virtqueue_add_inbuf(vq, sg, 1, finish_completion,
					  GFP_KERNEL);
	} else {
		vq = vd->vqs[VIRTIO_VDEC_VQ_OUT];
		ret = virtqueue_add_outbuf(vq, sg, 1, finish_completion,
					   GFP_KERNEL);
	}

	/* TODO(keiichiw): Don't return -EAGAIN. Defer the queuing instead? */
	if (ret == -ENOSPC) {
		mutex_unlock(vq_lock);
		return -EAGAIN;
	}

	if (!ret)
		virtqueue_kick(vq);

	mutex_unlock(vq_lock);

	return ret;
}

/**
 * Send
 */
static int vdec_send_request(struct virtio_vdec *vd_dev, u32 req_type,
			     bool nonblocking)
{
	struct completion req_completion, resp_completion;
	struct virtio_vdec_req *vdec_req;
	struct virtio_vdec_resp *vdec_resp;
	struct scatterlist out_sg;
	struct scatterlist in_sg;
	int ret = 0;

	if (!nonblocking && vd_dev->resp_completion != NULL) {
		vdec_err(vd_dev,
			 "previous blocking operation haven't finished yet.");
		return -EAGAIN;
	}

	vdec_req = kzalloc(sizeof(*vdec_req), GFP_KERNEL);
	if (!vdec_req)
		return -ENOMEM;

	/* vdec_resp will be freed in process_response. */
	vdec_resp = kzalloc(sizeof(*vdec_resp), GFP_KERNEL);
	if (!vdec_resp) {
		ret = -ENOMEM;
		goto out;
	}

	vdec_req->type = req_type;

	init_completion(&req_completion);
	init_completion(&resp_completion);
	sg_init_one(&out_sg, vdec_req, sizeof(*vdec_req));
	sg_init_one(&in_sg, vdec_resp, sizeof(*vdec_resp));

	if (!nonblocking)
		vd_dev->resp_completion = &resp_completion;

	/*
	 * TODO(keiichiw): This implementation assumes that we would get just
	 * one response per a request. Can we assume it even for DECODE?
	 */
	ret = expose_vq_buf(vd_dev, &out_sg, &req_completion,
			    false /* out buffer */);
	ret = expose_vq_buf(vd_dev, &in_sg, &resp_completion,
			    true /* in buffer */);

	if (!nonblocking) {
		wait_for_completion(&resp_completion);
		vd_dev->resp_completion = NULL;
	}

out:
	kfree(vdec_req);
	return 0;
}

/**
 * Video decoding controls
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


static int fill_supported_format(struct virtio_vdec *vd);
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
	unsigned int dim_width, dim_height;
	int i;
	int num_planes, depth, align;

	dim_width = DIV_ROUND_UP(pix_fmt_mp->width, src_fmt->width.step);
	dim_height = DIV_ROUND_UP(pix_fmt_mp->height, src_fmt->height.step);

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


static int vidioc_reqbufs(struct file *file, void *priv,
			  struct v4l2_requestbuffers *reqbufs)
{
	/*  TODO(keiichiw): implement */
	return 0;
}

static int vidioc_querybuf(struct file *file, void *priv,
			   struct v4l2_buffer *buf)
{
	/*  TODO(keiichiw): implement */
	return 0;
}

static int vidioc_qbuf(struct file *file, void *priv, struct v4l2_buffer *buf)
{
	/*  TODO(keiichiw): implement */
	return 0;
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
	/*  TODO(keiichiw): implement */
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
	struct virtio_vdec *vd_dev = video_drvdata(file);
	struct virtio_vdec_ctx *ctx = NULL;
	struct v4l2_ctrl_handler *hdl;

	/* Initialize ctx */
	ctx = kzalloc(sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;

	v4l2_fh_init(&ctx->fh, video_devdata(file));
	file->private_data = &ctx->fh;

	/*  hdl */
	ctx->dev = vd_dev;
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

	/* Initialize src/dst formats */
	ctx->vdec_src_fmt = get_default_format(vd_dev, true);
	ctx->vdec_dst_fmt = get_default_format(vd_dev, false);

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

static int fill_supported_format(struct virtio_vdec *vd)
{
	struct virtio_vdec_resp *vdec_resp;

	vdec_resp = kzalloc(sizeof(*vdec_resp), GFP_KERNEL);
	if (!vdec_resp)
		return -ENOMEM;

	vdec_send_request(vd, VIRTIO_VDEC_REQ_QUERY, false /* blocking */);

	kfree(vdec_resp);

	return 0;
}

static int virtvdec_probe(struct virtio_device *virt_dev)
{
	int i;
	int ret;
	struct virtio_vdec *vd;
	struct video_device *vid_dev;
	vq_callback_t *vq_callbacks[] = {vq_in_cb, vq_out_cb};
	static const char *const vq_names[] = {"in", "out"};

	vd = devm_kzalloc(&virt_dev->dev, sizeof(*vd), GFP_KERNEL);
	if (!vd)
		return -ENOMEM;

	virt_dev->priv = vd;
	vd->virt_dev = virt_dev;

	/*  Initialize video device (mimic go2001 driver in v3.14) */
	mutex_init(&vd->vdec_lock);

	vid_dev = &vd->dec_vdev;
	strlcpy(vid_dev->name, "virtio-vdec", sizeof(vid_dev->name));
	vid_dev->v4l2_dev = &vd->v4l2_dev;
	vid_dev->fops = &virtio_vdec_fops;
	vid_dev->device_caps = V4L2_CAP_VIDEO_M2M_MPLANE | V4L2_CAP_STREAMING;
	vid_dev->vfl_dir = VFL_DIR_M2M;
	vid_dev->ioctl_ops = &virtio_vdec_ioctl_dec_ops;
	vid_dev->lock = &vd->vdec_lock;
	vid_dev->release = video_device_release_empty;
	video_set_drvdata(vid_dev, vd);

	/*  Initialize Virtio device */
	for (i = 0; i < VIRTIO_VDEC_QUEUE_COUNT; i++)
		mutex_init(&vd->vq_locks[i]);

	ret = virtio_find_vqs(virt_dev, 2, vd->vqs, vq_callbacks, vq_names,
			      NULL);
	if (ret) {
		dev_err(&virt_dev->dev,
			"failed to find virtio vdec queues: %d\n", ret);
		return ret;
	}

	INIT_WORK(&vd->in_vq_work, vq_in_work_handler);
	init_waitqueue_head(&vd->in_waitq);

	vd->resp_completion = NULL;

	/* lock is unneeded as we have unique ownership */
	ret = vq_fill_locked(vd->vqs[VIRTIO_VDEC_VQ_IN]);
	if (ret) {
		dev_err(&virt_dev->dev, "failed to fill in virtqueue: %d", ret);
		return ret;
	}

	virtio_device_ready(virt_dev);
	virtqueue_kick(vd->vqs[VIRTIO_VDEC_VQ_IN]);

	/* Query capability via virtio */
	ret = fill_supported_format(vd);
	if (ret)
		return ret;

	/* Register */
	ret = v4l2_device_register(&virt_dev->dev, &vd->v4l2_dev);
	if (ret) {
		dev_err(&virt_dev->dev, "failed registering V4L2 device\n");
		return ret;
	}

	ret = video_register_device(vid_dev, VFL_TYPE_GRABBER, 0);
	if (ret)
		goto unregister_v4l2_device;

	v4l2_info(&vd->v4l2_dev, "Device registered as /dev/video%d\n",
		  vid_dev->num);

	return 0;

unregister_v4l2_device:
	v4l2_device_unregister(&vd->v4l2_dev);
	mutex_destroy(&vd->vdec_lock);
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
