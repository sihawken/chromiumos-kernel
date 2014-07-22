/*------------------------------------------------------------------------------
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
--  Abstract  :   Sequence parameter set
--
-----------------------------------------------------------------------------*/

#ifndef VP8SEQ_PARAMETER_SET_H
#define VP8SEQ_PARAMETER_SET_H

/*------------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "basetype.h"

/*------------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/
struct sps {
	s32 pic_width_in_mbs;
	s32 pic_height_in_mbs;
	s32 pic_width_in_pixel;
	s32 pic_height_in_pixel;
	s32 horizontal_scaling;
	s32 vertical_scaling;
	s32 color_type;
	s32 clamp_type;
	s32 dct_partitions;	/* _dct data partitions 0=1, 1=2, 2=4, 3=8 */
	s32 partition_cnt;	/* _abbreviation:  2+(1<<prm->dct_partitions) */
	s32 profile;
	s32 filter_type;
	s32 filter_level;
	s32 filter_sharpness;
	s32 quarter_pixel_mv;
	s32 split_mv;
	s32 sing_bias[3];	/* _sing_bias: 0 = ipf, 1 = grf, 2 = arf */

	s32 auto_filter_level;
	s32 auto_filter_sharpness;
	bool filter_delta_enable;
	s32 mode_delta[4];
	s32 old_mode_delta[4];
	s32 ref_delta[4];
	s32 old_ref_delta[4];

	s32 refresh_entropy;
};

/*------------------------------------------------------------------------------
    4. _function prototypes
-----------------------------------------------------------------------------*/

#endif
