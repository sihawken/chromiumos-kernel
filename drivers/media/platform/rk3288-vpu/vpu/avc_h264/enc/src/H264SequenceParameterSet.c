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
#include "../include/H264SequenceParameterSet.h"
#include "../include/H264NalUnit.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

#define MAX_LEVEL_INDEX		\
		(sizeof(H264_level_idc) / sizeof(*H264_level_idc))

/* max MV length is 128 horizontal and 64 vertical in quarter pixel
   resolution */
#define ALOG2_MAX_MV_LENGTH_HOR		7
#define ALOG2_MAX_MV_LENGTH_VER		6
#define EXTENDED_SAR			255

const u32 H264_level_idc[15] = {
	10, 11, 12, 13, 20, 21, 22, 30, 31, 32, 40, 41, 42, 50, 51
};

const u32 _h264_max_cpbs[15] = {
	210000, 600000, 1200000, 2400000, 2400000, 4800000, 4800000, 12000000,
	16800000, 24000000, 30000000, 75000000, 75000000, 162000000, 288000000
};

const u32 _h264_max_fs[15] = {
	99, 396, 396, 396, 396, 792, 1620, 1620,
	3600, 5120, 8192, 8192, 8192, 22080, 36864
};

/* sqrt(8*max_frame_size) is maximum width and height of specific level */
const u32 _h264_sqrt_max_fs8[15] = {
	28, 56, 56, 56, 56, 79, 113, 113, 169, 202, 256, 256, 256, 420, 543
};

const u32 _h264_max_mbps[15] = {
	1485, 3000, 6000, 11880, 11880, 19800, 20250, 40500,
	108000, 216000, 245760, 245760, 491520, 589824, 983040
};

const u32 _h264_max_br[15] = {
	76800, 230400, 460800, 921600, 2400000, 4800000, 4800000, 12000000,
	16800000, 24000000, 24000000, 60000000, 60000000, 162000000, 288000000
};

const u32 *_h264_seq_parameter_set_level_idc(void)
{
	return H264_level_idc;
}

const u32 *_h264_seq_parameter_set_max_cpbs(void)
{
	return _h264_max_cpbs;
}

const u32 *_h264_seq_parameter_set_max_fs(void)
{
	return _h264_max_fs;
}

const u32 *_h264_seq_parameter_set_sqrt_max_fs8(void)
{
	return _h264_sqrt_max_fs8;
}

const u32 *_h264_seq_parameter_set_max_mbps(void)
{
	return _h264_max_mbps;
}

const u32 *_h264_seq_parameter_set_max_br()
{
	return _h264_max_br;
}

/*----------------------------------------------------------------------------
    4. _local function prototypes
-----------------------------------------------------------------------------*/

static void _write_vui(struct stream_s *strm, struct vui_t *vui,
	s32 num_ref_frames);
static s32 _get_aspect_ratio_idc(s32 sar_width, s32 sar_height);
static void _update_vui_presence(struct sps_s *sps);

void _h264_seq_parameter_set_init(struct sps_s *sps)
{
	sps->byte_stream = ENCHW_YES;
	sps->profile_idc = 66;	/* 66 = baseline, 77 = main, 100 = high */
	sps->constraint_set0 = ENCHW_YES;
	sps->constraint_set1 = ENCHW_YES;
	sps->constraint_set2 = ENCHW_YES;
	sps->constraint_set3 = ENCHW_NO;

	sps->level_idc = 30;
	sps->seq_parameter_set_id = 0;
	sps->log2_max_frame_num_minus4 = (16 - 4);
	sps->pic_order_cnt_type = 2;

	sps->num_ref_frames = 1;
	sps->gaps_in_frame_num_value_allowed = ENCHW_NO;
	sps->pic_width_in_mbs_minus1 = 176 / 16 - 1;
	sps->pic_height_in_map_units_minus1 = 144 / 16 - 1;
	sps->frame_mbs_only = ENCHW_YES;
	sps->direct8x8_inference = ENCHW_YES;
	sps->frame_cropping = ENCHW_NO;
	sps->vui_parameters_present = ENCHW_YES;
	sps->vui.bit_stream_restriction_flag = 1;

	sps->vui.video_full_range = 0;
	sps->vui.sar_width = 0;
	sps->vui.sar_height = 0;

	sps->frame_crop_left_offset = 0;
	sps->frame_crop_right_offset = 0;
	sps->frame_crop_top_offset = 0;
	sps->frame_crop_bottom_offset = 0;

	return;
}

