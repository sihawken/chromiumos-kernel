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
 * MTK_FD-dev is highly based on Intel IPU 3 chrome driver
 *
 */

#include <linux/module.h>
#include <linux/device.h>
#include <linux/pm_runtime.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <media/videobuf2-dma-contig.h>
#include "mtk_fd-dev.h"

static struct platform_device *mtk_fd_dev_of_find_smem_dev
	(struct platform_device *pdev);

/* Initliaze a mtk_fd_dev representing a completed HW FD */
/* device */
int mtk_fd_dev_init(struct mtk_fd_dev *fd_dev,
		    struct platform_device *pdev,
		    struct media_device *media_dev,
		    struct v4l2_device *v4l2_dev)
{
	int r = 0;

	fd_dev->pdev = pdev;

	mutex_init(&fd_dev->lock);
	atomic_set(&fd_dev->qbuf_barrier, 0);
	init_waitqueue_head(&fd_dev->buf_drain_wq);

	/* v4l2 sub-device registration */
	r = mtk_fd_dev_mem2mem2_init(fd_dev, media_dev, v4l2_dev);

	if (r) {
		dev_err(&fd_dev->pdev->dev,
			"failed to create V4L2 devices (%d)\n", r);
		goto failed_mem2mem2;
	}

	return 0;

failed_mem2mem2:
	mutex_destroy(&fd_dev->lock);
	return r;
}

int mtk_fd_dev_get_total_node(struct mtk_fd_dev *mtk_fd_dev)
{
	return mtk_fd_dev->ctx.queues_attr.total_num;
}

int mtk_fd_dev_mem2mem2_init(struct mtk_fd_dev *fd_dev,
			     struct media_device *media_dev,
			     struct v4l2_device *v4l2_dev)
{
	int r, i;
	const int queue_master = fd_dev->ctx.queues_attr.master;

	pr_info("mem2mem2.name: %s\n", fd_dev->ctx.device_name);
	fd_dev->mem2mem2.name = fd_dev->ctx.device_name;
	fd_dev->mem2mem2.model = fd_dev->ctx.device_name;
	fd_dev->mem2mem2.num_nodes =
		mtk_fd_dev_get_total_node(fd_dev);
	fd_dev->mem2mem2.vb2_mem_ops = &vb2_dma_contig_memops;
	fd_dev->mem2mem2.buf_struct_size =
		sizeof(struct mtk_fd_dev_buffer);

	/* support UT only currently */
	fd_dev->mem2mem2.ctrl_handler =
		&fd_dev->ctx.ctrl_handler;

	fd_dev->mem2mem2.nodes = fd_dev->mem2mem2_nodes;
	fd_dev->mem2mem2.dev = &fd_dev->pdev->dev;

	for (i = 0; i < fd_dev->ctx.dev_node_num; i++) {
		fd_dev->mem2mem2.nodes[i].name =
			mtk_fd_dev_get_node_name(fd_dev, i);
		fd_dev->mem2mem2.nodes[i].output =
				i < fd_dev->ctx.queues_attr.input_offset;
		fd_dev->mem2mem2.nodes[i].immutable = false;
		fd_dev->mem2mem2.nodes[i].enabled = false;
		atomic_set(&fd_dev->mem2mem2.nodes[i].sequence, 0);
	}

	/* Master queue is always enabled */
	fd_dev->mem2mem2.nodes[queue_master].immutable = true;
	fd_dev->mem2mem2.nodes[queue_master].enabled = true;

	pr_info("register v4l2 for %llx\n",
		(unsigned long long)fd_dev);
	r = mtk_fd_mem2mem2_v4l2_register(fd_dev, media_dev, v4l2_dev);

