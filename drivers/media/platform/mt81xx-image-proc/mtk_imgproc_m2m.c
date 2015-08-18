/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: Houlong Wei <houlong.wei@mediatek.com>
 *         Ming Hsiu Tsai <minghsiu.tsai@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or
 * modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */


#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/bug.h>
#include <linux/interrupt.h>
#include <linux/workqueue.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/list.h>
#include <linux/io.h>
#include <linux/slab.h>
#include <linux/clk.h>

#include <media/v4l2-ioctl.h>

#include "mtk_vpu_core.h"
#include "mtk_imgproc_core.h"

static void imgproc_ctx_state_lock_set(u32 state, struct imgproc_ctx *ctx)
{
	unsigned long flags;

	spin_lock_irqsave(&ctx->imgproc_dev->slock, flags);
	ctx->state |= state;
	spin_unlock_irqrestore(&ctx->imgproc_dev->slock, flags);
}

static void imgproc_ctx_state_lock_clear(u32 state, struct imgproc_ctx *ctx)
{
	unsigned long flags;

	spin_lock_irqsave(&ctx->imgproc_dev->slock, flags);
	ctx->state &= ~state;
	spin_unlock_irqrestore(&ctx->imgproc_dev->slock, flags);
}

static void imgproc_ctx_lock(struct vb2_queue *vq)
{
	struct imgproc_ctx *ctx = vb2_get_drv_priv(vq);

	mutex_lock(&ctx->imgproc_dev->lock);
}

static void imgproc_ctx_unlock(struct vb2_queue *vq)
{
	struct imgproc_ctx *ctx = vb2_get_drv_priv(vq);

	mutex_unlock(&ctx->imgproc_dev->lock);
}

static bool imgproc_ctx_state_is_set(u32 mask, struct imgproc_ctx *ctx)
{
	unsigned long flags;
	bool ret;

	spin_lock_irqsave(&ctx->imgproc_dev->slock, flags);
	ret = (ctx->state & mask) == mask;
	spin_unlock_irqrestore(&ctx->imgproc_dev->slock, flags);
	return ret;
}

static int imgproc_ctx_stop_req(struct imgproc_ctx *ctx)
{
	struct imgproc_ctx *curr_ctx;
	struct imgproc_dev *imgproc = ctx->imgproc_dev;
	int ret;

	curr_ctx = v4l2_m2m_get_curr_priv(imgproc->m2m.m2m_dev);
	if (!imgproc_m2m_pending(imgproc) || (curr_ctx != ctx))
		return 0;

	imgproc_ctx_state_lock_set(IMGPROC_CTX_STOP_REQ, ctx);
	ret = wait_event_timeout(imgproc->irq_queue,
			!imgproc_ctx_state_is_set(IMGPROC_CTX_STOP_REQ, ctx),
			IMGPROC_SHUTDOWN_TIMEOUT);

	return ret == 0 ? -ETIMEDOUT : ret;
}

struct imgproc_frame *imgproc_ctx_get_frame(struct imgproc_ctx *ctx,
					    enum v4l2_buf_type type)
{
	struct imgproc_frame *frame;

	if (V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE == type) {
		frame = &ctx->s_frame;
	} else if (V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE == type) {
		frame = &ctx->d_frame;
	} else {
		dev_err(&ctx->imgproc_dev->pdev->dev,
			"Wrong buffer/video queue type %d",
			type);
		return ERR_PTR(-EINVAL);
	}

	return frame;
}

static void __imgproc_m2m_job_abort(struct imgproc_ctx *ctx)
{
	int ret;

	ret = imgproc_ctx_stop_req(ctx);
	if ((ret == -ETIMEDOUT) || (ctx->state & IMGPROC_CTX_ABORT)) {
		imgproc_ctx_state_lock_clear(IMGPROC_CTX_STOP_REQ |
					     IMGPROC_CTX_ABORT, ctx);
		imgproc_m2m_job_finish(ctx, VB2_BUF_STATE_ERROR);
	}
}

