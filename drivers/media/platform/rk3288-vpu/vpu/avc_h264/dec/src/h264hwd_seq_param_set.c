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
    1. Include headers
-----------------------------------------------------------------------------*/

#include <linux/vmalloc.h>
#include <linux/slab.h>

#include "../include/h264hwd_seq_param_set.h"
#include "../include/h264hwd_util.h"
#include "../include/h264hwd_vlc.h"
#include "../include/h264hwd_vui.h"
#include "../include/h264hwd_cfg.h"
#include "../include/dwl.h"

#define ALOGE printk
#define ALOGV printk
#define ALOGW printk

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/* enumeration to indicate invalid return value from the
   get_dpb_size function */
enum { INVALID_DPB_SIZE = 0x7FFFFFFF };

const u32 default4x4_intra[16] = {
	6, 13, 13, 20, 20, 20, 28, 28, 28, 28, 32, 32, 32, 37, 37, 42
};
const u32 default4x4_inter[16] = {
	10, 14, 14, 20, 20, 20, 24, 24, 24, 24, 27, 27, 27, 30, 30, 34
};
const u32 default8x8_intra[64] = {
	6, 10, 10, 13, 11, 13, 16, 16, 16, 16, 18, 18, 18, 18, 18, 23,
	23, 23, 23, 23, 23, 25, 25, 25, 25, 25, 25, 25, 27, 27, 27, 27,
	27, 27, 27, 27, 29, 29, 29, 29, 29, 29, 29, 31, 31, 31, 31, 31,
	31, 33, 33, 33, 33, 33, 36, 36, 36, 36, 38, 38, 38, 40, 40, 42
};

const u32 default8x8_inter[64] = {
	9, 13, 13, 15, 13, 15, 17, 17, 17, 17, 19, 19, 19, 19, 19, 21,
	21, 21, 21, 21, 21, 22, 22, 22, 22, 22, 22, 22, 24, 24, 24, 24,
	24, 24, 24, 24, 25, 25, 25, 25, 25, 25, 25, 27, 27, 27, 27, 27,
	27, 28, 28, 28, 28, 28, 30, 30, 30, 30, 32, 32, 32, 33, 33, 35
};

static const u32 zig_zag4x4[16] = {
	0, 1, 4, 8, 5, 2, 3, 6, 9, 12, 13, 10, 7, 11, 14, 15
};

