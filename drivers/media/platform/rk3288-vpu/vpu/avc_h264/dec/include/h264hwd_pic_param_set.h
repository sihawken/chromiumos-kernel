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

    Table of contents

    1. Include headers
    2. Module defines
    3. Data types
    4. Function prototypes

-----------------------------------------------------------------------------*/

#ifndef H264HWD_PIC_PARAM_SET_H
#define H264HWD_PIC_PARAM_SET_H

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include "basetype.h"

#include "h264hwd_stream.h"

/*----------------------------------------------------------------------------
    2. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    3. Data types
-----------------------------------------------------------------------------*/

/* data structure to store PPS information decoded from the stream */
struct pic_param_set_t {
	u32 pic_parameter_set_id;
	u32 seq_parameter_set_id;
	u32 pic_order_present_flag;
	u32 num_slice_groups;
	u32 slice_group_map_type;
	u32 run_length[256];
	u32 top_left[256];
	u32 bottom_right[256];
	u32 slice_group_change_direction_flag;
	u32 slice_group_change_rate;
	u32 pic_size_in_map_units;
	u32 slice_group_id[256];
	u32 num_ref_idx_l0_active;
	u32 num_ref_idx_l1_active;
	u32 pic_init_qp;
	s32 chroma_qp_index_offset;
	s32 chroma_qp_index_offset2;
	u32 deblocking_filter_control_present_flag;
	u32 constrained_intra_pred_flag;
	u32 redundant_pic_cnt_present_flag;
	u32 entropy_coding_mode_flag;
	u32 weighted_pred_flag;
	u32 weighted_bi_pred_idc;
	u32 transform8x8_flag;
	u32 scaling_matrix_present_flag;
	u32 scaling_list_present[8];
	u32 use_default_scaling[8];
	u8 scaling_list[8][64];
};

/*----------------------------------------------------------------------------
    4. Function prototypes
-----------------------------------------------------------------------------*/

u32 h264bsd_decode_pic_param_set(struct strm_data_t *p_strm_data,
				 struct pic_param_set_t *p_pic_param_set);

#endif				/* #ifdef H264HWD_PIC_PARAM_SET_H */