static int imgproc_m2m_start_streaming(struct vb2_queue *q, unsigned int count)
{
	struct imgproc_ctx *ctx = q->drv_priv;
	int ret;

	ret = pm_runtime_get_sync(&ctx->imgproc_dev->pdev->dev);
	return ret > 0 ? 0 : ret;
}

static void imgproc_m2m_stop_streaming(struct vb2_queue *q)
{
	struct imgproc_ctx *ctx = q->drv_priv;

	__imgproc_m2m_job_abort(ctx);
	flush_workqueue(ctx->imgproc_dev->workqueue);

	pm_runtime_put(&ctx->imgproc_dev->pdev->dev);
}

void imgproc_m2m_job_finish(struct imgproc_ctx *ctx, int vb_state)
{
	struct vb2_buffer *src_vb, *dst_vb;

	if (!ctx || !ctx->m2m_ctx)
		return;

	src_vb = v4l2_m2m_src_buf_remove(ctx->m2m_ctx);
	dst_vb = v4l2_m2m_dst_buf_remove(ctx->m2m_ctx);

	if (src_vb && dst_vb) {
		dst_vb->v4l2_buf.timestamp = src_vb->v4l2_buf.timestamp;
		dst_vb->v4l2_buf.timecode = src_vb->v4l2_buf.timecode;
		dst_vb->v4l2_buf.flags &= ~V4L2_BUF_FLAG_TSTAMP_SRC_MASK;
		dst_vb->v4l2_buf.flags |= src_vb->v4l2_buf.flags &
					  V4L2_BUF_FLAG_TSTAMP_SRC_MASK;

		v4l2_m2m_buf_done(src_vb, vb_state);
		v4l2_m2m_buf_done(dst_vb, vb_state);

		v4l2_m2m_job_finish(ctx->imgproc_dev->m2m.m2m_dev,
				    ctx->m2m_ctx);
	}
}

static void imgproc_m2m_job_abort(void *priv)
{
	__imgproc_m2m_job_abort((struct imgproc_ctx *)priv);
}

static int imgproc_m2m_get_bufs(struct imgproc_ctx *ctx)
{
	struct imgproc_frame *s_frame, *d_frame;
	struct vb2_buffer *src_vb, *dst_vb;
	int ret;

	s_frame = &ctx->s_frame;
	d_frame = &ctx->d_frame;

	src_vb = v4l2_m2m_next_src_buf(ctx->m2m_ctx);
	ret = imgproc_prepare_addr(ctx, src_vb, s_frame, &s_frame->addr);
	if (ret)
		return ret;

	dst_vb = v4l2_m2m_next_dst_buf(ctx->m2m_ctx);
	ret = imgproc_prepare_addr(ctx, dst_vb, d_frame, &d_frame->addr);
	if (ret)
		return ret;

	dst_vb->v4l2_buf.timestamp = src_vb->v4l2_buf.timestamp;

	return 0;
}

static void imgproc_m2m_worker(struct work_struct *work)
{
	struct imgproc_ctx *ctx =
				container_of(work, struct imgproc_ctx, work);
	struct imgproc_dev *imgproc;
	int ret;

	imgproc = ctx->imgproc_dev;
	set_bit(ST_M2M_PEND, &imgproc->state);

	/* Reconfigure hardware if the context has changed. */
	if (imgproc->m2m.ctx != ctx) {
		ctx->state |= IMGPROC_PARAMS;
		imgproc->m2m.ctx = ctx;
	}

	if (ctx->state & IMGPROC_CTX_STOP_REQ) {
		ctx->state &= ~IMGPROC_CTX_STOP_REQ;
		ctx->state |= IMGPROC_CTX_ABORT;
		wake_up(&imgproc->irq_queue);
		goto put_device;
	}

	ret = imgproc_m2m_get_bufs(ctx);
	if (ret) {
		dev_err(&imgproc->pdev->dev, "Wrong buffer address");
		goto put_device;
	}

	imgproc_hw_set_input_addr(ctx, &ctx->s_frame.addr);
	imgproc_hw_set_output_addr(ctx, &ctx->d_frame.addr);

	if (ctx->state & IMGPROC_PARAMS) {

		imgproc_hw_set_in_size(ctx);
		imgproc_hw_set_in_image_format(ctx);

		imgproc_hw_set_out_size(ctx);
		imgproc_hw_set_out_image_format(ctx);

		imgproc_hw_set_rotation(ctx);
		imgproc_hw_set_global_alpha(ctx);
	}

	imgproc_hw_set_sfr_update(ctx);

	ctx->state &= ~IMGPROC_PARAMS;
	imgproc_process_done(imgproc);
	return;

put_device:
	ctx->state &= ~IMGPROC_PARAMS;
}

