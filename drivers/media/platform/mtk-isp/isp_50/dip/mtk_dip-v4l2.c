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
#include <linux/platform_device.h>
#include <linux/module.h>
#include <linux/of_device.h>
#include <linux/pm_runtime.h>
#include <linux/remoteproc.h>
#include <linux/videodev2.h>
#include <media/videobuf2-dma-contig.h>
#include <media/v4l2-ioctl.h>
#include <media/v4l2-subdev.h>
#include <media/v4l2-event.h>
#include "mtk_dip-dev.h"
#include "mtk_dip-smem.h"
#include "mtk_dip-hw.h"
#include "mtk-mdp3-regs.h"

static int mtk_dip_subdev_open(struct v4l2_subdev *sd,
			       struct v4l2_subdev_fh *fh)
{
	struct mtk_dip_pipe *dip_pipe = mtk_dip_subdev_to_pipe(sd);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s: pipe(%d) open\n",
		__func__, dip_pipe->desc->name,
		dip_pipe->desc->id);

	dip_pipe->fh = fh;

	return 0;
}

static int mtk_dip_subdev_close(struct v4l2_subdev *sd,
				struct v4l2_subdev_fh *fh)
{
	struct mtk_dip_pipe *dip_pipe = mtk_dip_subdev_to_pipe(sd);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s: pipe(%d) close\n",
		__func__, dip_pipe->desc->name,
		dip_pipe->desc->id);

	return 0;
}

static int mtk_dip_subdev_s_stream(struct v4l2_subdev *sd,
				   int enable)
{
	struct mtk_dip_pipe *dip_pipe = mtk_dip_subdev_to_pipe(sd);
	int ret;

	if (enable) {
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: pipe(%d) connects to dip_hw\n",
			__func__, dip_pipe->desc->name,
			dip_pipe->desc->id);

		ret = mtk_dip_hw_connect(&dip_pipe->dip_dev->dip_hw);

		if (ret) {
			dev_err(&dip_pipe->dip_dev->pdev->dev,
				"%s:%s: pipe(%d) connect to dip_hw failed\n",
				__func__, dip_pipe->desc->name,
				dip_pipe->desc->id);
			return ret;
		}

		ret = mtk_dip_hw_streamon(dip_pipe);
		if (ret) {
			dev_err(&dip_pipe->dip_dev->pdev->dev,
				"%s:%s: pipe(%d) streamon failed\n",
				__func__, dip_pipe->desc->name,
				dip_pipe->desc->id);
		}
		return ret;
	}

	ret = mtk_dip_hw_streamoff(dip_pipe);
	if (ret) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: pipe(%d) streamon off with errors\n",
			__func__, dip_pipe->desc->name,
			dip_pipe->desc->id);
		return ret;
	}

	mtk_dip_hw_disconnect(&dip_pipe->dip_dev->dip_hw);

	return ret;
}

static int mtk_dip_link_setup(struct media_entity *entity,
			      const struct media_pad *local,
			      const struct media_pad *remote, u32 flags)
{
	struct mtk_dip_pipe *dip_pipe =
		container_of(entity, struct mtk_dip_pipe, subdev.entity);
	u32 pad = local->index;
	int count;

	WARN_ON(entity->obj_type != MEDIA_ENTITY_TYPE_V4L2_SUBDEV);
	WARN_ON(pad >= dip_pipe->num_nodes);

	mutex_lock(&dip_pipe->lock);
	if (!vb2_start_streaming_called(&dip_pipe->nodes[pad].dev_q.vbq)) {
		int enable = flags & MEDIA_LNK_FL_ENABLED;
		int node_enabled =
			dip_pipe->nodes[pad].flags & MEDIA_LNK_FL_ENABLED;

		if (enable && !node_enabled)
			atomic_inc_return(&dip_pipe->cnt_nodes_not_streaming);

		if (!enable && node_enabled)
			atomic_dec_return(&dip_pipe->cnt_nodes_not_streaming);
	}
	dip_pipe->nodes[pad].flags &= ~(MEDIA_LNK_FL_ENABLED);
	dip_pipe->nodes[pad].flags |= MEDIA_LNK_FL_ENABLED & flags;
	count = atomic_read(&dip_pipe->cnt_nodes_not_streaming);
	mutex_unlock(&dip_pipe->lock);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s: link setup, flags(0x%x), (%s)%d -->(%s)%d, cnt_nodes_ns(%d)\n",
		dip_pipe->desc->name,
		flags,
		local->entity->name,
		local->index,
		remote->entity->name,
		remote->index,
		count);

	return 0;
}

static int mtk_dip_vb2_buf_prepare(struct vb2_buffer *vb)
{
	struct mtk_dip_pipe *dip_pipe = vb2_get_drv_priv(vb->vb2_queue);
	struct mtk_dip_video_device *node = mtk_dip_vbq_to_node(vb->vb2_queue);
	struct device *dev = &dip_pipe->dip_dev->pdev->dev;
	const struct v4l2_format *fmt = &node->vdev_fmt;
	unsigned int size;
	int i;

	if (vb->vb2_queue->type == V4L2_BUF_TYPE_META_CAPTURE ||
	    vb->vb2_queue->type == V4L2_BUF_TYPE_META_OUTPUT){
		if (vb->planes[0].length < fmt->fmt.meta.buffersize) {
			dev_dbg(dev, "%s:%s:%s: size error(user:%d, required:%d)\n",
				__func__, dip_pipe->desc->name,
				node->desc->name, vb->planes[0].length,
				fmt->fmt.meta.buffersize);
			return -EINVAL;
		} else {
			return 0;
		}
	}

	for (i = 0; i < vb->num_planes; i++) {
		size = fmt->fmt.pix_mp.plane_fmt[i].sizeimage;
		if (vb->planes[0].length < size) {
			dev_dbg(dev, "%s:%s:%s: size error(user:%d, max:%d)\n",
				__func__, dip_pipe->desc->name,
				node->desc->name, vb->planes[0].length, size);
			return -EINVAL;
		}
	}

	return 0;
}

static int mtk_dip_vb2_buf_out_validate(struct vb2_buffer *vb)
{
	struct vb2_v4l2_buffer *v4l2_buf = to_vb2_v4l2_buffer(vb);

	if (v4l2_buf->field == V4L2_FIELD_ANY)
		v4l2_buf->field = V4L2_FIELD_NONE;

	if (v4l2_buf->field != V4L2_FIELD_NONE)
		return -EINVAL;

	return 0;
}

static int mtk_dip_vb2_queue_buf_init(struct vb2_buffer *vb)
{
	struct vb2_v4l2_buffer *b = to_vb2_v4l2_buffer(vb);
	struct mtk_dip_dev_buffer *dev_buf = mtk_dip_vb2_buf_to_dev_buf(vb);
	struct mtk_dip_pipe *pipe = vb2_get_drv_priv(vb->vb2_queue);
	struct mtk_dip_video_device *node = mtk_dip_vbq_to_node(vb->vb2_queue);

	dev_buf->isp_daddr =
		vb2_dma_contig_plane_dma_addr(vb, 0);

	if (node->desc->smem_alloc) {
		dev_buf->scp_daddr = mtk_dip_smem_iova_to_phys
					(pipe->smem_alloc_dev,
					 dev_buf->isp_daddr);
	} else {
		dev_buf->scp_daddr = 0;
	}

	dev_dbg(&pipe->dip_dev->pdev->dev,
		"%s:%s: buf type(%d), idx(%d), mem(%d), isp_daddr(%pad), scp_daddr(%pad)\n",
		pipe->desc->name,
		node->desc->name,
		b->vb2_buf.type,
		b->vb2_buf.index,
		b->vb2_buf.memory,
		&dev_buf->isp_daddr,
		&dev_buf->scp_daddr);

	return 0;
}

