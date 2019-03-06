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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * MTK_CAM-dev is highly based on Intel IPU 3 chrome driver
 *
 */

#include <linux/module.h>
#include <linux/device.h>
#include <linux/pm_runtime.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <media/videobuf2-dma-contig.h>
#include "mtk_cam-dev.h"
#include "mtk_cam-ctrl.h"
#include "mtk_cam-v4l2.h"

static struct platform_device *mtk_cam_dev_of_find_smem_dev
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

static int mtk_cam_dev_io_init(struct mtk_cam_dev *isp_dev)
{
	struct mtk_cam_io_connection *cio = &isp_dev->cio;

	cio->pdev = isp_dev->pdev;
	dev_info(&cio->pdev->dev, "init cam-io\n");

	return 0;
}

/* Initliaze a mtk_cam_dev representing a completed HW ISP device. */
int mtk_cam_dev_init(struct mtk_cam_dev *isp_dev,
		     struct platform_device *pdev,
		     struct media_device *media_dev,
		     struct v4l2_device *v4l2_dev)
{
	int ret;

	isp_dev->pdev = pdev;
	mutex_init(&isp_dev->lock);
	ret = mtk_cam_dev_io_init(isp_dev);

	if (ret) {
		dev_err(&isp_dev->pdev->dev,
			"failed to init cam-io: (%d)\n", ret);
		goto failed_camio;
	}

	ret = mtk_cam_ctrl_init(&isp_dev->ctx);

	if (ret) {
		dev_err(&isp_dev->pdev->dev,
			"failed to initialize ctrls (%d)\n", ret);
		goto failed_ctrl;
	}

	/* v4l2 sub-device registration */
	ret = mtk_cam_dev_mem2mem2_init(isp_dev, media_dev, v4l2_dev);

	if (ret) {
		dev_err(&isp_dev->pdev->dev,
			"failed to create V4L2 devices (%d)\n", ret);
		goto failed_mem2mem2;
	}

	return 0;

failed_camio:
failed_ctrl:
failed_mem2mem2:
	mutex_destroy(&isp_dev->lock);
	return ret;
}

int mtk_cam_dev_mem2mem2_init(struct mtk_cam_dev *isp_dev,
			      struct media_device *media_dev,
			      struct v4l2_device *v4l2_dev)
{
	int ret, i;
	struct device *dev = &isp_dev->pdev->dev;
	const int queue_master = isp_dev->ctx.master;

	dev_info(dev, "mem2mem2.name: %s\n", isp_dev->ctx.device_name);

	isp_dev->mem2mem2.name = isp_dev->ctx.device_name;
	isp_dev->mem2mem2.model = isp_dev->ctx.device_name;
	isp_dev->mem2mem2.num_nodes = isp_dev->ctx.dev_node_num;
	isp_dev->mem2mem2.vb2_mem_ops = &vb2_dma_contig_memops;
	isp_dev->mem2mem2.buf_struct_size =
		sizeof(struct mtk_cam_dev_buffer);

	isp_dev->mem2mem2.nodes = isp_dev->mem2mem2_nodes;
	isp_dev->mem2mem2.dev = &isp_dev->pdev->dev;

	for (i = 0; i < isp_dev->ctx.dev_node_num; i++) {
		isp_dev->mem2mem2.nodes[i].name =
			mtk_cam_dev_get_node_name(isp_dev, i);
		isp_dev->mem2mem2.nodes[i].output =
			!isp_dev->ctx.queue[i].desc.capture;
		isp_dev->mem2mem2.nodes[i].immutable = false;
		isp_dev->mem2mem2.nodes[i].enabled = false;
		atomic_set(&isp_dev->mem2mem2.nodes[i].sequence, 0);
	}

	/* Master queue is always enabled */
	isp_dev->mem2mem2.nodes[queue_master].immutable = true;
	isp_dev->mem2mem2.nodes[queue_master].enabled = true;

	dev_info(dev, "register v4l2 for %llx\n", (unsigned long long)isp_dev);
	ret = mtk_cam_mem2mem2_v4l2_register(isp_dev, media_dev, v4l2_dev);
	if (ret) {
		dev_err(dev, "v4l2 init failed\n");
		return ret;
	}