	if (r) {
		pr_err("v4l2 init failed, dev(ctx:%d)\n", fd_dev->ctx.ctx_id);
		return r;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_fd_dev_mem2mem2_init);

void mtk_fd_dev_mem2mem2_exit(struct mtk_fd_dev *fd_dev)
{
	mtk_fd_v4l2_unregister(fd_dev);
}
EXPORT_SYMBOL_GPL(mtk_fd_dev_mem2mem2_exit);

char *mtk_fd_dev_get_node_name
	(struct mtk_fd_dev *fd_dev, int node)
{
	struct mtk_fd_ctx_queue_desc *mapped_queue_desc =
		&fd_dev->ctx.queue[node].desc;

	return mapped_queue_desc->name;
}

/* Get a free buffer from a video node */
static struct mtk_fd_ctx_buffer __maybe_unused *mtk_fd_dev_queue_getbuf
	(struct mtk_fd_dev *fd_dev, int node)
{
	struct mtk_fd_dev_buffer *buf;
	int queue = -1;

	if (node > fd_dev->ctx.dev_node_num || node < 0) {
		dev_err(&fd_dev->pdev->dev, "Invalid mtk_fd_dev node.\n");
		return NULL;
	}

	/* Get the corrosponding queue id of the video node */
	/* Currently the queue id is the same as the node number */
	queue = node;

	if (queue < 0) {
		dev_err(&fd_dev->pdev->dev, "Invalid mtk_fd_dev node.\n");
		return NULL;
	}

	/* Find first free buffer from the node */
	list_for_each_entry(buf, &fd_dev->mem2mem2.nodes[node].buffers,
			    m2m2_buf.list) {
		if (mtk_fd_ctx_get_buffer_state(&buf->ctx_buf)
			== MTK_FD_CTX_BUFFER_NEW)
			return &buf->ctx_buf;
	}

	/* There were no free buffers*/
	return NULL;
}

int mtk_fd_dev_get_queue_id_of_dev_node(struct mtk_fd_dev *fd_dev,
					struct mtk_fd_dev_video_device *node)
{
	return (node - fd_dev->mem2mem2.nodes);
}
EXPORT_SYMBOL_GPL(mtk_fd_dev_get_queue_id_of_dev_node);

int mtk_fd_dev_queue_buffers(struct mtk_fd_dev *fd_dev,
			     bool initial)
{
	unsigned int node;
	int r = 0;
	struct mtk_fd_dev_buffer *ibuf;
	struct mtk_fd_ctx_frame_bundle bundle;
	const int mtk_fd_dev_node_num = mtk_fd_dev_get_total_node(fd_dev);
	const int queue_master = fd_dev->ctx.queues_attr.master;

	memset(&bundle, 0, sizeof(struct mtk_fd_ctx_frame_bundle));

	pr_info("%s, init(%d)\n", __func__, initial);

	if (!mtk_fd_ctx_is_streaming(&fd_dev->ctx)) {
		pr_info("%s: stream off, no hw enqueue triggered\n", __func__);
		return 0;
	}

	mutex_lock(&fd_dev->lock);

	/* Buffer set is queued to background driver (e.g. DIP, FD, and P1) */
	/* only when master input buffer is ready */
	if (!mtk_fd_dev_queue_getbuf(fd_dev, queue_master)) {
		mutex_unlock(&fd_dev->lock);
		return 0;
	}

	/* Check all node from the node after the master node */
	for (node = (queue_master + 1) % mtk_fd_dev_node_num;
		1; node = (node + 1) % mtk_fd_dev_node_num) {
		pr_info("Check node(%d), queue enabled(%d), node enabled(%d)\n",
			node, fd_dev->queue_enabled[node],
			fd_dev->mem2mem2.nodes[node].enabled);

		/* May skip some node according the scenario in the future */
		if (fd_dev->queue_enabled[node] ||
		    fd_dev->mem2mem2.nodes[node].enabled) {
			struct mtk_fd_ctx_buffer *buf =
				mtk_fd_dev_queue_getbuf(fd_dev, node);
			char *node_name =
				mtk_fd_dev_get_node_name(fd_dev, node);

			if (!buf) {
				dev_dbg(&fd_dev->pdev->dev,
					"No free buffer of enabled node %s\n",
					node_name);
				break;
			}

			/* To show the debug message */
			ibuf = container_of(buf,
					    struct mtk_fd_dev_buffer, ctx_buf);
			dev_dbg(&fd_dev->pdev->dev,
				"may queue user %s buffer idx(%d) to ctx\n",
				node_name,
				ibuf->m2m2_buf.vbb.vb2_buf.index);
			mtk_fd_ctx_frame_bundle_add(&fd_dev->ctx,
						    &bundle, buf);
		}

		/* Stop if there is no free buffer in master input node */
		if (node == queue_master) {
			if (mtk_fd_dev_queue_getbuf(fd_dev, queue_master)) {
				/* Has collected all buffer required */
				mtk_fd_ctx_trigger_job(&fd_dev->ctx, &bundle);
			} else {
				pr_debug("no new buffer found in master node, not trigger job\n");
				break;
			}
		}
	}
	mutex_unlock(&fd_dev->lock);

	if (r && r != -EBUSY)
		goto failed;

	return 0;

failed:
	/*
	 * On error, mark all buffers as failed which are not
	 * yet queued to CSS
	 */
	dev_err(&fd_dev->pdev->dev,
		"failed to queue buffer to ctx on queue %i (%d)\n",
		node, r);

	if (initial)
		/* If we were called from streamon(), no need to finish bufs */
		return r;

	for (node = 0; node < mtk_fd_dev_node_num; node++) {
		struct mtk_fd_dev_buffer *buf, *buf0;

		if (!fd_dev->queue_enabled[node])
			continue;	/* Skip disabled queues */

		mutex_lock(&fd_dev->lock);
		list_for_each_entry_safe
			(buf, buf0,
			 &fd_dev->mem2mem2.nodes[node].buffers,
			 m2m2_buf.list) {
			if (mtk_fd_ctx_get_buffer_state(&buf->ctx_buf) ==
				MTK_FD_CTX_BUFFER_PROCESSING)
				continue;	/* Was already queued, skip */

			mtk_fd_v4l2_buffer_done(&buf->m2m2_buf.vbb.vb2_buf,
						VB2_BUF_STATE_ERROR);
		}
		mutex_unlock(&fd_dev->lock);
	}

	return r;
}
EXPORT_SYMBOL_GPL(mtk_fd_dev_queue_buffers);

int mtk_fd_dev_core_init(struct platform_device *pdev,
			 struct mtk_fd_dev *fd_dev,
			 struct mtk_fd_ctx_desc *ctx_desc)
{
	return mtk_fd_dev_core_init_ext(pdev,
		fd_dev, ctx_desc, NULL, NULL);
}
EXPORT_SYMBOL_GPL(mtk_fd_dev_core_init);

int mtk_fd_dev_core_init_ext(struct platform_device *pdev,
			     struct mtk_fd_dev *fd_dev,
			     struct mtk_fd_ctx_desc *ctx_desc,
			     struct media_device *media_dev,
			     struct v4l2_device *v4l2_dev)
{
	int r;
	struct platform_device *smem_dev = NULL;

	smem_dev = mtk_fd_dev_of_find_smem_dev(pdev);

	if (!smem_dev)
		dev_err(&pdev->dev, "failed to find smem_dev\n");

	/* Device context must be initialized before device instance */
	r = mtk_fd_ctx_core_init(&fd_dev->ctx, pdev,
				 0, ctx_desc, pdev, smem_dev);

	dev_info(&pdev->dev, "init fd_dev: %llx\n",
		 (unsigned long long)fd_dev);
	/* init other device level members */
	mtk_fd_dev_init(fd_dev, pdev, media_dev, v4l2_dev);

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_fd_dev_core_init_ext);

int mtk_fd_dev_core_release(struct platform_device *pdev,
			    struct mtk_fd_dev *fd_dev)
{
	mtk_fd_dev_mem2mem2_exit(fd_dev);
	v4l2_ctrl_handler_free(&fd_dev->ctx.ctrl_handler);
	mtk_fd_ctx_core_exit(&fd_dev->ctx);
	mutex_destroy(&fd_dev->lock);
	return 0;
}
EXPORT_SYMBOL_GPL(mtk_fd_dev_core_release);

static struct platform_device *mtk_fd_dev_of_find_smem_dev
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