static void mtk_dip_vb2_buf_queue(struct vb2_buffer *vb)
{
	struct vb2_v4l2_buffer *b = to_vb2_v4l2_buffer(vb);
	struct mtk_dip_dev_buffer *dev_buf = mtk_dip_vb2_buf_to_dev_buf(vb);
	struct mtk_dip_request *req = (struct mtk_dip_request *)vb->request;
	struct mtk_dip_video_device *node =
		mtk_dip_vbq_to_node(vb->vb2_queue);
	int buf_count;

	dev_buf->fmt = node->vdev_fmt;
	dev_buf->dev_fmt = node->dev_q.dev_fmt;
	dev_buf->dma_port = node->desc->dma_port;
	dev_buf->rotation = node->dev_q.rotation;

	dev_dbg(&req->dip_pipe->dip_dev->pdev->dev,
		"%s:%s: buf type(%d), idx(%d), mem(%d), isp_daddr(%pad), scp_daddr(%pad)\n",
		req->dip_pipe->desc->name,
		node->desc->name,
		b->vb2_buf.type,
		b->vb2_buf.index,
		b->vb2_buf.memory,
		&dev_buf->isp_daddr,
		&dev_buf->scp_daddr);

	spin_lock(&node->buf_list_lock);
	list_add_tail(&dev_buf->list, &node->buf_list);
	spin_unlock(&node->buf_list_lock);

	buf_count = atomic_dec_return(&req->buf_count);
	if (!buf_count) {
		mutex_lock(&req->dip_pipe->lock);
		mtk_dip_pipe_try_enqueue(req->dip_pipe);
		mutex_unlock(&req->dip_pipe->lock);
	}

	dev_dbg(&req->dip_pipe->dip_dev->pdev->dev,
		"%s:%s:%s:%s:buf_count(%d)\n",
		__func__, req->dip_pipe->desc->name,
		node->desc->name,
		req->req.debug_str,
		buf_count);
}

static int mtk_dip_vb2_queue_setup(struct vb2_queue *vq,
				   unsigned int *num_buffers,
				   unsigned int *num_planes,
				   unsigned int sizes[],
				   struct device *alloc_devs[])
{
	struct mtk_dip_pipe *dip_pipe = vb2_get_drv_priv(vq);
	struct mtk_dip_video_device *node =
		mtk_dip_vbq_to_node(vq);
	struct device *dev = &dip_pipe->dip_dev->pdev->dev;
	struct device *buf_alloc_ctx;
	const struct v4l2_format *fmt = &node->vdev_fmt;
	unsigned int size;

	if (node->desc->smem_alloc) {
		buf_alloc_ctx = &dip_pipe->smem_alloc_dev->dev;
		dev_dbg(dev, "%s:%s: select smem_vb2_alloc_ctx(%p)\n",
			dip_pipe->desc->name,
			node->desc->name,
			buf_alloc_ctx);
	} else {
		buf_alloc_ctx = &dip_pipe->dip_dev->pdev->dev;
		dev_dbg(dev, "%s:%s: select default_vb2_alloc_ctx(%p)\n",
			dip_pipe->desc->name,
			node->desc->name,
			buf_alloc_ctx);
	}

	vq->dma_attrs |= DMA_ATTR_NON_CONSISTENT;

	if (vq->type == V4L2_BUF_TYPE_META_CAPTURE ||
	    vq->type == V4L2_BUF_TYPE_META_OUTPUT)
		size = fmt->fmt.meta.buffersize;
	else
		size = fmt->fmt.pix_mp.plane_fmt[0].sizeimage;

	if (!*num_planes) {
		*num_planes = 1;
		sizes[0] = size;
	}

	dev_dbg(dev, "%s:%s:%s: n_planes(%d), n_bufs(%d), size(%d), alloc_dev(%p)\n",
		__func__, dip_pipe->desc->name,
		node->desc->name, *num_planes, *num_buffers, sizes[0],
		alloc_devs[0]);

	return 0;
}

static void mtk_dip_return_all_buffers(struct mtk_dip_pipe *dip_pipe,
				       struct mtk_dip_video_device *node,
				       enum vb2_buffer_state state)
{
	struct mtk_dip_dev_buffer *b, *b0;

	spin_unlock(&node->buf_list_lock);
	list_for_each_entry_safe(b, b0, &node->buf_list, list) {
		list_del(&b->list);
		if (b->vbb.vb2_buf.state == VB2_BUF_STATE_ACTIVE)
			vb2_buffer_done(&b->vbb.vb2_buf, state);
	}
	spin_unlock(&node->buf_list_lock);
}

static int mtk_dip_vb2_start_streaming(struct vb2_queue *vq, unsigned int count)
{
	struct mtk_dip_pipe *dip_pipe = vb2_get_drv_priv(vq);
	struct mtk_dip_video_device *node = mtk_dip_vbq_to_node(vq);
	int cnt_node_ns;
	int ret;

	if (!(node->flags & MEDIA_LNK_FL_ENABLED)) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: stream on failed, node is not enabled\n",
			dip_pipe->desc->name, node->desc->name);
		ret = -ENOLINK;
		goto fail_return_bufs;
	}

	mutex_lock(&dip_pipe->lock);
	cnt_node_ns = atomic_dec_return(&dip_pipe->cnt_nodes_not_streaming);
	mutex_unlock(&dip_pipe->lock);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s:%s cnt_nodes_not_streaming(%d)\n",
		__func__, dip_pipe->desc->name, node->desc->name,
		cnt_node_ns);

	if (!cnt_node_ns)
		return 0;

	ret = media_pipeline_start(&node->vdev.entity, &dip_pipe->pipeline);
	if (ret < 0) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: media_pipeline_start failed(%d)\n",
			dip_pipe->desc->name, node->desc->name,
			ret);
		goto fail_return_bufs;
	}

	/* Start streaming of the whole pipeline */
	ret = v4l2_subdev_call(&dip_pipe->subdev, video, s_stream, 1);
	if (ret < 0) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: sub dev s_stream(1) failed(%d)\n",
			dip_pipe->desc->name, node->desc->name,
			ret);
		goto fail_stop_pipeline;
	}

	return 0;

fail_stop_pipeline:
	media_pipeline_stop(&node->vdev.entity);
fail_return_bufs:
	mtk_dip_return_all_buffers(dip_pipe, node, VB2_BUF_STATE_QUEUED);

	return ret;
}

static void mtk_dip_vb2_stop_streaming(struct vb2_queue *vq)
{
	struct mtk_dip_pipe *dip_pipe = vb2_get_drv_priv(vq);
	struct mtk_dip_video_device *node =
		mtk_dip_vbq_to_node(vq);
	int ret;
	int count;
	int is_pipe_streamon;

	WARN_ON(!(node->flags & MEDIA_LNK_FL_ENABLED));
	mutex_lock(&dip_pipe->lock);
	count = atomic_inc_return(&dip_pipe->cnt_nodes_not_streaming);
	is_pipe_streamon = dip_pipe->streaming;
	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s:%s cnt_nodes_not_streaming(%d), is_pipe_streamon(%d)\n",
		__func__, dip_pipe->desc->name, node->desc->name,
		count, is_pipe_streamon);
	mutex_unlock(&dip_pipe->lock);

	if (count && is_pipe_streamon) {
		ret = v4l2_subdev_call(&dip_pipe->subdev, video, s_stream, 0);
		if (ret)
			dev_err(&dip_pipe->dip_dev->pdev->dev,
				"%s:%s: sub dev s_stream(0) failed(%d)\n",
				dip_pipe->desc->name, node->desc->name,	ret);
		media_pipeline_stop(&node->vdev.entity);
	}

	mtk_dip_return_all_buffers(dip_pipe, node, VB2_BUF_STATE_ERROR);
}

