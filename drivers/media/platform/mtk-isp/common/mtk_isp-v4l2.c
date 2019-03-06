/*
 * Copyright (c) 2018 Mediatek Corporation.
 * Copyright (c) 2017 Intel Corporation.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License version
 * 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * MTK_ISP-v4l2 is highly based on Intel IPU 3 chrome driver
 *
 */

#include <linux/module.h>
#include <linux/pm_runtime.h>
#include <linux/videodev2.h>
#include <media/v4l2-ioctl.h>
#include <media/videobuf2-dma-contig.h>
#include <media/v4l2-subdev.h>
#include <media/v4l2-event.h>
#include <linux/device.h>
#include <linux/platform_device.h>

#include "mtk_isp-dev.h"
#include "mtk_isp-v4l2.h"

#define ISP_SIZES 7

/* Sizes must be in increasing order */
static const struct v4l2_frmsize_discrete isp_sizes[ISP_SIZES] = {
	{  320, 240 },
	{  640, 480 },
	{ 1280, 720 },
	{ 1280, 960 },
	{ 1600, 1200 },
	{ 1920, 1080 },
	{ 2592, 1944 },
};

static long mtk_isp_v4l2_compat_ioctl32(struct file *file,
		unsigned int cmd, unsigned long arg);

static u32 mtk_isp_node_get_v4l2_cap
	(struct mtk_isp_ctx_queue *node_ctx);

static int mtk_isp_videoc_s_meta_fmt(struct file *file,
	 void *fh, struct v4l2_format *f);


static int mtk_isp_subdev_open(struct v4l2_subdev *sd,
	struct v4l2_subdev_fh *fh)
{
	struct mtk_isp_dev *isp_dev = mtk_isp_subdev_to_dev(sd);

	isp_dev->ctx.fh = fh;

	return mtk_isp_ctx_open(&isp_dev->ctx);
}

static int mtk_isp_subdev_close(struct v4l2_subdev *sd,
	struct v4l2_subdev_fh *fh)
{
	struct mtk_isp_dev *isp_dev = mtk_isp_subdev_to_dev(sd);

	return mtk_isp_ctx_release(&isp_dev->ctx);
}

static int mtk_isp_subdev_s_stream(struct v4l2_subdev *sd,
	int enable)
{
	int ret = 0;

	struct mtk_isp_dev *isp_dev = mtk_isp_subdev_to_dev(sd);

	if (enable) {
		ret = mtk_isp_ctx_streamon(&isp_dev->ctx);

		if (!ret)
			ret = mtk_isp_dev_queue_buffers(
				mtk_isp_ctx_to_dev(&isp_dev->ctx), true);
		if (ret)
			pr_err("failed to queue initial buffers (%d)", ret);
	}	else {
		ret = mtk_isp_ctx_streamoff(&isp_dev->ctx);
	}

	if (!ret)
		isp_dev->mem2mem2.streaming = enable;

	return ret;
}

static void v4l2_event_merge(const struct v4l2_event *old,
				struct v4l2_event *new)
{
	struct mtk_isp_dev_stat_event_data *old_evt_stat_data
		= (void *)old->u.data;
	struct mtk_isp_dev_stat_event_data *new_evt_stat_data
		= (void *)new->u.data;

	if (old->type == V4L2_EVENT_MTK_ISP_ENGINE_STATE &&
			new->type == V4L2_EVENT_MTK_ISP_ENGINE_STATE) {
		pr_debug("%s, merge IRQ, old(type(0x%x) frame no(%d) IRQ(0x%x) DMA(0x%x)), new(type(0x%x) frame_number(%d) IRQ(0x%x) DMA(0x%x))",
			__func__,
			old->type,
			old_evt_stat_data->frame_number,
			old_evt_stat_data->irq_status_mask,
			old_evt_stat_data->dma_status_mask,
			new->type,
			new_evt_stat_data->frame_number,
			new_evt_stat_data->irq_status_mask,
			new_evt_stat_data->dma_status_mask);

		/* merge IRQ event */
		new_evt_stat_data->irq_status_mask |=
			old_evt_stat_data->irq_status_mask;
		new_evt_stat_data->dma_status_mask |=
			old_evt_stat_data->dma_status_mask;
	}
}

static void v4l2_event_replace(struct v4l2_event *old,
				const struct v4l2_event *new)
{
	struct mtk_isp_dev_stat_event_data *old_evt_stat_data
		= (void *)old->u.data;
	struct mtk_isp_dev_stat_event_data *new_evt_stat_data
		= (void *)new->u.data;

	pr_debug("%s, old(frame no(%d) IRQ(0x%x) DMA(0x%x)), new(frame_number(%d) IRQ(0x%x) DMA(0x%x))",
		__func__,
		old_evt_stat_data->frame_number,
		old_evt_stat_data->irq_status_mask,
		old_evt_stat_data->dma_status_mask,
		new_evt_stat_data->frame_number,
		new_evt_stat_data->irq_status_mask,
		new_evt_stat_data->dma_status_mask);

	old_evt_stat_data->frame_number = new_evt_stat_data->frame_number;
	old_evt_stat_data->irq_status_mask = new_evt_stat_data->irq_status_mask;
	old_evt_stat_data->dma_status_mask = new_evt_stat_data->dma_status_mask;
}

static const struct v4l2_subscribed_event_ops v4l2_event_ops = {
	.merge = v4l2_event_merge,
	.replace = v4l2_event_replace,
};

int mtk_isp_subdev_subscribe_event(struct v4l2_subdev *subdev,
					struct v4l2_fh *fh,
					struct v4l2_event_subscription *sub)
{
	pr_info("sub type(%x)", sub->type);
	if (sub->type != V4L2_EVENT_PRIVATE_START &&
			sub->type != V4L2_EVENT_MTK_ISP_ENGINE_STATE &&
			sub->type != V4L2_EVENT_MTK_ISP_FRAME_DONE)
		return -EINVAL;
	/* currently we use the default depth of event queue */
	if (sub->type == V4L2_EVENT_MTK_ISP_ENGINE_STATE)
		return v4l2_event_subscribe(fh, sub, 2, &v4l2_event_ops);

	return v4l2_event_subscribe(fh, sub, 0, NULL);
}

int mtk_isp_subdev_unsubscribe_event(struct v4l2_subdev *subdev,
	struct v4l2_fh *fh,
	struct v4l2_event_subscription *sub)
{
	return v4l2_event_unsubscribe(fh, sub);
}

static int mtk_isp_link_setup(struct media_entity *entity,
	const struct media_pad *local,
	const struct media_pad *remote, u32 flags)
{
	struct mtk_isp_mem2mem2_device *m2m2 =
			container_of(entity,
			struct mtk_isp_mem2mem2_device, subdev.entity);
	struct mtk_isp_dev *isp_dev =
		container_of(m2m2, struct mtk_isp_dev, mem2mem2);

	u32 pad = local->index;

	pr_info("link setup: %d --> %d\n", pad, remote->index);

#if KERNEL_VERSION(4, 5, 0) >= MTK_ISP_KERNEL_BASE_VERSION
	WARN_ON(entity->type != MEDIA_ENT_T_V4L2_SUBDEV);
#else
	WARN_ON(entity->obj_type != MEDIA_ENTITY_TYPE_V4L2_SUBDEV);
#endif

	WARN_ON(pad >= m2m2->num_nodes);

	m2m2->nodes[pad].enabled = !!(flags & MEDIA_LNK_FL_ENABLED);

	/* queue_enable can be phase out in the future since */
	/* we don't have internal queue of each node in */
	/* v4l2 common module */
	isp_dev->queue_enabled[pad] = m2m2->nodes[pad].enabled;

	return 0;
}

