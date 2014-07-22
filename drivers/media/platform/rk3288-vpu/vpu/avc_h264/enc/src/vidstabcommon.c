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
-
-  Description : Video stabilization common stuff for standalone and pipeline
-
------------------------------------------------------------------------------
-
-  Version control information, please leave untouched.
-
-
-----------------------------------------------------------------------------*/

#include "../../dec/include/basetype.h"
#include "../include/vidstabcommon.h"

/*----------------------------------------------------------------------------
-    function name   : VS_read_stab_data
-    description     :
-    return type     : void
-    argument        : const u32 *reg_mirror
-    argument        : HW_stab_data *hw_stab_data
-----------------------------------------------------------------------------*/
void _vs_read_stab_data(const u32 *reg_mirror,
	struct _hw_stab_data *hw_stab_data)
{
	s32 i;
	u32 *matrix;
	const u32 *reg;

	hw_stab_data->r_motion_min = reg_mirror[40] & ((1 << 21) - 1);
	hw_stab_data->r_motion_sum = reg_mirror[41];

	hw_stab_data->r_gmv_x = ((s32) (reg_mirror[42] << 5) >> 26);
	hw_stab_data->r_gmv_y = ((s32) (reg_mirror[43] << 5) >> 26);

#ifdef TRACE_VIDEOSTAB_INTERNAL
	DEBUG_PRINT(("%8d %6d %4d %4d", hw_stab_data->r_motion_sum,
		     hw_stab_data->r_motion_min, hw_stab_data->r_gmv_x,
		     hw_stab_data->r_gmv_y));
#endif

	matrix = hw_stab_data->r_matrix_val;
	reg = &reg_mirror[42];

	for (i = 9; i > 0; i--) {
		*matrix++ = (*reg++) & ((1 << 21) - 1);

#ifdef TRACE_VIDEOSTAB_INTERNAL
		DEBUG_PRINT((" %6d", matrix[-1]));
#endif
	}

#ifdef TRACE_VIDEOSTAB_INTERNAL
	DEBUG_PRINT(("\n"));
#endif
}
