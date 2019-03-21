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

#include <linux/device.h>
#include <linux/platform_device.h>
#include <media/videobuf2-dma-contig.h>
#include <linux/dma-mapping.h>
#include <media/v4l2-event.h>
#include "mtk_dip.h"
#include "mtk_dip-dev.h"
#include "mtk_dip-v4l2.h"
#include "mtk_dip-v4l2-util.h"
#include "mtk_dip-smem.h"
#include "mtk-mdp3-regs.h"
#include "mtk-img-ipi.h"

static struct mtk_dip_ctx_format *mtk_dip_ctx_find_fmt
	(struct mtk_dip_ctx *dev_ctx,
	 struct mtk_dip_ctx_queue *queue,
	 u32 format);

static int mtk_dip_ctx_process_frame(struct mtk_dip_ctx *dev_ctx,
				     struct mtk_dip_ctx_frame_bundle
				     *frame_bundle);

static int mtk_dip_ctx_free_frame(struct mtk_dip_ctx *dev_ctx,
				  struct mtk_dip_ctx_frame_bundle
				  *frame_bundle);

static struct mtk_dip_ctx_frame_bundle *mtk_dip_ctx_get_free_frame
	(struct mtk_dip_ctx *dev_ctx);

static struct mtk_dip_ctx_frame_bundle *mtk_dip_ctx_get_processing_frame
(struct mtk_dip_ctx *dev_ctx, int frame_id);

static int mtk_dip_ctx_init_frame_bundles(struct mtk_dip_ctx *dev_ctx);

static void mtk_dip_ctx_queue_event_frame_done
	(struct mtk_dip_ctx *dev_ctx,
	struct mtk_dip_dev_frame_done_event_data *fdone);

static int mtk_dip_ctx_core_job_start(struct mtk_dip_ctx *dev_ctx,
				      struct mtk_dip_ctx_start_param *param);

static void debug_bundle(struct mtk_dip_ctx  *dev_ctx,
			 struct mtk_dip_ctx_frame_bundle *bundle_data);

struct vb2_v4l2_buffer *mtk_dip_ctx_buffer_get_vb2_v4l2_buffer
(struct mtk_dip_ctx_buffer *ctx_buf)
{
	struct mtk_dip_dev_buffer *dev_buf = NULL;

	if (!ctx_buf) {
		pr_err("Failed to convert ctx_buf to dev_buf: NULL\n");
		return NULL;
	}

	dev_buf	= mtk_dip_ctx_buf_to_dev_buf(ctx_buf);

	return &dev_buf->m2m2_buf.vbb;
}

/* The helper to configure the device context */
int mtk_dip_ctx_core_steup(struct mtk_dip_ctx *ctx,
			   struct mtk_dip_ctx_setting *ctx_setting)
{
	if (!ctx || !ctx_setting)
		return -EINVAL;

	ctx->device_name = ctx_setting->device_name;

	return 0;
}

int mtk_dip_ctx_core_queue_setup(struct mtk_dip_ctx *ctx,
				 struct mtk_dip_ctx_queues_setting
				 *queues_setting)
{
	int queue_idx = 0;
	int i = 0;

	for (i = 0; i < queues_setting->total_output_queues; i++) {
		struct mtk_dip_ctx_queue_desc *queue_desc =
			queues_setting->output_queue_descs + i;

		if (!queue_desc)
			return -EINVAL;

		ctx->queue[queue_idx].desc = *queue_desc;
		queue_idx++;
	}

	ctx->queues_attr.input_offset = queue_idx;

	/* Setup the capture queue */
	for (i = 0; i < queues_setting->total_capture_queues; i++) {
		struct mtk_dip_ctx_queue_desc *queue_desc =
			queues_setting->capture_queue_descs + i;

		if (!queue_desc)
			return -EINVAL;

		ctx->queue[queue_idx].desc = *queue_desc;
		queue_idx++;
	}

	ctx->queues_attr.master = queues_setting->master;
	ctx->queues_attr.total_num = queue_idx;
	ctx->dev_node_num = ctx->queues_attr.total_num;
	return 0;
}

/* Mediatek ISP context core initialization */
int mtk_dip_ctx_core_init(struct mtk_dip_ctx *ctx,
			  struct platform_device *pdev, int ctx_id,
	struct mtk_dip_ctx_desc *ctx_desc,
	struct platform_device *proc_pdev,
	struct platform_device *smem_pdev)
{
	/* Initialize main data structure */
	int r = 0;

	ctx->smem_vb2_alloc_ctx = &smem_pdev->dev;
	ctx->default_vb2_alloc_ctx = &pdev->dev;

	if (IS_ERR((__force void *)ctx->smem_vb2_alloc_ctx))
		dev_err(&pdev->dev,
			"Failed to alloc vb2 dma ctx: smem_vb2_alloc_ctx");

	if (IS_ERR((__force void *)ctx->default_vb2_alloc_ctx))
		dev_err(&pdev->dev,
			"Failed to alloc vb2 dma ctx: default_vb2_alloc_ctx");

	ctx->pdev = pdev;
	ctx->ctx_id = ctx_id;
	/* keep th smem pdev to use related iommu functions */
	ctx->smem_device = smem_pdev;

	/* Will set default enabled after passing the unit test */
	ctx->mode = MTK_DIP_CTX_MODE_DEBUG_BYPASS_JOB_TRIGGER;

	/* initialized the global frame index of the device context */
	atomic_set(&ctx->frame_param_sequence, 0);
	spin_lock_init(&ctx->qlock);

	/* setup the core operation of the device context */
	if (ctx_desc && ctx_desc->init)
		r = ctx_desc->init(ctx);

	return r;
}
EXPORT_SYMBOL_GPL(mtk_dip_ctx_core_init);

int mtk_dip_ctx_core_exit(struct mtk_dip_ctx *ctx)
{
	ctx->smem_vb2_alloc_ctx = NULL;
	ctx->default_vb2_alloc_ctx = NULL;

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_dip_ctx_core_exit);

/* Get the corrospnd FH of a specific buffer */
int mtk_dip_ctx_next_global_frame_sequence(struct mtk_dip_ctx *ctx,
					   int locked)
{
	int global_frame_sequence =
		atomic_inc_return(&ctx->frame_param_sequence);

	if (!locked)
		spin_lock(&ctx->qlock);

	global_frame_sequence =
		(global_frame_sequence & 0x0000FFFF) | (ctx->ctx_id << 16);

	if (!locked)
		spin_unlock(&ctx->qlock);

	return global_frame_sequence;
}
EXPORT_SYMBOL_GPL(mtk_dip_ctx_next_global_frame_sequence);

static void mtk_dip_ctx_buffer_done
	(struct mtk_dip_ctx_buffer *ctx_buf, int state)
{
		if (!ctx_buf ||
		    state != MTK_DIP_CTX_BUFFER_DONE ||
			state != MTK_DIP_CTX_BUFFER_FAILED)
			return;

		ctx_buf->state = state;
}

int mtk_dip_ctx_core_job_finish(struct mtk_dip_ctx *dev_ctx,
				struct mtk_dip_ctx_finish_param *param)
{
	int i = 0;
	struct platform_device *pdev = dev_ctx->pdev;
	struct mtk_dip_ctx_finish_param *fram_param =
		(struct mtk_dip_ctx_finish_param *)param;
	struct mtk_dip_dev *isp_dev = NULL;
	struct mtk_dip_ctx_frame_bundle *frame = NULL;
	enum vb2_buffer_state vbf_state = VB2_BUF_STATE_DONE;
	enum mtk_dip_ctx_buffer_state ctxf_state =
		MTK_DIP_CTX_BUFFER_DONE;
	int master_queue = 0;

	struct mtk_dip_dev_frame_done_event_data fdone;
	const int ctx_id =
		MTK_DIP_GET_CTX_ID_FROM_SEQUENCE(fram_param->frame_id);
	u64 timestamp = 0;

