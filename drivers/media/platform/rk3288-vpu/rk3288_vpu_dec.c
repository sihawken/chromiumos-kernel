/*
 * linux/drivers/media/platform/rk3288-vpu/rk3288_vpu_dec.c
 *
 * Copyright (C) 2014 Rockchip Electronics Co., Ltd.
 *		http://www.rock-chips.com/
 *
 * Alpha Lin <Alpha.Lin@rock-chips.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include <linux/io.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/version.h>
#include <linux/videodev2.h>
#include <linux/workqueue.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-event.h>
#include <media/videobuf2-core.h>
#include "rk3288_vpu_common.h"
#include "rk3288_vpu_dec.h"

#define V4L2_PIX_FMT_H264_PARSED V4L2_PIX_FMT_H264

#define DEF_SRC_FMT_DEC	V4L2_PIX_FMT_H264_PARSED
#define DEF_DST_FMT_DEC	V4L2_PIX_FMT_NV12

static struct rk3288_vpu_fmt formats[] = {
	{
	 .name = "4:2:0 2 Planes Y/CbCr",
	 .fourcc = V4L2_PIX_FMT_NV12,
	 .codec_mode = RK_VPU_CODEC_NONE,
	 .type = VPU_FMT_RAW,
	 .num_planes = 1,
	 },
	{
		.name = "H.264 parsed slices stream",
		.fourcc =  V4L2_PIX_FMT_H264_PARSED,
		.codec_mode = RK_VPU_CODEC_H264_DEC,
		.type = VPU_FMT_DEC,
		.num_planes = 1,
	},
};

#define NUM_FORMATS ARRAY_SIZE(formats)

/* Find selected format description */
static struct rk3288_vpu_fmt *find_format(struct v4l2_format *f, unsigned int t)
{
	unsigned int i;

	for (i = 0; i < NUM_FORMATS; i++) {
		if (formats[i].fourcc == f->fmt.pix_mp.pixelformat &&
		    formats[i].type == t)
			return &formats[i];
	}

	vpu_err("failed\n");
	return NULL;
}

static struct vpu_control controls[] = {
	
};

#define NUM_CTRLS ARRAY_SIZE(controls)

/* Query capabilities of the device */
static int vidioc_querycap(struct file *file, void *priv,
			   struct v4l2_capability *cap)
{
	struct rk3288_vpu_dev *dev = NULL;

	vpu_debug_enter();

	dev = video_drvdata(file);

	strncpy(cap->driver, dev->plat_dev->name, sizeof(cap->driver) - 1);
	strncpy(cap->card, dev->plat_dev->name, sizeof(cap->card) - 1);

	cap->bus_info[0] = 0;
	cap->version = KERNEL_VERSION(1, 0, 0);
	/*
	 * This is only a mem-to-mem video device. The capture and output
	 * device capability flags are left only for backward compatibility
	 * and are scheduled for removal.
	 */
	cap->capabilities = V4L2_CAP_VIDEO_M2M_MPLANE | V4L2_CAP_STREAMING |
	    V4L2_CAP_VIDEO_CAPTURE_MPLANE | V4L2_CAP_VIDEO_OUTPUT_MPLANE;

	vpu_debug_leave();
	return 0;
}

/* Enumerate format */
static int vidioc_enum_fmt(struct v4l2_fmtdesc *f, bool mplane, bool out)
{
	struct rk3288_vpu_fmt *fmt;
	int i, j = 0;

	vpu_debug_enter();

	for (i = 0; i < ARRAY_SIZE(formats); ++i) {
		if (!mplane && formats[i].num_planes > 1)
			continue;
		if (out && formats[i].type != VPU_FMT_DEC)
			continue;
		else if (!out && formats[i].type != VPU_FMT_RAW)
			continue;

		if (j == f->index)
			break;
		++j;
	}
	if (i == ARRAY_SIZE(formats))
		return -EINVAL;
	fmt = &formats[i];
	strlcpy(f->description, fmt->name, sizeof(f->description));
	f->pixelformat = fmt->fourcc;

	vpu_debug_leave();
	return 0;
}

static int vidioc_enum_fmt_vid_cap(struct file *file, void *pirv,
				   struct v4l2_fmtdesc *f)
{
	return vidioc_enum_fmt(f, false, false);
}

static int vidioc_enum_fmt_vid_cap_mplane(struct file *file, void *pirv,
					  struct v4l2_fmtdesc *f)
{
	return vidioc_enum_fmt(f, true, false);
}

static int vidioc_enum_fmt_vid_out(struct file *file, void *prov,
				   struct v4l2_fmtdesc *f)
{
	return vidioc_enum_fmt(f, false, true);
}

