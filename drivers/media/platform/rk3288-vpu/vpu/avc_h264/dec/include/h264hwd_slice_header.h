/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2006 ROCKCHIP PRODUCTS OY                --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 The entire notice above must be reproduced                --
--                  on all copies and should not be removed.                 --
--                                                                           --
------------------------------------------------------------------------------
--
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
-
-  Table of contents
-
-  1. Include headers
-  2. Module defines
-  3. Data types
-  4. Function prototypes
-
----------------------------------------------------------------------------*/

#ifndef H264HWD_SLICE_HEADER_H
#define H264HWD_SLICE_HEADER_H

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include "basetype.h"

#include "h264hwd_stream.h"
#include "h264hwd_cfg.h"
#include "h264hwd_seq_param_set.h"
#include "h264hwd_pic_param_set.h"
#include "h264hwd_nal_unit.h"

/*----------------------------------------------------------------------------
    2. Module defines
-----------------------------------------------------------------------------*/

enum {
	P_SLICE = 0,
	B_SLICE = 1,
	I_SLICE = 2
};

enum {
	NO_LONG_TERM_FRAME_INDICES = 0xFFFF
};

/* macro to determine if slice is an inter slice, sliceTypes 0 and 5 */
#define IS_P_SLICE(slice_type) (((slice_type) == P_SLICE) || \
				((slice_type) == P_SLICE + 5))

/* macro to determine if slice is an intra slice, sliceTypes 2 and 7 */
#define IS_I_SLICE(slice_type) (((slice_type) == I_SLICE) || \
				((slice_type) == I_SLICE + 5))

#define IS_B_SLICE(slice_type) (((slice_type) == B_SLICE) || \
				((slice_type) == B_SLICE + 5))

/*----------------------------------------------------------------------------
    3. Data types
-----------------------------------------------------------------------------*/

/* structure to store data of one reference picture list reordering operation*/
struct ref_pic_list_reordering_operation {
	u32 reordering_of_pic_nums_idc;
	u32 abs_diff_pic_num;
	u32 long_term_pic_num;
	u32 abs_diff_view_idx;
};

/* structure to store reference picture list reordering operations */
struct ref_pic_list_reordering_t {
	u32 ref_pic_list_reordering_flagL0;
	struct ref_pic_list_reordering_operation command[MAX_NUM_REF_PICS + 1];
};

/* structure to store data of one DPB memory management control operation */
struct memory_management_operation_t {
	u32 memory_management_control_operation;
	u32 difference_of_pic_nums;
	u32 long_term_pic_num;
	u32 long_term_frame_idx;
	u32 max_long_term_frame_idx;
};

/* worst case scenario: all MAX_NUM_REF_PICS pictures in the buffer are
 *short term pictures, each one of them is first marked as long term
 *reference picture which is then marked as unused for reference.
 *Additionally, max long-term frame index is set and current picture is
 *marked as long term reference picture. Last position reserved for
 *end memory_management_control_operation command */
#define MAX_NUM_MMC_OPERATIONS (2*MAX_NUM_REF_PICS+2+1)

/* structure to store decoded reference picture marking data */
struct dec_ref_pic_marking_t {
	u32 strm_len;
	u32 no_output_of_prior_pics_flag;
	u32 long_term_reference_flag;
	u32 adaptive_ref_pic_marking_mode_flag;
	struct memory_management_operation_t operation[MAX_NUM_MMC_OPERATIONS];
};

/* structure to store slice header data decoded from the stream */
struct slice_header_t {
	u32 first_mb_in_slice;
	u32 slice_type;
	u32 pic_parameter_set_id;
	u32 frame_num;
	u32 idr_pic_id;
	u32 poc_length;
	u32 poc_length_hw;
	u32 pic_order_cnt_lsb;
	s32 delta_pic_order_cnt_bottom;
	s32 delta_pic_order_cnt[2];
	u32 redundant_pic_cnt;
	u32 num_ref_idx_active_override_flag;
	u32 num_ref_idx_l0_active;
	u32 num_ref_idx_l1_active;
	s32 slice_qp_delta;
	u32 disable_deblocking_filter_idc;
	s32 slice_alpha_c0_offset;
	s32 slice_beta_offset;
	u32 slice_group_change_cycle;
	struct ref_pic_list_reordering_t ref_pic_list_reordering;
	struct ref_pic_list_reordering_t ref_pic_list_reorderingL1;
	struct dec_ref_pic_marking_t dec_ref_pic_marking;
	u32 cabac_init_idc;
	u32 field_pic_flag;
	u32 bottom_field_flag;
	u32 direct_spatial_mv_pred_flag;
};

