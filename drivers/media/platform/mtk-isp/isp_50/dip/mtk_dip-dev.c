// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Frederic Chen <frederic.chen@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/dma-mapping.h>
#include <linux/platform_device.h>
#include <media/videobuf2-dma-contig.h>
#include <media/v4l2-event.h>
#include "mtk_dip-dev.h"
#include "mtk_dip-smem.h"
#include "mtk-mdp3-regs.h"
#include "mtk-img-ipi.h"

enum {
	mtk_dip_pixel_mode_default = 0,
	mtk_dip_pixel_mode_1, /* 1 pixel mode */
	mtk_dip_pixel_mode_2, /* 2 pixel mode */
	mtk_dip_pixel_mode_4, /* 4 pixel mode */
	pixel_mode_num,
};

int mtk_dip_pipe_init(struct mtk_dip_pipe *dip_pipe,
		      struct mtk_dip_dev *dip_dev,
		      const struct mtk_dip_pipe_desc *setting,
		      struct media_device *media_dev,
		      struct v4l2_device *v4l2_dev,
		      struct mtk_dip_smem_dev *smem_alloc_dev)
{
	int ret, i, count;

	dip_pipe->dip_dev = dip_dev;
	dip_pipe->desc = setting;
	dip_pipe->smem_alloc_dev = smem_alloc_dev;

	atomic_set(&dip_pipe->pipe_job_sequence, 0);
	INIT_LIST_HEAD(&dip_pipe->pipe_job_running_list);
	INIT_LIST_HEAD(&dip_pipe->pipe_job_pending_list);
	spin_lock_init(&dip_pipe->job_lock);
	mutex_init(&dip_pipe->lock);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev, "init pipe(%s,%d)\n",
		dip_pipe->desc->name,
		dip_pipe->desc->id);

	dip_pipe->num_nodes = MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM;
	count = 0;
	for (i = 0; i < MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM; i++) {
		dip_pipe->nodes[i].desc =
			&dip_pipe->desc->output_queue_descs[i];
		dip_pipe->nodes[i].flags =
			dip_pipe->nodes[i].desc->flags;
		atomic_set(&dip_pipe->nodes[i].sequence, 0);
		spin_lock_init(&dip_pipe->nodes[i].buf_list_lock);
		INIT_LIST_HEAD(&dip_pipe->nodes[i].buf_list);

		if (dip_pipe->nodes[i].flags & MEDIA_LNK_FL_ENABLED)
			count++;

		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"%s: init node(%s,%d)\n",
			dip_pipe->desc->name,
			dip_pipe->nodes[i].desc->name, i);
	}

	for (i = MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM;
	     i < MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM; i++) {
		int cap_idx = i - MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM;

		dip_pipe->nodes[i].desc =
			&dip_pipe->desc->capture_queue_descs[cap_idx];
		dip_pipe->nodes[i].flags =
			dip_pipe->nodes[i].desc->flags;
		atomic_set(&dip_pipe->nodes[i].sequence, 0);
		spin_lock_init(&dip_pipe->nodes[i].buf_list_lock);
		INIT_LIST_HEAD(&dip_pipe->nodes[i].buf_list);

		if (dip_pipe->nodes[i].flags & MEDIA_LNK_FL_ENABLED)
			count++;
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"%s: init node(%s,%d)\n",
			dip_pipe->desc->name,
			dip_pipe->nodes[i].desc->name, i);
	}

	if (dip_pipe->desc->master >= 0 &&
	    dip_pipe->desc->master < MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM) {
		if (!(dip_pipe->nodes[dip_pipe->desc->master].flags &
		    MEDIA_LNK_FL_ENABLED))
			count++;
		dip_pipe->nodes[dip_pipe->desc->master].flags |=
			MEDIA_LNK_FL_ENABLED | MEDIA_LNK_FL_IMMUTABLE;
	}

	atomic_set(&dip_pipe->cnt_nodes_not_streaming, count);
	ret = mtk_dip_ctrl_init(dip_pipe);

	if (ret) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s: failed(%d) to initialize ctrls\n",
			dip_pipe->desc->name, ret);
		goto destroy_lock_return;
	}

	ret = mtk_dip_pipe_v4l2_register(dip_pipe, media_dev, v4l2_dev);

	if (ret) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s: failed(%d) to create V4L2 devices\n",
			dip_pipe->desc->name, ret);
		goto destroy_lock_return;
	}

	return 0;

