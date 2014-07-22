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
--  Abstract  :   NAL unit handling
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

#ifndef __H264_NAL_UNIT_H__
#define __H264_NAL_UNIT_H__

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "../../dec/include/basetype.h"
#include "H264PutBits.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. Function prototypes
-----------------------------------------------------------------------------*/
void _h264_nal_unit_hdr(struct stream_s *stream, s32 nal_ref_idc,
	enum nal_unit_type_e nal_unit_type, enum true_e byte_stream);
void _h264_nal_unit_trailin_bits(struct stream_s *stream,
	enum true_e byte_stream);
u32 _h264_filler_nalu(struct stream_s *sp, s32 cnt, enum true_e byte_stream);

#endif
