// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 Mediatek Corporation.
 * Copyright (c) 2017 Intel Corporation.
 * Copyright (C) 2017 Google, Inc.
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
 * MTK_DIP-dev is highly based on Intel IPU 3 chrome driver
 *
 */

#include <linux/module.h>
#include <linux/device.h>
#include <linux/pm_runtime.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <media/videobuf2-dma-contig.h>
#include "mtk_dip-dev.h"
#include "mtk_dip-ctrl.h"

static struct platform_device *mtk_dip_dev_of_find_smem_dev
	(struct platform_device *pdev);

/* Initliaze a mtk_dip_dev representing a completed HW ISP */
/* device */
int mtk_dip_dev_init(struct mtk_dip_dev *isp_dev,
		     struct platform_device *pdev,
	struct media_device *media_dev,
	struct v4l2_device *v4l2_dev)
{
	int r = 0;

	isp_dev->pdev = pdev;

	mutex_init(&isp_dev->lock);
	atomic_set(&isp_dev->qbuf_barrier, 0);
	init_waitqueue_head(&isp_dev->buf_drain_wq);

	r = mtk_dip_ctrl_init(&isp_dev->ctx);

	if (r) {
		dev_err(&isp_dev->pdev->dev,
			"failed to initialize ctrls (%d)\n", r);
		goto failed_ctrl;
	}

	/* v4l2 sub-device registration */
	r = mtk_dip_dev_mem2mem2_init(isp_dev, media_dev, v4l2_dev);

	if (r) {
		dev_err(&isp_dev->pdev->dev,
			"failed to create V4L2 devices (%d)\n", r);
		goto failed_mem2mem2;
	}

	return 0;

failed_ctrl:
failed_mem2mem2:
	mutex_destroy(&isp_dev->lock);
	return r;
}

int mtk_dip_dev_get_total_node(struct mtk_dip_dev *mtk_dip_dev)
{
	return mtk_dip_dev->ctx.queues_attr.total_num;
}

int mtk_dip_dev_mem2mem2_init(struct mtk_dip_dev *isp_dev,
			      struct media_device *media_dev,
	struct v4l2_device *v4l2_dev)
{
	int r, i;
	const int queue_master = isp_dev->ctx.queues_attr.master;

	pr_info("mem2mem2.name: %s\n", isp_dev->ctx.device_name);
	isp_dev->mem2mem2.name = isp_dev->ctx.device_name;
	isp_dev->mem2mem2.model = isp_dev->ctx.device_name;
	isp_dev->mem2mem2.num_nodes =
		mtk_dip_dev_get_total_node(isp_dev);
	isp_dev->mem2mem2.vb2_mem_ops = &vb2_dma_contig_memops;
	isp_dev->mem2mem2.buf_struct_size =
		sizeof(struct mtk_dip_dev_buffer);

	/* support UT only currently */
	isp_dev->mem2mem2.ctrl_handler =
		&isp_dev->ctx.ctrl_handler;

	isp_dev->mem2mem2.nodes = isp_dev->mem2mem2_nodes;
	isp_dev->mem2mem2.dev = &isp_dev->pdev->dev;

	for (i = 0; i < isp_dev->ctx.dev_node_num; i++) {
		isp_dev->mem2mem2.nodes[i].name =
			mtk_dip_dev_get_node_name(isp_dev, i);
		isp_dev->mem2mem2.nodes[i].output =
				i < isp_dev->ctx.queues_attr.input_offset;
		isp_dev->mem2mem2.nodes[i].dynamic =
			isp_dev->ctx.queue[i].desc.dynamic;
		isp_dev->mem2mem2.nodes[i].immutable = 0;
		isp_dev->mem2mem2.nodes[i].enabled = 0;
		atomic_set(&isp_dev->mem2mem2.nodes[i].sequence, 0);
	}

	/* Master queue is always enabled */
	isp_dev->mem2mem2.nodes[queue_master].immutable = 1;
	isp_dev->mem2mem2.nodes[queue_master].enabled = 1;

	pr_info("register v4l2 for %llx\n",
		(unsigned long long)isp_dev);
	r = mtk_dip_mem2mem2_v4l2_register(isp_dev, media_dev, v4l2_dev);