destroy_lock_return:
	mutex_destroy(&dip_pipe->lock);
	return ret;
}

int mtk_dip_pipe_next_job_id(struct mtk_dip_pipe *dip_pipe)
{
	int global_job_id =
		atomic_inc_return(&dip_pipe->pipe_job_sequence);

	global_job_id =
		(global_job_id & 0x0000FFFF) |
		(dip_pipe->desc->id << 16);

	return global_job_id;
}

void
mtk_dip_pipe_schedule_job(struct mtk_dip_pipe *dip_pipe,
			  struct mtk_dip_pipe_job_info *pipe_job_info)
{
}

struct mtk_dip_pipe_job_info *
mtk_dip_pipe_get_running_job_info(struct mtk_dip_pipe *dip_pipe,
				  int pipe_job_id)
{
	struct mtk_dip_pipe_job_info *pipe_job_info;

	spin_lock(&dip_pipe->job_lock);
	list_for_each_entry(pipe_job_info,
			    &dip_pipe->pipe_job_running_list, list) {
		if (pipe_job_info->id == pipe_job_id) {
			spin_unlock(&dip_pipe->job_lock);
			return pipe_job_info;
		}
	}
	spin_unlock(&dip_pipe->job_lock);

	return NULL;
}

struct mtk_dip_pipe_job_info *
mtk_dip_dev_get_running_job_info(struct mtk_dip_dev *dip_dev,
				 int pipe_job_id)
{
	int pipe_id = mtk_dip_pipe_get_pipe_from_job_id(pipe_job_id);
	struct mtk_dip_pipe *dip_pipe = mtk_dip_dev_get_pipe(dip_dev, pipe_id);

	return mtk_dip_pipe_get_running_job_info(dip_pipe, pipe_job_id);
}

static int
mtk_dip_pipe_free_job_info(struct mtk_dip_pipe *dip_pipe,
			   struct mtk_dip_pipe_job_info *pipe_job_info)
{
	spin_lock(&dip_pipe->job_lock);
	list_del(&pipe_job_info->list);
	dip_pipe->num_jobs--;
	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s: num of running jobs(%d)\n",
		__func__, dip_pipe->desc->name,
		dip_pipe->num_jobs);
	spin_unlock(&dip_pipe->job_lock);

	return 0;
}

void mtk_dip_pipe_debug_job(struct mtk_dip_pipe *dip_pipe,
			    struct mtk_dip_pipe_job_info *pipe_job_info)
{
	int i;

	if (!dip_pipe || !pipe_job_info)
		return;

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s: pipe-job(%p),id(%d)\n",
		dip_pipe->desc->name,
		pipe_job_info,
		pipe_job_info->id);

	for (i = 0; i < MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM ; i++) {
		if (pipe_job_info->buf_map[i])
			dev_dbg(&dip_pipe->dip_dev->pdev->dev,
				"Node(%s,%d), buf(%p)\n",
				dip_pipe->nodes[i].desc->name, i,
				pipe_job_info->buf_map[i]);
	}
}

int mtk_dip_pipe_job_finish(struct mtk_dip_pipe *dip_pipe,
			    unsigned int pipe_job_info_id,
			    enum vb2_buffer_state vbf_state)
{
	const int pipe_id =
		mtk_dip_pipe_get_pipe_from_job_id(pipe_job_info_id);
	struct mtk_dip_pipe_job_info *job_info;
	struct mtk_dip_dev_buffer *in_buf;
	int i;

	job_info = mtk_dip_pipe_get_running_job_info(dip_pipe,
						     pipe_job_info_id);
	in_buf = job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_RAW_OUT];

	for (i = 0; i < MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM; i++) {
		struct mtk_dip_dev_buffer *dev_buf = job_info->buf_map[i];
		struct mtk_dip_video_device *node;

		if (!dev_buf)
			continue;

		if (dev_buf != in_buf)
			dev_buf->vbb.vb2_buf.timestamp =
				in_buf->vbb.vb2_buf.timestamp;

		vb2_buffer_done(&dev_buf->vbb.vb2_buf, vbf_state);

		node = mtk_dip_vbq_to_node(dev_buf->vbb.vb2_buf.vb2_queue);
		spin_lock(&node->buf_list_lock);
		list_del(&dev_buf->list);
		spin_unlock(&node->buf_list_lock);

		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: return buf, idx(%d), state(%d)\n",
				dip_pipe->desc->name, node->desc->name,
				dev_buf->vbb.vb2_buf.index, vbf_state);
	}

	mtk_dip_pipe_free_job_info(dip_pipe, job_info);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s: finish pipe-job, id(%d), vb state(%d)\n",
		__func__, dip_pipe->desc->name, pipe_id,
		pipe_job_info_id, vbf_state);

	return 0;
}

