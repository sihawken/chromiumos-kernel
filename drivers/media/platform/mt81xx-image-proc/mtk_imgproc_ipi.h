/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: Houlong Wei <houlong.wei@mediatek.com>
 *         Ming Hsiu Tsai <minghsiu.tsai@mediatek.com>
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

#ifndef __MT_IMGPROC_IPI_H__
#define __MT_IMGPROC_IPI_H__

enum mdp_ipi_msgid {
	AP_MDP_INIT		= 0xD000,
	AP_MDP_DEINIT		= 0xD001,
	AP_MDP_PROCESS		= 0xD002,

	VPU_MDP_INIT_ACK	= 0xE000,
	VPU_MDP_DEINIT_ACK	= 0xE001,
	VPU_MDP_PROCESS_ACK	= 0xE002
};

enum mdp_ipi_msg_status {
	MDP_IPI_MSG_STATUS_OK	= 0,
	MDP_IPI_MSG_STATUS_FAIL	= -1,
	MDP_IPI_MSG_TIMEOUT	= -2
};


struct mdp_ipi_init {
	unsigned int msg_id;
};

struct mdp_ipi_deinit {
	unsigned int msg_id;
};

#pragma pack(push, 4)
struct mdp_src_config {
	int x;
	int y;
	int w;
	int h;
	int w_stride;
	int h_stride;
	int crop_x;
	int crop_y;
	int crop_w;
	int crop_h;
	int format;
};

struct mdp_src_buffer {
	uint64_t addr_mva[3];
	int plane_size[3];
	int plane_num;
};

struct mdp_dst_config {
	int x;
	int y;
	int w;
	int h;
	int w_stride;
	int h_stride;
	int crop_x;
	int crop_y;
	int crop_w;
	int crop_h;
	int format;
};


struct mdp_dst_buffer {
	uint64_t addr_mva[3];
	int plane_size[3];
	int plane_num;
};


struct mdp_config_misc {
	int orientation; /* 0, 90, 180, 270 */
	int hflip;
	int vflip;
	int alpha; /* global alpha */
};


struct mdp_process_param {
	struct mdp_src_config src_config;
	struct mdp_src_buffer src_buffer;
	struct mdp_dst_config dst_config;
	struct mdp_dst_buffer dst_buffer;
	struct mdp_config_misc misc;
};

#pragma pack(pop)

struct mdp_ipi_process {
	unsigned int msg_id;
};

struct mdp_ipi_comm_ack {
	unsigned int msg_id;
	int status;
	unsigned int shmem_addr;
};

#endif
