/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2013 ROCKCHIP PRODUCTS OY                 --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 The entire notice above must be reproduced                --
--                  on all copies and should not be removed.                 --
--                                                                           --
------------------------------------------------------------------------------
--
--  Abstract  : Picture Parameter Set handling
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "../include/H264PictureParameterSet.h"
#include "../include/H264NalUnit.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. Local function prototypes
-----------------------------------------------------------------------------*/

void _h264_pic_parameter_set_init(struct pps_s *pps)
{
	pps->byte_stream = ENCHW_YES;
	pps->pic_parameter_set_id = 0;
	pps->seq_parameter_set_id = 0;
	pps->entropy_coding_mode = ENCHW_NO;
	pps->pic_order_present = ENCHW_NO;
	pps->num_slice_groups_minus1 = 0;
	pps->num_ref_idxL0_active_minus1 = 0;
	pps->num_ref_idx_l1_active_minus1 = 0;
	pps->weighted_pred = ENCHW_NO;
	pps->weighted_bipred_idc = 0;
	pps->pic_init_qp_minus26 = 0;
	pps->pic_init_qs_minus26 = 0;
	pps->chroma_qp_index_offset = 2;
	pps->deblocking_filter_control_present = ENCHW_YES;
	pps->const_intra_pred = ENCHW_NO;
	pps->redundant_pic_cnt_present = ENCHW_NO;
	pps->transform8x8_mode = ENCHW_NO;

	return;
}

void _h264_pic_parameter_set(struct stream_s *stream, struct pps_s *pps)
{
	/* _nal unit sytax */
	_h264_nal_unit_hdr(stream, 1, PPSET, pps->byte_stream);

	_h264_exp_golomb_unsigned(stream, pps->pic_parameter_set_id);
	COMMENT("pic_parameter_set_id");

	_h264_exp_golomb_unsigned(stream, pps->pic_parameter_set_id);
	COMMENT("seq_parameter_set_id");

	_h264_nal_bits(stream, (s32)pps->entropy_coding_mode, 1);
	COMMENT("entropy_coding_mode_flag");

	_h264_nal_bits(stream, (s32)pps->pic_order_present, 1);
	COMMENT("pic_order_present_flag");

	_h264_exp_golomb_unsigned(stream, pps->num_slice_groups_minus1);
	COMMENT("num_slice_groups_minus1");

	/* if( num_slice_groups_minus1 > 0 ) etc... not implementet yet */

	_h264_exp_golomb_unsigned(stream, pps->num_ref_idxL0_active_minus1);
	COMMENT("num_ref_idx_l0_active_minus1");

	_h264_exp_golomb_unsigned(stream, pps->num_ref_idx_l1_active_minus1);
	COMMENT("num_ref_idx_l1_active_minus1");

	_h264_nal_bits(stream, (s32)pps->weighted_pred, 1);
	COMMENT("weighted_pred_flag");

	_h264_nal_bits(stream, pps->weighted_bipred_idc, 2);
	COMMENT("weighted_bipred_idc");

	_h264_exp_golomb_signed(stream, pps->pic_init_qp_minus26);
	COMMENT("pic_init_qp_minus26");

	_h264_exp_golomb_signed(stream, pps->pic_init_qs_minus26);
	COMMENT("pic_init_qs_minus26");

	_h264_exp_golomb_signed(stream, pps->chroma_qp_index_offset);
	COMMENT("chroma_qp_index_offset");

	_h264_nal_bits(stream, (s32)pps->deblocking_filter_control_present, 1);
	COMMENT("deblocking_filter_control_present_flag");

	_h264_nal_bits(stream, (s32)pps->const_intra_pred, 1);
	COMMENT("constrained_intra_pred_flag");

	_h264_nal_bits(stream, (s32)pps->redundant_pic_cnt_present, 1);
	COMMENT("redundant_pic_cnt_present_flag");

	if (pps->transform8x8_mode == ENCHW_YES) {
		_h264_nal_bits(stream, pps->transform8x8_mode, 1);
		COMMENT("transform_8x8_mode_flag");

		_h264_nal_bits(stream, 0, 1);
		COMMENT("pic_scaling_matrix_present_flag");

		_h264_exp_golomb_signed(stream, pps->chroma_qp_index_offset);
		COMMENT("second_chroma_qp_index_offset");
	}

	_h264_nal_unit_trailin_bits(stream, pps->byte_stream);

	return;
}