static void imgproc_m2m_device_run(void *priv)
{
	struct imgproc_ctx *ctx = priv;

	queue_work(ctx->imgproc_dev->workqueue, &ctx->work);
}

static int imgproc_m2m_queue_setup(struct vb2_queue *vq,
			const struct v4l2_format *fmt,
			unsigned int *num_buffers, unsigned int *num_planes,
			unsigned int sizes[], void *allocators[])
{
	struct imgproc_ctx *ctx = vb2_get_drv_priv(vq);
	struct imgproc_frame *frame;
	int i;

	frame = imgproc_ctx_get_frame(ctx, vq->type);
	if (IS_ERR(frame))
		return PTR_ERR(frame);

	if (!frame->fmt)
		return -EINVAL;

	*num_planes = frame->fmt->num_planes;
	for (i = 0; i < frame->fmt->num_planes; i++) {
		sizes[i] = frame->payload[i];
		allocators[i] = ctx->imgproc_dev->alloc_ctx;
	}
	return 0;
}

static int imgproc_m2m_buf_prepare(struct vb2_buffer *vb)
{
	struct imgproc_ctx *ctx = vb2_get_drv_priv(vb->vb2_queue);
	struct imgproc_frame *frame;
	int i;

	frame = imgproc_ctx_get_frame(ctx, vb->vb2_queue->type);
	if (IS_ERR(frame))
		return PTR_ERR(frame);

	if (!V4L2_TYPE_IS_OUTPUT(vb->vb2_queue->type)) {
		for (i = 0; i < frame->fmt->num_planes; i++)
			vb2_set_plane_payload(vb, i, frame->payload[i]);
	}

	return 0;
}

static void imgproc_m2m_buf_queue(struct vb2_buffer *vb)
{
	struct imgproc_ctx *ctx = vb2_get_drv_priv(vb->vb2_queue);

	if (ctx->m2m_ctx)
		v4l2_m2m_buf_queue(ctx->m2m_ctx, vb);
}

static struct vb2_ops imgproc_m2m_qops = {
	.queue_setup	 = imgproc_m2m_queue_setup,
	.buf_prepare	 = imgproc_m2m_buf_prepare,
	.buf_queue	 = imgproc_m2m_buf_queue,
	.wait_prepare	 = imgproc_ctx_unlock,
	.wait_finish	 = imgproc_ctx_lock,
	.stop_streaming	 = imgproc_m2m_stop_streaming,
	.start_streaming = imgproc_m2m_start_streaming,
};

static int imgproc_m2m_querycap(struct file *file, void *fh,
			   struct v4l2_capability *cap)
{
	struct imgproc_ctx *ctx = fh_to_ctx(fh);
	struct imgproc_dev *imgproc = ctx->imgproc_dev;

	strlcpy(cap->driver, imgproc->pdev->name, sizeof(cap->driver));
	strlcpy(cap->card, imgproc->pdev->name, sizeof(cap->card));
	strlcpy(cap->bus_info, "platform", sizeof(cap->bus_info));
	cap->device_caps = V4L2_CAP_STREAMING |
			   V4L2_CAP_VIDEO_M2M_MPLANE |
			   V4L2_CAP_VIDEO_CAPTURE_MPLANE |
			   V4L2_CAP_VIDEO_OUTPUT_MPLANE;