static int vidioc_enum_fmt_vid_out_mplane(struct file *file, void *prov,
					  struct v4l2_fmtdesc *f)
{
	return vidioc_enum_fmt(f, true, true);
}

/* Get format */
static int vidioc_g_fmt(struct file *file, void *priv, struct v4l2_format *f)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	struct v4l2_pix_format_mplane *pix_mp;

	vpu_debug_enter_t(f->type);

	pix_mp = &f->fmt.pix_mp;

	if (f->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		/* This is run on CAPTURE (decode output) */
		/* Width and height are set to the dimensions
		   of the movie, the buffer is bigger and
		   further processing stages should crop to this
		   rectangle. */
		pix_mp->width = ctx->buf_width;
		pix_mp->height = ctx->buf_height;
		pix_mp->field = V4L2_FIELD_NONE;
		pix_mp->num_planes = 1;
		/* Set pixelformat to the format in which VPU
		   outputs the decoded frame */
		pix_mp->pixelformat = V4L2_PIX_FMT_NV12;
		pix_mp->plane_fmt[0].bytesperline = ctx->buf_width;
		pix_mp->plane_fmt[0].sizeimage
		    = ctx->luma_size + ctx->chroma_size + ctx->mv_size;
	} else if (f->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		/* This is run on OUTPUT
		   The buffer contains compressed image
		   so width and height have no meaning */
		pix_mp->width = 0;
		pix_mp->height = 0;
		pix_mp->field = V4L2_FIELD_NONE;
		pix_mp->plane_fmt[0].bytesperline = ctx->dec_src_buf_size;
		pix_mp->plane_fmt[0].sizeimage = ctx->dec_src_buf_size;
		pix_mp->pixelformat = ctx->src_fmt->fourcc;
		pix_mp->num_planes = ctx->src_fmt->num_planes;

		vpu_debug(4, "num planes %d\n", pix_mp->num_planes);
	} else {
		vpu_err("Format could not be read\n");
		return -EINVAL;
	}
	vpu_debug_leave();
	return 0;
}

/* Try format */
static int vidioc_try_fmt(struct file *file, void *priv, struct v4l2_format *f)
{
	struct rk3288_vpu_fmt *fmt;

	vpu_debug_enter_t(f->type);

	vpu_debug(4, "Type is %d\n", f->type);
	if (f->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		fmt = find_format(f, VPU_FMT_DEC);
		if (!fmt) {
			vpu_err("Unsupported format for source.\n");
			return -EINVAL;
		}
	} else if (f->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		fmt = find_format(f, VPU_FMT_RAW);
		if (!fmt) {
			vpu_err("Unsupported format for destination.\n");
			return -EINVAL;
		}
	}

	vpu_debug_leave();

	return 0;
}

/* Set format */
static int vidioc_s_fmt(struct file *file, void *priv, struct v4l2_format *f)
{
	struct rk3288_vpu_dev *dev = video_drvdata(file);
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	int ret = 0;
	struct rk3288_vpu_fmt *fmt;
	struct v4l2_pix_format_mplane *pix_mp;

	vpu_debug_enter_t(f->type);

	ret = vidioc_try_fmt(file, priv, f);
	pix_mp = &f->fmt.pix_mp;
	if (ret)
		return ret;
	if (ctx->vq_src.streaming || ctx->vq_dst.streaming) {
		v4l2_err(&dev->v4l2_dev, "%s queue busy\n", __func__);
		ret = -EBUSY;
		goto out;
	}
	if (f->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		fmt = find_format(f, VPU_FMT_RAW);
		if (!fmt) {
			vpu_err("Unsupported format for source.\n");
			return -EINVAL;
		}

		ctx->dst_fmt = fmt;
		vpu_debug_leave();
		return ret;
	} else if (f->type != V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		vpu_err("Wrong type error for S_FMT : %d", f->type);
		return -EINVAL;
	}
	fmt = find_format(f, VPU_FMT_DEC);
	if (!fmt || fmt->codec_mode == RK_VPU_CODEC_NONE) {
		vpu_err("Unknown codec\n");
		ret = -EINVAL;
		goto out;
	}

	ctx->src_fmt = fmt;
	ctx->codec_mode = fmt->codec_mode;
	vpu_debug(2, "The codec number is: %d, num planes %d\n",
		  ctx->codec_mode, ctx->src_fmt->num_planes);
	/*pix_mp->height = 0;
	pix_mp->width = 0;*/
	
	/* in slice-base v4l2 api, video resolution had been parsed in
	   userspace and parse these parameters via s_fmt, so we
	   reserve these informations */
	ctx->buf_width = (pix_mp->width + 15) & (~15);
	ctx->buf_height = (pix_mp->height + 15) & (~15);
	ctx->luma_size = ctx->buf_width * ctx->buf_height;
	ctx->chroma_size = ctx->buf_width * ctx->buf_height / 2;
	ctx->mv_size = ctx->buf_width * ctx->buf_height / 2;

	if (pix_mp->plane_fmt[0].sizeimage)
		ctx->dec_src_buf_size = pix_mp->plane_fmt[0].sizeimage;
	else
		pix_mp->plane_fmt[0].sizeimage
		    = ctx->dec_src_buf_size = 1 << 20;
	pix_mp->plane_fmt[0].bytesperline = 0;

out:
	vpu_debug_leave();
	return ret;
}

