/*
 * Rockchip RK3288 VPU codec driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Alpha Lin <Alpha.Lin@rock-chips.com>
 *
 * Copyright (C) 2014 Google, Inc.
 *	Tomasz Figa <tfiga@chromium.org>
 *
 * Based on s5p-mfc driver by Samsung Electronics Co., Ltd.
 *
 * Copyright (C) 2011 Samsung Electronics Co., Ltd.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef rk3288_VPU_COMMON_H_
#define rk3288_VPU_COMMON_H_

#include <linux/platform_device.h>
#include <linux/videodev2.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-ioctl.h>
#include <media/videobuf2-core.h>
#include "rk3288_vpu_hw.h"

/* Offset base used to differentiate between CAPTURE and OUTPUT
*  while mmaping */
#define DST_QUEUE_OFF_BASE      (TASK_SIZE / 2)

#include <media/videobuf2-dma-contig.h>

#define VPU_MAX_EXTRA_DPB       5
#define VPU_MAX_BUFFERS		32
#define VPU_MAX_CTRLS		70
#define VPU_MAX_PLANES		3

#define RK3288_HEADER_SIZE	128
#define RK3288_REG_PARAMS_SIZE	656
#define RK3288_HW_PARAMS_SIZE	5487
#define RK3288_RET_PARAMS_SIZE	488

/**
 * enum rk3288_mfc_queue_state - The state of buffer queue.
 */
enum rk3288_vpu_queue_state {
	QUEUE_FREE,
	QUEUE_BUFS_REQUESTED,
	QUEUE_BUFS_QUERIED,
	QUEUE_BUFS_MMAPED,
};

#define VPU_BUF_FLAG_USED	(1 << 0)
#define VPU_BUF_FLAG_EOS	(1 << 1)

struct rk3288_vpu_buf {
	struct list_head list;
	struct vb2_buffer *b;

	int flags;
};

enum rk3288_vpu_state {
	VPU_RUNNING	= BIT(0),
};

struct rk3288_vpu_dev {
	struct v4l2_device v4l2_dev;
	struct video_device *vfd_dec;
	struct video_device *vfd_enc;
	struct platform_device *plat_dev;
	struct v4l2_ctrl_handler dec_ctrl_handler;
	struct v4l2_ctrl_handler enc_ctrl_handler;
	struct mutex vpu_mutex;	/* video_device lock */
	void *alloc_ctx;
	struct vpu_ops *vpu_ops_impl;
	void *srv_priv;
	spinlock_t irqlock;
	unsigned long state;
	struct list_head ready_ctxs;
};

/**
 * struct rk3288_vpu_run - Information about scheduled decoder/encoder run
 * for code programming the hardware.
 *
 * @priv_src_buf:	DMA address of buffer with private per-run
 *			information for the hardware
 * @priv_dst_buf:	DMA address of buffer with private per-run
 *			information from the hardware
 * @src_buf:		DMA address of source data
 * @dst_buf:		DMA address of destination data
 * @src_size:		Size of source buffer
 * @dst_size:		Size of destination buffer
 * @cpu_parameters:	Parameters for hardware-part to program the registers
 */
struct rk3288_vpu_run_data {
	dma_addr_t priv_src_buf;
	dma_addr_t priv_dst_buf;

	dma_addr_t src_buf[3];
	dma_addr_t dst_buf;

	size_t src_size[3];
	size_t dst_size;

	u8 keyframe;

	const u8 *cpu_parameters;
};

struct rk3288_vpu_ctx;

/**
 * struct rk3288_vpu_run - Private data for scheduled decoder/encoder run
 *
 * @data:	Low level data for code programming the hardware.
 * @src:	Source videobuf2 buffer.
 * @dst:	Destination videobuf2 buffer.
 */
struct rk3288_vpu_run {
	struct rk3288_vpu_run_data data;

	struct vb2_buffer *src_buf;
	struct vb2_buffer *dst_buf;

	struct list_head list;
};