	cap->capabilities = cap->device_caps | V4L2_CAP_DEVICE_CAPS;
	return 0;
}

static int imgproc_m2m_enum_fmt_mplane(struct file *file, void *priv,
				struct v4l2_fmtdesc *f)
{
	return imgproc_enum_fmt_mplane(f);
}

static int imgproc_m2m_g_fmt_mplane(struct file *file, void *fh,
			     struct v4l2_format *f)
{
	struct imgproc_ctx *ctx = fh_to_ctx(fh);

	return imgproc_g_fmt_mplane(ctx, f);
}

static int imgproc_m2m_try_fmt_mplane(struct file *file, void *fh,
				  struct v4l2_format *f)
{
	struct imgproc_ctx *ctx = fh_to_ctx(fh);

	return imgproc_try_fmt_mplane(ctx, f);
}

static int imgproc_m2m_s_fmt_mplane(struct file *file, void *fh,
				 struct v4l2_format *f)
{
	struct imgproc_ctx *ctx = fh_to_ctx(fh);
	struct vb2_queue *vq;
	struct imgproc_frame *frame;
	struct v4l2_pix_format_mplane *pix;
	int i, ret = 0;

	ret = imgproc_m2m_try_fmt_mplane(file, fh, f);
	if (ret)
		return ret;

	vq = v4l2_m2m_get_vq(ctx->m2m_ctx, f->type);

	if (vb2_is_streaming(vq)) {
		dev_err(&ctx->imgproc_dev->pdev->dev, "queue%d busy", f->type);
		return -EBUSY;
	}

	if (V4L2_TYPE_IS_OUTPUT(f->type))
		frame = &ctx->s_frame;
	else
		frame = &ctx->d_frame;

	pix = &f->fmt.pix_mp;
	frame->fmt = imgproc_find_fmt(&pix->pixelformat, NULL, 0);
	frame->colorspace = pix->colorspace;
	if (!frame->fmt)
		return -EINVAL;

	for (i = 0; i < frame->fmt->num_planes; i++) {
		frame->payload[i] = pix->plane_fmt[i].sizeimage;
		frame->pitch[i] = pix->plane_fmt[i].bytesperline;
	}

	imgproc_set_frame_size(frame, pix->width, pix->height);

	if (f->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE)
		imgproc_ctx_state_lock_set(IMGPROC_PARAMS | IMGPROC_DST_FMT,
					   ctx);
	else
		imgproc_ctx_state_lock_set(IMGPROC_PARAMS | IMGPROC_SRC_FMT,
					   ctx);

	return 0;
}

static int imgproc_m2m_reqbufs(struct file *file, void *fh,
			  struct v4l2_requestbuffers *reqbufs)
{
	struct imgproc_ctx *ctx = fh_to_ctx(fh);
	struct imgproc_dev *imgproc = ctx->imgproc_dev;
	u32 max_cnt;

	max_cnt = (reqbufs->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) ?
		imgproc->variant->in_buf_cnt : imgproc->variant->out_buf_cnt;
	if (reqbufs->count > max_cnt) {
		return -EINVAL;
	} else if (reqbufs->count == 0) {
		if (reqbufs->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE)
			imgproc_ctx_state_lock_clear(IMGPROC_SRC_FMT, ctx);
		else
			imgproc_ctx_state_lock_clear(IMGPROC_DST_FMT, ctx);
	}

	return v4l2_m2m_reqbufs(file, ctx->m2m_ctx, reqbufs);
}

static int imgproc_m2m_expbuf(struct file *file, void *fh,
				struct v4l2_exportbuffer *eb)
{
	struct imgproc_ctx *ctx = fh_to_ctx(fh);

	return v4l2_m2m_expbuf(file, ctx->m2m_ctx, eb);
}