/* Reqeust buffers */
static int vidioc_reqbufs(struct file *file, void *priv,
			  struct v4l2_requestbuffers *reqbufs)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	int ret = 0;

	vpu_debug_enter_t(reqbufs->type);

	if (reqbufs->memory != V4L2_MEMORY_MMAP) {
		vpu_err("Only V4L2_MEMORY_MAP is supported\n");
		return -EINVAL;
	}
	if (reqbufs->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		ctx->src_bufs_cnt = 0;
		if (reqbufs->count == 0) {
			vpu_debug(2, "Freeing buffers\n");
			ret = vb2_reqbufs(&ctx->vq_src, reqbufs);
			return ret;
		}
		/* Decoding */
		if (ctx->output_state != QUEUE_FREE) {
			vpu_err("Bufs have already been requested\n");
			return -EINVAL;
		}

		ret = vb2_reqbufs(&ctx->vq_src, reqbufs);
		if (ret) {
			vpu_err("vb2_reqbufs on output failed\n");
			return ret;
		}
		vpu_debug(2, "vb2_reqbufs: %d\n", ret);
		ctx->output_state = QUEUE_BUFS_REQUESTED;
	} else if (reqbufs->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		ctx->dst_bufs_cnt = 0;
		if (reqbufs->count == 0) {
			vpu_debug(2, "Freeing buffers\n");
			ret = vb2_reqbufs(&ctx->vq_dst, reqbufs);
			return ret;
		}
		if (ctx->capture_state != QUEUE_FREE) {
			vpu_err("Bufs have already been requested\n");
			return -EINVAL;
		}
		ctx->capture_state = QUEUE_BUFS_REQUESTED;
		ret = vb2_reqbufs(&ctx->vq_dst, reqbufs);
		if (ret) {
			vpu_err("vb2_reqbufs on capture failed\n");
			return ret;
		}
		if (reqbufs->count < ctx->pb_count) {
			vpu_err("Not enough buffers allocated\n");
			reqbufs->count = 0;
			ret = vb2_reqbufs(&ctx->vq_dst, reqbufs);
			return -ENOMEM;
		}
		ctx->total_dpb_count = reqbufs->count;

		if (ctx->dst_bufs_cnt == ctx->total_dpb_count) {
			ctx->capture_state = QUEUE_BUFS_MMAPED;
		} else {
			vpu_err("Not all buffers passed to buf_init\n");
			reqbufs->count = 0;
			ret = vb2_reqbufs(&ctx->vq_dst, reqbufs);
			return -ENOMEM;
		}
	}
	return ret;
}

/* Query buffer */
static int vidioc_querybuf(struct file *file, void *priv,
			   struct v4l2_buffer *buf)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	int ret;
	/*int i;*/

	vpu_debug_enter_t(buf->type);

	if (buf->memory != V4L2_MEMORY_MMAP) {
		vpu_err("Only mmaped buffers can be used\n");
		return -EINVAL;
	}
	/*vpu_debug(2, "State: %d, buf->type: %d\n", ctx->state, buf->type);*/
	if (buf->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		ret = vb2_querybuf(&ctx->vq_src, buf);
	} else if (buf->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		ret = vb2_querybuf(&ctx->vq_dst, buf);
		/*for (i = 0; i < buf->length; i++)
			buf->m.planes[i].m.mem_offset += DST_QUEUE_OFF_BASE;*/
	} else {
		vpu_err("vidioc_querybuf called in an inappropriate state\n");
		ret = -EINVAL;
	}
	vpu_debug_leave();
	return ret;
}

/* Queue a buffer */
static int vidioc_qbuf(struct file *file, void *priv, struct v4l2_buffer *buf)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	int ret = 0;

	vpu_debug_enter_t(buf->type);

	if (buf->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE)
		ret = vb2_qbuf(&ctx->vq_src, buf);
	else if (buf->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE)
		ret = vb2_qbuf(&ctx->vq_dst, buf);
	else
		ret = -EINVAL;

	vpu_debug_leave();

	return ret;
}

