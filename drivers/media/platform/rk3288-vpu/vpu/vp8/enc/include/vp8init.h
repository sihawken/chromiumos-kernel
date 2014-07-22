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

#ifndef __VP8_INIT_H__
#define __VP8_INIT_H__

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "vp8encapi.h"
#include "vp8instance.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. Function prototypes
-----------------------------------------------------------------------------*/

enum bool_e _vp8_check_cfg(const struct _vp8_enc_config *p_enc_cfg);
s32 _vp8_get_allowed_width(s32 width, enum VP8_ENC_PICTURE_TYPE input_type);

enum VP8_ENC_RET _vp8_init(const struct _vp8_enc_config *p_enc_cfg,
		     struct vp8_instance_s **inst_addr);

void _vp8_shutdown(struct vp8_instance_s *data);

#endif