static int imgproc_m2m_querybuf(struct file *file, void *fh,
					struct v4l2_buffer *buf)
{
	struct imgproc_ctx *ctx = fh_to_ctx(fh);

	return v4l2_m2m_querybuf(file, ctx->m2m_ctx, buf);
}

static int imgproc_m2m_qbuf(struct file *file, void *fh,
			  struct v4l2_buffer *buf)
{
	struct imgproc_ctx *ctx = fh_to_ctx(fh);

	return v4l2_m2m_qbuf(file, ctx->m2m_ctx, buf);
}

static int imgproc_m2m_dqbuf(struct file *file, void *fh,
			   struct v4l2_buffer *buf)
{
	struct imgproc_ctx *ctx = fh_to_ctx(fh);

	return v4l2_m2m_dqbuf(file, ctx->m2m_ctx, buf);
}

static int imgproc_m2m_streamon(struct file *file, void *fh,
			   enum v4l2_buf_type type)
{
	struct imgproc_ctx *ctx = fh_to_ctx(fh);

	/* The source and target color format need to be set */
	if (V4L2_TYPE_IS_OUTPUT(type)) {
		if (!imgproc_ctx_state_is_set(IMGPROC_SRC_FMT, ctx))
			return -EINVAL;
	} else if (!imgproc_ctx_state_is_set(IMGPROC_DST_FMT, ctx)) {
		return -EINVAL;
	}

	return v4l2_m2m_streamon(file, ctx->m2m_ctx, type);
}

static int imgproc_m2m_streamoff(struct file *file, void *fh,
			    enum v4l2_buf_type type)
{
	struct imgproc_ctx *ctx = fh_to_ctx(fh);

	return v4l2_m2m_streamoff(file, ctx->m2m_ctx, type);
}

/* Return 1 if rectangle a is enclosed in rectangle b, or 0 otherwise. */
static int imgproc_m2m_is_rectangle_enclosed(struct v4l2_rect *a,
					     struct v4l2_rect *b)
{
	if (a->left < b->left || a->top < b->top)
		return 0;

	if (a->left + a->width > b->left + b->width)
		return 0;

	if (a->top + a->height > b->top + b->height)
		return 0;

	return 1;
}

static int imgproc_m2m_g_selection(struct file *file, void *fh,
			struct v4l2_selection *s)
{
	struct imgproc_frame *frame;
	struct imgproc_ctx *ctx = fh_to_ctx(fh);

	if ((s->type != V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) &&
	    (s->type != V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE))
		return -EINVAL;

	frame = imgproc_ctx_get_frame(ctx, s->type);
	if (IS_ERR(frame))
		return PTR_ERR(frame);

	switch (s->target) {
	case V4L2_SEL_TGT_COMPOSE_DEFAULT:
	case V4L2_SEL_TGT_COMPOSE_BOUNDS:
	case V4L2_SEL_TGT_CROP_BOUNDS:
	case V4L2_SEL_TGT_CROP_DEFAULT:
		s->r.left = 0;
		s->r.top = 0;
		s->r.width = frame->f_width;
		s->r.height = frame->f_height;
		return 0;

	case V4L2_SEL_TGT_COMPOSE:
	case V4L2_SEL_TGT_CROP:
		s->r.left = frame->crop.left;
		s->r.top = frame->crop.top;
		s->r.width = frame->crop.width;
		s->r.height = frame->crop.height;
		return 0;
	}

	return -EINVAL;
}

static int imgproc_m2m_s_selection(struct file *file, void *fh,
				struct v4l2_selection *s)
{
	struct imgproc_frame *frame;
	struct imgproc_ctx *ctx = fh_to_ctx(fh);
	struct v4l2_crop cr;
	struct imgproc_variant *variant = ctx->imgproc_dev->variant;
	int ret;

	cr.type = s->type;
	cr.c = s->r;

	if ((s->type != V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) &&
	    (s->type != V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE))
		return -EINVAL;

	ret = imgproc_try_crop(ctx, &cr);
	if (ret)
		return ret;

