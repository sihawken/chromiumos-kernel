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
--  Abstract  :
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

#ifndef __H264_SLICE_H__
#define __H264_SLICE_H__

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "../../dec/include/basetype.h"
#include "enccommon.h"
#include "H264PutBits.h"
#include "H264NalUnit.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/
enum slice_type_e {
	PSLICE = 0,
	ISLICE = 2,
	PSLICES = 5,
	ISLICES = 7
};

struct slice_s {
	enum true_e byte_stream;
	u32 slice_size;
	enum slice_type_e slice_type;
	enum nal_unit_type_e nal_unit_type;
	u32 pic_parameter_set_id;
	u32 prev_frame_num;
	u32 frame_num;
	u32 frame_num_bits;
	u32 idr_pic_id;
	u32 nal_ref_idc;
	u32 disable_deblocking;
	s32 filter_offset_a;
	s32 filter_offset_b;
	u32 cabac_init_idc;
};

/*----------------------------------------------------------------------------
    4. Function prototypes
-----------------------------------------------------------------------------*/
void H264_slice_init(struct slice_s *slice);

#endif
