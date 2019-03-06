/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Holmes Chiou <holmes.chiou@mediatek.com>
 *         Ping-Hsun Wu <ping-hsun.wu@mediatek.com>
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

#ifndef __MTK_IMG_IPI_H__
#define __MTK_IMG_IPI_H__

#include <linux/types.h>

/* ISP-MDP generic input information */

/*
 * There are three types of the input buffer as below:
 *	1. Pure raw or processed raw
 *	2. YUV for 3D Noise Reduction
 *	3. LCS for LCE
*/
#define IMG_MAX_HW_INPUTS	1
/*
 * There are four purposes of the output buffer as below:
 *	1. YUV for display or preview
 *	2. YUV for video recording
 *	3. YUV for FD
 *	4. YUV for postprocessing
 */
#define IMG_MAX_HW_OUTPUTS	2

#define IMG_MAX_PLANES		3

struct img_addr {
	uint64_t	va;	/* Used by APMCU access */
	uint32_t	pa;	/* Used by CM4 access */
	uint32_t	iova;	/* Used by IOMMU HW access */
} __attribute__ ((__packed__));

struct img_sw_addr {
	uint64_t	va;	/* Used by APMCU access */
	uint32_t	pa;	/* Used by CM4 access */
} __attribute__ ((__packed__));

struct img_plane_format {
	uint32_t	size;
	uint16_t	stride;
} __attribute__ ((__packed__));

struct img_pix_format {
	uint16_t		width;
	uint16_t		height;
	uint32_t		colorformat;	/* enum mdp_color */
	uint16_t		ycbcr_prof;	/* enum mdp_ycbcr_profile */
	struct img_plane_format	plane_fmt[IMG_MAX_PLANES];
} __attribute__ ((__packed__));

struct img_image_buffer {
	struct img_pix_format	format;
	uint32_t		iova[IMG_MAX_PLANES];
	/* enum mdp_buffer_usage, FD or advanced ISP usages */
	uint32_t		usage;
} __attribute__ ((__packed__));

#define IMG_SUBPIXEL_SHIFT	(20)

struct img_crop {
	int16_t		left;
	int16_t		top;
	uint16_t	width;
	uint16_t	height;
	uint32_t	left_subpix;
	uint32_t	top_subpix;
	uint32_t	width_subpix;
	uint32_t	height_subpix;
} __attribute__ ((__packed__));

#define IMG_CTRL_FLAG_HFLIP	(1 << 0)
#define IMG_CTRL_FLAG_DITHER	(1 << 1)
#define IMG_CTRL_FLAG_SHARPNESS	(1 << 4)
#define IMG_CTRL_FLAG_HDR	(1 << 5)
#define IMG_CTRL_FLAG_DRE	(1 << 6)

struct img_input {
	struct img_image_buffer	buffer;
	uint16_t		flags;	/* HDR, DRE, dither */
} __attribute__ ((__packed__));

struct img_output {
	struct img_image_buffer	buffer;
	struct img_crop		crop;
	int16_t			rotation;
	uint16_t		flags;	/* H-flip, sharpness, dither */
} __attribute__ ((__packed__));

struct img_ipi_frameparam {
	uint32_t		index;

	uint32_t		frame_no;
	uint64_t		timestamp;
	uint8_t			type;	/* enum mdp_stream_type */
	uint8_t			state;
	uint8_t			num_inputs;
	uint8_t			num_outputs;
	uint64_t		drv_data;
	struct img_input	inputs[IMG_MAX_HW_INPUTS];
	struct img_output	outputs[IMG_MAX_HW_OUTPUTS];
	struct img_addr		tuning_data;
	struct img_addr		subfrm_data;
	struct img_sw_addr	config_data;
	/* uint8_t		pq_data[]; */
} __attribute__ ((__packed__));

struct img_frameparam {
	struct list_head	list_entry;
	struct img_ipi_frameparam frameparam;
};

/* ISP-MDP generic output information */

struct img_comp_frame {
	uint32_t	output_disable:1;
	uint32_t	bypass:1;
	uint16_t	in_width;
	uint16_t	in_height;
	uint16_t	out_width;
	uint16_t	out_height;
	struct img_crop	crop;
	uint16_t	in_total_width;
	uint16_t	out_total_width;
} __attribute__ ((__packed__));

struct img_region {
	int16_t	left;
	int16_t	right;
	int16_t	top;
	int16_t	bottom;
} __attribute__ ((__packed__));

struct img_offset {
	int16_t		left;
	int16_t		top;
	uint32_t	left_subpix;
	uint32_t	top_subpix;
} __attribute__ ((__packed__));