	if (r) {
		pr_err("v4l2 init failed, dev(ctx:%d)\n",
		       isp_dev->ctx.ctx_id);
		return r;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_dip_dev_mem2mem2_init);

void mtk_dip_dev_mem2mem2_exit(struct mtk_dip_dev *isp_dev)
{
	mtk_dip_v4l2_unregister(isp_dev);
}
EXPORT_SYMBOL_GPL(mtk_dip_dev_mem2mem2_exit);

char *mtk_dip_dev_get_node_name
	(struct mtk_dip_dev *isp_dev, int node)
{
	struct mtk_dip_ctx_queue_desc *mapped_queue_desc =
		&isp_dev->ctx.queue[node].desc;

	return mapped_queue_desc->name;
}

/* Get a free buffer from a video node */
static struct mtk_dip_ctx_buffer __maybe_unused *mtk_dip_dev_queue_getbuf
	(struct mtk_dip_dev *isp_dev, int node)
{
	struct mtk_dip_dev_buffer *buf;
	int queue = -1;

	if (node > isp_dev->ctx.dev_node_num || node < 0) {
		dev_err(&isp_dev->pdev->dev, "Invalid mtk_dip_dev node.\n");
		return NULL;
	}

	/* Get the corrosponding queue id of the video node */
	/* Currently the queue id is the same as the node number */
	queue = node;

	if (queue < 0) {
		dev_err(&isp_dev->pdev->dev, "Invalid mtk_dip_dev node.\n");
		return NULL;
	}

	/* Find first free buffer from the node */
	list_for_each_entry(buf, &isp_dev->mem2mem2.nodes[node].buffers,
			    m2m2_buf.list) {
		if (mtk_dip_ctx_get_buffer_state(&buf->ctx_buf)
			== MTK_DIP_CTX_BUFFER_NEW)
			return &buf->ctx_buf;
	}

	/* There were no free buffers*/
	return NULL;
}

int mtk_dip_dev_get_queue_id_of_dev_node(struct mtk_dip_dev *isp_dev,
					 struct mtk_dip_dev_video_device *node)
{
	return (node - isp_dev->mem2mem2.nodes);
}
EXPORT_SYMBOL_GPL(mtk_dip_dev_get_queue_id_of_dev_node);

int mtk_dip_dev_queue_buffers(struct mtk_dip_dev *isp_dev,
			      int initial)
{
	unsigned int node;
	int r = 0;
	struct mtk_dip_dev_buffer *ibuf;
	struct mtk_dip_ctx_frame_bundle bundle;
	const int mtk_dip_dev_node_num = mtk_dip_dev_get_total_node(isp_dev);
	const int queue_master = isp_dev->ctx.queues_attr.master;

	memset(&bundle, 0, sizeof(struct mtk_dip_ctx_frame_bundle));

	dev_dbg(&isp_dev->pdev->dev, "%s, init(%d)\n", __func__, initial);

	if (!mtk_dip_ctx_is_streaming(&isp_dev->ctx)) {
		pr_info("%s: stream is off, no hw enqueue triggered\n",
			__func__);
		return 0;
	}

	mutex_lock(&isp_dev->lock);

	/* Buffer set is queued to background driver (e.g. DIP, FD, and P1) */
	/* only when master input buffer is ready */
	if (!mtk_dip_dev_queue_getbuf(isp_dev, queue_master)) {
		mutex_unlock(&isp_dev->lock);
		return 0;
	}

	/* Check all node from the node after the master node */
	for (node = (queue_master + 1) % mtk_dip_dev_node_num;
		1; node = (node + 1) % mtk_dip_dev_node_num) {
		dev_dbg(&isp_dev->pdev->dev,
			"Check node(%d),queue enabled(%d),node enabled(%d)\n",
			node, isp_dev->queue_enabled[node],
			isp_dev->mem2mem2.nodes[node].enabled);

		/* May skip some node according the scenario in the future */
		if (isp_dev->queue_enabled[node] ||
		    isp_dev->mem2mem2.nodes[node].enabled) {
			struct mtk_dip_ctx_buffer *buf =
				mtk_dip_dev_queue_getbuf(isp_dev, node);
			char *node_name =
				mtk_dip_dev_get_node_name(isp_dev, node);

			if (!buf) {
				dev_dbg(&isp_dev->pdev->dev,
					"No free buffer of enabled node %s\n",
					node_name);
				break;
			}

			/* To show the debug message */
			ibuf = container_of(buf,
					    struct mtk_dip_dev_buffer, ctx_buf);
			dev_dbg(&isp_dev->pdev->dev,
				"may queue user %s buffer idx(%d) to ctx\n",
				node_name,
				ibuf->m2m2_buf.vbb.vb2_buf.index);
			mtk_dip_ctx_frame_bundle_add(&isp_dev->ctx,
						     &bundle, buf);
		}

		/* Stop if there is no free buffer in master input node */
		if (node == queue_master) {
			if (mtk_dip_dev_queue_getbuf(isp_dev, queue_master)) {
				/* Has collected all buffer required */
				mtk_dip_ctx_trigger_job(&isp_dev->ctx, &bundle);
			} else {
				pr_debug("no new buffer found in master node, not trigger job\n");
				break;
			}
		}
	}
	mutex_unlock(&isp_dev->lock);

	if (r && r != -EBUSY)
		goto failed;

	return 0;

failed:
	/*
	 * On error, mark all buffers as failed which are not
	 * yet queued to CSS
	 */
	dev_err(&isp_dev->pdev->dev,
		"failed to queue buffer to ctx on queue %i (%d)\n",
		node, r);

	if (initial)
		/* If we were called from streamon(), no need to finish bufs */
		return r;

	for (node = 0; node < mtk_dip_dev_node_num; node++) {
		struct mtk_dip_dev_buffer *buf, *buf0;

		if (!isp_dev->queue_enabled[node])
			continue;	/* Skip disabled queues */

		mutex_lock(&isp_dev->lock);
		list_for_each_entry_safe(buf, buf0,
					 &isp_dev->mem2mem2.nodes[node].buffers,
			m2m2_buf.list) {
			if (mtk_dip_ctx_get_buffer_state(&buf->ctx_buf) ==
				MTK_DIP_CTX_BUFFER_PROCESSING)
				continue;	/* Was already queued, skip */

			mtk_dip_v4l2_buffer_done(&buf->m2m2_buf.vbb.vb2_buf,
						 VB2_BUF_STATE_ERROR);
		}
		mutex_unlock(&isp_dev->lock);
	}

	return r;
}
EXPORT_SYMBOL_GPL(mtk_dip_dev_queue_buffers);

int mtk_dip_dev_core_init(struct platform_device *pdev,
			  struct mtk_dip_dev *isp_dev,
	struct mtk_dip_ctx_desc *ctx_desc)
{
	return mtk_dip_dev_core_init_ext(pdev,
		isp_dev, ctx_desc, NULL, NULL);
}
EXPORT_SYMBOL_GPL(mtk_dip_dev_core_init);

int mtk_dip_dev_core_init_ext(struct platform_device *pdev,
			      struct mtk_dip_dev *isp_dev,
	struct mtk_dip_ctx_desc *ctx_desc,
	struct media_device *media_dev,
	struct v4l2_device *v4l2_dev)
{
	int r;
	struct platform_device *smem_dev = NULL;

