// SPDX-License-Identifier: GPL-2.0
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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * MTK_CAM-v4l2 is highly based on Intel IPU 3 chrome driver
 *
 */

#include <linux/module.h>
#include <linux/pm_runtime.h>
#include <linux/videodev2.h>
#include <media/v4l2-ioctl.h>
#include <media/videobuf2-dma-contig.h>
#include <media/v4l2-subdev.h>
#include <media/v4l2-event.h>
#include <media/v4l2-fwnode.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_graph.h>
#include <media/v4l2-common.h>
#include <media/media-entity.h>
#include <media/v4l2-async.h>

#include "mtk_cam.h"
#include "mtk_cam-dev.h"
#include "mtk_cam-v4l2.h"
#include "mtk_cam-v4l2-util.h"

#define CONFIG_MEDIATEK_MEDIA_REQUEST

#define MTK_CAM_SENSOR_MAIN_PAD_SRC 0
#define MTK_CAM_SENSOR_SUB_PAD_SRC 0
#define MTK_CAM_SENSOR_IF_PAD_MAIN_SINK 0
#define MTK_CAM_SENSOR_IF_PAD_SUB_SINK 1
#define MTK_CAM_SENSOR_IF_PAD_SRC 4
#define MTK_CAM_CIO_PAD_SINK 0

static u32 mtk_cam_node_get_v4l2_cap
	(struct mtk_cam_ctx_queue *node_ctx);

static int mtk_cam_videoc_s_meta_fmt(struct file *file,
				     void *fh, struct v4l2_format *f);

static int mtk_cam_subdev_open(struct v4l2_subdev *sd,
			       struct v4l2_subdev_fh *fh)
{
	struct mtk_cam_dev *isp_dev = mtk_cam_subdev_to_dev(sd);

	isp_dev->ctx.fh = fh;
	return mtk_cam_ctx_open(&isp_dev->ctx);
}

static int mtk_cam_subdev_close(struct v4l2_subdev *sd,
				struct v4l2_subdev_fh *fh)
{
	struct mtk_cam_dev *isp_dev = mtk_cam_subdev_to_dev(sd);

	return mtk_cam_ctx_release(&isp_dev->ctx);
}

static int mtk_cam_subdev_s_stream(struct v4l2_subdev *sd,
				   int enable)
{
	int ret = 0;
	struct mtk_cam_dev *isp_dev = mtk_cam_subdev_to_dev(sd);
	struct mtk_cam_io_connection *cio = &isp_dev->cio;

	if (enable) {
		/* Get sensor interace and sensor sub device */
		/* If the call succeeds, sensor if and sensor are filled */
		/* in isp_dev->cio->sensor_if and isp_dev->cio->sensor */
		ret = mtk_cam_v4l2_discover_sensor(isp_dev);
		if (ret) {
			dev_err(&isp_dev->pdev->dev,
				"no sensor or sensor if connected (%d)\n",
				ret);
			return -EPERM;
		}

		/* seninf must stream on first */
		ret = v4l2_subdev_call(cio->sensor_if, video, s_stream, 1);
		if (ret) {
			dev_err(&isp_dev->pdev->dev,
				"sensor-if(%s) stream on failed (%d)\n",
				cio->sensor_if->entity.name, ret);
			return -EPERM;
		}

		dev_dbg(&isp_dev->pdev->dev, "streamed on sensor-if(%s)\n",
			cio->sensor_if->entity.name);

		ret = v4l2_subdev_call(cio->sensor, video, s_stream, 1);
		if (ret) {
			dev_err(&isp_dev->pdev->dev,
				"sensor(%s) stream on failed (%d)\n",
				cio->sensor->entity.name, ret);
			return -EPERM;
		}

		dev_dbg(&isp_dev->pdev->dev, "streamed on sensor(%s)\n",
			cio->sensor->entity.name);

		ret = mtk_cam_ctx_streamon(&isp_dev->ctx);
		if (ret) {
			dev_err(&isp_dev->pdev->dev,
				"Pass 1 stream on failed (%d)\n", ret);
			return -EPERM;
		}

		isp_dev->mem2mem2.streaming = enable;

		ret = mtk_cam_dev_queue_buffers(isp_dev, true);
		if (ret)
			dev_err(&isp_dev->pdev->dev,
				"failed to queue initial buffers (%d)", ret);

		dev_dbg(&isp_dev->pdev->dev, "streamed on Pass 1\n");
	} else {
		if (cio->sensor) {
			ret = v4l2_subdev_call(cio->sensor, video, s_stream, 0);
			if (ret) {
				dev_err(&isp_dev->pdev->dev,
					"sensor(%s) stream off failed (%d)\n",
					cio->sensor->entity.name, ret);
			} else {
				dev_dbg(&isp_dev->pdev->dev,
					"streamed off sensor(%s)\n",
					cio->sensor->entity.name);
				cio->sensor = NULL;
			}
		} else {
			dev_err(&isp_dev->pdev->dev,
				"Can't find sensor connected\n");
		}

		if (cio->sensor_if) {
			ret = v4l2_subdev_call(cio->sensor_if, video,
					       s_stream, 0);
			if (ret) {
				dev_err(&isp_dev->pdev->dev,
					"sensor if(%s) stream off failed (%d)\n",
					cio->sensor_if->entity.name, ret);
			} else {
				dev_dbg(&isp_dev->pdev->dev,
					"streamed off sensor-if(%s)\n",
					cio->sensor_if->entity.name);
				cio->sensor_if = NULL;
			}
		} else {
			dev_err(&isp_dev->pdev->dev,
				"Can't find sensor-if connected\n");
		}

		ret = mtk_cam_ctx_streamoff(&isp_dev->ctx);
		if (ret) {
			dev_err(&isp_dev->pdev->dev,
				"Pass 1 stream off failed (%d)\n", ret);
			return -EPERM;
		}

		isp_dev->mem2mem2.streaming = false;

		dev_dbg(&isp_dev->pdev->dev, "streamed off Pass 1\n");
	}

	return 0;
}

static void v4l2_event_merge(const struct v4l2_event *old,
			     struct v4l2_event *new)
{
	struct mtk_cam_dev_stat_event_data *old_evt_stat_data =
		(void *)old->u.data;
	struct mtk_cam_dev_stat_event_data *new_evt_stat_data =
		(void *)new->u.data;

