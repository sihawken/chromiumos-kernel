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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

#include <linux/device.h>
#include <linux/platform_device.h>
#include <media/videobuf2-dma-contig.h>
#include <linux/dma-mapping.h>
#include <media/v4l2-event.h>

#include "mtk_cam.h"
#include "mtk_cam-dev.h"
#include "mtk_cam-v4l2-util.h"
#include "mtk_cam-v4l2.h"
#include "mtk_cam-smem.h"

#define MTK_CAM_DEV_P1_NAME			"MTK-ISP-P1-V4L2"

static struct mtk_cam_ctx_format *mtk_cam_ctx_find_fmt
	(struct mtk_cam_ctx_queue *queue,
	 u32 format)
{
	int i;
	struct mtk_cam_ctx_format *ctx_fmt;

	pr_debug("fmt to find(%x)\n", format);
	for (i = 0; i < queue->desc.num_fmts; i++) {
		ctx_fmt = &queue->desc.fmts[i];
		if (queue->desc.image) {
			pr_debug("idx(%d), pixelformat(%x), fmt(%x)\n",
				 i, ctx_fmt->fmt.img.pixelformat, format);
			if (ctx_fmt->fmt.img.pixelformat == format)
				return ctx_fmt;
		} else {
			if (ctx_fmt->fmt.meta.dataformat == format)
				return ctx_fmt;
		}
	}

	return NULL;
}

static int mtk_cam_ctx_init_frame_bundles(struct mtk_cam_ctx *dev_ctx)
{
	int i = 0;

	dev_ctx->num_frame_bundle = VB2_MAX_FRAME;

	spin_lock(&dev_ctx->qlock);
	/* Reset the queue */
	INIT_LIST_HEAD(&dev_ctx->processing_frames.list);
	INIT_LIST_HEAD(&dev_ctx->free_frames.list);

	for (i = 0; i < dev_ctx->num_frame_bundle; i++) {
		struct mtk_cam_ctx_frame_bundle *frame_bundle =
			&dev_ctx->frame_bundles[i];
		frame_bundle->state = VB2_BUF_STATE_DEQUEUED;
		list_add_tail(&frame_bundle->list, &dev_ctx->free_frames.list);
	}
	spin_unlock(&dev_ctx->qlock);

	return 0;
}

static struct mtk_cam_ctx_frame_bundle *mtk_cam_ctx_get_free_frame
	(struct mtk_cam_ctx *dev_ctx)
{
	struct mtk_cam_ctx_frame_bundle *frame_bundle = NULL;

	spin_lock(&dev_ctx->qlock);
	list_for_each_entry(frame_bundle,
			    &dev_ctx->free_frames.list, list){
		if (frame_bundle->state == VB2_BUF_STATE_DEQUEUED) {
			frame_bundle->state = VB2_BUF_STATE_PREPARING;
			dev_dbg(&dev_ctx->pdev->dev, "Found free frame\n");
			spin_unlock(&dev_ctx->qlock);
			return frame_bundle;
		}
	}
	spin_unlock(&dev_ctx->qlock);
	dev_err(&dev_ctx->pdev->dev, "Can't found any bundle is VB2_BUF_STATE_DEQUEUED\n");
	return NULL;
}

static int mtk_cam_ctx_process_frame(struct mtk_cam_ctx *dev_ctx,
				     struct mtk_cam_ctx_frame_bundle
				     *frame_bundle)
{
	spin_lock(&dev_ctx->qlock);
	frame_bundle->state = VB2_BUF_STATE_QUEUED;
	list_del(&frame_bundle->list);
	list_add_tail(&frame_bundle->list, &dev_ctx->processing_frames.list);
	spin_unlock(&dev_ctx->qlock);
	return 0;
}

/*
 * Since the ISP physical doesn't guanartee FIFO order when processing
 * the frame, for example, flushing buffers when streaming off,
 * we search the list to get the frame by frame id.
 */
