/*-----------------------------------------------------------------------------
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
-------------------------------------------------------------------------------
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
-     1. Include headers
-     2. External compiler flags
-     3. Module defines
-     4. Local function prototypes
-     5. Functions
-	  h264bsdDecodeSliceHeader
-	  NumSliceGroupChangeCycleBits
-	  RefPicListReordering
-	  DecRefPicMarking
-	  CheckPpsId
-	  CheckFrameNum
-	  CheckIdrPicId
-	  CheckPicOrderCntLsb
-	  CheckDeltaPicOrderCntBottom
-	  CheckDeltaPicOrderCnt
-	  CheckRedundantPicCnt
-
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include <linux/printk.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>

#include "../include/h264hwd_slice_header.h"
#include "../include/h264hwd_util.h"
#include "../include/h264hwd_vlc.h"
#include "../include/h264hwd_nal_unit.h"
#include "../include/h264hwd_dpb.h"
#include "../include/dwl.h"
#include "../include/h264hwd_cavlc.h"
/*#include "stdlib.h"*/

#define ALOGE printk
#define ALOGV printk

#define		DEBUG_PRINT_BITS_H		printk	/*ALOGE//printf*/
/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
-
-  _function name: h264bsd_decode_slice_header
-
-      _functional description:
-          _decode slice header data from the stream.
-
-      _inputs:
-          p_strm_data       pointer to stream data structure
-          p_seq_param_set    pointer to active sequence parameter set
-          p_pic_param_set    pointer to active picture parameter set
-          p_nal_unit        pointer to current NAL unit structure
-
-      _outputs:
-          p_slice_header    decoded data is stored here
-
-      _returns:
-          ROCKCHIP_OK       success
-          ROCKCHIP_NOK      invalid stream data or end of stream
-
-----------------------------------------------------------------------------*/

u32 h264bsd_decode_slice_header(struct strm_data_t *p_strm_data,
	struct slice_header_t *p_slice_header,
	struct seq_param_set_t *p_seq_param_set,
	struct pic_param_set_t *p_pic_param_set,
	struct nal_unit_t *p_nal_unit, u32 num_ref_frames)
{
	u32 tmp, i, value;
	s32 itmp;
	u32 pic_size_in_mbs;
	u32 strm_pos;
	u32 cavlc_decode = 0;

	ASSERT(p_strm_data);
	ASSERT(p_slice_header);
	ASSERT(p_seq_param_set);
	ASSERT(p_pic_param_set);
	ASSERT(p_nal_unit->nal_unit_type == NAL_CODED_SLICE ||
	       p_nal_unit->nal_unit_type == NAL_CODED_SLICE_IDR ||
	       p_nal_unit->nal_unit_type == NAL_CODED_SLICE_EXT);

#if 1
	if (p_strm_data->strm_buff_size < 1024 * 4 &&
	    !p_pic_param_set->entropy_coding_mode_flag &&
	    (p_seq_param_set->pic_width_in_mbs *
		p_seq_param_set->pic_height_in_mbs > 8192)) {
		struct slice_header_t *slicehd_cavlc;
		int skip_run_tmp[24] = { 0 };
		int skip_run_num = 0;
		int frame_last_mb = 0;
		int is_last_mb = 0;
#define MAX_NNZ_SIZE (1024*8)
		u8 *non_zero_count = vmalloc(MAX_NNZ_SIZE);

		slicehd_cavlc = kzalloc(sizeof(struct slice_header_t),
					GFP_KERNEL);
		if (slicehd_cavlc == NULL) {
			VPU_DRV_ERR("allocate failed\n");
			return ROCKCHIP_NOK;
		}

		if (NULL != non_zero_count) {
			tmp =
			    h264bsd_decode_cavlc(p_strm_data, p_seq_param_set,
						 p_pic_param_set,
						 slicehd_cavlc, p_nal_unit,
						 num_ref_frames, skip_run_tmp,
						 non_zero_count, &skip_run_num,
						 &frame_last_mb);
			DEBUG_PRINT_BITS_H("skip_run_num=%d, frame_last_mb=%d",
					   skip_run_num, frame_last_mb);
			for (i = 0; i < skip_run_num; i++) {
				DEBUG_PRINT_BITS_H("mb_skip_run=%d",
						   skip_run_tmp[i * 3 + 0]);
				DEBUG_PRINT_BITS_H("start_bit_offset=%d",
						   skip_run_tmp[i * 3 + 1]);
				DEBUG_PRINT_BITS_H("aft_bit_offset=%d",
						   skip_run_tmp[i * 3 + 2]);
			}
			vfree(non_zero_count);
			non_zero_count = NULL;
		}
		/*ALOGE("h264bsd_decode_mb_cavlc tmp=%d", tmp);*/
		if (skip_run_num) {
			u8 strm[8 * 32];
			int strmbitlen[8];	/*creat stream len*/
			int mb_skip_run = 0;	/*skip run value*/
			int start_bit_offset = 0;
			/*bit offset start skip run*/
			int aft_bit_offset = 0;	/*bit offset after skip run*/

			int num_refidx0;
			/* = _slicehead_cavlc.num_ref_idx_l0_active;*/
			int num_refidx1;
			/* = _slicehead_cavlc.num_ref_idx_l1_active;*/
			int mbtype =
			    IS_B_SLICE(slicehd_cavlc->slice_type) ? 3 : 0;
			int mvdxL0 = 0;
			int mvdyL0 = 0;

			memset(strm, 0, sizeof(strm));
			memset(strmbitlen, 0, sizeof(strmbitlen));

			if (slicehd_cavlc->num_ref_idx_active_override_flag)
				num_refidx0 =
				    slicehd_cavlc->num_ref_idx_l0_active;
			else
				num_refidx0 =
				    p_pic_param_set->num_ref_idx_l0_active;
			if (slicehd_cavlc->num_ref_idx_active_override_flag &&
			    IS_B_SLICE(slicehd_cavlc->slice_type))
				num_refidx1 =
				    slicehd_cavlc->num_ref_idx_l1_active;
			else
				num_refidx1 =
				    p_pic_param_set->num_ref_idx_l1_active;

			for (i = 0; i < skip_run_num; i++) {
				mb_skip_run = skip_run_tmp[i * 3 + 0];
				start_bit_offset = skip_run_tmp[i * 3 + 1];
				aft_bit_offset = skip_run_tmp[i * 3 + 2];
				is_last_mb = (frame_last_mb &&
					      (i == (skip_run_num - 1)));

				if (num_refidx0 == 1 ||
				    IS_B_SLICE(slicehd_cavlc->slice_type))
					h264_cavlc_creat_stream
					(&strm[i * 32],
					 &strmbitlen[i],
					 mb_skip_run,
					 num_refidx0,
					 num_refidx1,
					 (start_bit_offset
					  & 7),
					 (aft_bit_offset
					  & 7), mbtype,
					 mvdxL0, mvdyL0,
					 is_last_mb);
				else
					h264_cavlc_creat_stream_active_not_zero
					    (&strm[i * 32], &strmbitlen[i],
					     mb_skip_run, num_refidx0,
					     num_refidx1,
					     (start_bit_offset & 7),
					     (aft_bit_offset & 7), mbtype,
					     mvdxL0, mvdyL0, is_last_mb);
				DEBUG_PRINT_BITS_H("strmbitlen[%d]=%d", i,
						   strmbitlen[i]);
			}

			h264dec_cavlc_add__stream(p_strm_data, strm, 32,
						  strmbitlen, skip_run_tmp,
						  skip_run_num);

			tmp = 0;
			for (i = 0; i < skip_run_num; i++)
				tmp += strmbitlen[i];
			cavlc_decode = (0x4567 + (tmp << 16));
		}

		kfree(slicehd_cavlc);
	}
#endif

