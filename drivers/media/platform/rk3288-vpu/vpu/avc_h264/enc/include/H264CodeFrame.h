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
--  Description :  Encode picture
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

#ifndef __H264_CODE_FRAME_H__
#define __H264_CODE_FRAME_H__

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "../../dec/include/basetype.h"
#include "H264Instance.h"
#include "H264Slice.h"
#include "H264RateControl.h"
#include "encasiccontroller.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

enum h264_encode_frame_e {
	H264ENCODE_OK = 0,
	H264ENCODE_TIMEOUT = 1,
	H264ENCODE_DATA_ERROR = 2,
	H264ENCODE_HW_ERROR = 3,
	H264ENCODE_SYSTEM_ERROR = 4,
	H264ENCODE_HW_RESET = 5
};

/*----------------------------------------------------------------------------
    4. _function prototypes
-----------------------------------------------------------------------------*/
enum h264_encode_frame_e _h264_code_frame(struct h264_instance_s *inst);
u32 *h264_skip_sad_penalty_rk30_get(void);

#endif