static void mtk_isp_vb2_buf_queue(struct vb2_buffer *vb)
{
	struct mtk_isp_mem2mem2_device *m2m2 = vb2_get_drv_priv(vb->vb2_queue);

	struct mtk_isp_dev *mtk_isp_dev = mtk_isp_m2m_to_dev(m2m2);

	struct device *dev = &(mtk_isp_dev->pdev->dev);

	struct mtk_isp_dev_buffer *buf = NULL;

	struct vb2_v4l2_buffer *v4l2_buf = NULL;

	struct mtk_isp_dev_video_device *node =
		mtk_isp_vbq_to_isp_node(vb->vb2_queue);

	int queue = mtk_isp_dev_get_queue_id_of_dev_node(mtk_isp_dev, node);

	dev_dbg(dev,
		"queue vb2_buf: Node(%s) queue id(%d)\n",
		node->name,
		queue);

	if (queue < 0) {
		dev_err(m2m2->dev, "Invalid mtk_isp_dev node.\n");
		return;
	}

	if (mtk_isp_dev->ctx.mode == MTK_ISP_CTX_MODE_DEBUG_BYPASS_ALL) {
		dev_dbg(m2m2->dev, "By pass mode, just loop back the buffer\n");
		vb2_buffer_done(vb, VB2_BUF_STATE_DONE);
		return;
	}

	if (vb == NULL)
		pr_err("VB can't be null\n");

	buf = mtk_isp_vb2_buf_to_dev_buf(vb);

	if (buf == NULL)
		pr_err("buf can't be null\n");

	v4l2_buf = to_vb2_v4l2_buffer(vb);

	if (v4l2_buf == NULL)
		pr_err("v4l2_buf can't be null\n");

	mutex_lock(&mtk_isp_dev->lock);

	pr_err("init  mtk_isp_ctx_buf, sequence(%d)\n", v4l2_buf->sequence);

	/* the dma address will be filled in later frame buffer handling*/
	mtk_isp_ctx_buf_init(&buf->ctx_buf, queue, (dma_addr_t)0);
	pr_info("set mtk_isp_ctx_buf_init: user seq=%d\n",
		buf->ctx_buf.user_sequence);

	/* Added the buffer into the tracking list */
	list_add_tail(&buf->m2m2_buf.list,
			&m2m2->nodes[node - m2m2->nodes].buffers);
	mutex_unlock(&mtk_isp_dev->lock);

	/* Enqueue the buffer */
	if (mtk_isp_dev->mem2mem2.streaming) {
		pr_info("%s: mtk_isp_dev_queue_buffers\n",
		node->name);
		mtk_isp_dev_queue_buffers(mtk_isp_dev, false);
	}

}

#if KERNEL_VERSION(4, 5, 0) >= MTK_ISP_KERNEL_BASE_VERSION
static int mtk_isp_vb2_queue_setup(struct vb2_queue *vq,
				const void *parg,
				unsigned int *num_buffers,
				unsigned int *num_planes,
				unsigned int sizes[], void *alloc_ctxs[])
#else
static int mtk_isp_vb2_queue_setup(struct vb2_queue *vq,
				unsigned int *num_buffers,
				unsigned int *num_planes,
				unsigned int sizes[],
				struct device *alloc_devs[])
#endif
{
	struct mtk_isp_mem2mem2_device *m2m2 = vb2_get_drv_priv(vq);
	struct mtk_isp_dev_video_device *node =
		mtk_isp_vbq_to_isp_node(vq);
	struct mtk_isp_dev *isp_dev = mtk_isp_m2m_to_dev(m2m2);
	void *buf_alloc_ctx = NULL;

	/* Get V4L2 format with the following method */
	const struct v4l2_format *fmt = &node->vdev_fmt;

	*num_planes = 1;
	*num_buffers = clamp_val(*num_buffers, 1, VB2_MAX_FRAME);

	if (vq->type == V4L2_BUF_TYPE_META_CAPTURE ||
			vq->type == V4L2_BUF_TYPE_META_OUTPUT) {
		sizes[0] = fmt->fmt.meta.buffersize;
		buf_alloc_ctx = isp_dev->ctx.smem_vb2_alloc_ctx;
		pr_info("Select smem_vb2_alloc_ctx(%llx)\n",
			(unsigned long long) buf_alloc_ctx);
	} else {
		sizes[0] = fmt->fmt.pix_mp.plane_fmt[0].sizeimage;
		buf_alloc_ctx = isp_dev->ctx.img_vb2_alloc_ctx;
		pr_info("Select img_vb2_alloc_ctx(%llx)\n",
			(unsigned long long) buf_alloc_ctx);
	}

#if KERNEL_VERSION(4, 5, 0) >= MTK_ISP_KERNEL_BASE_VERSION
	alloc_ctxs[0] = buf_alloc_ctx;
#else
	alloc_devs[0] = (struct device *)buf_alloc_ctx;
#endif

	pr_info("mtk_isp_vb2_queue_setup:type(%d),size(%d),ctx(%llx)\n",
		vq->type, sizes[0], (unsigned long long)buf_alloc_ctx);

	/* Initialize buffer queue */
	INIT_LIST_HEAD(&node->buffers);

	return 0;
}

static bool
	mtk_isp_all_nodes_streaming(struct mtk_isp_mem2mem2_device *m2m2,
	struct mtk_isp_dev_video_device *except)
{
	int i;

	for (i = 0; i < m2m2->num_nodes; i++) {
		struct mtk_isp_dev_video_device *node = &m2m2->nodes[i];

		if (node == except)
			continue;
		if (node->enabled && !vb2_start_streaming_called(&node->vbq))
			return false;
	}

	return true;
}

static void mtk_isp_return_all_buffers(struct mtk_isp_mem2mem2_device *m2m2,
					struct mtk_isp_dev_video_device *node,
					enum vb2_buffer_state state)
{
	struct mtk_isp_dev *mtk_isp_dev = mtk_isp_m2m_to_dev(m2m2);
	struct mtk_isp_mem2mem2_buffer *b, *b0;

	/* Return all buffers */
	mutex_lock(&mtk_isp_dev->lock);
	list_for_each_entry_safe(b, b0, &node->buffers, list) {
		list_del(&b->list);
		vb2_buffer_done(&b->vbb.vb2_buf, state);
	}
	mutex_unlock(&mtk_isp_dev->lock);
}

static int mtk_isp_vb2_start_streaming(struct vb2_queue *vq, unsigned int count)
{
	struct mtk_isp_mem2mem2_device *m2m2 = vb2_get_drv_priv(vq);
	struct mtk_isp_dev_video_device *node =
		mtk_isp_vbq_to_isp_node(vq);
	int r;

	if (m2m2->streaming) {
		r = -EBUSY;
		goto fail_return_bufs;
	}

	if (!node->enabled) {
		pr_err("Node (%ld) is not enable\n", node - m2m2->nodes);
		r = -EINVAL;
		goto fail_return_bufs;
	}
#if KERNEL_VERSION(4, 5, 0) >= MTK_ISP_KERNEL_BASE_VERSION
	r = media_entity_pipeline_start(&node->vdev.entity, &m2m2->pipeline);
#else
	r = media_pipeline_start(&node->vdev.entity, &m2m2->pipeline);
#endif
	if (r < 0) {
		pr_err("Node (%ld) media_pipeline_start failed\n",
			node - m2m2->nodes);
		goto fail_return_bufs;
	}

	if (!mtk_isp_all_nodes_streaming(m2m2, node))
		return 0;

	/* Start streaming of the whole pipeline now */

	r = v4l2_subdev_call(&m2m2->subdev, video, s_stream, 1);
	if (r < 0) {
		pr_err("Node (%ld) v4l2_subdev_call s_stream failed\n",
			node - m2m2->nodes);
		goto fail_stop_pipeline;
	}
	return 0;

fail_stop_pipeline:
#if KERNEL_VERSION(4, 5, 0) >= MTK_ISP_KERNEL_BASE_VERSION
	media_entity_pipeline_stop(&node->vdev.entity);
#else
	media_pipeline_stop(&node->vdev.entity);
#endif
fail_return_bufs:
	mtk_isp_return_all_buffers(m2m2, node, VB2_BUF_STATE_QUEUED);

	return r;
}