void _h264_seq_parameter_set(struct stream_s *stream, struct sps_s *sps)
{
	/* _nal unit syntax */
	_h264_nal_unit_hdr(stream, 1, SPSET, sps->byte_stream);

	_h264_nal_bits(stream, sps->profile_idc, 8);
	COMMENT("profile_idc");

	_h264_nal_bits(stream, (s32) sps->constraint_set0, 1);
	COMMENT("constraint_set0_flag");

	_h264_nal_bits(stream, (s32) sps->constraint_set1, 1);
	COMMENT("constraint_set1_flag");

	_h264_nal_bits(stream, (s32) sps->constraint_set2, 1);
	COMMENT("constraint_set2_flag");

	_h264_nal_bits(stream, (s32) sps->constraint_set3, 1);
	COMMENT("constraint_set3_flag");

	_h264_nal_bits(stream, 0, 4);
	COMMENT("reserved_zero_4bits");

	_h264_nal_bits(stream, sps->level_idc, 8);
	COMMENT("level_idc");

	_h264_exp_golomb_unsigned(stream, sps->seq_parameter_set_id);
	COMMENT("seq_parameter_set_id");

	if (sps->profile_idc >= 100) {
		_h264_exp_golomb_unsigned(stream, 1);
		COMMENT("chroma_format_idc");

		_h264_exp_golomb_unsigned(stream, 0);
		COMMENT("bit_depth_luma_minus8");

		_h264_exp_golomb_unsigned(stream, 0);
		COMMENT("bit_depth_chroma_minus8");

		_h264_nal_bits(stream, 0, 1);
		COMMENT("qpprime_y_zero_transform_bypass_flag");

		_h264_nal_bits(stream, 0, 1);
		COMMENT("seq_scaling_matrix_present_flag");
	}

	_h264_exp_golomb_unsigned(stream, sps->log2_max_frame_num_minus4);
	COMMENT("log2_max_frame_num_minus4");

	_h264_exp_golomb_unsigned(stream, sps->pic_order_cnt_type);
	COMMENT("pic_order_cnt_type");

	_h264_exp_golomb_unsigned(stream, sps->num_ref_frames);
	COMMENT("num_ref_frames");

	_h264_nal_bits(stream, (s32) sps->gaps_in_frame_num_value_allowed, 1);
	COMMENT("gaps_in_frame_num_value_allowed_flag");

	_h264_exp_golomb_unsigned(stream, sps->pic_width_in_mbs_minus1);
	COMMENT("pic_width_in_mbs_minus1");

	_h264_exp_golomb_unsigned(stream, sps->pic_height_in_map_units_minus1);
	COMMENT("pic_height_in_map_units_minus1");

	_h264_nal_bits(stream, (s32) sps->frame_mbs_only, 1);
	COMMENT("frame_mbs_only_flag");

	_h264_nal_bits(stream, (s32) sps->direct8x8_inference, 1);
	COMMENT("direct_8x8_inference_flag");

	_h264_nal_bits(stream, (s32) sps->frame_cropping, 1);
	COMMENT("frame_cropping_flag");

	/* _frame cropping parameters */
	if (sps->frame_cropping) {
		_h264_exp_golomb_unsigned(stream,
					  sps->frame_crop_left_offset);
		COMMENT("frame_crop_left_offset");
		_h264_exp_golomb_unsigned(stream,
					  sps->frame_crop_right_offset);
		COMMENT("frame_crop_right_offset");
		_h264_exp_golomb_unsigned(stream,
					  sps->frame_crop_top_offset);
		COMMENT("frame_crop_top_offset");
		_h264_exp_golomb_unsigned(stream,
					  sps->frame_crop_bottom_offset);
		COMMENT("frame_crop_bottom_offset");
	}

	_update_vui_presence(sps);

	_h264_nal_bits(stream, (s32)sps->vui_parameters_present, 1);
	COMMENT("vui_parameters_present_flag");

	if (sps->vui_parameters_present == ENCHW_YES)
		_write_vui(stream, &sps->vui, sps->num_ref_frames);

	_h264_nal_unit_trailin_bits(stream, sps->byte_stream);
}

