/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __MTK_IMG_IPI_H__
#define __MTK_IMG_IPI_H__

#include <linux/types.h>
#include <mtk_header_desc.h>

/* updated in W1948.1 */
#define HEADER_VER 19481

/* ISP-MDP generic input information */
#define MTK_V4L2_BATCH_MODE_SUPPORT	1

#if defined(IMGSYS_VER_ISP71)
#define IMG_MAX_HW_DMAS		72
#define IMG_MODULE_SET 5
#endif

#define IMG_IPI_INIT    1
#define IMG_IPI_DEINIT  2
#define IMG_IPI_FRAME   3
#define IMG_IPI_DEBUG   4

struct module_init_info {
	uint64_t	c_wbuf;
	uint64_t	c_wbuf_dma;
	uint32_t	c_wbuf_sz;
	uint32_t	c_wbuf_fd;
	uint64_t	t_wbuf;
	uint64_t	t_wbuf_dma;
	uint32_t	t_wbuf_sz;
	uint32_t	t_wbuf_fd;
} __attribute__ ((__packed__));

struct img_init_info {
	uint32_t	header_version;
	uint32_t	isp_version;
	uint32_t	dip_save_file;
	uint32_t	param_pack_size;
	uint32_t	dip_param_size;
	uint32_t	frameparam_size;
	uint32_t	reg_phys_addr;
	uint32_t	reg_range;
	uint64_t	hw_buf_fd;
	uint64_t	hw_buf;
	uint32_t	hw_buf_size;
	uint32_t	reg_table_size;
	uint32_t	sub_frm_size;
	uint32_t	cq_size;
	uint64_t	drv_data;
	/*new add, need refine*/
	struct module_init_info module_info[IMG_MODULE_SET];
	uint32_t    g_wbuf_fd;
	uint64_t	g_wbuf;
	uint32_t	g_wbuf_sz;
	uint32_t	sec_tag;
	uint16_t	full_wd;
	uint16_t	full_ht;
	uint32_t	smvr_mode;
} __attribute__ ((__packed__));

struct img_swfrm_info {
	uint32_t hw_comb;
	int sw_ridx;
	uint8_t is_time_shared;
	uint8_t is_secFrm;
	uint8_t is_earlycb;
	uint8_t is_lastingroup;
	uint64_t sw_goft;
	uint64_t sw_bwoft;
	int subfrm_idx;
	void *g_swbuf;
	void *bw_swbuf;
	uint64_t pixel_bw;
} __attribute__ ((__packed__));

struct img_sw_addr {
	u64	va;	/* Used by APMCU access */
	u32	pa;	/* Used by CM4 access */
	u32	offset; /* Used by User Daemon access */
#ifdef MTK_V4L2_BATCH_MODE_SUPPORT
	// Batch mode {
	u32	fd; /* Used by User Daemon access */
	// } Batch mode
#endif
} __attribute__ ((__packed__));

#define TIME_MAX (192)
struct img_ipi_frameparam {
	u8		dmas_enable[IMG_MAX_HW_DMAS][TIME_MAX];
	struct header_desc	dmas[IMG_MAX_HW_DMAS];
	struct header_desc	tuning_meta;
	struct header_desc	ctrl_meta;
};

struct img_sw_buffer {
	u64	handle;		/* Used by APMCU access */
	u32	scp_addr;	/* Used by CM4 access */
	u32	fd;		/* Used by User Daemon access */
	u32	offset;		/* Used by User Daemon access */
} __attribute__ ((__packed__));

struct img_ipi_param {
	u8	usage;
	u8	smvr_mode;
	struct img_sw_buffer frm_param;
#ifdef MTK_V4L2_BATCH_MODE_SUPPORT
	// V3 batch mode added {
	u8	is_batch_mode;
	u8	num_frames;
	u64	req_addr_va;
	u64	frm_param_offset;
	// } V3 batch mode added
#endif
} __attribute__ ((__packed__));

#endif  /* __MTK_IMG_IPI_H__ */