static struct mtk_cam_ctx_frame_bundle *mtk_cam_ctx_get_processing_frame
(struct mtk_cam_ctx *dev_ctx, int frame_id)
{
	struct mtk_cam_ctx_frame_bundle *frame_bundle = NULL;

	spin_lock(&dev_ctx->qlock);
	list_for_each_entry(frame_bundle,
			    &dev_ctx->processing_frames.list, list) {
		if (frame_bundle->id == frame_id) {
			spin_unlock(&dev_ctx->qlock);
			return frame_bundle;
		}
	}
	spin_unlock(&dev_ctx->qlock);

	return NULL;
}

static int mtk_cam_ctx_free_frame(struct mtk_cam_ctx *dev_ctx,
				  struct mtk_cam_ctx_frame_bundle *frame_bundle)
{
	spin_lock(&dev_ctx->qlock);
	frame_bundle->state = VB2_BUF_STATE_DEQUEUED;
	list_del(&frame_bundle->list);
	list_add_tail(&frame_bundle->list, &dev_ctx->free_frames.list);
	spin_unlock(&dev_ctx->qlock);

	return 0;
}

static void mtk_cam_ctx_queue_event_frame_done
	(struct mtk_cam_ctx *dev_ctx,
	struct mtk_cam_dev_frame_done_event_data *fdone)
{
	struct v4l2_event event;
	/* Carried the frame done information in data field of event */
	struct mtk_cam_dev_frame_done_event_data *evt_frame_data =
		(void *)event.u.data;

	memset(&event, 0, sizeof(event));

	evt_frame_data->frame_id = fdone->frame_id;
	evt_frame_data->user_sequence = fdone->user_sequence;

	event.type = V4L2_EVENT_MTK_CAM_FRAME_DONE;
	v4l2_event_queue_fh(&dev_ctx->fh->vfh, &event);
}

static struct vb2_v4l2_buffer *mtk_cam_ctx_buffer_get_vb2_v4l2_buffer
(struct mtk_cam_ctx_buffer *ctx_buf)
{
	struct mtk_cam_dev_buffer *dev_buf = NULL;

	if (!ctx_buf) {
		pr_err("Failed to convert ctx_buf to dev_buf: Null pointer\n");
		return NULL;
	}
	dev_buf	= mtk_cam_ctx_buf_to_dev_buf(ctx_buf);
	return &dev_buf->m2m2_buf.vbb;
}

/* The helper to configure the device context */
int mtk_cam_ctx_core_queue_setup(struct mtk_cam_ctx *ctx,
				 struct mtk_cam_ctx_queues_setting
				 *queues_setting)
{
	int queue_idx = 0;
	int i = 0;

	/* Setup the output queue */
	for (i = 0; i < queues_setting->total_output_queues; i++) {
		struct mtk_cam_ctx_queue_desc *queue_desc =
			&queues_setting->output_queue_descs[i];
		ctx->queue[queue_idx].desc = *queue_desc;
		queue_idx++;
	}

	/* Setup the capture queue */
	for (i = 0; i < queues_setting->total_capture_queues; i++) {
		struct mtk_cam_ctx_queue_desc *queue_desc =
			&queues_setting->capture_queue_descs[i];
		ctx->queue[queue_idx].desc = *queue_desc;
		queue_idx++;
	}
	ctx->master = queues_setting->master;
	ctx->dev_node_num = queue_idx;
	ctx->device_name = MTK_CAM_DEV_P1_NAME;

	return 0;
}

/* Return the next frame bundle sequence. */
int mtk_cam_ctx_next_global_frame_sequence(struct mtk_cam_ctx *ctx)
{
	int global_frame_sequence =
		atomic_inc_return(&ctx->frame_param_sequence);
	return (global_frame_sequence & 0x0000FFFF);
}
EXPORT_SYMBOL_GPL(mtk_cam_ctx_next_global_frame_sequence);

static void mtk_cam_ctx_buffer_done
	(struct mtk_cam_ctx_buffer *ctx_buf, int state)
{
	if (!ctx_buf ||
	    state != VB2_BUF_STATE_DONE ||
		state != VB2_BUF_STATE_ERROR)
		return;

	ctx_buf->state = state;
}

