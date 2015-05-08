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

#ifndef _VDEC_H264_HEADER_H_
#define _VDEC_H264_HEADER_H_

#define MAX_CPB_COUNT				32
#define MIN_NALU_SIZE				1
#define H264_MAX_PL_NUM				32
#define MAX_SLICE_GROUPS_MINUS1			8
#define MAX_REF_FRAMES_IN_PIC_ORDER_CNT_CYCLE   256
#define MAX_CHKSUM_NUM				80

#define NAL_TYPE(byte)				(byte & 0x1F)

struct h264_hrd_param {
	unsigned int cpb_cnt_minus1;
	unsigned int bit_rate_scale;
	unsigned int cpb_size_scale;
	unsigned int bit_rate_value_minus1[MAX_CPB_COUNT];
	unsigned int cpb_size_value_minus1[MAX_CPB_COUNT];
	bool cbr_flag[MAX_CPB_COUNT];
	unsigned int initial_cpb_removal_delay_length_minus1;
	unsigned int cpb_removal_delay_length_minus1;
	unsigned int dpb_output_delay_length_minus1;
	unsigned int time_offset_length;
};

struct h264_vui_param {
	bool aspect_ratio_info_present_flag;
	unsigned int aspect_ratio_idc;
	unsigned int sar_w;
	unsigned int sar_h;
	bool overscan_info_present_flag;
	bool overscan_appropriate_flag;
	bool video_signal_type_present_flag;
	unsigned int video_format;
	bool video_full_range_flag;
	bool colour_description_present_flag;
	unsigned int colour_primaries;
	unsigned int trans_characteristics;
	unsigned int matrix_coefficients;
	unsigned int chroma_loc_info_present_flag;
	bool chroma_sample_loc_type_top_field;
	unsigned int chroma_sample_loc_type_bottom_field;
	bool timing_info_present_flag;
	unsigned int num_units_in_tick;
	unsigned int time_scale;
	bool fixed_frame_rate_flag;
	bool nal_hrd_parameters_present_flag;
	struct h264_hrd_param nal_hrd_parameters;
	unsigned int vcl_hrd_parameters_present_flag;
	struct h264_hrd_param vcl_hrd_parameters;

	bool low_delay_hrd_flag;
	bool pic_struct_present_flag;
	bool bitstream_restriction_flag;
	bool mv_over_pic_boundaries_flag;
	unsigned int max_bytes_per_pic_denom;
	unsigned int max_bits_per_mb_denom;
	unsigned int log2_max_mv_length_horizontal;
	unsigned int log2_max_mv_length_vertical;
	unsigned int num_reorder_frames;
	unsigned int max_dec_frame_buffering;
};

struct scaling_info {
	bool sm_present_flag;
	bool sl_present_flag[8];
	bool use_sm4x4_flag[6];
	bool use_sm8x8_flag[6];
	bool padding[11];
	unsigned char scaling_list4x4[6][16];
	unsigned char scaling_list8x8[2][64];
};

struct sps_data {
	bool sps_valid_flag;
	unsigned int profile_idc;
	bool constrained_set_flag[5];
	unsigned int level_idc;
	unsigned int seq_parameter_set_id;
	unsigned int chroma_fmt_idc;
	bool res_color_trans_flag;
	unsigned int bit_depth_luma_minus8;
	unsigned int bit_depth_chroma_minus8;
	bool qpprime_y_zero_trans_bypass_flag;

	struct scaling_info si;

	unsigned int log2_max_frame_num_minus4;
	unsigned int max_frame_num;
	unsigned int pic_order_cnt_type;
	unsigned int log2_max_po_cnt_lsb_m4;
	bool delta_pic_order_always_zero_flag;
	int offset_for_non_ref_pic;
	int ofst_for_top_to_bottom_fld;
	unsigned int num_ref_frms_in_po_cnt_cycle;
	int offset_for_ref_frame[MAX_REF_FRAMES_IN_PIC_ORDER_CNT_CYCLE];
	unsigned int num_ref_frames;

	bool gaps_in_frame_num_value_allowed_flag;
	unsigned int pic_w_in_mbs_m1;
	unsigned int pic_h_in_map_units_m1;
	bool frame_mbs_only_flag;
	bool mb_adapt_frame_fld_flag;
	bool direct_8x8_inference_flag;

	bool frame_cropping_flag;
	unsigned int frame_cropping_rect_left_offset;
	unsigned int frame_cropping_rect_right_offset;
	unsigned int frame_cropping_rect_top_offset;
	unsigned int frame_cropping_rect_bottom_offset;
	unsigned int crop_unit_x;
	unsigned int crop_unit_y;
	bool vui_parameters_present_flag;

	struct h264_vui_param vui;
};