/* Dequeue a buffer */
static int vidioc_dqbuf(struct file *file, void *priv, struct v4l2_buffer *buf)
{
	/*const struct v4l2_event ev = {
		.type = V4L2_EVENT_EOS
	};*/
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	int ret;

	/*vpu_debug_enter(); */

	if (buf->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		ret = vb2_dqbuf(&ctx->vq_src, buf, file->f_flags & O_NONBLOCK);
	} else if (buf->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		ret = vb2_dqbuf(&ctx->vq_dst, buf, file->f_flags & O_NONBLOCK);
	} else {
		ret = -EINVAL;
	}

	/*vpu_debug_leave(); */
	return ret;
}

/* Export DMA buffer */
static int vidioc_expbuf(struct file *file, void *priv,
			 struct v4l2_exportbuffer *eb)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	/*struct vb2_buffer *vb = NULL;*/

	vpu_debug_enter_t(eb->type);

	if (eb->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE)
		return vb2_expbuf(&ctx->vq_src, eb);
	if (eb->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		int ret = 0;

		vpu_debug(2, "index %d, num %d\n", eb->index,
			  ctx->vq_dst.num_buffers);

		ret = vb2_expbuf(&ctx->vq_dst, eb);
		if (ret)
			return ret;
#if 0
		vb = ctx->vq_dst.bufs[eb->index];
		vb->v4l2_planes[0].m.fd = eb->fd;
		ret = ctx->pool->commit_hdl(ctx->pool, eb->fd,
					    ctx->luma_size + ctx->chroma_size +
					    ctx->mv_size);
#endif
		return ret;
	}

	vpu_err("return INVALD\n");
	return -EINVAL;
}

#if 1
static int rk3288_vpu_dec_work_done(enum VPU_WORK_DONE_TYPE done_type,
				    void *output)
{
	/*vpu_debug_enter(); */

	switch (done_type) {
	case VPU_WORK_DONE_TYPE_REGS:
		{
			struct vpu_work_done_regs *done = (struct vpu_work_done_regs *)output;
			struct rk3288_vpu_ctx *ctx = container_of(done->priv, struct rk3288_vpu_ctx, vpu_ctx);
			struct rk3288_vpu_buf *src_buf = &ctx->src_bufs[done->inbuf_index];
			struct rk3288_vpu_buf *dst_buf = &ctx->dst_bufs[done->outbuf_index];

			vb2_buffer_done(src_buf->b, VB2_BUF_STATE_DONE);

			dst_buf->b->v4l2_buf.timestamp = done->time_id;
			vb2_buffer_done(dst_buf->b, VB2_BUF_STATE_DONE);
		}
		break;
	default:
		vpu_err("unknown work done type %d\n", done_type);
	}

	/*vpu_debug_leave(); */

	return 0;
}
#endif

/* Stream on */
static int vidioc_streamon(struct file *file, void *priv,
			   enum v4l2_buf_type type)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	struct rk3288_vpu_dev *dev = ctx->dev;
	int ret = -EINVAL;

	vpu_debug_enter_t(type);

	if (type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		if (!ctx->vpu_ctx.init) {
			struct vpu_init_work_param_decoder dec_param;

			ctx->capture_state = QUEUE_FREE;
			ctx->output_state = QUEUE_FREE;
			dec_param.priv = (void *)ctx;

			ctx->vpu_ctx.work_done = rk3288_vpu_dec_work_done;
			ret = rk3288_vpu_srv_call(dev->vpu_ops_impl,
						  init, ctx->codec_mode,
						  &ctx->vpu_ctx,
						  (void *)&dec_param);
			if (IS_ERR(ERR_PTR(ret))) {
				vpu_err("init vpu work queue failed\n");
				return ret;
			}
		}
		ret = vb2_streamon(&ctx->vq_src, type);
	} else if (type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		ret = vb2_streamon(&ctx->vq_dst, type);
	}

	vpu_debug_leave();

	return ret;
}

/* Stream off, which equals to a pause */
static int vidioc_streamoff(struct file *file, void *priv,
			    enum v4l2_buf_type type)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);

	vpu_debug_enter_t(type);

	if (type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE)
		return vb2_streamoff(&ctx->vq_src, type);
	else if (type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE)
		return vb2_streamoff(&ctx->vq_dst, type);
	return -EINVAL;
}

/* Set controls - v4l2 control framework */
static int rk3288_vpu_dec_s_ctrl(struct v4l2_ctrl *ctrl)
{
	/*struct rk3288_vpu_ctx *ctx = ctrl_to_ctx(ctrl);*/

	vpu_debug_enter();

	switch (ctrl->id) {
	default:
		vpu_err("Invalid control 0x%08x\n", ctrl->id);
		return -EINVAL;
	}

	vpu_debug_leave();

	return 0;
}