int mtk_dip_pipe_release(struct mtk_dip_pipe *dip_pipe)
{
	mtk_dip_pipe_v4l2_unregister(dip_pipe);
	v4l2_ctrl_handler_free(&dip_pipe->ctrl_handler);
	mutex_destroy(&dip_pipe->lock);

	return 0;
}

static __u32 get_pixel_byte_by_fmt(__u32 pix_fmt)
{
	switch (pix_fmt) {
	case V4L2_PIX_FMT_MTISP_B8:
	case V4L2_PIX_FMT_MTISP_F8:
		return 8;
	case V4L2_PIX_FMT_MTISP_B10:
	case V4L2_PIX_FMT_MTISP_F10:
		return 10;
	case V4L2_PIX_FMT_MTISP_B12:
	case V4L2_PIX_FMT_MTISP_F12:
		return 12;
	case V4L2_PIX_FMT_MTISP_B14:
	case V4L2_PIX_FMT_MTISP_F14:
		return 14;
	case V4L2_PIX_FMT_MTISP_U8:
	case V4L2_PIX_FMT_MTISP_U10:
	case V4L2_PIX_FMT_MTISP_U12:
	case V4L2_PIX_FMT_MTISP_U14:
		return 16;
	default:
		return 0;
	}
}

static __u32
mtk_dip_pass1_align_main_size(__u32 size, unsigned int pix_mode)
{
	switch (pix_mode) {
	case mtk_dip_pixel_mode_default:
	case mtk_dip_pixel_mode_4:
		return ALIGN(size, 8);
	case mtk_dip_pixel_mode_2:
		return ALIGN(size, 4);
	case mtk_dip_pixel_mode_1:
		return ALIGN(size, 2);
	default:
		break;
	}
	return 0;
}

static unsigned int
mtk_dip_pass1_align_pack_size(__u32 size,
			      unsigned int pix_mode,
				     __u32 fmt)
{
	switch (pix_mode) {
	case mtk_dip_pixel_mode_default:
	case mtk_dip_pixel_mode_4:
		return ALIGN(size, 16);
	case mtk_dip_pixel_mode_2:
		return ALIGN(size, 8);
	case mtk_dip_pixel_mode_1:
		if (fmt == V4L2_PIX_FMT_MTISP_F10)
			return ALIGN(size, 4);
		else
			return ALIGN(size, 8);
	default:
		return ALIGN(size, 16);
	}
	return 0;
}

static __u32
mtk_dip_pass1_cal_main_stride(__u32 width,
			      __u32 pix_fmt, __u32 pix_mode)
{
	__u32 stride;
	__u32 pixel_byte = get_pixel_byte_by_fmt(pix_fmt);

	width = ALIGN(width, 4);
	stride = ALIGN(DIV_ROUND_UP(width * pixel_byte, 8), 2);
	/* expand stride, instead of shrink width */
	stride = mtk_dip_pass1_align_main_size(stride,
					       pix_mode);

	pr_debug("main width:%d, pix_mode:%d, stride:%d\n",
		 width, pix_mode, stride);
	return stride;
}

static __u32
mtk_dip_pass1_cal_pack_stride(__u32 width,
			      __u32 pix_fmt, __u32 pix_mode)
{
	__u32 stride;
	__u32 pixel_byte = get_pixel_byte_by_fmt(pix_fmt);

	width = ALIGN(width, 4);
	stride = DIV_ROUND_UP(width * 3, 2);
	stride = DIV_ROUND_UP(stride * pixel_byte, 8);
	/* expand stride, instead of shrink width */
	stride = mtk_dip_pass1_align_pack_size(stride, pix_mode, pix_fmt);

	pr_debug("packed width:%d, pix_mode:%d, stride:%d\n",
		 width, pix_mode, stride);

	return stride;
}