enum rk3288_vpu_ctx_state {
	VPU_CTX_CAP_STREAMING	= BIT(0),
	VPU_CTX_OUT_STREAMING	= BIT(1),
	VPU_CTX_STREAMING	= BIT(2),
	VPU_CTX_ACTIVE		= BIT(3),
};

#define PLANE_LUMA			0
#define PLANE_CHROMA			1
#define PLANE_CB			1
#define PLANE_CR			2

struct rk3288_vpu_ctx {
	struct rk3288_vpu_dev *dev;
	struct v4l2_fh fh;

	struct rk3288_vpu_fmt *vpu_src_fmt;
	struct rk3288_vpu_fmt *vpu_dst_fmt;

	struct v4l2_pix_format_mplane src_fmt;
	struct v4l2_pix_format_mplane dst_fmt;

	struct vb2_queue vq_src;
	struct vb2_queue vq_dst;

	struct list_head src_queue;
	struct list_head dst_queue;

	unsigned int src_queue_cnt;
	unsigned int dst_queue_cnt;

	enum rk3288_vpu_queue_state capture_state;
	enum rk3288_vpu_queue_state output_state;

	struct rk3288_vpu_buf src_bufs[VPU_MAX_BUFFERS];
	int src_bufs_cnt;
	struct rk3288_vpu_buf dst_bufs[VPU_MAX_BUFFERS];
	int dst_bufs_cnt;
	struct rk3288_vpu_run run;

	/* Control values */
	u8 header[RK3288_HEADER_SIZE];
	u8 reg_params[RK3288_REG_PARAMS_SIZE];
	void *priv_src;
	void *priv_dst;

	struct v4l2_ctrl *ctrls[VPU_MAX_CTRLS];
	struct v4l2_ctrl_handler ctrl_handler;

	struct rk3288_vpu_hw_ctx hw_ctx;

	struct list_head list;
	struct completion complete;
	unsigned long state;
};

/*
 * struct rk3288_vpu_fmt - structure used to store information about
 * pixelformats used by the VPU
 */
struct rk3288_vpu_fmt {
	char *name;
	u32 fourcc;
	u32 codec_mode;
	enum vpu_fmt_type type;
	u32 num_planes;
	u8 depth[VPU_MAX_PLANES];
};

/**
 * struct rk3288_vpu_control -	structure used to store information about
 *				 controls. It is used to initialize the
 *				 control framework.
 */
struct rk3288_vpu_control {
	u32 id;
	enum v4l2_ctrl_type type;
	u8 name[32];		/* Whatever */
	s32 minimum;		/* Note signedness */
	s32 maximum;
	s32 max_stores;
	s32 step;
	u32 menu_skip_mask;
	s32 default_value;
	u32 flags;
	u32 elem_size;
	bool is_volatile:1;
	bool is_read_only:1;
	bool can_store:1;
};

void rk3288_vpu_prepare_destination(struct rk3288_vpu_ctx *ctx,
				    void *dst, size_t dst_size,
				    const u8 *header);

int rk3288_vpu_init(struct rk3288_vpu_ctx *ctx);

void rk3288_vpu_deinit(struct rk3288_vpu_ctx *ctx);

size_t rk3288_vpu_process_destination(struct rk3288_vpu_ctx *ctx,
				    void *dst, size_t dst_size);

void rk3288_vpu_run(struct rk3288_vpu_ctx *ctx,
		    struct rk3288_vpu_run_data *data);

void rk3288_vpu_run_done(struct rk3288_vpu_ctx *ctx,
			 struct rk3288_vpu_run_data *data, int result);

/* Macro for making hardware specific calls */
#define rk3288_vpu_srv_call(f, op, args...) \
	((f && f->op) ? f->op(args) : -ENODEV)

#define fh_to_ctx(__fh) container_of(__fh, struct rk3288_vpu_ctx, fh)
#define ctrl_to_ctx(__ctrl) \
	container_of((__ctrl)->handler, struct rk3288_vpu_ctx, ctrl_handler)

#endif				/* rk3288_VPU_COMMON_H_ */