int mtk_cam_ctx_core_job_finish(struct mtk_cam_ctx *dev_ctx,
				struct mtk_cam_ctx_finish_param *param)
{
	int i = 0;
	struct platform_device *pdev = NULL;
	struct mtk_cam_ctx_finish_param *fram_param =
		(struct mtk_cam_ctx_finish_param *)param;
	struct mtk_cam_dev *isp_dev = NULL;
	struct mtk_cam_ctx_frame_bundle *frame = NULL;
	enum vb2_buffer_state vbf_state = VB2_BUF_STATE_DONE;
	int user_sequence = fram_param->sequence;
	struct mtk_cam_dev_frame_done_event_data fdone;

	if (!dev_ctx)
		dev_err(&isp_dev->pdev->dev,
			"dev_ctx can't be null, can't release the frame\n");

	pdev = dev_ctx->pdev;
	isp_dev = mtk_cam_ctx_to_dev(dev_ctx);

	dev_dbg(&isp_dev->pdev->dev,
		"mtk_cam_ctx_core_job_finish_cb: param (%llx), pdev(%llx)\n",
		(unsigned long long)param, (unsigned long long)pdev);

	if (fram_param) {
		dev_dbg(&isp_dev->pdev->dev,
			"CB recvied frame(%d), state(%d), isp_dev(%llx)\n",
			fram_param->frame_id,
			fram_param->state, (long long)isp_dev);
	} else {
		dev_err(&isp_dev->pdev->dev,
			"CB recvied from frame param is NULL\n");
			return -EINVAL;
	}

	/* Get the buffers of the processed frame */
	frame = mtk_cam_ctx_get_processing_frame(&isp_dev->ctx,
						 fram_param->frame_id);
	if (!frame) {
		dev_err(&isp_dev->pdev->dev,
			"Can't find the frame boundle, Frame(%d)\n",
			fram_param->frame_id);
			return -EINVAL;
	}

	if (fram_param->state == MTK_CAM_CTX_FRAME_DATA_ERROR)
		vbf_state = VB2_BUF_STATE_ERROR;

	/*
	 * Set the buffer's VB2 status so that the user can dequeue
	 * the buffer.
	 */
	for (i = 0; i <= frame->last_index; i++) {
		struct mtk_cam_ctx_buffer *ctx_buf = frame->buffers[i];

		if (!ctx_buf) {
			dev_dbg(&isp_dev->pdev->dev,
				"ctx_buf(queue id= %d) of frame(%d)is NULL\n",
				i, fram_param->frame_id);
			continue;
		} else {
			struct vb2_v4l2_buffer *b =
				mtk_cam_ctx_buffer_get_vb2_v4l2_buffer(ctx_buf);
			b->vb2_buf.timestamp = ktime_get_ns();
			b->sequence = user_sequence;

			mtk_cam_ctx_buffer_done(ctx_buf, vbf_state);
			mtk_cam_v4l2_buffer_done(&b->vb2_buf, vbf_state);
		}
	}

	fdone.user_sequence = user_sequence;
	fdone.frame_id = frame->id;

	/* Notify the user frame process done */
	mtk_cam_ctx_queue_event_frame_done(&isp_dev->ctx, &fdone);
	mtk_cam_ctx_free_frame(&isp_dev->ctx, frame);

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_cam_ctx_core_job_finish);

void mtk_cam_ctx_frame_bundle_add(struct mtk_cam_ctx *ctx,
				  struct mtk_cam_ctx_frame_bundle *bundle,
	struct mtk_cam_ctx_buffer *ctx_buf)
{
	int queue_id = 0;
	struct device *dev = &ctx->pdev->dev;
	struct mtk_cam_ctx_queue *ctx_queue = NULL;

	if (!bundle || !ctx_buf) {
		dev_warn(dev, "Add buffer to frame bundle failed, bundle(%llx),buf(%llx)\n",
			 (long long)bundle, (long long)ctx_buf);
		return;
	}

	queue_id = ctx_buf->queue;
	if (bundle->buffers[queue_id])
		dev_warn(dev, "Queue(%d) buffer has alreay in this bundle, overwrite happen\n",
			 queue_id);

	dev_dbg(dev, "Add queue(%d) buffer%llx\n",
		queue_id, (unsigned long long)ctx_buf);
		bundle->buffers[queue_id] = ctx_buf;

	/* Fill context queue related information */
	ctx_queue = &ctx->queue[queue_id];
	if (!ctx_queue) {
		dev_err(dev, "Can't find ctx queue (%d)\n", queue_id);
		return;
	}

