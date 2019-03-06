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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * MTK_CAM-dev is highly based on Intel IPU 3 chrome driver
 *
 */

#ifndef __MTK_CAM_DEV_H__
#define __MTK_CAM_DEV_H__

#include <linux/platform_device.h>
#include <linux/version.h>
#include <media/v4l2-device.h>
#include <media/videobuf2-v4l2.h>

#include "mtk_cam-ctx.h"

#define MTK_CAM_DEV_NODE_MAX			MTK_CAM_CTX_QUEUES

#define MTK_CAM_INPUT_MIN_WIDTH			0U
#define MTK_CAM_INPUT_MIN_HEIGHT		0U
#define MTK_CAM_INPUT_MAX_WIDTH			480U
#define MTK_CAM_INPUT_MAX_HEIGHT		640U
#define MTK_CAM_OUTPUT_MIN_WIDTH		2U
#define MTK_CAM_OUTPUT_MIN_HEIGHT		2U
#define MTK_CAM_OUTPUT_MAX_WIDTH		480U
#define MTK_CAM_OUTPUT_MAX_HEIGHT		640U

struct mtk_cam_mem2mem2_device;

struct mtk_cam_mem2mem2_buffer {
	struct vb2_v4l2_buffer vbb;
	struct list_head list;
};

struct mtk_cam_dev_buffer {
	struct mtk_cam_mem2mem2_buffer m2m2_buf;
	/* Intenal part */
	struct mtk_cam_ctx_buffer ctx_buf;
};

#define MTK_CAM_IO_CON_PADS 1

/*
 * mtk_cam_io_connection --> sensor IF --> sensor 1
 *                                     --> sensor 2
 * TBD: describe the definiton of this structure.
 */
struct mtk_cam_io_connection {
	const char *name;
	struct platform_device *pdev;
	struct v4l2_subdev subdev;
	int enable;
	struct v4l2_subdev *sensor;
	struct v4l2_subdev *sensor_if;
	struct media_pad subdev_pads[MTK_CAM_IO_CON_PADS];
	struct v4l2_mbus_framefmt subdev_fmt;
};

struct mtk_cam_dev_video_device {
	const char *name;
	int output;
	int immutable;
	int enabled;
	int queued;
	struct v4l2_format vdev_fmt;
	struct video_device vdev;
	struct media_pad vdev_pad;
	struct v4l2_mbus_framefmt pad_fmt;
	struct vb2_queue vbq;
	struct list_head buffers;
	struct mutex lock; /* vb2 queue and video device data protection */
	atomic_t sequence;
};

struct mtk_cam_mem2mem2_device {
	const char *name;
	const char *model;
	struct device *dev;
	int num_nodes;
	struct mtk_cam_dev_video_device *nodes;
	const struct vb2_mem_ops *vb2_mem_ops;
	unsigned int buf_struct_size;
	int streaming;
	struct v4l2_device *v4l2_dev;
	struct media_device *media_dev;
	struct media_pipeline pipeline;
	struct v4l2_subdev subdev;
	struct media_pad *subdev_pads;
	struct v4l2_file_operations v4l2_file_ops;
	const struct file_operations fops;
};

struct mtk_cam_dev {
	struct platform_device *pdev;
	struct mtk_cam_dev_video_device mem2mem2_nodes[MTK_CAM_DEV_NODE_MAX];
	int queue_enabled[MTK_CAM_DEV_NODE_MAX];
	struct mtk_cam_mem2mem2_device mem2mem2;
	struct mtk_cam_io_connection cio;
	struct v4l2_device v4l2_dev;
	struct media_device media_dev;
	struct mtk_cam_ctx ctx;
	struct v4l2_async_notifier notifier;
	struct mutex lock; /* device level data protection */
};

int mtk_cam_dev_core_init(struct platform_device *pdev,
			  struct mtk_cam_dev *isp_dev);