void mtk_dip_set_img_fmt(struct v4l2_pix_format_mplane *mfmt_to_fill,
			 const struct mtk_dip_dev_format *dev_fmt)
{
	int i;

	mfmt_to_fill->pixelformat = dev_fmt->fmt.img.pixelformat;
	mfmt_to_fill->num_planes = dev_fmt->fmt.img.num_planes;
	mfmt_to_fill->ycbcr_enc = V4L2_YCBCR_ENC_DEFAULT;
	mfmt_to_fill->quantization = V4L2_QUANTIZATION_DEFAULT;
	mfmt_to_fill->colorspace = dev_fmt->fmt.img.colorspace;

	memset(mfmt_to_fill->reserved, 0, sizeof(mfmt_to_fill->reserved));

	pr_debug("%s: Fmt(%d),w(%d),h(%d),f(%d)\n",
		 __func__,
		 mfmt_to_fill->pixelformat,
		 mfmt_to_fill->width,
		 mfmt_to_fill->height,
		 mfmt_to_fill->field);

	for (i = 0 ; i < mfmt_to_fill->num_planes; ++i) {
		int bpl;
		int sizeimage;

		if (mfmt_to_fill->pixelformat ==
			V4L2_PIX_FMT_MTISP_B10) {
			bpl = mtk_dip_pass1_cal_main_stride
				(mfmt_to_fill->width,
				 mfmt_to_fill->pixelformat,
				 mtk_dip_pixel_mode_1);
			bpl = ALIGN(bpl, 4);
		} else if (mfmt_to_fill->pixelformat ==
			V4L2_PIX_FMT_MTISP_F10) {
			bpl = mtk_dip_pass1_cal_pack_stride
				(mfmt_to_fill->width,
				 mfmt_to_fill->pixelformat,
				 mtk_dip_pixel_mode_1);
			bpl = ALIGN(bpl, 4);

		} else {
			bpl = (mfmt_to_fill->width *
				dev_fmt->fmt.img.row_depth[i]) / 8;
		}

		sizeimage = (mfmt_to_fill->width * mfmt_to_fill->height *
			     dev_fmt->fmt.img.depth[i]) / 8;
		mfmt_to_fill->plane_fmt[i].bytesperline = bpl;
		mfmt_to_fill->plane_fmt[i].sizeimage = sizeimage;

		memset(mfmt_to_fill->plane_fmt[i].reserved,
		       0, sizeof(mfmt_to_fill->plane_fmt[i].reserved));

		pr_debug("plane(%d):bpl(%d),sizeimage(%u)\n",
			 i, bpl,
			 mfmt_to_fill->plane_fmt[i].sizeimage);
	}
}

static void set_meta_fmt(struct v4l2_meta_format *metafmt_to_fill,
			 const struct mtk_dip_dev_format *dev_fmt)
{
	metafmt_to_fill->dataformat = dev_fmt->fmt.meta.dataformat;

	if (dev_fmt->fmt.meta.max_buffer_size <= 0) {
		pr_debug("Invalid meta buf size(%u), use default(%u)\n",
			 dev_fmt->fmt.meta.max_buffer_size,
			 MTK_DIP_DEV_META_BUF_DEFAULT_SIZE);
		metafmt_to_fill->buffersize = MTK_DIP_DEV_META_BUF_DEFAULT_SIZE;
	} else {
		pr_debug("Use meta size(%u)\n",
			 dev_fmt->fmt.meta.max_buffer_size);
		metafmt_to_fill->buffersize = dev_fmt->fmt.meta.max_buffer_size;
	}
}

void mtk_dip_pipe_load_default_fmt(struct mtk_dip_pipe *dip_pipe,
				   struct mtk_dip_video_device *node,
				   struct v4l2_format *fmt_to_fill)
{
	const struct mtk_dip_dev_format *dev_fmt;
	const struct mtk_dip_video_device_desc *desc = node->desc;
	int default_fmt_idx = desc->default_fmt_idx;