	if (ctx->queue[ctx_buf->queue].desc.image) {
		if (ctx->queue[ctx_buf->queue].desc.capture)
			bundle->num_img_capture_bufs++;
		else
			bundle->num_img_output_bufs++;
	} else {
		if (ctx->queue[ctx_buf->queue].desc.capture)
			bundle->num_meta_capture_bufs++;
		else
			bundle->num_meta_output_bufs++;
	}
}
EXPORT_SYMBOL_GPL(mtk_cam_ctx_frame_bundle_add);

int mtk_cam_ctx_trigger_job(struct mtk_cam_ctx *dev_ctx,
			    struct mtk_cam_ctx_frame_bundle *bundle_data)
{
	struct device *dev = &dev_ctx->pdev->dev;
	/* Scan all buffers and filled the ipi frame data. */
	int i = 0;
	struct mtk_cam_ctx_start_param s_param;
	struct mtk_cam_ctx_finish_param fram_param;

	struct mtk_cam_ctx_frame_bundle *bundle	=
		mtk_cam_ctx_get_free_frame(dev_ctx);

	memset(&s_param, 0,
	       sizeof(struct mtk_cam_ctx_start_param));

	if (!bundle) {
		dev_err(dev, "bundle can't be NULL\n");
		goto FAILE_JOB_NOT_TRIGGER;
	}
	if (!bundle_data) {
		dev_err(dev,
			"bundle_data can't be NULL\n");
		goto FAILE_JOB_NOT_TRIGGER;
	}

	memcpy(bundle->buffers, bundle_data->buffers,
	       sizeof(struct mtk_cam_ctx_buffer *)
			* MTK_CAM_CTX_FRAME_BUNDLE_BUFFER_MAX);

	dev_dbg(dev, "bundle setup (%d,%d,%d,%d)\n",
		bundle_data->num_img_capture_bufs,
		bundle_data->num_img_output_bufs,
		bundle_data->num_meta_capture_bufs,
		bundle_data->num_meta_output_bufs);

	bundle->num_img_capture_bufs =
		bundle_data->num_img_capture_bufs;
	bundle->num_img_output_bufs =
		 bundle_data->num_img_output_bufs;
	bundle->num_meta_capture_bufs =
		bundle_data->num_meta_capture_bufs;
	bundle->num_meta_output_bufs =
		bundle_data->num_meta_output_bufs;
	bundle->id =
		mtk_cam_ctx_next_global_frame_sequence(dev_ctx);
	bundle->last_index = dev_ctx->dev_node_num - 1;
	s_param.frame_bundle = bundle;

	for (i = 0; i <= bundle->last_index; i++) {
		struct mtk_cam_ctx_buffer *ctx_buf = bundle->buffers[i];
		struct vb2_v4l2_buffer *b = NULL;

		dev_dbg(dev,
			"Process queue[%d], ctx_buf:(%llx)\n",
			i,
			(unsigned long long)ctx_buf);
		if (!ctx_buf) {
			dev_dbg(dev,
				"queue[%d], ctx_buf is NULL\n", i);
			continue;
		}

		b = mtk_cam_ctx_buffer_get_vb2_v4l2_buffer(ctx_buf);
		ctx_buf->image = dev_ctx->queue[ctx_buf->queue].desc.image;
		ctx_buf->capture = dev_ctx->queue[ctx_buf->queue].desc.capture;
		/* copy the fmt setting for queue's fmt */
		ctx_buf->fmt = dev_ctx->queue[ctx_buf->queue].fmt;
		ctx_buf->ctx_fmt = dev_ctx->queue[ctx_buf->queue].ctx_fmt;
			ctx_buf->frame_id = bundle->id;
		ctx_buf->daddr =
			vb2_dma_contig_plane_dma_addr(&b->vb2_buf, 0);
		dev_dbg(dev,
			"%s:vb2_buf: type(%d),idx(%d),mem(%d)\n",
			 __func__,
			 b->vb2_buf.type,
			 b->vb2_buf.index,
			 b->vb2_buf.memory);

		dev_dbg(dev,
			"Buf: queue(%d), daddr(%llx)",
			 ctx_buf->queue, (unsigned long long)ctx_buf->daddr);

		if (dev_ctx->queue[ctx_buf->queue].desc.smem_alloc) {
			ctx_buf->paddr =
				mtk_cam_smem_iova_to_phys
				(&dev_ctx->smem_pdev->dev,
				ctx_buf->daddr);
		} else {
			ctx_buf->paddr = 0;
		}
		ctx_buf->state = VB2_BUF_STATE_QUEUED;
	}