static void mtk_isp_vb2_stop_streaming(struct vb2_queue *vq)
{
	struct mtk_isp_mem2mem2_device *m2m2 = vb2_get_drv_priv(vq);
	struct mtk_isp_dev_video_device *node =
		mtk_isp_vbq_to_isp_node(vq);
	int r;

	WARN_ON(!node->enabled);

	/* Was this the first node with streaming disabled? */
	if (mtk_isp_all_nodes_streaming(m2m2, node)) {
		/* Yes, really stop streaming now */
		r = v4l2_subdev_call(&m2m2->subdev, video, s_stream, 0);
		if (r)
			dev_err(m2m2->dev, "failed to stop streaming\n");
	}

	mtk_isp_return_all_buffers(m2m2, node, VB2_BUF_STATE_ERROR);
#if KERNEL_VERSION(4, 5, 0) >= MTK_ISP_KERNEL_BASE_VERSION
	media_entity_pipeline_stop(&node->vdev.entity);
#else
	media_pipeline_stop(&node->vdev.entity);
#endif
}

static int mtk_isp_videoc_querycap(struct file *file, void *fh,
					struct v4l2_capability *cap)
{
	struct mtk_isp_mem2mem2_device *m2m2 = video_drvdata(file);
	struct mtk_isp_dev_video_device *node = file_to_mtk_isp_node(file);
	struct mtk_isp_dev *isp_dev = mtk_isp_m2m_to_dev(m2m2);
	int queue_id =
		mtk_isp_dev_get_queue_id_of_dev_node(isp_dev, node);
	struct mtk_isp_ctx_queue *node_ctx = &isp_dev->ctx.queue[queue_id];

	strlcpy(cap->driver, m2m2->name, sizeof(cap->driver));
	strlcpy(cap->card, m2m2->model, sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info), "platform:%s", node->name);

	cap->device_caps =
		mtk_isp_node_get_v4l2_cap(node_ctx) | V4L2_CAP_STREAMING;
	cap->capabilities = cap->device_caps | V4L2_CAP_DEVICE_CAPS;

	return 0;
}

/* Propagate forward always the format from the CIO2 subdev */
static int mtk_isp_videoc_g_fmt(struct file *file, void *fh,
						 struct v4l2_format *f)
{
	struct mtk_isp_dev_video_device *node = file_to_mtk_isp_node(file);

	f->fmt = node->vdev_fmt.fmt;

	return 0;
}

static int mtk_isp_videoc_try_fmt(struct file *file,
	 void *fh,
	 struct v4l2_format *f)
{
	struct mtk_isp_mem2mem2_device *m2m2 = video_drvdata(file);
	struct mtk_isp_dev *isp_dev = mtk_isp_m2m_to_dev(m2m2);
	struct mtk_isp_ctx *dev_ctx = &isp_dev->ctx;
	struct mtk_isp_dev_video_device *node = file_to_mtk_isp_node(file);
	int queue_id =
		mtk_isp_dev_get_queue_id_of_dev_node(isp_dev, node);
	int ret = 0;

	ret = mtk_isp_ctx_fmt_set_img(dev_ctx, queue_id,
		&f->fmt.pix_mp,
		&node->vdev_fmt.fmt.pix_mp);

	/* Simply set the format to the node context in the initial version */
	if (ret) {
		pr_warn("Fmt(%d) not support for queue(%d), will load default fmt\n",
			f->fmt.pix_mp.pixelformat, queue_id);

		ret =	mtk_isp_ctx_format_load_default_fmt
			(&dev_ctx->queue[queue_id], f);
	}

	if (!ret) {
		node->vdev_fmt.fmt.pix_mp = f->fmt.pix_mp;
		dev_ctx->queue[queue_id].fmt.pix_mp = node->vdev_fmt.fmt.pix_mp;
	}

	return ret;
}

static int mtk_isp_videoc_s_fmt(struct file *file, void *fh,
						 struct v4l2_format *f)
{
	struct mtk_isp_mem2mem2_device *m2m2 = video_drvdata(file);
	struct mtk_isp_dev *isp_dev = mtk_isp_m2m_to_dev(m2m2);
	struct mtk_isp_ctx *dev_ctx = &isp_dev->ctx;
	struct mtk_isp_dev_video_device *node = file_to_mtk_isp_node(file);
	int queue_id = mtk_isp_dev_get_queue_id_of_dev_node(isp_dev, node);
	int ret = 0;

	ret = mtk_isp_ctx_fmt_set_img(dev_ctx, queue_id,
		&f->fmt.pix_mp,
		&node->vdev_fmt.fmt.pix_mp);

	/* Simply set the format to the node context in the initial version */
	if (!ret)
		dev_ctx->queue[queue_id].fmt.pix_mp = node->vdev_fmt.fmt.pix_mp;
	else
		dev_warn(&isp_dev->pdev->dev,
		"s_fmt, format not support\n");

	return ret;
}

static int mtk_isp_enum_framesizes(struct file *filp, void *priv,
		struct v4l2_frmsizeenum *sizes)
{
	struct mtk_isp_mem2mem2_device *m2m2 = video_drvdata(filp);
	struct mtk_isp_dev *isp_dev = mtk_isp_m2m_to_dev(m2m2);
	int i;

	dev_info(&isp_dev->pdev->dev, "%s", __func__);

	if (sizes->index >= ARRAY_SIZE(isp_sizes))
		return -EINVAL;

	for (i = 0; i < ARRAY_SIZE(isp_sizes); i++) {
		/* TODO: support pixel format judge */
		dev_info(&isp_dev->pdev->dev,
			"enum_framesizes, i(%d), sizes->index(%d)",
			i, sizes->index);

		if (sizes->index == i) {
			sizes->type = V4L2_FRMSIZE_TYPE_DISCRETE;
			sizes->discrete.width =
				isp_sizes[i].width;
			sizes->discrete.height =
				isp_sizes[i].height;
			return 0;
		}
	}

	return 0;
}

static int mtk_isp_meta_enum_format(struct file *file,
	 void *fh, struct v4l2_fmtdesc *f)
{
	struct mtk_isp_dev_video_device *node = file_to_mtk_isp_node(file);

	if (f->index > 0 || f->type != node->vbq.type)
		return -EINVAL;

	f->pixelformat = node->vdev_fmt.fmt.meta.dataformat;

	return 0;
}

static int mtk_isp_videoc_s_meta_fmt(struct file *file,
	 void *fh, struct v4l2_format *f)
{
	struct mtk_isp_mem2mem2_device *m2m2 = video_drvdata(file);
	struct mtk_isp_dev *isp_dev = mtk_isp_m2m_to_dev(m2m2);
	struct mtk_isp_ctx *dev_ctx = &isp_dev->ctx;
	struct mtk_isp_dev_video_device *node = file_to_mtk_isp_node(file);
	int queue_id = mtk_isp_dev_get_queue_id_of_dev_node(isp_dev, node);

	int ret = 0;

	if (f->type != node->vbq.type)
		return -EINVAL;

	ret = mtk_isp_ctx_format_load_default_fmt(&dev_ctx->queue[queue_id], f);

	if (!ret) {
		node->vdev_fmt.fmt.meta = f->fmt.meta;
		dev_ctx->queue[queue_id].fmt.meta = node->vdev_fmt.fmt.meta;
	} else {
		dev_warn(&isp_dev->pdev->dev,
		"s_meta_fm failed, format not support\n");
	}

	return ret;
}