	dev_dbg(&dev_ctx->pdev->dev,
		"mtk_dip_ctx_core_job_finish_cb:param(%llx),pdev(%llx)\n",
		(unsigned long long)param, (unsigned long long)pdev);

	if (!dev_ctx)
		dev_err(&dev_ctx->pdev->dev,
			"dev_ctx can't be null, can't release the frame\n");

	isp_dev = mtk_dip_ctx_to_dev(dev_ctx);

	if (fram_param) {
		dev_dbg(&isp_dev->pdev->dev,
			"CB recvied from ctx(%d), frame(%d), state(%d), isp_dev(%llx)\n",
			ctx_id, fram_param->frame_id,
			fram_param->state, (long long)isp_dev);
	} else {
		dev_err(&isp_dev->pdev->dev,
			"CB recvied from ctx(%d), frame param is NULL\n",
			ctx_id);
			return -EINVAL;
	}

	/* Get the buffers of the processed frame */
	frame = mtk_dip_ctx_get_processing_frame(&isp_dev->ctx,
						 fram_param->frame_id);

	if (!frame) {
		dev_err(&isp_dev->pdev->dev,
			"Can't find the frame boundle, Frame(%d)\n",
			fram_param->frame_id);
		return -EINVAL;
	}

	if (fram_param->state == MTK_DIP_CTX_FRAME_DATA_ERROR) {
		vbf_state = VB2_BUF_STATE_ERROR;
		ctxf_state = MTK_DIP_CTX_BUFFER_FAILED;
	}

	/* Set the buffer's VB2 status so that the user can dequeue */
	/* the buffer */
	timestamp = ktime_get_ns();
	for (i = 0; i <= frame->last_index; i++) {
		struct mtk_dip_ctx_buffer *ctx_buf = frame->buffers[i];

		if (!ctx_buf) {
			continue;
		} else {
			struct vb2_v4l2_buffer *b =
				mtk_dip_ctx_buffer_get_vb2_v4l2_buffer(ctx_buf);
			b->vb2_buf.timestamp = ktime_get_ns();
			mtk_dip_ctx_buffer_done(ctx_buf, ctxf_state);
			mtk_dip_v4l2_buffer_done(&b->vb2_buf, vbf_state);
		}
	}

	master_queue = isp_dev->ctx.queues_attr.master;

	fdone.frame_id = frame->id;

	/* Notify the user frame process done */
	mtk_dip_ctx_queue_event_frame_done(&isp_dev->ctx, &fdone);
	mtk_dip_ctx_free_frame(&isp_dev->ctx, frame);

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_dip_ctx_core_job_finish);

/* structure mtk_dip_ctx_finish_param must be the first elemt of param */
/* So that the buffer can be return to vb2 queue successfully */
int mtk_dip_ctx_core_finish_param_init(void *param, int frame_id, int state)
{
	struct mtk_dip_ctx_finish_param *fram_param =
		(struct mtk_dip_ctx_finish_param *)param;
	fram_param->frame_id = frame_id;
	fram_param->state = state;
	return 0;
}
EXPORT_SYMBOL_GPL(mtk_dip_ctx_core_finish_param_init);

void mtk_dip_ctx_frame_bundle_add(struct mtk_dip_ctx *ctx,
				  struct mtk_dip_ctx_frame_bundle *bundle,
	struct mtk_dip_ctx_buffer *ctx_buf)
{
	int queue_id = 0;
	struct mtk_dip_ctx_queue *ctx_queue = NULL;

	if (!bundle || !ctx_buf) {
		dev_err(&ctx->pdev->dev,
			"Add buffer to frame bundle failed, bundle(%llx),buf(%llx)\n",
			(long long)bundle, (long long)ctx_buf);
		return;
	}

	queue_id = ctx_buf->queue;

	if (bundle->buffers[queue_id])
		dev_warn(&ctx->pdev->dev,
			 "Queue(%d) buffer overwrite\n",
			 queue_id);

	dev_dbg(&ctx->pdev->dev, "Add queue(%d) buffer%llx\n",
		queue_id, (unsigned long long)ctx_buf);
		bundle->buffers[queue_id] = ctx_buf;

	/* Fill context queue related information */
	ctx_queue = &ctx->queue[queue_id];

