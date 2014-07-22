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
--  Abstract  :   VP8 stream headers
--
-----------------------------------------------------------------------------*/

#ifndef VP8HEADERS_H
#define VP8HEADERS_H

/*------------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "vp8instance.h"

/*------------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. _module defines
-----------------------------------------------------------------------------*/

/*------------------------------------------------------------------------------
    4. _function prototypes
-----------------------------------------------------------------------------*/
void _vp8_frame_header(struct vp8_instance_s *);
void _vp8_frame_tag(struct vp8_instance_s *);
void _vp8_data_partition_sizes(struct vp8_instance_s *);
#endif
