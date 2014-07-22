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

    Table of contents

    1. Include headers
    2. Module defines
    3. Data types
    4. Function prototypes

-----------------------------------------------------------------------------*/

#ifndef H264HWD_IMAGE_H
#define H264HWD_IMAGE_H

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include "basetype.h"
#include "dwl.h"

/*----------------------------------------------------------------------------
    2. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    3. Data types
-----------------------------------------------------------------------------*/

struct image_t {
	struct vpumem_linear *data;
};

#endif				/* #ifdef H264HWD_IMAGE_H */