void _update_vui_presence(struct sps_s *sps)
{
	if (sps->vui.nal_hrd_parameters_present_flag == 0 &&
	    sps->vui.time_scale == 0 &&
	    sps->vui.pict_struct_present_flag == 0 &&
	    sps->vui.sar_width == 0 && sps->vui.video_full_range == 0 &&
	    sps->vui.bit_stream_restriction_flag == 0)
		sps->vui_parameters_present = ENCHW_NO;
}

/*----------------------------------------------------------------------------
-
-    function: _write_vui
-
-        functional description:
-          write VUI params into the stream
-
-        inputs:
-          vui_t *vui            pointer to VUI params structure
-          u32 num_ref_frames      number of reference frames, used as
-                                max_dec_frame_buffering
-
-        outputs:
-          stream_s *            pointer to stream data
-
-----------------------------------------------------------------------------*/
static void _write_vui(struct stream_s *strm, struct vui_t *vui,
	s32 num_ref_frames)
{
	s32 sar_idc;

	ASSERT(strm);
	ASSERT(vui);

	sar_idc = _get_aspect_ratio_idc(vui->sar_width, vui->sar_height);

	if (sar_idc == 0) {
		/* unspecified sample aspect ratio -> not present */
		_h264_nal_bits(strm, 0, 1);
		COMMENT("aspect_ratio_info_present_flag");
	} else {
		_h264_nal_bits(strm, 1, 1);
		COMMENT("aspect_ratio_info_present_flag");
		_h264_nal_bits(strm, sar_idc, 8);
		COMMENT("aspect_ratio_idc");
		if (sar_idc == EXTENDED_SAR) {
			_h264_nal_bits(strm, vui->sar_width, 16);
			COMMENT("sar_width");
			_h264_nal_bits(strm, vui->sar_height, 16);
			COMMENT("sar_height");
		}
	}

	_h264_nal_bits(strm, 0, 1);
	COMMENT("overscan_info_present_flag");

	if (vui->video_full_range != 0) {
		_h264_nal_bits(strm, 1, 1);
		COMMENT("video_signal_type_present_flag");
		_h264_nal_bits(strm, 5, 3);
		COMMENT("unspecified video_format");
		_h264_nal_bits(strm, 1, 1);
		COMMENT("video_full_range_flag");
		_h264_nal_bits(strm, 0, 1);
		COMMENT("colour_description_present_flag");
	} else {
		_h264_nal_bits(strm, 0, 1);
		COMMENT("video_signal_type_present_flag");
	}

	_h264_nal_bits(strm, 0, 1);
	COMMENT("chroma_loc_info_present_flag");

	if (vui->time_scale != 0) {
		_h264_nal_bits(strm, 1, 1);
		COMMENT("timing_info_present_flag");
		_h264_nal_bits(strm, vui->num_units_in_tick >> 16, 16);
		COMMENT("num_units_in_tick msb");
		_h264_nal_bits(strm, vui->num_units_in_tick & 0xFFFF, 16);
		COMMENT("num_units_in_tick lsb");
		_h264_nal_bits(strm, vui->time_scale >> 16, 16);
		COMMENT("time_scale msb");
		_h264_nal_bits(strm, vui->time_scale & 0xFFFF, 16);
		COMMENT("time_scale lsb");
		_h264_nal_bits(strm, 0, 1);
		COMMENT("fixed_frame_rate_flag");
	} else {
		_h264_nal_bits(strm, 0, 1);
		COMMENT("timing_info_present_flag");
	}

	_h264_nal_bits(strm, (s32) vui->nal_hrd_parameters_present_flag, 1);
	COMMENT("nal_hrd_parameters_present_flag");

	if (vui->nal_hrd_parameters_present_flag == ENCHW_YES) {
		_h264_exp_golomb_unsigned(strm, 0);
		COMMENT("cpb_cnt_minus1");

		{
			u32 bit_rate_scale = 1;
			u32 cpb_size_scale = 1;
			u32 tmp, i = 0;

			tmp = vui->cpb_size;
			while (4095 < (tmp >> (4 + i++)))
				;
			cpb_size_scale = i;

			i = 0;
			tmp = vui->bit_rate;
			while (4095 < (tmp >> (6 + i++)))
				;
			bit_rate_scale = i;

			_h264_nal_bits(strm, bit_rate_scale, 4);
			COMMENT("bit_rate_scale");

			_h264_nal_bits(strm, cpb_size_scale, 4);
			COMMENT("cpb_size_scale");

			tmp = vui->bit_rate >> (6 + bit_rate_scale);
			_h264_exp_golomb_unsigned(strm, tmp - 1);
			vui->bit_rate = tmp << (6 + bit_rate_scale);
			COMMENT("bit_rate_value_minus1");

			tmp = vui->cpb_size >> (4 + cpb_size_scale);
			_h264_exp_golomb_unsigned(strm, tmp - 1);
			vui->cpb_size = tmp << (4 + cpb_size_scale);
			COMMENT("cpb_size_value_minus1");
		}

		_h264_nal_bits(strm, 0, 1);
		COMMENT("cbr_flag");

		_h264_nal_bits(strm, vui->initial_cpb_removal_delay_length - 1,
			       5);
		COMMENT("initial_cpb_removal_delay_length_minus1");
		_h264_nal_bits(strm, vui->cpb_removal_delay_length - 1, 5);
		COMMENT("cpb_removal_delay_length_minus1");
		_h264_nal_bits(strm, vui->dpb_output_delay_length - 1, 5);
		COMMENT("dpb_output_delay_length_minus1");
		_h264_nal_bits(strm, vui->time_offset_length, 5);
		COMMENT("time_offset_length");
	}

	_h264_nal_bits(strm, 0, 1);
	COMMENT("vcl_hrd_parameters_present_flag");

	if (vui->nal_hrd_parameters_present_flag == ENCHW_YES) {
		_h264_nal_bits(strm, 0, 1);
		COMMENT("low_delay_hrd_flag");
	}

	_h264_nal_bits(strm, (s32) vui->pict_struct_present_flag, 1);
	COMMENT("pic_struct_present_flag");

	_h264_nal_bits(strm, (s32) vui->bit_stream_restriction_flag, 1);
	COMMENT("bit_stream_restriction_flag");

	if (vui->bit_stream_restriction_flag == ENCHW_YES) {
		_h264_nal_bits(strm, 1, 1);
		COMMENT("motion_vectors_over_pic_boundaries");

		_h264_exp_golomb_unsigned(strm, 0);
		COMMENT("max_bytes_per_pic_denom");

		_h264_exp_golomb_unsigned(strm, 0);
		COMMENT("max_bits_per_mb_denom");

		_h264_exp_golomb_unsigned(strm, ALOG2_MAX_MV_LENGTH_HOR);
		COMMENT("log2_mv_length_horizontal");

		_h264_exp_golomb_unsigned(strm, ALOG2_MAX_MV_LENGTH_VER);
		COMMENT("log2_mv_length_vertical");

		_h264_exp_golomb_unsigned(strm, 0);
		COMMENT("num_reorder_frames");

		_h264_exp_golomb_unsigned(strm, num_ref_frames);
		COMMENT("max_dec_frame_buffering");
	}
}

