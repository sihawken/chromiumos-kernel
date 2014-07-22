/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                           --
--                                                                           --
--                   (C) COPYRIGHT 2013 ROCKCHIP PRODUCTS OY                  --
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
-     1. Include headers
-     2. External compiler flags
-     3. Module defines
-     4. Local function prototypes
-     5. Functions
-          h264bsdDecodePicParamSet
-
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include <linux/vmalloc.h>

#include "../include/h264hwd_pic_param_set.h"
#include "../include/h264hwd_seq_param_set.h"
#include "../include/h264hwd_util.h"
#include "../include/h264hwd_vlc.h"
#include "../include/h264hwd_cfg.h"
#include "../include/dwl.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/* lookup table for ceil(log2(numSliceGroups)), i.e. number of bits needed to
 * represent range [0, numSliceGroups)
 *
 * NOTE: if MAX_NUM_SLICE_GROUPS is higher than 8 this table has to be resized
 * accordingly */
static const u32 _ceil_log2_num_slice_groups[8] = { 1, 1, 2, 2, 3, 3, 3, 3 };

/*----------------------------------------------------------------------------
    4. _local function prototypes
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
-
-  _function name: h264bsd_decode_pic_param_set
-
-      _functional description:
-          _decode picture parameter set information from the stream.
-
-          _function allocates memory for
-              - run lengths if slice group map type is 0
-              - top-left and bottom-right arrays if map type is 2
-              - for slice group ids if map type is 6
-
-          _validity of some of the slice group mapping information depends
-          on the image dimensions which are not known here. _therefore the
-          validity has to be checked afterwards, currently in the parameter
-          set activation phase.
-
-      _inputs:
-          p_strm_data       pointer to stream data structure
-
-      _outputs:
-          p_pic_param_set    decoded information is stored here
-
-      _returns:
-          ROCKCHIP_OK       success
-          ROCKCHIP_NOK      failure, invalid information or end of stream
-          MEMORY_ALLOCATION_ERROR for memory allocation failure
-
-----------------------------------------------------------------------------*/
u32 h264bsd_decode_pic_param_set(struct strm_data_t *p_strm_data,
				 struct pic_param_set_t *p_pic_param_set)
{
	u32 tmp, i, value;
	s32 itmp;

	ASSERT(p_strm_data);
	ASSERT(p_pic_param_set);