	if (desc->num_fmts == 0) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: desc->num_fmts is 0, no format support list\n",
		       __func__, desc->name);
		return;
	}

	if (default_fmt_idx >= desc->num_fmts) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: invalid idx(%d), must < num_fmts(%d)\n",
			__func__, desc->name, desc->default_fmt_idx,
			desc->num_fmts);
		default_fmt_idx = 0;
	}

	dev_fmt	= &desc->fmts[default_fmt_idx];
	fmt_to_fill->type = desc->buf_type;
	if (mtk_dip_buf_is_meta(desc->buf_type)) {
		set_meta_fmt(&fmt_to_fill->fmt.meta, dev_fmt);
	} else {
		fmt_to_fill->fmt.pix_mp.width = desc->default_width;
		fmt_to_fill->fmt.pix_mp.height = desc->default_height;
		fmt_to_fill->fmt.pix_mp.field = V4L2_FIELD_NONE;

		mtk_dip_set_img_fmt(&fmt_to_fill->fmt.pix_mp, dev_fmt);
	}
}

const struct mtk_dip_dev_format*
mtk_dip_pipe_find_fmt(struct mtk_dip_pipe *dip_pipe,
		      struct mtk_dip_video_device *node,
		      u32 format)
{
	int i;
	const struct mtk_dip_dev_format *dev_fmt;
	const struct mtk_dip_video_device_desc *desc = node->desc;

	dev_dbg(&dip_pipe->dip_dev->pdev->dev, "fmt to find(%x)\n", format);

	for (i = 0; i < desc->num_fmts; i++) {
		dev_fmt = &desc->fmts[i];
		if (!mtk_dip_buf_is_meta(desc->buf_type)) {
			if (dev_fmt->fmt.img.pixelformat == format)
				return dev_fmt;
		} else {
			if (dev_fmt->fmt.meta.dataformat == format)
				return dev_fmt;
		}
	}

	return NULL;
}

static enum mdp_ycbcr_profile
map_ycbcr_prof_mplane(struct v4l2_pix_format_mplane *pix_mp,
		      u32 mdp_color)
{
	if (MDP_COLOR_IS_RGB(mdp_color))
		return MDP_YCBCR_PROFILE_FULL_BT601;

	switch (pix_mp->colorspace) {
	case V4L2_COLORSPACE_JPEG:
		return MDP_YCBCR_PROFILE_JPEG;
	case V4L2_COLORSPACE_REC709:
	case V4L2_COLORSPACE_DCI_P3:
		if (pix_mp->quantization == V4L2_QUANTIZATION_FULL_RANGE)
			return MDP_YCBCR_PROFILE_FULL_BT709;
		return MDP_YCBCR_PROFILE_BT709;
	case V4L2_COLORSPACE_BT2020:
		if (pix_mp->quantization == V4L2_QUANTIZATION_FULL_RANGE)
			return MDP_YCBCR_PROFILE_FULL_BT2020;
		return MDP_YCBCR_PROFILE_BT2020;
	}
	/* V4L2_COLORSPACE_SRGB or else */
	if (pix_mp->quantization == V4L2_QUANTIZATION_FULL_RANGE)
		return MDP_YCBCR_PROFILE_FULL_BT601;
	return MDP_YCBCR_PROFILE_BT601;
}

/* Stride that is accepted by MDP HW */
static u32 dip_mdp_fmt_get_stride(const struct mtk_dip_dev_mdp_format *fmt,
				  u32 bytesperline,
				  unsigned int plane)
{
	enum mdp_color c = fmt->mdp_color;
	u32 stride;

	stride = (bytesperline * MDP_COLOR_BITS_PER_PIXEL(c))
		/ fmt->row_depth[0];
	if (plane == 0)
		return stride;
	if (plane < MDP_COLOR_GET_PLANE_COUNT(c)) {
		if (MDP_COLOR_IS_BLOCK_MODE(c))
			stride = stride / 2;
		return stride;
	}
	return 0;
}

/* Stride that is accepted by MDP HW of format with contiguous planes */
static u32
dip_mdp_fmt_get_stride_contig(const struct mtk_dip_dev_mdp_format *fmt,
			      u32 pix_stride,
			      unsigned int plane)
{
	enum mdp_color c = fmt->mdp_color;
	u32 stride = pix_stride;

	if (plane == 0)
		return stride;
	if (plane < MDP_COLOR_GET_PLANE_COUNT(c)) {
		stride = stride >> MDP_COLOR_GET_H_SUBSAMPLE(c);
		if (MDP_COLOR_IS_UV_COPLANE(c) && !MDP_COLOR_IS_BLOCK_MODE(c))
			stride = stride * 2;
		return stride;
	}
	return 0;
}

