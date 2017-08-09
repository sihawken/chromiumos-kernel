/*
 * Rockchip driver for CIF ISP 1.0
 * (Based on Intel driver for sofiaxxx)
 *
 * Copyright (C) 2015 Intel Mobile Communications GmbH
 * Copyright (C) 2017 Fuzhou Rockchip Electronics Co., Ltd.
 *
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef _RKISP1_PATH_VIDEO_H
#define _RKISP1_PATH_VIDEO_H

#include "common.h"

struct rkisp1_device;

struct rkisp1_mi_path_config {
	struct cif_frm_fmt output;
	u32 llength;
	u32 curr_buff_addr;
	u32 curr_buff_addr_cb;
	u32 curr_buff_addr_cr;
	u32 next_buff_addr;
	u32 next_buff_addr_cb;
	u32 next_buff_addr_cr;
	u32 y_size;
	u32 cb_size;
	u32 cr_size;
	bool busy;
};

struct rkisp1_mi_config {
	bool raw_enable;
	u32 async_updt;
};

enum rkisp1_buff_fmt {
	/* values correspond to bitfield values */
	RKISP1_BUFF_FMT_PLANAR = 0,
	RKISP1_BUFF_FMT_SEMIPLANAR = 1,
	RKISP1_BUFF_FMT_INTERLEAVED = 2,

	RKISP1_BUFF_FMT_RAW8 = 0,
	RKISP1_BUFF_FMT_RAW12 = 2
};


struct rkisp1_stream {
	struct rkisp1_vdev_node vnode;
	struct rkisp1_mi_path_config path_cfg;
	u32 id;
	enum rkisp1_state state;
	enum rkisp1_state saved_state;
	struct list_head buf_queue;
	struct rkisp1_buffer *curr_buf;
	struct rkisp1_buffer *next_buf;
	bool updt_cfg;
	bool stall;
	bool stop;
	bool restart;
	wait_queue_head_t done;
	struct rkisp1_device *ispdev;
	const struct rkisp1_fmt *out_fmts;
	int fmt_size;
};

struct rkisp1_stream_vdevs {
	struct rkisp1_stream mp_vdev;
	struct rkisp1_stream sp_vdev;
	struct rkisp1_mi_config mi_config;
	spinlock_t vbq_lock;	/* spinlock for videobuf queues */
};


struct rkisp1_dcrop_config {
	struct v4l2_rect crop;
};

struct rkisp1_rsz_config {
	u32 input_width;
	u32 input_height;
	u32 output_width;
	u32 output_height;
};

enum rkisp1_sp_inp {
	RKISP1_SP_INP_ISP = 0x30000000,
	RKISP1_SP_INP_DMA_SP = 0x32000000,	/* DMA -> SP */
	RKISP1_SP_INP_MAX = 0x7fffffff
};

struct rkisp1_sp_config {
	enum rkisp1_sp_inp input_sel;
	struct rkisp1_rsz_config rsz_config;
	struct rkisp1_dcrop_config crop_config;
};

struct rkisp1_mp_config {
	struct rkisp1_rsz_config rsz_config;
	struct rkisp1_dcrop_config crop_config;
};

struct rkisp1_stream_subdev {
	u32 id;
	struct v4l2_subdev subdev;
	/* one source pad, one sink pad */
	struct media_pad pads[2];
	struct v4l2_mbus_framefmt input_fmt;
	struct v4l2_mbus_framefmt output_fmt;
};

struct rkisp1_path_subdevs {
	struct rkisp1_stream_subdev mp_sdev;
	struct rkisp1_mp_config mp_config;
	struct rkisp1_stream_subdev sp_sdev;
	struct rkisp1_sp_config sp_config;
};

void rkisp1_unregister_stream_subdevs(struct rkisp1_device *dev);
int rkisp1_register_stream_subdevs(struct rkisp1_device *dev);

void rkisp1_mi_isr(unsigned int mi_mis, struct rkisp1_device *dev);

int rkisp1_stream_init(struct rkisp1_stream *stream, u32 id);
int rkisp1_stream_release(struct rkisp1_stream *stream);

int rkisp1_streamon(struct rkisp1_stream *stream);
int rkisp1_streamoff(struct rkisp1_stream *stream);

#endif /* _RKISP1_PATH_VIDEO_H */