static const u32 zig_zag8x8[64] = {
	0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
	12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
	35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
	58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

/*----------------------------------------------------------------------------
    4. _local function prototypes
-----------------------------------------------------------------------------*/

static u32 _get_dpb_size(u32 pic_size_in_mbs, u32 level_idc);
static u32 _decode_mvc_extension(struct strm_data_t *p_strm_data,
				 struct seq_param_set_t *p_seq_param_set);

/*----------------------------------------------------------------------------
-
-   _function name: h264bsd_decode_seq_param_set
-
-       _functional description:
-           _decode sequence parameter set information from the stream.
-
-           _function allocates memory for offset_for_ref_frame array if
-           picture order count type is 1
-           and num_ref_frames_in_pic_order_cnt_cycle
-           is greater than zero.
-
-       _inputs:
-           p_strm_data       pointer to stream data structure
-
-       _outputs:
-           p_seq_param_set    decoded information is stored here
-
-       _returns:
-           ROCKCHIP_OK       success
-           ROCKCHIP_NOK      failure, invalid information or end of stream
-           MEMORY_ALLOCATION_ERROR for memory allocation failure
-
-----------------------------------------------------------------------------*/

void _scaling_list(u8 scaling_list[][64],
	struct strm_data_t *p_strm_data, u32 idx)
{
	u32 last_scale = 8, next_scale = 8;
	u32 i, size;
	u32 use_default = 0;
	s32 delta;
	const u32 *def_list[8] = {
		default4x4_intra, default4x4_intra, default4x4_intra,
		default4x4_inter, default4x4_inter, default4x4_inter,
		default8x8_intra, default8x8_inter
	};

	const u32 *zig_zag;

	size = idx < 6 ? 16 : 64;

	zig_zag = idx < 6 ? zig_zag4x4 : zig_zag8x8;

	for (i = 0; i < size; i++) {
		if (next_scale) {
			u32 tmp =
			    h264bsd_decode_exp_golomb_signed(p_strm_data,
							     &delta);
			(void)tmp;/* TODO: should we check for error here? */

			next_scale = (last_scale + delta + 256) & 0xFF;
			if (!i && !next_scale) {
				use_default = 1;
				break;
			}
		}
		scaling_list[idx][zig_zag[i]] =
		    next_scale ? next_scale : last_scale;
		last_scale = scaling_list[idx][zig_zag[i]];
	}

	if (use_default)
		for (i = 0; i < size; i++)
			scaling_list[idx][zig_zag[i]] = def_list[idx][i];
}

void _fallback_scaling(u8 scaling_list[][64], u32 idx)
{
	u32 i;

	ASSERT(idx < 8);

	switch (idx) {
	case 0:
		for (i = 0; i < 16; i++)
			scaling_list[idx][zig_zag4x4[i]] = default4x4_intra[i];
		break;
	case 3:
		for (i = 0; i < 16; i++)
			scaling_list[idx][zig_zag4x4[i]] = default4x4_inter[i];
		break;
	case 6:
		for (i = 0; i < 64; i++)
			scaling_list[idx][zig_zag8x8[i]] = default8x8_intra[i];
		break;
	case 7:
		for (i = 0; i < 64; i++)
			scaling_list[idx][zig_zag8x8[i]] = default8x8_inter[i];
		break;
	default:
		for (i = 0; i < 16; i++)
			scaling_list[idx][i] = scaling_list[idx - 1][i];
		break;
	}
}

u32 h264bsd_decode_seq_param_set(struct strm_data_t *p_strm_data,
				 struct seq_param_set_t *sps,
				 u32 mvc_flag)
{
	u32 tmp, i, value;

	ASSERT(p_strm_data);
	ASSERT(sps);

	memset(sps, 0, sizeof(struct seq_param_set_t));

	/* profile_idc */
	tmp = h264bsd_get_bits(p_strm_data, 8);
	if (tmp == END_OF_STREAM) {
		ERR_PRINT("eos occur\n");
		return ROCKCHIP_NOK;
	}
	if (tmp != 66)
		DEBUG_PRINT(("NOT BASELINE PROFILE %d\n", tmp));

	sps->profile_idc = tmp;

	/* constrained_set0_flag */
	tmp = h264bsd_get_bits(p_strm_data, 1);
	sps->constrained_set0_flag = tmp;
	/* constrained_set1_flag */
	tmp = h264bsd_get_bits(p_strm_data, 1);
	sps->constrained_set1_flag = tmp;
	/* constrained_set2_flag */
	tmp = h264bsd_get_bits(p_strm_data, 1);
	sps->constrained_set2_flag = tmp;
	/* constrained_set3_flag */
	tmp = h264bsd_get_bits(p_strm_data, 1);
	sps->constrained_set3_flag = tmp;
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;

	/* reserved_zero_4bits, values of these bits shall be ignored */
	tmp = h264bsd_get_bits(p_strm_data, 4);
	if (tmp == END_OF_STREAM) {
		ERR_PRINT("reserved_zero_4bits");
		return ROCKCHIP_NOK;
	}

	tmp = h264bsd_get_bits(p_strm_data, 8);
	if (tmp == END_OF_STREAM) {
		ERR_PRINT("level_idc");
		return ROCKCHIP_NOK;
	}
	sps->level_idc = tmp;

	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data,
						 &sps->
						 seq_parameter_set_id);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	if (sps->seq_parameter_set_id >= MAX_NUM_SEQ_PARAM_SETS) {
		ERR_PRINT("seq_param_set_id");
		return ROCKCHIP_NOK;
	}

	if (sps->profile_idc >= 100) {
		/* chroma_format_idc */
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		if (tmp > 1)
			return ROCKCHIP_NOK;
		sps->chroma_format_idc = value;
		if (sps->chroma_format_idc == 0)
			sps->mono_chrome = 1;
		/* residual_colour_transform_flag (skipped) */

		/* bit_depth_luma_minus8 */
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;

		/* bit_depth_chroma_minus8 */
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;

		/* qpprime_y_zero_transform_bypass_flag */
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;

		/* seq_scaling_matrix_present_flag */
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		sps->scaling_matrix_present_flag = tmp;
		if (tmp) {
			for (i = 0; i < 8; i++) {
				tmp = h264bsd_get_bits(p_strm_data, 1);
				sps->scaling_list_present[i] = tmp;
				if (tmp) {
					_scaling_list(sps->
						      scaling_list, p_strm_data,
						      i);
				} else
					_fallback_scaling
					    (sps->scaling_list, i);
			}
		}

	} else {
		sps->chroma_format_idc = 1;	/* 4:2:0 */
		sps->scaling_matrix_present_flag = 0;
	}

	/* log2_max_frame_num_minus4 */
	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
	if (tmp != ROCKCHIP_OK) {
		ERR_PRINT("log2_max_frame_num_minus4");
		return tmp;
	}
	if (value > 12) {
		ERR_PRINT("log2_max_frame_num_minus4");
		return ROCKCHIP_NOK;
	}
	/* max_frame_num = 2^(log2_max_frame_num_minus4 + 4) */
	sps->max_frame_num = 1 << (value + 4);

	/* valid POC types are 0, 1 and 2 */
	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
	if (tmp != ROCKCHIP_OK) {
		ERR_PRINT("pic_order_cnt_type");
		return tmp;
	}
	if (value > 2) {
		ERR_PRINT("pic_order_cnt_type");
		return ROCKCHIP_NOK;
	}
	sps->pic_order_cnt_type = value;

	if (sps->pic_order_cnt_type == 0) {
		/* log2_max_pic_order_cnt_lsb_minus4 */
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		if (value > 12) {
			ERR_PRINT("log2_max_pic_order_cnt_lsb_minus4");
			return ROCKCHIP_NOK;
		}
		/* max_pic_order_cnt_lsb =
		   2^(log2_max_pic_order_cnt_lsb_minus4 + 4) */
		sps->max_pic_order_cnt_lsb = 1 << (value + 4);
	} else if (sps->pic_order_cnt_type == 1) {
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		sps->delta_pic_order_always_zero_flag =
		    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

		tmp = h264bsd_decode_exp_golomb_signed
			(p_strm_data, &sps->offset_for_non_ref_pic);
		if (tmp != ROCKCHIP_OK)
			return tmp;

		tmp = h264bsd_decode_exp_golomb_signed
			(p_strm_data, &sps->offset_for_top_to_bottom_field);
		if (tmp != ROCKCHIP_OK)
			return tmp;

		tmp = h264bsd_decode_exp_golomb_unsigned
			(p_strm_data,
			 &sps->num_ref_frames_in_pic_order_cnt_cycle);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		if (sps->num_ref_frames_in_pic_order_cnt_cycle > 255) {
			ERR_PRINT("num_ref_frames_in_pic_order_cnt_cycle");
			return ROCKCHIP_NOK;
		}

		if (sps->num_ref_frames_in_pic_order_cnt_cycle) {
			/* NOTE: _this has to be freed somewhere! */
			if (sps->offset_for_ref_frame == NULL)
				return MEMORY_ALLOCATION_ERROR;

			for (i = 0;
			     i < sps->num_ref_frames_in_pic_order_cnt_cycle;
			     i++) {
				tmp = h264bsd_decode_exp_golomb_signed
					(p_strm_data,
					 sps->offset_for_ref_frame + i);
				if (tmp != ROCKCHIP_OK)
					return tmp;
			}
		}
	}

	tmp = h264bsd_decode_exp_golomb_unsigned
		(p_strm_data, &sps->num_ref_frames);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	if (sps->num_ref_frames > MAX_NUM_REF_PICS) {
		ERR_PRINT("num_ref_frames");
		return ROCKCHIP_NOK;
	}
	if (sps->num_ref_frames == 0) {
		ALOGW("warning: num_ref_frames is zero, it will be set to 1");
		sps->num_ref_frames = 1;
	}

	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;
	sps->gaps_in_frame_num_value_allowed_flag =
	    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	sps->pic_width_in_mbs = value + 1;

	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	sps->pic_height_in_mbs = value + 1;

	/* frame_mbs_only_flag, shall be 1 for baseline profile */
	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;
	sps->frm_mbs_only_flag = tmp;

	if (!sps->frm_mbs_only_flag) {
		sps->mb_adaptive_frame_field_flag =
		    h264bsd_get_bits(p_strm_data, 1);
		sps->pic_height_in_mbs *= 2;
	}

	/* direct_8x8_inference_flag */
	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;
	sps->direct8x8_inference_flag = tmp;

	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;
	sps->frame_cropping_flag =
	    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

	if (sps->frame_cropping_flag) {
		tmp = h264bsd_decode_exp_golomb_unsigned
			(p_strm_data, &sps->frame_crop_left_offset);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		tmp = h264bsd_decode_exp_golomb_unsigned
			(p_strm_data, &sps->frame_crop_right_offset);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		tmp = h264bsd_decode_exp_golomb_unsigned
			(p_strm_data, &sps->frame_crop_top_offset);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		tmp = h264bsd_decode_exp_golomb_unsigned
			(p_strm_data, &sps->frame_crop_bottom_offset);
		if (tmp != ROCKCHIP_OK)
			return tmp;

		/* check that frame cropping params are valid, parameters shall
		 * specify non-negative area within the original picture */
		if (((s32) sps->frame_crop_left_offset >
		     (8 * (s32) sps->pic_width_in_mbs -
		      ((s32) sps->frame_crop_right_offset + 1))) ||
		    ((s32) sps->frame_crop_top_offset >
		     (8 * (s32) sps->pic_height_in_mbs -
			     ((s32) sps->frame_crop_bottom_offset + 1)))) {
			ERR_PRINT("frame_cropping");
			return ROCKCHIP_NOK;
		}
	}

	/* check that image dimensions and level_idc match */
	tmp = sps->pic_width_in_mbs * sps->pic_height_in_mbs;
	value = _get_dpb_size(tmp, sps->level_idc);
	if (value == INVALID_DPB_SIZE || sps->num_ref_frames > value) {
		DEBUG_PRINT(("WARN! invalid DPB size based on SPS level!\n"));
		DEBUG_PRINT(("WARN! using num_ref_frames =%d for DPB size!\n",
			     sps->num_ref_frames));
		/* set max_dpb_size to 1 if num_ref_frames is zero */
		value = sps->num_ref_frames ? sps->num_ref_frames : 1;
	}
	sps->max_dpb_size = value;

	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;
	sps->vui_parameters_present_flag =
	    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

	/* VUI */
	if (sps->vui_parameters_present_flag) {
		sps->vui_parameters = kzalloc(sizeof(struct vui_parameters_t),
			GFP_KERNEL);

		if (sps->vui_parameters == NULL)
			return MEMORY_ALLOCATION_ERROR;
		tmp =
		    h264bsd_decode_vui_parameters(p_strm_data,
						  sps->
						  vui_parameters);
		if (tmp == END_OF_STREAM) {
			sps->vui_parameters->
			    bitstream_restriction_flag |= 1;
			sps->vui_parameters->
			    max_dec_frame_buffering =
			    sps->max_dpb_size;
		} else if (tmp != ROCKCHIP_OK) {
			return tmp;
		}
		/* check num_reorder_frames and max_dec_frame_buffering */
		if (sps->vui_parameters->bitstream_restriction_flag) {
			if (sps->vui_parameters->num_reorder_frames >
			    sps->vui_parameters->max_dec_frame_buffering ||
			    sps->vui_parameters->max_dec_frame_buffering <
			    sps->num_ref_frames ||
			    sps->vui_parameters->max_dec_frame_buffering >
			    sps->max_dpb_size) {
				ERR_PRINT("not valid");
				/*return ROCKCHIP_NOK; */
				sps->vui_parameters->num_reorder_frames =
				    sps->vui_parameters->
					max_dec_frame_buffering;
			}

			/* standard says that "the sequence shall
			 * not require a DPB with size of more than
			 * max(1, max_dec_frame_buffering) */
			sps->max_dpb_size =
				MAX(1,
				    sps->vui_parameters->
					max_dec_frame_buffering);
		}
	}

	if (mvc_flag) {
		if (sps->profile_idc == 118 || sps->profile_idc == 128) {
			/* bit_equal_to_one */
			tmp = h264bsd_get_bits(p_strm_data, 1);
			tmp = _decode_mvc_extension(p_strm_data, sps);
			if (tmp != ROCKCHIP_OK)
				return tmp;
		}

		/* additional_extensirk_flag, shall be zero */
		tmp = h264bsd_get_bits(p_strm_data, 1);
		/* TODO: skip rest of the stuff if equal to 1 */
	}

	tmp = h264bsd_rbsp_trailing_bits(p_strm_data);

	/* ignore possible errors in trailing bits of parameters sets */
	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-  _function: _get_dpb_size
-
-      _functional description:
-          _get size of the DPB in frames. _size is determined based on the
-          picture size and _maxDPB for the specified level. _these determine
-          how many pictures may fit into to the buffer. _however, the size
-          is also limited to a maximum of 16 frames and therefore function
-          returns the minimum of the determined size and 16.
-
-      _inputs:
-          pic_size_in_mbs    number of macroblocks in the picture
-          level_idc        indicates the level
-
-      _outputs:
-          none
-
-      _returns:
-          size of the DPB in frames
-          INVALID_DPB_SIZE when invalid level_idc specified or pic_size_in_mbs
-          is higher than supported by the level in question
-
-----------------------------------------------------------------------------*/

u32 _get_dpb_size(u32 pic_size_in_mbs, u32 level_idc)
{
	u32 tmp;
	u32 max_pic_size_in_mbs;

	ASSERT(pic_size_in_mbs);

	/* use tmp as the size of the DPB in bytes, computes as 1024 * maxDPB
	 * (from table A-1 in _annex A) */
	switch (level_idc) {
	case 10:
		tmp = 152064;
		max_pic_size_in_mbs = 99;
		break;

	case 11:
		tmp = 345600;
		max_pic_size_in_mbs = 396;
		break;

	case 12:
		tmp = 912384;
		max_pic_size_in_mbs = 396;
		break;

	case 13:
		tmp = 912384;
		max_pic_size_in_mbs = 396;
		break;

	case 20:
		tmp = 912384;
		max_pic_size_in_mbs = 396;
		break;

	case 21:
		tmp = 1824768;
		max_pic_size_in_mbs = 792;
		break;

	case 22:
		tmp = 3110400;
		max_pic_size_in_mbs = 1620;
		break;

	case 30:
		tmp = 3110400;
		max_pic_size_in_mbs = 1620;
		break;

	case 31:
		tmp = 6912000;
		max_pic_size_in_mbs = 3600;
		break;

	case 32:
		tmp = 7864320;
		max_pic_size_in_mbs = 5120;
		break;

	case 40:
		tmp = 12582912;
		max_pic_size_in_mbs = 8192;
		break;

	case 41:
		tmp = 12582912;
		max_pic_size_in_mbs = 8192;
		break;

	case 42:
		tmp = 12582912;
		max_pic_size_in_mbs = 8192;
		break;

	case 50:
		/* standard says 42301440 here, but corrigendum "corrects"
		 * this to 42393600 */
		tmp = 42393600;
		max_pic_size_in_mbs = 22080;
		break;

	case 51:
		tmp = 70778880;
		max_pic_size_in_mbs = 36864;
		break;

	default:
		return INVALID_DPB_SIZE;
	}

	/* this is not "correct" return value! _however, it results in error in
	 * decoding and this was easiest place to check picture size */
	if (pic_size_in_mbs > max_pic_size_in_mbs)
		return INVALID_DPB_SIZE;

	tmp /= (pic_size_in_mbs * 384);

	return MIN(tmp, 16);
}

/*----------------------------------------------------------------------------
-
-    _function name: h264bsd_compare_seq_param_sets
-
-        _functional description:
-            _compare two sequence parameter sets.
-
-        _inputs:
-            p_sps1   pointer to a sequence parameter set
-            p_sps2   pointer to another sequence parameter set
-
-        _outputs:
-            0       sequence parameter sets are equal
-            1       otherwise
-
-----------------------------------------------------------------------------*/

u32 h264bsd_compare_seq_param_sets(struct seq_param_set_t *p_sps1,
				   struct seq_param_set_t *p_sps2)
{
	u32 i;
	u32 num_ref_frms1 = p_sps1->num_ref_frames_in_pic_order_cnt_cycle;
	u32 num_ref_frms2 = p_sps2->num_ref_frames_in_pic_order_cnt_cycle;
	u32 delta1 = p_sps1->delta_pic_order_always_zero_flag;
	u32 delta2 = p_sps2->delta_pic_order_always_zero_flag;
	u32 ofs_t2b1 = p_sps1->offset_for_top_to_bottom_field;
	u32 ofs_t2b2 = p_sps2->offset_for_top_to_bottom_field;

	ASSERT(p_sps1);
	ASSERT(p_sps2);

	/* first compare parameters whose existence does not depend on other
	 * parameters and only compare the rest of the params
	 * if these are equal */
	if (p_sps1->profile_idc == p_sps2->profile_idc &&
	    p_sps1->level_idc == p_sps2->level_idc &&
	    p_sps1->max_frame_num == p_sps2->max_frame_num &&
	    p_sps1->pic_order_cnt_type == p_sps2->pic_order_cnt_type &&
	    p_sps1->num_ref_frames == p_sps2->num_ref_frames &&
	    p_sps1->gaps_in_frame_num_value_allowed_flag ==
	    p_sps2->gaps_in_frame_num_value_allowed_flag &&
	    p_sps1->pic_width_in_mbs == p_sps2->pic_width_in_mbs &&
	    p_sps1->pic_height_in_mbs == p_sps2->pic_height_in_mbs &&
	    p_sps1->frame_cropping_flag == p_sps2->frame_cropping_flag &&
	    p_sps1->frm_mbs_only_flag == p_sps2->frm_mbs_only_flag &&
	    p_sps1->vui_parameters_present_flag ==
	    p_sps2->vui_parameters_present_flag &&
	    p_sps1->scaling_matrix_present_flag ==
	    p_sps2->scaling_matrix_present_flag) {
		if (p_sps1->pic_order_cnt_type == 0) {
			if (p_sps1->max_pic_order_cnt_lsb !=
			    p_sps2->max_pic_order_cnt_lsb)
				return 1;
		} else if (p_sps1->pic_order_cnt_type == 1) {
			if (delta1 != delta2 ||
			    p_sps1->offset_for_non_ref_pic !=
			    p_sps2->offset_for_non_ref_pic ||
			    ofs_t2b1 != ofs_t2b2 ||
			    num_ref_frms1 != num_ref_frms2) {
				return 1;
			} else {
				for (i = 0; i < num_ref_frms1; i++)
					if (p_sps1->offset_for_ref_frame[i] !=
					    p_sps2->offset_for_ref_frame[i]) {
						return 1;
					}
			}
		}
		if (p_sps1->frame_cropping_flag) {
			if (p_sps1->frame_crop_left_offset !=
			    p_sps2->frame_crop_left_offset ||
			    p_sps1->frame_crop_right_offset !=
			    p_sps2->frame_crop_right_offset ||
			    p_sps1->frame_crop_top_offset !=
			    p_sps2->frame_crop_top_offset ||
			    p_sps1->frame_crop_bottom_offset !=
			    p_sps2->frame_crop_bottom_offset) {
				return 1;
			}
		}

		if (!p_sps1->frm_mbs_only_flag)
			if (p_sps1->mb_adaptive_frame_field_flag !=
			    p_sps2->mb_adaptive_frame_field_flag)
				return 1;

		/* copy scaling matrices if used */
		if (p_sps1->scaling_matrix_present_flag) {
			u32 i, j;

			for (i = 0; i < 8; i++) {
				p_sps2->scaling_list_present[i] =
				    p_sps1->scaling_list_present[i];
				for (j = 0; j < 64; j++)
					p_sps2->scaling_list[i][j] =
					    p_sps1->scaling_list[i][j];
			}
		}

		return 0;
	}

	return 1;
}

u32 _decode_mvc_extension(struct strm_data_t *p_strm_data,
			  struct seq_param_set_t *p_seq_param_set)
{
	u32 tmp, i, j, k;
	u32 value, tmp_count, tmp_count1, tmp_count2;
	struct hrd_parameters_t hrd_params;

	ASSERT(p_strm_data);
	ASSERT(p_seq_param_set);

	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	p_seq_param_set->mvc.num_views = value + 1;
	/*
	   if (p_seq_param_set->mvc.num_views > MAX_NUM_VIEWS)
	   return ROCKCHIP_NOK;
	 */

	/* view_id */
	for (i = 0; i < p_seq_param_set->mvc.num_views; i++) {
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		if (i < MAX_NUM_VIEWS)
			p_seq_param_set->mvc.view_id[i] = value;
	}

	for (i = 1; i < p_seq_param_set->mvc.num_views; i++) {
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		/*p_seq_param_set->mvc.num_anchor_refsL0[i] = value; */
		tmp_count = value;
		for (j = 0; j < tmp_count; j++) {
			tmp =
			    h264bsd_decode_exp_golomb_unsigned(p_strm_data,
							       &value);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			/*p_seq_param_set->mvc.anchor_refL0[i][j] = value; */
		}

		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		/*p_seq_param_set->mvc.num_non_anchor_refsL0[i] = value; */
		tmp_count = value;
		for (j = 0; j < tmp_count; j++) {
			tmp =
			    h264bsd_decode_exp_golomb_unsigned(p_strm_data,
							       &value);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			/*p_seq_param_set->mvc.non_anchor_refL0[i][j] =
			  value; */
		}
	}

	for (i = 1; i < p_seq_param_set->mvc.num_views; i++) {
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		/*p_seq_param_set->mvc.num_anchor_refsL1[i] = value; */
		tmp_count = value;
		for (j = 0; j < tmp_count; j++) {
			tmp =
			    h264bsd_decode_exp_golomb_unsigned(p_strm_data,
							       &value);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			/*p_seq_param_set->mvc.anchor_refL1[i][j] = value; */
		}

		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		/*p_seq_param_set->mvc.num_non_anchor_refsL1[i] = value; */
		tmp_count = value;
		for (j = 0; j < tmp_count; j++) {
			tmp =
			    h264bsd_decode_exp_golomb_unsigned(p_strm_data,
							       &value);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			/*p_seq_param_set->mvc.non_anchor_refL1[i][j] =
			  value;*/
		}
	}

	/* num_level_values_signalled_minus1 */
	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	tmp_count = value + 1;
	for (i = 0; i < tmp_count; i++) {
		/* level_idc */
		tmp = h264bsd_get_bits(p_strm_data, 8);
		/* num_applicable_ops_minus1 */
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		tmp_count1 = value + 1;
		for (j = 0; j < tmp_count1; j++) {
			/* applicable_op_temporal_id  */
			tmp = h264bsd_get_bits(p_strm_data, 3);
			/* applicable_op_num_target_views_minus1 */
			tmp =
			    h264bsd_decode_exp_golomb_unsigned(p_strm_data,
							       &value);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			tmp_count2 = value + 1;
			for (k = 0; k < tmp_count2; k++) {
				/* applicable_op_target_view_id */
				tmp =
				    h264bsd_decode_exp_golomb_unsigned
				    (p_strm_data, &value);
			}
			/* applicable_op_num_views_minus1 */
			tmp =
			    h264bsd_decode_exp_golomb_unsigned(p_strm_data,
							       &value);
			if (tmp != ROCKCHIP_OK)
				return tmp;
		}
	}

	/* mvc_vui_parameters_present_flag */
	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == 1) {
		/* vui_mvc_num_ops_minus1 */
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		tmp_count = value + 1;
		for (i = 0; i < tmp_count; i++) {
			/* vui_mvc_temporal_id  */
			tmp = h264bsd_get_bits(p_strm_data, 3);
			/* vui_mvc_num_target_output_views_minus1 */
			tmp =
			    h264bsd_decode_exp_golomb_unsigned(p_strm_data,
							       &value);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			tmp_count1 = value + 1;
			for (k = 0; k < tmp_count1; k++) {
				/* vui_mvc_view_id */
				tmp =
				    h264bsd_decode_exp_golomb_unsigned
				    (p_strm_data, &value);
			}
			/* vui_mvc_timing_info_present_flag  */
			tmp = h264bsd_get_bits(p_strm_data, 1);
			if (tmp == 1) {
				/* vui_mvc_num_units_in_tick  */
				tmp = h264bsd_show_bits(p_strm_data, 32);
				if (h264bsd_flush_bits(p_strm_data, 32) ==
				    END_OF_STREAM)
					return END_OF_STREAM;
				/* vui_mvc_time_scale  */
				tmp = h264bsd_show_bits(p_strm_data, 32);
				if (h264bsd_flush_bits(p_strm_data, 32) ==
				    END_OF_STREAM)
					return END_OF_STREAM;
				/* vui_mvc_fixed_frame_rate_flag */
				tmp = h264bsd_get_bits(p_strm_data, 1);
			}

			j = 0;
			/* vui_mvc_nal_hrd_parameters_present_flag */
			tmp = h264bsd_get_bits(p_strm_data, 1);
			if (tmp == 1) {
				j = 1;
				tmp =
				    h264bsd_decode_hrd_parameters(p_strm_data,
								  &hrd_params);
			}

			/* vui_mvc_vcl_hrd_parameters_present_flag */
			tmp = h264bsd_get_bits(p_strm_data, 1);
			if (tmp == 1) {
				j = 1;
				tmp =
				    h264bsd_decode_hrd_parameters(p_strm_data,
								  &hrd_params);
			}

			if (j) {
				/* vui_mvc_low_delay_hrd_flag */
				tmp = h264bsd_get_bits(p_strm_data, 1);
			}
			/* vui_mvc_pic_struct_present_flag */
			tmp = h264bsd_get_bits(p_strm_data, 1);
		}
	}

	return ROCKCHIP_OK;
}