/* Plane size that is accepted by MDP HW */
static u32
dip_mdp_fmt_get_plane_size(const struct mtk_dip_dev_mdp_format *fmt,
			   u32 stride, u32 height,
			   unsigned int plane)
{
	enum mdp_color c = fmt->mdp_color;
	u32 bytesperline;

	bytesperline = (stride * fmt->row_depth[0])
		/ MDP_COLOR_BITS_PER_PIXEL(c);
	if (plane == 0)
		return bytesperline * height;
	if (plane < MDP_COLOR_GET_PLANE_COUNT(c)) {
		height = height >> MDP_COLOR_GET_V_SUBSAMPLE(c);
		if (MDP_COLOR_IS_BLOCK_MODE(c))
			bytesperline = bytesperline * 2;
		return bytesperline * height;
	}
	return 0;
}

static int is_contig_mp_buffer(struct mtk_dip_dev_buffer *dev_buf)
{
	if (MDP_COLOR_GET_PLANE_COUNT(dev_buf->dev_fmt->fmt.img.mdp_color)
	    == 1)
		return 0;
	else
		return 1;
}

static int get_stride(struct mtk_dip_pipe *dip_pipe,
		      struct mtk_dip_dev_buffer *dev_buf,
		      int plane,
		      char *buf_name)
{
	int bpl;

	if (dev_buf->fmt.fmt.pix_mp.pixelformat ==
		V4L2_PIX_FMT_MTISP_B10) {
		bpl = mtk_dip_pass1_cal_main_stride
			(dev_buf->fmt.fmt.pix_mp.width,
			 dev_buf->fmt.fmt.pix_mp.pixelformat,
			 mtk_dip_pixel_mode_1);
		return ALIGN(bpl, 4);
	} else if (dev_buf->fmt.fmt.pix_mp.pixelformat ==
		V4L2_PIX_FMT_MTISP_F10) {
		bpl = mtk_dip_pass1_cal_pack_stride
			(dev_buf->fmt.fmt.pix_mp.width,
			 dev_buf->fmt.fmt.pix_mp.pixelformat,
			 mtk_dip_pixel_mode_1);
		return ALIGN(bpl, 4);
	} else {
		return dip_mdp_fmt_get_stride
			(&dev_buf->dev_fmt->fmt.img,
			 dev_buf->fmt.fmt.pix_mp.plane_fmt[plane].bytesperline,
			 plane);
	}
}

static int fill_ipi_img_param_mp(struct mtk_dip_pipe *dip_pipe,
				 struct img_image_buffer *b,
				 struct mtk_dip_dev_buffer *dev_buf,
				 char *buf_name)
{
	struct v4l2_pix_format_mplane *pix_mp;
	const struct mtk_dip_dev_mdp_format *mdp_fmt;
	unsigned int i;
	unsigned int total_plane_size = 0;

	if (!dev_buf->dev_fmt) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s: %s's dev format not set\n",
			__func__, buf_name);
		return -EINVAL;
	}

	pix_mp = &dev_buf->fmt.fmt.pix_mp;
	mdp_fmt = &dev_buf->dev_fmt->fmt.img;

	b->usage = dev_buf->dma_port;
	b->format.colorformat = dev_buf->dev_fmt->fmt.img.mdp_color;
	b->format.width = dev_buf->fmt.fmt.pix_mp.width;
	b->format.height = dev_buf->fmt.fmt.pix_mp.height;
	b->format.ycbcr_prof =
		map_ycbcr_prof_mplane(pix_mp,
				      dev_buf->dev_fmt->fmt.img.mdp_color);
	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s: buf(%s), IPI: w(%d),h(%d),c(0x%x)\n",
		dip_pipe->desc->name,
		buf_name,
		b->format.width,
		b->format.height,
		b->format.colorformat);

	for (i = 0; i < pix_mp->num_planes; ++i) {
		u32 stride = get_stride(dip_pipe, dev_buf, i, buf_name);

		b->format.plane_fmt[i].stride = stride;
		b->format.plane_fmt[i].size =
			dip_mdp_fmt_get_plane_size(mdp_fmt,
						   stride,
						   pix_mp->height, i);
		b->iova[i] = dev_buf->isp_daddr;
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"Non-contiguous-mp-buf:plane(%i),stride(%d),size(%d),iova(%llx)",
			i,
			b->format.plane_fmt[i].stride,
			b->format.plane_fmt[i].size,
			b->iova[i]);
		total_plane_size += b->format.plane_fmt[i].size;
	}

	if (!is_contig_mp_buffer(dev_buf)) {
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"Non-contiguous-mp-buf(%s),total-plane-size(%d),dma_port(%d)\n",
			buf_name,
			total_plane_size,
			b->usage);
		return 0;
	}

	for (; i < MDP_COLOR_GET_PLANE_COUNT(b->format.colorformat); ++i) {
		u32 stride = dip_mdp_fmt_get_stride_contig
				(mdp_fmt, b->format.plane_fmt[0].stride, i);

		b->format.plane_fmt[i].stride = stride;
		b->format.plane_fmt[i].size =
			dip_mdp_fmt_get_plane_size(mdp_fmt, stride,
						   pix_mp->height, i);
		b->iova[i] = b->iova[i - 1] + b->format.plane_fmt[i - 1].size;
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"Contiguous-mp-buf:plane(%i),stride(%d),size(%d),iova(%llx)",
			i,
			b->format.plane_fmt[i].stride,
			b->format.plane_fmt[i].size,
			b->iova[i]);
		total_plane_size += b->format.plane_fmt[i].size;
	}

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"Contiguous-mp-buf(%s),v4l2-sizeimage(%d),total-plane-size(%d)\n",
		buf_name,
		pix_mp->plane_fmt[0].sizeimage,
		total_plane_size);

	return 0;
}

