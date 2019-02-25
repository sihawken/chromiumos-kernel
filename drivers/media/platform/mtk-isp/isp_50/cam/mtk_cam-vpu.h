/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Seraph Huang <seraph.huang@mediatek.com>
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

#ifndef _MTK_ISP_VPU_H
#define _MTK_ISP_VPU_H

#include <linux/platform_data/mtk_scp.h>
#include <linux/remoteproc.h>
#include <linux/types.h>

#define MAX_IMG_DMA_PORT	2
#define MAX_META_DMA_PORT	8
#define MAX_META_DMA_NODES	4

/* describes the maximum size of a payload */
#define MTK_IPI_CMD_SIZE	272

struct img_size {
	__u32 w;        /* unit:pixel */
	__u32 h;        /* unit:pixel */
	__u32 stride;   /* unit:byte */
	__u32 xsize;	/* unit:byte */
} __packed;

struct img_buffer {
	/* used by DMA access */
	__u32 iova;
	/* used by external HW device */
	__u32 pa;
} __packed;

struct p1_img_crop {
	__u32 left;
	__u32 top;
	__u32 width;
	__u32 height;
} __packed;

struct p1_img_output {
	struct img_buffer buffer;
	struct img_size size;
	struct p1_img_crop crop;
	__u8 pixel_byte;
	__u32 img_fmt;
} __packed;

struct cfg_in_param {
	__u8 continuous;
	__u8 subsample;
	__u8 pixel_mode;
	__u8 data_pattern;
	__u8 raw_pixel_id;
	__u16 tg_fps;
	__u32 img_fmt;
	struct p1_img_crop crop;
} __packed;

struct cfg_main_out_param {
	/* Bypass main out parameters */
	__u8 bypass;
	/* Control HW image raw path */
	__u8 pure_raw;
	/* Control HW image pack function */
	__u8 pure_raw_pack;
	struct p1_img_output output;
} __packed;

struct cfg_resize_out_param {
	/* Bypass resize parameters */
	__u8 bypass;
	struct p1_img_output output;
} __packed;

struct cfg_meta_out_param {
	__u32 enabled_meta_dmas;
} __packed;

struct p1_config_param {
	/* TG info */
	struct cfg_in_param cfg_in_param;
	/* IMGO DMA */
	struct cfg_main_out_param cfg_main_param;
	/* RRZO DMA */
	struct cfg_resize_out_param cfg_resize_param;
	/* 3A DMAs and other. */
	struct cfg_meta_out_param cfg_meta_param;
} __packed;

struct p1_frame_param {
	/* frame sequence number */
	__u32 frame_seq_no;
	/* SOF index */
	__u32 sof_idx;
	/* The memory address of tuning buffer from user space */
	struct img_buffer tuning_addr;
	struct p1_img_output img_dma_buffers[MAX_IMG_DMA_PORT];
	struct img_buffer meta_addrs[MAX_META_DMA_NODES];
} __packed;

// isp_ipi_frameparam
struct isp_init_info {
	__u8 hw_module;
	struct img_buffer cq_addr;
} __packed;

// isp ipi ack
struct isp_ack_info {
	__u8 cmd_id;
	__u32 frame_seq_no;
} __packed;

enum mtk_isp_scp_CMD {
	ISP_CMD_INIT,
	ISP_CMD_CONFIG,
	ISP_CMD_STREAM,
	ISP_CMD_DEINIT,
	ISP_CMD_ACK,
	ISP_CMD_VPU_STATE,
	ISP_CMD_FRAME_ACK,
	ISP_CMD_RESERVED,
};

struct mtk_isp_scp_p1_cmd {
	__u8 cmd_id;
	__u64 drv_data;
	union {
		/* isp_ipi_frameparam */
		struct isp_init_info frameparam;
		struct p1_config_param config_param;
		__u8 cmd_data[MTK_IPI_CMD_SIZE - sizeof(__u8) - sizeof(__u64)];
		__u8 is_stream_on;
		struct isp_ack_info ack_info;
	};
} __packed;

enum mtk_isp_scp_p1_state {
	VPU_ISP_STATE_INVALID = 0,
	VPU_ISP_STATE_BOOTING,
	VPU_ISP_STATE_RBREADY,
};

struct isp_scp_p1_param {
	struct list_head list_entry;
	struct mtk_isp_scp_p1_cmd cmd;
};

#endif /* _MTK_ISP_VPU_H */