/*----------------------------------------------------------------------------
    4. Function prototypes
-----------------------------------------------------------------------------*/

u32 h264bsd_decode_slice_header
		(struct strm_data_t *p_strm_data,
		 struct slice_header_t *p_slice_header,
		 struct seq_param_set_t *p_seq_param_set,
		 struct pic_param_set_t *p_pic_param_set,
		 struct nal_unit_t *p_nal_unit, u32 num_ref_frames);

u32 h264bsd_check_pps_id(struct strm_data_t *p_strm_data, u32 *pps_id);

u32 h264bsd_check_frame_num(struct strm_data_t *p_strm_data,
			    u32 max_frame_num, u32 *frame_num);

u32 h264bsd_check_idr_pic_id(struct strm_data_t *p_strm_data,
			     u32 max_frame_num,
			     enum nal_unit_type_e nal_unit_type,
			     u32 field_pic_flag, u32 *idr_pic_id);

u32 h264bsd_check_pic_order_cnt_lsb(struct strm_data_t *p_strm_data,
				    struct seq_param_set_t *p_seq_param_set,
				    enum nal_unit_type_e nal_unit_type,
				    u32 *pic_order_cnt_lsb);

u32 h264bsd_check_delta_pic_order_cnt_bottom
		(struct strm_data_t *p_strm_data,
		 struct seq_param_set_t *p_seq_param_set,
		 enum nal_unit_type_e nal_unit_type,
		 s32 *delta_pic_order_cnt_bottom);

u32 h264bsd_check_delta_pic_order_cnt(struct strm_data_t *p_strm_data,
				      struct seq_param_set_t *p_seq_param_set,
				      enum nal_unit_type_e nal_unit_type,
				      u32 pic_order_present_flag,
				      s32 *delta_pic_order_cnt);

u32 h264bsd_check_redundant_pic_cnt
		(const struct strm_data_t *p_strm_data,
		 const struct seq_param_set_t *p_seq_param_set,
		 const struct pic_param_set_t *p_pic_param_set,
		 enum nal_unit_type_e nal_unit_type,
		 u32 *redundant_pic_cnt);

u32 h264bsd_check_prior_pics_flag(u32 *no_output_of_prior_pics_flag,
	const struct strm_data_t *p_strm_data,
	const struct seq_param_set_t *p_seq_param_set,
	const struct pic_param_set_t *p_pic_param_set,
	enum nal_unit_type_e nal_unit_type);

u32 h264bsd_field_pic_flag(struct strm_data_t *p_strm_data,
			   u32 max_frame_num,
			   enum nal_unit_type_e nal_unit_type,
			   u32 field_pic_flag_present, u32 *field_pic_flag);

u32 h264bsd_bottom_field_flag(struct strm_data_t *p_strm_data,
			      u32 max_frame_num,
			      enum nal_unit_type_e nal_unit_type,
			      u32 field_pic_flag, u32 *bottom_field_flag);

u32 h264bsd_is_opposite_field_pic(struct slice_header_t *p_slice_curr,
				  struct slice_header_t *p_slice_prev,
				  u32 *second_field, u32 prev_ref_frame_num,
				  u32 new_picture);

u32 h264bsd_check_field_pic_flag(struct strm_data_t *p_strm_data,
				 u32 max_frame_num,
				 enum nal_unit_type_e nal_unit_type,
				 u32 field_pic_flag_present,
				 u32 *field_pic_flag);

u32 h264bsd_check_bottom_field_flag(struct strm_data_t *p_strm_data,
				    u32 max_frame_num,
				    enum nal_unit_type_e nal_unit_type,
				    u32 field_pic_flag,
				    u32 *bottom_field_flag);

u32 h264bsd_check_first_mb_in_slice(struct strm_data_t *p_strm_data,
				    enum nal_unit_type_e nal_unit_type,
				    u32 *first_mb_in_slice);

void ff_h264_decode_init_vlc(void);

u32 _dec_ref_pic_marking(struct strm_data_t *p_strm_data,
			 struct dec_ref_pic_marking_t *p_dec_ref_pic_marking,
			 u32 idr_pic_flag, u32 num_ref_frames);

u32 _num_slice_group_change_cycle_bits(u32 pic_size_in_mbs,
	u32 slice_group_change_rate);

u32 _pred_weight_table(struct strm_data_t *, struct slice_header_t *,
	u32 mono_chrome);

u32 _ref_pic_list_reordering(struct strm_data_t *,
	struct ref_pic_list_reordering_t *, u32, u32, u32);

#endif				/* #ifdef H264HWD_SLICE_HEADER_H */