int mtk_cam_dev_init(struct mtk_cam_dev *isp_dev,
		     struct platform_device *pdev,
		     struct media_device *media_dev,
		     struct v4l2_device *v4l2_dev);
int mtk_cam_media_register(struct device *dev,
			   struct media_device *media_dev,
	const char *model);
int mtk_cam_v4l2_register(struct device *dev,
			  struct media_device *media_dev,
	struct v4l2_device *v4l2_dev,
	struct v4l2_ctrl_handler *ctrl_handler);
int mtk_cam_v4l2_unregister(struct mtk_cam_dev *isp_dev);
int mtk_cam_mem2mem2_v4l2_register(struct mtk_cam_dev *isp_dev,
				   struct media_device *media_dev,
	struct v4l2_device *v4l2_dev);
int mtk_cam_dev_mem2mem2_init(struct mtk_cam_dev *isp_dev,
			      struct media_device *media_dev,
	struct v4l2_device *v4l2_dev);
int mtk_cam_dev_get_queue_id_of_dev_node
	(struct mtk_cam_dev *mtk_cam_dev_obj,
	 struct mtk_cam_dev_video_device *node);
int mtk_cam_v4l2_async_register(struct mtk_cam_dev *isp_dev);
void mtk_cam_v4l2_async_unregister(struct mtk_cam_dev *isp_dev);
int mtk_cam_v4l2_discover_sensor(struct mtk_cam_dev *isp_dev);
void mtk_cam_v4l2_buffer_done(struct vb2_buffer *vb,
			      enum vb2_buffer_state state);

extern int mtk_cam_dev_queue_buffers
	(struct mtk_cam_dev *dev, int initial);
extern char *mtk_cam_dev_get_node_name
	(struct mtk_cam_dev *mtk_cam_dev_obj, int node);
extern void mtk_cam_dev_mem2mem2_exit
	(struct mtk_cam_dev *mtk_cam_dev_obj);
extern int mtk_cam_dev_core_release
(struct platform_device *pdev, struct mtk_cam_dev *isp_dev);

static inline
struct mtk_cam_dev_video_device *file_to_mtk_cam_node(struct file *__file)
{
	return container_of(video_devdata(__file),
		struct mtk_cam_dev_video_device, vdev);
}

static inline
struct mtk_cam_dev *mtk_cam_ctx_to_dev(struct mtk_cam_ctx *dev_ctx)
{
	return container_of(dev_ctx,
		struct mtk_cam_dev, ctx);
}

static inline
struct mtk_cam_dev *mtk_cam_m2m_to_dev(struct mtk_cam_mem2mem2_device *__m2m)
{
	return container_of(__m2m,
		struct mtk_cam_dev, mem2mem2);
}

static inline
struct mtk_cam_dev *mtk_cam_subdev_to_dev(struct v4l2_subdev *__sd)
{
	return container_of(__sd,
		struct mtk_cam_dev, mem2mem2.subdev);
}

static inline struct mtk_cam_dev_video_device
*mtk_cam_vbq_to_isp_node(struct vb2_queue *__vq)
{
	return container_of(__vq,
		struct mtk_cam_dev_video_device, vbq);
}

static inline struct mtk_cam_dev_buffer
*mtk_cam_ctx_buf_to_dev_buf(struct mtk_cam_ctx_buffer *__ctx_buf)
{
	return container_of(__ctx_buf,
		struct mtk_cam_dev_buffer, ctx_buf);
}

static inline
struct mtk_cam_dev_buffer *mtk_cam_vb2_buf_to_dev_buf(struct vb2_buffer *__vb)
{
	return container_of(__vb,
		struct mtk_cam_dev_buffer, m2m2_buf.vbb.vb2_buf);
}

static inline struct mtk_cam_mem2mem2_buffer
*mtk_cam_vb2_buf_to_m2m_buf(struct vb2_buffer *__vb)
{
	return container_of(__vb,
		struct mtk_cam_mem2mem2_buffer, vbb.vb2_buf);
}

#endif /* __MTK_CAM_DEV_H__ */
