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
--  Abstract  :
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
#include "../include/H264Slice.h"

/*----------------------------------------------------------------------------
    2. _external compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. _module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. _local function prototypes
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------

	H264_slice_init

-----------------------------------------------------------------------------*/
void H264_slice_init(struct slice_s *slice)
{
	slice->byte_stream = ENCHW_YES;
	slice->nal_unit_type = IDR;
	slice->slice_type = ISLICE;
	slice->pic_parameter_set_id = 0;
	slice->frame_num = 0;
	slice->frame_num_bits = 16;
	slice->idr_pic_id = 0;
	slice->nal_ref_idc = 1;
	slice->disable_deblocking = 0;
	slice->filter_offset_a = 0;
	slice->filter_offset_b = 0;
	slice->slice_size = 0;
	slice->cabac_init_idc = 0;

	return;
}
