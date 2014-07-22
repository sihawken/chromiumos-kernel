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
-          h264bsdDecodeVuiParameters
-          h264bsdDecodeHrdParameters
-
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include <linux/vmalloc.h>

#include "../include/dwl.h"
#include "../include/h264hwd_vui.h"
#include "../include/basetype.h"
#include "../include/h264hwd_vlc.h"
#include "../include/h264hwd_stream.h"
#include "../include/h264hwd_util.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

#define MAX_DPB_SIZE	16
#define MAX_BR       240000	/* for level 5.1 */
#define MAX_CPB      240000	/* for level 5.1 */

/*----------------------------------------------------------------------------
    4. Local function prototypes
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
-
-  Function: h264bsdDecodeVuiParameters
-
-      Functional description:
-          Decode VUI parameters from the stream. See standard for details.
-
-      Inputs:
-          pStrmData       pointer to stream data structure
-
-      Outputs:
-          pVuiParameters  decoded information is stored here
-
-      Returns:
-          ROCKCHIP_OK       success
-          ROCKCHIP_NOK      invalid stream data or end of stream
-
----------------------------------------------------------------------------*/

u32 h264bsd_decode_vui_parameters(struct strm_data_t *p_strm_data,
				  struct vui_parameters_t *p_vui_parameters)
{
	u32 tmp;

	ASSERT(p_strm_data);
	ASSERT(p_vui_parameters);

	memset(p_vui_parameters, 0, sizeof(struct vui_parameters_t));

	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return END_OF_STREAM;
	p_vui_parameters->aspect_ratio_present_flag =
	    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

	if (p_vui_parameters->aspect_ratio_present_flag) {
		tmp = h264bsd_get_bits(p_strm_data, 8);
		if (tmp == END_OF_STREAM)
			return END_OF_STREAM;
		p_vui_parameters->aspect_ratio_idc = tmp;

		if (p_vui_parameters->aspect_ratio_idc ==
		    ASPECT_RATIO_EXTENDED_SAR) {
			tmp = h264bsd_get_bits(p_strm_data, 16);
			if (tmp == END_OF_STREAM)
				return END_OF_STREAM;
			p_vui_parameters->sar_width = tmp;

			tmp = h264bsd_get_bits(p_strm_data, 16);
			if (tmp == END_OF_STREAM)
				return END_OF_STREAM;
			p_vui_parameters->sar_height = tmp;
		}
	}

	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return END_OF_STREAM;
	p_vui_parameters->overscan_info_present_flag =
	    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

	if (p_vui_parameters->overscan_info_present_flag) {
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return END_OF_STREAM;
		p_vui_parameters->overscan_appropriate_flag =
		    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;
	}

	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return END_OF_STREAM;
	p_vui_parameters->video_signal_type_present_flag =
	    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

	if (p_vui_parameters->video_signal_type_present_flag) {
		tmp = h264bsd_get_bits(p_strm_data, 3);
		if (tmp == END_OF_STREAM)
			return END_OF_STREAM;
		p_vui_parameters->video_format = tmp;

		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return END_OF_STREAM;
		p_vui_parameters->video_full_range_flag =
		    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return END_OF_STREAM;
		p_vui_parameters->colour_description_present_flag =
		    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

		if (p_vui_parameters->colour_description_present_flag) {
			tmp = h264bsd_get_bits(p_strm_data, 8);
			if (tmp == END_OF_STREAM)
				return END_OF_STREAM;
			p_vui_parameters->colour_primaries = tmp;

			tmp = h264bsd_get_bits(p_strm_data, 8);
			if (tmp == END_OF_STREAM)
				return END_OF_STREAM;
			p_vui_parameters->transfer_characteristics = tmp;

			tmp = h264bsd_get_bits(p_strm_data, 8);
			if (tmp == END_OF_STREAM)
				return END_OF_STREAM;
			p_vui_parameters->matrix_coefficients = tmp;
		} else {
			p_vui_parameters->colour_primaries = 2;
			p_vui_parameters->transfer_characteristics = 2;
			p_vui_parameters->matrix_coefficients = 2;
		}
	} else {
		p_vui_parameters->video_format = 5;
		p_vui_parameters->colour_primaries = 2;
		p_vui_parameters->transfer_characteristics = 2;
		p_vui_parameters->matrix_coefficients = 2;
	}

	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return END_OF_STREAM;
	p_vui_parameters->chroma_loc_info_present_flag =
	    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