/*----------------------------------------------------------------------------
-
-    function: _get_aspect_ratio_idc
-
-        functional description:
-
-        inputs:
-          u32 sar_width      sample aspect ratio width
-          u32 sar_height     sample aspect ratio height
-
-        outputs:
-
-        returns:
-          u32   acpect_ratio_idc
-
-----------------------------------------------------------------------------*/
static s32 _get_aspect_ratio_idc(s32 sar_width, s32 sar_height)
{
	s32 aspect_ratio_idc;

	if (sar_width == 0 || sar_height == 0)	/* unspecified */
		aspect_ratio_idc = 0;
	else if (sar_width == sar_height)	/* square, 1:1 */
		aspect_ratio_idc = 1;
	else if (sar_height == 11) {
		if (sar_width == 12)	/* 12:11 */
			aspect_ratio_idc = 2;
		else if (sar_width == 10)	/* 10:11 */
			aspect_ratio_idc = 3;
		else if (sar_width == 16)	/* 16:11 */
			aspect_ratio_idc = 4;
		else if (sar_width == 24)	/* 24:11 */
			aspect_ratio_idc = 6;
		else if (sar_width == 20)	/* 20:11 */
			aspect_ratio_idc = 7;
		else if (sar_width == 32)	/* 32:11 */
			aspect_ratio_idc = 8;
		else if (sar_width == 18)	/* 18:11 */
			aspect_ratio_idc = 10;
		else if (sar_width == 15)	/* 15:11 */
			aspect_ratio_idc = 11;
		else		/* _extended_SAR */
			aspect_ratio_idc = EXTENDED_SAR;
	} else if (sar_height == 33) {
		if (sar_width == 40)	/* 40:33 */
			aspect_ratio_idc = 5;
		else if (sar_width == 80)	/* 80:33 */
			aspect_ratio_idc = 9;
		else if (sar_width == 64)	/* 64:33 */
			aspect_ratio_idc = 12;
		else		/* _extended_SAR */
			aspect_ratio_idc = EXTENDED_SAR;
	} else if (sar_width == 160 && sar_height == 99) {
		/* 160:99 */
		aspect_ratio_idc = 13;
	} else {
		/* _extended_SAR */
		aspect_ratio_idc = EXTENDED_SAR;
	}

	return aspect_ratio_idc;
}

