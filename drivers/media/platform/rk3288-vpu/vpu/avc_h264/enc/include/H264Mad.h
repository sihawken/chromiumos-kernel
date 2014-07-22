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
--  Description : MAD threshold calculation
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

#ifndef H264_MAD_H
#define H264_MAD_H

#include "enccommon.h"

#define DSCY			32	/* n *32 */
#define I32_MAX			2147483647	/* 2 ^ 31 - 1 */
#define DIV(a, b)		(((a) + (SIGN(a) * (b)) / 2) / (b))
#define MAD_TABLE_LEN		5

struct mad_table_s {
	s32 a1;			/* model parameter, y = a1*x + a2 */
	s32 a2;			/* model parameter */
	s32 th[MAD_TABLE_LEN];	/* mad threshold */
	s32 count[MAD_TABLE_LEN];/* number of macroblocks under threshold */
	s32 pos;		/* current position */
	s32 len;		/* current lenght */
	s32 threshold;		/* current frame threshold */
	s32 mb_per_frame;	/* number of macroblocks per frame */
};

/*----------------------------------------------------------------------------
    Function prototypes
-----------------------------------------------------------------------------*/

void _h264_mad_init(struct mad_table_s *mad, u32 mb_per_frame);

void _h264_mad_threshold(struct mad_table_s *mad_table, u32 mad_count);

#endif