static const struct v4l2_ctrl_ops rk3288_vpu_dec_ctrl_ops = {
	.s_ctrl = rk3288_vpu_dec_s_ctrl,
};

static int rk3288_vpu_dec_s_h264_ctrl(struct v4l2_ctrl *ctrl)
{
	if (ctrl->store)
		return 0;

	switch (ctrl->id) {
	case V4L2_CID_MPEG_VIDEO_H264_SPS: {
		struct v4l2_ctrl_h264_sps *sps = ctrl->p_new.p_h264_sps;
		/* TODO */
		break;
	}

	case V4L2_CID_MPEG_VIDEO_H264_PPS: {
		struct v4l2_ctrl_h264_pps *pps = ctrl->p_new.p_h264_pps;
		/* TODO */
		break;
	}

	case V4L2_CID_MPEG_VIDEO_H264_SCALING_MATRIX: {
		struct v4l2_ctrl_h264_scaling_matrix *mtrx =
			ctrl->p_new.p_h264_scal_mtrx;
		/* TODO */
		break;
	}

	case V4L2_CID_MPEG_VIDEO_H264_SLICE_PARAM: {
		struct v4l2_ctrl_h264_slice_param *slice_param;
		int slice_no;

		for (slice_no = 0; slice_no < ctrl->elems; ++slice_no) {
			slice_param = &ctrl->p_new.p_h264_slice_param[slice_no];
			/* TODO */
		}
		break;
	}

	case V4L2_CID_MPEG_VIDEO_H264_DECODE_PARAM: {
		struct v4l2_ctrl_h264_decode_param *dec_param =
			ctrl->p_new.p_h264_decode_param;
		/* TODO */
		break;
	}
	}

	return 0;
}

static const struct v4l2_ctrl_ops rk3288_vpu_dec_h264_ctrl_ops = {
	.s_ctrl = rk3288_vpu_dec_s_h264_ctrl,
};

#define MAX_SLICES_PER_FRAME 16
static struct v4l2_ctrl_config h264_dec_controls[] = {
	{
	       .ops = &rk3288_vpu_dec_h264_ctrl_ops,
	       .id = V4L2_CID_MPEG_VIDEO_H264_SPS,
	       .max_stores = VIDEO_MAX_FRAME,
	},
	{
	       .ops = &rk3288_vpu_dec_h264_ctrl_ops,
	       .id = V4L2_CID_MPEG_VIDEO_H264_PPS,
	       .max_stores = VIDEO_MAX_FRAME,
	},
	{
	       .ops = &rk3288_vpu_dec_h264_ctrl_ops,
	       .id = V4L2_CID_MPEG_VIDEO_H264_SCALING_MATRIX,
	       .max_stores = VIDEO_MAX_FRAME,
	},
	{
	       .ops = &rk3288_vpu_dec_h264_ctrl_ops,
	       .id = V4L2_CID_MPEG_VIDEO_H264_SLICE_PARAM,
	       .dims = { MAX_SLICES_PER_FRAME },
	       .max_stores = VIDEO_MAX_FRAME,
	},
	{
	       .ops = &rk3288_vpu_dec_h264_ctrl_ops,
	       .id = V4L2_CID_MPEG_VIDEO_H264_DECODE_PARAM,
	       .max_stores = VIDEO_MAX_FRAME,
	},
};

/* Get cropping information */
static int vidioc_g_crop(struct file *file, void *priv, struct v4l2_crop *cr)
{
	return 0;
}

int vidioc_decoder_cmd(struct file *file, void *priv,
		       struct v4l2_decoder_cmd *cmd)
{
	return 0;
}

static int vidioc_subscribe_event(struct v4l2_fh *fh,
				  const struct v4l2_event_subscription *sub)
{
	vpu_debug_enter();

	switch (sub->type) {
	case V4L2_EVENT_EOS:{
			vpu_debug(2, "eos\n");
			return v4l2_event_subscribe(fh, sub, 2, NULL);
		}
	case 5:
		vpu_debug(2, "V4L2_EVENT_RESOLUTION_CHANGE occur\n");
		return 0;
	default:
		return -EINVAL;
	}
}