	smem_dev = mtk_dip_dev_of_find_smem_dev(pdev);

	if (!smem_dev)
		dev_err(&pdev->dev, "failed to find smem_dev\n");

	/* Device context must be initialized before device instance */
	r = mtk_dip_ctx_core_init(&isp_dev->ctx, pdev,
				  0, ctx_desc, pdev, smem_dev);

	dev_info(&pdev->dev, "init isp_dev: %llx\n",
		 (unsigned long long)isp_dev);
	/* init other device level members */
	mtk_dip_dev_init(isp_dev, pdev, media_dev, v4l2_dev);

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_dip_dev_core_init_ext);

int mtk_dip_dev_core_release(struct platform_device *pdev,
			     struct mtk_dip_dev *isp_dev)
{
	mtk_dip_dev_mem2mem2_exit(isp_dev);
	v4l2_ctrl_handler_free(&isp_dev->ctx.ctrl_handler);
	mtk_dip_ctx_core_exit(&isp_dev->ctx);
	mutex_destroy(&isp_dev->lock);
	return 0;
}
EXPORT_SYMBOL_GPL(mtk_dip_dev_core_release);

static struct platform_device *mtk_dip_dev_of_find_smem_dev
	(struct platform_device *pdev)
{
	struct device_node *smem_dev_node = NULL;

	if (!pdev) {
		pr_err("Find_smem_dev failed, pdev can't be NULL\n");
		return NULL;
	}

	smem_dev_node = of_parse_phandle(pdev->dev.of_node,
					 "smem_device", 0);

	if (!smem_dev_node) {
		dev_err(&pdev->dev,
			"failed to find isp smem device for (%s)\n",
			pdev->name);
		return NULL;
	}

	dev_dbg(&pdev->dev, "smem of node found, try to discovery device\n");
	return of_find_device_by_node(smem_dev_node);
}