static int fill_input_ipi_param(struct mtk_dip_pipe *dip_pipe,
				struct img_input *iin,
				struct mtk_dip_dev_buffer *dev_buf,
				char *buf_name)
{
	struct img_image_buffer *img = &iin->buffer;

	/* Will map the vale with V4L2 color space in the future */
	img->format.ycbcr_prof = 1;
	return fill_ipi_img_param_mp(dip_pipe, img, dev_buf,
				     buf_name);
}

static int fill_output_ipi_param(struct mtk_dip_pipe *dip_pipe,
				 struct img_output *iout,
				 struct mtk_dip_dev_buffer *dev_buf_out,
				 struct mtk_dip_dev_buffer *dev_buf_in,
				 char *buf_name)
{
	int ret;
	struct img_image_buffer *img = &iout->buffer;

	img->format.ycbcr_prof = 0;
	ret = fill_ipi_img_param_mp(dip_pipe, img, dev_buf_out,
				    buf_name);
	iout->crop.left = 0;
	iout->crop.top = 0;
	iout->crop.width = dev_buf_in->fmt.fmt.pix_mp.width;
	iout->crop.height = dev_buf_in->fmt.fmt.pix_mp.height;
	iout->crop.left_subpix = 0;
	iout->crop.top_subpix = 0;
	iout->crop.width_subpix = 0;
	iout->crop.height_subpix = 0;
	iout->rotation = dev_buf_out->rotation;

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s: buf(%s) IPI-ext:c_l(%d),c_t(%d),c_w(%d),c_h(%d)\n",
		dip_pipe->desc->name,
		buf_name,
		iout->crop.left,
		iout->crop.top,
		iout->crop.width,
		iout->crop.height);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"c_ls(%d),c_ts(%d),c_ws(%d),c_hs(%d),rot(%d)\n",
		iout->crop.left_subpix,
		iout->crop.top_subpix,
		iout->crop.width_subpix,
		iout->crop.height_subpix,
		iout->rotation);

	return ret;
}

