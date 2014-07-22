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

#ifndef __H264_PUT_BITS_H__
#define __H264_PUT_BITS_H__

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "../../dec/include/basetype.h"
#include "../include/enccommon.h"
/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

#define _h264_nal_bits(stream, val, num)	\
	_h264_put_nal_bits(stream, val, num)

/*----------------------------------------------------------------------------
    4. function prototypes
-----------------------------------------------------------------------------*/
enum bool_e _h264_set_buffer(struct stream_s *buffer, u8 *stream, s32 size);
void _h264_put_bits(struct stream_s *, s32, s32);
void _h264_put_nal_bits(struct stream_s *, s32, s32);
void H264_exp_golomb_unsigned(struct stream_s *stream, u32 val);
void H264_exp_golomb_signed(struct stream_s *stream, s32 val);
void _h264_rbsp_trailing_bits(struct stream_s *stream);
void H264_comment(char *comment);

#endif