/* v4l2_ioctl_ops */
static const struct v4l2_ioctl_ops rk3288_vpu_dec_ioctl_ops = {
	.vidioc_querycap = vidioc_querycap,
	.vidioc_enum_fmt_vid_cap = vidioc_enum_fmt_vid_cap,
	.vidioc_enum_fmt_vid_cap_mplane = vidioc_enum_fmt_vid_cap_mplane,
	.vidioc_enum_fmt_vid_out = vidioc_enum_fmt_vid_out,
	.vidioc_enum_fmt_vid_out_mplane = vidioc_enum_fmt_vid_out_mplane,
	.vidioc_g_fmt_vid_cap_mplane = vidioc_g_fmt,
	.vidioc_g_fmt_vid_out_mplane = vidioc_g_fmt,
	.vidioc_try_fmt_vid_cap_mplane = vidioc_try_fmt,
	.vidioc_try_fmt_vid_out_mplane = vidioc_try_fmt,
	.vidioc_s_fmt_vid_cap_mplane = vidioc_s_fmt,
	.vidioc_s_fmt_vid_out_mplane = vidioc_s_fmt,
	.vidioc_reqbufs = vidioc_reqbufs,
	.vidioc_querybuf = vidioc_querybuf,
	.vidioc_qbuf = vidioc_qbuf,
	.vidioc_dqbuf = vidioc_dqbuf,
	.vidioc_expbuf = vidioc_expbuf,
	.vidioc_streamon = vidioc_streamon,
	.vidioc_streamoff = vidioc_streamoff,
	.vidioc_g_crop = vidioc_g_crop,
	.vidioc_decoder_cmd = vidioc_decoder_cmd,
	.vidioc_subscribe_event = vidioc_subscribe_event,
	.vidioc_unsubscribe_event = v4l2_event_unsubscribe,
};

static int rk3288_vpu_queue_setup(struct vb2_queue *vq,
				  const struct v4l2_format *fmt,
				  unsigned int *buf_count,
				  unsigned int *plane_count,
				  unsigned int psize[], void *allocators[])
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(vq->drv_priv);

	vpu_debug_enter_t(vq->type);

	/* Video output for decoding (source)
	 * this can be set after getting an instance */
	if (vq->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		/* A single plane is required for input */
		*plane_count = 1;
		if (*buf_count < 1)
			*buf_count = 1;
		if (*buf_count > VPU_MAX_BUFFERS)
			*buf_count = VPU_MAX_BUFFERS;
		/* Video capture for decoding (destination)
		 * this can be set after the header was parsed */
	} else if (vq->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		/* Output plane count is 1 - for Y and CbCr */
		*plane_count = 1;
		/* Setup buffer count */
		if (*buf_count < ctx->pb_count)
			*buf_count = ctx->pb_count;
		if (*buf_count > ctx->pb_count + VPU_MAX_EXTRA_DPB)
			*buf_count = ctx->pb_count + VPU_MAX_EXTRA_DPB;
		if (*buf_count > VPU_MAX_BUFFERS)
			*buf_count = VPU_MAX_BUFFERS;
	} else {
		vpu_err("State seems invalid. vq->type = %d\n", vq->type);
		return -EINVAL;
	}
	vpu_debug(2, "Buffer count=%d, plane count=%d\n",
		  *buf_count, *plane_count);
	if (vq->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		psize[0] = ctx->luma_size + ctx->chroma_size + ctx->mv_size;

		vpu_debug(2, "luma_size %d, chroma_size %d\n",
			  ctx->luma_size, ctx->chroma_size);

		allocators[0] = ctx->dev->alloc_ctx;

	} else if (vq->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		psize[0] = ctx->dec_src_buf_size;
		allocators[0] = ctx->dev->alloc_ctx;
	} else {
		vpu_err("This video node is dedicated to decoding.");
		vpu_err(" Decoding not initalised\n");
		return -EINVAL;
	}
	return 0;
}

static void rk3288_vpu_unlock(struct vb2_queue *q)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(q->drv_priv);
	struct rk3288_vpu_dev *dev = ctx->dev;
	vpu_debug_enter();
	mutex_unlock(&dev->vpu_mutex);
}

static void rk3288_vpu_lock(struct vb2_queue *q)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(q->drv_priv);
	struct rk3288_vpu_dev *dev = ctx->dev;
	vpu_debug_enter();
	mutex_lock(&dev->vpu_mutex);
}

