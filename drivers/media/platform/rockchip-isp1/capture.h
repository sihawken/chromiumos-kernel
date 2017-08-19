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

enum rkisp1_sp_inp {
	RKISP1_SP_INP_ISP,
	RKISP1_SP_INP_DMA_SP,
	RKISP1_SP_INP_MAX
};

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

struct rkisp1_stream;
struct streams_ops {
	void (*stream_init)(struct rkisp1_stream *stream);
	int (*check_against)(struct rkisp1_stream *stream);
	int (*config_mi)(struct rkisp1_stream *stream);
	int (*update_mi)(struct rkisp1_stream *stream);
	int (*stop_mi)(struct rkisp1_stream *stream);
	int (*set_data_path)(struct rkisp1_stream *stream);
	struct rkisp1_stream *(*get_other_stream)(struct rkisp1_stream *stream);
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
	bool stall;
	bool stop;
	wait_queue_head_t done;
	struct rkisp1_device *ispdev;
	const struct rkisp1_fmt *out_fmts;
	int fmt_size;
	struct v4l2_rect dcrop;
	/* spinlock for videobuf queues */
	spinlock_t vbq_lock;
	/* SP Only */
	enum rkisp1_sp_inp input_sel;
	bool raw_enable;
	u32 async_updt;
	struct streams_ops *ops;
};

struct rkisp1_stream_vdevs {
	struct rkisp1_stream mp_vdev;
	struct rkisp1_stream sp_vdev;
};

void rkisp1_unregister_stream_vdevs(struct rkisp1_device *dev);
int rkisp1_register_stream_vdevs(struct rkisp1_device *dev);

void rkisp1_mi_isr(unsigned int mi_mis, struct rkisp1_device *dev);

int rkisp1_stream_init(struct rkisp1_stream *stream, u32 id);
int rkisp1_stream_release(struct rkisp1_stream *stream);

#endif /* _RKISP1_PATH_VIDEO_H */
