/* SPDX-License-Identifier: GPL-2.0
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

#ifndef __MTK_FD_CTX_H__
#define __MTK_FD_CTX_H__

#include <linux/types.h>
#include <linux/videodev2.h>
#include <media/v4l2-ctrls.h>
#include <media/videobuf2-core.h>
#include <media/v4l2-subdev.h>

#define MTK_FD_CTX_QUEUES (16)
#define MTK_FD_CTX_FRAME_BUNDLE_BUFFER_MAX (MTK_FD_CTX_QUEUES)
#define MTK_FD_CTX_DESC_MAX (MTK_FD_CTX_QUEUES)

#define MTK_FD_CTX_MODE_DEBUG_OFF (0)
#define MTK_FD_CTX_MODE_DEBUG_BYPASS_JOB_TRIGGER (1)
#define MTK_FD_CTX_MODE_DEBUG_BYPASS_ALL (2)

#define MTK_FD_GET_CTX_ID_FROM_SEQUENCE(sequence) \
	((sequence) >> 16 & 0x0000FFFF)

#define MTK_FD_CTX_META_BUF_DEFAULT_SIZE (1110 * 1024)

struct mtk_fd_ctx;
struct mtk_fd_ctx_open_param;
struct mtk_fd_ctx_release_param;
struct mtk_fd_ctx_streamon_param;
struct mtk_fd_ctx_streamoff_param;
struct mtk_fd_ctx_start_param;
struct mtk_fd_ctx_finish_param;

/* struct mtk_fd_ctx_ops - background hardware driving ops */
/* sdefines background driver specific callback APIs  */
struct mtk_fd_ctx_ops {
	int (*open)(struct mtk_fd_ctx *dev_ctx,
		    struct mtk_fd_ctx_open_param *param);
	int (*release)(struct mtk_fd_ctx *dev_ctx,
		       struct mtk_fd_ctx_release_param *param);
	int (*start)(struct mtk_fd_ctx *dev_ctx,
		     struct mtk_fd_ctx_start_param *param);
	int (*finish)(struct mtk_fd_ctx *dev_ctx,
		      struct mtk_fd_ctx_finish_param *param);
	int (*streamon)(struct mtk_fd_ctx *dev_ctx,
			struct mtk_fd_ctx_streamon_param *param);
	int (*streamoff)(struct mtk_fd_ctx *dev_ctx,
			 struct mtk_fd_ctx_streamoff_param *param);
};

/* Attributes setup by device context owner */
struct mtk_fd_ctx_queue_desc {
	int id;	/* id of the context queue */
	char *name;
	/* Will be exported to media entity name */
	bool capture;
	/* true for capture queue (device to user), false for output queue */
	/* (from user to device) */
	bool image;
	/* true for image, false for meta data */
	unsigned int dma_port; /*The dma port associated to the buffer*/
	/* Supported format */
	struct mtk_fd_ctx_format *fmts;
	int num_fmts;
	/* Default format of this queue */
	int default_fmt_idx;
};

/* Supported format and the information used for */
/* size calculation */
struct mtk_fd_ctx_meta_format {
	u32 dataformat;
	u32 max_buffer_size;
	u8 flags;
};

/* MDP module's private format definitation */
/* (the same as struct mdp_format) */
/* It will be removed and changed to MDP's external interface */
/* after the integration with MDP module. */
struct mtk_fd_ctx_mdp_format {
	u32	pixelformat;
	u32	mdp_color;
	u8	depth[VIDEO_MAX_PLANES];
	u8	row_depth[VIDEO_MAX_PLANES];
	u8	num_planes;
	u8	walign;
	u8	halign;
	u8	salign;
	u32	flags;
};

struct mtk_fd_ctx_format {
	union {
		struct mtk_fd_ctx_meta_format meta;
		struct mtk_fd_ctx_mdp_format img;
	} fmt;
};

union mtk_v4l2_fmt {
	struct v4l2_pix_format_mplane pix_mp;
	struct v4l2_meta_format	meta;
};

/* Attributes setup by device context owner */
struct mtk_fd_ctx_queues_setting {
	int master;
	/* The master input node to trigger the frame data enqueue */
	struct mtk_fd_ctx_queue_desc *output_queue_descs;
	int total_output_queues;
	struct mtk_fd_ctx_queue_desc *capture_queue_descs;
	int total_capture_queues;
};

struct mtk_fd_ctx_queue_attr {
	int master;
	int input_offset;
	int total_num;
};