static int rk3288_vpu_buf_init(struct vb2_buffer *vb)
{
	struct vb2_queue *vq = vb->vb2_queue;
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(vq->drv_priv);
	unsigned int i;
	vpu_debug_enter_t(vq->type);

	if (vq->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		if (ctx->capture_state == QUEUE_BUFS_MMAPED)
			return 0;
		for (i = 0; i < ctx->dst_fmt->num_planes; i++) {
			vpu_debug(2, "planes[%d]\n", i);
			if (IS_ERR_OR_NULL
			    (ERR_PTR(vb2_dma_contig_plane_dma_addr(vb, i)))) {
				vpu_err("Plane mem not allocated\n");
				return -EINVAL;
			}
		}

		if (vb2_plane_size(vb, 0) <
		    ctx->luma_size + ctx->chroma_size + ctx->mv_size) {
			vpu_err("Plane buffer (CAPTURE) is too small\n");
			return -EINVAL;
		}

		i = vb->v4l2_buf.index;
		ctx->dst_bufs[i].b = vb;
		ctx->dst_bufs[i].priv = NULL;

		ctx->addr_pair[i].phy_addr = (u32)vb2_dma_contig_plane_dma_addr(vb, 0);
		ctx->addr_pair[i].vir_addr = (u32)vb2_plane_vaddr(vb, 0);

		ctx->dst_bufs_cnt++;
	} else if (vq->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		if (IS_ERR_OR_NULL
		    (ERR_PTR(vb2_dma_contig_plane_dma_addr(vb, 0)))) {
			vpu_err("Plane memory not allocated\n");
			return -EINVAL;
		}
		if (vb2_plane_size(vb, 0) < ctx->dec_src_buf_size) {
			vpu_err("Plane buffer (OUTPUT) is too small\n");
			return -EINVAL;
		}

		i = vb->v4l2_buf.index;
		ctx->src_bufs[i].b = vb;

		ctx->src_bufs_cnt++;
	} else {
		vpu_err("unknown queue type\n");
		return -EINVAL;
	}
	return 0;
}

static int rk3288_vpu_start_streaming(struct vb2_queue *q, unsigned int count)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(q->drv_priv);

	vpu_debug_enter_t(q->type);

	v4l2_ctrl_handler_setup(&ctx->ctrl_handler);

	return 0;
}

static int rk3288_vpu_stop_streaming(struct vb2_queue *q)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(q->drv_priv);
	struct rk3288_vpu_dev *dev = ctx->dev;
	/*int aborted = 0;*/

	vpu_debug_enter_t(q->type);
	if (q->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		struct rk3288_vpu_buf *dst_buf;
		struct rk3288_vpu_buf *n;

		list_for_each_entry_safe(dst_buf, n, &ctx->dst_queue, list) {
			list_del_init(&dst_buf->list);
			ctx->dst_queue_cnt--;
		}

		ctx->dst_queue_cnt = 0;

		if (ctx->vpu_ctx.init) {
			rk3288_vpu_srv_call(dev->vpu_ops_impl, deinit,
					    &ctx->vpu_ctx);
			ctx->vpu_ctx.init = false;
		}
	}
	if (q->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		;
	}
	return 0;
}

static void rk3288_vpu_buf_queue(struct vb2_buffer *vb)
{
	struct vb2_queue *vq = vb->vb2_queue;
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(vq->drv_priv);
	struct rk3288_vpu_dev *dev = ctx->dev;
	struct rk3288_vpu_buf *vpu_buf;

	/*vpu_debug_enter(); */

	if (vq->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		struct vpu_work_decode dec_in;
		struct rk3288_vpu_buf *dst_buf;

		uint8_t *in_buf = vb2_plane_vaddr(dst_buf->b, 0);
		struct vpu_api_store_param store_param;

		vpu_buf = &ctx->src_bufs[vb->v4l2_buf.index];
		vpu_buf->flags &= ~VPU_BUF_FLAG_USED;

		store_param.data_type = vdpu_h264_dec_priv_data_type_slice_param;
		store_param.mode = ctx->codec_mode;
		store_param.param = in_buf;
		rk3288_vpu_srv_call(dev->vpu_ops_impl,
				    send_cmd,
				    &ctx->vpu_ctx,
				    VPU_API_STORE_CODEC_PARAM,
				    &store_param, NULL);

		dec_in.out_info.inbuf_index = vb->v4l2_buf.index;
		dec_in.out_info.time_id = vpu_buf->b->v4l2_buf.timestamp;

		/* TODO, wait for output buffer ready event */
		tsem_timed_down(&ctx->dst_queue_sem, 1000);

		if (!list_empty(&ctx->dst_queue)) {
			dst_buf = list_entry(ctx->dst_queue.next, struct rk3288_vpu_buf, list);
			list_del_init(&dst_buf->list);
			ctx->dst_queue_cnt--;
		} else {
			vpu_err("empty destination buffer queue\n");
			return;
		}
		dec_in.out_info.outbuf_index = dst_buf->b->v4l2_buf.index;

		store_param.data_type = vdpu_h264_dec_priv_data_type_pic_queue;
		store_param.param = ctx->addr_pair;
		rk3288_vpu_srv_call(dev->vpu_ops_impl,
				    send_cmd,
				    &ctx->vpu_ctx,
				    VPU_API_STORE_CODEC_PARAM,
				    &store_param, NULL);

		rk3288_vpu_srv_call(dev->vpu_ops_impl,
				    send_cmd,
				    &ctx->vpu_ctx,
				    VPU_API_GET_REGS,
				    NULL, &dec_in.regs);

		rk3288_vpu_srv_call(dev->vpu_ops_impl, send_work, &ctx->vpu_ctx, &dec_in);
	} else if (vq->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		vpu_buf = &ctx->dst_bufs[vb->v4l2_buf.index];
		vpu_buf->flags &= ~VPU_BUF_FLAG_USED;

		list_add_tail(&vpu_buf->list, &ctx->dst_queue);
		ctx->dst_queue_cnt++;
		tsem_up(&ctx->dst_queue_sem);
	} else {
		vpu_err("Unsupported buffer type (%d)\n", vq->type);
	}

	/*vpu_debug_leave(); */
}

