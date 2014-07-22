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
#ifndef _H264TESTBENCH_H_
#define _H264TESTBENCH_H_

#include "../../dec/include/basetype.h"
#include "h264encapi.h"

/*------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

#define DEFAULT -100
#define MAX_BPS_ADJUST 20

/* Structure for command line options */
struct command_line_s {
	char *input;
	char *output;
	char *user_data;
	s32 first_pic;
	s32 last_pic;
	s32 width;
	s32 height;
	s32 lum_width_src;
	s32 lum_height_src;
	s32 hor_offset_src;
	s32 ver_offset_src;
	s32 output_rate_numer;
	s32 output_rate_denom;
	s32 input_rate_numer;
	s32 input_rate_denom;
	s32 level;
	s32 hrd_conformance;
	s32 cpb_size;
	s32 intra_pic_rate;
	s32 const_intra_pred;
	s32 disable_deblocking;
	s32 mb_per_slice;
	s32 qp_hdr;
	s32 qp_min;
	s32 qp_max;
	s32 bit_per_second;
	s32 pic_rc;
	s32 mb_rc;
	s32 pic_skip;
	s32 rotation;
	s32 input_format;
	s32 color_conversion;
	s32 video_buffer_size;
	s32 video_range;
	s32 chroma_qp_offset;
	s32 filter_offset_a;
	s32 filter_offset_b;
	s32 trans8x8;
	s32 enable_cabac;
	s32 cabac_init_idc;
	s32 test_id;
	s32 burst;
	s32 bursttype;
	s32 quarter_pixel_mv;
	s32 sei;
	s32 byte_stream;
	s32 video_stab;
	s32 gop_length;
	s32 intra_qp_delta;
	s32 fixed_intra_qp;
	s32 mb_qp_adjustment;
	s32 test_param;
	s32 psnr;
	s32 bps_adjust_frame[MAX_BPS_ADJUST];
	s32 bps_adjust_bitrate[MAX_BPS_ADJUST];
	s32 framerateout;
};

void _test_nalu_sizes(s32 *p_nalu_sizes, u8 *stream, u32 strm_size,
		      u32 pic_bytes);
s32 get_trigger_point(void);
#endif