static void mtk_dip_vb2_request_complete(struct vb2_buffer *vb)
{
	struct mtk_dip_video_device *node =
		mtk_dip_vbq_to_node(vb->vb2_queue);

	v4l2_ctrl_request_complete(vb->req_obj.req,
				   &node->ctrl_handler);
}

static int mtk_dip_videoc_querycap(struct file *file, void *fh,
				   struct v4l2_capability *cap)
{
	struct mtk_dip_pipe *dip_pipe = video_drvdata(file);

	strlcpy(cap->driver, dip_pipe->desc->name,
		sizeof(cap->driver));
	strlcpy(cap->card, dip_pipe->desc->name,
		sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info),
		 "platform:%s", dev_name(dip_pipe->dip_dev->mdev.dev));

	return 0;
}

static int mtk_dip_videoc_try_fmt(struct file *file, void *fh,
				  struct v4l2_format *f)
{
	struct mtk_dip_pipe *dip_pipe = video_drvdata(file);
	struct mtk_dip_video_device *node = mtk_dip_file_to_node(file);
	const struct mtk_dip_dev_format *dev_fmt;
	struct v4l2_format try_fmt;

	memset(&try_fmt, 0, sizeof(try_fmt));
	try_fmt.type = node->dev_q.vbq.type;

	dev_fmt = mtk_dip_pipe_find_fmt(dip_pipe, node,
					f->fmt.pix_mp.pixelformat);

	if (dev_fmt) {
		node->dev_q.dev_fmt = dev_fmt;
		try_fmt.fmt.pix_mp.width = f->fmt.pix_mp.width;
		try_fmt.fmt.pix_mp.height = f->fmt.pix_mp.height;
		try_fmt.fmt.pix_mp.field = V4L2_FIELD_NONE;
		mtk_dip_set_img_fmt(&try_fmt.fmt.pix_mp, dev_fmt);
	} else {
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s:%s: dev_fmt(%d) not found\n",
			__func__, dip_pipe->desc->name, node->desc->name,
			f->fmt.pix_mp.pixelformat);
		mtk_dip_pipe_load_default_fmt(dip_pipe, node, &try_fmt);
		try_fmt.fmt.pix_mp.width = f->fmt.pix_mp.width;
		try_fmt.fmt.pix_mp.height = f->fmt.pix_mp.height;
	}

	*f = try_fmt;

	return 0;
}

static int mtk_dip_videoc_g_fmt(struct file *file, void *fh,
				struct v4l2_format *f)
{
	struct mtk_dip_video_device *node = mtk_dip_file_to_node(file);

	*f = node->vdev_fmt;

	return 0;
}

static int mtk_dip_videoc_s_fmt(struct file *file, void *fh,
				struct v4l2_format *f)
{
	struct mtk_dip_video_device *node = mtk_dip_file_to_node(file);
	struct mtk_dip_pipe *dip_pipe = video_drvdata(file);
	int ret;

	if (dip_pipe->streaming)
		return -EBUSY;

	ret = mtk_dip_videoc_try_fmt(file, fh, f);
	if (!ret)
		node->vdev_fmt = *f;

	return ret;
}

static int mtk_dip_videoc_enum_framesizes(struct file *file,
					  void *priv,
					  struct v4l2_frmsizeenum *sizes)
{
	struct mtk_dip_pipe *dip_pipe = video_drvdata(file);
	struct mtk_dip_video_device *node = mtk_dip_file_to_node(file);
	const struct mtk_dip_dev_format *dev_fmt;

	dev_fmt = mtk_dip_pipe_find_fmt(dip_pipe, node, sizes->pixel_format);

	if (!dev_fmt || sizes->index)
		return -EINVAL;

	sizes->type = node->desc->frmsizeenum->type;
	sizes->stepwise.max_width =
		node->desc->frmsizeenum->stepwise.max_width;
	sizes->stepwise.min_width =
		node->desc->frmsizeenum->stepwise.min_width;
	sizes->stepwise.max_height =
		node->desc->frmsizeenum->stepwise.max_height;
	sizes->stepwise.min_height =
		node->desc->frmsizeenum->stepwise.min_height;
	sizes->stepwise.step_height =
		node->desc->frmsizeenum->stepwise.step_height;
	sizes->stepwise.step_width =
		node->desc->frmsizeenum->stepwise.step_width;

	return 0;
}

static int mtk_dip_videoc_enum_fmt(struct file *file, void *fh,
				   struct v4l2_fmtdesc *f)
{
	struct mtk_dip_video_device *node = mtk_dip_file_to_node(file);

	if (f->index >= node->desc->num_fmts)
		return -EINVAL;

	strscpy(f->description, node->desc->description,
		sizeof(f->description));
	f->pixelformat = node->desc->fmts[f->index].fmt.img.pixelformat;
	f->flags = 0;

	return 0;
}

static int mtk_dip_meta_enum_format(struct file *file,
				    void *fh, struct v4l2_fmtdesc *f)
{
	struct mtk_dip_video_device *node = mtk_dip_file_to_node(file);

	if (f->index > 0)
		return -EINVAL;

	strscpy(f->description, node->desc->description,
		sizeof(f->description));

	f->pixelformat = node->vdev_fmt.fmt.meta.dataformat;
	f->flags = 0;

	return 0;
}

static int mtk_dip_videoc_g_meta_fmt(struct file *file,
				     void *fh, struct v4l2_format *f)
{
	struct mtk_dip_video_device *node = mtk_dip_file_to_node(file);
	*f = node->vdev_fmt;

	return 0;
}

/******************** function pointers ********************/

/* subdev internal operations */
static const struct v4l2_subdev_internal_ops mtk_dip_subdev_internal_ops = {
	.open = mtk_dip_subdev_open,
	.close = mtk_dip_subdev_close,
};

static const struct v4l2_subdev_video_ops mtk_dip_subdev_video_ops = {
	.s_stream = mtk_dip_subdev_s_stream,
};

static const struct v4l2_subdev_ops mtk_dip_subdev_ops = {
	.video = &mtk_dip_subdev_video_ops,
};

static const struct media_entity_operations mtk_dip_media_ops = {
	.link_setup = mtk_dip_link_setup,
	.link_validate = v4l2_subdev_link_validate,
};

static struct media_request *mtk_dip_request_alloc(struct media_device *mdev)
{
	return kzalloc(sizeof(struct mtk_dip_request), GFP_KERNEL);
}

static void mtk_dip_request_free(struct media_request *req)
{
	kfree(req);
}