static struct vb2_ops rk3288_vpu_dec_qops = {
	.queue_setup = rk3288_vpu_queue_setup,
	.wait_prepare = rk3288_vpu_unlock,
	.wait_finish = rk3288_vpu_lock,
	.buf_init = rk3288_vpu_buf_init,
	.start_streaming = rk3288_vpu_start_streaming,
	.stop_streaming = rk3288_vpu_stop_streaming,
	.buf_queue = rk3288_vpu_buf_queue,
};

struct vb2_ops *get_dec_queue_ops(void)
{
	return &rk3288_vpu_dec_qops;
}

const struct v4l2_ioctl_ops *get_dec_v4l2_ioctl_ops(void)
{
	return &rk3288_vpu_dec_ioctl_ops;
}

#define IS_PRIV(x)	\
	((V4L2_CTRL_ID2CLASS(x) == V4L2_CTRL_CLASS_MPEG) && \
	 V4L2_CTRL_DRIVER_PRIV(x))

int rk3288_vpu_dec_ctrls_setup(struct rk3288_vpu_ctx *ctx)
{
	struct v4l2_ctrl_config cfg;
	int i;

	vpu_debug_enter();

	v4l2_ctrl_handler_init(&ctx->ctrl_handler, NUM_CTRLS);
	if (ctx->ctrl_handler.error) {
		vpu_err("v4l2_ctrl_handler_init failed\n");
		return ctx->ctrl_handler.error;
	}

	for (i = 0; i < NUM_CTRLS; i++) {
		if (IS_PRIV(controls[i].id)) {
			memset(&cfg, 0, sizeof(struct v4l2_ctrl_config));
			cfg.ops = &rk3288_vpu_dec_ctrl_ops;
			cfg.id = controls[i].id;
			cfg.min = controls[i].minimum;
			cfg.max = controls[i].maximum;
			cfg.def = controls[i].default_value;
			cfg.name = controls[i].name;
			cfg.type = controls[i].type;

			cfg.step = controls[i].step;
			cfg.menu_skip_mask = 0;

			ctx->ctrls[i] =
			    v4l2_ctrl_new_custom(&ctx->ctrl_handler,
						 &cfg, NULL);
		} else {
			ctx->ctrls[i] =
			    v4l2_ctrl_new_std(&ctx->ctrl_handler,
					      &rk3288_vpu_dec_ctrl_ops,
					      controls[i].id,
					      controls[i].minimum,
					      controls[i].maximum,
					      controls[i].step,
					      controls[i].
					      default_value);
		}
		if (ctx->ctrl_handler.error) {
			vpu_err("Adding control (%d) failed\n", i);
			return ctx->ctrl_handler.error;
		}
		if (controls[i].is_volatile && ctx->ctrls[i])
			ctx->ctrls[i]->flags |= V4L2_CTRL_FLAG_VOLATILE;
	}

	for (i = 0; i < ARRAY_SIZE(h264_dec_controls); ++i) {
		v4l2_ctrl_new_custom(&ctx->ctrl_handler, &h264_dec_controls[i],
					NULL);
	}
	if (ctx->ctrl_handler.error) {
		vpu_err("Failed registering H264 decode controls\n");
		return ctx->ctrl_handler.error;
	}

	return 0;
}

void rk3288_vpu_dec_ctrls_delete(struct rk3288_vpu_ctx *ctx)
{
	int i;
	vpu_debug_enter();
	v4l2_ctrl_handler_free(&ctx->ctrl_handler);
	for (i = 0; i < NUM_CTRLS; i++)
		ctx->ctrls[i] = NULL;
}

void rk3288_vpu_dec_init(struct rk3288_vpu_ctx *ctx)
{
	struct v4l2_format f;

	f.fmt.pix_mp.pixelformat = DEF_SRC_FMT_DEC;
	ctx->src_fmt = find_format(&f, VPU_FMT_DEC);

	f.fmt.pix_mp.pixelformat = DEF_DST_FMT_DEC;
	ctx->dst_fmt = find_format(&f, VPU_FMT_RAW);

	ctx->pb_count = 16;
}
