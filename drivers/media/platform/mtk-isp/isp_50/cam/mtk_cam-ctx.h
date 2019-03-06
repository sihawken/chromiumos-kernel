/* SPDX-License-Identifier: GPL-2.0 */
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

#ifndef __MTK_CAM_CTX_H__
#define __MTK_CAM_CTX_H__

#include <linux/types.h>
#include <linux/videodev2.h>
#include <media/v4l2-ctrls.h>
#include <media/videobuf2-core.h>
#include <media/v4l2-subdev.h>
#include "mtk_cam-v4l2-util.h"

#define MTK_CAM_CTX_QUEUES			16
#define MTK_CAM_CTX_FRAME_BUNDLE_BUFFER_MAX	MTK_CAM_CTX_QUEUES
#define MTK_CAM_CTX_DESC_MAX			MTK_CAM_CTX_QUEUES
#define MTK_CAM_CTX_META_BUF_DEFAULT_SIZE	0x200000

struct mtk_cam_ctx;
struct mtk_cam_ctx_open_param;
struct mtk_cam_ctx_start_param;
struct mtk_cam_ctx_finish_param;

/*
 * struct mtk_cam_ctx_queue_desc - queue attributes
 *				setup by device context owner
 * @id:		id of the context queue
 * @name:		media entity name
 * @capture:	true for capture queue (device to user)
 *				false for output queue (from user to device)
 * @image:		Using the cam_smem_drv as alloc ctx or not
 * @smem_alloc:	true for image, false for meta data
 * @dma_port:	the dma port associated to the buffer
 * @mtk_cam_ctx_format:	supported format
 * @num_fmts:	the number of supported formats
 * @default_fmt_idx: default format of this queue
 */
struct mtk_cam_ctx_queue_desc {
	int id;
	char *name;
	int capture;
	int image;
	int smem_alloc;
	unsigned int dma_port;
	struct mtk_cam_ctx_format *fmts;
	int num_fmts;
	int default_fmt_idx;
};

/*
 * Supported format and the information used for
 * size calculation.
 *
 */
struct mtk_cam_ctx_img_format {
	u32	pixelformat;
	u8	depth[VIDEO_MAX_PLANES];
	u8	row_depth[VIDEO_MAX_PLANES];
	u8	num_planes;
	u32	flags;
};

struct mtk_cam_ctx_format {
	union {
		struct v4l2_meta_format meta;
		struct mtk_cam_ctx_img_format img;
	} fmt;
};

union mtk_v4l2_fmt {
	struct v4l2_pix_format_mplane pix_mp;
	struct v4l2_meta_format	meta;
};

/* Attributes setup by device context owner */
struct mtk_cam_ctx_queues_setting {
	int master;
	struct mtk_cam_ctx_queue_desc *output_queue_descs;
	int total_output_queues;
	struct mtk_cam_ctx_queue_desc *capture_queue_descs;
	int total_capture_queues;
};

/*
 * Video node context. Since we use
 * mtk_cam_ctx_frame_bundle to manage enqueued
 * buffers by frame now, we don't use bufs field of
 * mtk_cam_ctx_queue now
 */
struct mtk_cam_ctx_queue {
	union mtk_v4l2_fmt fmt;
	struct mtk_cam_ctx_format *ctx_fmt;
	struct mtk_cam_ctx_queue_desc desc;
	struct v4l2_ctrl_handler ctrl_handler;
	struct list_head bufs;
};

enum mtk_cam_ctx_frame_data_state {
	MTK_CAM_CTX_FRAME_DATA_EMPTY = 0,
	MTK_CAM_CTX_FRAME_DATA_DONE = 3,
	MTK_CAM_CTX_FRAME_DATA_STREAMOFF_DONE = 4,
	MTK_CAM_CTX_FRAME_DATA_ERROR = 5,
};

struct mtk_cam_ctx_frame_bundle {
	struct mtk_cam_ctx_buffer*
		buffers[MTK_CAM_CTX_FRAME_BUNDLE_BUFFER_MAX];
	int id;
	int num_img_capture_bufs;
	int num_img_output_bufs;
	int num_meta_capture_bufs;
	int num_meta_output_bufs;
	int last_index;
	int state;
	struct list_head list;
};