	if (mtk_cam_ctx_process_frame(dev_ctx, bundle)) {
		dev_err(dev,
			"mtk_cam_ctx_process_frame failed: frame(%d)\n",
			bundle->id);
		goto FAILE_JOB_NOT_TRIGGER;
	}

	if (mtk_isp_enqueue(dev, &s_param))
		goto FAILE_JOB_NOT_TRIGGER;

	return 0;

FAILE_JOB_NOT_TRIGGER:
	dev_err(dev,
		"FAILE_JOB_NOT_TRIGGER: init fram_param: %llx\n",
		 (unsigned long long)&fram_param);
	memset(&fram_param, 0, sizeof(struct mtk_cam_ctx_finish_param));
	fram_param.frame_id = bundle->id;
	fram_param.state = MTK_CAM_CTX_FRAME_DATA_ERROR;
	dev_dbg(dev,
		"Call mtk_cam_ctx_core_job_finish_cb: fram_param: %llx",
		(unsigned long long)&fram_param);
	mtk_cam_ctx_core_job_finish(dev_ctx, (void *)&fram_param);
	return -EINVAL;
}
EXPORT_SYMBOL_GPL(mtk_cam_ctx_trigger_job);

void mtk_cam_ctx_buf_init(struct mtk_cam_ctx_buffer *b,
			  unsigned int queue, dma_addr_t daddr)
{
	b->state = VB2_BUF_STATE_DEQUEUED;
	b->queue = queue;
	b->daddr = daddr;
}
EXPORT_SYMBOL_GPL(mtk_cam_ctx_buf_init);

int mtk_cam_ctx_queue_event_dev_state(struct mtk_cam_ctx *dev_ctx,
				      struct mtk_cam_dev_stat_event_data *stat)
{
	struct v4l2_event event;
	struct mtk_cam_dev_stat_event_data *evt_stat_data =
		(void *)event.u.data;

	memset(&event, 0, sizeof(event));
	evt_stat_data->frame_number = stat->frame_number;
	evt_stat_data->irq_status_mask = stat->irq_status_mask;
	evt_stat_data->dma_status_mask = stat->dma_status_mask;

	event.type = V4L2_EVENT_MTK_CAM_ENGINE_STATE;
	v4l2_event_queue_fh(&dev_ctx->fh->vfh, &event);
	return 0;
}
EXPORT_SYMBOL_GPL(mtk_cam_ctx_queue_event_dev_state);

static void set_img_fmt(struct v4l2_pix_format_mplane *mfmt_to_fill,
			struct mtk_cam_ctx_format *ctx_fmt)
{
	int i = 0;

	mfmt_to_fill->pixelformat = ctx_fmt->fmt.img.pixelformat;
	mfmt_to_fill->num_planes = ctx_fmt->fmt.img.num_planes;

	pr_debug("%s: Fmt(%d),w(%d),h(%d)\n",
		 __func__,
		 mfmt_to_fill->pixelformat,
		 mfmt_to_fill->width,
		 mfmt_to_fill->height);

	/*
	 * The implementation wil be adjust after integrating MDP module
	 * since it provides the common format suppporting function.
	 */
	for (i = 0 ; i < mfmt_to_fill->num_planes; ++i) {
		int bpl = (mfmt_to_fill->width *
			   ctx_fmt->fmt.img.row_depth[i]) / 8;
		int sizeimage = (mfmt_to_fill->width * mfmt_to_fill->height *
			ctx_fmt->fmt.img.depth[i]) / 8;
		mfmt_to_fill->plane_fmt[i].bytesperline = bpl;
		mfmt_to_fill->plane_fmt[i].sizeimage = sizeimage;
		pr_debug("plane(%d):bpl(%d),sizeimage(%u)\n",
			 i,  bpl, mfmt_to_fill->plane_fmt[i].sizeimage);
	}
}