/* Video node context. Since we use */
/* mtk_fd_ctx_frame_bundle to manage enqueued */
/* buffers by frame now, we don't use bufs filed of */
/* mtk_fd_ctx_queue now */
struct mtk_fd_ctx_queue {
	union mtk_v4l2_fmt fmt;
	struct mtk_fd_ctx_format *ctx_fmt;
	/* Currently we used in standard v4l2 image format */
	/* in the device context */
	unsigned int width_pad;	/* bytesperline, reserved */
	struct mtk_fd_ctx_queue_desc desc;
	struct v4l2_ctrl_handler ctrl_handler; /* Can be removed */
	unsigned int buffer_usage; /* Current buffer usage of the queue */
	int rotation;
	struct list_head bufs; /* Reserved, not used now */
};

enum mtk_fd_ctx_frame_bundle_state {
	MTK_FD_CTX_FRAME_NEW,	/* Not allocated */
	MTK_FD_CTX_FRAME_PREPARED, /* Allocated but has not be processed */
	MTK_FD_CTX_FRAME_PROCESSING,	/* Queued, waiting to be filled */
};

/* The definiation is compatible with DIP driver's state definiation */
/* currently and will be decoupled after further integration */
enum mtk_fd_ctx_frame_data_state {
	MTK_FD_CTX_FRAME_DATA_EMPTY = 0, /* FRAME_STATE_INIT */
	MTK_FD_CTX_FRAME_DATA_DONE = 3, /* FRAME_STATE_DONE */
	MTK_FD_CTX_FRAME_DATA_STREAMOFF_DONE = 4, /*FRAME_STATE_STREAMOFF*/
	MTK_FD_CTX_FRAME_DATA_ERROR = 5, /*FRAME_STATE_ERROR*/
};

struct mtk_fd_ctx_frame_bundle {
	struct mtk_fd_ctx_buffer*
		buffers[MTK_FD_CTX_FRAME_BUNDLE_BUFFER_MAX];
	int id;
	int num_img_capture_bufs;
	int num_img_output_bufs;
	int num_meta_capture_bufs;
	int num_meta_output_bufs;
	int last_index;
	int state;
	struct list_head list;
};

struct mtk_fd_ctx_frame_bundle_list {
	struct list_head list;
};

struct mtk_fd_ctx {
	struct platform_device *pdev;
	struct platform_device *smem_device;
	struct v4l2_ctrl_handler ctrl_handler; /* Can be removed */
	/* buffer queues will be added later */
	unsigned short ctx_id;
	char *device_name;
	const struct mtk_fd_ctx_ops *ops;
	struct mtk_fd_dev_node_mapping *mtk_fd_dev_node_map;
	unsigned int dev_node_num;
	/* mtk_fd_ctx_queue is the context for the video nodes */
	struct mtk_fd_ctx_queue queue[MTK_FD_CTX_QUEUES];
	struct mtk_fd_ctx_queue_attr queues_attr;
	atomic_t frame_param_sequence;
	bool streaming;
	void *img_vb2_alloc_ctx;
	void *smem_vb2_alloc_ctx;
	struct v4l2_subdev_fh *fh;
	struct mtk_fd_ctx_frame_bundle frame_bundles[VB2_MAX_FRAME];
	struct mtk_fd_ctx_frame_bundle_list processing_frames;
	struct mtk_fd_ctx_frame_bundle_list free_frames;
	int enabled_dma_ports;
	int num_frame_bundle;
	int mode; /* Reserved for debug */
	spinlock_t qlock;
};

enum mtk_fd_ctx_buffer_state {
	MTK_FD_CTX_BUFFER_NEW,
	MTK_FD_CTX_BUFFER_PROCESSING,
	MTK_FD_CTX_BUFFER_DONE,
	MTK_FD_CTX_BUFFER_FAILED,
};

struct mtk_fd_ctx_buffer {
	union mtk_v4l2_fmt fmt;
	struct mtk_fd_ctx_format *ctx_fmt;
	bool capture;
	bool image;
	int frame_id;
	int user_sequence; /* Sequence number assigned by user */
	dma_addr_t daddr;
	void *vaddr;
	phys_addr_t paddr;
	unsigned int queue;
	unsigned int buffer_usage;
	enum mtk_fd_ctx_buffer_state state;
	int rotation;
	struct list_head list;
};

struct mtk_fd_ctx_setting {
	struct mtk_fd_ctx_ops *ops;
	char *device_name;
};

struct mtk_fd_ctx_desc {
	char *proc_dev_phandle;
	/* The context device's compatble string name in device tree*/
	int (*init)(struct mtk_fd_ctx *ctx);
	/* configure the core functions of the device context */
};