	if (s->flags & V4L2_SEL_FLAG_LE &&
	    !imgproc_m2m_is_rectangle_enclosed(&cr.c, &s->r))
		return -ERANGE;

	if (s->flags & V4L2_SEL_FLAG_GE &&
	    !imgproc_m2m_is_rectangle_enclosed(&s->r, &cr.c))
		return -ERANGE;

	s->r = cr.c;

	switch (s->target) {
	case V4L2_SEL_TGT_COMPOSE_BOUNDS:
	case V4L2_SEL_TGT_COMPOSE_DEFAULT:
	case V4L2_SEL_TGT_COMPOSE:
		frame = &ctx->s_frame;
		break;

	case V4L2_SEL_TGT_CROP_BOUNDS:
	case V4L2_SEL_TGT_CROP:
	case V4L2_SEL_TGT_CROP_DEFAULT:
		frame = &ctx->d_frame;
		break;

	default:
		return -EINVAL;
	}

	/* Check to see if scaling ratio is within supported range */
	if (imgproc_ctx_state_is_set(IMGPROC_DST_FMT | IMGPROC_SRC_FMT, ctx)) {
		if (s->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
			ret = imgproc_check_scaler_ratio(variant, cr.c.width,
				cr.c.height, ctx->d_frame.crop.width,
				ctx->d_frame.crop.height,
				ctx->ctrls.rotate->val);
		} else {
			ret = imgproc_check_scaler_ratio(variant,
				ctx->s_frame.crop.width,
				ctx->s_frame.crop.height, cr.c.width,
				cr.c.height, ctx->ctrls.rotate->val);
		}

		if (ret) {
			dev_err(&ctx->imgproc_dev->pdev->dev,
				"Out of scaler range");
			return -EINVAL;
		}
	}

	frame->crop = cr.c;

	imgproc_ctx_state_lock_set(IMGPROC_PARAMS, ctx);
	return 0;
}

static const struct v4l2_ioctl_ops imgproc_m2m_ioctl_ops = {
	.vidioc_querycap		= imgproc_m2m_querycap,
	.vidioc_enum_fmt_vid_cap_mplane	= imgproc_m2m_enum_fmt_mplane,
	.vidioc_enum_fmt_vid_out_mplane	= imgproc_m2m_enum_fmt_mplane,
	.vidioc_g_fmt_vid_cap_mplane	= imgproc_m2m_g_fmt_mplane,
	.vidioc_g_fmt_vid_out_mplane	= imgproc_m2m_g_fmt_mplane,
	.vidioc_try_fmt_vid_cap_mplane	= imgproc_m2m_try_fmt_mplane,
	.vidioc_try_fmt_vid_out_mplane	= imgproc_m2m_try_fmt_mplane,
	.vidioc_s_fmt_vid_cap_mplane	= imgproc_m2m_s_fmt_mplane,
	.vidioc_s_fmt_vid_out_mplane	= imgproc_m2m_s_fmt_mplane,
	.vidioc_reqbufs			= imgproc_m2m_reqbufs,
	.vidioc_expbuf                  = imgproc_m2m_expbuf,
	.vidioc_querybuf		= imgproc_m2m_querybuf,
	.vidioc_qbuf			= imgproc_m2m_qbuf,
	.vidioc_dqbuf			= imgproc_m2m_dqbuf,
	.vidioc_streamon		= imgproc_m2m_streamon,
	.vidioc_streamoff		= imgproc_m2m_streamoff,
	.vidioc_g_selection		= imgproc_m2m_g_selection,
	.vidioc_s_selection		= imgproc_m2m_s_selection
};

static int imgproc_m2m_queue_init(void *priv, struct vb2_queue *src_vq,
			struct vb2_queue *dst_vq)
{
	struct imgproc_ctx *ctx = priv;
	int ret;

