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
--  Abstract  :   NAL unit handling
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
#include "../include/enccommon.h"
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
void _h264_nal_unit_hdr(struct stream_s *stream, s32 nal_ref_idc,
	enum nal_unit_type_e nal_unit_type, enum true_e byte_stream)
{
	if (byte_stream == ENCHW_YES) {
		_h264_put_bits(stream, 0, 8);
		COMMENT("BYTE STREAM: leadin_zero_8bits");

		_h264_put_bits(stream, 0, 8);
		COMMENT("BYTE STREAM: _start_code_prefix");

		_h264_put_bits(stream, 0, 8);
		COMMENT("BYTE STREAM: _start_code_prefix");

		_h264_put_bits(stream, 1, 8);
		COMMENT("BYTE STREAM: _start_code_prefix");
	}

	_h264_put_bits(stream, 0, 1);
	COMMENT("forbidden_zero_bit");

	_h264_put_bits(stream, nal_ref_idc, 2);
	COMMENT("nal_ref_idc");

	_h264_put_bits(stream, (s32) nal_unit_type, 5);
	COMMENT("nal_unit_type");

	stream->zero_bytes = 0;	/* we start new counter for zero bytes */

	return;
}

void _h264_nal_unit_trailin_bits(struct stream_s *stream,
	enum true_e byte_stream)
{
	_h264_rbsp_trailing_bits(stream);
}

u32 _h264_filler_nalu(struct stream_s *sp, s32 cnt, enum true_e byte_stream)
{
	s32 i = cnt;
	u32 nal_size;

	nal_size = sp->byte_cnt;

	ASSERT(sp != NULL);

	_h264_nal_unit_hdr(sp, 0, FILLERDATA, byte_stream);

	for (; i > 0; i--) {
		_h264_nal_bits(sp, 0xFF, 8);
		COMMENT("filler ff_byte");
	}
	_h264_rbsp_trailing_bits(sp);

	nal_size = sp->byte_cnt - nal_size;

	return nal_size;
}
