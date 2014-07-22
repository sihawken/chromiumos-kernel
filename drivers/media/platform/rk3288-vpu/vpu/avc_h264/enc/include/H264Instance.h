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
--  Abstract  :   Encoder instance
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

#ifndef __H264_INSTANCE_H__
#define __H264_INSTANCE_H__

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "enccommon.h"
#include "encpreprocess.h"
#include "encasiccontroller.h"

#include "H264SequenceParameterSet.h"
#include "H264PictureParameterSet.h"
#include "H264Slice.h"
#include "H264RateControl.h"
#include "H264Mad.h"

#ifdef VIDEOSTAB_ENABLED
#include "vidstabcommon.h"
#endif

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/
enum H264_enc_status {
	H264ENCSTAT_INIT = 0xA1,
	H264ENCSTAT_START_STREAM,
	H264ENCSTAT_START_FRAME,
	H264ENCSTAT_ERROR
};

struct h264_instance_s {
	u32 enc_status;
	u32 mb_per_frame;
	u32 mb_per_row;
	u32 mb_per_col;
	u32 frame_cnt;
	u32 filler_nal_size;
	u32 test_id;
	struct stream_s stream;
	struct pre_process_s pre_process;
	struct sps_s seq_parameter_set;
	struct pps_s pic_parameter_set;
	struct slice_s slice;
	struct h264_rate_control_s rate_control;
	struct mad_table_s mad;
	struct asic_data_s asic;
	const void *inst;
#ifdef VIDEOSTAB_ENABLED
	struct _hw_stab_data vs_hw_data;
	struct _sw_stb_data vs_sw_data;
#endif
};

#endif
