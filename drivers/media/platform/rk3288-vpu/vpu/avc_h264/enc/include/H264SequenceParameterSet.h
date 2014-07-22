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

#ifndef __H264_SEQUENCE_PARAMETER_SET_h__
#define __H264_SEQUENCE_PARAMETER_SET_h__

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "../../dec/include/basetype.h"
#include "enccommon.h"
#include "H264PutBits.h"
#include "H264Slice.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

struct vui_t {
	u32 time_scale;
	u32 num_units_in_tick;
	u32 bit_stream_restriction_flag;
	u32 video_full_range;
	u32 sar_width;
	u32 sar_height;
	u32 nal_hrd_parameters_present_flag;
	u32 vcl_hrd_parameters_present_flag;
	u32 pict_struct_present_flag;
	u32 initial_cpb_removal_delay_length;
	u32 cpb_removal_delay_length;
	u32 dpb_output_delay_length;
	u32 time_offset_length;
	u32 bit_rate;
	u32 cpb_size;
};

struct sps_s {
	enum true_e byte_stream;
	u32 profile_idc;
	enum true_e constraint_set0;
	enum true_e constraint_set1;
	enum true_e constraint_set2;
	enum true_e constraint_set3;
	u32 level_idc;
	u32 level_idx;
	u32 seq_parameter_set_id;
	s32 log2_max_frame_num_minus4;
	u32 pic_order_cnt_type;
	u32 num_ref_frames;
	enum true_e gaps_in_frame_num_value_allowed;
	s32 pic_width_in_mbs_minus1;
	s32 pic_height_in_map_units_minus1;
	enum true_e frame_mbs_only;
	enum true_e direct8x8_inference;
	enum true_e frame_cropping;
	enum true_e vui_parameters_present;
	struct vui_t vui;
	u32 frame_crop_left_offset;
	u32 frame_crop_right_offset;
	u32 frame_crop_top_offset;
	u32 frame_crop_bottom_offset;
};

const u32 *_h264_seq_parameter_set_level_idc(void);
const u32 *_h264_seq_parameter_set_max_cpbs(void);
const u32 *_h264_seq_parameter_set_max_fs(void);
const u32 *_h264_seq_parameter_set_sqrt_max_fs8(void);
const u32 *_h264_seq_parameter_set_max_mbps(void);
const u32 *_h264_seq_parameter_set_max_br(void);

/*extern const u32 H264_level_idc[];
extern const u32 H264_maxCPBS[];
extern const u32 H264_maxFS[];
extern const u32 H264_sqrt_maxFS8[];
extern const u32 H264_maxMBPS[];
extern const u32 H264_maxBR[];*/

#define INVALID_LEVEL 0xFFFF

/*----------------------------------------------------------------------------
    4. Function prototypes
-----------------------------------------------------------------------------*/
void _h264_seq_parameter_set_init(struct sps_s *sps);
void _h264_seq_parameter_set(struct stream_s *stream, struct sps_s *sps);

void _h264_end_of_sequence(struct stream_s *stream, struct sps_s *sps);
void _h264_end_of_stream(struct stream_s *stream, struct sps_s *sps);

u32 _h264_get_level_index(u32 level_idc);

enum bool_e _h264_check_level(struct sps_s *sps, s32 bit_rate,
	s32 frame_rate_num, s32 frame_rate_denom);

void _h264_sps_set_vui_timig_info(struct sps_s *sps, u32 time_scale,
				 u32 num_units_in_tick);
void _h264_sps_set_vui_video_info(struct sps_s *sps, u32 video_full_range);
void _h264_sps_set_vui_aspect_ratio(struct sps_s *sps,
	u32 sample_aspect_ratio_width, u32 sample_aspect_ratio_height);
void _h264_sps_set_vui_pict_struct_present_flag(struct sps_s *sps, u32 flag);
void _h264_sps_set_vui_hrd(struct sps_s *sps, u32 present);
void _h264_sps_set_vui_hrd_bit_rate(struct sps_s *sps, u32 bit_rate);
void _h264_sps_set_vui_hrd_cpb_size(struct sps_s *sps, u32 cpb_size);
u32 _h264_sps_get_vui_hrd_bit_rate(struct sps_s *sps);
u32 _h264_sps_get_vui_hrd_cpb_size(struct sps_s *sps);

#endif