static void set_meta_fmt(struct v4l2_meta_format *metafmt_to_fill,
			 struct mtk_cam_ctx_format *ctx_fmt)
{
	metafmt_to_fill->dataformat = ctx_fmt->fmt.meta.dataformat;

	if (ctx_fmt->fmt.meta.buffersize <= 0 ||
	    ctx_fmt->fmt.meta.buffersize
				> MTK_CAM_CTX_META_BUF_DEFAULT_SIZE){
		pr_warn("buf size of meta(%u) can't be 0, use default %u\n",
			ctx_fmt->fmt.meta.dataformat,
			MTK_CAM_CTX_META_BUF_DEFAULT_SIZE);
		metafmt_to_fill->buffersize = MTK_CAM_CTX_META_BUF_DEFAULT_SIZE;
	} else {
		pr_debug("Load the meta size setting %u\n",
			 ctx_fmt->fmt.meta.buffersize);
		metafmt_to_fill->buffersize = ctx_fmt->fmt.meta.buffersize;
	}
}

/* Get the default format setting */
int mtk_cam_ctx_format_load_default_fmt(struct mtk_cam_ctx_queue *queue,
					struct v4l2_format *fmt_to_fill)
{
	struct mtk_cam_ctx_format *ctx_fmt = NULL;

	if (queue->desc.num_fmts == 0)
		return 0;

	if (queue->desc.default_fmt_idx >= queue->desc.num_fmts) {
		pr_warn("Queue(%s) err: default idx(%d) must < num_fmts(%d)\n",
			queue->desc.name, queue->desc.default_fmt_idx,
			queue->desc.num_fmts);
		queue->desc.default_fmt_idx = 0;
		pr_warn("Queue(%s) : reset default idx(%d)\n",
			queue->desc.name, queue->desc.default_fmt_idx);
	}

	ctx_fmt	= &queue->desc.fmts[queue->desc.default_fmt_idx];

	/* Check the type of the buffer */
	if (queue->desc.image) {
		struct v4l2_pix_format_mplane *node_fmt =
			&fmt_to_fill->fmt.pix_mp;

		if (queue->desc.capture) {
			fmt_to_fill->type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
			node_fmt->width = MTK_CAM_OUTPUT_MAX_WIDTH;
			node_fmt->height = MTK_CAM_OUTPUT_MAX_HEIGHT;
		} else {
			fmt_to_fill->type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
			node_fmt->width = MTK_CAM_INPUT_MAX_WIDTH;
			node_fmt->height = MTK_CAM_INPUT_MAX_HEIGHT;
		}
		set_img_fmt(node_fmt, ctx_fmt);
	}	else {
		/* meta buffer type */
		struct v4l2_meta_format *node_fmt = &fmt_to_fill->fmt.meta;

		if (queue->desc.capture)
			fmt_to_fill->type = V4L2_BUF_TYPE_META_CAPTURE;
		else
			fmt_to_fill->type = V4L2_BUF_TYPE_META_OUTPUT;
		set_meta_fmt(node_fmt, ctx_fmt);
	}
	return 0;
}
EXPORT_SYMBOL_GPL(mtk_cam_ctx_format_load_default_fmt);

int mtk_cam_ctx_fmt_set_meta(struct mtk_cam_ctx *dev_ctx,
			     int queue_id,
	struct v4l2_meta_format *user_fmt,
	struct v4l2_meta_format *node_fmt
	)
{
	struct mtk_cam_ctx_queue *queue = NULL;
	struct mtk_cam_ctx_format *ctx_fmt;

	if (queue_id >= dev_ctx->dev_node_num) {
		dev_err(&dev_ctx->pdev->dev, "Invalid queue id:%d\n", queue_id);
		return -EINVAL;
	}

	queue = &dev_ctx->queue[queue_id];
	if (!user_fmt || !node_fmt)
		return -EINVAL;

	ctx_fmt = mtk_cam_ctx_find_fmt(queue, user_fmt->dataformat);
	if (!ctx_fmt)
		return -EINVAL;

	queue->ctx_fmt = ctx_fmt;
	set_meta_fmt(node_fmt, ctx_fmt);
	*user_fmt = *node_fmt;

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_cam_ctx_fmt_set_meta);