	if (old->type == V4L2_EVENT_MTK_CAM_ENGINE_STATE &&
	    new->type == V4L2_EVENT_MTK_CAM_ENGINE_STATE) {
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
	struct mtk_cam_dev_stat_event_data *old_evt_stat_data =
		(void *)old->u.data;
	struct mtk_cam_dev_stat_event_data *new_evt_stat_data =
		(void *)new->u.data;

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

int mtk_cam_subdev_subscribe_event(struct v4l2_subdev *subdev,
				   struct v4l2_fh *fh,
					struct v4l2_event_subscription *sub)
{
	pr_debug("sub type(%x)", sub->type);
	if (sub->type != V4L2_EVENT_PRIVATE_START &&
	    sub->type != V4L2_EVENT_MTK_CAM_ENGINE_STATE &&
			sub->type != V4L2_EVENT_MTK_CAM_FRAME_DONE)
		return -EINVAL;
	/* currently we use the default depth of event queue */
	if (sub->type == V4L2_EVENT_MTK_CAM_ENGINE_STATE)
		return v4l2_event_subscribe(fh, sub, 2, &v4l2_event_ops);

	return v4l2_event_subscribe(fh, sub, 0, NULL);
}

int mtk_cam_subdev_unsubscribe_event(struct v4l2_subdev *subdev,
				     struct v4l2_fh *fh,
	struct v4l2_event_subscription *sub)
{
	return v4l2_event_unsubscribe(fh, sub);
}

static int mtk_cam_link_setup(struct media_entity *entity,
			      const struct media_pad *local,
	const struct media_pad *remote, u32 flags)
{
	struct mtk_cam_mem2mem2_device *m2m2 =
		container_of(entity,
			     struct mtk_cam_mem2mem2_device,
			     subdev.entity);
	struct mtk_cam_dev *isp_dev = mtk_cam_m2m_to_dev(m2m2);

	u32 pad = local->index;

	pr_debug("link setup: %d --> %d\n", pad, remote->index);

	WARN_ON(entity->obj_type != MEDIA_ENTITY_TYPE_V4L2_SUBDEV);

	WARN_ON(pad >= m2m2->num_nodes);

	m2m2->nodes[pad].enabled = !!(flags & MEDIA_LNK_FL_ENABLED);

	/* queue_enable can be phase out in the future since */
	/* we don't have internal queue of each node in */
	/* v4l2 common module */
	isp_dev->queue_enabled[pad] = m2m2->nodes[pad].enabled;

	return 0;
}

static void mtk_cam_vb2_buf_queue(struct vb2_buffer *vb)
{
	struct mtk_cam_mem2mem2_device *m2m2 = vb2_get_drv_priv(vb->vb2_queue);

	struct mtk_cam_dev *mtk_cam_dev = mtk_cam_m2m_to_dev(m2m2);

	struct device *dev = &mtk_cam_dev->pdev->dev;

	struct mtk_cam_dev_buffer *buf = NULL;

	struct vb2_v4l2_buffer *v4l2_buf = NULL;

	struct mtk_cam_dev_video_device *node =
		mtk_cam_vbq_to_isp_node(vb->vb2_queue);

	int queue = mtk_cam_dev_get_queue_id_of_dev_node(mtk_cam_dev, node);

	dev_dbg(dev,
		"queue vb2_buf: Node(%s) queue id(%d)\n",
		node->name,
		queue);

	if (queue < 0) {
		dev_err(m2m2->dev, "Invalid mtk_cam_dev node.\n");
		return;
	}

	if (!vb)
		pr_err("VB can't be null\n");

	buf = mtk_cam_vb2_buf_to_dev_buf(vb);

	if (!buf)
		pr_err("buf can't be null\n");

	v4l2_buf = to_vb2_v4l2_buffer(vb);

	if (!v4l2_buf)
		pr_err("v4l2_buf can't be null\n");

	mutex_lock(&mtk_cam_dev->lock);

	pr_debug("init  mtk_cam_ctx_buf, sequence(%d)\n", v4l2_buf->sequence);

	/* the dma address will be filled in later frame buffer handling*/
	mtk_cam_ctx_buf_init(&buf->ctx_buf, queue, (dma_addr_t)0);
	pr_debug("set mtk_cam_ctx_buf_init: user seq=%d\n",
		 buf->ctx_buf.user_sequence);

	/* Added the buffer into the tracking list */
	list_add_tail(&buf->m2m2_buf.list,
		      &m2m2->nodes[node - m2m2->nodes].buffers);
	mutex_unlock(&mtk_cam_dev->lock);

	/* Enqueue the buffer */
	if (mtk_cam_dev->mem2mem2.streaming) {
		pr_debug("%s: mtk_cam_dev_queue_buffers\n",
			 node->name);
		mtk_cam_dev_queue_buffers(mtk_cam_dev, false);
	}
}

static int mtk_cam_vb2_queue_setup(struct vb2_queue *vq,
				   unsigned int *num_buffers,
				unsigned int *num_planes,
				unsigned int sizes[],
				struct device *alloc_devs[])
{
	struct mtk_cam_mem2mem2_device *m2m2 = vb2_get_drv_priv(vq);
	struct mtk_cam_dev_video_device *node =
		mtk_cam_vbq_to_isp_node(vq);
	struct mtk_cam_dev *isp_dev = mtk_cam_m2m_to_dev(m2m2);
	struct device *dev = &isp_dev->pdev->dev;
	void *buf_alloc_ctx = NULL;
	int queue_id = mtk_cam_dev_get_queue_id_of_dev_node(isp_dev, node);

	/* Get V4L2 format with the following method */
	const struct v4l2_format *fmt = &node->vdev_fmt;

	*num_planes = 1;
	*num_buffers = clamp_val(*num_buffers, 1, VB2_MAX_FRAME);

	if (isp_dev->ctx.queue[queue_id].desc.smem_alloc) {
		buf_alloc_ctx = isp_dev->ctx.smem_vb2_alloc_ctx;
		dev_dbg(dev, "Select smem_vb2_alloc_ctx(%llx)\n",
			(unsigned long long)buf_alloc_ctx);
	} else {
		buf_alloc_ctx = isp_dev->ctx.default_vb2_alloc_ctx;
		dev_dbg(dev, "Select default_vb2_alloc_ctx(%llx)\n",
			(unsigned long long)buf_alloc_ctx);
	}

#if 0
	vq->dma_attrs |= DMA_ATTR_NON_CONSISTENT;
	dev_dbg(dev, "queue(%d): cached mmap enabled\n", queue_id);
#endif

	if (vq->type == V4L2_BUF_TYPE_META_CAPTURE ||
	    vq->type == V4L2_BUF_TYPE_META_OUTPUT)
		sizes[0] = fmt->fmt.meta.buffersize;
	else
		sizes[0] = fmt->fmt.pix_mp.plane_fmt[0].sizeimage;

	alloc_devs[0] = (struct device *)buf_alloc_ctx;

	dev_dbg(dev, "queue(%d):type(%d),size(%d),alloc_ctx(%llx)\n",
		queue_id, vq->type, sizes[0],
		(unsigned long long)buf_alloc_ctx);

	/* Initialize buffer queue */
	INIT_LIST_HEAD(&node->buffers);

	return 0;
}

static bool
	mtk_cam_all_nodes_streaming(struct mtk_cam_mem2mem2_device *m2m2,
				    struct mtk_cam_dev_video_device *except)
{
	int i;

	for (i = 0; i < m2m2->num_nodes; i++) {
		struct mtk_cam_dev_video_device *node = &m2m2->nodes[i];

		if (node == except)
			continue;
		if (node->enabled && !vb2_start_streaming_called(&node->vbq))
			return false;
	}

	return true;
}

static void mtk_cam_return_all_buffers(struct mtk_cam_mem2mem2_device *m2m2,
				       struct mtk_cam_dev_video_device *node,
					enum vb2_buffer_state state)
{
	struct mtk_cam_dev *mtk_cam_dev = mtk_cam_m2m_to_dev(m2m2);
	struct mtk_cam_mem2mem2_buffer *b, *b0;

	/* Return all buffers */
	mutex_lock(&mtk_cam_dev->lock);
	list_for_each_entry_safe(b, b0, &node->buffers, list) {
		list_del(&b->list);
		vb2_buffer_done(&b->vbb.vb2_buf, state);
	}
	mutex_unlock(&mtk_cam_dev->lock);
}

static int mtk_cam_vb2_start_streaming(struct vb2_queue *vq, unsigned int count)
{
	struct mtk_cam_mem2mem2_device *m2m2 = vb2_get_drv_priv(vq);
	struct mtk_cam_dev_video_device *node =
		mtk_cam_vbq_to_isp_node(vq);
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

	r = media_pipeline_start(&node->vdev.entity, &m2m2->pipeline);
	if (r < 0) {
		pr_err("Node (%ld) media_pipeline_start failed\n",
		       node - m2m2->nodes);
		goto fail_return_bufs;
	}

	if (!mtk_cam_all_nodes_streaming(m2m2, node))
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
	media_pipeline_stop(&node->vdev.entity);
fail_return_bufs:
	mtk_cam_return_all_buffers(m2m2, node, VB2_BUF_STATE_QUEUED);

	return r;
}

static void mtk_cam_vb2_stop_streaming(struct vb2_queue *vq)
{
	struct mtk_cam_mem2mem2_device *m2m2 = vb2_get_drv_priv(vq);
	struct mtk_cam_dev_video_device *node =
		mtk_cam_vbq_to_isp_node(vq);
	int r;

	WARN_ON(!node->enabled);

	/* Was this the first node with streaming disabled? */
	if (mtk_cam_all_nodes_streaming(m2m2, node)) {
		/* Yes, really stop streaming now */
		r = v4l2_subdev_call(&m2m2->subdev, video, s_stream, 0);
		if (r)
			dev_err(m2m2->dev, "failed to stop streaming\n");
	}

	mtk_cam_return_all_buffers(m2m2, node, VB2_BUF_STATE_ERROR);
	media_pipeline_stop(&node->vdev.entity);
}

static int mtk_cam_videoc_querycap(struct file *file, void *fh,
				   struct v4l2_capability *cap)
{
	struct mtk_cam_mem2mem2_device *m2m2 = video_drvdata(file);
	struct mtk_cam_dev_video_device *node = file_to_mtk_cam_node(file);
	struct mtk_cam_dev *isp_dev = mtk_cam_m2m_to_dev(m2m2);
	int queue_id =
		mtk_cam_dev_get_queue_id_of_dev_node(isp_dev, node);
	struct mtk_cam_ctx_queue *node_ctx = &isp_dev->ctx.queue[queue_id];

	strlcpy(cap->driver, m2m2->name, sizeof(cap->driver));
	strlcpy(cap->card, m2m2->model, sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info), "platform:%s",
		 node->name);

	cap->device_caps =
		mtk_cam_node_get_v4l2_cap(node_ctx) | V4L2_CAP_STREAMING;
	cap->capabilities = cap->device_caps | V4L2_CAP_DEVICE_CAPS;

	return 0;
}

/* Propagate forward always the format from the mtk_cam_dev subdev */
static int mtk_cam_videoc_g_fmt(struct file *file, void *fh,
				struct v4l2_format *f)
{
	struct mtk_cam_dev_video_device *node = file_to_mtk_cam_node(file);

