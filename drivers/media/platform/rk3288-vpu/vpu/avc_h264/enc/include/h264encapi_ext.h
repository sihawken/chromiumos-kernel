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

#ifndef __H264ENCAPI_EXT_H__
#define __H264ENCAPI_EXT_H__

#include "../../dec/include/basetype.h"
#include "h264encapi.h"

struct _h264_enc_filter {
	u32 disable_deblocking;
	s32 filter_offset_a;
	s32 filter_offset_b;
};

enum _h264_enc_ret H264_enc_get_filter(_h264_enc_inst inst,
				 struct _h264_enc_filter *p_enc_cfg);
enum _h264_enc_ret H264_enc_set_filter(_h264_enc_inst inst,
				 const struct _h264_enc_filter *p_enc_cfg);

enum _h264_enc_ret H264_enc_set_filter(_h264_enc_inst inst,
				 const struct _h264_enc_filter *p_enc_cfg);

enum _h264_enc_ret H264_enc_set_chroma_qp_index_offset(_h264_enc_inst inst,
						 s32 offset);

enum _h264_enc_ret H264_enc_set_hw_burst_size(_h264_enc_inst inst, u32 burst);

enum _h264_enc_ret H264_enc_set_hw_burst_type(_h264_enc_inst inst,
					u32 burst_type);

enum _h264_enc_ret H264_enc_set_quarter_pixel_mv(_h264_enc_inst inst,
					   u32 enable);

#endif /*__H264ENCAPI_EXT_H__*/