void mtk_dip_pipe_ipi_params_config(struct mtk_dip_request *req)
{
	struct mtk_dip_pipe *dip_pipe = req->dip_pipe;
	struct platform_device *pdev = dip_pipe->dip_dev->pdev;
	struct mtk_dip_pipe_job_info *pipe_job_info = &req->job_info;
	int out_img_buf_idx;
	int in_img_buf_idx;
	struct img_ipi_frameparam *dip_param = &req->img_fparam.frameparam;
	struct mtk_dip_dev_buffer *dev_buf_in;
	struct mtk_dip_dev_buffer *dev_buf_out;
	struct mtk_dip_dev_buffer *dev_buf_tuning;
	int i = 0;
	int mdp_ids[2] = {MTK_DIP_VIDEO_NODE_ID_MDP0_CAPTURE,
			  MTK_DIP_VIDEO_NODE_ID_MDP1_CAPTURE};
	char *mdp_names[2] = {"mdp0", "mdp1"};

	dev_dbg(&pdev->dev,
		"%s:%s: pipe-job id(%d)\n",
		__func__, dip_pipe->desc->name,
		pipe_job_info->id);

	/* Fill ipi params for DIP driver */
	memset(dip_param, 0, sizeof(*dip_param));
	dip_param->index = pipe_job_info->id;
	dip_param->type = STREAM_ISP_IC;

	/* Tuning buffer */
	dev_buf_tuning =
		pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_TUNING_OUT];
	if (dev_buf_tuning) {
		dev_dbg(&pdev->dev,
			"Tuning buf queued: scp_daddr(%pad),va(%p),isp_daddr(%pad)\n",
			&dev_buf_tuning->scp_daddr,
			dev_buf_tuning->vaddr,
			&dev_buf_tuning->isp_daddr);
		dip_param->tuning_data.pa = (uint32_t)dev_buf_tuning->scp_daddr;
		dip_param->tuning_data.present = true;
		dip_param->tuning_data.iova =
			(uint32_t)dev_buf_tuning->isp_daddr;
	} else {
		dev_dbg(&pdev->dev,
			"No enqueued tuning buffer: scp_daddr(%llx),present(%llx),isp_daddr(%llx\n",
			dip_param->tuning_data.pa,
			dip_param->tuning_data.present,
			dip_param->tuning_data.iova);
	}

	in_img_buf_idx = 0;

	/* Raw-in buffer */
	dev_buf_in =
		pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_RAW_OUT];
	if (dev_buf_in) {
		struct img_input *iin = &dip_param->inputs[in_img_buf_idx];

		fill_input_ipi_param(dip_pipe, iin, dev_buf_in, "RAW");
		in_img_buf_idx++;
	}

	/* Array of MDP buffers */
	out_img_buf_idx = 0;

	for (i = 0; i < ARRAY_SIZE(mdp_ids); i++) {
		dev_buf_out =
			pipe_job_info->buf_map[mdp_ids[i]];
		if (dev_buf_out) {
			struct img_output *iout =
				&dip_param->outputs[out_img_buf_idx];

			fill_output_ipi_param(dip_pipe, iout, dev_buf_out,
					      dev_buf_in, mdp_names[i]);
			out_img_buf_idx++;
		}
	}

	dip_param->num_outputs = out_img_buf_idx;
	dip_param->num_inputs = in_img_buf_idx;
}

void mtk_dip_pipe_try_enqueue(struct mtk_dip_pipe *dip_pipe)
{
	struct mtk_dip_pipe_job_info *job_info;
	struct mtk_dip_pipe_job_info *tmp_job_info;
	struct list_head enqueue_job_list;

	INIT_LIST_HEAD(&enqueue_job_list);
	if (!dip_pipe->streaming)
		return;

	spin_lock(&dip_pipe->job_lock);
	list_for_each_entry_safe(job_info, tmp_job_info,
				 &dip_pipe->pipe_job_pending_list,
				 list) {
		list_del(&job_info->list);
		dip_pipe->num_pending_jobs--;
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: current num of pending jobs(%d)\n",
			__func__, dip_pipe->desc->name,
			dip_pipe->num_pending_jobs);
		list_add_tail(&job_info->list,
			      &enqueue_job_list);
	}
	spin_unlock(&dip_pipe->job_lock);

	list_for_each_entry_safe(job_info, tmp_job_info,
				 &enqueue_job_list,
				 list) {
		struct mtk_dip_request *req =
				mtk_dip_pipe_job_info_to_req(job_info);
		list_del(&job_info->list);

		spin_lock(&dip_pipe->job_lock);

		list_add_tail(&job_info->list,
			      &dip_pipe->pipe_job_running_list);
			dip_pipe->num_jobs++;
			dev_dbg(&dip_pipe->dip_dev->pdev->dev,
				"%s:%s: current num of running jobs(%d)\n",
				__func__, dip_pipe->desc->name,
				dip_pipe->num_jobs);
		spin_unlock(&dip_pipe->job_lock);

		mtk_dip_hw_enqueue(&dip_pipe->dip_dev->dip_hw, req);
	}
}