struct mtk_cam_ctx_frame_bundle_list {
	struct list_head list;
};

struct mtk_cam_ctx {
	struct platform_device *pdev;
	struct platform_device *smem_pdev;
	char *device_name;
	unsigned int dev_node_num;
	unsigned int master;
	struct mtk_cam_ctx_queue queue[MTK_CAM_CTX_QUEUES];
	struct v4l2_ctrl_handler ctrl_handler;
	atomic_t frame_param_sequence;
	int streaming;
	void *default_vb2_alloc_ctx;
	void *smem_vb2_alloc_ctx;
	struct v4l2_subdev_fh *fh;
	struct mtk_cam_ctx_frame_bundle frame_bundles[VB2_MAX_FRAME];
	struct mtk_cam_ctx_frame_bundle_list processing_frames;
	struct mtk_cam_ctx_frame_bundle_list free_frames;
	int enabled_dma_ports;
	int num_frame_bundle;
	spinlock_t qlock; /* frame queues protection */
};

struct mtk_cam_ctx_buffer {
	union mtk_v4l2_fmt fmt;
	struct mtk_cam_ctx_format *ctx_fmt;
	int capture;
	int image;
	int frame_id;
	dma_addr_t daddr;
	phys_addr_t paddr;
	unsigned int queue;
	enum vb2_buffer_state state;
	struct list_head list;
};

struct mtk_cam_ctx_open_param {
	unsigned int enabled_dma_ports;
};

struct mtk_cam_ctx_start_param {
	struct mtk_cam_ctx_frame_bundle *frame_bundle;
};

struct mtk_cam_ctx_finish_param {
	unsigned int frame_id;
	u64 timestamp;
	unsigned int state;
	unsigned int sequence;
};

int mtk_cam_ctx_core_job_finish(struct mtk_cam_ctx *ctx,
				struct mtk_cam_ctx_finish_param *param);
void mtk_cam_ctx_buf_init(struct mtk_cam_ctx_buffer *b,
			  unsigned int queue, dma_addr_t daddr);
int mtk_cam_ctx_next_global_frame_sequence
	(struct mtk_cam_ctx *ctx);
int mtk_cam_ctx_core_queue_setup
	(struct mtk_cam_ctx *ctx,
	 struct mtk_cam_ctx_queues_setting *queues_setting);
int mtk_cam_ctx_queue_event_dev_state
	(struct mtk_cam_ctx *dev_ctx,
	 struct mtk_cam_dev_stat_event_data *stat);
void mtk_cam_ctx_frame_bundle_add(struct mtk_cam_ctx *ctx,
				  struct mtk_cam_ctx_frame_bundle *bundle,
	struct mtk_cam_ctx_buffer *ctx_buf);
int mtk_cam_ctx_trigger_job
	(struct mtk_cam_ctx *dev_ctx,
	struct mtk_cam_ctx_frame_bundle *bundle_data);
int mtk_cam_ctx_fmt_set_img
	(struct mtk_cam_ctx *dev_ctx, int queue_id,
	 struct v4l2_pix_format_mplane *user_fmt,
	 struct v4l2_pix_format_mplane *node_fmt);
int mtk_cam_ctx_fmt_set_meta
	(struct mtk_cam_ctx *dev_ctx, int queue_id,
	 struct v4l2_meta_format *user_fmt,
	 struct v4l2_meta_format *node_fmt);
int mtk_cam_ctx_format_load_default_fmt
	(struct mtk_cam_ctx_queue *queue,
	 struct v4l2_format *fmt_to_fill);
int mtk_cam_ctx_streamon(struct mtk_cam_ctx *dev_ctx);
int mtk_cam_ctx_streamoff(struct mtk_cam_ctx *dev_ctx);
int mtk_cam_ctx_release(struct mtk_cam_ctx *dev_ctx);
int mtk_cam_ctx_open(struct mtk_cam_ctx *dev_ctx);
#endif /*__MTK_CAM_CTX_H__*/