static int mtk_dip_vb2_request_validate(struct media_request *req)
{
	struct media_request_object *obj;
	struct mtk_dip_dev *dip_dev = mtk_dip_mdev_to_dev(req->mdev);
	struct mtk_dip_request *dip_req = (struct mtk_dip_request *)req;
	struct mtk_dip_pipe *pipe = NULL;
	struct mtk_dip_pipe *pipe_prev = NULL;
	struct mtk_dip_dev_buffer **map = dip_req->job_info.buf_map;
	int buf_count = 0;

	memset(map, 0, sizeof(dip_req->job_info.buf_map));

	list_for_each_entry(obj, &req->objects, list) {
		struct vb2_buffer *vb;
		struct mtk_dip_dev_buffer *dev_buf;
		struct mtk_dip_video_device *node;

		if (!vb2_request_object_is_buffer(obj))
			continue;

		vb = container_of(obj, struct vb2_buffer, req_obj);
		node = mtk_dip_vbq_to_node(vb->vb2_queue);
		pipe = vb2_get_drv_priv(vb->vb2_queue);
		if (pipe_prev && pipe != pipe_prev) {
			dev_warn(&dip_dev->pdev->dev,
				 "%s:%s:%s:found buf of different pipes(%p,%p)\n",
				__func__, node->desc->name,
				req->debug_str, pipe, pipe_prev);
			return -EINVAL;
		}

		pipe_prev = pipe;
		dev_buf = mtk_dip_vb2_buf_to_dev_buf(vb);
		dip_req->job_info.buf_map[node->desc->id] = dev_buf;
		buf_count++;

		dev_dbg(&pipe->dip_dev->pdev->dev,
			"%s:%s: added buf(%p) to pipe-job(%p), buf_count(%d)\n",
			pipe->desc->name, node->desc->name, dev_buf,
			dip_req->job_info, buf_count);
	}

	if (!pipe) {
		dev_warn(&dip_dev->pdev->dev,
			 "%s: no buffer in the request(%p)\n",
			 req->debug_str, req);
		return vb2_request_validate(req);
	}

	if (!map[MTK_DIP_VIDEO_NODE_ID_RAW_OUT] ||
	    (!map[MTK_DIP_VIDEO_NODE_ID_MDP0_CAPTURE] &&
	     !map[MTK_DIP_VIDEO_NODE_ID_MDP1_CAPTURE])){
		dev_dbg(&dip_dev->pdev->dev,
			"can't trigger job: raw(%p), mdp0(%p), mdp1(%p)\n",
			map[MTK_DIP_VIDEO_NODE_ID_RAW_OUT],
			map[MTK_DIP_VIDEO_NODE_ID_MDP0_CAPTURE],
			map[MTK_DIP_VIDEO_NODE_ID_MDP1_CAPTURE]);
		return -EINVAL;
	}

	atomic_set(&dip_req->buf_count, buf_count);
	dip_req->job_info.id = mtk_dip_pipe_next_job_id(pipe);
	dip_req->dip_pipe = pipe;
	mtk_dip_pipe_debug_job(pipe, &dip_req->job_info);

	spin_lock(&pipe->job_lock);
	list_add_tail(&dip_req->job_info.list, &pipe->pipe_job_pending_list);
	pipe->num_pending_jobs++;
	dev_dbg(&dip_dev->pdev->dev,
		"%s:%s: current num of pending jobs(%d)\n",
		__func__, pipe->desc->name,
		pipe->num_pending_jobs);
	spin_unlock(&pipe->job_lock);

	return vb2_request_validate(req);
}

static const struct media_device_ops mtk_dip_media_req_ops = {
	.req_validate = mtk_dip_vb2_request_validate,
	.req_queue = vb2_request_queue,
	.req_alloc = mtk_dip_request_alloc,
	.req_free = mtk_dip_request_free,
};

static const struct vb2_ops mtk_dip_vb2_ops = {
	.buf_queue = mtk_dip_vb2_buf_queue,
	.queue_setup = mtk_dip_vb2_queue_setup,
	.buf_init = mtk_dip_vb2_queue_buf_init,
	.buf_prepare  = mtk_dip_vb2_buf_prepare,
	.buf_out_validate = mtk_dip_vb2_buf_out_validate,
	.start_streaming = mtk_dip_vb2_start_streaming,
	.stop_streaming = mtk_dip_vb2_stop_streaming,
	.wait_prepare = vb2_ops_wait_prepare,
	.wait_finish = vb2_ops_wait_finish,
	.buf_request_complete = mtk_dip_vb2_request_complete,
};

static const struct v4l2_file_operations mtk_dip_v4l2_fops = {
	.unlocked_ioctl = video_ioctl2,
	.open = v4l2_fh_open,
	.release = vb2_fop_release,
	.poll = vb2_fop_poll,
	.mmap = vb2_fop_mmap,
#ifdef CONFIG_COMPAT
	.compat_ioctl32 = v4l2_compat_ioctl32,
#endif
};

int mtk_dip_dev_media_register(struct device *dev,
			       struct media_device *media_dev,
			       const char *model)
{
	int ret;

	media_dev->dev = dev;
	strlcpy(media_dev->model, model, sizeof(media_dev->model));
	snprintf(media_dev->bus_info, sizeof(media_dev->bus_info),
		 "platform:%s", dev_name(dev));
	media_dev->hw_revision = 0;
	media_dev->ops = &mtk_dip_media_req_ops;
	media_device_init(media_dev);

	dev_dbg(dev, "Register media device: %s, %p", media_dev->model,
		media_dev);

	ret = media_device_register(media_dev);
	if (ret) {
		dev_err(dev, "failed to register media device (%d)\n", ret);
		media_device_unregister(media_dev);
		media_device_cleanup(media_dev);
	}

	return ret;
}

int mtk_dip_dev_v4l2_register(struct device *dev,
			      struct media_device *media_dev,
			      struct v4l2_device *v4l2_dev)
{
	int ret;

	v4l2_dev->mdev = media_dev;
	v4l2_dev->ctrl_handler = NULL;

	dev_dbg(dev, "Register v4l2 device: %p", v4l2_dev);

	ret = v4l2_device_register(dev, v4l2_dev);
	if (ret) {
		dev_err(dev, "failed to register V4L2 device (%d)\n", ret);
		v4l2_device_unregister(v4l2_dev);
	}

	return ret;
}

static int mtk_dip_video_device_v4l2_register(struct mtk_dip_pipe *dip_pipe,
					      struct mtk_dip_video_device *node)
{
	struct vb2_queue *vbq = &node->dev_q.vbq;
	struct video_device *vdev = &node->vdev;
	struct media_link *link;
	int ret;

	/* Initialize miscellaneous variables */
	mutex_init(&node->dev_q.lock);

	/* Initialize formats to default values */
	vdev->device_caps = node->desc->cap;
	vdev->ioctl_ops = node->desc->ops;
	node->vdev_fmt.type = node->desc->buf_type;
	mtk_dip_pipe_load_default_fmt(dip_pipe, node, &node->vdev_fmt);