	if (!ctx_queue) {
		dev_err(&ctx->pdev->dev,
			"Can't find ctx queue (%d)\n", queue_id);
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
EXPORT_SYMBOL_GPL(mtk_dip_ctx_frame_bundle_add);

static void debug_bundle(struct mtk_dip_ctx *dev_ctx,
			 struct mtk_dip_ctx_frame_bundle *bundle_data)
{
	int i = 0;

	if (!dev_ctx)
		return;

	if (!bundle_data) {
		dev_dbg(&dev_ctx->pdev->dev, "bundle_data is NULL\n");
		return;
	}

	dev_dbg(&dev_ctx->pdev->dev, "bundle buf nums (%d, %d,%d,%d)\n",
		bundle_data->num_img_capture_bufs,
		bundle_data->num_img_output_bufs,
		bundle_data->num_meta_capture_bufs,
		bundle_data->num_meta_output_bufs);

	for (i = 0; i < 16 ; i++) {
		if (bundle_data->buffers[i])
			dev_dbg(&dev_ctx->pdev->dev, "Bundle, buf[%d] = %llx\n",
				i,
				(unsigned long long)bundle_data->buffers[i]);
	}

	dev_dbg(&dev_ctx->pdev->dev, "Bundle last idx: %d\n",
		bundle_data->last_index);
}

int mtk_dip_ctx_trigger_job(struct mtk_dip_ctx *dev_ctx,
			    struct mtk_dip_ctx_frame_bundle *bundle_data)
{
	/* Scan all buffers and filled the ipi frame data*/
	int i = 0;
	struct mtk_dip_ctx_start_param s_param;
	struct mtk_dip_ctx_finish_param fram_param;

	struct mtk_dip_ctx_frame_bundle *bundle	=
		mtk_dip_ctx_get_free_frame(dev_ctx);

	memset(&s_param, 0,
	       sizeof(struct mtk_dip_ctx_start_param));

	dev_dbg(&dev_ctx->pdev->dev,
		"trigger job of ctx(%d)\n", dev_ctx->ctx_id);

	debug_bundle(dev_ctx, bundle_data);

	if (!bundle) {
		dev_err(&dev_ctx->pdev->dev, "bundle can't be NULL\n");
		goto FAILE_JOB_NOT_TRIGGER;
	}
	if (!bundle_data) {
		dev_err(&dev_ctx->pdev->dev,
			"bundle_data can't be NULL\n");
		goto FAILE_JOB_NOT_TRIGGER;
	}

	memcpy(bundle->buffers, bundle_data->buffers,
	       sizeof(struct mtk_dip_ctx_buffer *)
			* MTK_DIP_CTX_FRAME_BUNDLE_BUFFER_MAX);

	dev_dbg(&dev_ctx->pdev->dev, "bundle setup (%d,%d,%d,%d)\n",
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
		mtk_dip_ctx_next_global_frame_sequence(dev_ctx,
						       dev_ctx->ctx_id);
	bundle->last_index = dev_ctx->queues_attr.total_num - 1;

	debug_bundle(dev_ctx, bundle);

	s_param.frame_bundle = bundle;

	dev_dbg(&dev_ctx->pdev->dev, "Fill Address data\n");

	for (i = 0; i <= bundle->last_index; i++) {
		struct mtk_dip_ctx_buffer *ctx_buf = bundle->buffers[i];
		struct vb2_v4l2_buffer *b = NULL;

		dev_dbg(&dev_ctx->pdev->dev,
			"Process queue[%d], ctx_buf:(%llx)\n",
			i,
			(unsigned long long)ctx_buf);

		if (!ctx_buf)
			continue;

		b = mtk_dip_ctx_buffer_get_vb2_v4l2_buffer(ctx_buf);

		ctx_buf->image = dev_ctx->queue[ctx_buf->queue].desc.image;
		ctx_buf->capture = dev_ctx->queue[ctx_buf->queue].desc.capture;
		/* copy the fmt setting for queue's fmt*/
		ctx_buf->fmt = dev_ctx->queue[ctx_buf->queue].fmt;
		ctx_buf->ctx_fmt = dev_ctx->queue[ctx_buf->queue].ctx_fmt;
			ctx_buf->frame_id = bundle->id;
		ctx_buf->daddr =
			vb2_dma_contig_plane_dma_addr(&b->vb2_buf, 0);
		dev_dbg(&dev_ctx->pdev->dev,
			"%s:vb2_buf: type(%d),idx(%d),mem(%d)\n",
			 __func__,
			 b->vb2_buf.type,
			 b->vb2_buf.index,
			 b->vb2_buf.memory);
		ctx_buf->vaddr = vb2_plane_vaddr(&b->vb2_buf, 0);
		ctx_buf->buffer_usage = dev_ctx->queue[i].buffer_usage;
		ctx_buf->rotation = dev_ctx->queue[i].rotation;

		dev_dbg(&dev_ctx->pdev->dev,
			"Buf: queue(%d), vaddr(%llx), daddr(%llx)",
			ctx_buf->queue, (unsigned long long)ctx_buf->vaddr,
			(unsigned long long)ctx_buf->daddr);

		if (dev_ctx->queue[ctx_buf->queue].desc.smem_alloc) {
			ctx_buf->paddr =
				mtk_dip_smem_iova_to_phys
				(&dev_ctx->smem_device->dev,
				 ctx_buf->daddr);
		} else {
			dev_dbg(&dev_ctx->pdev->dev,
				"No pa provided: not physical continuous\n");
			ctx_buf->paddr = 0;
		}
		ctx_buf->state = MTK_DIP_CTX_BUFFER_PROCESSING;
	}

	if (mtk_dip_ctx_process_frame(dev_ctx, bundle)) {
		dev_err(&dev_ctx->pdev->dev,
			"mtk_dip_ctx_process_frame failed: frame(%d)\n",
			bundle->id);
		goto FAILE_JOB_NOT_TRIGGER;
	}

	if (dev_ctx->mode ==
			MTK_DIP_CTX_MODE_DEBUG_BYPASS_JOB_TRIGGER) {
		memset(&fram_param, 0,
		       sizeof(struct mtk_dip_ctx_finish_param));
		fram_param.frame_id = bundle->id;
		fram_param.state = MTK_DIP_CTX_FRAME_DATA_DONE;
		dev_dbg(&dev_ctx->pdev->dev,
			"Ctx(%d) in HW bypass mode, will not trigger hw\n",
			dev_ctx->ctx_id);
		mtk_dip_ctx_core_job_finish(dev_ctx,
					    (void *)&fram_param);
		return 0;
	}

	if (mtk_dip_ctx_core_job_start(dev_ctx, &s_param))
		goto FAILE_JOB_NOT_TRIGGER;

	return 0;

FAILE_JOB_NOT_TRIGGER:
	dev_err(&dev_ctx->pdev->dev,
		"FAILE_JOB_NOT_TRIGGER: init fram_param: %llx\n",
		(unsigned long long)&fram_param);
	memset(&fram_param, 0, sizeof(struct mtk_dip_ctx_finish_param));
	fram_param.frame_id = bundle->id;
	fram_param.state = MTK_DIP_CTX_FRAME_DATA_ERROR;
	dev_dbg(&dev_ctx->pdev->dev,
		"Call mtk_dip_ctx_core_job_finish_cb: fram_param: %llx",
		(unsigned long long)&fram_param);
	mtk_dip_ctx_core_job_finish(dev_ctx, (void *)&fram_param);

	return -EINVAL;
}
EXPORT_SYMBOL_GPL(mtk_dip_ctx_trigger_job);

void mtk_dip_ctx_buf_init(struct mtk_dip_ctx_buffer *b,
			  unsigned int queue, dma_addr_t daddr)
{
	b->state = MTK_DIP_CTX_BUFFER_NEW;
	b->queue = queue;
	b->daddr = daddr;
}
EXPORT_SYMBOL_GPL(mtk_dip_ctx_buf_init);

enum mtk_dip_ctx_buffer_state
	mtk_dip_ctx_get_buffer_state(struct mtk_dip_ctx_buffer *b)
{
	return b->state;
}

int mtk_dip_ctx_is_streaming(struct mtk_dip_ctx *ctx)
{
	return ctx->streaming;
}
EXPORT_SYMBOL_GPL(mtk_dip_ctx_is_streaming);

int mtk_dip_ctx_init_frame_bundles(struct mtk_dip_ctx *dev_ctx)
{
	int i = 0;

	dev_ctx->num_frame_bundle = VB2_MAX_FRAME;

	spin_lock(&dev_ctx->qlock);

	/* Reset the queue*/
	INIT_LIST_HEAD(&dev_ctx->processing_frames.list);
	INIT_LIST_HEAD(&dev_ctx->free_frames.list);

	for (i = 0; i < dev_ctx->num_frame_bundle; i++) {
		struct mtk_dip_ctx_frame_bundle *frame_bundle =
			&dev_ctx->frame_bundles[i];
		frame_bundle->state = MTK_DIP_CTX_FRAME_NEW;
		list_add_tail(&frame_bundle->list, &dev_ctx->free_frames.list);
	}

	spin_unlock(&dev_ctx->qlock);

	return 0;
}

static int mtk_dip_ctx_process_frame(struct mtk_dip_ctx *dev_ctx,
				     struct mtk_dip_ctx_frame_bundle
				     *frame_bundle)
{
	spin_lock(&dev_ctx->qlock);

	frame_bundle->state = MTK_DIP_CTX_FRAME_PROCESSING;
	list_del(&frame_bundle->list);
	list_add_tail(&frame_bundle->list, &dev_ctx->processing_frames.list);

	spin_unlock(&dev_ctx->qlock);
	return 0;
}

/* Since the ISP physical doesn't guanartee FIFO order when processing */
/* the frame, for example, flushing buffers when streaming off, */
/* we search the list to get the frame by frame id */
struct mtk_dip_ctx_frame_bundle *mtk_dip_ctx_get_processing_frame
(struct mtk_dip_ctx *dev_ctx, int frame_id)
{
	struct mtk_dip_ctx_frame_bundle *frame_bundle = NULL;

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

static int mtk_dip_ctx_free_frame(struct mtk_dip_ctx *dev_ctx,
				  struct mtk_dip_ctx_frame_bundle *frame_bundle)
{
	spin_lock(&dev_ctx->qlock);

	frame_bundle->state = MTK_DIP_CTX_FRAME_NEW;
	list_del(&frame_bundle->list);
	list_add_tail(&frame_bundle->list, &dev_ctx->free_frames.list);

	spin_unlock(&dev_ctx->qlock);

	return 0;
}

static struct mtk_dip_ctx_frame_bundle *mtk_dip_ctx_get_free_frame
	(struct mtk_dip_ctx *dev_ctx)
{
	struct mtk_dip_ctx_frame_bundle *frame_bundle = NULL;

	spin_lock(&dev_ctx->qlock);
	list_for_each_entry(frame_bundle,
			    &dev_ctx->free_frames.list, list){
		if (frame_bundle->state == MTK_DIP_CTX_FRAME_NEW) {
			frame_bundle->state = MTK_DIP_CTX_FRAME_PREPARED;
			dev_dbg(&dev_ctx->pdev->dev, "Found free frame\n");
			spin_unlock(&dev_ctx->qlock);
			return frame_bundle;
		}
	}
	spin_unlock(&dev_ctx->qlock);
	dev_err(&dev_ctx->pdev->dev,
		"Can't found any bundle is MTK_DIP_CTX_FRAME_NEW\n");
	return NULL;
}

int mtk_dip_ctx_finish_frame(struct mtk_dip_ctx *dev_ctx,
			     struct mtk_dip_ctx_frame_bundle *frame_bundle,
			     int done)
{
	spin_lock(&dev_ctx->qlock);
	frame_bundle->state = MTK_DIP_CTX_FRAME_PROCESSING;
	list_add_tail(&frame_bundle->list, &dev_ctx->processing_frames.list);
	spin_unlock(&dev_ctx->qlock);
	return 0;
}

static void mtk_dip_ctx_queue_event_frame_done
	(struct mtk_dip_ctx *dev_ctx,
	struct mtk_dip_dev_frame_done_event_data *fdone)
{
	struct v4l2_event event;
	/* Carried the frame done information in */
	/* data field of event */
	struct mtk_dip_dev_frame_done_event_data *evt_frame_data =
		(void *)event.u.data;

	memset(&event, 0, sizeof(event));

	evt_frame_data->frame_id = fdone->frame_id;

	event.type = V4L2_EVENT_MTK_DIP_FRAME_DONE;
	v4l2_event_queue_fh(&dev_ctx->fh->vfh, &event);
}

enum {
	mtk_dip_pixel_mode_default = 0,
	mtk_dip_pixel_mode_1, /* 1 pixel mode */
	mtk_dip_pixel_mode_2, /* 2 pixel mode */
	mtk_dip_pixel_mode_4, /* 4 pixel mode */
	pixel_mode_num,
};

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
	stride = mtk_dip_pass1_align_pack_size(stride,
					       pix_mode,
						      pix_fmt);

	pr_debug("packed width:%d, pix_mode:%d, stride:%d\n",
		 width, pix_mode, stride);

	return stride;
}

static void set_img_fmt(struct v4l2_pix_format_mplane *mfmt_to_fill,
			struct mtk_dip_ctx_format *ctx_fmt)
{
	int i = 0;

	mfmt_to_fill->pixelformat = ctx_fmt->fmt.img.pixelformat;
	mfmt_to_fill->num_planes = ctx_fmt->fmt.img.num_planes;

	pr_debug("%s: Fmt(%d),w(%d),h(%d)\n",
		 __func__,
		 mfmt_to_fill->pixelformat,
		 mfmt_to_fill->width,
		 mfmt_to_fill->height);

	/* The implementation wil be adjust after integrating MDP module */
	/* since it provides the common format suppporting function */
	for (i = 0 ; i < mfmt_to_fill->num_planes; ++i) {
		int bpl;
		int sizeimage;

		if (mfmt_to_fill->pixelformat ==
		    V4L2_PIX_FMT_MTISP_B10 ||
		    mfmt_to_fill->pixelformat ==
		    V4L2_PIX_FMT_MTISP_B8) {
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
				ctx_fmt->fmt.img.row_depth[i]) / 8;
		}

		sizeimage = (mfmt_to_fill->width * mfmt_to_fill->height *
			     ctx_fmt->fmt.img.depth[i]) / 8;

		mfmt_to_fill->plane_fmt[i].bytesperline = bpl;

		mfmt_to_fill->plane_fmt[i].sizeimage = sizeimage;

		pr_debug("plane(%d):bpl(%d),sizeimage(%u)\n",
			 i,  bpl,
			 mfmt_to_fill->plane_fmt[i].sizeimage);
	}
}

static void set_meta_fmt(struct v4l2_meta_format *metafmt_to_fill,
			 struct mtk_dip_ctx_format *ctx_fmt)
{
	metafmt_to_fill->dataformat = ctx_fmt->fmt.meta.dataformat;

	if (ctx_fmt->fmt.meta.max_buffer_size <= 0 ||
	    ctx_fmt->fmt.meta.max_buffer_size
				> MTK_DIP_CTX_META_BUF_DEFAULT_SIZE){
		pr_warn("Invalid meta buf size(%u), use default(%u)\n",
			ctx_fmt->fmt.meta.max_buffer_size,
			MTK_DIP_CTX_META_BUF_DEFAULT_SIZE);
		metafmt_to_fill->buffersize = MTK_DIP_CTX_META_BUF_DEFAULT_SIZE;
	} else {
		pr_debug("Use meta size(%u)\n",
			 ctx_fmt->fmt.meta.max_buffer_size);
		metafmt_to_fill->buffersize = ctx_fmt->fmt.meta.max_buffer_size;
	}
}

/* Get the default format setting */
int mtk_dip_ctx_format_load_default_fmt(struct mtk_dip_ctx_queue *queue,
					struct v4l2_format *fmt_to_fill)
{
	struct mtk_dip_ctx_format *ctx_fmt = NULL;

	if (queue->desc.num_fmts == 0)
		return 0; /* no format support list associated to this queue */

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
			node_fmt->width = MTK_DIP_OUTPUT_MAX_WIDTH;
			node_fmt->height = MTK_DIP_OUTPUT_MAX_HEIGHT;
		} else {
			fmt_to_fill->type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
			node_fmt->width = MTK_DIP_INPUT_MAX_WIDTH;
			node_fmt->height = MTK_DIP_INPUT_MAX_HEIGHT;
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
EXPORT_SYMBOL_GPL(mtk_dip_ctx_format_load_default_fmt);

static struct mtk_dip_ctx_format *mtk_dip_ctx_find_fmt
	(struct mtk_dip_ctx *dev_ctx,
	 struct mtk_dip_ctx_queue *queue,
	 u32 format)
{
	int i;
	struct mtk_dip_ctx_format *ctx_fmt;

	dev_dbg(&dev_ctx->pdev->dev, "fmt to find(%x)\n", format);
	for (i = 0; i < queue->desc.num_fmts; i++) {
		ctx_fmt = &queue->desc.fmts[i];
		if (queue->desc.image) {
			dev_dbg(&dev_ctx->pdev->dev,
				"idx(%d), pixelformat(%x), fmt(%x)\n",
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

int mtk_dip_ctx_fmt_set_meta(struct mtk_dip_ctx *dev_ctx,
			     int queue_id,
	struct v4l2_meta_format *user_fmt,
	struct v4l2_meta_format *node_fmt
	)
{
	struct mtk_dip_ctx_queue *queue = NULL;
	struct mtk_dip_ctx_format *ctx_fmt;

	if (queue_id >= dev_ctx->queues_attr.total_num) {
		pr_err("Invalid queue id:%d\n", queue_id);
		return -EINVAL;
	}

	queue = &dev_ctx->queue[queue_id];

	if (!user_fmt || !node_fmt)
		return -EINVAL;

	ctx_fmt = mtk_dip_ctx_find_fmt(dev_ctx, queue,
				       user_fmt->dataformat);

	if (!ctx_fmt)
		return -EINVAL;

	queue->ctx_fmt = ctx_fmt;
	set_meta_fmt(node_fmt, ctx_fmt);
	*user_fmt = *node_fmt;

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_dip_ctx_fmt_set_meta);

int mtk_dip_ctx_fmt_set_img(struct mtk_dip_ctx *dev_ctx,
			    int queue_id,
	struct v4l2_pix_format_mplane *user_fmt,
	struct v4l2_pix_format_mplane *node_fmt)
{
	struct mtk_dip_ctx_queue *queue = NULL;
	struct mtk_dip_ctx_format *ctx_fmt;

	if (queue_id >= dev_ctx->queues_attr.total_num) {
		pr_err("Invalid queue id:%d\n", queue_id);
		return -EINVAL;
	}

	queue = &dev_ctx->queue[queue_id];

	if (!user_fmt || !node_fmt)
		return -EINVAL;

	ctx_fmt = mtk_dip_ctx_find_fmt(dev_ctx, queue,
				       user_fmt->pixelformat);

	if (!ctx_fmt)
		return -EINVAL;

	queue->ctx_fmt = ctx_fmt;
	node_fmt->width = user_fmt->width;
	node_fmt->height = user_fmt->height;

	set_img_fmt(node_fmt, ctx_fmt);

	*user_fmt = *node_fmt;

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_dip_ctx_fmt_set_img);

int mtk_dip_ctx_streamon(struct mtk_dip_ctx *dev_ctx)
{
	int r = 0;

	if (!dev_ctx)
		return -EINVAL;

	if (dev_ctx->streaming) {
		dev_dbg(&dev_ctx->pdev->dev,
			"ctx(%d): device already stream on\n",
			dev_ctx->ctx_id);
		return -EBUSY;
	}

	r = mtk_dip_streamon(dev_ctx->pdev, dev_ctx->ctx_id);

	if (r) {
		dev_err(&dev_ctx->pdev->dev,
			"ctx(%d):failed to start hw\n",
			dev_ctx->ctx_id);
		return -EBUSY;
	}

	dev_ctx->streaming = 1;

	dev_dbg(&dev_ctx->pdev->dev,
		"ctx(%d):start hw\n", dev_ctx->ctx_id);

	r = mtk_dip_dev_queue_buffers(mtk_dip_ctx_to_dev(dev_ctx),
				      1);

	if (r)
		dev_err(&dev_ctx->pdev->dev,
			"ctx(%d):failed to queue initial buffers (%d)",
			dev_ctx->ctx_id, r);

	return r;
}
EXPORT_SYMBOL_GPL(mtk_dip_ctx_streamon);

int mtk_dip_ctx_streamoff(struct mtk_dip_ctx *dev_ctx)
{
	int r = 0;

	if (!dev_ctx)
		return -EINVAL;

	if (!dev_ctx->streaming) {
		dev_warn(&dev_ctx->pdev->dev,
			 "ctx(%d):device already stream off\n",
			 dev_ctx->ctx_id);
		return -EBUSY;
	}

	r = mtk_dip_streamoff(dev_ctx->pdev, dev_ctx->ctx_id);

	if (r) {
		dev_warn(&dev_ctx->pdev->dev,
			 "ctx(%d):failed to stop hw\n",
			 dev_ctx->ctx_id);
		return -EBUSY;
	}

	dev_ctx->streaming = 0;

	dev_dbg(&dev_ctx->pdev->dev, "ctx(%d):stop hw\n",
		dev_ctx->ctx_id);

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_dip_ctx_streamoff);

int mtk_dip_ctx_open(struct mtk_dip_ctx *dev_ctx)
{
	if (!dev_ctx)
		return -EINVAL;

	dev_dbg(&dev_ctx->pdev->dev, "open ctx(%d):dev(%llx)\n",
		dev_ctx->ctx_id,
		(long long)&dev_ctx->pdev->dev);

	/* Workaround for SCP EMI access */
	mtk_dip_smem_enable_mpu(&dev_ctx->smem_device->dev);

	/* Init the frame bundle pool */
	mtk_dip_ctx_init_frame_bundles(dev_ctx);

	return mtk_dip_open(dev_ctx->pdev);
}
EXPORT_SYMBOL_GPL(mtk_dip_ctx_open);

int mtk_dip_ctx_release(struct mtk_dip_ctx *dev_ctx)
{
	if (!dev_ctx)
		return -EINVAL;

	dev_dbg(&dev_ctx->pdev->dev, "release ctx(%d):dev(%llx)\n",
		dev_ctx->ctx_id,
		(long long)&dev_ctx->pdev->dev);

	return mtk_dip_release(dev_ctx->pdev);
}
EXPORT_SYMBOL_GPL(mtk_dip_ctx_release);

#ifdef MTK_DIP_CTX_DIP_V4L2_UT
static int check_and_refill_dip_ut_start_ipi_param
	(struct img_ipi_frameparam *ipi_param,
	 struct mtk_dip_ctx_buffer *ctx_buf_in,
	 struct mtk_dip_ctx_buffer *ctx_buf_out)
{
	/* Check the buffer size information from user space */
	int ret = 0;
	unsigned char *buffer_ptr = NULL;
	const unsigned int src_width = 3264;
	const unsigned int src_height = 1836;
	const unsigned int dst_width = 1920;
	const unsigned int dst_height = 1080;
	const unsigned int in_stride_size =
		sizeof(g_imgi_array_3264x1836_b10) / src_height;
	const unsigned int out_size = dst_width * dst_height * 2;
	const unsigned int out_stride_size = dst_width * 2;
	const unsigned int crop_top = 0;
	const unsigned int crop_left = 0;
	const unsigned int crop_width = src_width;
	const unsigned int crop_height = src_height;
	const unsigned int crop_left_subpix = 0;
	const unsigned int crop_top_subpix = 0;
	const unsigned int crop_width_subpix = 0;
	const unsigned int crop_height_subpix = 0;
	const unsigned int rotation = 0;

	/* Copy the image to the buffer address */
	if (!ctx_buf_in) {
		pr_err("[CHK] ctx_buf_in(%llx) can't be NULL\n",
		       (unsigned long long)ctx_buf_in);
		ret = -EINVAL;
	} else {
		if (!ctx_buf_in->vaddr) {
			pr_err("[CHK] ctx_buf_in(%llx)->vaddr(%llx) can't be NULL\n",
			       (unsigned long long)ctx_buf_in,
				(unsigned long long)ctx_buf_in->vaddr);
			ret = -EINVAL;
		}
		buffer_ptr = ctx_buf_in->vaddr;
		pr_err("[CHK] Load image data(%llx) to vaddr(%llx)\n",
		       (unsigned long long)g_imgi_array_3264x1836_b10,
		(unsigned long long)buffer_ptr);
		memcpy(buffer_ptr, g_imgi_array_3264x1836_b10,
		       sizeof(g_imgi_array_3264x1836_b10));
	}

	if (ipi_param->num_inputs != 1 ||
	    ipi_param->num_outputs != 1 ||
	    ipi_param->type != STREAM_ISP_IC) {
		pr_err("PARAM-CHK:Failed,num_in(%d),num_out(%d),type(%d)\n",
		       ipi_param->num_inputs, ipi_param->num_outputs,
			ipi_param->type);
		ret = -EINVAL;
	}

	if (ipi_param->inputs[0].buffer.format.width !=
			src_width ||
		ipi_param->inputs[0].buffer.format.height !=
			src_height) {
		pr_err("PARAM-CHK:Failed,input w(%d),h(%d) should be w(%d),h(%d)\n",
		       ipi_param->inputs[0].buffer.format.width,
			ipi_param->inputs[0].buffer.format.height,
			src_width,
			src_height);
		ret = -EINVAL;
	}

	if (ipi_param->inputs[0].buffer.format.colorformat
			!= MDP_COLOR_BAYER10) {
		pr_err("PARAM-CHK:Failed,input colorformat(%d) should be(%d)\n",
		       ipi_param->inputs[0].buffer.format.colorformat,
			MDP_COLOR_BAYER10);
		ret = -EINVAL;
	}

	if (ipi_param->inputs[0].buffer.format.plane_fmt[0].size
			!= sizeof(g_imgi_array_3264x1836_b10)) {
		pr_err("[CHK]Failed,input size(%u) should be(%ld)\n",
		       ipi_param->inputs[0].buffer.format.plane_fmt[0].size,
			sizeof(g_imgi_array_3264x1836_b10));
		ret = -EINVAL;
	}

	if (ipi_param->inputs[0].buffer.format.plane_fmt[0].stride
			!= in_stride_size) {
		pr_err("[CHK]Failed,intput stride size(%d) should be(%d)\n",
		       ipi_param->inputs[0].buffer.format.plane_fmt[0].stride,
			in_stride_size);
		ret = -EINVAL;
	}

	if (ipi_param->inputs[0].buffer.format.ycbcr_prof != 1) {
		pr_err("[CHK]Failed,intput ycbcr_prof(%d) should be(%d)\n",
		       ipi_param->inputs[0].buffer.format.ycbcr_prof,
			1);
		ret = -EINVAL;
	}

	if (ipi_param->inputs[0].buffer.usage != 0) {
		pr_err("[CHK]Failed, input buffer usage (%d) should be(%d)\n",
		       ipi_param->inputs[0].buffer.usage,
			0);
		ret = -EINVAL;
	}

	if (ipi_param->outputs[0].buffer.usage != 0) {
		pr_err("[CHK]Failed, output buffer usage (%d) should be(%d)\n",
		       ipi_param->outputs[0].buffer.usage,
			0);
		ret = -EINVAL;
	}

	if (ipi_param->outputs[0].buffer.format.width != dst_width ||
	    ipi_param->outputs[0].buffer.format.height != dst_height) {
		pr_err("[CHK]Failed,output w(%d),h(%d) should be w(%d),h(%d)\n",
		       ipi_param->outputs[0].buffer.format.width,
			ipi_param->outputs[0].buffer.format.height,
			dst_width,
			dst_width);
		ret = -EINVAL;
	}

	if (ipi_param->outputs[0].buffer.format.colorformat
			!= MDP_COLOR_YUYV) {
		pr_err("[CHK]Failed,input colorformat(%d) should be(%d)\n",
		       ipi_param->outputs[0].buffer.format.colorformat,
			MDP_COLOR_YUYV);
		ret = -EINVAL;
	}

	if (ipi_param->outputs[0].buffer.format.ycbcr_prof
			!= 0) {
		pr_err("[CHK]Failed,intput ycbcr_prof(%d) should be(%d)\n",
		       ipi_param->outputs[0].buffer.format.ycbcr_prof,
			0);
		ret = -EINVAL;
	}

	if (ipi_param->outputs[0].buffer.format.plane_fmt[0].size
			!= out_size) {
		pr_err("[CHK]Failed,input size(%u) should be(%u)\n",
		       ipi_param->outputs[0].buffer.format.plane_fmt[0].size,
			out_size);
		ret = -EINVAL;
	}

	if (ipi_param->outputs[0].buffer.format.plane_fmt[0].stride
			!= out_stride_size) {
		pr_err("[CHK]Failed,output stride size(%d) should be(%d)\n",
		       ipi_param->outputs[0].buffer.format.plane_fmt[0].stride,
			out_stride_size);
		ret = -EINVAL;
	}

	if (ipi_param->outputs[0].crop.left != crop_left ||
	    ipi_param->outputs[0].crop.top != crop_top ||
		ipi_param->outputs[0].crop.width != crop_width ||
		ipi_param->outputs[0].crop.height != crop_height ||
		ipi_param->outputs[0].crop.left_subpix != crop_left_subpix ||
		ipi_param->outputs[0].crop.top_subpix != crop_top_subpix ||
		ipi_param->outputs[0].crop.width_subpix != crop_width_subpix ||
		ipi_param->outputs[0].crop.height_subpix !=
			crop_height_subpix ||
		ipi_param->outputs[0].rotation != rotation) {
		pr_err("[CHK]Failed, crop setting: c_l(%d),c_t(%d),c_w(%d),c_h(%d)\n"
			ipi_param->outputs[0].crop.left,
			ipi_param->outputs[0].crop.top,
			ipi_param->outputs[0].crop.width,
			ipi_param->outputs[0].crop.height);
		pr_err("c_ls(%d),c_ts(%d),c_ws(%d),c_hs(%d),r(%d)\n",
		       ipi_param->outputs[0].crop.left_subpix,
			ipi_param->outputs[0].crop.top_subpix,
			ipi_param->outputs[0].crop.width_subpix,
			ipi_param->outputs[0].crop.height_subpix,
			ipi_param->outputs[0].rotation);

		pr_err("[CHK]crop setting must be: c_l(%d),c_t(%d),c_w(%d),c_h(%d)\n"
			crop_left, crop_top, crop_width, crop_height);

		pr_err("c_ls(%d),c_ts(%d),c_ws(%d),c_hs(%d),r(%d)\n",
		       crop_left_subpix, crop_top_subpix, crop_width_subpix,
			crop_height_subpix, rotation);
		ret = -EINVAL;
	}

	return ret;
}
#endif /* MTK_DIP_CTX_DIP_V4L2_UT */

static enum mdp_ycbcr_profile map_ycbcr_prof_mplane
	(struct v4l2_pix_format_mplane *pix_mp,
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
/* Required MDP macro: */
/* - MDP_COLOR_BITS_PER_PIXEL */
/* - MDP_COLOR_GET_PLANE_COUNT */
/* - MDP_COLOR_IS_BLOCK_MODE */
static u32 dip_mdp_fmt_get_stride(const struct mtk_dip_ctx_mdp_format *fmt,
				  u32 bytesperline, unsigned int plane)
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
/* - MDP_COLOR_GET_PLANE_COUNT */
/* - MDP_COLOR_GET_H_SUBSAMPLE */
/* - MDP_COLOR_IS_UV_COPLANE */
/* - MDP_COLOR_IS_BLOCK_MODE */
static u32 dip_mdp_fmt_get_stride_contig
	(const struct mtk_dip_ctx_mdp_format *fmt,
	 u32 pix_stride, unsigned int plane)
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
/* Stride that is accepted by MDP HW of format with contiguous planes */
/* - MDP_COLOR_BITS_PER_PIXEL */
/* - MDP_COLOR_GET_PLANE_COUNT */
/* - MDP_COLOR_GET_V_SUBSAMPLE */
/* - MDP_COLOR_IS_BLOCK_MODE */
static u32 dip_mdp_fmt_get_plane_size
	(const struct mtk_dip_ctx_mdp_format *fmt,
	 u32 stride, u32 height, unsigned int plane)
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

static int is_contig_mp_buffer(struct mtk_dip_ctx_buffer *ctx_buf)
{
	struct v4l2_pix_format_mplane *pix_mp = &ctx_buf->fmt.pix_mp;

	if (MDP_COLOR_GET_PLANE_COUNT(ctx_buf->ctx_fmt->fmt.img.mdp_color)
	    == 1) {
		/* debug only */
		if (pix_mp->pixelformat == V4L2_PIX_FMT_YVU420)
			pr_err("YVU420 should not be contig_mp_buffer\n");
		return 0;
	} else {
		return 1;
	}
}

static int fill_ipi_img_param_mp(struct mtk_dip_ctx *dev_ctx,
				 struct img_image_buffer *b,
				 struct mtk_dip_ctx_buffer *ctx_buf,
				 char *buf_name)
{
	struct v4l2_pix_format_mplane *pix_mp = NULL;
	struct mtk_dip_ctx_mdp_format *mdp_fmt = NULL;
	unsigned int i;
	unsigned int total_plane_size = 0;

	if (!ctx_buf->ctx_fmt) {
		dev_err(&dev_ctx->pdev->dev,
			"%s's ctx format not set\n", buf_name);
		return -EINVAL;
	}

	pix_mp = &ctx_buf->fmt.pix_mp;
	mdp_fmt = &ctx_buf->ctx_fmt->fmt.img;

	b->format.colorformat = ctx_buf->ctx_fmt->fmt.img.mdp_color;
	b->format.width = ctx_buf->fmt.pix_mp.width;
	b->format.height = ctx_buf->fmt.pix_mp.height;
	b->format.ycbcr_prof =
		map_ycbcr_prof_mplane(pix_mp,
				      ctx_buf->ctx_fmt->fmt.img.mdp_color);

	dev_dbg(&dev_ctx->pdev->dev,
		"IPI(%s): w(%d),h(%d),c(%x)\n",
		buf_name,
		b->format.width,
		b->format.height,
		b->format.colorformat);

	for (i = 0; i < pix_mp->num_planes; ++i) {
		u32 stride =
			dip_mdp_fmt_get_stride
			(mdp_fmt, pix_mp->plane_fmt[i].bytesperline, i);

		b->format.plane_fmt[i].stride = stride;
		b->format.plane_fmt[i].size =
			dip_mdp_fmt_get_plane_size(mdp_fmt,
						   stride,
						   pix_mp->height, i);
		b->iova[i] = ctx_buf->daddr;
		dev_dbg(&dev_ctx->pdev->dev,
			"Contiguous-mp-buf:plane(%i),stride(%d),size(%d),iova(%llx)",
			i,
			b->format.plane_fmt[i].stride,
			b->format.plane_fmt[i].size,
			(unsigned long long)b->iova[i]);
		total_plane_size = b->format.plane_fmt[i].size;
	}

	for (; i < MDP_COLOR_GET_PLANE_COUNT(b->format.colorformat); ++i) {
		u32 stride =
			dip_mdp_fmt_get_stride_contig
			(mdp_fmt, b->format.plane_fmt[0].stride, i);

		b->format.plane_fmt[i].stride = stride;
		b->format.plane_fmt[i].size =
			dip_mdp_fmt_get_plane_size(mdp_fmt, stride,
						   pix_mp->height, i);
		b->iova[i] = b->iova[i - 1] + b->format.plane_fmt[i - 1].size;
		dev_dbg(&dev_ctx->pdev->dev,
			"Contiguous-mp-buf:plane(%i),stride(%d),size(%d),iova(%llx)",
			i,
			b->format.plane_fmt[i].stride,
			b->format.plane_fmt[i].size,
			(unsigned long long)b->iova[i]);
		total_plane_size += b->format.plane_fmt[i].size;
	}

	b->usage = ctx_buf->buffer_usage;

	dev_dbg(&dev_ctx->pdev->dev,
		"Contiguous-mp-buf(%s),v4l2-sizeimage(%d),total-plane-size(%d)\n",
		buf_name,
		pix_mp->plane_fmt[0].sizeimage,
		total_plane_size);

	return 0;
}

static int fill_ipi_img_param(struct mtk_dip_ctx *dev_ctx,
			      struct img_image_buffer *img,
			      struct mtk_dip_ctx_buffer *ctx_buf,
			      char *buf_name)
{
		int bpl;

		img->format.width = ctx_buf->fmt.pix_mp.width;
		img->format.height = ctx_buf->fmt.pix_mp.height;

		if (ctx_buf->ctx_fmt) {
			img->format.colorformat =
				ctx_buf->ctx_fmt->fmt.img.mdp_color;
		} else {
			dev_err(&dev_ctx->pdev->dev,
				"%s's ctx format not set\n", buf_name);
			return -EINVAL;
		}

		img->format.plane_fmt[0].size =
			ctx_buf->fmt.pix_mp.plane_fmt[0].sizeimage;

		if (ctx_buf->fmt.pix_mp.pixelformat ==
		    V4L2_PIX_FMT_MTISP_B10) {
			bpl = mtk_dip_pass1_cal_main_stride
				(img->format.width,
				 ctx_buf->fmt.pix_mp.pixelformat,
				 mtk_dip_pixel_mode_1);
			bpl = ALIGN(bpl, 4);
		} else if (ctx_buf->fmt.pix_mp.pixelformat ==
			   V4L2_PIX_FMT_MTISP_F10) {
			bpl = mtk_dip_pass1_cal_pack_stride
				(img->format.width,
				 ctx_buf->fmt.pix_mp.pixelformat,
				 mtk_dip_pixel_mode_1);
			bpl = ALIGN(bpl, 4);
		} else {
			bpl = ctx_buf->fmt.pix_mp.plane_fmt[0].bytesperline;
		}

		img->format.plane_fmt[0].stride = bpl;
		img->iova[0] = ctx_buf->daddr;
		img->usage = ctx_buf->buffer_usage;

		dev_dbg(&dev_ctx->pdev->dev,
			"IPI(%s): w(%d),h(%d),c(%x)\n",
			buf_name,
			img->format.width,
			img->format.height,
			img->format.colorformat);

		dev_dbg(&dev_ctx->pdev->dev,
			"size(%d), stride(%d),ycbcr(%d),iova(%llx),u(%d)\n",
			img->format.plane_fmt[0].size,
			img->format.plane_fmt[0].stride,
			img->format.ycbcr_prof,
			(unsigned long long)img->iova[0],
			img->usage);

		return 0;
}

static int fill_input_ipi_param(struct mtk_dip_ctx *dev_ctx,
				struct img_input *iin,
				struct mtk_dip_ctx_buffer *ctx_buf,
				char *buf_name)
{
		struct img_image_buffer *img = &iin->buffer;

		dev_dbg(&dev_ctx->pdev->dev,
			"To fill ipi param for ctx(%d)\n",
			dev_ctx->ctx_id);

		/* Will map the vale with V4L2 color space in the future */
		img->format.ycbcr_prof = 1;
		if (is_contig_mp_buffer(ctx_buf))
			return fill_ipi_img_param_mp(dev_ctx, img, ctx_buf,
						     buf_name);
		else
			return fill_ipi_img_param(dev_ctx, img, ctx_buf,
						  buf_name);
}

static int fill_output_ipi_param(struct mtk_dip_ctx *dev_ctx,
				 struct img_output *iout,
				 struct mtk_dip_ctx_buffer *ctx_buf_out,
				 struct mtk_dip_ctx_buffer *ctx_buf_in,
				 char *buf_name)
{
		int r = 0;
		struct img_image_buffer *img = &iout->buffer;

		/* Will map the vale with V4L2 color space in the future */
		img->format.ycbcr_prof = 0;

		if (is_contig_mp_buffer(ctx_buf_out))
			r = fill_ipi_img_param_mp(dev_ctx, img, ctx_buf_out,
						  buf_name);
		else
			r = fill_ipi_img_param(dev_ctx, img, ctx_buf_out,
					       buf_name);

		dev_dbg(&dev_ctx->pdev->dev,
			"%s:mtk_dip_ctx(%p):img_output(%p),ctx_buf_out(%p),ctx_buf_in(%p)\n",
			buf_name, dev_ctx, iout, ctx_buf_out, ctx_buf_in);

		iout->crop.left = 0;
		iout->crop.top = 0;
		iout->crop.width = ctx_buf_in->fmt.pix_mp.width;
		iout->crop.height = ctx_buf_in->fmt.pix_mp.height;
		iout->crop.left_subpix = 0;
		iout->crop.top_subpix = 0;
		iout->crop.width_subpix = 0;
		iout->crop.height_subpix = 0;
		iout->rotation = ctx_buf_out->rotation;

		dev_dbg(&dev_ctx->pdev->dev,
			"IPI-ext(%s):c_l(%d),c_t(%d),c_w(%d),c_h(%d)\n",
			buf_name, iout->crop.left, iout->crop.top,
			iout->crop.width,
			iout->crop.height);

		dev_dbg(&dev_ctx->pdev->dev,
			"c_ls(%d),c_ts(%d),c_ws(%d),c_hs(%d),r(%d)\n",
			iout->crop.left_subpix,
			iout->crop.top_subpix,
			iout->crop.width_subpix, iout->crop.height_subpix,
			iout->rotation);

		return r;
}

static int mtk_dip_ctx_core_job_start(struct mtk_dip_ctx *dev_ctx,
				      struct mtk_dip_ctx_start_param *param)
{
	struct platform_device *pdev = dev_ctx->pdev;
	int i = 0;
	int ret = 0;
	int out_img_buf_idx = 0;
	int in_img_buf_idx = 0;

	struct img_ipi_frameparam dip_param;
	struct mtk_dip_ctx_buffer *ctx_buf_in = NULL;
	struct mtk_dip_ctx_buffer *ctx_buf_out = NULL;
	struct mtk_dip_ctx_buffer *ctx_buf_tuning = NULL;

	int scan_queue_idx[] = {
		MTK_DIP_CTX_P2_RAW_QUEUE_IN, MTK_DIP_CTX_P2_TUNING_QUEUE_IN,
		MTK_DIP_CTX_P2_MDP0_QUEUE_OUT,	MTK_DIP_CTX_P2_MDP1_QUEUE_OUT};
	int total_buffer_scan = ARRAY_SIZE(scan_queue_idx);

	if (!pdev || !param) {
		dev_err(&pdev->dev,
			"pdev(%llx) and param(%llx) in start can't be NULL\n",
			(long long)pdev, (long long)param);
		return -EINVAL;
	}

	dev_dbg(&pdev->dev,
		"trigger mtk_dip_dip_start: pdev(%llx), frame(%x)\n",
		(long long)pdev, param->frame_bundle->id);

	/* Fill ipi params for P2 driver */
	memset(&dip_param, 0, sizeof(struct img_ipi_frameparam));

	dip_param.index = param->frame_bundle->id;
	dip_param.type = STREAM_ISP_IC;

	dev_dbg(&pdev->dev, "DIP frame idx(%d),num_out(%d),num_in(%d)\n",
		param->frame_bundle->id,
		dip_param.num_outputs,
		dip_param.num_inputs);

	/* Tuning buffer */
	ctx_buf_tuning =
		param->frame_bundle->buffers[MTK_DIP_CTX_P2_TUNING_QUEUE_IN];
	if (ctx_buf_tuning) {
		dev_dbg(&pdev->dev,
			"Tuning buf queued: pa(%llx),va(%llx),iova(%llx)\n",
			(unsigned long long)ctx_buf_tuning->paddr,
			(unsigned long long)ctx_buf_tuning->vaddr,
			(unsigned long long)ctx_buf_tuning->daddr);
		dip_param.tuning_data.pa = (uint32_t)ctx_buf_tuning->paddr;
		dip_param.tuning_data.va = (uint64_t)ctx_buf_tuning->vaddr;
		dip_param.tuning_data.iova = (uint32_t)ctx_buf_tuning->daddr;
	} else {
		dev_dbg(&pdev->dev,
			"Doesn't enqueued tuning buffer, by-pass\n");
	dip_param.tuning_data.pa = 0;
	dip_param.tuning_data.va = 0;
	dip_param.tuning_data.iova = 0;
	}

	/* Raw-in buffer */
	ctx_buf_in =
		param->frame_bundle->buffers[MTK_DIP_CTX_P2_RAW_QUEUE_IN];
	if (ctx_buf_in) {
		struct img_input *iin = &dip_param.inputs[in_img_buf_idx];

		fill_input_ipi_param(dev_ctx, iin, ctx_buf_in, "RAW");
		in_img_buf_idx++;
	}

	/* MDP 0 buffer */
	ctx_buf_out =
		param->frame_bundle->buffers[MTK_DIP_CTX_P2_MDP0_QUEUE_OUT];
	if (ctx_buf_out) {
		struct img_output *iout = &dip_param.outputs[out_img_buf_idx];

		fill_output_ipi_param(dev_ctx, iout, ctx_buf_out,
				      ctx_buf_in, "MPD0");
		out_img_buf_idx++;
	}

	/* MDP 1 buffer */
	ctx_buf_out =
		param->frame_bundle->buffers[MTK_DIP_CTX_P2_MDP1_QUEUE_OUT];
	if (ctx_buf_out) {
		struct img_output *iout = &dip_param.outputs[out_img_buf_idx];

		fill_output_ipi_param(dev_ctx, iout, ctx_buf_out,
				      ctx_buf_in,  "MPD1");
		out_img_buf_idx++;
	}

	/* IMG2O buffer */
	ctx_buf_out =
		param->frame_bundle->buffers[MTK_DIP_CTX_P2_IMG2_QUEUE_OUT];
	if (ctx_buf_out) {
		struct img_output *iout = &dip_param.outputs[out_img_buf_idx];

		fill_output_ipi_param(dev_ctx, iout, ctx_buf_out,
				      ctx_buf_in,  "IMG2O");
		out_img_buf_idx++;
	}

	/* IMG3O buffer */
	ctx_buf_out =
		param->frame_bundle->buffers[MTK_DIP_CTX_P2_IMG3_QUEUE_OUT];
	if (ctx_buf_out) {
		struct img_output *iout = &dip_param.outputs[out_img_buf_idx];

		fill_output_ipi_param(dev_ctx, iout, ctx_buf_out,
				      ctx_buf_in,  "IMG3O");
		out_img_buf_idx++;
	}

	/* VIPI buffer */
	ctx_buf_in =
		param->frame_bundle->buffers[MTK_DIP_CTX_P2_VIPI_QUEUE_IN];
	if (ctx_buf_in) {
		struct img_input *iin = &dip_param.inputs[in_img_buf_idx];

		fill_input_ipi_param(dev_ctx, iin, ctx_buf_in, "VIPI");
		in_img_buf_idx++;
	}

	/* LCEI buffer */
	ctx_buf_in =
		param->frame_bundle->buffers[MTK_DIP_CTX_P2_LCEI_QUEUE_IN];
	if (ctx_buf_in) {
		struct img_input *iin = &dip_param.inputs[in_img_buf_idx];

		fill_input_ipi_param(dev_ctx, iin, ctx_buf_in, "LCEI");
		in_img_buf_idx++;
	}

	dip_param.num_outputs = out_img_buf_idx;
	dip_param.num_inputs = in_img_buf_idx;
	dev_dbg(&pdev->dev, "Job CTX buf(frame=%d), img-in(%d), img-out(%d):\n",
		param->frame_bundle->id,
		dip_param.num_inputs,
		dip_param.num_outputs);

	/* Dump all information carried in this param */
	for (i = 0; i < total_buffer_scan; i++) {
		int queue_idx = scan_queue_idx[i];
		dma_addr_t daddr;
		void *vaddr = NULL;
		struct mtk_dip_ctx_buffer *buf =
			param->frame_bundle->buffers[queue_idx];

		dev_dbg(&pdev->dev, "get buf, queue = %d, addr = 0x%llx\n",
			queue_idx, (long long)buf);

		if (!buf) {
			dev_dbg(&pdev->dev, "CTX buf(frame=%d, queue=%d) is NULL(disabled)\n",
				param->frame_bundle->id, queue_idx);
			continue;
		}

		daddr = buf->daddr;
		vaddr = buf->vaddr;

		if (buf->image) {
			struct v4l2_pix_format_mplane *pix_fmt =
				&buf->fmt.pix_mp;

			if (!pix_fmt)
				dev_warn(&pdev->dev, "v4l2_pix_format is NULL,  queue=%d\n",
					 queue_idx);
			else
				dev_dbg(&pdev->dev,
					"Buf from frame(%d):w(%d),h(%d),fmt(%d),color(%d),size(%d)\n",
				buf->frame_id,
				pix_fmt->width,	pix_fmt->height,
				pix_fmt->pixelformat,
				pix_fmt->colorspace,
				pix_fmt->plane_fmt[0].sizeimage);
		} else {
			struct v4l2_meta_format *meta_fmt = &buf->fmt.meta;

			if (!meta_fmt)
				dev_warn(&pdev->dev, "meta_fmt is NULL,  queue=%d(disabled)\n",
					 queue_idx);
			else
				dev_dbg(&pdev->dev,
					"Buf from frame(%d):metatype(%d), size(%d)\n",
				buf->frame_id, meta_fmt->dataformat,
				meta_fmt->buffersize);
		}
	}

	dev_dbg(&pdev->dev,
		"Delegate job to mtk_dip_enqueue: pdev(%llx), frame(%d)\n",
		(long long)pdev, param->frame_bundle->id);
#ifdef MTK_DIP_CTX_DIP_V4L2_UT
	ret = check_and_refill_dip_ut_start_ipi_param(&dip_param,
						      ctx_buf_in, ctx_buf_out);
	if (ret)
		dev_err(&dev_ctx->pdev->dev, "DIP ipi param check failed!\n");
	else
		mtk_dip_enqueue(pdev, &dip_param);
#else
	ret = mtk_dip_enqueue(pdev, &dip_param);
#endif /* MTK_DIP_CTX_DIP_V4L2_UT */

	if (ret) {
		dev_warn(&pdev->dev,
			 "mtk_dip_enqueue failed: %d, will return buffer to user directly\n",
			 ret);
		return -EBUSY;
	}

	return ret;
}