struct pps_data {
	bool pps_valid_flag;
	bool entropy_coding_mode_flag;
	bool bot_fld_pic_order_in_frame_present_flag;
	bool slice_group_chg_dir_flag;
	bool deblocking_filter_control_present_flag;
	bool constrained_intra_pred_flag;
	bool redundant_pic_cnt_present_flag;
	bool reserved;
	unsigned int pic_parameter_set_id;
	unsigned int seq_parameter_set_id;
	unsigned int num_slice_groups_minus1;
	unsigned int slice_group_map_type;
	unsigned int run_length_minus1[MAX_SLICE_GROUPS_MINUS1];
	unsigned int top_left[MAX_SLICE_GROUPS_MINUS1];
	unsigned int bottom_right[MAX_SLICE_GROUPS_MINUS1];
	unsigned int slice_group_change_rate_minus1;
	unsigned int transform_8x8_mode_flag;
	unsigned int pic_size_in_map_units_m1;
	unsigned int num_ref_idx_l0_active_m1;
	unsigned int num_ref_idx_l1_active_m1;
	unsigned int weighted_pred_flag;
	unsigned int weighted_bipred_idc;
	int pic_init_qp_minus26;
	int pic_init_qs_minus26;
	int chroma_qp_idx_ofst;
	int second_chroma_qp_index_offset;
	struct scaling_info si;
};

struct slice_header {
	unsigned int first_mb_in_slice;
	unsigned int slice_type;
	unsigned int pic_parameter_set_id;
	unsigned int colour_plane_id;
	unsigned int frame_num;
	unsigned int fld_pic_flag;
	unsigned int bot_fld_flag;

	unsigned int idr_pic_id;
	int pic_order_cnt_lsb;
	int delta_po_cnt_bot;
	int delta_po_cnt[2];
	unsigned int redundant_pic_cnt;
	unsigned int direct_spatial_mv_pred_flag;
	unsigned int num_ref_idx_active_over_flag;
	unsigned int num_ref_idx_l0_active_m1;
	unsigned int num_ref_idx_l1_active_m1;

	unsigned int ref_pic_list_reordering_flag_l0;
	unsigned int ref_pic_list_reordering_flag_l1;
	unsigned int reordering_of_pic_nums_idc;
	unsigned int abs_diff_pic_num_minus1;
	unsigned int long_term_pic_num;

	unsigned int cabac_init_idc;
	int slice_qp_delta;

	unsigned int no_output_of_prior_pics_flag;
	unsigned int lt_reference_flag;
	unsigned int adapt_ref_pic_mm_flag;
	unsigned int mm_ctrl_op[32];
	unsigned int diff_of_pic_nums_m1;
	unsigned int lt_frame_idx;
	unsigned int max_lt_frame_idx_p1;

	unsigned int sp_for_switch_flag;
	int slice_qs_delta;
	unsigned int disable_deblocking_filter_idc;
	int slice_alpha_c0_offset_div2;
	int slice_beta_offset_div2;
	int slice_group_change_cycle;
	unsigned int mmco5;
	int pic_order_cnt_msb;
	unsigned int padding[10];  /* for 64 bytes alignment */
};

enum dpb_status {
	DPB_ST_EMPTY		= 0,
	DPB_ST_READY		= 1,
	DPB_ST_DECODING		= 2,
	DPB_ST_DECODED		= 3,
	DPB_ST_OUTPUTTED	= 4,
	DPB_ST_FLD_DECODED	= 5,
	DPB_ST_DEC_REF		= 6,
	DPB_ST_FLD_DEC_REF	= 7,
	DPB_ST_OUT_REF		= 8,
};

struct last_info {
	bool mmco5;
	unsigned char pic_st;
	unsigned char sps_id;
	unsigned char sps_level;
	int poc;
	int t_poc;
	int b_poc;
	int ref_free_poc;
	int ref_poc;
	int ref_t_poc;
	int ref_b_poc;
	int ref_poc_msb;
	int ref_poc_lsb;
	int frame_num_offset;
	unsigned int frame_num;
	unsigned int pic_w;
	unsigned int pic_h;
};

enum ref_type {
	NREF_PIC		= 0,
	SREF_PIC		= 1,
	LREF_PIC		= 2,
};

struct fbuf_info {
	unsigned int idx;
	bool non_existing;
	enum dpb_status status;
	unsigned char fbuf_status;

	enum ref_type ref_type;
	enum ref_type t_ref_type;
	enum ref_type b_ref_type;

	unsigned char fbm_fb_id;
	unsigned int frame_num;
	int frame_num_wrap;

	int pic_num;
	int t_pic_num;
	int b_pic_num;
	int lt_pic_num;
	int t_lt_pic_num;
	int b_lt_pic_num;

	unsigned int y_sa;
	unsigned int c_addr_offset;
	unsigned long y_start_va;
	unsigned int mv_sa;