static int mtk_isp_videoc_g_meta_fmt(struct file *file,
	 void *fh, struct v4l2_format *f)
{
	struct mtk_isp_dev_video_device *node = file_to_mtk_isp_node(file);

	if (f->type != node->vbq.type)
		return -EINVAL;

	f->fmt = node->vdev_fmt.fmt;

	return 0;
}

int mtk_isp_videoc_qbuf(struct file *file, void *priv, struct v4l2_buffer *p)
{
	struct video_device *vdev = video_devdata(file);
	struct vb2_buffer *vb;
	struct mtk_isp_dev_buffer *db;
	int r = 0;

	/* check if vb2 queue is busy */
	if (vdev->queue->owner
			&& vdev->queue->owner != file->private_data)
		return -EBUSY;

	/* Keep the value of sequence in v4l2_buffer */
	/* in ctx buf since vb2_qbuf will set it to 0 */
	vb = vdev->queue->bufs[p->index];

	if (vb) {
		db = mtk_isp_vb2_buf_to_dev_buf(vb);
		pr_info("qbuf: p:%llx,vb:%llx, db:%llx\n",
			(unsigned long long)p,
			(unsigned long long)vb,
			(unsigned long long)db);
		db->ctx_buf.user_sequence = p->sequence;
	}

	r = vb2_qbuf(vdev->queue, vdev->v4l2_dev->mdev, p);

	if (r)
		pr_err("vb2_qbuf failed(err=%d): buf idx(%d)\n",
		r, p->index);

	return r;

}
EXPORT_SYMBOL_GPL(mtk_isp_videoc_qbuf);

/******************** function pointers ********************/

/* subdev internal operations */
static const struct v4l2_subdev_internal_ops mtk_isp_subdev_internal_ops = {
	.open = mtk_isp_subdev_open,
	.close = mtk_isp_subdev_close,
};

static const struct v4l2_subdev_core_ops mtk_isp_subdev_core_ops = {
#if KERNEL_VERSION(4, 5, 0) >= MTK_ISP_KERNEL_BASE_VERSION
	.g_ext_ctrls = v4l2_subdev_g_ext_ctrls,
	.try_ext_ctrls = v4l2_subdev_try_ext_ctrls,
	.s_ext_ctrls = v4l2_subdev_s_ext_ctrls,
	.g_ctrl = v4l2_subdev_g_ctrl,
	.s_ctrl = v4l2_subdev_s_ctrl,
	.queryctrl = v4l2_subdev_queryctrl,
	.querymenu = v4l2_subdev_querymenu,
#endif
	.subscribe_event = mtk_isp_subdev_subscribe_event,
	.unsubscribe_event = mtk_isp_subdev_unsubscribe_event,
};

static const struct v4l2_subdev_video_ops mtk_isp_subdev_video_ops = {
	.s_stream = mtk_isp_subdev_s_stream,
};

static const struct v4l2_subdev_ops mtk_isp_subdev_ops = {
	.core = &mtk_isp_subdev_core_ops,
	.video = &mtk_isp_subdev_video_ops,
};

static const struct media_entity_operations mtk_isp_media_ops = {
	.link_setup = mtk_isp_link_setup,
	.link_validate = v4l2_subdev_link_validate,
};

static const struct vb2_ops mtk_isp_vb2_ops = {
	.buf_queue = mtk_isp_vb2_buf_queue,
	.queue_setup = mtk_isp_vb2_queue_setup,
	.start_streaming = mtk_isp_vb2_start_streaming,
	.stop_streaming = mtk_isp_vb2_stop_streaming,
	.wait_prepare = vb2_ops_wait_prepare,
	.wait_finish = vb2_ops_wait_finish,
};

static const struct v4l2_file_operations mtk_isp_v4l2_fops = {
	.unlocked_ioctl = video_ioctl2,
	.open = v4l2_fh_open,
	.release = vb2_fop_release,
	.poll = vb2_fop_poll,
	.mmap = vb2_fop_mmap,
#ifdef CONFIG_COMPAT
	.compat_ioctl32 = v4l2_compat_ioctl32,
#endif
};

static const struct v4l2_ioctl_ops mtk_isp_v4l2_ioctl_ops = {
	.vidioc_querycap = mtk_isp_videoc_querycap,
	.vidioc_enum_framesizes = mtk_isp_enum_framesizes,

	.vidioc_g_fmt_vid_cap_mplane = mtk_isp_videoc_g_fmt,
	.vidioc_s_fmt_vid_cap_mplane = mtk_isp_videoc_s_fmt,
	.vidioc_try_fmt_vid_cap_mplane = mtk_isp_videoc_try_fmt,

	.vidioc_g_fmt_vid_out_mplane = mtk_isp_videoc_g_fmt,
	.vidioc_s_fmt_vid_out_mplane = mtk_isp_videoc_s_fmt,
	.vidioc_try_fmt_vid_out_mplane = mtk_isp_videoc_try_fmt,

	/* buffer queue management */
	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = mtk_isp_videoc_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,
};

static const struct v4l2_ioctl_ops mtk_isp_v4l2_meta_ioctl_ops = {
	.vidioc_querycap = mtk_isp_videoc_querycap,

	.vidioc_enum_fmt_meta_cap = mtk_isp_meta_enum_format,
	.vidioc_g_fmt_meta_cap = mtk_isp_videoc_g_meta_fmt,
	.vidioc_s_fmt_meta_cap = mtk_isp_videoc_s_meta_fmt,
	.vidioc_try_fmt_meta_cap = mtk_isp_videoc_g_meta_fmt,

	.vidioc_enum_fmt_meta_out = mtk_isp_meta_enum_format,
	.vidioc_g_fmt_meta_out = mtk_isp_videoc_g_meta_fmt,
	.vidioc_s_fmt_meta_out = mtk_isp_videoc_s_meta_fmt,
	.vidioc_try_fmt_meta_out = mtk_isp_videoc_g_meta_fmt,

	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = mtk_isp_videoc_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,
};

static u32 mtk_isp_node_get_v4l2_cap(struct mtk_isp_ctx_queue *node_ctx)
{
	u32 cap = 0;

	if (node_ctx->desc.capture)
		if (node_ctx->desc.image)
			cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE;
		else
			cap = V4L2_CAP_META_CAPTURE;
	else
		if (node_ctx->desc.image)
			cap = V4L2_CAP_VIDEO_OUTPUT_MPLANE;
		else
			cap = V4L2_CAP_META_OUTPUT;

	return cap;
}

static u32 mtk_isp_node_get_format_type(struct mtk_isp_ctx_queue *node_ctx)
{
	u32 type;

	if (node_ctx->desc.capture)
		if (node_ctx->desc.image)
			type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
		else
			type = V4L2_BUF_TYPE_META_CAPTURE;
	else
		if (node_ctx->desc.image)
			type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
		else
			type = V4L2_BUF_TYPE_META_OUTPUT;

	return type;
}


