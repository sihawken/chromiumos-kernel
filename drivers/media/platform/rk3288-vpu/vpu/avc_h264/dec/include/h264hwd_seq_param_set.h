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
-    Table of contents
-
-    1. Include headers
-    2. Module defines
-    3. Data types
-    4. Function prototypes
-
-----------------------------------------------------------------------------*/

#ifndef H264HWD_SEQ_PARAM_SET_H
#define H264HWD_SEQ_PARAM_SET_H

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include "basetype.h"

#include "h264hwd_cfg.h"
#include "h264hwd_stream.h"
#include "h264hwd_vui.h"

/*----------------------------------------------------------------------------
    2. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    3. Data types
-----------------------------------------------------------------------------*/

/* structure to store sequence parameter set information decoded from the
 * stream */
struct seq_param_set_t {
	u32 profile_idc;
	u32 level_idc;
	u8 constrained_set0_flag;
	u8 constrained_set1_flag;
	u8 constrained_set2_flag;
	u8 constrained_set3_flag;
	u32 seq_parameter_set_id;
	u32 max_frame_num;
	u32 pic_order_cnt_type;
	u32 max_pic_order_cnt_lsb;
	u32 delta_pic_order_always_zero_flag;
	s32 offset_for_non_ref_pic;
	s32 offset_for_top_to_bottom_field;
	u32 num_ref_frames_in_pic_order_cnt_cycle;
	s32 offset_for_ref_frame[32];
	u32 num_ref_frames;
	u32 gaps_in_frame_num_value_allowed_flag;
	u32 pic_width_in_mbs;
	u32 pic_height_in_mbs;
	u32 frame_cropping_flag;
	u32 frame_crop_left_offset;
	u32 frame_crop_right_offset;
	u32 frame_crop_top_offset;
	u32 frame_crop_bottom_offset;
	u32 vui_parameters_present_flag;
	struct vui_parameters_t *vui_parameters;
	u32 max_dpb_size;
	u32 frm_mbs_only_flag;
	u32 mb_adaptive_frame_field_flag;
	u32 direct8x8_inference_flag;
	u32 chroma_format_idc;
	u32 mono_chrome;
	u32 scaling_matrix_present_flag;
	u32 scaling_list_present[8];
	u32 use_default_scaling[8];
	u8 scaling_list[8][64];

	/* mvc extension */
	struct {
		u32 num_views;
		u32 view_id[MAX_NUM_VIEWS];
	} mvc;
};

/*----------------------------------------------------------------------------
    4. Function prototypes
-----------------------------------------------------------------------------*/

u32 h264bsd_decode_seq_param_set(struct strm_data_t *p_strm_data,
				 struct seq_param_set_t *p_seq_param_set,
				 u32 mvc_flag);

u32 h264bsd_compare_seq_param_sets(struct seq_param_set_t *p_sps1,
				   struct seq_param_set_t *p_sps2);

void _fallback_scaling(u8 scaling_list[][64], u32 idx);

void _scaling_list(u8 scaling_list[][64],
	struct strm_data_t *p_strm_data, u32 idx);
#endif				/* #ifdef H264HWD_SEQ_PARAM_SET_H */
