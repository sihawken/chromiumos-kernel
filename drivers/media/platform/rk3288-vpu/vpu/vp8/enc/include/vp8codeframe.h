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
-----------------------------------------------------------------------------*/

#ifndef __VP8_CODE_FRAME_H__
#define __VP8_CODE_FRAME_H__

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "vp8instance.h"
#include "vp8encapi.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

enum vp8_encode_frame_e {
	VP8ENCODE_OK = 0,
	VP8ENCODE_TIMEOUT = 1,
	VP8ENCODE_DATA_ERROR = 2,
	VP8ENCODE_HW_ERROR = 3,
	VP8ENCODE_SYSTEM_ERROR = 4,
	VP8ENCODE_HW_RESET = 5
};

/*----------------------------------------------------------------------------
    4. _function prototypes
-----------------------------------------------------------------------------*/
void _vp8_set_frame_params(struct vp8_instance_s *inst);
enum vp8_encode_frame_e _vp8_code_frame(struct vp8_instance_s *inst,
	struct testbench_s *cml);

#endif