	/* Initialize media entities */
	ret = media_entity_pads_init(&vdev->entity, 1, &node->vdev_pad);
	if (ret) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"failed initialize media entity (%d)\n", ret);
		goto err_mutex_destroy;
	}

	node->vdev_pad.flags = V4L2_TYPE_IS_OUTPUT(node->desc->buf_type) ?
		MEDIA_PAD_FL_SOURCE : MEDIA_PAD_FL_SINK;

	/* Initialize vbq */
	vbq->type = node->vdev_fmt.type;
	vbq->io_modes = VB2_MMAP | VB2_DMABUF;
	vbq->ops = &mtk_dip_vb2_ops;
	vbq->mem_ops = &vb2_dma_contig_memops;
	vbq->supports_requests = true;
	vbq->buf_struct_size = sizeof(struct mtk_dip_dev_buffer);
	vbq->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
	vbq->min_buffers_needed = 0;
	vbq->drv_priv = dip_pipe;
	vbq->lock = &node->dev_q.lock;

	ret = vb2_queue_init(vbq);
	if (ret) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s:%s: failed to init vb2 queue(%d)\n",
			__func__, dip_pipe->desc->name, node->desc->name,
			ret);
		goto err_media_entity_cleanup;
	}

	/* Initialize vdev */
	snprintf(vdev->name, sizeof(vdev->name), "%s %s", dip_pipe->desc->name,
		 node->desc->name);
	vdev->entity.name = vdev->name;
	vdev->entity.function = MEDIA_ENT_F_IO_V4L;
	vdev->entity.ops = NULL;
	vdev->release = video_device_release_empty;
	vdev->fops = &mtk_dip_v4l2_fops;
	vdev->lock = &node->dev_q.lock;
	vdev->ctrl_handler = &node->ctrl_handler;
	vdev->v4l2_dev = &dip_pipe->dip_dev->v4l2_dev;
	vdev->queue = &node->dev_q.vbq;
	vdev->vfl_dir = V4L2_TYPE_IS_OUTPUT(node->desc->buf_type) ?
		VFL_DIR_TX : VFL_DIR_RX;

	if (node->desc->smem_alloc) {
		vdev->queue->dev = &dip_pipe->smem_alloc_dev->dev;
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: select smem_vb2_alloc_ctx(%p)\n",
			dip_pipe->desc->name,
			node->desc->name,
			&dip_pipe->smem_alloc_dev->dev);
	} else {
		vdev->queue->dev = &dip_pipe->dip_dev->pdev->dev;
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: select default_vb2_alloc_ctx(%p)\n",
			dip_pipe->desc->name,
			node->desc->name,
			&dip_pipe->dip_dev->pdev->dev);
	}

	video_set_drvdata(vdev, dip_pipe);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev, "register vdev: %s\n",
		vdev->name);

	ret = video_register_device(vdev, VFL_TYPE_GRABBER, -1);
	if (ret) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"failed to register video device (%d)\n", ret);
		goto err_vb2_queue_release;
	}

	/* Create link between video node and the subdev pad */
	if (V4L2_TYPE_IS_OUTPUT(node->desc->buf_type))
		ret = media_create_pad_link(&vdev->entity, 0,
					    &dip_pipe->subdev.entity,
					    node->desc->id, node->flags);
	else
		ret = media_create_pad_link(&dip_pipe->subdev.entity,
					    node->desc->id, &vdev->entity,
					    0, node->flags);
	if (ret)
		goto err_video_unregister_device;

	vdev->intf_devnode = media_devnode_create(&dip_pipe->dip_dev->mdev,
						  MEDIA_INTF_T_V4L_VIDEO, 0,
						  VIDEO_MAJOR, vdev->minor);

	if (!vdev->intf_devnode) {
		ret = -ENOMEM;
		goto err_rm_links;
	}

	link = media_create_intf_link(&vdev->entity,
				      &vdev->intf_devnode->intf,
				      node->flags);
	if (!link) {
		ret = -ENOMEM;
		goto err_rm_devnode;
	}

	return 0;

err_rm_devnode:
	media_devnode_remove(vdev->intf_devnode);
err_rm_links:
	media_entity_remove_links(&vdev->entity);
err_video_unregister_device:
	video_unregister_device(vdev);
err_vb2_queue_release:
	vb2_queue_release(&node->dev_q.vbq);
err_media_entity_cleanup:
	media_entity_cleanup(&node->vdev.entity);
err_mutex_destroy:
	mutex_destroy(&node->dev_q.lock);

	return ret;
}

int mtk_dip_pipe_v4l2_register(struct mtk_dip_pipe *dip_pipe,
			       struct media_device *media_dev,
			       struct v4l2_device *v4l2_dev)
{
	int i, ret;

	/* Initialize miscellaneous variables */
	dip_pipe->streaming = 0;

	/* Initialize subdev media entity */
	dip_pipe->subdev_pads = devm_kcalloc(&dip_pipe->dip_dev->pdev->dev,
					     dip_pipe->num_nodes,
					     sizeof(*dip_pipe->subdev_pads),
					     GFP_KERNEL);
	if (!dip_pipe->subdev_pads)
		ret = -ENOMEM;

	ret = media_entity_pads_init(&dip_pipe->subdev.entity,
				     dip_pipe->num_nodes,
				     dip_pipe->subdev_pads);
	if (ret) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"failed initialize subdev media entity (%d)\n", ret);
		goto err_free_subdev_pads;
	}

	/* Initialize subdev */
	v4l2_subdev_init(&dip_pipe->subdev, &mtk_dip_subdev_ops);

	dip_pipe->subdev.entity.function =
		MEDIA_ENT_F_PROC_VIDEO_PIXEL_FORMATTER;
	dip_pipe->subdev.entity.ops = &mtk_dip_media_ops;
	dip_pipe->subdev.flags =
		V4L2_SUBDEV_FL_HAS_DEVNODE | V4L2_SUBDEV_FL_HAS_EVENTS;
	dip_pipe->subdev.ctrl_handler = &dip_pipe->ctrl_handler;
	dip_pipe->subdev.internal_ops = &mtk_dip_subdev_internal_ops;

	for (i = 0; i < dip_pipe->num_nodes; i++)
		dip_pipe->subdev_pads[i].flags =
			V4L2_TYPE_IS_OUTPUT(dip_pipe->nodes[i].desc->buf_type) ?
			MEDIA_PAD_FL_SINK : MEDIA_PAD_FL_SOURCE;

	snprintf(dip_pipe->subdev.name, sizeof(dip_pipe->subdev.name),
		 "%s", dip_pipe->desc->name);
	v4l2_set_subdevdata(&dip_pipe->subdev, dip_pipe);

	ret = v4l2_device_register_subdev(&dip_pipe->dip_dev->v4l2_dev,
					  &dip_pipe->subdev);
	if (ret) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"failed initialize subdev (%d)\n", ret);
		goto err_media_entity_cleanup;
	}

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"register subdev: %s, ctrl_handler %p\n",
		 dip_pipe->subdev.name, dip_pipe->subdev.ctrl_handler);

	ret = v4l2_device_register_subdev_nodes(&dip_pipe->dip_dev->v4l2_dev);
	if (ret) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"failed to register subdevs (%d)\n", ret);
		goto err_unregister_subdev;
	}

	/* Create video nodes and links */
	for (i = 0; i < dip_pipe->num_nodes; i++) {
		ret = mtk_dip_video_device_v4l2_register(dip_pipe,
							 &dip_pipe->nodes[i]);
		if (ret)
			goto err_unregister_subdev;
	}

	return 0;

err_unregister_subdev:
	v4l2_device_unregister_subdev(&dip_pipe->subdev);
err_media_entity_cleanup:
	media_entity_cleanup(&dip_pipe->subdev.entity);
err_free_subdev_pads:
	devm_kfree(&dip_pipe->dip_dev->pdev->dev, dip_pipe->subdev_pads);

	return ret;
}

int mtk_dip_pipe_v4l2_unregister(struct mtk_dip_pipe *dip_pipe)
{
	unsigned int i;

	for (i = 0; i < dip_pipe->num_nodes; i++) {
		video_unregister_device(&dip_pipe->nodes[i].vdev);
		vb2_queue_release(&dip_pipe->nodes[i].dev_q.vbq);
		media_entity_cleanup(&dip_pipe->nodes[i].vdev.entity);
		mutex_destroy(&dip_pipe->nodes[i].dev_q.lock);
	}

	v4l2_device_unregister_subdev(&dip_pipe->subdev);
	media_entity_cleanup(&dip_pipe->subdev.entity);
	v4l2_device_unregister(&dip_pipe->dip_dev->v4l2_dev);
	media_device_unregister(&dip_pipe->dip_dev->mdev);
	media_device_cleanup(&dip_pipe->dip_dev->mdev);

	return 0;
}

/********************************************
 * MTK DIP V4L2 Settings *
 ********************************************/

static const struct v4l2_ioctl_ops mtk_dip_v4l2_video_out_ioctl_ops = {
	.vidioc_querycap = mtk_dip_videoc_querycap,

	.vidioc_enum_framesizes = mtk_dip_videoc_enum_framesizes,
	.vidioc_enum_fmt_vid_cap_mplane = mtk_dip_videoc_enum_fmt,
	.vidioc_g_fmt_vid_cap_mplane = mtk_dip_videoc_g_fmt,
	.vidioc_s_fmt_vid_cap_mplane = mtk_dip_videoc_s_fmt,
	.vidioc_try_fmt_vid_cap_mplane = mtk_dip_videoc_try_fmt,

	.vidioc_enum_fmt_vid_out_mplane = mtk_dip_videoc_enum_fmt,
	.vidioc_g_fmt_vid_out_mplane = mtk_dip_videoc_g_fmt,
	.vidioc_s_fmt_vid_out_mplane = mtk_dip_videoc_s_fmt,
	.vidioc_try_fmt_vid_out_mplane = mtk_dip_videoc_try_fmt,

	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,

	.vidioc_subscribe_event = v4l2_ctrl_subscribe_event,
	.vidioc_unsubscribe_event = v4l2_event_unsubscribe,
};