static const struct v4l2_ioctl_ops *mtk_isp_node_get_ioctl_ops
	(struct mtk_isp_ctx_queue *node_ctx)
{
	const struct v4l2_ioctl_ops *ops = NULL;

	if (node_ctx->desc.image)
		ops = &mtk_isp_v4l2_ioctl_ops;
	else
		ops = &mtk_isp_v4l2_meta_ioctl_ops;
	return ops;
}

/* Config node's video properties */
/* according to the device context requirement */
static void mtk_isp_node_to_v4l2(struct mtk_isp_dev *isp_dev, u32 node,
struct video_device *vdev, struct v4l2_format *f)
{
	u32 cap;
	struct mtk_isp_ctx *device_ctx = &isp_dev->ctx;
	struct mtk_isp_ctx_queue *node_ctx = &device_ctx->queue[node];

	WARN_ON(node >= mtk_isp_dev_get_total_node(isp_dev));
	WARN_ON(node_ctx == NULL);

	/* set cap of the node */
	cap = mtk_isp_node_get_v4l2_cap(node_ctx);
	f->type = mtk_isp_node_get_format_type(node_ctx);
	vdev->ioctl_ops = mtk_isp_node_get_ioctl_ops(node_ctx);

	if (mtk_isp_ctx_format_load_default_fmt(&device_ctx->queue[node], f)) {
		dev_err(&isp_dev->pdev->dev,
		"Can't load default for node (%d): (%s)",
		node, device_ctx->queue[node].desc.name);
	}	else {
		if (device_ctx->queue[node].desc.image) {
			dev_dbg(&isp_dev->pdev->dev,
			"Node (%d): (%s), dfmt (f:0x%x w:%d: h:%d s:%d)\n",
			node, device_ctx->queue[node].desc.name,
			f->fmt.pix_mp.pixelformat,
			f->fmt.pix_mp.width,
			f->fmt.pix_mp.height,
			f->fmt.pix_mp.plane_fmt[0].sizeimage
			);
			node_ctx->fmt.pix_mp = f->fmt.pix_mp;
		} else {
			dev_info(&isp_dev->pdev->dev,
			"Node (%d): (%s), dfmt (f:0x%x s:%u)\n",
			node, device_ctx->queue[node].desc.name,
			f->fmt.meta.dataformat,
			f->fmt.meta.buffersize
			);
			node_ctx->fmt.meta = f->fmt.meta;
		}
	}

#if KERNEL_VERSION(4, 7, 0) < MTK_ISP_KERNEL_BASE_VERSION
	/* device_caps was supported after 4.7 */
	vdev->device_caps = V4L2_CAP_STREAMING | cap;
#endif
}

int mtk_isp_media_register(struct device *dev,
	struct media_device *media_dev,
	const char *model)
{
	int r = 0;

	media_dev->dev = dev;
	dev_info(dev, "setup media_dev.dev: %llx\n",
					(unsigned long long) media_dev->dev);

	strlcpy(media_dev->model, model,
		sizeof(media_dev->model));
	dev_info(dev, "setup media_dev.model: %s\n",
		media_dev->model);

	snprintf(media_dev->bus_info, sizeof(media_dev->bus_info),
		 "%s", dev_name(dev));
	dev_info(dev, "setup media_dev.bus_info: %s\n",
		media_dev->bus_info);

	media_dev->hw_revision = 0;
	dev_info(dev, "setup media_dev.hw_revision: %d\n",
		media_dev->hw_revision);

#if KERNEL_VERSION(4, 5, 0) <= MTK_ISP_KERNEL_BASE_VERSION
	dev_info(dev, "media_device_init: media_dev:%llx\n",
		(unsigned long long)media_dev);
	media_device_init(media_dev);
#endif

	pr_info("Register media device: %s, %llx",
		media_dev->model,
		(unsigned long long)media_dev);

	r = media_device_register(media_dev);

	if (r) {
		dev_err(dev, "failed to register media device (%d)\n", r);
		goto fail_v4l2_dev;
	}
	return 0;

fail_v4l2_dev:
	media_device_unregister(media_dev);
#if KERNEL_VERSION(4, 5, 0) <= MTK_ISP_KERNEL_BASE_VERSION
	media_device_cleanup(media_dev);
#endif

	return r;
}
EXPORT_SYMBOL_GPL(mtk_isp_media_register);

int mtk_isp_v4l2_register(struct device *dev,
	struct media_device *media_dev,
	struct v4l2_device *v4l2_dev,
	struct v4l2_ctrl_handler *ctrl_handler
	)
{
	int r = 0;
	/* Set up v4l2 device */
	v4l2_dev->mdev = media_dev;
	dev_info(dev, "setup v4l2_dev->mdev: %llx",
		(unsigned long long)v4l2_dev->mdev);
	v4l2_dev->ctrl_handler = ctrl_handler;
	dev_info(dev, "setup v4l2_dev->ctrl_handler: %llx",
		(unsigned long long)v4l2_dev->ctrl_handler);

	pr_info("Register v4l2 device: %llx",
		(unsigned long long)v4l2_dev);

	r = v4l2_device_register(dev, v4l2_dev);

	if (r) {
		dev_err(dev, "failed to register V4L2 device (%d)\n", r);
		goto fail_v4l2_dev;
	}

	return 0;

fail_v4l2_dev:
	media_device_unregister(media_dev);
#if KERNEL_VERSION(4, 5, 0) <= MTK_ISP_KERNEL_BASE_VERSION
	media_device_cleanup(media_dev);
#endif

	return r;
}
EXPORT_SYMBOL_GPL(mtk_isp_v4l2_register);

int mtk_isp_mem2mem2_v4l2_register(struct mtk_isp_dev *dev,
	struct media_device *media_dev,
	struct v4l2_device *v4l2_dev)
{
	struct mtk_isp_mem2mem2_device *m2m2 = &dev->mem2mem2;

	int i, r;

	/* If media_dev or v4l2_dev is not set, */
	/* use the default one in mtk_isp_dev */
	if (media_dev == NULL) {
		m2m2->media_dev = &dev->media_dev;
		r = mtk_isp_media_register(&dev->pdev->dev,
		m2m2->media_dev,
		m2m2->model);

	if (r) {
		dev_err(m2m2->dev, "failed to register media device (%d)\n", r);
		goto fail_media_dev;
	}
	} else {
		m2m2->media_dev = media_dev;
	}

	if (v4l2_dev == NULL) {
		m2m2->v4l2_dev = &dev->v4l2_dev;
		m2m2->v4l2_dev->ctrl_handler = &dev->ctx.ctrl_handler;
		r = mtk_isp_v4l2_register(&dev->pdev->dev,
			m2m2->media_dev,
			m2m2->v4l2_dev,
			m2m2->v4l2_dev->ctrl_handler);

	if (r) {
		dev_err(m2m2->dev, "failed to register V4L2 device (%d)\n", r);
		goto fail_v4l2_dev;
	}
	} else {
		m2m2->v4l2_dev = v4l2_dev;
	}

	/* Initialize miscellaneous variables */
	m2m2->streaming = false;
	m2m2->v4l2_file_ops = mtk_isp_v4l2_fops;

	/* Initialize subdev media entity */
	m2m2->subdev_pads = kzalloc(sizeof(*m2m2->subdev_pads) *
					m2m2->num_nodes, GFP_KERNEL);
	if (!m2m2->subdev_pads) {
		r = -ENOMEM;
		goto fail_subdev_pads;
	}
#if KERNEL_VERSION(4, 5, 0) >= MTK_ISP_KERNEL_BASE_VERSION
	r = media_entity_init(&m2m2->subdev.entity, m2m2->num_nodes,
						m2m2->subdev_pads, 0);
#else
	r = media_entity_pads_init(&m2m2->subdev.entity, m2m2->num_nodes,
					 m2m2->subdev_pads);
#endif
	if (r) {
		dev_err(m2m2->dev,
			"failed initialize subdev media entity (%d)\n", r);
		goto fail_media_entity;
	}

