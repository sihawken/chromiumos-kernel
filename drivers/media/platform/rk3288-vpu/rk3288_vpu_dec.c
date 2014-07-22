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

#include <linux/clk.h>
#include <linux/interrupt.h>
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
#include "rk3288_vpu_debug.h"
#include "rk3288_vpu_dec.h"

#define DEF_SRC_FMT_DEC	V4L2_PIX_FMT_H264
#define DEF_DST_FMT_DEC	V4L2_PIX_FMT_NV12

static char *fmt2str(int fmt, char *str)
{
	char a = fmt & 0xFF;
	char b = (fmt >> 8) & 0xFF;
	char c = (fmt >> 16) & 0xFF;
	char d = (fmt >> 24) & 0xFF;

	sprintf(str, "%c%c%c%c", a, b, c, d);

	return str;
}

static char *state2str(enum rk3288_mfc_inst_state state)
{
	switch (state) {
	case MFCINST_INIT:
		return "MFCINST_INIT";
	case MFCINST_GOT_INST:
		return "MFCINST_GOT_INST";
	case MFCINST_HEAD_PARSED:
		return "MFCINST_HEAD_PARSED";
	case MFCINST_RUNNING:
		return "MFCINST_RUNNING";
	case MFCINST_FINISHING:
		return "MFCINST_FINISHING";
	case MFCINST_FINISHED:
		return "MFCINST_FINISHED";
	case MFCINST_ERROR:
		return "MFCINST_ERROR";
	case MFCINST_ABORT:
		return "MFCINST_ABORT";
	case MFCINST_FLUSH:
		return "MFCINST_FLUSH";
	default:
		return "UNKNOWN";
	}
}