/*----------------------------------------------------------------------------
-
-    function: H264_check_level
-
-        functional description:
-          _check whether level_idc can accommodate the stream based on bit and
-          frame rates set by the application
-
-        inputs:
-          struct seq_param_set_t *       pointer to SPS data structure
-          u32 bit_rate           bit rate in bits per second
-          u32 frame_rate_num      numerator of the frame rate
-          u32 frame_rate_denom    denominator of the frame rate
-
-        outputs:
-          struct seq_param_set_t *       pointer to SPS data structure
-
-        returns:
-          ENCHW_OK for success
-          ENCHW_NOK for invalid params
-
-----------------------------------------------------------------------------*/
enum bool_e _h264_check_level(struct sps_s *sps, s32 bit_rate,
	s32 frame_rate_num, s32 frame_rate_denom)
{
	s32 tmp, i;

	ASSERT(sps);

	if (bit_rate <= 0 || frame_rate_num <= 0 || frame_rate_denom <= 0)
		return ENCHW_NOK;

	i = sps->level_idx;

	tmp = (sps->pic_width_in_mbs_minus1 + 1) *
		(sps->pic_height_in_map_units_minus1 + 1);

	if ((u32)tmp > _h264_max_fs[i] ||
	    (u32)sps->pic_width_in_mbs_minus1 >= _h264_sqrt_max_fs8[i] ||
	    (u32)sps->pic_height_in_map_units_minus1 >= _h264_sqrt_max_fs8[i])
		return ENCHW_NOK;

	tmp = frame_rate_num * tmp / frame_rate_denom;

	if (_h264_max_mbps[sps->level_idx] < (u32) tmp)
		return ENCHW_NOK;

	return ENCHW_OK;
}

/*----------------------------------------------------------------------------
-
-    function: H264_get_level_index
-
-        functional description:
-            function determines index to level tables
-            level argument. _if invalid level -> return INVALID_LEVEL
-
-        inputs:
-            u32 level_idc
-
-        outputs:
-
-        returns:
-            u32 index
-            INVALID_LEVEL
-
-----------------------------------------------------------------------------*/

u32 _h264_get_level_index(u32 level_idc)
{
	u32 i;

	i = 0;
	while (H264_level_idc[i] != level_idc) {
		i++;
		if (i >= MAX_LEVEL_INDEX)
			return INVALID_LEVEL;
	}

	return i;
}

/*----------------------------------------------------------------------------
-
-    function: H264_sps_set_vui
-
-        functional description:
-          set VUI parameters in the SPS structure
-
-        inputs:
-          u32 time_scale
-          u32 num_units_in_tick
-          bool zero_reorder_frames
-
-        outputs:
-          struct seq_param_set_t *       pointer to SPS structure
-
-----------------------------------------------------------------------------*/
void _h264_sps_set_vui_timig_info(struct sps_s *sps, u32 time_scale,
				 u32 num_units_in_tick)
{
	if (time_scale)
		sps->vui_parameters_present = ENCHW_YES;

	/* used as timing_info_present_flag */
	sps->vui.time_scale = time_scale;
	sps->vui.num_units_in_tick = num_units_in_tick;
}

void _h264_sps_set_vui_video_info(struct sps_s *sps, u32 video_full_range)
{
	if (video_full_range)
		sps->vui_parameters_present = ENCHW_YES;

	/* used as video_signal_type_present_flag */
	sps->vui.video_full_range = video_full_range;
}