	/* Initialize subdev */
	v4l2_subdev_init(&m2m2->subdev, &mtk_isp_subdev_ops);

	m2m2->subdev.entity.function =
		MEDIA_ENT_F_PROC_VIDEO_PIXEL_FORMATTER;

	m2m2->subdev.entity.ops = &mtk_isp_media_ops;

	for (i = 0; i < m2m2->num_nodes; i++) {
		m2m2->subdev_pads[i].flags = m2m2->nodes[i].output ?
			MEDIA_PAD_FL_SINK : MEDIA_PAD_FL_SOURCE;
	}

	m2m2->subdev.flags
		= V4L2_SUBDEV_FL_HAS_DEVNODE | V4L2_SUBDEV_FL_HAS_EVENTS;
	snprintf(m2m2->subdev.name, sizeof(m2m2->subdev.name),
		 "%s", m2m2->name);
	v4l2_set_subdevdata(&m2m2->subdev, m2m2);
	m2m2->subdev.ctrl_handler = &dev->ctx.ctrl_handler;
	m2m2->subdev.internal_ops = &mtk_isp_subdev_internal_ops;

	pr_info("register subdev: %s\n", m2m2->subdev.name);
	r = v4l2_device_register_subdev(m2m2->v4l2_dev, &m2m2->subdev);
	if (r) {
		dev_err(m2m2->dev, "failed initialize subdev (%d)\n", r);
		goto fail_subdev;
	}
	r = v4l2_device_register_subdev_nodes(m2m2->v4l2_dev);
	if (r) {
		dev_err(m2m2->dev, "failed to register subdevs (%d)\n", r);
		goto fail_subdevs;
	}

	/* Create video nodes and links */
	for (i = 0; i < m2m2->num_nodes; i++) {
		struct mtk_isp_dev_video_device *node = &m2m2->nodes[i];
		struct video_device *vdev = &node->vdev;
		struct vb2_queue *vbq = &node->vbq;
		u32 flags;

		/* Initialize miscellaneous variables */
		mutex_init(&node->lock);
		INIT_LIST_HEAD(&node->buffers);

		/* Initialize formats to default values */
		mtk_isp_node_to_v4l2(dev, i, vdev, &node->vdev_fmt);

		/* Initialize media entities */
#if KERNEL_VERSION(4, 5, 0) >= MTK_ISP_KERNEL_BASE_VERSION
		r = media_entity_init(&vdev->entity, 1, &node->vdev_pad, 0);
#else
		r = media_entity_pads_init(&vdev->entity, 1, &node->vdev_pad);
#endif
		if (r) {
			dev_err(m2m2->dev,
				"failed initialize media entity (%d)\n", r);
			goto fail_vdev_media_entity;
		}
		node->vdev_pad.flags = node->output ?
			MEDIA_PAD_FL_SOURCE : MEDIA_PAD_FL_SINK;
		vdev->entity.ops = NULL;

		/* Initialize vbq */
		vbq->type = node->vdev_fmt.type;
		vbq->io_modes = VB2_MMAP | VB2_DMABUF;
		vbq->ops = &mtk_isp_vb2_ops;
		vbq->mem_ops = m2m2->vb2_mem_ops;
		m2m2->buf_struct_size = sizeof(struct mtk_isp_dev_buffer);
		vbq->buf_struct_size = m2m2->buf_struct_size;
		vbq->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
		vbq->min_buffers_needed = 0;	/* Can streamon w/o buffers */
		/* Put the process hub sub device in the vb2 private data*/
		vbq->drv_priv = m2m2;
		vbq->lock = &node->lock;
		r = vb2_queue_init(vbq);
		if (r) {
			dev_err(m2m2->dev,
				"failed to initialize video queue (%d)\n", r);
			goto fail_vdev;
		}

		/* Initialize vdev */
		snprintf(vdev->name, sizeof(vdev->name), "%s %s",
			 m2m2->name, node->name);
		vdev->release = video_device_release_empty;
		vdev->fops = &m2m2->v4l2_file_ops;
		vdev->lock = &node->lock;
		vdev->ctrl_handler = &dev->ctx.queue[i].ctrl_handler;
		vdev->v4l2_dev = m2m2->v4l2_dev;
		vdev->queue = &node->vbq;
		vdev->vfl_dir = node->output ? VFL_DIR_TX : VFL_DIR_RX;
		video_set_drvdata(vdev, m2m2);
		pr_info("register vdev: %s\n", vdev->name);
		r = video_register_device(vdev, VFL_TYPE_GRABBER, -1);
		if (r) {
			dev_err(m2m2->dev,
				"failed to register video device (%d)\n", r);
			goto fail_vdev;
		}

		if (vdev->cdev->ops) {
			memcpy((void *)&m2m2->fops, vdev->cdev->ops,
				sizeof(m2m2->fops));
			((struct file_operations *)&m2m2->fops)->compat_ioctl =
				mtk_isp_v4l2_compat_ioctl32;
			vdev->cdev->ops = &m2m2->fops;
		}

		/* Create link between video node and the subdev pad */
		flags = 0;
		if (node->enabled)
			flags |= MEDIA_LNK_FL_ENABLED;
		if (node->immutable)
			flags |= MEDIA_LNK_FL_IMMUTABLE;
		if (node->output) {
#if KERNEL_VERSION(4, 5, 0) >= MTK_ISP_KERNEL_BASE_VERSION
			r = media_entity_create_link(
#else
			r = media_create_pad_link(
#endif
						 &vdev->entity, 0,
						 &m2m2->subdev.entity,
						 i, flags);
		} else {
#if KERNEL_VERSION(4, 5, 0) >= MTK_ISP_KERNEL_BASE_VERSION
			r = media_entity_create_link(
#else
			r = media_create_pad_link(
#endif
						 &m2m2->subdev.entity,
						 i, &vdev->entity, 0,
						 flags);
		}
		if (r)
			goto fail_link;

	}

	return 0;

	for (; i >= 0; i--) {
fail_link:
		video_unregister_device(&m2m2->nodes[i].vdev);
fail_vdev:
		media_entity_cleanup(&m2m2->nodes[i].vdev.entity);
fail_vdev_media_entity:
		mutex_destroy(&m2m2->nodes[i].lock);
	}
fail_subdevs:
	v4l2_device_unregister_subdev(&m2m2->subdev);
fail_subdev:
	media_entity_cleanup(&m2m2->subdev.entity);
fail_media_entity:
	kfree(m2m2->subdev_pads);
fail_subdev_pads:
	v4l2_device_unregister(m2m2->v4l2_dev);
fail_v4l2_dev:
fail_media_dev:
	pr_err("fail_v4l2_dev: media_device_unregister and clenaup:%llx",
	(unsigned long long)m2m2->media_dev);
	media_device_unregister(m2m2->media_dev);
#if KERNEL_VERSION(4, 5, 0) <= MTK_ISP_KERNEL_BASE_VERSION
	media_device_cleanup(m2m2->media_dev);
#endif

	return r;
}
EXPORT_SYMBOL_GPL(mtk_isp_mem2mem2_v4l2_register);

int mtk_isp_v4l2_unregister(struct mtk_isp_dev *dev)
{
	struct mtk_isp_mem2mem2_device *m2m2 = &dev->mem2mem2;
	unsigned int i;

	for (i = 0; i < m2m2->num_nodes; i++) {
		video_unregister_device(&m2m2->nodes[i].vdev);
		media_entity_cleanup(&m2m2->nodes[i].vdev.entity);
		mutex_destroy(&m2m2->nodes[i].lock);
	}

	v4l2_device_unregister_subdev(&m2m2->subdev);
	media_entity_cleanup(&m2m2->subdev.entity);
	kfree(m2m2->subdev_pads);
	v4l2_device_unregister(m2m2->v4l2_dev);
	media_device_unregister(m2m2->media_dev);
#if KERNEL_VERSION(4, 5, 0) <= MTK_ISP_KERNEL_BASE_VERSION
	media_device_cleanup(m2m2->media_dev);
#endif

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_isp_v4l2_unregister);

void mtk_isp_v4l2_buffer_done(struct vb2_buffer *vb,
				 enum vb2_buffer_state state)
{
	struct mtk_isp_mem2mem2_buffer *b =
		container_of(vb, struct mtk_isp_mem2mem2_buffer, vbb.vb2_buf);

	list_del(&b->list);
	vb2_buffer_done(&b->vbb.vb2_buf, state);
}
EXPORT_SYMBOL_GPL(mtk_isp_v4l2_buffer_done);


/* We use sequence number in v4l2_buffer but it is */
/* not copied from userspace in v4l2_compat_ioctl32 handling */
/* flow. Therefore, I add the following 32 bits ioctl */
/* hanlding flow. */
#include <linux/compat.h>

/* Use the same argument order as copy_in_user */
#define assign_in_user(to, from)					\
({									\
	typeof(*from) __assign_tmp;					\
									\
	get_user(__assign_tmp, from) || put_user(__assign_tmp, to);	\
})

struct v4l2_buffer32 {
	__u32			index;
	__u32			type;	/* enum v4l2_buf_type */
	__u32			bytesused;
	__u32			flags;
	__u32			field;	/* enum v4l2_field */
	struct compat_timeval	timestamp;
	struct v4l2_timecode	timecode;
	__u32			sequence;

	/* memory location */
	__u32			memory;	/* enum v4l2_memory */
	union {
		__u32           offset;
		compat_long_t   userptr;
		compat_caddr_t  planes;
		__s32		fd;
	} m;
	__u32			length;
	__u32			reserved2;
	__u32			reserved;
};

struct v4l2_plane32 {
	__u32			bytesused;
	__u32			length;
	union {
		__u32		mem_offset;
		compat_long_t	userptr;
		__s32		fd;
	} m;
	__u32			data_offset;
	__u32			reserved[11];
};

static long native_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	long ret = -ENOIOCTLCMD;

	if (file->f_op->unlocked_ioctl)
		ret = file->f_op->unlocked_ioctl(file, cmd, arg);

	return ret;
}

static int bufsize_v4l2_buffer(struct v4l2_buffer32 __user *up, u32 *size)
{
	u32 type;
	u32 length;

	if (!access_ok(VERIFY_READ, up, sizeof(*up)) ||
	    get_user(type, &up->type) ||
	    get_user(length, &up->length))
		return -EFAULT;

	if (V4L2_TYPE_IS_MULTIPLANAR(type)) {
		if (length > VIDEO_MAX_PLANES)
			return -EINVAL;

		*size = length * sizeof(struct v4l2_plane);
	} else {
		*size = 0;
	}
	return 0;
}

static int get_v4l2_plane32(struct v4l2_plane __user *up,
			    struct v4l2_plane32 __user *up32,
			    enum v4l2_memory memory)
{
	compat_ulong_t p;