struct mtk_fd_ctx_init_table {
	int total_dev_ctx;
	struct mtk_fd_ctx_desc *ctx_desc_tbl;
};

struct mtk_fd_ctx_open_param {
	/* Bitmask used to notify that the DMA port is enabled or not */
	unsigned int enabled_dma_ports;
};

struct mtk_fd_ctx_streamon_param {
	unsigned int enabled_dma_ports;
};

struct mtk_fd_ctx_streamoff_param {
	unsigned int enabled_dma_ports;
};

struct mtk_fd_ctx_start_param {
	/* carry buffer information of the frame */
	struct mtk_fd_ctx_frame_bundle *frame_bundle;
};

struct mtk_fd_ctx_release_param {
	unsigned int enabled_dma_ports;
};

struct mtk_fd_ctx_start_param_wrapper {
	struct mtk_fd_ctx_start_param param;
	/* Private fields */
	/* Don't change any field outside mtk_fd-dev-ctx-core */
	/* Since it may corrupt the common framework */
	struct mtk_fd_ctx *ctx;
};

struct mtk_fd_ctx_finish_param {
	unsigned int frame_id;
	u64 timestamp;
	unsigned int state;
};

bool mtk_fd_ctx_is_streaming(struct mtk_fd_ctx *ctx);

int mtk_fd_ctx_core_job_finish(struct mtk_fd_ctx *ctx,
			       struct mtk_fd_ctx_finish_param *param);

int mtk_fd_ctx_core_init(struct mtk_fd_ctx *ctx,
			 struct platform_device *pdev, int ctx_id,
			 struct mtk_fd_ctx_desc *ctx_desc,
			 struct platform_device *proc_pdev,
			 struct platform_device *smem_pdev);

int mtk_fd_ctx_core_exit(struct mtk_fd_ctx *ctx);

void mtk_fd_ctx_buf_init(struct mtk_fd_ctx_buffer *b, unsigned int queue,
			 dma_addr_t daddr);

enum mtk_fd_ctx_buffer_state
	mtk_fd_ctx_get_buffer_state(struct mtk_fd_ctx_buffer *b);

int mtk_fd_ctx_next_global_frame_sequence(struct mtk_fd_ctx *ctx, int locked);

int mtk_fd_ctx_core_steup(struct mtk_fd_ctx *ctx,
			  struct mtk_fd_ctx_setting *ctx_setting);

int mtk_fd_ctx_core_queue_setup
	(struct mtk_fd_ctx *ctx,
	 struct mtk_fd_ctx_queues_setting *queues_setting);

int mtk_fd_ctx_core_finish_param_init(void *param, int frame_id, int state);

int mtk_fd_ctx_finish_frame(struct mtk_fd_ctx *dev_ctx,
			    struct mtk_fd_ctx_frame_bundle *frame_bundle,
			    int done);

int mtk_fd_ctx_frame_bundle_init(struct mtk_fd_ctx_frame_bundle *frame_bundle);

void mtk_fd_ctx_frame_bundle_add(struct mtk_fd_ctx *ctx,
				 struct mtk_fd_ctx_frame_bundle *bundle,
				 struct mtk_fd_ctx_buffer *ctx_buf);

int mtk_fd_ctx_trigger_job(struct mtk_fd_ctx *dev_ctx,
			   struct mtk_fd_ctx_frame_bundle *bundle_data);

int mtk_fd_ctx_fmt_set_img(struct mtk_fd_ctx *dev_ctx, int queue_id,
			   struct v4l2_pix_format_mplane *user_fmt,
			   struct v4l2_pix_format_mplane *node_fmt);

int mtk_fd_ctx_fmt_set_meta(struct mtk_fd_ctx *dev_ctx, int queue_id,
			    struct v4l2_meta_format *user_fmt,
			    struct v4l2_meta_format *node_fmt);

int mtk_fd_ctx_format_load_default_fmt(struct mtk_fd_ctx_queue *queue,
				       struct v4l2_format *fmt_to_fill);

int mtk_fd_ctx_streamon(struct mtk_fd_ctx *dev_ctx);
int mtk_fd_ctx_streamoff(struct mtk_fd_ctx *dev_ctx);
int mtk_fd_ctx_release(struct mtk_fd_ctx *dev_ctx);
int mtk_fd_ctx_open(struct mtk_fd_ctx *dev_ctx);
int mtk_fd_ctx_fd_init(struct mtk_fd_ctx *ctx);

#endif /*__MTK_FD_CTX_H__*/