	memset(p_slice_header, 0, sizeof(struct slice_header_t));

	pic_size_in_mbs =
	    p_seq_param_set->pic_width_in_mbs *
	    p_seq_param_set->pic_height_in_mbs;
	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	p_slice_header->first_mb_in_slice = value;
	if (value >= pic_size_in_mbs) {
		/*ERROR_PRINT("first_mb_in_slice");*/
		return ROCKCHIP_NOK;
	}

	VPU_DRV_DBG("\tfirst_mb_in_slice %4d\n", value);

	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
	VPU_DRV_DBG("slice_type %d, %d\n", tmp, value);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	p_slice_header->slice_type = value;
	/* slice type has to be either I, P or B slice. _only I slice is
	 * allowed when current NAL unit is an IDR NAL unit or num_ref_frames
	 * is 0 */
	if (!(IS_I_SLICE(p_slice_header->slice_type) ||
	      ((IS_P_SLICE(p_slice_header->slice_type) ||
		IS_B_SLICE(p_slice_header->slice_type)) &&
	       p_nal_unit->nal_unit_type != NAL_CODED_SLICE_IDR &&
	       p_seq_param_set->num_ref_frames && num_ref_frames))) {
		VPU_DRV_DBG("num_ref_frames %d, %d\n",
			    p_seq_param_set->num_ref_frames, num_ref_frames);
		return ROCKCHIP_NOK;
	}

	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	p_slice_header->pic_parameter_set_id = value;
	if (p_slice_header->pic_parameter_set_id !=
	    p_pic_param_set->pic_parameter_set_id) {
		ERR_PRINT("pic_parameter_set_id");
		return ROCKCHIP_NOK;
	}

	/* log2(max_frame_num) -> num bits to represent frame_num */
	i = 0;
	while (p_seq_param_set->max_frame_num >> i)
		i++;
	i--;

	tmp = h264bsd_get_bits(p_strm_data, i);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;
	/* removed for XXXXXXXX compliance */
	/*
	   if(IS_IDR_NAL_UNIT(p_nal_unit) && tmp != 0)
	   {
	   ERROR_PRINT("frame_num");
	   return ROCKCHIP_NOK;
	   }
	 */
	p_slice_header->frame_num = tmp;

	if (!p_seq_param_set->frm_mbs_only_flag) {
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		p_slice_header->field_pic_flag = tmp;
		if (p_slice_header->field_pic_flag) {
			tmp = h264bsd_get_bits(p_strm_data, 1);
			if (tmp == END_OF_STREAM)
				return ROCKCHIP_NOK;
			p_slice_header->bottom_field_flag = tmp;
		}
	}

	if (IS_IDR_NAL_UNIT(p_nal_unit)) {
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		p_slice_header->idr_pic_id = value;
		if (value > 65535) {
			ERR_PRINT("idr_pic_id");
			return ROCKCHIP_NOK;
		}
	}

	strm_pos = p_strm_data->strm_buff_read_bits;
	p_strm_data->emul_byte_count = 0;
	if (p_seq_param_set->pic_order_cnt_type == 0) {
		i = 0;
		while (p_seq_param_set->max_pic_order_cnt_lsb >> i)
			i++;
		i--;

		tmp = h264bsd_get_bits(p_strm_data, i);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		p_slice_header->pic_order_cnt_lsb = tmp;

		if (p_pic_param_set->pic_order_present_flag &&
		    !p_slice_header->field_pic_flag) {
			tmp =
			    h264bsd_decode_exp_golomb_signed(p_strm_data,
							     &itmp);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			p_slice_header->delta_pic_order_cnt_bottom = itmp;
		}

		/* check that pic_order_cnt for IDR picture will be
		 * zero. see decode_pic_order_cnt function to
		 * understand the logic here */
		/* removed for XXXXXXXX compliance */
		/*
		   if(IS_IDR_NAL_UNIT(p_nal_unit) &&
		   ((p_slice_header->pic_order_cnt_lsb >
		   p_seq_param_set->max_pic_order_cnt_lsb / 2) ||
		   MIN((s32) p_slice_header->pic_order_cnt_lsb,
		   (s32) p_slice_header->pic_order_cnt_lsb +
		   p_slice_header->delta_pic_order_cnt_bottom) != 0))
		   {
		   return ROCKCHIP_NOK;
		   }
		 */
	}

	if ((p_seq_param_set->pic_order_cnt_type == 1) &&
	    !p_seq_param_set->delta_pic_order_always_zero_flag) {
		tmp = h264bsd_decode_exp_golomb_signed(p_strm_data, &itmp);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		p_slice_header->delta_pic_order_cnt[0] = itmp;

		if (p_pic_param_set->pic_order_present_flag &&
		    !p_slice_header->field_pic_flag) {
			tmp =
			    h264bsd_decode_exp_golomb_signed(p_strm_data,
							     &itmp);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			p_slice_header->delta_pic_order_cnt[1] = itmp;
		}

		/* check that pic_order_cnt for IDR picture will be zero. see
		 * decode_pic_order_cnt function to understand the logic here*/
		if (IS_IDR_NAL_UNIT(p_nal_unit) &&
		    (p_slice_header->field_pic_flag ?
		     p_slice_header->bottom_field_flag ?
		     p_slice_header->delta_pic_order_cnt[0] +
		     p_seq_param_set->offset_for_top_to_bottom_field +
		     p_slice_header->delta_pic_order_cnt[1] != 0 :
		     p_slice_header->delta_pic_order_cnt[0] != 0 :
		     MIN(p_slice_header->delta_pic_order_cnt[0],
			 p_slice_header->delta_pic_order_cnt[0] +
			 p_seq_param_set->offset_for_top_to_bottom_field +
			 p_slice_header->delta_pic_order_cnt[1]) != 0)) {
			return ROCKCHIP_NOK;
		}
	}

	p_slice_header->poc_length =
	    p_strm_data->strm_buff_read_bits - strm_pos;
	p_slice_header->poc_length_hw =
	    p_strm_data->strm_buff_read_bits - strm_pos -
	    8 * p_strm_data->emul_byte_count;
	if (p_pic_param_set->redundant_pic_cnt_present_flag) {
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		p_slice_header->redundant_pic_cnt = value;
		if (value > 127) {
			ERR_PRINT("redundant_pic_cnt");
			return ROCKCHIP_NOK;
		}

		/* don't decode redundant slices */
		if (value != 0)
			DEBUG_PRINT((" REDUNDANT PICTURE SLICE\n"));
			/* return ROCKCHIP_NOK; */
	}