	if (copy_in_user(up, up32, 2 * sizeof(__u32)) ||
	    copy_in_user(&up->data_offset, &up32->data_offset,
			 sizeof(up->data_offset)))
		return -EFAULT;

	switch (memory) {
	case V4L2_MEMORY_MMAP:
	case V4L2_MEMORY_OVERLAY:
		if (copy_in_user(&up->m.mem_offset, &up32->m.mem_offset,
				 sizeof(up32->m.mem_offset)))
			return -EFAULT;
		break;
	case V4L2_MEMORY_USERPTR:
		if (get_user(p, &up32->m.userptr) ||
		    put_user((unsigned long)compat_ptr(p), &up->m.userptr))
			return -EFAULT;
		break;
	case V4L2_MEMORY_DMABUF:
		if (copy_in_user(&up->m.fd, &up32->m.fd, sizeof(up32->m.fd)))
			return -EFAULT;
		break;
	}

	return 0;
}

static int put_v4l2_plane32(struct v4l2_plane __user *up,
			    struct v4l2_plane32 __user *up32,
			    enum v4l2_memory memory)
{
	unsigned long p;

	if (copy_in_user(up32, up, 2 * sizeof(__u32)) ||
	    copy_in_user(&up32->data_offset, &up->data_offset,
			 sizeof(up->data_offset)))
		return -EFAULT;

	switch (memory) {
	case V4L2_MEMORY_MMAP:
	case V4L2_MEMORY_OVERLAY:
		if (copy_in_user(&up32->m.mem_offset, &up->m.mem_offset,
				 sizeof(up->m.mem_offset)))
			return -EFAULT;
		break;
	case V4L2_MEMORY_USERPTR:
		if (get_user(p, &up->m.userptr) ||
		    put_user((compat_ulong_t)ptr_to_compat((__force void *)p),
			     &up32->m.userptr))
			return -EFAULT;
		break;
	case V4L2_MEMORY_DMABUF:
		if (copy_in_user(&up32->m.fd, &up->m.fd, sizeof(up->m.fd)))
			return -EFAULT;
		break;
	}

	return 0;
}

static int get_v4l2_buffer32(struct v4l2_buffer __user *kp,
			     struct v4l2_buffer32 __user *up,
			     void __user *aux_buf, u32 aux_space)
{
	u32 type;
	u32 length;
	enum v4l2_memory memory;
	struct v4l2_plane32 __user *uplane32;
	struct v4l2_plane __user *uplane;
	compat_caddr_t p;
	int ret;

	pr_debug("%s start, sequence: %u,%u\n",
		__func__, up->sequence, kp->sequence);

	if (!access_ok(VERIFY_READ, up, sizeof(*up)) ||
	    assign_in_user(&kp->index, &up->index) ||
	    get_user(type, &up->type) ||
	    put_user(type, &kp->type) ||
	    assign_in_user(&kp->flags, &up->flags) ||
	    get_user(memory, &up->memory) ||
	    put_user(memory, &kp->memory) ||
	    get_user(length, &up->length) ||
	    put_user(length, &kp->length) ||
	    assign_in_user(&kp->sequence, &up->sequence))
		return -EFAULT;

	if (V4L2_TYPE_IS_OUTPUT(type))
		if (assign_in_user(&kp->bytesused, &up->bytesused) ||
		    assign_in_user(&kp->field, &up->field) ||
		    assign_in_user(&kp->timestamp.tv_sec,
				   &up->timestamp.tv_sec) ||
		    assign_in_user(&kp->timestamp.tv_usec,
				   &up->timestamp.tv_usec))
			return -EFAULT;

	if (V4L2_TYPE_IS_MULTIPLANAR(type)) {
		u32 num_planes = length;

		if (num_planes == 0) {
			/*
			 * num_planes == 0 is legal, e.g. when userspace doesn't
			 * need planes array on DQBUF
			 */
			return put_user(NULL, &kp->m.planes);
		}
		if (num_planes > VIDEO_MAX_PLANES)
			return -EINVAL;

		if (get_user(p, &up->m.planes))
			return -EFAULT;

		uplane32 = compat_ptr(p);
		if (!access_ok(VERIFY_READ, uplane32,
			       num_planes * sizeof(*uplane32)))
			return -EFAULT;

		if (aux_space < num_planes * sizeof(*uplane))
			return -EFAULT;

		uplane = aux_buf;
		if (put_user((__force struct v4l2_plane *)uplane,
			     &kp->m.planes))
			return -EFAULT;

		while (num_planes--) {
			ret = get_v4l2_plane32(uplane, uplane32, memory);
			if (ret)
				return ret;
			uplane++;
			uplane32++;
		}
	} else {
		switch (memory) {
		case V4L2_MEMORY_MMAP:
		case V4L2_MEMORY_OVERLAY:
			if (assign_in_user(&kp->m.offset, &up->m.offset))
				return -EFAULT;
			break;
		case V4L2_MEMORY_USERPTR: {
			compat_ulong_t userptr;

			if (get_user(userptr, &up->m.userptr) ||
			    put_user((unsigned long)compat_ptr(userptr),
				     &kp->m.userptr))
				return -EFAULT;
			break;
		}
		case V4L2_MEMORY_DMABUF:
			if (assign_in_user(&kp->m.fd, &up->m.fd))
				return -EFAULT;
			break;
		}
	}

	return 0;
}

static int put_v4l2_buffer32(struct v4l2_buffer __user *kp,
			     struct v4l2_buffer32 __user *up)
{
	u32 type;
	u32 length;
	enum v4l2_memory memory;
	struct v4l2_plane32 __user *uplane32;
	struct v4l2_plane __user *uplane;
	compat_caddr_t p;
	int ret;