	memset(src_vq, 0, sizeof(*src_vq));
	src_vq->type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	src_vq->io_modes = VB2_MMAP | VB2_USERPTR | VB2_DMABUF;
	src_vq->drv_priv = ctx;
	src_vq->ops = &imgproc_m2m_qops;
	src_vq->mem_ops = &vb2_dma_contig_memops;
	src_vq->buf_struct_size = sizeof(struct v4l2_m2m_buffer);
	src_vq->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_COPY;

	ret = vb2_queue_init(src_vq);
	if (ret)
		return ret;

	memset(dst_vq, 0, sizeof(*dst_vq));
	dst_vq->type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	dst_vq->io_modes = VB2_MMAP | VB2_USERPTR | VB2_DMABUF;
	dst_vq->drv_priv = ctx;
	dst_vq->ops = &imgproc_m2m_qops;
	dst_vq->mem_ops = &vb2_dma_contig_memops;
	dst_vq->buf_struct_size = sizeof(struct v4l2_m2m_buffer);
	dst_vq->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_COPY;

	return vb2_queue_init(dst_vq);
}

static int imgproc_m2m_open(struct file *file)
{
	struct imgproc_dev *imgproc = video_drvdata(file);
	struct imgproc_ctx *ctx = NULL;
	int ret;

	if (mutex_lock_interruptible(&imgproc->lock))
		return -ERESTARTSYS;

	ctx = kzalloc(sizeof(*ctx), GFP_KERNEL);
	if (!ctx) {
		ret = -ENOMEM;
		goto unlock;
	}

	v4l2_fh_init(&ctx->fh, imgproc->m2m.vfd);
	ret = imgproc_ctrls_create(ctx);
	if (ret)
		goto error_fh;

	/* Use separate control handler per file handle */
	ctx->fh.ctrl_handler = &ctx->ctrl_handler;
	file->private_data = &ctx->fh;
	v4l2_fh_add(&ctx->fh);

	ctx->imgproc_dev = imgproc;
	/* Default color format */
	ctx->s_frame.fmt = imgproc_get_format(0);
	ctx->d_frame.fmt = imgproc_get_format(0);
	/* Setup the device context for mem2mem mode. */
	ctx->state = IMGPROC_CTX_M2M;
	ctx->flags = 0;

	INIT_WORK(&ctx->work, imgproc_m2m_worker);
	ctx->m2m_ctx = v4l2_m2m_ctx_init(imgproc->m2m.m2m_dev, ctx,
					 imgproc_m2m_queue_init);
	if (IS_ERR(ctx->m2m_ctx)) {
		dev_err(&imgproc->pdev->dev, "Failed to initialize m2m context");
		ret = PTR_ERR(ctx->m2m_ctx);
		goto error_ctrls;
	}

	if (imgproc->m2m.refcnt++ == 0) {
		set_bit(ST_M2M_OPEN, &imgproc->state);

#if IS_ENABLED(CONFIG_MEDIATEK_VPU)
		ret = vpu_load_firmware(vpu_get_plat_device(imgproc->pdev));
		if (ret < 0) {
			imgproc->m2m.refcnt--;
			dev_err(&imgproc->pdev->dev,
				"[imgproc] vpu_load_firmware failed\n");
			goto error_ctrls;
		}
#endif
	}

	imgproc_vpu_init(&ctx->vpu, imgproc->pdev);
	mutex_unlock(&imgproc->lock);

	return 0;

error_ctrls:
	imgproc_ctrls_delete(ctx);
error_fh:
	v4l2_fh_del(&ctx->fh);
	v4l2_fh_exit(&ctx->fh);
	kfree(ctx);
unlock:
	mutex_unlock(&imgproc->lock);

	return ret;
}

static int imgproc_m2m_release(struct file *file)
{
	struct imgproc_ctx *ctx = fh_to_ctx(file->private_data);
	struct imgproc_dev *imgproc = ctx->imgproc_dev;

	flush_workqueue(imgproc->workqueue);
	mutex_lock(&imgproc->lock);
	imgproc_vpu_deinit(&ctx->vpu);
	v4l2_m2m_ctx_release(ctx->m2m_ctx);
	imgproc_ctrls_delete(ctx);
	v4l2_fh_del(&ctx->fh);
	v4l2_fh_exit(&ctx->fh);

	if (--imgproc->m2m.refcnt <= 0) {
		clear_bit(ST_M2M_OPEN, &imgproc->state);
		imgproc->m2m.refcnt = 0;
	}
	kfree(ctx);

	mutex_unlock(&imgproc->lock);
	return 0;
}

