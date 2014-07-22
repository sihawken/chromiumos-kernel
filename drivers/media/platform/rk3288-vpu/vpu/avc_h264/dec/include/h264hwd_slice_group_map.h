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
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
-
-    Table of contents
-
-    1. Include headers
-    2. Module defines
-    3. Data types
-    4. Function prototypes
-
-----------------------------------------------------------------------------*/

#ifndef H264HWD_SLICE_GROUP_MAP_H
#define H264HWD_SLICE_GROUP_MAP_H

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include "basetype.h"
#include "h264hwd_pic_param_set.h"

/*----------------------------------------------------------------------------
    2. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    3. Data types
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. Function prototypes
-----------------------------------------------------------------------------*/

void h264bsd_decode_slice_group_map(u32 *map,
				    struct pic_param_set_t *pps,
				    u32 slice_group_change_cycle,
				    u32 pic_width, u32 pic_height);

#endif				/* #ifdef H264HWD_SLICE_GROUP_MAP_H */