	if (IS_B_SLICE(p_slice_header->slice_type)) {
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		p_slice_header->direct_spatial_mv_pred_flag = tmp;
	}
	if (IS_P_SLICE(p_slice_header->slice_type) ||
	    IS_B_SLICE(p_slice_header->slice_type)) {
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		p_slice_header->num_ref_idx_active_override_flag = tmp;

		if (p_slice_header->num_ref_idx_active_override_flag) {
			tmp =
			    h264bsd_decode_exp_golomb_unsigned(p_strm_data,
							       &value);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			if (value > 31 ||
			    (p_slice_header->field_pic_flag == 0 &&
			     value > 15)) {
				ERR_PRINT("num_ref_idx_l0_active_minus1");
				return ROCKCHIP_NOK;
			}
			p_slice_header->num_ref_idx_l0_active = value + 1;

			if (IS_B_SLICE(p_slice_header->slice_type)) {
				tmp =
				    h264bsd_decode_exp_golomb_unsigned
				    (p_strm_data, &value);
				if (tmp != ROCKCHIP_OK)
					return tmp;
				if (value > 31 ||
				    (p_slice_header->field_pic_flag == 0 &&
				     value > 15)) {
					ERR_PRINT
					    ("num_ref_idx_l1_active_minus1");
					return ROCKCHIP_NOK;
				}
				p_slice_header->num_ref_idx_l1_active =
				    value + 1;
			}
		} else {
			/* set num_ref_idx_l0_active from pic param set */
			/* if value (minus1) in picture parameter
			 * set exceeds 15 and current picture is
			 * not field picture, it should have been
			 * overridden here */
			if ((p_pic_param_set->num_ref_idx_l0_active > 16 &&
			     !p_slice_header->field_pic_flag) ||
			    (IS_B_SLICE(p_slice_header->slice_type) &&
			     p_pic_param_set->num_ref_idx_l1_active > 16 &&
			     !p_slice_header->field_pic_flag)) {
				ERR_PRINT("num_ref_idx_active_override_flag");
				return ROCKCHIP_NOK;
			}
			p_slice_header->num_ref_idx_l0_active =
			    p_pic_param_set->num_ref_idx_l0_active;
			p_slice_header->num_ref_idx_l1_active =
			    p_pic_param_set->num_ref_idx_l1_active;
		}
	}

	if (!IS_I_SLICE(p_slice_header->slice_type)) {
		tmp = _ref_pic_list_reordering(p_strm_data,
					       &p_slice_header->
					       ref_pic_list_reordering,
					       p_slice_header->
					       num_ref_idx_l0_active,
					       p_slice_header->
					       field_pic_flag ? 2 *
					       p_seq_param_set->
					       max_frame_num : p_seq_param_set->
					       max_frame_num,
					       p_nal_unit->nal_unit_type ==
					       NAL_CODED_SLICE_EXT);
		if (tmp != ROCKCHIP_OK)
			return tmp;
	}
	if (IS_B_SLICE(p_slice_header->slice_type)) {
		tmp = _ref_pic_list_reordering
			(p_strm_data,
			 &p_slice_header->ref_pic_list_reorderingL1,
			 p_slice_header->
			 num_ref_idx_l1_active,
			 p_slice_header->
			 field_pic_flag ? 2 *
			 p_seq_param_set->max_frame_num :
			 p_seq_param_set->max_frame_num,
			 p_nal_unit->nal_unit_type ==
			 NAL_CODED_SLICE_EXT);
		if (tmp != ROCKCHIP_OK)
			return tmp;
	}

	if ((p_pic_param_set->weighted_pred_flag &&
	     IS_P_SLICE(p_slice_header->slice_type)) ||
	    (p_pic_param_set->weighted_bi_pred_idc == 1 &&
	     IS_B_SLICE(p_slice_header->slice_type))) {
		tmp =
		    _pred_weight_table(p_strm_data, p_slice_header,
				       p_seq_param_set->mono_chrome);
		if (tmp != ROCKCHIP_OK)
			return tmp;
	}

	if (p_nal_unit->nal_ref_idc != 0) {
		tmp =
		    _dec_ref_pic_marking(p_strm_data,
					 &p_slice_header->dec_ref_pic_marking,
					 IS_IDR_NAL_UNIT(p_nal_unit),
					 p_seq_param_set->num_ref_frames);
		if (tmp != ROCKCHIP_OK)
			return tmp;
	} else {
		p_slice_header->dec_ref_pic_marking.strm_len = 0;
	}

	if (p_pic_param_set->entropy_coding_mode_flag &&
	    !IS_I_SLICE(p_slice_header->slice_type)) {
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (value > 2 || tmp != ROCKCHIP_OK) {
			ERR_PRINT("cabac_init_idc");
			return ROCKCHIP_NOK;
		}
		p_slice_header->cabac_init_idc = value;
	}

	/* decode slice_qp_delta and check that initial QP for the
	 * slice will be on the range [0, 51] */
	tmp = h264bsd_decode_exp_golomb_signed(p_strm_data, &itmp);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	p_slice_header->slice_qp_delta = itmp;
	itmp += (s32) p_pic_param_set->pic_init_qp;
	if ((itmp < 0) || (itmp > 51)) {
		ERR_PRINT("slice_qp_delta");
		return ROCKCHIP_NOK;
	}

	if (p_pic_param_set->deblocking_filter_control_present_flag) {
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		p_slice_header->disable_deblocking_filter_idc = value;
		if (p_slice_header->disable_deblocking_filter_idc > 2) {
			ERR_PRINT("disable_deblocking_filter_idc");
			return ROCKCHIP_NOK;
		}

		if (p_slice_header->disable_deblocking_filter_idc != 1) {
			tmp =
			    h264bsd_decode_exp_golomb_signed(p_strm_data,
							     &itmp);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			if ((itmp < -6) || (itmp > 6)) {
				ERR_PRINT("slice_alpha_c0_offset_div2");
				return ROCKCHIP_NOK;
			}
			p_slice_header->slice_alpha_c0_offset = itmp/* * 2 */;

			tmp =
			    h264bsd_decode_exp_golomb_signed(p_strm_data,
							     &itmp);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			if ((itmp < -6) || (itmp > 6)) {
				ERR_PRINT("slice_beta_offset_div2");
				return ROCKCHIP_NOK;
			}
			p_slice_header->slice_beta_offset = itmp/* * 2 */;
		}
	}

	if ((p_pic_param_set->num_slice_groups > 1) &&
	    (p_pic_param_set->slice_group_map_type >= 3) &&
	    (p_pic_param_set->slice_group_map_type <= 5)) {
		/* set tmp to number of bits used to represent
		 * slice_group_change_cycle
		 * in the stream */
		tmp = _num_slice_group_change_cycle_bits
			(pic_size_in_mbs,
			 p_pic_param_set->slice_group_change_rate);
		value = h264bsd_get_bits(p_strm_data, tmp);
		if (value == END_OF_STREAM)
			return ROCKCHIP_NOK;
		p_slice_header->slice_group_change_cycle = value;

		/* corresponds to tmp =
		   _ceil(pic_size_in_mbs / slice_group_change_rate) */
		tmp =
		    (pic_size_in_mbs +
		     p_pic_param_set->slice_group_change_rate -
		     1) / p_pic_param_set->slice_group_change_rate;
		if (p_slice_header->slice_group_change_cycle > tmp) {
			ERR_PRINT("slice_group_change_cycle");
			return ROCKCHIP_NOK;
		}
	}