struct img_comp_subfrm {
	uint32_t		tile_disable:1;
	struct img_region	in;
	struct img_region	out;
	struct img_offset	luma;
	struct img_offset	chroma;
	int16_t			out_vertical;	/* Output vertical index */
	int16_t			out_horizontal;	/* Output horizontal index */
} __attribute__ ((__packed__));

#define IMG_MAX_SUBFRAMES	12

struct mdp_rdma_subfrm {
	uint32_t	offset[IMG_MAX_PLANES];
	uint32_t	offset_0_p;
	uint32_t	src;
	uint32_t	clip;
	uint32_t	clip_ofst;
} __attribute__ ((__packed__));

struct mdp_rdma_data {
	uint32_t		src_ctrl;
	uint32_t		control;
	uint32_t		iova[IMG_MAX_PLANES];
	uint32_t		iova_end[IMG_MAX_PLANES];
	uint32_t		mf_bkgd;
	uint32_t		mf_bkgd_in_pxl;
	uint32_t		sf_bkgd;
	uint32_t		ufo_dec_y;
	uint32_t		ufo_dec_c;
	uint32_t		transform;
	struct mdp_rdma_subfrm	subfrms[IMG_MAX_SUBFRAMES];
} __attribute__ ((__packed__));

struct mdp_rsz_subfrm {
	uint32_t	control2;
	uint32_t	src;
	uint32_t	clip;
} __attribute__ ((__packed__));

struct mdp_rsz_data {
	uint32_t		coeff_step_x;
	uint32_t		coeff_step_y;
	uint32_t		control1;
	uint32_t		control2;
	struct mdp_rsz_subfrm	subfrms[IMG_MAX_SUBFRAMES];
} __attribute__ ((__packed__));

struct mdp_wrot_subfrm {
	uint32_t	offset[IMG_MAX_PLANES];
	uint32_t	src;
	uint32_t	clip;
	uint32_t	clip_ofst;
	uint32_t	main_buf;
} __attribute__ ((__packed__));

struct mdp_wrot_data {
	uint32_t		iova[IMG_MAX_PLANES];
	uint32_t		control;
	uint32_t		stride[IMG_MAX_PLANES];
	uint32_t		mat_ctrl;
	uint32_t		fifo_test;
	uint32_t		filter;
	struct mdp_wrot_subfrm	subfrms[IMG_MAX_SUBFRAMES];
} __attribute__ ((__packed__));

struct mdp_wdma_subfrm {
	uint32_t	offset[IMG_MAX_PLANES];
	uint32_t	src;
	uint32_t	clip;
	uint32_t	clip_ofst;
} __attribute__ ((__packed__));

struct mdp_wdma_data {
	uint32_t		wdma_cfg;
	uint32_t		iova[IMG_MAX_PLANES];
	uint32_t		w_in_byte;
	uint32_t		uv_stride;
	struct mdp_wdma_subfrm	subfrms[IMG_MAX_SUBFRAMES];
} __attribute__ ((__packed__));

struct isp_data {
	uint64_t	dl_flags;	/* 1 << (enum mdp_comp_type) */
	uint32_t	smxi_iova[4];
	uint32_t	cq_idx;
	uint32_t	cq_iova;
	uint32_t	tpipe_iova[IMG_MAX_SUBFRAMES];
} __attribute__ ((__packed__));

struct img_compparam {
	uint16_t		type;	/* enum mdp_comp_type */
	uint16_t		id;	/* enum mdp_comp_id */
	uint32_t		input;
	uint32_t		outputs[IMG_MAX_HW_OUTPUTS];
	uint32_t		num_outputs;
	struct img_comp_frame	frame;
	struct img_comp_subfrm	subfrms[IMG_MAX_SUBFRAMES];
	uint32_t		num_subfrms;
	union {
		struct mdp_rdma_data	rdma;
		struct mdp_rsz_data	rsz;
		struct mdp_wrot_data	wrot;
		struct mdp_wdma_data	wdma;
		/* struct mdp_hdr_data	hdr; */
		struct isp_data		isp;
		/* struct wpe_data	wpe; */
	};
} __attribute__ ((__packed__));

#define IMG_MAX_COMPONENTS	20

struct img_mux {
	uint32_t	reg;
	uint32_t	value;
};

struct img_mmsys_ctrl {
	struct img_mux	sets[IMG_MAX_COMPONENTS * 2];
	uint32_t	num_sets;
};

struct img_config {
	struct img_compparam	components[IMG_MAX_COMPONENTS];
	uint32_t		num_components;
	struct img_mmsys_ctrl	ctrls[IMG_MAX_SUBFRAMES];
	uint32_t		num_subfrms;
} __attribute__ ((__packed__));

#endif  /* __MTK_IMG_IPI_H__ */

