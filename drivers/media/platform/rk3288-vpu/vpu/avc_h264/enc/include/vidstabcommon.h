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
-
-  Description : ...
-
------------------------------------------------------------------------------
-
-  Version control information, please leave untouched.
-
-
-----------------------------------------------------------------------------*/
#ifndef __VIDSTABCOMMON_H__
#define __VIDSTABCOMMON_H__

#include "../../dec/include/basetype.h"

#ifdef H8270_HAVE_VIDSTABDEBUG_H
#include "vidstabdebug.h"
#else
#ifndef ASSERT
#define ASSERT(expr)
#endif
#ifndef DEBUG_PRINT
#define DEBUG_PRINT(args)
#endif
#endif

struct _hw_stab_data {
	u32 r_motion_sum;
	u32 r_motion_min;
	s32 r_gmv_x;
	s32 r_gmv_y;
	u32 r_matrix_val[9];
};

/* _stabilizer parameter and data structure */
struct _sw_stb_data {
	/* _user defined parameters */
	s32 input_width;	/* _input picture dimensions in pixels */
	s32 input_height;
	s32 stride;		/* _input picture scanline length in bytes */
	s32 stabilized_width;	/* _stabilized picture dimensions in pixels, */
	s32 stabilized_height;	/*   multiple of 4, [8, input_height-8] */

	/* _stabilized picture position from top-left corner of input picture,
	 *algorithm input/output, initialize to
	 * (input_width-stabilized_width)/2 */
	s32 stab_offset_x;	/* [0, input_width-stabilized_width] */
	s32 stab_offset_y;	/* [0, input_height-stabilized_height] */

	/* _algorithm internal data, MUST INITIALIZE TO ZERO */
	s32 qp_motion_x;
	s32 qp_motion_y;
	s32 filter_pos_x;
	s32 filter_pos_y;
	s32 filter_x;
	s32 filter_y;
	s32 filter_length_x;
	s32 filter_length_y;
	s32 filter_sum_mot_x;
	s32 filter_sum_mot_y;
	s32 filter_sum_stab_x;
	s32 filter_sum_stab_y;
	s32 filter_error_x;
	s32 filter_error_y;
	s32 filter_error_xp;
	s32 filter_error_yp;
	const u32 *motion;
	s32 half[5][5];
	s32 quarter[5][5];
	u32 prev_min;
	u32 prev_mean;
	u32 scene_change;
};

void _vs_alg_init(struct _sw_stb_data *data, u32 src_width, u32 src_height,
	u32 width, u32 height);
void _vs_alg_reset(struct _sw_stb_data *data);
u32 _vs_alg_stabilize(struct _sw_stb_data *data,
	const struct _hw_stab_data *hw_stab_data);
void _vs_alg_get_result(const struct _sw_stb_data *data,
	u32 *x_off, u32 *y_off);
void _vs_read_stab_data(const u32 *reg_mirror,
	struct _hw_stab_data *hw_stab_data);

#endif				/* __VIDSTABCOMMON_H__ */