	if (cavlc_decode)
		return cavlc_decode;
	else
		return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-  _function: _num_slice_group_change_cycle_bits
-
-      _functional description:
-          _determine number of bits needed to represent
-          slice_group_change_cycle in the stream. _the standard states that
-          slice_group_change_cycle is represented by
-          _ceil( _log2( (pic_size_in_mbs / slice_group_change_rate) + 1) )
-
-          bits. _division "/" in the equation is non-truncating division.
-
-      _inputs:
-          pic_size_in_mbs            picture size in macroblocks
-          slice_group_change_rate
-
-      _outputs:
-          none
-
-      _returns:
-          number of bits needed
-
-----------------------------------------------------------------------------*/

u32 _num_slice_group_change_cycle_bits(u32 pic_size_in_mbs,
				       u32 slice_group_change_rate)
{
	u32 tmp, num_bits, mask;

	ASSERT(pic_size_in_mbs);
	ASSERT(slice_group_change_rate);
	ASSERT(slice_group_change_rate <= pic_size_in_mbs);

	/* compute (pic_size_in_mbs / slice_group_change_rate + 1),
	   rounded up */
	if (pic_size_in_mbs % slice_group_change_rate)
		tmp = 2 + pic_size_in_mbs / slice_group_change_rate;
	else
		tmp = 1 + pic_size_in_mbs / slice_group_change_rate;

	num_bits = 0;
	mask = ~0U;

	/* set num_bits to position of right-most non-zero bit */
	while (tmp & (mask << ++num_bits))
		;
	num_bits--;

	/* add one more bit if value greater than 2^num_bits */
	if (tmp & ((1 << num_bits) - 1))
		num_bits++;

	return num_bits;
}

/*----------------------------------------------------------------------------
-
-  _function: _ref_pic_list_reordering
-
-      _functional description:
-          _decode reference picture list reordering syntax elements from
-          the stream. _max number of reordering commands is num_ref_idx_active.
-
-      _inputs:
-          p_strm_data       pointer to stream data structure
-          num_ref_idx_active number of active reference indices to be used for
-          current slice
-          max_pic_num       max_frame_num from the active SPS
-
-      _outputs:
-          p_ref_pic_list_reordering   decoded data is stored here
-
-      _returns:
-          ROCKCHIP_OK       success
-          ROCKCHIP_NOK      invalid stream data
-
-----------------------------------------------------------------------------*/

u32 _ref_pic_list_reordering(struct strm_data_t *p_strm_data,
			     struct ref_pic_list_reordering_t *
			     p_ref_pic_list_reordering, u32 num_ref_idx_active,
			     u32 max_pic_num, u32 mvc)
{
	u32 tmp, value, i;
	u32 command;

	ASSERT(p_strm_data);
	ASSERT(p_ref_pic_list_reordering);
	ASSERT(num_ref_idx_active);
	ASSERT(max_pic_num);

	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;

	p_ref_pic_list_reordering->ref_pic_list_reordering_flagL0 = tmp;

	if (p_ref_pic_list_reordering->ref_pic_list_reordering_flagL0) {
		i = 0;

		do {
			if (i > num_ref_idx_active) {
				ERR_PRINT("_too many reordering commands");
				return ROCKCHIP_NOK;
			}

			tmp =
			    h264bsd_decode_exp_golomb_unsigned(p_strm_data,
							       &command);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			if (command > (mvc ? 5 : 3)) {
				ERR_PRINT("reordering_of_pic_nums_idc");
				return ROCKCHIP_NOK;
			}

			p_ref_pic_list_reordering->
			    command[i].reordering_of_pic_nums_idc = command;

			if ((command == 0) || (command == 1)) {
				tmp =
				    h264bsd_decode_exp_golomb_unsigned
				    (p_strm_data, &value);
				if (tmp != ROCKCHIP_OK)
					return tmp;
				if (value >= max_pic_num) {
					ERR_PRINT("abs_diff_pic_num_minus1");
					return ROCKCHIP_NOK;
				}
				p_ref_pic_list_reordering->
				    command[i].abs_diff_pic_num = value + 1;
			} else if (command == 2) {
				tmp =
				    h264bsd_decode_exp_golomb_unsigned
				    (p_strm_data, &value);
				if (tmp != ROCKCHIP_OK)
					return tmp;
				p_ref_pic_list_reordering->
				    command[i].long_term_pic_num = value;
			} else if (command == 4 || command == 5) {
				tmp =
				    h264bsd_decode_exp_golomb_unsigned
				    (p_strm_data, &value);
				if (tmp != ROCKCHIP_OK)
					return tmp;
				p_ref_pic_list_reordering->
				    command[i].abs_diff_view_idx = value + 1;
			}
			i++;
		} while (command != 3);

		/* there shall be at least one reordering command if
		 * ref_pic_list_reordering_flagL0 was set */
		if (i == 1) {
			ERR_PRINT("ref_pic_list_reordering");
			return ROCKCHIP_NOK;
		}
	}

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-  _function: _dec_ref_pic_marking
-
-      _functional description:
-          _decode decoded reference picture marking syntax elements from
-          the stream.
-
-      _inputs:
-          p_strm_data       pointer to stream data structure
-          nal_unit_type     type of the current NAL unit
-          num_ref_frames    max number of reference frames from the active SPS
-
-      _outputs:
-          p_dec_ref_pic_marking   decoded data is stored here
-
-      _returns:
-          ROCKCHIP_OK       success
-          ROCKCHIP_NOK      invalid stream data
-
-----------------------------------------------------------------------------*/

u32 _dec_ref_pic_marking(struct strm_data_t *p_strm_data,
			 struct dec_ref_pic_marking_t *p_dec_ref_pic_marking,
			 u32 idr_pic_flag, u32 num_ref_frames)
{
	u32 tmp, value;
	u32 i;
	u32 operation;
	u32 strm_pos;

	/* variables for error checking purposes, store number of memory
	 * management operations of certain type */
	u32 num4 = 0, num5 = 0, num6 = 0, num1to3 = 0;

	strm_pos = p_strm_data->strm_buff_read_bits;
	p_strm_data->emul_byte_count = 0;

	if (idr_pic_flag) {
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		p_dec_ref_pic_marking->no_output_of_prior_pics_flag = tmp;

		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		p_dec_ref_pic_marking->long_term_reference_flag = tmp;
		if (!num_ref_frames &&
		    p_dec_ref_pic_marking->long_term_reference_flag) {
			ERR_PRINT("long_term_reference_flag");
			return ROCKCHIP_NOK;
		}
	} else {
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		p_dec_ref_pic_marking->adaptive_ref_pic_marking_mode_flag = tmp;
		if (p_dec_ref_pic_marking->adaptive_ref_pic_marking_mode_flag) {
			i = 0;
			do {
				/* see explanation of the
				 * MAX_NUM_MMC_OPERATIONS in
				 * slice_header.h */
				if (i > (2 * num_ref_frames + 2)) {
					ERR_PRINT
					    ("_too many management operations");
					return ROCKCHIP_NOK;
				}

				tmp =
				    h264bsd_decode_exp_golomb_unsigned
				    (p_strm_data, &operation);
				if (tmp != ROCKCHIP_OK)
					return tmp;
				if (operation > 6) {
					ERR_PRINT("\n");
					return ROCKCHIP_NOK;
				}

				p_dec_ref_pic_marking->operation
				    [i].memory_management_control_operation =
				    operation;
				if ((operation == 1) || (operation == 3)) {
					tmp =
					    h264bsd_decode_exp_golomb_unsigned
					    (p_strm_data, &value);
					if (tmp != ROCKCHIP_OK)
						return tmp;
					p_dec_ref_pic_marking->
					    operation[i].difference_of_pic_nums
					    = value + 1;
				}
				if (operation == 2) {
					tmp =
					    h264bsd_decode_exp_golomb_unsigned
					    (p_strm_data, &value);
					if (tmp != ROCKCHIP_OK)
						return tmp;
					p_dec_ref_pic_marking->
					    operation[i].long_term_pic_num =
					    value;
				}
				if ((operation == 3) || (operation == 6)) {
					tmp =
					    h264bsd_decode_exp_golomb_unsigned
					    (p_strm_data, &value);
					if (tmp != ROCKCHIP_OK)
						return tmp;
					p_dec_ref_pic_marking->
					    operation[i].long_term_frame_idx =
					    value;
				}
				if (operation == 4) {
					tmp =
					    h264bsd_decode_exp_golomb_unsigned
					    (p_strm_data, &value);
					if (tmp != ROCKCHIP_OK)
						return tmp;
					/* value shall be in
					   range [0, num_ref_frames] */
					if (value > num_ref_frames) {
						ERR_PRINT
						    ("\n");
						return ROCKCHIP_NOK;
					}
					if (value == 0) {
						p_dec_ref_pic_marking->operation
						    [i].
						    max_long_term_frame_idx =
						    NO_LONG_TERM_FRAME_INDICES;
					} else {
						p_dec_ref_pic_marking->operation
						    [i].
						    max_long_term_frame_idx =
						    value - 1;
					}
					num4++;
				}
				if (operation == 5)
					num5++;
				if (operation && operation <= 3)
					num1to3++;
				if (operation == 6)
					num6++;

				i++;
			} while (operation != 0);

			/* error checking */
			if (num4 > 1 ||
			    num5 > 1 ||
			    num6 > 1 ||
			    (num1to3 && num5))
				return ROCKCHIP_NOK;
		}
	}

	p_dec_ref_pic_marking->strm_len =
	    p_strm_data->strm_buff_read_bits - strm_pos -
	    8 * p_strm_data->emul_byte_count;

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-  _function name: h264bsd_check_pps_id
-
-      _functional description:
-          _peek value of pic_parameter_set_id from the slice header. _function
-          does not modify current stream positions but copies the stream
-          data structure to tmp structure which is used while accessing
-          stream data.
-
-      _inputs:
-          p_strm_data       pointer to stream data structure
-
-      _outputs:
-          pic_param_set_id   value is stored here
-
-      _returns:
-          ROCKCHIP_OK       success
-          ROCKCHIP_NOK      invalid stream data
-
-----------------------------------------------------------------------------*/

u32 h264bsd_check_pps_id(struct strm_data_t *p_strm_data, u32 *pic_param_set_id)
{
	u32 tmp, value;
	struct strm_data_t tmp_strm_data[1];

	ASSERT(p_strm_data);

	/* don't touch original stream position params */
	*tmp_strm_data = *p_strm_data;

	/* first_mb_in_slice */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* slice_type */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	if (value >= MAX_NUM_PIC_PARAM_SETS)
		return ROCKCHIP_NOK;

	*pic_param_set_id = value;

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
- _function: h264bsd_check_frame_num
-
-     _functional description:
-         _peek value of frame_num from the slice header. _function does not
-         modify current stream positions but copies the stream data
-         structure to tmp structure which is used while accessing stream
-         data.
-
-     _inputs:
-         p_strm_data       pointer to stream data structure
-         max_frame_num
-
-     _outputs:
-         frame_num        value is stored here
-
-     _returns:
-         ROCKCHIP_OK       success
-         ROCKCHIP_NOK      invalid stream data
-
-----------------------------------------------------------------------------*/

u32 h264bsd_check_frame_num(struct strm_data_t *p_strm_data,
			    u32 max_frame_num, u32 *frame_num)
{
	u32 tmp, value, i;
	struct strm_data_t tmp_strm_data[1];

	ASSERT(p_strm_data);
	ASSERT(max_frame_num);
	ASSERT(frame_num);

	/* don't touch original stream position params */
	*tmp_strm_data = *p_strm_data;

	/* skip first_mb_in_slice */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* skip slice_type */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* skip pic_parameter_set_id */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* log2(max_frame_num) -> num bits to represent frame_num */
	i = 0;
	while (max_frame_num >> i)
		i++;
	i--;

	/* frame_num */
	tmp = h264bsd_get_bits(tmp_strm_data, i);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;
	*frame_num = tmp;

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-  _function: h264bsd_check_idr_pic_id
-
-      _functional description:
-          _peek value of idr_pic_id from the slice header. _function does not
-          modify current stream positions but copies the stream data
-          structure to tmp structure which is used while accessing stream
-          data.
-
-      _inputs:
-          p_strm_data       pointer to stream data structure
-          max_frame_num     max frame number from active SPS
-          nal_unit_type     type of the current NAL unit
-
-      _outputs:
-          idr_pic_id        value is stored here
-
-      _returns:
-          ROCKCHIP_OK       success
-          ROCKCHIP_NOK      invalid stream data
-
-----------------------------------------------------------------------------*/

u32 h264bsd_check_idr_pic_id(struct strm_data_t *p_strm_data,
	u32 max_frame_num, enum nal_unit_type_e nal_unit_type,
	u32 field_pic_flag, u32 *idr_pic_id)
{
	u32 tmp, value, i;
	struct strm_data_t tmp_strm_data[1];

	ASSERT(p_strm_data);
	ASSERT(max_frame_num);
	ASSERT(idr_pic_id);

	/* nal_unit_type must be equal to 5 because otherwise idr_pic_id is not
	 * present */
	if (nal_unit_type != NAL_CODED_SLICE_IDR)
		return ROCKCHIP_NOK;

	/* don't touch original stream position params */
	*tmp_strm_data = *p_strm_data;

	/* skip first_mb_in_slice */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* skip slice_type */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* skip pic_parameter_set_id */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* log2(max_frame_num) -> num bits to represent frame_num */
	i = 0;
	while (max_frame_num >> i)
		i++;
	i--;

	/* skip frame_num */
	tmp = h264bsd_get_bits(tmp_strm_data, i);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;

	if (field_pic_flag) {
		tmp = h264bsd_get_bits(tmp_strm_data, i);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		if (tmp) {
			tmp = h264bsd_get_bits(tmp_strm_data, i);
			if (tmp == END_OF_STREAM)
				return ROCKCHIP_NOK;
		}
	}

	/* idr_pic_id */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, idr_pic_id);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-  _function: h264bsd_check_pic_order_cnt_lsb
-
-      _functional description:
-          _peek value of pic_order_cnt_lsb from the slice header. _function
-          does not modify current stream positions but copies the stream
-          data structure to tmp structure which is used while accessing
-          stream data.
-
-      _inputs:
-          p_strm_data       pointer to stream data structure
-          p_seq_param_set    pointer to active SPS
-          nal_unit_type     type of the current NAL unit
-
-      _outputs:
-          pic_order_cnt_lsb  value is stored here
-
-      _returns:
-          ROCKCHIP_OK       success
-          ROCKCHIP_NOK      invalid stream data
-
-----------------------------------------------------------------------------*/

u32 h264bsd_check_pic_order_cnt_lsb(struct strm_data_t *p_strm_data,
				    struct seq_param_set_t *p_seq_param_set,
				    enum nal_unit_type_e nal_unit_type,
				    u32 *pic_order_cnt_lsb)
{
	u32 tmp, value, i;
	struct strm_data_t tmp_strm_data[1];

	ASSERT(p_strm_data);
	ASSERT(p_seq_param_set);
	ASSERT(pic_order_cnt_lsb);

	/* pic_order_cnt_type must be equal to 0 */
	ASSERT(p_seq_param_set->pic_order_cnt_type == 0);
	ASSERT(p_seq_param_set->max_frame_num);
	ASSERT(p_seq_param_set->max_pic_order_cnt_lsb);

	/* don't touch original stream position params */
	*tmp_strm_data = *p_strm_data;

	/* skip first_mb_in_slice */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* skip slice_type */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* skip pic_parameter_set_id */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* log2(max_frame_num) -> num bits to represent frame_num */
	i = 0;
	while (p_seq_param_set->max_frame_num >> i)
		i++;
	i--;

	/* skip frame_num */
	tmp = h264bsd_get_bits(tmp_strm_data, i);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;

	if (!p_seq_param_set->frm_mbs_only_flag) {
		tmp = h264bsd_get_bits(tmp_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		if (tmp) {
			tmp = h264bsd_get_bits(tmp_strm_data, 1);
			if (tmp == END_OF_STREAM)
				return ROCKCHIP_NOK;
		}
	}
	/* skip idr_pic_id when necessary */
	if (nal_unit_type == NAL_CODED_SLICE_IDR) {
		tmp = h264bsd_decode_exp_golomb_unsigned
			(tmp_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
	}

	/* log2(max_pic_order_cnt_lsb) -> num bits to
	   represent pic_order_cnt_lsb */
	i = 0;
	while (p_seq_param_set->max_pic_order_cnt_lsb >> i)
		i++;
	i--;

	/* pic_order_cnt_lsb */
	tmp = h264bsd_get_bits(tmp_strm_data, i);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;
	*pic_order_cnt_lsb = tmp;

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-  _function: h264bsd_check_delta_pic_order_cnt_bottom
-
-      _functional description:
-          _peek value of delta_pic_order_cnt_bottom from the slice header.
-          _function does not modify current stream positions but copies the
-          stream data structure to tmp structure which is used while
-          accessing stream data.
-
-      _inputs:
-          p_strm_data       pointer to stream data structure
-          p_seq_param_set    pointer to active SPS
-          nal_unit_type     type of the current NAL unit
-
-      _outputs:
-          delta_pic_order_cnt_bottom  value is stored here
-
-      _returns:
-          ROCKCHIP_OK       success
-          ROCKCHIP_NOK      invalid stream data
-
-----------------------------------------------------------------------------*/

u32 h264bsd_check_delta_pic_order_cnt_bottom(struct strm_data_t *p_strm_data,
	struct seq_param_set_t *p_seq_param_set,
	enum nal_unit_type_e nal_unit_type,
	s32 *delta_pic_order_cnt_bottom)
{
	u32 tmp, value, i;
	struct strm_data_t tmp_strm_data[1];

	ASSERT(p_strm_data);
	ASSERT(p_seq_param_set);
	ASSERT(delta_pic_order_cnt_bottom);

	/* pic_order_cnt_type must be equal to 0 and
	   pic_order_present_flag must be ROCKCHIP_TRUE
	 * */
	ASSERT(p_seq_param_set->pic_order_cnt_type == 0);
	ASSERT(p_seq_param_set->max_frame_num);
	ASSERT(p_seq_param_set->max_pic_order_cnt_lsb);

	/* don't touch original stream position params */
	*tmp_strm_data = *p_strm_data;

	/* skip first_mb_in_slice */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* skip slice_type */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* skip pic_parameter_set_id */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* log2(max_frame_num) -> num bits to represent frame_num */
	i = 0;
	while (p_seq_param_set->max_frame_num >> i)
		i++;
	i--;

	/* skip frame_num */
	tmp = h264bsd_get_bits(tmp_strm_data, i);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;

	if (!p_seq_param_set->frm_mbs_only_flag) {
		tmp = h264bsd_get_bits(tmp_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		if (tmp) {
			tmp = h264bsd_get_bits(tmp_strm_data, 1);
			if (tmp == END_OF_STREAM)
				return ROCKCHIP_NOK;
		}
	}
	/* skip idr_pic_id when necessary */
	if (nal_unit_type == NAL_CODED_SLICE_IDR) {
		tmp = h264bsd_decode_exp_golomb_unsigned
			(tmp_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
	}

	/* log2(max_pic_order_cnt_lsb) ->
	   num bits to represent pic_order_cnt_lsb */
	i = 0;
	while (p_seq_param_set->max_pic_order_cnt_lsb >> i)
		i++;
	i--;

	/* skip pic_order_cnt_lsb */
	tmp = h264bsd_get_bits(tmp_strm_data, i);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;

	/* delta_pic_order_cnt_bottom */
	tmp =
	    h264bsd_decode_exp_golomb_signed(tmp_strm_data,
					     delta_pic_order_cnt_bottom);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-  _function: h264bsd_check_delta_pic_order_cnt
-
-      _functional description:
-          _peek values delta_pic_order_cnt[0] and delta_pic_order_cnt[1]
-          from the slice header. _function does not modify current stream
-          positions but copies the stream data structure to tmp structure
-          which is used while accessing stream data.
-
-      _inputs:
-          p_strm_data               pointer to stream data structure
-          p_seq_param_set            pointer to active SPS
-          nal_unit_type             type of the current NAL unit
-          pic_order_present_flag     flag indicating if delta_pic_order_cnt[1]
-          is present in the stream
-
-      _outputs:
-          delta_pic_order_cnt        values are stored here
-
-      _returns:
-          ROCKCHIP_OK               success
-          ROCKCHIP_NOK              invalid stream data
-
-----------------------------------------------------------------------------*/

u32 h264bsd_check_delta_pic_order_cnt(struct strm_data_t *p_strm_data,
				      struct seq_param_set_t *p_seq_param_set,
				      enum nal_unit_type_e nal_unit_type,
				      u32 pic_order_present_flag,
				      s32 *delta_pic_order_cnt)
{
	u32 tmp, value, i;
	u32 field_pic_flag = 0;
	struct strm_data_t tmp_strm_data[1];

	ASSERT(p_strm_data);
	ASSERT(p_seq_param_set);
	ASSERT(delta_pic_order_cnt);

	/* pic_order_cnt_type must be equal to 1 and
	   delta_pic_order_always_zero_flag must
	 * be ROCKCHIP_FALSE */
	ASSERT(p_seq_param_set->pic_order_cnt_type == 1);
	ASSERT(!p_seq_param_set->delta_pic_order_always_zero_flag);
	ASSERT(p_seq_param_set->max_frame_num);

	/* don't touch original stream position params */
	*tmp_strm_data = *p_strm_data;

	/* skip first_mb_in_slice */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* skip slice_type */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* skip pic_parameter_set_id */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* log2(max_frame_num) -> num bits to represent frame_num */
	i = 0;
	while (p_seq_param_set->max_frame_num >> i)
		i++;
	i--;

	/* skip frame_num */
	tmp = h264bsd_get_bits(tmp_strm_data, i);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;

	if (!p_seq_param_set->frm_mbs_only_flag) {
		tmp = h264bsd_get_bits(tmp_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		field_pic_flag = tmp;
		if (tmp) {
			tmp = h264bsd_get_bits(tmp_strm_data, 1);
			if (tmp == END_OF_STREAM)
				return ROCKCHIP_NOK;
		}
	}
	/* skip idr_pic_id when necessary */
	if (nal_unit_type == NAL_CODED_SLICE_IDR) {
		tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
	}

	/* delta_pic_order_cnt[0] */
	tmp =
	    h264bsd_decode_exp_golomb_signed(tmp_strm_data,
					     &delta_pic_order_cnt[0]);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* delta_pic_order_cnt[1] if present */
	if (pic_order_present_flag && !field_pic_flag) {
		tmp =
		    h264bsd_decode_exp_golomb_signed(tmp_strm_data,
						     &delta_pic_order_cnt[1]);
		if (tmp != ROCKCHIP_OK)
			return tmp;
	}

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-    _function name   : h264bsd_check_prior_pics_flag
-    _description     :
-    _return type     : u32
-    _argument        : u32 * no_output_of_prior_pics_flag
-    _argument        : const strm_data_t *p_strm_data
-    _argument        : const struct seq_param_set_t *p_seq_param_set
-    _argument        : const struct pic_param_set_t *p_pic_param_set
-    _argument        : enum nal_unit_type_e nal_unit_type
-----------------------------------------------------------------------------*/
u32 h264bsd_check_prior_pics_flag(u32 *no_output_of_prior_pics_flag,
				  const struct strm_data_t *p_strm_data,
				  const struct seq_param_set_t *p_seq_param_set,
				  const struct pic_param_set_t *p_pic_param_set,
				  enum nal_unit_type_e nal_unit_type)
{
	u32 tmp, value, i;
	s32 ivalue;
	u32 field_pic_flag = 0;
	struct strm_data_t tmp_strm_data[1];

	ASSERT(p_strm_data);
	ASSERT(p_seq_param_set);
	ASSERT(p_pic_param_set);
	ASSERT(no_output_of_prior_pics_flag);

	/* must be IDR lsice */
	ASSERT(nal_unit_type == NAL_CODED_SLICE_IDR);

	/* don't touch original stream position params */
	*tmp_strm_data = *p_strm_data;

	/* skip first_mb_in_slice */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* slice_type */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* skip pic_parameter_set_id */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* log2(max_frame_num) -> num bits to represent frame_num */
	i = 0;
	while (p_seq_param_set->max_frame_num >> i)
		i++;
	i--;

	/* skip frame_num */
	tmp = h264bsd_get_bits(tmp_strm_data, i);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;

	if (!p_seq_param_set->frm_mbs_only_flag) {
		tmp = h264bsd_get_bits(tmp_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		field_pic_flag = tmp;
		if (tmp) {
			tmp = h264bsd_get_bits(tmp_strm_data, 1);
			if (tmp == END_OF_STREAM)
				return ROCKCHIP_NOK;
		}
	}
	/* skip idr_pic_id */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	if (p_seq_param_set->pic_order_cnt_type == 0) {
		/* log2(max_pic_order_cnt_lsb) -> num bits to
		   represent pic_order_cnt_lsb */
		i = 0;
		while (p_seq_param_set->max_pic_order_cnt_lsb >> i)
			i++;
		i--;

		/* skip pic_order_cnt_lsb */
		tmp = h264bsd_get_bits(tmp_strm_data, i);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;

		if (p_pic_param_set->pic_order_present_flag &&
		    !field_pic_flag) {
			/* skip delta_pic_order_cnt_bottom */
			tmp =
			    h264bsd_decode_exp_golomb_signed(tmp_strm_data,
							     &ivalue);
			if (tmp != ROCKCHIP_OK)
				return tmp;
		}
	}

	if (p_seq_param_set->pic_order_cnt_type == 1 &&
	    !p_seq_param_set->delta_pic_order_always_zero_flag) {
		/* skip delta_pic_order_cnt[0] */
		tmp = h264bsd_decode_exp_golomb_signed(tmp_strm_data, &ivalue);
		if (tmp != ROCKCHIP_OK)
			return tmp;

		/* skip delta_pic_order_cnt[1] if present */
		if (p_pic_param_set->pic_order_present_flag &&
		    !field_pic_flag) {
			tmp =
			    h264bsd_decode_exp_golomb_signed(tmp_strm_data,
							     &ivalue);
			if (tmp != ROCKCHIP_OK)
				return tmp;
		}
	}

	/* skip redundant_pic_cnt */
	if (p_pic_param_set->redundant_pic_cnt_present_flag) {
		tmp = h264bsd_decode_exp_golomb_unsigned
			(tmp_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
	}

	*no_output_of_prior_pics_flag = h264bsd_get_bits(tmp_strm_data, 1);
	if (*no_output_of_prior_pics_flag == END_OF_STREAM)
		return ROCKCHIP_NOK;

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-    _function: _pred_weight_table
-
-	_functional description:
-
-	_inputs:
-
-	_outputs:
-
-	_returns:
-
-----------------------------------------------------------------------------*/

u32 _pred_weight_table(struct strm_data_t *p_strm_data,
		       struct slice_header_t *p_slice_header, u32 mono_chrome)
{
	u32 tmp, value, i;
	s32 itmp;

	ASSERT(p_strm_data);
	ASSERT(p_slice_header);

	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
	if (!mono_chrome)
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
	for (i = 0; i < p_slice_header->num_ref_idx_l0_active; i++) {
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == 1) {
			tmp =
			    h264bsd_decode_exp_golomb_signed(p_strm_data,
							     &itmp);
			tmp =
			    h264bsd_decode_exp_golomb_signed(p_strm_data,
							     &itmp);
		}
		if (!mono_chrome) {
			tmp = h264bsd_get_bits(p_strm_data, 1);
			if (tmp == 1) {
				tmp =
				    h264bsd_decode_exp_golomb_signed
				    (p_strm_data, &itmp);
				tmp =
				    h264bsd_decode_exp_golomb_signed
				    (p_strm_data, &itmp);
				tmp =
				    h264bsd_decode_exp_golomb_signed
				    (p_strm_data, &itmp);
				tmp =
				    h264bsd_decode_exp_golomb_signed
				    (p_strm_data, &itmp);
			}
		}
	}

	if (IS_B_SLICE(p_slice_header->slice_type)) {
		for (i = 0; i < p_slice_header->num_ref_idx_l1_active; i++) {
			tmp = h264bsd_get_bits(p_strm_data, 1);
			if (tmp == 1) {
				tmp =
				    h264bsd_decode_exp_golomb_signed
				    (p_strm_data, &itmp);
				tmp =
				    h264bsd_decode_exp_golomb_signed
				    (p_strm_data, &itmp);
			}
			if (!mono_chrome) {
				tmp = h264bsd_get_bits(p_strm_data, 1);
				if (tmp == 1) {
					tmp =
					    h264bsd_decode_exp_golomb_signed
					    (p_strm_data, &itmp);
					tmp =
					    h264bsd_decode_exp_golomb_signed
					    (p_strm_data, &itmp);
					tmp =
					    h264bsd_decode_exp_golomb_signed
					    (p_strm_data, &itmp);
					tmp =
					    h264bsd_decode_exp_golomb_signed
					    (p_strm_data, &itmp);
				}
			}
		}
	}

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-    _function name: h264bsd_is_opposite_field_pic
-
-	_functional description:
-
-	_inputs:
-
-	_outputs:
-
-	_returns:
-
-----------------------------------------------------------------------------*/

u32 h264bsd_is_opposite_field_pic(struct slice_header_t *slice_cur,
				  struct slice_header_t *slice_pre,
				  u32 *second_field, u32 prev_ref_frame_num,
				  u32 new_picture)
{
	ASSERT(slice_cur);
	ASSERT(slice_pre);

	if ((slice_cur->frame_num == slice_pre->frame_num ||
	     slice_cur->frame_num == prev_ref_frame_num) &&
	    slice_cur->field_pic_flag && slice_pre->field_pic_flag &&
	    slice_cur->bottom_field_flag != slice_pre->bottom_field_flag &&
	    !new_picture)
		/**second_field = 0;*/
		return ROCKCHIP_TRUE;
	else
		/**second_field = p_slice_curr->field_pic_flag ? 1 : 0;*/
		return ROCKCHIP_FALSE;
}

/*----------------------------------------------------------------------------

    _function: h264bsd_check_field_pic_flag

	_functional description:

	_inputs:
	    p_strm_data       pointer to stream data structure
	    max_frame_num     max frame number from active SPS
	    nal_unit_type     type of the current NAL unit

	_outputs:
	    idr_pic_id        value is stored here

	_returns:
	    ROCKCHIP_OK       success
	    ROCKCHIP_NOK      invalid stream data

-----------------------------------------------------------------------------*/

u32 h264bsd_check_field_pic_flag(struct strm_data_t *p_strm_data,
				 u32 max_frame_num,
				 enum nal_unit_type_e nal_unit_type,
				 u32 field_pic_flag_present,
				 u32 *field_pic_flag)
{
	u32 tmp, value, i;
	struct strm_data_t tmp_strm_data[1];

	ASSERT(p_strm_data);
	ASSERT(max_frame_num);
	ASSERT(field_pic_flag);

	/* don't touch original stream position params */
	*tmp_strm_data = *p_strm_data;

	/* skip first_mb_in_slice */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* skip slice_type */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* skip pic_parameter_set_id */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* log2(max_frame_num) -> num bits to represent frame_num */
	i = 0;
	while (max_frame_num >> i)
		i++;
	i--;

	/* skip frame_num */
	tmp = h264bsd_get_bits(tmp_strm_data, i);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;

	if (field_pic_flag_present) {
		tmp = h264bsd_get_bits(tmp_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		*field_pic_flag = tmp;
	}

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------

    _function: h264bsd_bottom_field_flag

	_functional description:

	_inputs:
	    p_strm_data       pointer to stream data structure
	    max_frame_num     max frame number from active SPS
	    nal_unit_type     type of the current NAL unit

	_outputs:
	    idr_pic_id        value is stored here

	_returns:
	    ROCKCHIP_OK       success
	    ROCKCHIP_NOK      invalid stream data

-----------------------------------------------------------------------------*/

u32 h264bsd_check_bottom_field_flag(struct strm_data_t *p_strm_data,
				    u32 max_frame_num,
				    enum nal_unit_type_e nal_unit_type,
				    u32 field_pic_flag, u32 *bottom_field_flag)
{
	u32 tmp, value, i;
	struct strm_data_t tmp_strm_data[1];

	ASSERT(p_strm_data);
	ASSERT(max_frame_num);
	ASSERT(bottom_field_flag);

	/* don't touch original stream position params */
	*tmp_strm_data = *p_strm_data;

	/* skip first_mb_in_slice */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* skip slice_type */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* skip pic_parameter_set_id */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* log2(max_frame_num) -> num bits to represent frame_num */
	i = 0;
	while (max_frame_num >> i)
		i++;
	i--;

	/* skip frame_num */
	tmp = h264bsd_get_bits(tmp_strm_data, i);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;

	if (field_pic_flag) {
		tmp = h264bsd_get_bits(tmp_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		if (tmp) {
			tmp = h264bsd_get_bits(tmp_strm_data, 1);
			if (tmp == END_OF_STREAM)
				return ROCKCHIP_NOK;
			*bottom_field_flag = tmp;
		}
	}

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-    _function: h264bsd_check_first_mb_in_slice
-
-	_functional description:
-            _peek value of first_mb_in_slice from the slice header. _function
-	    does not
-	    modify current stream positions but copies the stream data
-	    structure to tmp structure which is used while accessing stream
-	    data.
-
-	_inputs:
-	    p_strm_data       pointer to stream data structure
-	    nal_unit_type     type of the current NAL unit
-
-	_outputs:
-	    first_mb_in_slice  value is stored here
-
-	_returns:
-	    ROCKCHIP_OK       success
-	    ROCKCHIP_NOK      invalid stream data
-
-----------------------------------------------------------------------------*/

u32 h264bsd_check_first_mb_in_slice(struct strm_data_t *p_strm_data,
				    enum nal_unit_type_e nal_unit_type,
				    u32 *first_mb_in_slice)
{
	u32 tmp, value;
	struct strm_data_t tmp_strm_data[1];

	ASSERT(p_strm_data);
	ASSERT(first_mb_in_slice);

	/* nal_unit_type must be equal to 5 because otherwise we shouldn't be
	 * here */
	if (nal_unit_type != NAL_CODED_SLICE_IDR)
		return ROCKCHIP_NOK;

	/* don't touch original stream position params */
	*tmp_strm_data = *p_strm_data;

	/* skip first_mb_in_slice */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	*first_mb_in_slice = value;

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-    _function name   : _check_redundant_pic_cnt
-    _description     :
-    _return type     : u32
-    _argument        : u32 *redundant_pic_cnt
-    _argument        : const strm_data_t *p_strm_data
-    _argument        : const struct seq_param_set_t *p_seq_param_set
-    _argument        : const struct pic_param_set_t *p_pic_param_set
-    _argument        : enum nal_unit_type_e nal_unit_type
-----------------------------------------------------------------------------*/
u32 h264bsd_check_redundant_pic_cnt(const struct strm_data_t *p_strm_data,
	const struct seq_param_set_t *p_seq_param_set,
	const struct pic_param_set_t *p_pic_param_set,
	enum nal_unit_type_e nal_unit_type,
	u32 *redundant_pic_cnt)
{
	u32 tmp, value, i;
	s32 ivalue;
	u32 field_pic_flag = 0;
	struct strm_data_t tmp_strm_data[1];

	ASSERT(p_strm_data);
	ASSERT(p_seq_param_set);
	ASSERT(p_pic_param_set);
	ASSERT(redundant_pic_cnt);

	/* must be IDR lsice */
	ASSERT(nal_unit_type == NAL_CODED_SLICE_IDR);

	if (!p_pic_param_set->redundant_pic_cnt_present_flag) {
		*redundant_pic_cnt = 0;
		return ROCKCHIP_OK;
	}

	/* don't touch original stream position params */
	*tmp_strm_data = *p_strm_data;

	/* skip first_mb_in_slice */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* slice_type */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* skip pic_parameter_set_id */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* log2(max_frame_num) -> num bits to represent frame_num */
	i = 0;
	while (p_seq_param_set->max_frame_num >> i)
		i++;
	i--;

	/* skip frame_num */
	tmp = h264bsd_get_bits(tmp_strm_data, i);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;

	if (!p_seq_param_set->frm_mbs_only_flag) {
		tmp = h264bsd_get_bits(tmp_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		field_pic_flag = tmp;
		if (tmp) {
			tmp = h264bsd_get_bits(tmp_strm_data, 1);
			if (tmp == END_OF_STREAM)
				return ROCKCHIP_NOK;
		}
	}
	/* skip idr_pic_id */
	tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	if (p_seq_param_set->pic_order_cnt_type == 0) {
		/* log2(max_pic_order_cnt_lsb) ->
		   num bits to represent pic_order_cnt_lsb */
		i = 0;
		while (p_seq_param_set->max_pic_order_cnt_lsb >> i)
			i++;
		i--;

		/* skip pic_order_cnt_lsb */
		tmp = h264bsd_get_bits(tmp_strm_data, i);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;

		if (p_pic_param_set->pic_order_present_flag &&
		    !field_pic_flag) {
			/* skip delta_pic_order_cnt_bottom */
			tmp =
			    h264bsd_decode_exp_golomb_signed(tmp_strm_data,
							     &ivalue);
			if (tmp != ROCKCHIP_OK)
				return tmp;
		}
	}

	if (p_seq_param_set->pic_order_cnt_type == 1 &&
	    !p_seq_param_set->delta_pic_order_always_zero_flag) {
		/* skip delta_pic_order_cnt[0] */
		tmp = h264bsd_decode_exp_golomb_signed(tmp_strm_data, &ivalue);
		if (tmp != ROCKCHIP_OK)
			return tmp;

		/* skip delta_pic_order_cnt[1] if present */
		if (p_pic_param_set->pic_order_present_flag &&
		    !field_pic_flag) {
			tmp =
			    h264bsd_decode_exp_golomb_signed(tmp_strm_data,
							     &ivalue);
			if (tmp != ROCKCHIP_OK)
				return tmp;
		}
	}

	/* redundant_pic_cnt */
	if (p_pic_param_set->redundant_pic_cnt_present_flag) {
		tmp = h264bsd_decode_exp_golomb_unsigned(tmp_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		*redundant_pic_cnt = value;
	}

	return ROCKCHIP_OK;
}