int mtk_cam_ctx_fmt_set_img(struct mtk_cam_ctx *dev_ctx,
			    int queue_id,
	struct v4l2_pix_format_mplane *user_fmt,
	struct v4l2_pix_format_mplane *node_fmt)
{
	struct mtk_cam_ctx_queue *queue = NULL;
	struct mtk_cam_ctx_format *ctx_fmt;

	if (queue_id >= dev_ctx->dev_node_num) {
		dev_err(&dev_ctx->pdev->dev, "Invalid queue id:%d\n", queue_id);
		return -EINVAL;
	}

	queue = &dev_ctx->queue[queue_id];
	if (!user_fmt || !node_fmt)
		return -EINVAL;

	ctx_fmt = mtk_cam_ctx_find_fmt(queue, user_fmt->pixelformat);
	if (!ctx_fmt)
		return -EINVAL;

	queue->ctx_fmt = ctx_fmt;
	node_fmt->width = user_fmt->width;
	node_fmt->height = user_fmt->height;
	set_img_fmt(node_fmt, ctx_fmt);
	*user_fmt = *node_fmt;

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_cam_ctx_fmt_set_img);

int mtk_cam_ctx_streamon(struct mtk_cam_ctx *dev_ctx)
{
	struct device *dev = &dev_ctx->pdev->dev;
	int ret;

	if (dev_ctx->streaming) {
		dev_warn(dev, "stream on failed, dev(%llx), already stream on\n",
			 (long long)dev);
		return -EBUSY;
	}

	dev_dbg(dev, "streamon: dev(%llx)\n", (long long)dev);
	ret = mtk_isp_streamon(dev);
	if (ret) {
		dev_err(dev, "streamon: dev(%%llx) failed, notified by context\n",
			(long long)dev);
		return -EBUSY;
	}
	dev_ctx->streaming = true;

	return ret;
}
EXPORT_SYMBOL_GPL(mtk_cam_ctx_streamon);

int mtk_cam_ctx_streamoff(struct mtk_cam_ctx *dev_ctx)
{
	struct device *dev = &dev_ctx->pdev->dev;
	int ret;

	if (!dev_ctx)
		return -EINVAL;

	if (!dev_ctx->streaming) {
		dev_warn(dev, "dev(%llx) is already stream off\n",
			 (long long)dev);
		return -EBUSY;
	}

	dev_dbg(dev, "streamoff: dev(%llx)\n",
		(long long)dev);
	ret = mtk_isp_streamoff(dev);

	if (ret) {
		dev_warn(dev, "dev(%llx) streamoff: failed\n",
			 (long long)dev);
		return -EBUSY;
	}
	dev_ctx->streaming = false;

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_cam_ctx_streamoff);

int mtk_cam_ctx_open(struct mtk_cam_ctx *dev_ctx)
{
	struct mtk_cam_dev *isp_dev = mtk_cam_ctx_to_dev(dev_ctx);
	struct device *dev = &dev_ctx->pdev->dev;
	struct mtk_cam_ctx_open_param params = {0};
	int i = 0;

	if (!dev_ctx)
		return -EINVAL;

	/* Get the enabled DMA ports */
	for (i = 0; i < isp_dev->mem2mem2.num_nodes; i++) {
		if (isp_dev->mem2mem2.nodes[i].enabled)
			params.enabled_dma_ports |=
				dev_ctx->queue[i].desc.dma_port;
	}
	dev_ctx->enabled_dma_ports = params.enabled_dma_ports;
	dev_dbg(dev, "open device: (%llx)\n", (long long)dev);
	mtk_isp_open(dev, &params);

	/* Init the frame bundle pool */
	mtk_cam_ctx_init_frame_bundles(dev_ctx);
	return 0;
}
EXPORT_SYMBOL_GPL(mtk_cam_ctx_open);

int mtk_cam_ctx_release(struct mtk_cam_ctx *dev_ctx)
{
	struct device *dev = &dev_ctx->pdev->dev;

	if (!dev_ctx)
		return -EINVAL;

	dev_dbg(dev, "release: (%llx)\n", (long long)dev);
	mtk_isp_release(dev);
	return 0;
}
EXPORT_SYMBOL_GPL(mtk_cam_ctx_release);