	if (p_vui_parameters->chroma_loc_info_present_flag) {
		tmp = h264bsd_decode_exp_golomb_unsigned
			(p_strm_data,
			 &p_vui_parameters->chroma_sample_loc_type_top_field);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		if (p_vui_parameters->chroma_sample_loc_type_top_field > 5)
			return END_OF_STREAM;

		tmp = h264bsd_decode_exp_golomb_unsigned
		    (p_strm_data,
		     &p_vui_parameters->chroma_sample_loc_type_bottom_field);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		if (p_vui_parameters->chroma_sample_loc_type_bottom_field > 5)
			return END_OF_STREAM;
	}

	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return END_OF_STREAM;
	p_vui_parameters->timing_info_present_flag =
	    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

	if (p_vui_parameters->timing_info_present_flag) {
		tmp = h264bsd_show_bits(p_strm_data, 32);
		if (h264bsd_flush_bits(p_strm_data, 32) == END_OF_STREAM)
			return END_OF_STREAM;
#ifdef ROCKCHIP_PEDANTIC_MODE
		if (tmp == 0)
			return ROCKCHIP_NOK;
#endif				/* ROCKCHIP_PEDANTIC_MODE */
		p_vui_parameters->num_units_in_tick = tmp;

		tmp = h264bsd_show_bits(p_strm_data, 32);
		if (h264bsd_flush_bits(p_strm_data, 32) == END_OF_STREAM)
			return END_OF_STREAM;
#ifdef ROCKCHIP_PEDANTIC_MODE
		if (tmp == 0)
			return ROCKCHIP_NOK;
#endif				/* ROCKCHIP_PEDANTIC_MODE */
		p_vui_parameters->time_scale = tmp;

		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return END_OF_STREAM;
		p_vui_parameters->fixed_frame_rate_flag =
		    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;
	}

	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return END_OF_STREAM;
	p_vui_parameters->nal_hrd_parameters_present_flag =
	    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

	if (p_vui_parameters->nal_hrd_parameters_present_flag) {
		tmp = h264bsd_decode_hrd_parameters
			(p_strm_data, &p_vui_parameters->nal_hrd_parameters);
		if (tmp != ROCKCHIP_OK)
			/* ignore error */
			return ROCKCHIP_OK;
	} else {
		p_vui_parameters->nal_hrd_parameters.cpb_cnt = 1;
		/* _maxBR and _maxCPB should be the values correspondig
		 * to the level_idc in the SPS containing these VUI
		 * parameters. _however, these values are not used
		 * anywhere and maximum for any level will be used here */
		p_vui_parameters->nal_hrd_parameters.bit_rate_value[0] =
		    1200 * MAX_BR + 1;
		p_vui_parameters->nal_hrd_parameters.cpb_size_value[0] =
		    1200 * MAX_CPB + 1;
		p_vui_parameters->nal_hrd_parameters.
		    initial_cpb_removal_delay_length = 24;
		p_vui_parameters->nal_hrd_parameters.cpb_removal_delay_length =
		    24;
		p_vui_parameters->nal_hrd_parameters.dpb_output_delay_length =
		    24;
		p_vui_parameters->nal_hrd_parameters.time_offset_length = 24;
	}

	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return END_OF_STREAM;
	p_vui_parameters->vcl_hrd_parameters_present_flag =
	    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

	if (p_vui_parameters->vcl_hrd_parameters_present_flag) {
		tmp = h264bsd_decode_hrd_parameters
			(p_strm_data, &p_vui_parameters->vcl_hrd_parameters);
		if (tmp != ROCKCHIP_OK)
			/* ignore error */
			return ROCKCHIP_OK;
	} else {
		p_vui_parameters->vcl_hrd_parameters.cpb_cnt = 1;
		/* _maxBR and _maxCPB should be the values correspondig to
		 * the level_idc in the SPS containing these VUI parameters
		 * _however, these values are not used anywhere and maximum
		 * for any level will be used here */
		p_vui_parameters->vcl_hrd_parameters.bit_rate_value[0] =
		    1000 * MAX_BR + 1;
		p_vui_parameters->vcl_hrd_parameters.cpb_size_value[0] =
		    1000 * MAX_CPB + 1;
		p_vui_parameters->vcl_hrd_parameters.
		    initial_cpb_removal_delay_length = 24;
		p_vui_parameters->vcl_hrd_parameters.cpb_removal_delay_length =
		    24;
		p_vui_parameters->vcl_hrd_parameters.dpb_output_delay_length =
		    24;
		p_vui_parameters->vcl_hrd_parameters.time_offset_length = 24;
	}