	if (!access_ok(VERIFY_WRITE, up, sizeof(*up)) ||
	    assign_in_user(&up->index, &kp->index) ||
	    get_user(type, &kp->type) ||
	    put_user(type, &up->type) ||
	    assign_in_user(&up->flags, &kp->flags) ||
	    get_user(memory, &kp->memory) ||
	    put_user(memory, &up->memory))
		return -EFAULT;

	if (assign_in_user(&up->bytesused, &kp->bytesused) ||
	    assign_in_user(&up->field, &kp->field) ||
	    assign_in_user(&up->timestamp.tv_sec, &kp->timestamp.tv_sec) ||
	    assign_in_user(&up->timestamp.tv_usec, &kp->timestamp.tv_usec) ||
	    copy_in_user(&up->timecode, &kp->timecode, sizeof(kp->timecode)) ||
	    assign_in_user(&up->sequence, &kp->sequence) ||
	    assign_in_user(&up->reserved2, &kp->reserved2) ||
	    assign_in_user(&up->reserved, &kp->reserved) ||
	    get_user(length, &kp->length) ||
	    put_user(length, &up->length))
		return -EFAULT;

	if (V4L2_TYPE_IS_MULTIPLANAR(type)) {
		u32 num_planes = length;

		if (num_planes == 0)
			return 0;

		if (get_user(uplane,
			((__force struct v4l2_plane __user **)&kp->m.planes)))
			return -EFAULT;
		if (get_user(p, &up->m.planes))
			return -EFAULT;
		uplane32 = compat_ptr(p);

		while (num_planes--) {
			ret = put_v4l2_plane32(uplane, uplane32, memory);
			if (ret)
				return ret;
			++uplane;
			++uplane32;
		}
	} else {
		switch (memory) {
		case V4L2_MEMORY_MMAP:
		case V4L2_MEMORY_OVERLAY:
			if (assign_in_user(&up->m.offset, &kp->m.offset))
				return -EFAULT;
			break;
		case V4L2_MEMORY_USERPTR:
			if (assign_in_user(&up->m.userptr, &kp->m.userptr))
				return -EFAULT;
			break;
		case V4L2_MEMORY_DMABUF:
			if (assign_in_user(&up->m.fd, &kp->m.fd))
				return -EFAULT;
			break;
		}
	}

	return 0;
}

#define VIDIOC_QUERYBUF32	_IOWR('V',  9, struct v4l2_buffer32)
#define VIDIOC_QBUF32		_IOWR('V', 15, struct v4l2_buffer32)
#define VIDIOC_DQBUF32		_IOWR('V', 17, struct v4l2_buffer32)
#define VIDIOC_PREPARE_BUF32	_IOWR('V', 93, struct v4l2_buffer32)


static int alloc_userspace(unsigned int size, u32 aux_space,
			   void __user **up_native)
{
	*up_native = compat_alloc_user_space(size + aux_space);
	if (!*up_native)
		return -ENOMEM;
	if (clear_user(*up_native, size))
		return -EFAULT;
	return 0;
}

static long do_video_ioctl_with_v4l2_buffer(struct file *file,
	unsigned int cmd, unsigned long arg)
{
	void __user *up = compat_ptr(arg);
	void __user *up_native = NULL;
	void __user *aux_buf;
	u32 aux_space;
	int compatible_arg = 1;
	long err = 0;

	pr_debug("%s, cmd:%d", __func__, cmd);

	switch (cmd) {
	case VIDIOC_QUERYBUF32:
		cmd = VIDIOC_QUERYBUF;
		break;
	case VIDIOC_QBUF32:
		cmd = VIDIOC_QBUF;
		break;
	case VIDIOC_DQBUF32:
		cmd = VIDIOC_DQBUF;
		break;
	case VIDIOC_PREPARE_BUF32:
		cmd = VIDIOC_PREPARE_BUF;
		break;
	default:
		pr_err("%s can't support CMD(%d)\n", __func__, cmd);
		return -EINVAL;
	}

	err = bufsize_v4l2_buffer(up, &aux_space);
	if (!err)
		err = alloc_userspace(sizeof(struct v4l2_buffer),
				      aux_space, &up_native);
	if (!err) {
		aux_buf = up_native + sizeof(struct v4l2_buffer);
		err = get_v4l2_buffer32(up_native, up,
					aux_buf, aux_space);
	}
	compatible_arg = 0;

	if (err)
		return err;

	if (compatible_arg)
		err = native_ioctl(file, cmd, (unsigned long)up);
	else
		err = native_ioctl(file, cmd, (unsigned long)up_native);

	if (err == -ENOTTY)
		return err;

	err = put_v4l2_buffer32(up_native, up);

	return err;
}

static long mtk_isp_v4l2_compat_ioctl32(struct file *file,
		unsigned int cmd, unsigned long arg)
{
	struct video_device *vdev = video_devdata(file);
	long ret = -ENOIOCTLCMD;

	pr_debug("Called from 32 bits user prorgam: %s\n", __func__);

	if (cmd == VIDIOC_QUERYBUF32 ||
			cmd == VIDIOC_QBUF32 ||
			cmd == VIDIOC_DQBUF32 ||
			cmd == VIDIOC_PREPARE_BUF32) {
		if (!file->f_op->unlocked_ioctl)
			return ret;

		if (_IOC_TYPE(cmd) == 'V' && _IOC_NR(cmd) < BASE_VIDIOC_PRIVATE)
			ret = do_video_ioctl_with_v4l2_buffer(file, cmd, arg);
		else if (vdev->fops->compat_ioctl32)
			ret = vdev->fops->compat_ioctl32(file, cmd, arg);

		if (ret == -ENOIOCTLCMD)
			pr_debug("compat_ioctl32: unknown ioctl '%c', dir=%d, #%d (0x%08x)\n",
				 _IOC_TYPE(cmd), _IOC_DIR(cmd),
				 _IOC_NR(cmd), cmd);
	} else {
		pr_info("Call v4l2_compat_ioctl32, no v4l2_buffer conversion\n");
		ret = v4l2_compat_ioctl32(file, cmd, arg);
	}
	return ret;
}

