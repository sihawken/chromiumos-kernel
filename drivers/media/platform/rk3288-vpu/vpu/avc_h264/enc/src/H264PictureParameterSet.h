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
--  Abstract  :
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

#ifndef __H264_PICTURE_PARAMETER_SET_H__
#define __H264_PICTURE_PARAMETER_SET_H__

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "../../dec/include/basetype.h"
#include "../include/enccommon.h"
#include "H264PutBits.h"

/*----------------------------------------------------------------------------
    2. _external compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. _module defines
-----------------------------------------------------------------------------*/
struct pps_s {
	enum true_e byte_stream;
	s32 pic_parameter_set_id;
	s32 seq_parameter_set_id;
	enum true_e entropy_coding_mode;
	enum true_e pic_order_present;
	s32 num_slice_groups_minus1;
	s32 num_ref_idxL0_active_minus1;
	s32 num_ref_idx_l1_active_minus1;
	enum true_e weighted_pred;
	s32 weighted_bipred_idc;
	s32 pic_init_qp_minus26;
	s32 pic_init_qs_minus26;
	s32 chroma_qp_index_offset;
	enum true_e deblocking_filter_control_present;
	enum true_e const_intra_pred;
	enum true_e redundant_pic_cnt_present;
	enum true_e transform8x8_mode;
};

/*----------------------------------------------------------------------------
    4. function prototypes
-----------------------------------------------------------------------------*/
void _h264_pic_parameter_set_init(struct pps_s *pps);
void _h264_pic_parameter_set(struct stream_s *stream, struct pps_s *pps);

#endif
