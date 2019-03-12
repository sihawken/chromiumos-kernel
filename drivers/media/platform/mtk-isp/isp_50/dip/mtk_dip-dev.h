/* SPDX-License-Identifier: GPL-2.0 */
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
 * MTK_DIP-dev is highly based on Intel IPU 3 chrome driver
 *
 */

#ifndef __MTK_DIP_DEV_H__
#define __MTK_DIP_DEV_H__

#include <linux/platform_device.h>
#include <linux/version.h>
#include <media/v4l2-device.h>
#include <media/videobuf2-v4l2.h>
#include "mtk_dip-ctx.h"

/* Added the macro for early stage verification */
/* based on kernel 4.4 environment. */
/* I will remove the version check after getting */
/* the devlopment platform based on 4.14 */
#define MTK_DIP_KERNEL_BASE_VERSION KERNEL_VERSION(4, 14, 0)

#define MTK_DIP_DEV_NODE_MAX			(MTK_DIP_CTX_QUEUES)

#define MTK_DIP_INPUT_MIN_WIDTH		0U
#define MTK_DIP_INPUT_MIN_HEIGHT	0U
#define MTK_DIP_INPUT_MAX_WIDTH		5120U
#define MTK_DIP_INPUT_MAX_HEIGHT	38404U
#define MTK_DIP_OUTPUT_MIN_WIDTH	2U
#define MTK_DIP_OUTPUT_MIN_HEIGHT	2U
#define MTK_DIP_OUTPUT_MAX_WIDTH	4480U
#define MTK_DIP_OUTPUT_MAX_HEIGHT	34004U


#define file_to_mtk_dip_node(__file) \
	container_of(video_devdata(__file),\
	struct mtk_dip_dev_video_device, vdev)

#define mtk_dip_ctx_to_dev(__ctx) \
	container_of(__ctx,\
	struct mtk_dip_dev, ctx)

#define mtk_dip_m2m_to_dev(__m2m) \
	container_of(__m2m,\
	struct mtk_dip_dev, mem2mem2)

#define mtk_dip_subdev_to_dev(__sd) \
	container_of(__sd, \
	struct mtk_dip_dev, mem2mem2.subdev)

#define mtk_dip_vbq_to_isp_node(__vq) \
	container_of(__vq, \
	struct mtk_dip_dev_video_device, vbq)

#define mtk_dip_ctx_buf_to_dev_buf(__ctx_buf) \
	container_of(__ctx_buf, \
	struct mtk_dip_dev_buffer, ctx_buf)

#define mtk_dip_vb2_buf_to_dev_buf(__vb) \
	container_of(vb, \
	struct mtk_dip_dev_buffer, \
	m2m2_buf.vbb.vb2_buf)

#define mtk_dip_vb2_buf_to_m2m_buf(__vb) \
	container_of(__vb, \
	struct mtk_dip_mem2mem2_buffer, \
	vbb.vb2_buf)

#define mtk_dip_subdev_to_m2m(__sd) \
	container_of(__sd, \
	struct mtk_dip_mem2mem2_device, subdev)

struct mtk_dip_mem2mem2_device;

struct mtk_dip_mem2mem2_buffer {
	struct vb2_v4l2_buffer vbb;
	struct list_head list;
};

struct mtk_dip_dev_buffer {
	struct mtk_dip_mem2mem2_buffer m2m2_buf;
	/* Intenal part */
	struct mtk_dip_ctx_buffer ctx_buf;
};

struct mtk_dip_dev_video_device {
	const char *name;
	int output;
	int immutable;
	int enabled;
	int dynamic;
	int queued;
	struct v4l2_format vdev_fmt;
	struct video_device vdev;
	struct media_pad vdev_pad;
	struct v4l2_mbus_framefmt pad_fmt;
	struct vb2_queue vbq;
	struct list_head buffers;
	struct mutex lock; /* Protect node data */
	atomic_t sequence;
	struct v4l2_rect crop;
	struct v4l2_rect compose;
};

struct mtk_dip_mem2mem2_device {
	const char *name;
	const char *model;
	struct device *dev;
	int num_nodes;
	struct mtk_dip_dev_video_device *nodes;
	const struct vb2_mem_ops *vb2_mem_ops;
	unsigned int buf_struct_size;
	int streaming;
	struct v4l2_ctrl_handler *ctrl_handler;
	struct v4l2_device *v4l2_dev;
	struct media_device *media_dev;
	struct media_pipeline pipeline;
	struct v4l2_subdev subdev;
	struct media_pad *subdev_pads;
	struct v4l2_file_operations v4l2_file_ops;
	const struct file_operations fops;
};

struct mtk_dip_dev {
	struct platform_device *pdev;
	struct mtk_dip_dev_video_device mem2mem2_nodes[MTK_DIP_DEV_NODE_MAX];
	int queue_enabled[MTK_DIP_DEV_NODE_MAX];
	struct mtk_dip_mem2mem2_device mem2mem2;
	struct v4l2_device v4l2_dev;
	struct media_device media_dev;
	struct mtk_dip_ctx ctx;
	struct mutex lock; /* queue protection */
	atomic_t qbuf_barrier;
	int suspend_in_stream;
	wait_queue_head_t buf_drain_wq;
};

int mtk_dip_media_register(struct device *dev,
			   struct media_device *media_dev,
			   const char *model);

int mtk_dip_v4l2_register(struct device *dev,
			  struct media_device *media_dev,
			  struct v4l2_device *v4l2_dev,
			  struct v4l2_ctrl_handler *ctrl_handler);

int mtk_dip_v4l2_unregister(struct mtk_dip_dev *dev);
int mtk_dip_mem2mem2_v4l2_register(struct mtk_dip_dev *dev,
				   struct media_device *media_dev,
	struct v4l2_device *v4l2_dev);

void mtk_dip_v4l2_buffer_done(struct vb2_buffer *vb,
			      enum vb2_buffer_state state);
extern int mtk_dip_dev_queue_buffers
	(struct mtk_dip_dev *dev, int initial);
extern int mtk_dip_dev_get_total_node
	(struct mtk_dip_dev *mtk_dip_dev);
extern char *mtk_dip_dev_get_node_name
	(struct mtk_dip_dev *mtk_dip_dev_obj, int node);
int mtk_dip_dev_init(struct mtk_dip_dev *isp_dev,
		     struct platform_device *pdev,
		     struct media_device *media_dev,
		     struct v4l2_device *v4l2_dev);
extern void mtk_dip_dev_mem2mem2_exit
	(struct mtk_dip_dev *mtk_dip_dev_obj);
int mtk_dip_dev_mem2mem2_init(struct mtk_dip_dev *isp_dev,
			      struct media_device *media_dev,
			      struct v4l2_device *v4l2_dev);
int mtk_dip_dev_get_queue_id_of_dev_node(struct mtk_dip_dev *isp_dev,
					 struct mtk_dip_dev_video_device
					 *node);
int mtk_dip_dev_core_init(struct platform_device *pdev,
			  struct mtk_dip_dev *isp_dev,
			  struct mtk_dip_ctx_desc *ctx_desc);
int mtk_dip_dev_core_init_ext(struct platform_device *pdev,
			      struct mtk_dip_dev *isp_dev,
			      struct mtk_dip_ctx_desc *ctx_desc,
			      struct media_device *media_dev,
			      struct v4l2_device *v4l2_dev);
extern int mtk_dip_dev_core_release
	(struct platform_device *pdev, struct mtk_dip_dev *isp_dev);

#endif /* __MTK_DIP_DEV_H__ */