	if (p_vui_parameters->nal_hrd_parameters_present_flag ||
	    p_vui_parameters->vcl_hrd_parameters_present_flag) {
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return END_OF_STREAM;
		p_vui_parameters->low_delay_hrd_flag =
		    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;
	}

	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return END_OF_STREAM;
	p_vui_parameters->pic_struct_present_flag =
	    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

	tmp = h264bsd_get_bits(p_strm_data, 1);
	if (tmp == END_OF_STREAM)
		return END_OF_STREAM;
	p_vui_parameters->bitstream_restriction_flag =
	    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

	if (p_vui_parameters->bitstream_restriction_flag) {
		int vuistate = 0;
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return END_OF_STREAM;
		p_vui_parameters->motion_vectors_over_pic_boundaries_flag =
		    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

		tmp = h264bsd_decode_exp_golomb_unsigned
		    (p_strm_data, &p_vui_parameters->max_bytes_per_pic_denom);
		if (tmp != ROCKCHIP_OK)
			vuistate = 1;	/*return ROCKCHIP_OK;*/

#ifdef ROCKCHIP_PEDANTIC_MODE
		if (p_vui_parameters->max_bytes_per_pic_denom > 16)
			return ROCKCHIP_NOK;
#endif				/* ROCKCHIP_PEDANTIC_MODE */

		tmp = h264bsd_decode_exp_golomb_unsigned
		    (p_strm_data, &p_vui_parameters->max_bits_per_mb_denom);
		if (tmp != ROCKCHIP_OK)
			vuistate = 1;	/*return ROCKCHIP_OK;*/
#ifdef ROCKCHIP_PEDANTIC_MODE
		if (p_vui_parameters->max_bits_per_mb_denom > 16)
			return ROCKCHIP_NOK;
#endif				/* ROCKCHIP_PEDANTIC_MODE */

		tmp = h264bsd_decode_exp_golomb_unsigned
		    (p_strm_data,
		     &p_vui_parameters->log2_max_mv_length_horizontal);
		if (tmp != ROCKCHIP_OK)
			vuistate = 1;	/*return ROCKCHIP_OK;*/
#ifdef ROCKCHIP_PEDANTIC_MODE
		if (p_vui_parameters->log2_max_mv_length_horizontal > 16)
			return ROCKCHIP_NOK;
#endif				/* ROCKCHIP_PEDANTIC_MODE */

		tmp = h264bsd_decode_exp_golomb_unsigned
		    (p_strm_data,
		     &p_vui_parameters->log2_max_mv_length_vertical);
		if (tmp != ROCKCHIP_OK)
			vuistate = 1;	/*return ROCKCHIP_OK;*/
#ifdef ROCKCHIP_PEDANTIC_MODE
		if (p_vui_parameters->log2_max_mv_length_vertical > 16)
			return ROCKCHIP_NOK;
#endif				/* ROCKCHIP_PEDANTIC_MODE */

		tmp = h264bsd_decode_exp_golomb_unsigned
		    (p_strm_data, &p_vui_parameters->num_reorder_frames);
		if (tmp != ROCKCHIP_OK)
			vuistate = 1;	/*return ROCKCHIP_OK;*/

		tmp = h264bsd_decode_exp_golomb_unsigned
		    (p_strm_data, &p_vui_parameters->max_dec_frame_buffering);
		if (tmp != ROCKCHIP_OK)
			vuistate = 1;	/*return ROCKCHIP_OK;*/

		if (vuistate) {
			p_vui_parameters->
			    motion_vectors_over_pic_boundaries_flag =
			    ROCKCHIP_TRUE;
			p_vui_parameters->max_bytes_per_pic_denom = 2;
			p_vui_parameters->max_bits_per_mb_denom = 1;
			p_vui_parameters->log2_max_mv_length_horizontal = 16;
			p_vui_parameters->log2_max_mv_length_vertical = 16;
			p_vui_parameters->num_reorder_frames = MAX_DPB_SIZE;
			p_vui_parameters->max_dec_frame_buffering =
			    MAX_DPB_SIZE;
		}
	} else {
		p_vui_parameters->motion_vectors_over_pic_boundaries_flag =
		    ROCKCHIP_TRUE;
		p_vui_parameters->max_bytes_per_pic_denom = 2;
		p_vui_parameters->max_bits_per_mb_denom = 1;
		p_vui_parameters->log2_max_mv_length_horizontal = 16;
		p_vui_parameters->log2_max_mv_length_vertical = 16;
		p_vui_parameters->num_reorder_frames = MAX_DPB_SIZE;
		p_vui_parameters->max_dec_frame_buffering = MAX_DPB_SIZE;
	}

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-  _function: h264bsd_decode_hrd_parameters
-
-      _functional description:
-          _decode HRD parameters from the stream. _see standard for details.
-
-      _inputs:
-          p_strm_data       pointer to stream data structure
-
-      _outputs:
-          p_hrd_parameters  decoded information is stored here
-
-      _returns:
-          ROCKCHIP_OK       success
-          ROCKCHIP_NOK      invalid stream data
-
-----------------------------------------------------------------------------*/

u32 h264bsd_decode_hrd_parameters(struct strm_data_t *p_strm_data,
				  struct hrd_parameters_t *p_hrd_parameters)
{
	u32 tmp, i;