	int poc;
	int t_poc;
	int b_poc;
	unsigned int t_para;
	unsigned int b_para;

	unsigned int lt_frame_idx;
	unsigned int t_lt_frame_idx;
	unsigned int b_lt_frame_idx;
	unsigned char pic_st;

	unsigned int w;
	unsigned int h;
	unsigned int dram_pic_sz;
	unsigned int dram_pic_area;
};

struct ref_pic_list {
	unsigned int  ref_pic_cnt;
	unsigned char   pic_type[H264_MAX_PL_NUM];
	unsigned char   ref_type[H264_MAX_PL_NUM];
	unsigned int  fbuf_idx[H264_MAX_PL_NUM];
};

struct p_ref_prm {
	unsigned int fb_idx;
	unsigned int fbi;
	unsigned int list_idx;
	unsigned int fb_y_sa;
	unsigned int fb_c_addr_offset;
	unsigned int fb_mv_sa;
	int t_poc;
	int b_poc;
	unsigned int t_para;
	unsigned int b_para;
	int t_lt_pic_num;
	int b_lt_pic_num;
	int lt_pic_num;
	int pic_num;
	int t_pic_num;
	int b_pic_num;
	unsigned char pic_st;
};

struct poc_prm {
	unsigned char pic_st;
	bool is_frm_pic;
	int poc;
	int t_poc;
	int b_poc;
};

struct b_ref_prm {
	unsigned int fb_idx;
	unsigned int fbi;
	unsigned int list_idx;
	unsigned int fb_y_sa;
	unsigned int fb_c_addr_offset;
	unsigned int fb_mv_sa;
	int t_poc;
	int b_poc;
	unsigned int t_para;
	unsigned int b_para;
	int t_lt_pic_num;
	int b_lt_pic_num;
	int lt_pic_num;
	int pic_num;
	int t_pic_num;
	int b_pic_num;
	unsigned char fb_idx1;
	unsigned int list_idx1;
	unsigned int fb_y_sa1;
	unsigned int fb_c_addr_offset1;
	unsigned int fb_mv_sa1;
	int lt_pic_num1;
	int pic_num1;
	int t_poc1;
	int b_poc1;
	unsigned int t_para1;
	unsigned int b_para1;
	unsigned char pic_st;
	unsigned char pic_st1;

};

struct pic_info {
	unsigned int pic_type;
	unsigned int w;
	unsigned int h;
	unsigned int crop_w;
	unsigned int crop_h;
	unsigned int alloc_w;
	unsigned int alloc_h;
	unsigned int last_pic_w;
	unsigned int last_pic_h;
};

struct reg {
	void __iomem *sys;
	void __iomem *misc;
	void __iomem *ld;
	void __iomem *top;
	void __iomem *cm;
	void __iomem *ad;
	void __iomem *av;
	void __iomem *pp;
};

struct dec_prm {
	unsigned char nal_ref_idc;
	unsigned char nal_type;
	unsigned char prev_nal_type;

	unsigned char pic_st;
	unsigned char pic_type;
	unsigned char curr_fld;
	unsigned char dec_fb_idx;
	unsigned char addr_swap_mode;
	unsigned int pic_bw;
	unsigned int pic_w;
	unsigned int pic_h;

	bool is_idr_pic;
	bool is_rec_point;
	bool is_frm_pic;
	unsigned int max_lt_frame_idx;
	unsigned char max_fb_num;
	int frm_num_offset;
	bool usr_sm_present_flag;
	bool usr_sl_present_flag[8];

	struct sps_data **pp_sps;
	struct pps_data **pp_pps;

	void *inst;

	struct sps_data *sps;
	struct pps_data *pps;
	struct slice_header *hdr;
	struct last_info last;
	struct fbuf_info *cur_fbi;
	struct reg hw_base;

	unsigned int dec_flag;
	unsigned int dec_frame_cnt;

	unsigned int crc[8];
	unsigned int crc_sec_fld[8];

	bool is_reduce_mvbuf;
	unsigned int ld_wrapper_wrok;
	unsigned int pp_wrapper_wrok;

	unsigned int last_nal_ref_idc;
	unsigned int last_nal_type;
	unsigned int last_pps_id;
	unsigned int last_pic_num;
	bool last_fld_pic_flag;
	bool last_bfld_flag;
	unsigned int last_idr_pic_id;
	int last_pic_order_cnt_lsb;
	int last_dpoc_b;
	int last_dpoc_0;
	int last_dpoc_1;
	unsigned int last_first_mb_num;

	bool new_pic_flag;
	struct vdec_fb *last_dec_ok_fb;
	unsigned int err_input_cnt;

	unsigned int mv_min_buf_addr;
	unsigned int mv_max_buf_addr;
	unsigned int mv_buf_sz;

	bool fixed_max_buf;
	bool res_chg_big;
};
#endif