static unsigned int imgproc_m2m_poll(struct file *file,
					struct poll_table_struct *wait)
{
	struct imgproc_ctx *ctx = fh_to_ctx(file->private_data);
	struct imgproc_dev *imgproc = ctx->imgproc_dev;
	int ret;

	if (mutex_lock_interruptible(&imgproc->lock))
		return -ERESTARTSYS;

	ret = v4l2_m2m_poll(file, ctx->m2m_ctx, wait);
	mutex_unlock(&imgproc->lock);

	return ret;
}

static int imgproc_m2m_mmap(struct file *file, struct vm_area_struct *vma)
{
	struct imgproc_ctx *ctx = fh_to_ctx(file->private_data);
	struct imgproc_dev *imgproc = ctx->imgproc_dev;
	int ret;

	if (mutex_lock_interruptible(&imgproc->lock))
		return -ERESTARTSYS;

	ret = v4l2_m2m_mmap(file, ctx->m2m_ctx, vma);
	mutex_unlock(&imgproc->lock);

	return ret;
}

static const struct v4l2_file_operations imgproc_m2m_fops = {
	.owner		= THIS_MODULE,
	.open		= imgproc_m2m_open,
	.release	= imgproc_m2m_release,
	.poll		= imgproc_m2m_poll,
	.unlocked_ioctl	= video_ioctl2,
	.mmap		= imgproc_m2m_mmap,
};

static struct v4l2_m2m_ops imgproc_m2m_ops = {
	.device_run	= imgproc_m2m_device_run,
	.job_abort	= imgproc_m2m_job_abort,
};

int imgproc_register_m2m_device(struct imgproc_dev *imgproc)
{
	struct device *dev = &imgproc->pdev->dev;
	int ret;

	imgproc->vdev.fops	= &imgproc_m2m_fops;
	imgproc->vdev.ioctl_ops	= &imgproc_m2m_ioctl_ops;
	imgproc->vdev.release	= video_device_release_empty;
	imgproc->vdev.lock	= &imgproc->lock;
	imgproc->vdev.vfl_dir	= VFL_DIR_M2M;
	imgproc->vdev.v4l2_dev	= &imgproc->v4l2_dev;
	snprintf(imgproc->vdev.name, sizeof(imgproc->vdev.name), "%s:m2m",
				     IMGPROC_MODULE_NAME);
	video_set_drvdata(&imgproc->vdev, imgproc);

	imgproc->m2m.vfd = &imgproc->vdev;
	imgproc->m2m.m2m_dev = v4l2_m2m_init(&imgproc_m2m_ops);
	if (IS_ERR(imgproc->m2m.m2m_dev)) {
		dev_err(dev, "failed to initialize v4l2-m2m device\n");
		ret = PTR_ERR(imgproc->m2m.m2m_dev);
		goto err_m2m_init;
	}

	ret = video_register_device(&imgproc->vdev, VFL_TYPE_GRABBER, 2);
	if (ret) {
		dev_err(dev, "failed to register video device\n");
		goto err_vdev_register;
	}

	v4l2_info(&imgproc->v4l2_dev, "driver registered as /dev/video%d",
		  imgproc->vdev.num);
	return 0;

err_vdev_register:
	v4l2_m2m_release(imgproc->m2m.m2m_dev);
err_m2m_init:
	video_device_release(imgproc->m2m.vfd);

	return ret;
}

void imgproc_unregister_m2m_device(struct imgproc_dev *imgproc)
{
	if (imgproc)
		v4l2_m2m_release(imgproc->m2m.m2m_dev);
}