void _h264_sps_set_vui_aspect_ratio(struct sps_s *sps,
	u32 sample_aspect_ratio_width, u32 sample_aspect_ratio_height)
{
	ASSERT(sample_aspect_ratio_width < (1 << 16));
	ASSERT(sample_aspect_ratio_height < (1 << 16));

	if (sample_aspect_ratio_width)
		sps->vui_parameters_present = ENCHW_YES;

	/* used as aspect_ratio_info_present_flag */
	sps->vui.sar_width = sample_aspect_ratio_width;
	sps->vui.sar_height = sample_aspect_ratio_height;
}

/*----------------------------------------------------------------------------
-
-    function: H264_sps_set_vui_hrd
-
-        functional description:
-          set VUI HRD parameters in the SPS structure
-
-        inputs:
-          struct seq_param_set_t *       pointer to SPS structure
-
-        outputs:
-          struct seq_param_set_t *       pointer to SPS structure
-
-----------------------------------------------------------------------------*/

void _h264_sps_set_vui_hrd(struct sps_s *sps, u32 present)
{
	ASSERT(sps);

	sps->vui.nal_hrd_parameters_present_flag = present;

	if (present)
		sps->vui_parameters_present = ENCHW_YES;
	else
		return;

	ASSERT(sps->vui.time_scale && sps->vui.num_units_in_tick);
	/* set these first */

	sps->vui.initial_cpb_removal_delay_length = 24;
	sps->vui.cpb_removal_delay_length = 24;
	sps->vui.dpb_output_delay_length = 24;

	{
		u32 n = 1;

		while (sps->vui.num_units_in_tick > (1U << n))
			n++;
		sps->vui.time_offset_length = n;
	}
}

/*----------------------------------------------------------------------------
-
-    function: H264_sps_set_vui_hrd_bit_rate
-
-        functional description:
-          set VUI HRD bit rate in the SPS structure
-
-        inputs:
-          struct seq_param_set_t *       pointer to SPS structure
-          u32 bit_rate
-
-        outputs:
-          struct seq_param_set_t *       pointer to SPS structure
-
-----------------------------------------------------------------------------*/

void _h264_sps_set_vui_hrd_bit_rate(struct sps_s *sps, u32 bit_rate)
{
	ASSERT(sps);

	sps->vui.bit_rate = bit_rate;
}

void _h264_sps_set_vui_hrd_cpb_size(struct sps_s *sps, u32 cpb_size)
{
	ASSERT(sps);

	sps->vui.cpb_size = cpb_size;
}

u32 _h264_sps_get_vui_hrd_bit_rate(struct sps_s *sps)
{
	ASSERT(sps);

	return sps->vui.bit_rate;
}

u32 _h264_sps_get_vui_hrd_cpb_size(struct sps_s *sps)
{
	ASSERT(sps);

	return sps->vui.cpb_size;
}

/*----------------------------------------------------------------------------
-    function name   : H264_end_of_sequence
-    description     :
-    return type     : void
-    argument        : stream_s *stream
-    argument        : sps_s *sps
-----------------------------------------------------------------------------*/
void _h264_end_of_sequence(struct stream_s *stream, struct sps_s *sps)
{
	_h264_nal_unit_hdr(stream, 0, ENDOFSEQUENCE, sps->byte_stream);
}

/*----------------------------------------------------------------------------
-    function name   : H264_end_of_stream
-    description     :
-    return type     : void
-    argument        : stream_s *stream
-    argument        : sps_s *sps
-----------------------------------------------------------------------------*/
void _h264_end_of_stream(struct stream_s *stream, struct sps_s *sps)
{
	_h264_nal_unit_hdr(stream, 0, ENDOFSTREAM, sps->byte_stream);
}

/*----------------------------------------------------------------------------
-    function name   : H264_sps_set_vui_pict_struct_present_flag
-    description     : _signal presence of pic_struct in picture timing SEI
-    return type     : void
-    argument        : sps_s *sps
-    argument        : u32 flag
-----------------------------------------------------------------------------*/
void _h264_sps_set_vui_pict_struct_present_flag(struct sps_s *sps, u32 flag)
{
	sps->vui.pict_struct_present_flag = flag;
}
