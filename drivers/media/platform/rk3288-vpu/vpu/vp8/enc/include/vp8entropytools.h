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
--  Abstract  :   Entropy coding
--
-----------------------------------------------------------------------------*/

#ifndef VP8ENTROPY_TOOLS_H
#define VP8ENTROPY_TOOLS_H

/*----------------------------------------------------------------------------
	Include headers
-----------------------------------------------------------------------------*/
#include "basetype.h"

/*----------------------------------------------------------------------------
	External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
	Module defines
-----------------------------------------------------------------------------*/
struct entropy {
	s32 skip_false_prob;
	s32 intra_prob;
	s32 last_prob;
	s32 gf_prob;
	s32 kf_ymode_prob[4];
	s32 _ymode_prob[4];
	s32 kfU_vmode_prob[3];
	s32 _u_vmode_prob[3];
	s32 kf_bmode_prob[10][10][9];
	s32 _bmode_prob[9];
	s32 coeff_prob[4][8][3][11];
	s32 old_coeff_prob[4][8][3][11];
	s32 mv_ref_prob[4];
	s32 mv_prob[2][19];
	s32 old_mv_prob[2][19];
	/* TODO use pointer directly to sub_mv_part_prob */
	s32 sub_mv_part_prob[3];
	/* TODO use pointer directly to sub_mv_ref_prob */
	s32 sub_mv_ref_prob[5][3];
	/* flag for coeff_prob == default_coeff_prob */
	s32 default_coeff_prob_flag;
	/* flag for coeff_prob != old_coeff_prob */
	s32 update_coeff_prob_flag;
	s32 segment_prob[3];
};

#endif