	memset(p_pic_param_set, 0, sizeof(struct pic_param_set_t));

	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data,
						 &p_pic_param_set->
						 pic_parameter_set_id);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	if (p_pic_param_set->pic_parameter_set_id >= MAX_NUM_PIC_PARAM_SETS) {
		ERR_PRINT("pic_parameter_set_id");
		return ROCKCHIP_NOK;
	}

	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data,
						 &p_pic_param_set->
						 seq_parameter_set_id);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	if (p_pic_param_set->seq_parameter_set_id >= MAX_NUM_SEQ_PARAM_SETS) {
		ERR_PRINT("seq_param_set_id");
		return ROCKCHIP_NOK;
	}

	/* entropy_coding_mode_flag, shall be 0 for baseline profile */
	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;
	p_pic_param_set->entropy_coding_mode_flag = tmp;

	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;
	p_pic_param_set->pic_order_present_flag =
	    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

	/* num_slice_groups_minus1 */
	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	p_pic_param_set->num_slice_groups = value + 1;
	if (p_pic_param_set->num_slice_groups > MAX_NUM_SLICE_GROUPS) {
		ERR_PRINT("num_slice_groups_minus1");
		return ROCKCHIP_NOK;
	}

	/* decode slice group mapping information if more than one slice
	   groups */
	if (p_pic_param_set->num_slice_groups > 1) {
		tmp = h264bsd_decode_exp_golomb_unsigned
			(p_strm_data, &p_pic_param_set->slice_group_map_type);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		if (p_pic_param_set->slice_group_map_type > 6) {
			ERR_PRINT("slice_group_map_type");
			return ROCKCHIP_NOK;
		}

		if (p_pic_param_set->slice_group_map_type == 0) {
			if (p_pic_param_set->run_length == NULL)
				return MEMORY_ALLOCATION_ERROR;
			for (i = 0; i < p_pic_param_set->num_slice_groups;
			      i++) {
				tmp =
				    h264bsd_decode_exp_golomb_unsigned
				    (p_strm_data, &value);
				if (tmp != ROCKCHIP_OK)
					return tmp;
				p_pic_param_set->run_length[i] = value + 1;
				/* param values checked in _check_pps() */
			}
		} else if (p_pic_param_set->slice_group_map_type == 2) {
			if (p_pic_param_set->top_left == NULL ||
			    p_pic_param_set->bottom_right == NULL)
				return MEMORY_ALLOCATION_ERROR;
			for (i = 0; i < p_pic_param_set->num_slice_groups - 1;
			     i++) {
				tmp =
				    h264bsd_decode_exp_golomb_unsigned
				    (p_strm_data, &value);
				if (tmp != ROCKCHIP_OK)
					return tmp;
				p_pic_param_set->top_left[i] = value;
				tmp =
				    h264bsd_decode_exp_golomb_unsigned
				    (p_strm_data, &value);
				if (tmp != ROCKCHIP_OK)
					return tmp;
				p_pic_param_set->bottom_right[i] = value;
				/* param values checked in _check_pps() */
			}
		} else if ((p_pic_param_set->slice_group_map_type == 3) ||
			   (p_pic_param_set->slice_group_map_type == 4) ||
			   (p_pic_param_set->slice_group_map_type == 5)) {
			tmp = h264bsd_get_bits(p_strm_data, 1);
			if (tmp == END_OF_STREAM)
				return ROCKCHIP_NOK;
			p_pic_param_set->slice_group_change_direction_flag =
			    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;
			tmp =
			    h264bsd_decode_exp_golomb_unsigned(p_strm_data,
							       &value);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			p_pic_param_set->slice_group_change_rate = value + 1;
			/* param value checked in _check_pps() */
		} else if (p_pic_param_set->slice_group_map_type == 6) {
			tmp =
			    h264bsd_decode_exp_golomb_unsigned(p_strm_data,
							       &value);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			p_pic_param_set->pic_size_in_map_units = value + 1;

			if (p_pic_param_set->slice_group_id == NULL)
				return MEMORY_ALLOCATION_ERROR;

			/* determine number of bits needed to represent range
			 * [0, num_slice_groups) */
			tmp =
			    _ceil_log2_num_slice_groups
			    [p_pic_param_set->num_slice_groups - 1];

			for (i = 0; i < p_pic_param_set->pic_size_in_map_units;
			     i++) {
				p_pic_param_set->slice_group_id[i] =
				    h264bsd_get_bits(p_strm_data, tmp);
				if (p_pic_param_set->slice_group_id[i] >=
				    p_pic_param_set->num_slice_groups) {
					ERR_PRINT("slice_group_id");
					return ROCKCHIP_NOK;
				}
			}
		}
	}

	/* num_ref_idx_l0_active_minus1 */
	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	if (value > 31) {
		ERR_PRINT("num_ref_idx_l0_active_minus1");
		return ROCKCHIP_NOK;
	}
	p_pic_param_set->num_ref_idx_l0_active = value + 1;

	/* num_ref_idx_l1_active_minus1 */
	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	if (value > 31) {
		ERR_PRINT("num_ref_idx_l1_active_minus1");
		return ROCKCHIP_NOK;
	}
	p_pic_param_set->num_ref_idx_l1_active = value + 1;

	/* weighted_pred_flag, this shall be 0 for baseline profile */
	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;
	p_pic_param_set->weighted_pred_flag = tmp;

	/* weighted_bipred_idc */
	tmp = h264bsd_get_bits(p_strm_data, 2);
	if (tmp > 2) {
		ERR_PRINT("weighted_bipred_idc");
		return ROCKCHIP_NOK;
	}
	p_pic_param_set->weighted_bi_pred_idc = tmp;

	/* pic_init_qp_minus26 */
	tmp = h264bsd_decode_exp_golomb_signed(p_strm_data, &itmp);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	if ((itmp < -26) || (itmp > 25)) {
		ERR_PRINT("pic_init_qp_minus26");
		return ROCKCHIP_NOK;
	}
	p_pic_param_set->pic_init_qp = (u32) (itmp + 26);

	/* pic_init_qs_minus26 */
	tmp = h264bsd_decode_exp_golomb_signed(p_strm_data, &itmp);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	if ((itmp < -26) || (itmp > 25)) {
		ERR_PRINT("pic_init_qs_minus26");
		return ROCKCHIP_NOK;
	}

	tmp = h264bsd_decode_exp_golomb_signed(p_strm_data, &itmp);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	if ((itmp < -12) || (itmp > 12)) {
		ERR_PRINT("chroma_qp_index_offset");
		return ROCKCHIP_NOK;
	}
	p_pic_param_set->chroma_qp_index_offset = itmp;

	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;
	p_pic_param_set->deblocking_filter_control_present_flag =
	    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;
	p_pic_param_set->constrained_intra_pred_flag =
	    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;
	p_pic_param_set->redundant_pic_cnt_present_flag =
	    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

	if (h264bsd_more_rbsp_data(p_strm_data)) {
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		p_pic_param_set->transform8x8_flag = tmp;
		/* pic_scaling_matrix_present_flag */
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		p_pic_param_set->scaling_matrix_present_flag = tmp;
		if (tmp) {
			for (i = 0;
			     i < 6 + 2 * p_pic_param_set->transform8x8_flag;
			     i++) {
				tmp = h264bsd_get_bits(p_strm_data, 1);
				p_pic_param_set->scaling_list_present[i] = tmp;
				if (tmp) {
					_scaling_list(p_pic_param_set->
						      scaling_list, p_strm_data,
						      i);
				} else
					_fallback_scaling
					    (p_pic_param_set->scaling_list, i);
			}
		}
		tmp = h264bsd_decode_exp_golomb_signed(p_strm_data, &itmp);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		if ((itmp < -12) || (itmp > 12)) {
			ERR_PRINT("second_chroma_qp_index_offset");
			return ROCKCHIP_NOK;
		}
		p_pic_param_set->chroma_qp_index_offset2 = itmp;
	} else {
		p_pic_param_set->scaling_matrix_present_flag = 0;
		p_pic_param_set->transform8x8_flag = 0;
		p_pic_param_set->chroma_qp_index_offset2 =
		    p_pic_param_set->chroma_qp_index_offset;
	}

	tmp = h264bsd_rbsp_trailing_bits(p_strm_data);

	/* ignore possible errors in trailing bits of parameters sets */
	return ROCKCHIP_OK;
}
