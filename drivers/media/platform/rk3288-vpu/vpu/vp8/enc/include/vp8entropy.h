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
-----------------------------------------------------------------------------*/

#ifndef VP8ENTROPY_H
#define VP8ENTROPY_H

/*----------------------------------------------------------------------------
	Include headers
-----------------------------------------------------------------------------*/
#include "vp8entropytools.h"
#include "vp8putbits.h"
#include "vp8instance.h"

/*----------------------------------------------------------------------------
	External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
	Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
	Function prototypes
-----------------------------------------------------------------------------*/
void _enc_swap_endianess(u32 *buf, u32 size_bytes);
void _init_entropy(struct vp8_instance_s *inst);
void _write_entropy_tables(struct vp8_instance_s *inst);
void _coeff_prob(struct vp8buffer *buffer, s32 curr[4][8][3][11],
		 s32 prev[4][8][3][11]);
void _mv_prob(struct vp8buffer *buffer, s32 curr[2][19], s32 prev[2][19]);
s32 _cost_mv(s32 mvd, s32 *mv_prob);

#endif