static const struct v4l2_ioctl_ops mtk_dip_v4l2_video_cap_ioctl_ops = {
	.vidioc_querycap = mtk_dip_videoc_querycap,

	.vidioc_enum_framesizes = mtk_dip_videoc_enum_framesizes,
	.vidioc_enum_fmt_vid_cap_mplane = mtk_dip_videoc_enum_fmt,
	.vidioc_g_fmt_vid_cap_mplane = mtk_dip_videoc_g_fmt,
	.vidioc_s_fmt_vid_cap_mplane = mtk_dip_videoc_s_fmt,
	.vidioc_try_fmt_vid_cap_mplane = mtk_dip_videoc_try_fmt,

	.vidioc_enum_fmt_vid_out_mplane = mtk_dip_videoc_enum_fmt,
	.vidioc_g_fmt_vid_out_mplane = mtk_dip_videoc_g_fmt,
	.vidioc_s_fmt_vid_out_mplane = mtk_dip_videoc_s_fmt,
	.vidioc_try_fmt_vid_out_mplane = mtk_dip_videoc_try_fmt,

	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,

	.vidioc_subscribe_event = v4l2_ctrl_subscribe_event,
	.vidioc_unsubscribe_event = v4l2_event_unsubscribe,
};

static const struct v4l2_ioctl_ops mtk_dip_v4l2_meta_out_ioctl_ops = {
	.vidioc_querycap = mtk_dip_videoc_querycap,

	.vidioc_enum_fmt_meta_cap = mtk_dip_meta_enum_format,
	.vidioc_g_fmt_meta_cap = mtk_dip_videoc_g_meta_fmt,
	.vidioc_s_fmt_meta_cap = mtk_dip_videoc_g_meta_fmt,
	.vidioc_try_fmt_meta_cap = mtk_dip_videoc_g_meta_fmt,

	.vidioc_enum_fmt_meta_out = mtk_dip_meta_enum_format,
	.vidioc_g_fmt_meta_out = mtk_dip_videoc_g_meta_fmt,
	.vidioc_s_fmt_meta_out = mtk_dip_videoc_g_meta_fmt,
	.vidioc_try_fmt_meta_out = mtk_dip_videoc_g_meta_fmt,

	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,
};

static const struct mtk_dip_dev_format fw_param_fmts[] = {
	{
		.fmt.meta = {
			.dataformat = V4L2_META_FMT_MTISP_PARAMS,
			.max_buffer_size = 1024 * 128,
		},
	},
};