	f->fmt = node->vdev_fmt.fmt;

	return 0;
}

static int mtk_cam_videoc_try_fmt(struct file *file,
				  void *fh,
	 struct v4l2_format *f)
{
	struct mtk_cam_mem2mem2_device *m2m2 = video_drvdata(file);
	struct mtk_cam_dev *isp_dev = mtk_cam_m2m_to_dev(m2m2);
	struct mtk_cam_ctx *dev_ctx = &isp_dev->ctx;
	struct mtk_cam_dev_video_device *node = file_to_mtk_cam_node(file);
	int queue_id =
		mtk_cam_dev_get_queue_id_of_dev_node(isp_dev, node);
	int ret = 0;

	ret = mtk_cam_ctx_fmt_set_img(dev_ctx, queue_id,
				      &f->fmt.pix_mp,
		&node->vdev_fmt.fmt.pix_mp);

	/* Simply set the format to the node context in the initial version */
	if (ret) {
		pr_warn("Fmt(%d) not support for queue(%d), will load default fmt\n",
			f->fmt.pix_mp.pixelformat, queue_id);

		ret =	mtk_cam_ctx_format_load_default_fmt
			(&dev_ctx->queue[queue_id], f);
	}

	if (!ret) {
		node->vdev_fmt.fmt.pix_mp = f->fmt.pix_mp;
		dev_ctx->queue[queue_id].fmt.pix_mp = node->vdev_fmt.fmt.pix_mp;
	}