static struct rk3288_vpu_fmt formats[] = {
	{
	 .name = "4:2:0 2 Planes Y/CbCr",
	 .fourcc = V4L2_PIX_FMT_NV12,
	 .codec_mode = RK3288_MFC_CODEC_NONE,
	 .type = MFC_FMT_RAW,
	 .num_planes = 1,
	 },
	{
	 .name = "H264 Encoded Stream",
	 .fourcc = V4L2_PIX_FMT_H264,
	 .codec_mode = RK3288_MFC_CODEC_H264_DEC,
	 .type = MFC_FMT_DEC,
	 .num_planes = 1,
	 },
	{
	 .name = "VP8 Encoded Stream",
	 .fourcc = V4L2_PIX_FMT_VP8,
	 .codec_mode = RK3288_MFC_CODEC_VP8_DEC,
	 .type = MFC_FMT_DEC,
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

static struct mfc_control controls[] = {
	{
	 .id = V4L2_CID_MPEG_MFC51_VIDEO_DECODER_H264_DISPLAY_DELAY,
	 .type = V4L2_CTRL_TYPE_INTEGER,
	 .name = "H264 Display Delay",
	 .minimum = 0,
	 .maximum = 16383,
	 .step = 1,
	 .default_value = 0,
	 },
	{
	 .id = V4L2_CID_MPEG_MFC51_VIDEO_DECODER_H264_DISPLAY_DELAY_ENABLE,
	 .type = V4L2_CTRL_TYPE_BOOLEAN,
	 .name = "H264 Display Delay Enable",
	 .minimum = 0,
	 .maximum = 1,
	 .step = 1,
	 .default_value = 0,
	 },
	{
	 .id = V4L2_CID_MPEG_VIDEO_DECODER_MPEG4_DEBLOCK_FILTER,
	 .type = V4L2_CTRL_TYPE_BOOLEAN,
	 .name = "Mpeg4 Loop Filter Enable",
	 .minimum = 0,
	 .maximum = 1,
	 .step = 1,
	 .default_value = 0,
	 },
	{
	 .id = V4L2_CID_MPEG_VIDEO_DECODER_SLICE_INTERFACE,
	 .type = V4L2_CTRL_TYPE_BOOLEAN,
	 .name = "Slice Interface Enable",
	 .minimum = 0,
	 .maximum = 1,
	 .step = 1,
	 .default_value = 0,
	 },
	{
	 .id = V4L2_CID_MIN_BUFFERS_FOR_CAPTURE,
	 .type = V4L2_CTRL_TYPE_INTEGER,
	 .name = "Minimum number of cap bufs",
	 .minimum = 1,
	 .maximum = 32,
	 .step = 1,
	 .default_value = 1,
	 .is_volatile = 1,
	 },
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
		if (out && formats[i].type != MFC_FMT_DEC)
			continue;
		else if (!out && formats[i].type != MFC_FMT_RAW)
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
	if (f->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE &&
	    (ctx->state < MFCINST_HEAD_PARSED)) {
		/* video output info haven't be acquired */
		vpu_err("invalidate state\n");
		return -EINVAL;
	}

	vpu_debug(4, "f->type %d, ctx->state %d\n", f->type, ctx->state);

	if (f->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE &&
	    ctx->state >= MFCINST_HEAD_PARSED && ctx->state < MFCINST_ABORT) {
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
		fmt = find_format(f, MFC_FMT_DEC);
		if (!fmt) {
			vpu_err("Unsupported format for source.\n");
			return -EINVAL;
		}
	} else if (f->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		fmt = find_format(f, MFC_FMT_RAW);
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
		fmt = find_format(f, MFC_FMT_RAW);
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
	fmt = find_format(f, MFC_FMT_DEC);
	if (!fmt || fmt->codec_mode == RK3288_MFC_CODEC_NONE) {
		vpu_err("Unknown codec\n");
		ret = -EINVAL;
		goto out;
	}

	ctx->src_fmt = fmt;
	ctx->codec_mode = fmt->codec_mode;
	vpu_debug(2, "The codec number is: %d, num planes %d\n",
		  ctx->codec_mode, ctx->src_fmt->num_planes);
	pix_mp->height = 0;
	pix_mp->width = 0;
	if (pix_mp->plane_fmt[0].sizeimage)
		ctx->dec_src_buf_size = pix_mp->plane_fmt[0].sizeimage;
	else
		pix_mp->plane_fmt[0].sizeimage
		    = ctx->dec_src_buf_size = 1 << 20;
	pix_mp->plane_fmt[0].bytesperline = 0;

	/* source format had been set, Instance initialized */
	vpu_debug(0, "\nset state MFCINST_INIT from %s\n",
		  state2str(ctx->state));
	ctx->state = MFCINST_INIT;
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
		/* Can only request buffers after an instance
		   has been opened. */
		if (ctx->state == MFCINST_INIT) {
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
		}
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
	int i;

	vpu_debug_enter_t(buf->type);

	if (buf->memory != V4L2_MEMORY_MMAP) {
		vpu_err("Only mmaped buffers can be used\n");
		return -EINVAL;
	}
	vpu_debug(2, "State: %d, buf->type: %d\n", ctx->state, buf->type);
	if (ctx->state == MFCINST_INIT &&
	    buf->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		ret = vb2_querybuf(&ctx->vq_src, buf);
	} else if (ctx->state == MFCINST_RUNNING &&
		   buf->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		ret = vb2_querybuf(&ctx->vq_dst, buf);
		for (i = 0; i < buf->length; i++)
			buf->m.planes[i].m.mem_offset += DST_QUEUE_OFF_BASE;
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

	if (ctx->state == MFCINST_ERROR) {
		vpu_err("Call on QBUF after unrecoverable error\n");
		return -EIO;
	}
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
	const struct v4l2_event ev = {
		.type = V4L2_EVENT_EOS
	};
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	int ret;

	/*vpu_debug_enter(); */

	if (ctx->state == MFCINST_ERROR) {
		vpu_err("Call on DQBUF after unrecoverable error\n");
		return -EIO;
	}
	if (buf->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		ret = vb2_dqbuf(&ctx->vq_src, buf, file->f_flags & O_NONBLOCK);
	} else if (buf->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		ret = vb2_dqbuf(&ctx->vq_dst, buf, file->f_flags & O_NONBLOCK);
		if (ret == 0 && ctx->state == MFCINST_FINISHED &&
		    list_empty(&ctx->vq_dst.done_list))
			v4l2_event_queue_fh(&ctx->fh, &ev);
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
	struct vb2_buffer *vb = NULL;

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

		vb = ctx->vq_dst.bufs[eb->index];
		vb->v4l2_planes[0].m.fd = eb->fd;
		ret = ctx->pool->commit_hdl(ctx->pool, eb->fd,
					    ctx->luma_size + ctx->chroma_size +
					    ctx->mv_size);

		return ret;
	}

	vpu_err("return INVALD\n");
	return -EINVAL;
}

static int rk3288_mfc_dec_work_done(enum VPU_WORK_DONE_TYPE done_type,
				    void *output)
{
	/*vpu_debug_enter(); */

	switch (done_type) {
	case VPU_WORK_DONE_TYPE_INPUT_EX:
		{
			struct vpu_work_done_input_ex *ex
			    = (struct vpu_work_done_input_ex *)output;
			struct vb2_buffer *vb = (struct vb2_buffer *)ex->priv;

			vb2_buffer_done(vb, VB2_BUF_STATE_DONE);
		}
		break;
	case VPU_WORK_DONE_TYPE_PIC_OUT:
		{
			struct vpu_work_done_pic_out *pic
			    = (struct vpu_work_done_pic_out *)output;
			struct rk3288_vpu_ctx *ctx =
			    (struct rk3288_vpu_ctx *)pic->priv;
			struct rk3288_vpu_buf *dst_buf;
			struct VPU_FRAME *frm = pic->frm;

			struct rk3288_vpu_buf *n;
			struct rk3288_vpu_time_elem *time_elem = NULL;
			bool co = false;

			if (frm == NULL)
				return 0;

			vpu_debug(4, "output fd = %d ref %d\n",
				  vpu_mem_get_fd(&frm->vpumem),
				  vpu_mem_get_ref(&frm->vpumem));

			list_for_each_entry_safe(dst_buf, n,
						 &ctx->dst_queue,
						 list) {
				vpu_debug(4, "mfc_buf fd = %d\n",
					  dst_buf->b->v4l2_planes[0].m.
					  fd);
				if (dst_buf->b->v4l2_planes[0].m.fd ==
				    vpu_mem_get_fd(&frm->vpumem)) {
					list_del_init(&dst_buf->list);
					ctx->dst_queue_cnt--;

					dst_buf->priv = frm;
					dst_buf->b->v4l2_planes[0].
					    bytesused =
					    ctx->luma_size +
					    ctx->chroma_size;

					if (!list_empty
					    (&ctx->src_queue)) {
						time_elem =
						    list_entry
							(ctx->
							 src_queue.
							 next,
							 struct
							 rk3288_vpu_time_elem,
							 list);

						dst_buf->b->v4l2_buf.
						    timecode =
						    time_elem->timecode;
						dst_buf->b->v4l2_buf.
						    timestamp =
						    time_elem->
						    timestamp;

						list_del_init
						    (&time_elem->list);
						ctx->src_queue_cnt--;

						kfree(time_elem);
					} else {
						vpu_err("time elem exhause\n");
					}
					co = true;
					vb2_buffer_done
					    (dst_buf->b,
					     VB2_BUF_STATE_DONE);
					break;
				}

				if (!co) {
					vpu_mem_link(&frm->vpumem);
					vpu_free_linear(&frm->vpumem);
					kfree(frm);
				}
			}
		}
		break;
	default:
		vpu_err("unknown work done type %d\n", done_type);
	}

	/*vpu_debug_leave(); */

	return 0;
}

/* Stream on */
static int vidioc_streamon(struct file *file, void *priv,
			   enum v4l2_buf_type type)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	struct rk3288_vpu_dev *dev = ctx->dev;
	int ret = -EINVAL;
	char str[5];

	vpu_debug_enter_t(type);

	if (type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		if (ctx->vpu_ctx == NULL) {
			enum VPU_WORK_TYPE work_type = VIDEO_WORK_TYPE_INVAL;
			struct vpu_init_work_param_decoder dec_param;

			ctx->dst_bufs_cnt = 0;
			ctx->src_bufs_cnt = 0;
			ctx->capture_state = QUEUE_FREE;
			ctx->output_state = QUEUE_FREE;

			if (ctx->src_fmt->fourcc == V4L2_PIX_FMT_H264)
				work_type = VIDEO_WORK_TYPE_H264_DEC;
			else if (ctx->src_fmt->fourcc == V4L2_PIX_FMT_VP8)
				work_type = VIDEO_WORK_TYPE_VP8_DEC;
			else
				vpu_err("not realized, fmt %s\n",
					fmt2str(ctx->src_fmt->fourcc, str));

			if (work_type == VIDEO_WORK_TYPE_INVAL)
				return -EINVAL;

			dec_param.priv = (void *)ctx;
			ret = rk3288_vpu_srv_call(dev->vpu_ops_impl,
						  init, work_type,
						  rk3288_mfc_dec_work_done,
						  (void *)&dec_param);
			if (IS_ERR(ERR_PTR(ret))) {
				vpu_err("init vpu work queue failed\n");
				return ret;
			}

			ctx->vpu_ctx = dec_param.vpu_ctx;

			ret = rk3288_vpu_srv_call(dev->vpu_ops_impl, send_cmd,
						  ctx->vpu_ctx,
						  VPU_API_SET_VPUMEM_CONTEXT,
						  ctx->pool, NULL);
			if (ret < 0) {
				vpu_err("set vpu memory context failed\n");
				return -EINVAL;
			}

			vpu_debug(0, "\nset state MFCINST_GOT_INST from %s\n",
				  state2str(ctx->state));
			ctx->state = MFCINST_GOT_INST;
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
static int rk3288_mfc_dec_s_ctrl(struct v4l2_ctrl *ctrl)
{
	struct rk3288_vpu_ctx *ctx = ctrl_to_ctx(ctrl);

	vpu_debug_enter();

	switch (ctrl->id) {
	case V4L2_CID_MPEG_MFC51_VIDEO_DECODER_H264_DISPLAY_DELAY:
		ctx->display_delay = ctrl->val;
		break;
	case V4L2_CID_MPEG_MFC51_VIDEO_DECODER_H264_DISPLAY_DELAY_ENABLE:
		ctx->display_delay_enable = ctrl->val;
		break;
	case V4L2_CID_MPEG_VIDEO_DECODER_MPEG4_DEBLOCK_FILTER:
		ctx->loop_filter_mpeg4 = ctrl->val;
		break;
	case V4L2_CID_MPEG_VIDEO_DECODER_SLICE_INTERFACE:
		ctx->slice_interface = ctrl->val;
		break;
	default:
		vpu_err("Invalid control 0x%08x\n", ctrl->id);
		return -EINVAL;
	}

	vpu_debug_leave();

	return 0;
}

static int rk3288_mfc_dec_g_v_ctrl(struct v4l2_ctrl *ctrl)
{
	struct rk3288_vpu_ctx *ctx = ctrl_to_ctx(ctrl);
	struct rk3288_vpu_dev *dev = ctx->dev;

	vpu_debug_enter();

	switch (ctrl->id) {
	case V4L2_CID_MIN_BUFFERS_FOR_CAPTURE:
		if (ctx->state >= MFCINST_HEAD_PARSED &&
		    ctx->state < MFCINST_ABORT) {
			ctrl->val = ctx->pb_count;
			break;
		} else if (ctx->state != MFCINST_INIT) {
			v4l2_err(&dev->v4l2_dev, "Decoding not initialised\n");
			return -EINVAL;
		}
		/* Should wait for the header to be parsed */
		/*s5p_mfc_clean_ctx_int_flags(ctx);
		   s5p_mfc_wait_for_done_ctx(ctx,
		   S5P_MFC_R2H_CMD_SEQ_DONE_RET, 0);
		   if (ctx->state >= MFCINST_HEAD_PARSED &&
		   ctx->state < MFCINST_ABORT) {
		   ctrl->val = ctx->pb_count;
		   } else {
		   v4l2_err(&dev->v4l2_dev, "Decoding not initialised\n");
		   return -EINVAL;
		   } */
		ctrl->val = ctx->pb_count;
		break;
	}

	vpu_debug_leave();

	return 0;
}

static const struct v4l2_ctrl_ops rk3288_mfc_dec_ctrl_ops = {
	.s_ctrl = rk3288_mfc_dec_s_ctrl,
	.g_volatile_ctrl = rk3288_mfc_dec_g_v_ctrl,
};

/* Get cropping information */
static int vidioc_g_crop(struct file *file, void *priv, struct v4l2_crop *cr)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);

	vpu_debug_enter();

	if (ctx->state != MFCINST_HEAD_PARSED &&
	    ctx->state != MFCINST_RUNNING &&
	    ctx->state != MFCINST_FINISHING &&
	    ctx->state != MFCINST_FINISHED) {
		vpu_err("Cannont set crop\n");
		return -EINVAL;
	}

	cr->c.left = 0;
	cr->c.top = 0;
	cr->c.width = ctx->img_width;
	cr->c.height = ctx->img_height;
	vpu_debug(2, "Cropping info: w=%d h=%d fw=%d fh=%d\n",
		  cr->c.width, cr->c.height, ctx->buf_width,
		  ctx->buf_height);

	return 0;
}

int vidioc_decoder_cmd(struct file *file, void *priv,
		       struct v4l2_decoder_cmd *cmd)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	/*struct rk3288_vpu_dev *dev = ctx->dev; */
	struct rk3288_vpu_buf *buf;
	/*unsigned long flags; */

	vpu_debug_enter();

	switch (cmd->cmd) {
	case V4L2_ENC_CMD_STOP:
		if (cmd->flags != 0)
			return -EINVAL;

		if (!ctx->vq_src.streaming)
			return -EINVAL;

		if (list_empty(&ctx->src_queue)) {
			vpu_err("EOS: empty src queue, ");
			vpu_err("entering finishing state");
			ctx->state = MFCINST_FINISHING;
		} else {
			vpu_err("EOS: marking last buffer of stream");
			buf = list_entry(ctx->src_queue.prev,
					 struct rk3288_vpu_buf, list);
			if (buf->flags & MFC_BUF_FLAG_USED)
				ctx->state = MFCINST_FINISHING;
			else
				buf->flags |= MFC_BUF_FLAG_EOS;
		}
		break;
	default:
		return -EINVAL;
	}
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
	if (ctx->state == MFCINST_INIT &&
	    vq->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		/* A single plane is required for input */
		*plane_count = 1;
		if (*buf_count < 1)
			*buf_count = 1;
		if (*buf_count > MFC_MAX_BUFFERS)
			*buf_count = MFC_MAX_BUFFERS;
		/* Video capture for decoding (destination)
		 * this can be set after the header was parsed */
	} else if (ctx->state == MFCINST_HEAD_PARSED &&
		   vq->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		/* Output plane count is 1 - for Y and CbCr */
		*plane_count = 1;
		/* Setup buffer count */
		if (*buf_count < ctx->pb_count)
			*buf_count = ctx->pb_count;
		if (*buf_count > ctx->pb_count + MFC_MAX_EXTRA_DPB)
			*buf_count = ctx->pb_count + MFC_MAX_EXTRA_DPB;
		if (*buf_count > MFC_MAX_BUFFERS)
			*buf_count = MFC_MAX_BUFFERS;
	} else {
		vpu_err("State seems invalid. State = %d, vq->type = %d\n",
			ctx->state, vq->type);
		return -EINVAL;
	}
	vpu_debug(2, "Buffer count=%d, plane count=%d\n",
		  *buf_count, *plane_count);
	if (ctx->state == MFCINST_HEAD_PARSED &&
	    vq->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		psize[0] = ctx->luma_size + ctx->chroma_size + ctx->mv_size;

		vpu_debug(2, "luma_size %d, chroma_size %d\n",
			  ctx->luma_size, ctx->chroma_size);

		allocators[0] = ctx->dev->alloc_ctx;

	} else if (vq->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE &&
		   ctx->state == MFCINST_INIT) {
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
		vpu_err("s5p_mfc_buf_init: unknown queue type\n");
		return -EINVAL;
	}
	return 0;
}

static int rk3288_vpu_start_streaming(struct vb2_queue *q, unsigned int count)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(q->drv_priv);

	vpu_debug_enter_t(q->type);

	v4l2_ctrl_handler_setup(&ctx->ctrl_handler);
	if (ctx->state == MFCINST_FINISHING || ctx->state == MFCINST_FINISHED) {
		vpu_debug(0, "\nset state MFCINST_RUNNING from %s\n",
			  state2str(ctx->state));
		ctx->state = MFCINST_RUNNING;
	}

	if (q->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		vpu_debug(0, "\nset state MFCINST_RUNNING from %s\n",
			  state2str(ctx->state));
		ctx->state = MFCINST_RUNNING;
	}

	return 0;
}

static int rk3288_vpu_stop_streaming(struct vb2_queue *q)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(q->drv_priv);
	struct rk3288_vpu_dev *dev = ctx->dev;
	int aborted = 0;

	vpu_debug_enter_t(q->type);

	if (ctx->state == MFCINST_FINISHING || ctx->state == MFCINST_RUNNING) {
		vpu_debug(0, "\nset state MFCINST_ABORT from %s\n",
			  state2str(ctx->state));
		ctx->state = MFCINST_ABORT;

		if (ctx->vpu_ctx) {
			rk3288_vpu_srv_call(dev->vpu_ops_impl, finish_work,
					    ctx->vpu_ctx);
		}

		aborted = 1;
	}
	if (q->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		struct rk3288_vpu_buf *dst_buf;
		struct rk3288_vpu_buf *n;
		int i;

		for (i = 0; i < ctx->dst_bufs_cnt; i++) {
			dst_buf = &ctx->dst_bufs[i];

			if (dst_buf->priv != NULL) {
				struct VPU_FRAME *frm = dst_buf->priv;
				vpu_free_linear(&frm->vpumem);
				kfree(frm);
				dst_buf->priv = NULL;
			}
		}

		list_for_each_entry_safe(dst_buf, n, &ctx->dst_queue, list) {
			list_del_init(&dst_buf->list);
			ctx->dst_queue_cnt--;
		}

		ctx->dst_queue_cnt = 0;

		if (ctx->vpu_ctx) {
			rk3288_vpu_srv_call(dev->vpu_ops_impl, deinit,
					    ctx->vpu_ctx);
			ctx->vpu_ctx = NULL;
		}

		vpu_debug(0, "\nset state MFCINST_FLUSH from %s\n",
			  state2str(ctx->state));
		ctx->state = MFCINST_FLUSH;
	}
	if (q->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		struct rk3288_vpu_time_elem *time_elem;
		struct rk3288_vpu_time_elem *n;

		list_for_each_entry_safe(time_elem, n, &ctx->src_queue, list) {
			kfree(time_elem);
			list_del_init(&time_elem->list);
			ctx->src_queue_cnt--;
		}
	}

	if (aborted) {
		vpu_debug(0, "\nset state MFCINST_RUNNING from %s\n",
			  state2str(ctx->state));
		ctx->state = MFCINST_FINISHED;
	}
	return 0;
}

static void rk3288_vpu_buf_queue(struct vb2_buffer *vb)
{
	struct vb2_queue *vq = vb->vb2_queue;
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(vq->drv_priv);
	struct rk3288_vpu_dev *dev = ctx->dev;
	struct rk3288_vpu_buf *mfc_buf;

	/*vpu_debug_enter(); */

	if (vq->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		u8 *tmp = NULL;
		int i = 0;

		mfc_buf = &ctx->src_bufs[vb->v4l2_buf.index];
		mfc_buf->flags &= ~MFC_BUF_FLAG_USED;

		tmp = vb2_plane_vaddr(mfc_buf->b, 0);

		if (ctx->src_fmt->fourcc == V4L2_PIX_FMT_H264) {
			while (tmp[i] != 1 && i < 4)
				i++;

			if (tmp[i] != 1) {
				vpu_err("invalidate nal\n");
				return;
			}
		}

		if (ctx->src_fmt->fourcc != V4L2_PIX_FMT_H264 ||
		    (tmp[i + 1] & 0x1F) == 5 || (tmp[i + 1] & 0x1F) == 1) {
			struct rk3288_vpu_time_elem *time_elem
			    = kzalloc(sizeof(struct rk3288_vpu_time_elem),
				      GFP_KERNEL);
			if (time_elem == NULL) {
				vpu_err("allocate time element failed\n");
				return;
			}

			time_elem->timecode = mfc_buf->b->v4l2_buf.timecode;
			time_elem->timestamp = mfc_buf->b->v4l2_buf.timestamp;

			list_add_tail(&time_elem->list, &ctx->src_queue);
			ctx->src_queue_cnt++;
		}

		/*list_add_tail(&mfc_buf->list, &ctx->src_queue);
		   ctx->src_queue_cnt++; */

		if (ctx->state == MFCINST_GOT_INST) {
			struct vpu_api_dec_parse_hdr_out info;
			struct vpu_api_dec_parse_hdr_in param;
			u8 *inbuf = NULL;
			int ret = 0;

			vpu_debug(0, "in\n");

			inbuf = vb2_plane_vaddr(mfc_buf->b, 0);

			param.hdr = inbuf;
			param.len = mfc_buf->b->v4l2_planes[0].bytesused;

			ret = rk3288_vpu_srv_call(dev->vpu_ops_impl, send_cmd,
						  ctx->vpu_ctx,
						  VPU_API_DEC_PARSE_HDR, &param,
						  &info);

			if (ret < 0) {
				/* skip this buffer */
				vb2_buffer_done(vb, VB2_BUF_STATE_DONE);
				return;
			}

			vpu_debug(4, "info (%d x %d), dpb %d\n",
				  info.width, info.height, info.dpb_size);

			ctx->img_width = info.width;
			ctx->img_height = info.height;

			ctx->pb_count = info.dpb_size + 5;

			ctx->buf_width = (ctx->img_width + 15) & (~15);
			ctx->buf_height = (ctx->img_height + 15) & (~15);

			ctx->luma_size = ctx->buf_width * ctx->buf_height;
			ctx->chroma_size = ctx->buf_width * ctx->buf_height / 2;
			ctx->mv_size = ctx->buf_width * ctx->buf_height / 2;

			if (ctx->img_width != 0 || ctx->img_height != 0) {
				vpu_debug(0,
					  "\nset state MFCINST_HEAD_PARSED from %s\n",
					  state2str(ctx->state));
				ctx->state = MFCINST_HEAD_PARSED;
			}
		}

		if (ctx->state >= MFCINST_HEAD_PARSED) {
			u8 *inbuf = NULL;
			struct timeval *tv = &mfc_buf->b->v4l2_buf.timestamp;
			uint32_t time_id = tv->tv_sec * 1000
			    + tv->tv_usec / 1000;

			struct vpu_work_decode dec_in;

			inbuf = vb2_plane_vaddr(mfc_buf->b, 0);

			dec_in.input.cookie.strm = inbuf;
			dec_in.input.len = mfc_buf->b->v4l2_planes[0].bytesused;
			dec_in.input.time_id = time_id;
			dec_in.priv_in = mfc_buf->b;

			if (mfc_buf->b->v4l2_planes[0].bytesused > 0)
				rk3288_vpu_srv_call(dev->vpu_ops_impl,
						    send_work, ctx->vpu_ctx,
						    &dec_in);
			else
				vb2_buffer_done(vb, VB2_BUF_STATE_DONE);
		}
	} else if (vq->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		mfc_buf = &ctx->dst_bufs[vb->v4l2_buf.index];
		mfc_buf->flags &= ~MFC_BUF_FLAG_USED;

		if (mfc_buf->priv != NULL) {
			struct VPU_FRAME *frm = mfc_buf->priv;
			vpu_free_linear(&frm->vpumem);
			kfree(frm);
			mfc_buf->priv = NULL;
		}

		list_add_tail(&mfc_buf->list, &ctx->dst_queue);
		ctx->dst_queue_cnt++;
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

#define IS_MFC51_PRIV(x)	\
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
		if (IS_MFC51_PRIV(controls[i].id)) {
			memset(&cfg, 0, sizeof(struct v4l2_ctrl_config));
			cfg.ops = &rk3288_mfc_dec_ctrl_ops;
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
					      &rk3288_mfc_dec_ctrl_ops,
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
	ctx->src_fmt = find_format(&f, MFC_FMT_DEC);

	f.fmt.pix_mp.pixelformat = DEF_DST_FMT_DEC;
	ctx->dst_fmt = find_format(&f, MFC_FMT_RAW);

	ctx->pb_count = 16;
}