	ret = mtk_cam_v4l2_async_register(isp_dev);
	if (ret) {
		dev_err(dev, "v4l2 async init failed\n");
		return ret;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_cam_dev_mem2mem2_init);

void mtk_cam_dev_mem2mem2_exit(struct mtk_cam_dev *isp_dev)
{
	mtk_cam_v4l2_unregister(isp_dev);
}
EXPORT_SYMBOL_GPL(mtk_cam_dev_mem2mem2_exit);

char *mtk_cam_dev_get_node_name
	(struct mtk_cam_dev *isp_dev, int node)
{
	struct mtk_cam_ctx_queue_desc *mapped_queue_desc =
		&isp_dev->ctx.queue[node].desc;

	return mapped_queue_desc->name;
}

/* Get a free buffer from a video node */
static struct mtk_cam_ctx_buffer __maybe_unused *mtk_cam_dev_queue_getbuf
	(struct mtk_cam_dev *isp_dev, int node)
{
	struct mtk_cam_dev_buffer *buf;
	int queue = -1;

	if (node > isp_dev->ctx.dev_node_num || node < 0) {
		dev_err(&isp_dev->pdev->dev, "Invalid mtk_cam_dev node.\n");
		return NULL;
	}

	/*
	 * Get the corrosponding queue id of the video node.
	 * Currently the queue id is the same as the node number.
	 */
	queue = node;

	if (queue < 0) {
		dev_err(&isp_dev->pdev->dev, "Invalid mtk_cam_dev node.\n");
		return NULL;
	}

	/* Find first free buffer from the node */
	list_for_each_entry(buf, &isp_dev->mem2mem2.nodes[node].buffers,
			    m2m2_buf.list) {
		if (buf->ctx_buf.state == VB2_BUF_STATE_DEQUEUED)
			return &buf->ctx_buf;
	}

	/* There were no free buffers */
	return NULL;
}

int mtk_cam_dev_get_queue_id_of_dev_node(struct mtk_cam_dev *isp_dev,
					 struct mtk_cam_dev_video_device *node
)
{
	return (node - isp_dev->mem2mem2.nodes);
}
EXPORT_SYMBOL_GPL(mtk_cam_dev_get_queue_id_of_dev_node);

int mtk_cam_dev_queue_buffers(struct mtk_cam_dev *isp_dev,
			      int initial)
{
	unsigned int node;
	struct mtk_cam_dev_buffer *ibuf;
	struct mtk_cam_ctx_frame_bundle bundle;
	const int mtk_cam_dev_node_num = isp_dev->ctx.dev_node_num;
	const int queue_master = isp_dev->ctx.master;
	struct device *dev = &isp_dev->pdev->dev;

	memset(&bundle, 0, sizeof(struct mtk_cam_ctx_frame_bundle));

	dev_dbg(dev, "%s, init(%d)\n", __func__, initial);

	if (!isp_dev->ctx.streaming) {
		dev_warn(dev, "%s: stream is off, no hw enqueue triggered\n",
			 __func__);
		return 0;
	}

	mutex_lock(&isp_dev->lock);
	/*
	 * Buffer set is queued to background driver
	 * only when master input buffer is ready.
	 */
	if (!mtk_cam_dev_queue_getbuf(isp_dev, queue_master)) {
		mutex_unlock(&isp_dev->lock);
		return 0;
	}

	/* Check all node from the node after the master node */
	for (node = (queue_master + 1) % mtk_cam_dev_node_num;
		1; node = (node + 1) % mtk_cam_dev_node_num) {
		dev_dbg(dev, "Check node(%d), queue enabled(%d), node enabled(%d)\n",
			node, isp_dev->queue_enabled[node],
			isp_dev->mem2mem2.nodes[node].enabled);

		/* May skip some node according the scenario in the future */
		if (isp_dev->queue_enabled[node] ||
		    isp_dev->mem2mem2.nodes[node].enabled) {
			struct mtk_cam_ctx_buffer *buf =
				mtk_cam_dev_queue_getbuf(isp_dev, node);
			char *node_name =
				mtk_cam_dev_get_node_name(isp_dev, node);

			if (!buf) {
				dev_dbg(dev, "No available buffer of enabled node %s\n",
					node_name);
				break;
			}

			/* To show the debug message */
			ibuf = container_of(buf,
					    struct mtk_cam_dev_buffer, ctx_buf);
			dev_dbg(dev, "may queue user %s buffer idx(%d) to ctx\n",
				node_name,
				ibuf->m2m2_buf.vbb.vb2_buf.index);
			mtk_cam_ctx_frame_bundle_add(&isp_dev->ctx,
						     &bundle, buf);
		}

		/* Stop if there is no free buffer in master input node. */
		if (node == queue_master) {
			if (mtk_cam_dev_queue_getbuf(isp_dev, queue_master)) {
				/* Has collected all buffer required. */
				mtk_cam_ctx_trigger_job(&isp_dev->ctx, &bundle);
			} else {
				dev_dbg(dev, "no new buffer found in master node, not trigger job\n");
				break;
			}
		}
	}
	mutex_unlock(&isp_dev->lock);

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_cam_dev_queue_buffers);

int mtk_cam_dev_core_init(struct platform_device *pdev,
			  struct mtk_cam_dev *isp_dev)
{
	int ret;
	struct platform_device *smem_dev = NULL;

	smem_dev = mtk_cam_dev_of_find_smem_dev(pdev);

	if (!smem_dev)
		dev_err(&pdev->dev, "failed to find smem_dev\n");

	/* Device context must be initialized before device instance */
	isp_dev->ctx.smem_vb2_alloc_ctx = &smem_dev->dev;
	isp_dev->ctx.default_vb2_alloc_ctx = &pdev->dev;
	isp_dev->ctx.pdev = pdev;
	/* keep th smem pdev to use related iommu functions */
	isp_dev->ctx.smem_pdev = smem_dev;

	/* initialized the global frame index of the device context */
	atomic_set(&isp_dev->ctx.frame_param_sequence, 0);
	spin_lock_init(&isp_dev->ctx.qlock);

	/* setup the core operation of the device context */
	ret = mtk_cam_ctx_p1_init(&isp_dev->ctx);

	dev_dbg(&pdev->dev, "init isp_dev: %llx\n",
		(unsigned long long)isp_dev);

	/* init other device level members */
	mtk_cam_dev_init(isp_dev, pdev, NULL, NULL);

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_cam_dev_core_init);

int mtk_cam_dev_core_release(struct platform_device *pdev,
			     struct mtk_cam_dev *isp_dev)
{
	mtk_cam_v4l2_async_unregister(isp_dev);
	mtk_cam_dev_mem2mem2_exit(isp_dev);
	v4l2_ctrl_handler_free(&isp_dev->ctx.ctrl_handler);
	mutex_destroy(&isp_dev->lock);
	return 0;
}
EXPORT_SYMBOL_GPL(mtk_cam_dev_core_release);
