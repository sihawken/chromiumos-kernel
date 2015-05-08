/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: PC Chen <pc.chen@mediatek.com>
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

#ifndef _VDEC_H264_VPU_H_
#define _VDEC_H264_VPU_H_

#include <linux/dma-direction.h>
#include "vdec_h264_ipi.h"
#include "vdec_h264_header.h"

#define VPU_BS_BUF_SZ				(1024)

struct ref_p_list {
	unsigned int	reg_idx;
	unsigned int	fld;
	unsigned int	mc_p_list0;
	unsigned int	reord_p0_rpl;
	unsigned int	p_ref_para0;
	unsigned int	p_ref_para1;
};

struct ref_b_list {
	unsigned int	reg_idx;
	unsigned int	fld;
	unsigned int	mc_b_list0;
	unsigned int	reord_b0_rpl;
	unsigned int	amv_b0_ref_para0;
	unsigned int	amv_b0_ref_para1;
	unsigned int    mc_b_list1;
	unsigned int    reord_b1_rpl;
	unsigned int    amv_b1_ref_para0;
	unsigned int    amv_b1_ref_para1;
	unsigned int    b1_ref_addr0;
	unsigned int    b1_ref_addr1;
	unsigned int    ref_b0;
	unsigned int    ref_b1;
};

struct vpu_fi {
	unsigned int cm_addr_swap;
	unsigned int pic_w;
	unsigned int pic_h;
	unsigned int mp_y_addr;
	unsigned int mp_c_addr;
	unsigned int mp_x_range;
	unsigned int mp_y_range;
	unsigned int mp_mb_width;
	unsigned int mp_up_addr;
	unsigned int mp_low_addr;
	unsigned int cma_yout_addr;
	unsigned int cma_cbcr_offset;
	unsigned int cm_pic_wmb;
	unsigned int vma_wr_addr;
	unsigned int dlva_shdr2;
	unsigned int entropy_flag;
	unsigned int mbs_in_pic;
	unsigned int cm_ld_wrapper;
	unsigned int cm_pp_wrapper;
	unsigned int csim_vderr_sa2;
	unsigned int csim_vderr_ea2;
	unsigned int csim_vderr_sa5;
	unsigned int csim_vderr_ea5;
	unsigned int ec_en;

	unsigned int avld_sps;
	unsigned int ld_pmb_sz;
	unsigned int avld_pps1;
	unsigned int avld_pps2;
	unsigned int avld_shdr;
	unsigned int do_reordering;
	unsigned int do_predweight;
	unsigned int nal_ref_idc;
	unsigned int nal_type;
	unsigned int deblocking_flag;
	unsigned int is_idr_pic;

	unsigned int avld_max_pic_num;
	unsigned int avld_cur_pic_num;
	unsigned int mc_p_list0;
	unsigned int amv_b1_ref_addr;
	unsigned int p_list_num;
	struct ref_p_list  p_list[32];
	unsigned int b_list_num;
	struct ref_b_list  b_list[32];
	unsigned int is_frm_pic;
	unsigned int amv_cur_tpoc;
	unsigned int amv_cur_bpoc;
	unsigned int amv_cur_poc;
	unsigned int mc_b_list;
	unsigned int reduce_mvbuf;
	unsigned int ref_b_fld;
	unsigned int ref_b_reg_idx;
	unsigned int mc_b_list0;
	unsigned int reord_b0_rpl;
	unsigned int amv_b0_ref_para0;
	unsigned int amv_b0_ref_para1;
	unsigned int mc_b_list1;
	unsigned int reord_b1_rpl;
	unsigned int amv_b1_ref_para0;
	unsigned int b1_ref_addr0;
	unsigned int b1_ref_addr1;
	unsigned int ref_b0;
	unsigned int ref_b1;
	unsigned int total_rpidx;
	unsigned int is_swap_frm;
	unsigned int do_assign_quant;
};

struct vpu_shmem {
	void *va;
	unsigned int size;
	dma_addr_t dma_addr;
	enum dma_data_direction direction;
};

struct vdec_h264_vpu_inst {
	struct vpu_fi *fi;
	unsigned int id;
	unsigned int signaled;
	int failure;
	struct platform_device *dev;
	struct vpu_shmem shmem[VDEC_SHMEM_MAX];
	unsigned char *hdr_buf;
	wait_queue_head_t wq;
};

int vdec_h264_vpu_init(void *vdec_inst);
int vdec_h264_vpu_dec_start(void *vdec_inst, unsigned int sps_id,
			    unsigned int pps_id);
int vdec_h264_vpu_parse_sps(void *vdec_inst, unsigned int hdr_sz,
			    unsigned int bs_pa);
int vdec_h264_vpu_parse_pps(void *vdec_inst, unsigned int hdr_sz);
int vdec_h264_vpu_parse_slice_hdr(void *vdec_inst, unsigned int nal_type,
				  unsigned int nal_ref_idc,
				  unsigned int bs_pa, unsigned int bs_sz,
				  unsigned int pred_buf_pa);
int vdec_h264_vpu_deinit(void *vdec_inst);

#endif