	ASSERT(p_strm_data);
	ASSERT(p_hrd_parameters);

	tmp = h264bsd_decode_exp_golomb_unsigned
		(p_strm_data, &p_hrd_parameters->cpb_cnt);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	/* cpb_count = cpb_cnt_minus1 + 1 */
	p_hrd_parameters->cpb_cnt++;
	if (p_hrd_parameters->cpb_cnt > MAX_CPB_CNT)
		return ROCKCHIP_NOK;

	tmp = h264bsd_get_bits(p_strm_data, 4);
	if (tmp == END_OF_STREAM)
		return END_OF_STREAM;
	p_hrd_parameters->bit_rate_scale = tmp;

	tmp = h264bsd_get_bits(p_strm_data, 4);
	if (tmp == END_OF_STREAM)
		return END_OF_STREAM;
	p_hrd_parameters->cpb_size_scale = tmp;

	for (i = 0; i < p_hrd_parameters->cpb_cnt; i++) {
		/* bit_rate_value_minus1 in the range [0, 2^32 - 2] */
		tmp = h264bsd_decode_exp_golomb_unsigned
			(p_strm_data, &p_hrd_parameters->bit_rate_value[i]);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		if (p_hrd_parameters->bit_rate_value[i] > 4294967294U)
			return ROCKCHIP_NOK;
		p_hrd_parameters->bit_rate_value[i]++;
		/* this may result in overflow, but this value is not used for
		 * anything */
		p_hrd_parameters->bit_rate_value[i] *=
		    1 << (6 + p_hrd_parameters->bit_rate_scale);

		/* cpb_size_value_minus1 in the range [0, 2^32 - 2] */
		tmp = h264bsd_decode_exp_golomb_unsigned
			(p_strm_data, &p_hrd_parameters->cpb_size_value[i]);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		if (p_hrd_parameters->cpb_size_value[i] > 4294967294U)
			return ROCKCHIP_NOK;
		p_hrd_parameters->cpb_size_value[i]++;
		/* this may result in overflow, but this value is not used for
		 * anything */
		p_hrd_parameters->cpb_size_value[i] *=
		    1 << (4 + p_hrd_parameters->cpb_size_scale);

		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return END_OF_STREAM;
		p_hrd_parameters->cbr_flag[i] =
		    (tmp == 1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;
	}

	tmp = h264bsd_get_bits(p_strm_data, 5);
	if (tmp == END_OF_STREAM)
		return END_OF_STREAM;
	p_hrd_parameters->initial_cpb_removal_delay_length = tmp + 1;

	tmp = h264bsd_get_bits(p_strm_data, 5);
	if (tmp == END_OF_STREAM)
		return END_OF_STREAM;
	p_hrd_parameters->cpb_removal_delay_length = tmp + 1;

	tmp = h264bsd_get_bits(p_strm_data, 5);
	if (tmp == END_OF_STREAM)
		return END_OF_STREAM;
	p_hrd_parameters->dpb_output_delay_length = tmp + 1;

	tmp = h264bsd_get_bits(p_strm_data, 5);
	if (tmp == END_OF_STREAM)
		return END_OF_STREAM;
	p_hrd_parameters->time_offset_length = tmp;

	return ROCKCHIP_OK;
}