static const struct mtk_dip_dev_format in_fmts[] = {
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_B10,
			.mdp_color = MDP_COLOR_BAYER10,
			.colorspace = V4L2_COLORSPACE_SRGB,
			.depth = { 10 },
			.row_depth = { 10 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_F10,
			.mdp_color = MDP_COLOR_FULLG10,
			.colorspace = V4L2_COLORSPACE_RAW,
			.depth = { 15 },
			.row_depth = { 15 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_VYUY,
			.mdp_color = MDP_COLOR_VYUY,
			.colorspace = V4L2_COLORSPACE_BT2020,
			.depth	 = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YUYV,
			.mdp_color = MDP_COLOR_YUYV,
			.colorspace = V4L2_COLORSPACE_BT2020,
			.depth	 = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YVYU,
			.mdp_color = MDP_COLOR_YVYU,
			.colorspace = V4L2_COLORSPACE_BT2020,
			.depth	 = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_NV12,
			.mdp_color = MDP_COLOR_NV12,
			.colorspace = V4L2_COLORSPACE_BT2020,
			.depth = { 12 },
			.row_depth = { 8 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat	= V4L2_PIX_FMT_YUV420M,
			.mdp_color	= MDP_COLOR_I420,
			.colorspace = V4L2_COLORSPACE_BT2020,
			.depth		= { 8, 2, 2 },
			.row_depth	= { 8, 4, 4 },
			.num_planes	= 3,
		}
	},
	{	.fmt.img = {
			.pixelformat	= V4L2_PIX_FMT_YVU420M,
			.mdp_color	= MDP_COLOR_YV12,
			.colorspace = V4L2_COLORSPACE_BT2020,
			.depth		= { 8, 2, 2 },
			.row_depth	= { 8, 4, 4 },
			.num_planes	= 3,
		}
	},
	{
		.fmt.img = {
			.pixelformat	= V4L2_PIX_FMT_NV12M,
			.mdp_color	= MDP_COLOR_NV12,
			.colorspace = V4L2_COLORSPACE_BT2020,
			.depth		= { 8, 4 },
			.row_depth	= { 8, 8 },
			.num_planes	= 2,
		}
	},
};

static const struct mtk_dip_dev_format out_fmts[] = {
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_VYUY,
			.mdp_color = MDP_COLOR_VYUY,
			.colorspace = MDP_YCBCR_PROFILE_BT601,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YUYV,
			.mdp_color = MDP_COLOR_YUYV,
			.colorspace = MDP_YCBCR_PROFILE_BT601,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YVYU,
			.mdp_color = MDP_COLOR_YVYU,
			.colorspace = MDP_YCBCR_PROFILE_BT601,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YVU420,
			.mdp_color = MDP_COLOR_YV12,
			.colorspace = MDP_YCBCR_PROFILE_BT601,
			.depth = { 12 },
			.row_depth = { 8 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_NV12,
			.mdp_color = MDP_COLOR_NV12,
			.colorspace = MDP_YCBCR_PROFILE_BT601,
			.depth = { 12 },
			.row_depth = { 8 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat	= V4L2_PIX_FMT_YUV420M,
			.mdp_color	= MDP_COLOR_I420,
			.colorspace = V4L2_COLORSPACE_BT2020,
			.depth		= { 8, 2, 2 },
			.row_depth	= { 8, 4, 4 },
			.num_planes	= 3,
		}
	},
	{	.fmt.img = {
			.pixelformat	= V4L2_PIX_FMT_YVU420M,
			.mdp_color	= MDP_COLOR_YV12,
			.colorspace = V4L2_COLORSPACE_BT2020,
			.depth		= { 8, 2, 2 },
			.row_depth	= { 8, 4, 4 },
			.num_planes	= 3,
		}
	},
	{
		.fmt.img = {
			.pixelformat	= V4L2_PIX_FMT_NV12M,
			.mdp_color	= MDP_COLOR_NV12,
			.colorspace = V4L2_COLORSPACE_BT2020,
			.depth		= { 8, 4 },
			.row_depth	= { 8, 8 },
			.num_planes	= 2,
		}
	}
};

static const struct v4l2_frmsizeenum in_frmsizeenum = {
	.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
	.stepwise.max_width = MTK_DIP_CAPTURE_MAX_WIDTH,
	.stepwise.min_width = MTK_DIP_CAPTURE_MIN_WIDTH,
	.stepwise.max_height = MTK_DIP_CAPTURE_MAX_HEIGHT,
	.stepwise.min_height = MTK_DIP_CAPTURE_MIN_HEIGHT,
	.stepwise.step_height = 1,
	.stepwise.step_width = 1,
};

static const struct v4l2_frmsizeenum out_frmsizeenum = {
	.stepwise.max_width = MTK_DIP_OUTPUT_MAX_WIDTH,
	.stepwise.min_width = MTK_DIP_OUTPUT_MIN_WIDTH,
	.stepwise.max_height = MTK_DIP_OUTPUT_MAX_HEIGHT,
	.stepwise.min_height = MTK_DIP_OUTPUT_MIN_HEIGHT,
	.stepwise.step_height = 1,
	.stepwise.step_width = 1,
};

static const struct mtk_dip_video_device_desc
output_queues_setting[MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM] = {
	{
		.id = MTK_DIP_VIDEO_NODE_ID_RAW_OUT,
		.name = "Raw Input",
		.cap = V4L2_CAP_VIDEO_OUTPUT_MPLANE | V4L2_CAP_STREAMING,
		.buf_type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE,
		.smem_alloc = 0,
		.flags = MEDIA_LNK_FL_ENABLED,
		.fmts = in_fmts,
		.num_fmts = ARRAY_SIZE(in_fmts),
		.default_fmt_idx = 0,
		.default_width = MTK_DIP_CAPTURE_MAX_WIDTH,
		.default_height = MTK_DIP_CAPTURE_MAX_HEIGHT,
		.dma_port = 0,
		.frmsizeenum = &in_frmsizeenum,
		.ops = &mtk_dip_v4l2_video_out_ioctl_ops,
		.description = "Main image source",
	},
	{
		.id = MTK_DIP_VIDEO_NODE_ID_TUNING_OUT,
		.name = "Tuning",
		.cap = V4L2_CAP_META_OUTPUT | V4L2_CAP_STREAMING,
		.buf_type = V4L2_BUF_TYPE_META_OUTPUT,
		.smem_alloc = 1,
		.flags = 0,
		.fmts = fw_param_fmts,
		.num_fmts = 1,
		.default_fmt_idx = 0,
		.dma_port = 0,
		.frmsizeenum = &in_frmsizeenum,
		.ops = &mtk_dip_v4l2_meta_out_ioctl_ops,
		.description = "Tuning data",
	},
};

static const struct mtk_dip_video_device_desc
reprocess_output_queues_setting[MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM] = {
	{
		.id = MTK_DIP_VIDEO_NODE_ID_RAW_OUT,
		.name = "Raw Input",
		.cap = V4L2_CAP_VIDEO_OUTPUT_MPLANE | V4L2_CAP_STREAMING,
		.buf_type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE,
		.smem_alloc = 0,
		.flags = MEDIA_LNK_FL_ENABLED,
		.fmts = in_fmts,
		.num_fmts = ARRAY_SIZE(in_fmts),
		.default_fmt_idx = 5,
		.default_width = MTK_DIP_CAPTURE_MAX_WIDTH,
		.default_height = MTK_DIP_CAPTURE_MAX_HEIGHT,
		.dma_port = 0,
		.frmsizeenum = &in_frmsizeenum,
		.ops = &mtk_dip_v4l2_video_out_ioctl_ops,
		.description = "Source image to be process",

	},
	{
		.id = MTK_DIP_VIDEO_NODE_ID_TUNING_OUT,
		.name = "Tuning",
		.flags = 0,
		.cap = V4L2_CAP_META_OUTPUT | V4L2_CAP_STREAMING,
		.buf_type = V4L2_BUF_TYPE_META_OUTPUT,
		.smem_alloc = 1,
		.flags = 0,
		.fmts = fw_param_fmts,
		.num_fmts = 1,
		.default_fmt_idx = 0,
		.dma_port = 0,
		.frmsizeenum = &in_frmsizeenum,
		.ops = &mtk_dip_v4l2_meta_out_ioctl_ops,
		.description = "Tuning data for image enhancement",
	},
};

static const struct mtk_dip_video_device_desc
capture_queues_setting[MTK_DIP_VIDEO_NODE_ID_CAPTURE_TOTAL_NUM] = {
	{
		.id = MTK_DIP_VIDEO_NODE_ID_MDP0_CAPTURE,
		.name = "MDP0",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE | V4L2_CAP_STREAMING,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.smem_alloc = 0,
		.flags = MEDIA_LNK_FL_DYNAMIC | MEDIA_LNK_FL_ENABLED,
		.fmts = out_fmts,
		.num_fmts = ARRAY_SIZE(out_fmts),
		.default_fmt_idx = 1,
		.default_width = MTK_DIP_OUTPUT_MAX_WIDTH,
		.default_height = MTK_DIP_OUTPUT_MAX_HEIGHT,
		.dma_port = 0,
		.frmsizeenum = &out_frmsizeenum,
		.ops = &mtk_dip_v4l2_video_cap_ioctl_ops,
		.description = "Output quality enhanced image",
	},
	{
		.id = MTK_DIP_VIDEO_NODE_ID_MDP1_CAPTURE,
		.name = "MDP1",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE | V4L2_CAP_STREAMING,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.smem_alloc = 0,
		.flags = MEDIA_LNK_FL_DYNAMIC | MEDIA_LNK_FL_ENABLED,
		.fmts = out_fmts,
		.num_fmts = ARRAY_SIZE(out_fmts),
		.default_fmt_idx = 1,
		.default_width = MTK_DIP_OUTPUT_MAX_WIDTH,
		.default_height = MTK_DIP_OUTPUT_MAX_HEIGHT,
		.dma_port = 0,
		.frmsizeenum = &out_frmsizeenum,
		.ops = &mtk_dip_v4l2_video_cap_ioctl_ops,
		.description = "Output quality enhanced image",

	},
};

static const struct mtk_dip_pipe_desc
pipe_settings[MTK_DIP_PIPE_ID_TOTAL_NUM] = {
	{
		.name = MTK_DIP_DEV_DIP_PREVIEW_NAME,
		.id = MTK_DIP_PIPE_ID_PREVIEW,
		.master = MTK_DIP_VIDEO_NODE_ID_NO_MASTER,
		.output_queue_descs = output_queues_setting,
		.total_output_queues = MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM,
		.capture_queue_descs = capture_queues_setting,
		.total_capture_queues = MTK_DIP_VIDEO_NODE_ID_CAPTURE_TOTAL_NUM,
	},
	{
		.name = MTK_DIP_DEV_DIP_CAPTURE_NAME,
		.id = MTK_DIP_PIPE_ID_CAPTURE,
		.master = MTK_DIP_VIDEO_NODE_ID_NO_MASTER,
		.output_queue_descs = output_queues_setting,
		.total_output_queues = MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM,
		.capture_queue_descs = capture_queues_setting,
		.total_capture_queues = MTK_DIP_VIDEO_NODE_ID_CAPTURE_TOTAL_NUM,
	},
	{
		.name = MTK_DIP_DEV_DIP_REPROCESS_NAME,
		.id = MTK_DIP_PIPE_ID_REPROCESS,
		.master = MTK_DIP_VIDEO_NODE_ID_NO_MASTER,
		.output_queue_descs = reprocess_output_queues_setting,
		.total_output_queues = MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM,
		.capture_queue_descs = capture_queues_setting,
		.total_capture_queues = MTK_DIP_VIDEO_NODE_ID_CAPTURE_TOTAL_NUM,
	},
};

int mtk_dip_dev_v4l2_init(struct mtk_dip_dev *dip_dev)
{
	struct media_device *media_dev = &dip_dev->mdev;
	struct v4l2_device *v4l2_dev = &dip_dev->v4l2_dev;
	struct mtk_dip_smem_dev *smem_alloc_dev = &dip_dev->smem_alloc_dev;
	int i;
	int ret;

	ret = mtk_dip_dev_media_register(&dip_dev->pdev->dev,
					 media_dev,
					 MTK_DIP_DEV_DIP_MEDIA_MODEL_NAME);
	if (ret) {
		dev_err(&dip_dev->pdev->dev,
			"%s: media device register failed(%d)\n",
			__func__, ret);
		return ret;
	}

	ret = mtk_dip_dev_v4l2_register(&dip_dev->pdev->dev,
					media_dev,
					v4l2_dev);
	if (ret) {
		dev_err(&dip_dev->pdev->dev,
			"%s: v4l2 device register failed(%d)\n",
			__func__, ret);
		goto err_release_media_device;
	}

	ret = mtk_dip_smem_alloc_dev_init(smem_alloc_dev, &dip_dev->pdev->dev);
	if (ret) {
		dev_err(&dip_dev->pdev->dev,
			"%s: v4l2 device register failed(%d)\n",
			__func__, ret);
		goto err_release_v4l2_device;
	}

	for (i = 0; i < MTK_DIP_PIPE_ID_TOTAL_NUM; i++) {
		ret = mtk_dip_pipe_init(&dip_dev->dip_pipe[i], dip_dev,
					&pipe_settings[i],
					media_dev, v4l2_dev, smem_alloc_dev);
		if (ret) {
			dev_err(&dip_dev->pdev->dev,
				"%s: Pipe id(%d) init failed(%d)\n",
				dip_dev->dip_pipe[i].desc->name,
				i, ret);
			goto err_release_pipe;
		}
	}

	return 0;

err_release_pipe:
	for (i = i - 1; i >= 0; i--)
		mtk_dip_pipe_release(&dip_dev->dip_pipe[i]);

	mtk_dip_smem_alloc_dev_release(&dip_dev->smem_alloc_dev);

err_release_v4l2_device:
	v4l2_device_unregister(v4l2_dev);

err_release_media_device:
	media_device_unregister(media_dev);
	media_device_cleanup(media_dev);

	return ret;
}

void mtk_dip_dev_v4l2_release(struct mtk_dip_dev *dip_dev)
{
	int i;

	for (i = 0; i < MTK_DIP_PIPE_ID_TOTAL_NUM; i++)
		mtk_dip_pipe_release(&dip_dev->dip_pipe[i]);

	mtk_dip_smem_alloc_dev_release(&dip_dev->smem_alloc_dev);
	v4l2_device_unregister(&dip_dev->v4l2_dev);
	media_device_unregister(&dip_dev->mdev);
	media_device_cleanup(&dip_dev->mdev);
}

static int mtk_dip_probe(struct platform_device *pdev)
{
	struct mtk_dip_dev *dip_dev;
	struct mtk_dip_hw *dip_hw;
	struct device_node *node;
	struct platform_device *larb_pdev;
	int ret = 0;

	dip_dev = devm_kzalloc(&pdev->dev, sizeof(*dip_dev), GFP_KERNEL);
	if (!dip_dev)
		return -ENOMEM;

	dip_dev->pdev = pdev;
	dev_set_drvdata(&pdev->dev, dip_dev);
	dip_hw = &dip_dev->dip_hw;

	node = of_parse_phandle(pdev->dev.of_node, "mediatek,larb", 0);
	if (!node) {
		dev_err(&pdev->dev, "No mediatek,larb found");
		return -EINVAL;
	}

	larb_pdev = of_find_device_by_node(node);
	if (!larb_pdev) {
		dev_err(&pdev->dev, "No mediatek,larb device found");
		return -EINVAL;
	}

	dip_hw->clks[0].id = "larb5";
	dip_hw->clks[1].id = "dip";

	ret = devm_clk_bulk_get(&pdev->dev, MTK_DIP_CLK_NUM,
				dip_hw->clks);
	if (ret) {
		dev_err(&pdev->dev, "Failed to get LARB5 and DIP clks:%d\n",
			ret);
		return ret;
	}

	atomic_set(&dip_hw->dip_user_cnt, 0);
	atomic_set(&dip_hw->dip_stream_cnt, 0);
	atomic_set(&dip_hw->dip_enque_cnt, 0);
	atomic_set(&dip_hw->dip_state, 0);
	atomic_set(&dip_hw->num_composing, 0);
	atomic_set(&dip_hw->num_running, 0);
	mutex_init(&dip_hw->hw_op_lock);
	/* Limited by the co-processor side's stack size */
	sema_init(&dip_hw->sem, DIP_COMPOSING_MAX_NUM);

	ret = mtk_dip_hw_working_buf_pool_init(dip_hw);
	if (ret) {
		dev_err(&pdev->dev, "working buffer init failed(%d)\n", ret);
		return ret;
	}

	ret = mtk_dip_dev_v4l2_init(dip_dev);
	if (ret)
		dev_err(&pdev->dev, "v4l2 init failed(%d)\n", ret);

	pm_runtime_enable(&pdev->dev);

	return ret;
}

static int mtk_dip_remove(struct platform_device *pdev)
{
	struct mtk_dip_dev *dip_dev = dev_get_drvdata(&pdev->dev);

	mtk_dip_hw_working_buf_pool_release(&dip_dev->dip_hw);
	mtk_dip_dev_v4l2_release(dip_dev);
	pm_runtime_disable(&pdev->dev);
	mutex_destroy(&dip_dev->dip_hw.hw_op_lock);

	return 0;
}

static int __maybe_unused mtk_dip_pm_suspend(struct device *dev)
{
	struct mtk_dip_dev *dip_dev = dev_get_drvdata(dev);

	clk_bulk_disable_unprepare(MTK_DIP_CLK_NUM, dip_dev->dip_hw.clks);
	dev_dbg(dev, "%s: disabled dip clks\n", __func__);
	return 0;
}

static int __maybe_unused mtk_dip_pm_resume(struct device *dev)
{
	struct mtk_dip_dev *dip_dev = dev_get_drvdata(dev);
	int ret = clk_bulk_prepare_enable(MTK_DIP_CLK_NUM,
					  dip_dev->dip_hw.clks);
	if (ret) {
		dev_err(dev, "%s: failed to enable dip clks(%d)\n",
			__func__, ret);
		return ret;
	}
	dev_dbg(dev, "%s: enabled dip clks\n", __func__);

	ret = rproc_boot(dip_dev->dip_hw.rproc_handle);
	if (ret)
		dev_err(dev, "%s: FW load failed(rproc:%p):%d\n",
			__func__, dip_dev->dip_hw.rproc_handle,	ret);
	else
		dev_dbg(dev, "%s: FW loaded(rproc:%p)\n",
			__func__, dip_dev->dip_hw.rproc_handle);

	return ret;
}

static int __maybe_unused mtk_dip_suspend(struct device *dev)
{
	if (pm_runtime_suspended(dev)) {
		dev_dbg(dev, "%s: pm_runtime_suspended is true, no action\n",
			__func__);
		return 0;
	}

	return mtk_dip_pm_suspend(dev);
}

static int __maybe_unused mtk_dip_resume(struct device *dev)
{
	if (pm_runtime_suspended(dev)) {
		dev_dbg(dev, "%s: pm_runtime_suspended is true, no action\n",
			__func__);
		return 0;
	}

	return mtk_dip_pm_resume(dev);
}

static const struct dev_pm_ops mtk_dip_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(mtk_dip_suspend, mtk_dip_resume)
	SET_RUNTIME_PM_OPS(mtk_dip_suspend, mtk_dip_resume, NULL)
};

static const struct of_device_id mtk_dip_of_match[] = {
	{ .compatible = "mediatek,mt8183-dip", },
	{}
};
MODULE_DEVICE_TABLE(of, mtk_dip_of_match);

static struct platform_driver mtk_dip_driver = {
	.probe   = mtk_dip_probe,
	.remove  = mtk_dip_remove,
	.driver  = {
		.name = "camera-dip",
		.pm = &mtk_dip_pm_ops,
		.of_match_table = of_match_ptr(mtk_dip_of_match),
	}
};

module_platform_driver(mtk_dip_driver);

MODULE_DESCRIPTION("Mediatek Camera DIP V4L2 driver");
MODULE_LICENSE("GPL v2");
