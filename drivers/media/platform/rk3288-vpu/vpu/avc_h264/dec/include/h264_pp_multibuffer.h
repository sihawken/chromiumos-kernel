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
-  Description : Dec/PP multibuiffer handling
-
------------------------------------------------------------------------------
-
-  Version control information, please leave untouched.
-
-
-----------------------------------------------------------------------------*/

#ifndef H264_PP_MULTIBUFFER_H
#define H264_PP_MULTIBUFFER_H

#include "basetype.h"
#include "dwl.h"
#include "h264hwd_container.h"

void h264_pp_multi_init(struct dec_container_t *p_dec_cont, u32 max_buff);
u32 h264_pp_multi_add_pic(struct dec_container_t *p_dec_cont,
			  const vpumem_linear *data);
u32 h264_pp_multi_remove_pic(struct dec_container_t *p_dec_cont,
			     const vpumem_linear *data);
u32 h264_pp_multi_find_pic(struct dec_container_t *p_dec_cont,
			   const vpumem_linear *data);

#endif				/* H264_PP_MULTIBUFFER_H */