	return ret;
}

static int mtk_cam_videoc_s_fmt(struct file *file, void *fh,
				struct v4l2_format *f)
{
	struct mtk_cam_mem2mem2_device *m2m2 = video_drvdata(file);
	struct mtk_cam_dev *isp_dev = mtk_cam_m2m_to_dev(m2m2);
	struct mtk_cam_ctx *dev_ctx = &isp_dev->ctx;
	struct mtk_cam_dev_video_device *node = file_to_mtk_cam_node(file);
	int queue_id = mtk_cam_dev_get_queue_id_of_dev_node(isp_dev, node);
	int ret = 0;

	ret = mtk_cam_ctx_fmt_set_img(dev_ctx, queue_id,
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

static int mtk_cam_enum_framesizes(struct file *filp, void *priv,
				   struct v4l2_frmsizeenum *sizes)
{
	struct mtk_cam_mem2mem2_device *m2m2 = video_drvdata(filp);
	struct mtk_cam_dev *isp_dev = mtk_cam_m2m_to_dev(m2m2);
	struct mtk_cam_dev_video_device *node =
		file_to_mtk_cam_node(filp);
	int queue_id = mtk_cam_dev_get_queue_id_of_dev_node(isp_dev, node);

	if (sizes->index != 0)
		return -EINVAL;

	if (queue_id == MTK_CAM_CTX_P1_MAIN_STREAM_OUT) {
		sizes->type = V4L2_FRMSIZE_TYPE_CONTINUOUS;
		sizes->stepwise.max_width = CAM_B_MAX_WIDTH;
		sizes->stepwise.min_width = CAM_MIN_WIDTH;
		sizes->stepwise.max_height = CAM_B_MAX_HEIGHT;
		sizes->stepwise.min_height = CAM_MIN_HEIGHT;
		sizes->stepwise.step_height = 1;
		sizes->stepwise.step_width = 1;
	} else if (queue_id == MTK_CAM_CTX_P1_PACKED_BIN_OUT) {
		sizes->type = V4L2_FRMSIZE_TYPE_CONTINUOUS;
		sizes->stepwise.max_width = RRZ_MAX_WIDTH;
		sizes->stepwise.min_width = RRZ_MIN_WIDTH;
		sizes->stepwise.max_height = RRZ_MAX_HEIGHT;
		sizes->stepwise.min_height = RRZ_MIN_HEIGHT;
		sizes->stepwise.step_height = 1;
		sizes->stepwise.step_width = 1;
	}

	return 0;
}

static int mtk_cam_meta_enum_format(struct file *file,
				    void *fh, struct v4l2_fmtdesc *f)
{
	struct mtk_cam_dev_video_device *node = file_to_mtk_cam_node(file);

	if (f->index > 0 || f->type != node->vbq.type)
		return -EINVAL;

	f->pixelformat = node->vdev_fmt.fmt.meta.dataformat;

	return 0;
}

static int mtk_cam_videoc_s_meta_fmt(struct file *file,
				     void *fh, struct v4l2_format *f)
{
	struct mtk_cam_mem2mem2_device *m2m2 = video_drvdata(file);
	struct mtk_cam_dev *isp_dev = mtk_cam_m2m_to_dev(m2m2);
	struct mtk_cam_ctx *dev_ctx = &isp_dev->ctx;
	struct mtk_cam_dev_video_device *node = file_to_mtk_cam_node(file);
	int queue_id = mtk_cam_dev_get_queue_id_of_dev_node(isp_dev, node);

	int ret = 0;

	if (f->type != node->vbq.type)
		return -EINVAL;

	ret = mtk_cam_ctx_format_load_default_fmt(&dev_ctx->queue[queue_id], f);

	if (!ret) {
		node->vdev_fmt.fmt.meta = f->fmt.meta;
		dev_ctx->queue[queue_id].fmt.meta = node->vdev_fmt.fmt.meta;
	} else {
		dev_warn(&isp_dev->pdev->dev,
			 "s_meta_fm failed, format not support\n");
	}

	return ret;
}

static int mtk_cam_videoc_g_meta_fmt(struct file *file,
				     void *fh, struct v4l2_format *f)
{
	struct mtk_cam_dev_video_device *node = file_to_mtk_cam_node(file);

	if (f->type != node->vbq.type)
		return -EINVAL;

	f->fmt = node->vdev_fmt.fmt;

	return 0;
}

int mtk_cam_videoc_qbuf(struct file *file, void *priv, struct v4l2_buffer *p)
{
	struct video_device *vdev = video_devdata(file);
	struct vb2_buffer *vb;
	struct mtk_cam_dev_buffer *db;
	int r = 0;

	/* check if vb2 queue is busy */
	if (vdev->queue->owner &&
	    vdev->queue->owner != file->private_data)
		return -EBUSY;

	/* Keep the value of sequence in v4l2_buffer */
	/* in ctx buf since vb2_qbuf will set it to 0 */
	vb = vdev->queue->bufs[p->index];

	if (vb) {
		db = mtk_cam_vb2_buf_to_dev_buf(vb);
		pr_debug("qbuf: p:%llx,vb:%llx, db:%llx\n",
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
EXPORT_SYMBOL_GPL(mtk_cam_videoc_qbuf);

/******************** function pointers ********************/

/* subdev internal operations */
static const struct v4l2_subdev_internal_ops mtk_cam_subdev_internal_ops = {
	.open = mtk_cam_subdev_open,
	.close = mtk_cam_subdev_close,
};

static const struct v4l2_subdev_core_ops mtk_cam_subdev_core_ops = {
	.subscribe_event = mtk_cam_subdev_subscribe_event,
	.unsubscribe_event = mtk_cam_subdev_unsubscribe_event,
};

static const struct v4l2_subdev_video_ops mtk_cam_subdev_video_ops = {
	.s_stream = mtk_cam_subdev_s_stream,
};

static const struct v4l2_subdev_ops mtk_cam_subdev_ops = {
	.core = &mtk_cam_subdev_core_ops,
	.video = &mtk_cam_subdev_video_ops,
};

static const struct media_entity_operations mtk_cam_media_ops = {
	.link_setup = mtk_cam_link_setup,
	.link_validate = v4l2_subdev_link_validate,
};

#ifdef CONFIG_MEDIATEK_MEDIA_REQUEST
static void mtk_cam_vb2_buf_request_complete(struct vb2_buffer *vb)
{
	struct mtk_cam_mem2mem2_device *m2m2 = vb2_get_drv_priv(vb->vb2_queue);

	v4l2_ctrl_request_complete(vb->req_obj.req,
				   m2m2->v4l2_dev->ctrl_handler);
}
#endif

static const struct vb2_ops mtk_cam_vb2_ops = {
	.buf_queue = mtk_cam_vb2_buf_queue,
	.queue_setup = mtk_cam_vb2_queue_setup,
	.start_streaming = mtk_cam_vb2_start_streaming,
	.stop_streaming = mtk_cam_vb2_stop_streaming,
	.wait_prepare = vb2_ops_wait_prepare,
	.wait_finish = vb2_ops_wait_finish,
#ifdef CONFIG_MEDIATEK_MEDIA_REQUEST
	.buf_request_complete = mtk_cam_vb2_buf_request_complete,
#endif
};

static const struct v4l2_file_operations mtk_cam_v4l2_fops = {
	.unlocked_ioctl = video_ioctl2,
	.open = v4l2_fh_open,
	.release = vb2_fop_release,
	.poll = vb2_fop_poll,
	.mmap = vb2_fop_mmap,
#ifdef CONFIG_COMPAT
	.compat_ioctl32 = v4l2_compat_ioctl32,
#endif
};

static const struct v4l2_ioctl_ops mtk_cam_v4l2_ioctl_ops = {
	.vidioc_querycap = mtk_cam_videoc_querycap,
	.vidioc_enum_framesizes = mtk_cam_enum_framesizes,

	.vidioc_g_fmt_vid_cap_mplane = mtk_cam_videoc_g_fmt,
	.vidioc_s_fmt_vid_cap_mplane = mtk_cam_videoc_s_fmt,
	.vidioc_try_fmt_vid_cap_mplane = mtk_cam_videoc_try_fmt,

	.vidioc_g_fmt_vid_out_mplane = mtk_cam_videoc_g_fmt,
	.vidioc_s_fmt_vid_out_mplane = mtk_cam_videoc_s_fmt,
	.vidioc_try_fmt_vid_out_mplane = mtk_cam_videoc_try_fmt,

	/* buffer queue management */
	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = mtk_cam_videoc_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,
};

static const struct v4l2_ioctl_ops mtk_cam_v4l2_meta_ioctl_ops = {
	.vidioc_querycap = mtk_cam_videoc_querycap,

	.vidioc_enum_fmt_meta_cap = mtk_cam_meta_enum_format,
	.vidioc_g_fmt_meta_cap = mtk_cam_videoc_g_meta_fmt,
	.vidioc_s_fmt_meta_cap = mtk_cam_videoc_s_meta_fmt,
	.vidioc_try_fmt_meta_cap = mtk_cam_videoc_g_meta_fmt,

	.vidioc_enum_fmt_meta_out = mtk_cam_meta_enum_format,
	.vidioc_g_fmt_meta_out = mtk_cam_videoc_g_meta_fmt,
	.vidioc_s_fmt_meta_out = mtk_cam_videoc_s_meta_fmt,
	.vidioc_try_fmt_meta_out = mtk_cam_videoc_g_meta_fmt,

	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = mtk_cam_videoc_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,
};

static u32 mtk_cam_node_get_v4l2_cap(struct mtk_cam_ctx_queue *node_ctx)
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

static u32 mtk_cam_node_get_format_type(struct mtk_cam_ctx_queue *node_ctx)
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

static const struct v4l2_ioctl_ops *mtk_cam_node_get_ioctl_ops
	(struct mtk_cam_ctx_queue *node_ctx)
{
	const struct v4l2_ioctl_ops *ops = NULL;

	if (node_ctx->desc.image)
		ops = &mtk_cam_v4l2_ioctl_ops;
	else
		ops = &mtk_cam_v4l2_meta_ioctl_ops;
	return ops;
}

/* Config node's video properties */
/* according to the device context requirement */
static void mtk_cam_node_to_v4l2(struct mtk_cam_dev *isp_dev, u32 node,
				 struct video_device *vdev,
				 struct v4l2_format *f)
{
	u32 cap;
	struct mtk_cam_ctx *device_ctx = &isp_dev->ctx;
	struct mtk_cam_ctx_queue *node_ctx = &device_ctx->queue[node];

	WARN_ON(node >= mtk_cam_dev_get_total_node(isp_dev));
	WARN_ON(!node_ctx);

	/* set cap of the node */
	cap = mtk_cam_node_get_v4l2_cap(node_ctx);
	f->type = mtk_cam_node_get_format_type(node_ctx);
	vdev->ioctl_ops = mtk_cam_node_get_ioctl_ops(node_ctx);

	if (mtk_cam_ctx_format_load_default_fmt(&device_ctx->queue[node], f)) {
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
			dev_dbg(&isp_dev->pdev->dev,
				"Node (%d): (%s), dfmt (f:0x%x s:%u)\n",
			node, device_ctx->queue[node].desc.name,
			f->fmt.meta.dataformat,
			f->fmt.meta.buffersize
			);
			node_ctx->fmt.meta = f->fmt.meta;
		}
	}

	vdev->device_caps = V4L2_CAP_STREAMING | cap;
}

#ifdef CONFIG_MEDIATEK_MEDIA_REQUEST
static const struct media_device_ops mtk_cam_media_req_ops = {
	.req_validate = vb2_request_validate,
	.req_queue = vb2_request_queue,
};
#endif

int mtk_cam_media_register(struct device *dev,
			   struct media_device *media_dev,
	const char *model)
{
	int r = 0;

	media_dev->dev = dev;
	dev_dbg(dev, "setup media_dev.dev: %llx\n",
		(unsigned long long)media_dev->dev);

	strlcpy(media_dev->model, model,
		sizeof(media_dev->model));
	dev_dbg(dev, "setup media_dev.model: %s\n",
		media_dev->model);

	snprintf(media_dev->bus_info, sizeof(media_dev->bus_info),
		 "%s", dev_name(dev));
	dev_dbg(dev, "setup media_dev.bus_info: %s\n",
		media_dev->bus_info);

	media_dev->hw_revision = 0;
	dev_dbg(dev, "setup media_dev.hw_revision: %d\n",
		media_dev->hw_revision);

	dev_dbg(dev, "media_device_init: media_dev:%llx\n",
		(unsigned long long)media_dev);
	media_device_init(media_dev);

#ifdef CONFIG_MEDIATEK_MEDIA_REQUEST
	media_dev->ops = &mtk_cam_media_req_ops;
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
	media_device_cleanup(media_dev);

	return r;
}
EXPORT_SYMBOL_GPL(mtk_cam_media_register);

int mtk_cam_v4l2_register(struct device *dev,
			  struct media_device *media_dev,
	struct v4l2_device *v4l2_dev,
	struct v4l2_ctrl_handler *ctrl_handler
	)
{
	int r = 0;
	/* Set up v4l2 device */
	v4l2_dev->mdev = media_dev;
	dev_dbg(dev, "setup v4l2_dev->mdev: %llx",
		(unsigned long long)v4l2_dev->mdev);
	v4l2_dev->ctrl_handler = ctrl_handler;
	dev_dbg(dev, "setup v4l2_dev->ctrl_handler: %llx",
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
	media_device_cleanup(media_dev);

	return r;
}
EXPORT_SYMBOL_GPL(mtk_cam_v4l2_register);

int mtk_cam_mem2mem2_v4l2_register(struct mtk_cam_dev *dev,
				   struct media_device *media_dev,
	struct v4l2_device *v4l2_dev)
{
	struct mtk_cam_mem2mem2_device *m2m2 = &dev->mem2mem2;

	int i, r;

	/* If media_dev or v4l2_dev is not set, */
	/* use the default one in mtk_cam_dev */
	if (!media_dev) {
		m2m2->media_dev = &dev->media_dev;
		r = mtk_cam_media_register(&dev->pdev->dev,
					   m2m2->media_dev,
					   m2m2->model);

		if (r) {
			dev_err(m2m2->dev,
				"failed to register media device (%d)\n", r);
			goto fail_media_dev;
		}
	} else {
		m2m2->media_dev = media_dev;
	}

	if (!v4l2_dev) {
		m2m2->v4l2_dev = &dev->v4l2_dev;
		r = mtk_cam_v4l2_register(&dev->pdev->dev,
					  m2m2->media_dev,
			m2m2->v4l2_dev,
			&dev->ctx.ctrl_handler);

		if (r) {
			dev_err(m2m2->dev,
				"failed to register V4L2 device (%d)\n", r);
			goto fail_v4l2_dev;
		}
	} else {
		m2m2->v4l2_dev = v4l2_dev;
	}

	/* Initialize miscellaneous variables */
	m2m2->streaming = false;
	m2m2->v4l2_file_ops = mtk_cam_v4l2_fops;

	/* Initialize subdev media entity */
	m2m2->subdev_pads = kcalloc(m2m2->num_nodes,
				    sizeof(*m2m2->subdev_pads), GFP_KERNEL);
	if (!m2m2->subdev_pads) {
		r = -ENOMEM;
		goto fail_subdev_pads;
	}

	r = media_entity_pads_init(&m2m2->subdev.entity, m2m2->num_nodes,
				   m2m2->subdev_pads);
	if (r) {
		dev_err(m2m2->dev,
			"failed initialize subdev media entity (%d)\n", r);
		goto fail_media_entity;
	}

	/* Initialize subdev */
	v4l2_subdev_init(&m2m2->subdev, &mtk_cam_subdev_ops);

	m2m2->subdev.entity.function =
		MEDIA_ENT_F_PROC_VIDEO_PIXEL_FORMATTER;

	m2m2->subdev.entity.ops = &mtk_cam_media_ops;

	for (i = 0; i < m2m2->num_nodes; i++) {
		m2m2->subdev_pads[i].flags = m2m2->nodes[i].output ?
			MEDIA_PAD_FL_SINK : MEDIA_PAD_FL_SOURCE;
	}

	m2m2->subdev.flags =
		V4L2_SUBDEV_FL_HAS_DEVNODE | V4L2_SUBDEV_FL_HAS_EVENTS;
	snprintf(m2m2->subdev.name, sizeof(m2m2->subdev.name),
		 "%s", m2m2->name);
	v4l2_set_subdevdata(&m2m2->subdev, m2m2);
	m2m2->subdev.ctrl_handler = &dev->ctx.ctrl_handler;
	m2m2->subdev.internal_ops = &mtk_cam_subdev_internal_ops;

	pr_info("register subdev: %s\n", m2m2->subdev.name);
	r = v4l2_device_register_subdev(m2m2->v4l2_dev, &m2m2->subdev);
	if (r) {
		dev_err(m2m2->dev, "failed initialize subdev (%d)\n", r);
		goto fail_subdev;
	}

	/* Create video nodes and links */
	for (i = 0; i < m2m2->num_nodes; i++) {
		struct mtk_cam_dev_video_device *node = &m2m2->nodes[i];
		struct video_device *vdev = &node->vdev;
		struct vb2_queue *vbq = &node->vbq;
		u32 flags;

		/* Initialize miscellaneous variables */
		mutex_init(&node->lock);
		INIT_LIST_HEAD(&node->buffers);

		/* Initialize formats to default values */
		mtk_cam_node_to_v4l2(dev, i, vdev, &node->vdev_fmt);

		/* Initialize media entities */
		r = media_entity_pads_init(&vdev->entity, 1, &node->vdev_pad);
		if (r) {
			dev_err(m2m2->dev,
				"failed initialize media entity (%d)\n", r);
			goto fail_vdev_media_entity;
		}
		node->vdev_pad.flags = node->output ?
			MEDIA_PAD_FL_SOURCE : MEDIA_PAD_FL_SINK;
		vdev->entity.ops = NULL;
		if (node->vdev_fmt.type == V4L2_BUF_TYPE_META_CAPTURE)
			vdev->entity.function =
				MEDIA_ENT_F_PROC_VIDEO_STATISTICS;

		/* Initialize vbq */
		vbq->type = node->vdev_fmt.type;
		vbq->io_modes = VB2_MMAP | VB2_DMABUF;
		vbq->ops = &mtk_cam_vb2_ops;
		vbq->mem_ops = m2m2->vb2_mem_ops;
		m2m2->buf_struct_size = sizeof(struct mtk_cam_dev_buffer);
		vbq->buf_struct_size = m2m2->buf_struct_size;
		vbq->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
		vbq->min_buffers_needed = 0;	/* Can streamon w/o buffers */
		/* Put the process hub sub device in the vb2 private data*/
		vbq->drv_priv = m2m2;
		vbq->lock = &node->lock;
#ifdef CONFIG_MEDIATEK_MEDIA_REQUEST
		vbq->supports_requests = true;
#endif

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
		vdev->v4l2_dev = m2m2->v4l2_dev;
		vdev->ctrl_handler = &dev->ctx.queue[i].ctrl_handler;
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
			vdev->cdev->ops = &m2m2->fops;
		}

		/* Create link between video node and the subdev pad */
		flags = 0;
		if (node->enabled)
			flags |= MEDIA_LNK_FL_ENABLED;
		if (node->immutable)
			flags |= MEDIA_LNK_FL_IMMUTABLE;
		if (node->output) {
			r = media_create_pad_link(&vdev->entity, 0,
						  &m2m2->subdev.entity,
						  i, flags);
		} else {
			r = media_create_pad_link(&m2m2->subdev.entity,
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
	media_device_cleanup(m2m2->media_dev);

	return r;
}
EXPORT_SYMBOL_GPL(mtk_cam_mem2mem2_v4l2_register);

int mtk_cam_v4l2_unregister(struct mtk_cam_dev *dev)
{
	struct mtk_cam_mem2mem2_device *m2m2 = &dev->mem2mem2;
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
	media_device_cleanup(m2m2->media_dev);

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_cam_v4l2_unregister);

void mtk_cam_v4l2_buffer_done(struct vb2_buffer *vb,
			      enum vb2_buffer_state state)
{
	struct mtk_cam_mem2mem2_buffer *b =
		container_of(vb, struct mtk_cam_mem2mem2_buffer, vbb.vb2_buf);

	list_del(&b->list);
	vb2_buffer_done(&b->vbb.vb2_buf, state);
}
EXPORT_SYMBOL_GPL(mtk_cam_v4l2_buffer_done);

/* link setup from cio_conn to sersor interface */
int mtk_cam_cio_link_setup(struct media_entity *entity,
			   const struct media_pad *local,
			   const struct media_pad *remote,
			   u32 flags)
{
	struct mtk_cam_io_connection *cio;
	struct media_entity *entity_sensor_cio = local->entity;

	if (!entity_sensor_cio) {
		dev_err(NULL, "entity_sensor_cio(%d) can't be found\n",
			local, remote->index);
		return -EINVAL;
	}

	cio = container_of(entity_sensor_cio,
			   struct mtk_cam_io_connection, subdev.entity);

	dev_dbg(&cio->pdev->dev, "link setup: %d --> %d\n",
		local, remote->index);

	if (!(flags & MEDIA_LNK_FL_ENABLED)) {
		dev_dbg(&cio->pdev->dev,
			"Disabled pipeline to sensor IF (%s)\n",
			 entity->name);
		cio->enable = false;
	} else {
		dev_dbg(&cio->pdev->dev,
			"Enabled pipeline to sensor IF (%s)\n",
			 entity->name);
		cio->enable = true;
	}
	return 0;
}

struct sensor_async_subdev {
	struct v4l2_async_subdev asd;
};

static const struct v4l2_subdev_ops mtk_cam_cio_subdev_ops = {
};

static const struct media_entity_operations mtk_cam_cio_media_ops = {
	.link_setup = mtk_cam_cio_link_setup,
	.link_validate = v4l2_subdev_link_validate,
};

static int mtk_cam_dev_notifier_bound(struct v4l2_async_notifier *notifier,
				      struct v4l2_subdev *sd,
			       struct v4l2_async_subdev *asd)
{
	struct mtk_cam_dev *isp_dev =
		container_of(notifier, struct mtk_cam_dev, notifier);
	struct device *dev = &isp_dev->pdev->dev;

	dev_dbg(dev, "%s bound\n", sd->entity.name);
	pr_info("mtk_cam %s bound\n", sd->entity.name);

	return 0;
}

static void mtk_cam_dev_notifier_unbind(struct v4l2_async_notifier *notifier,
					struct v4l2_subdev *sd,
				 struct v4l2_async_subdev *asd)
{
	struct mtk_cam_dev *isp_dev =
		container_of(notifier, struct mtk_cam_dev, notifier);
	struct device *dev = &isp_dev->pdev->dev;

	dev_dbg(dev, "%s unbound\n", sd->entity.name);
}

static struct v4l2_subdev *get_subdev_by_name(struct mtk_cam_dev *isp_dev,
					      char *name)
{
	struct device_node *node;
	struct v4l2_subdev *sd = NULL;

	list_for_each_entry(sd, &isp_dev->v4l2_dev.subdevs, list) {
		if (!(sd->flags & V4L2_SUBDEV_FL_HAS_DEVNODE))
			continue;
		node = to_of_node(sd->fwnode);
		if (node) {
			if (!strcmp(node->name, name))
				return sd;
		}
	}
	return NULL;
}

static int mtk_cam_dev_notifier_complete(struct v4l2_async_notifier *notifier)
{
	struct mtk_cam_dev *isp_dev =
		container_of(notifier, struct mtk_cam_dev, notifier);
	struct device *dev = &isp_dev->pdev->dev;
	struct mtk_cam_io_connection *cio = &isp_dev->cio;
	struct v4l2_subdev *sd;
	struct v4l2_subdev *src_sd, *sink_sd;
	struct device_node *node;
	int r = 0;

	dev_dbg(dev, "Complete the v4l2 registration\n");

	r = media_entity_pads_init(&cio->subdev.entity, MTK_CAM_IO_CON_PADS,
				   cio->subdev_pads);
	if (r) {
		dev_err(dev,
			"failed initialize cio subdev (%d)\n", r);
		return -EINVAL;
	}

	v4l2_subdev_init(&cio->subdev, &mtk_cam_cio_subdev_ops);

	cio->name = "cam-io";
	cio->subdev.entity.function = MEDIA_ENT_F_PROC_VIDEO_PIXEL_FORMATTER;
	cio->subdev.entity.ops = &mtk_cam_cio_media_ops;
	cio->subdev.flags = V4L2_SUBDEV_FL_HAS_DEVNODE;
	snprintf(cio->subdev.name, sizeof(cio->subdev.name),
		 "%s", cio->name);

	v4l2_set_subdevdata(&cio->subdev, cio);

	r = v4l2_device_register_subdev(&isp_dev->v4l2_dev,	&cio->subdev);
	if (r) {
		dev_err(dev, "Unable to v4l2_device_register_subdev\n");
		goto complete_out;
	}

	r = v4l2_device_register_subdev_nodes(&isp_dev->v4l2_dev);
	if (r) {
		dev_err(dev, "Unable to v4l2_device_register_subdev_nodes\n");
		goto complete_out;
	}

	/* Links among sensor, sensor interface and cio */
	list_for_each_entry(sd, &isp_dev->v4l2_dev.subdevs, list) {
		if (!(sd->flags & V4L2_SUBDEV_FL_HAS_DEVNODE))
			continue;
		node = to_of_node(sd->fwnode);
		if (node)
			sd->entity.name = node->name;
	}

	src_sd = get_subdev_by_name(isp_dev, "sensor_main");
	sink_sd = get_subdev_by_name(isp_dev, "seninf");

	if (src_sd && sink_sd) {
		dev_dbg(dev, "Link create: %s --> %s\n",
			src_sd->entity.name, sink_sd->entity.name);
		r = media_create_pad_link(&src_sd->entity,
					  MTK_CAM_SENSOR_MAIN_PAD_SRC,
					  &sink_sd->entity,
					  MTK_CAM_SENSOR_IF_PAD_MAIN_SINK, 0);
		if (r)
			dev_err(dev,
				"fail to create pad link %s %s, ret(%d)\n",
				src_sd->entity.name, sink_sd->entity.name, r);
	} else {
		dev_err(dev,
			"Sub dev not found: sensor_main(0x%llx), seninf(0x%llx)\n",
			src_sd, sink_sd);
	}

	src_sd = get_subdev_by_name(isp_dev, "sensor_sub");

	if (src_sd && sink_sd) {
		dev_dbg(dev, "Link create: %s --> %s\n",
			src_sd->entity.name, sink_sd->entity.name);
		r = media_create_pad_link(&src_sd->entity,
					  MTK_CAM_SENSOR_SUB_PAD_SRC,
					  &sink_sd->entity,
					  MTK_CAM_SENSOR_IF_PAD_SUB_SINK, 0);
		if (r)
			dev_err(dev,
				"fail to create pad link %s %s, ret(%d)\n",
				src_sd->entity.name, sink_sd->entity.name, r);
	} else {
		dev_warn(dev,
			 "Sub dev not found: sensor_sub(0x%llx), seninf(0x%llx)\n",
			 src_sd, sink_sd);
	}

	r = media_create_pad_link(&sink_sd->entity, MTK_CAM_SENSOR_IF_PAD_SRC,
				  &cio->subdev.entity,
				  MTK_CAM_CIO_PAD_SINK, 0);

	if (r)
		dev_err(dev,
			"fail to create pad link %s %s\n",
			sink_sd->entity.name, cio->subdev.entity.name);
	return r;

complete_out:
	v4l2_device_unregister(&isp_dev->v4l2_dev);
	return r;
}

static const struct v4l2_async_notifier_operations mtk_cam_async_ops = {
	.bound = mtk_cam_dev_notifier_bound,
	.unbind = mtk_cam_dev_notifier_unbind,
	.complete = mtk_cam_dev_notifier_complete,
};

static int mtk_cam_dev_fwnode_parse(struct device *dev,
				    struct v4l2_fwnode_endpoint *vep,
				    struct v4l2_async_subdev *asd)
{
	dev_dbg(dev, "%s: To be implemented\n", __func__);

	return 0;
}

int mtk_cam_v4l2_async_register(struct mtk_cam_dev *isp_dev)
{
	int ret;

	ret = v4l2_async_notifier_parse_fwnode_endpoints
		(&isp_dev->pdev->dev, &isp_dev->notifier,
		 sizeof(struct sensor_async_subdev),
		 mtk_cam_dev_fwnode_parse);
	if (ret < 0)
		return ret;

	if (!isp_dev->notifier.num_subdevs)
		return -ENODEV;

	isp_dev->notifier.ops = &mtk_cam_async_ops;
	pr_info("mtk_cam v4l2_async_notifier_register\n");
	ret = v4l2_async_notifier_register(&isp_dev->v4l2_dev,
					   &isp_dev->notifier);

	if (ret) {
		dev_err(&isp_dev->pdev->dev,
			"failed to register async notifier : %d\n", ret);
		v4l2_async_notifier_cleanup(&isp_dev->notifier);
	}

	return ret;
}
EXPORT_SYMBOL_GPL(mtk_cam_v4l2_async_register);

void mtk_cam_v4l2_async_unregister(struct mtk_cam_dev *isp_dev)
{
	v4l2_async_notifier_unregister(&isp_dev->notifier);
	v4l2_async_notifier_cleanup(&isp_dev->notifier);
}
EXPORT_SYMBOL_GPL(mtk_cam_v4l2_async_unregister);

int mtk_cam_v4l2_discover_sensor(struct mtk_cam_dev *isp_dev)
{
	struct media_graph graph;
	struct mtk_cam_io_connection *cio = &isp_dev->cio;
	struct media_entity *entity = &cio->subdev.entity;
	struct media_device *mdev = entity->graph_obj.mdev;
	struct device *dev = &isp_dev->pdev->dev;
	struct v4l2_subdev *sensor = NULL;
	struct v4l2_subdev *sensor_if = NULL;

	int ret;

	mutex_lock(&mdev->graph_mutex);

	ret = media_graph_walk_init(&graph, mdev);
	if (ret) {
		mutex_unlock(&mdev->graph_mutex);
		return ret;
	}

	media_graph_walk_start(&graph, entity);

	while ((entity = media_graph_walk_next(&graph))) {
		dev_dbg(dev, "Graph traversal: entity: %s\n", entity->name);

		if (!strcmp(entity->name, "seninf")) {
			sensor_if = media_entity_to_v4l2_subdev(entity);
			dev_dbg(dev, "Sensor if entity found: %s\n",
				entity->name);
		}

		if (!strncmp(entity->name, "sensor", 6)) {
			sensor = media_entity_to_v4l2_subdev(entity);
			dev_dbg(dev, "Sensor if entity found: %s\n",
				entity->name);
		}
	}

	mutex_unlock(&mdev->graph_mutex);
	media_graph_walk_cleanup(&graph);

	if (!sensor_if) {
		dev_err(dev, "Sensor IF has not been connected\n");
		return -EINVAL;
	}

	cio->sensor_if = sensor_if;

	if (!sensor) {
		dev_err(dev, "Sensor has not been not connected\n");
		return -EINVAL;
	}

	cio->sensor = sensor;

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_cam_v4l2_discover_sensor);
