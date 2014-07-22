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
-----------------------------------------------------------------------------*/

#ifndef __VP8_INSTANCE_H__
#define __VP8_INSTANCE_H__

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "enccommon.h"
#include "encpreprocess.h"
#include "encasiccontroller.h"

#include "vp8seqparameterset.h"
#include "vp8picparameterset.h"
#include "vp8picturebuffer.h"
#include "vp8putbits.h"
#include "vp8ratecontrol.h"
#include "vp8quanttable.h"

#ifdef VIDEOSTAB_ENABLED
#include "vidstabcommon.h"
#endif

/*----------------------------------------------------------------------------
    2. _external compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. _module defines
-----------------------------------------------------------------------------*/

enum VP8_enc_status {
	VP8ENCSTAT_INIT = 0xA1,
	VP8ENCSTAT_KEYFRAME,
	VP8ENCSTAT_START_FRAME,
	VP8ENCSTAT_ERROR
};

struct qp {
	s32 quant[2];
	s32 zbin[2];
	s32 round[2];
	s32 dequant[2];
};

struct mbs {
	/* _approximate bit cost of mode. IOW bits used when selected mode is
	 * boolean encoded using appropriate tree and probabilities. _note that
	 * this value is scale up with SCALE (=256) */
	s32 intra16_mode_bit_cost[4 + 1];
	s32 intra4_mode_bit_cost[14 + 1];
};

struct vp8_instance_s {
	u32 enc_status;
	u32 mb_per_frame;
	u32 mb_per_row;
	u32 mb_per_col;
	u32 frame_cnt;
	u32 test_id;
	u32 num_ref_buffs_lum;
	u32 num_ref_buffs_chr;
	u32 prev_frame_lost;
	struct pre_process_s pre_process;
	struct vp8_rate_control_s rate_control;
	struct pic_buffer pic_buffer;	/* reference picture container */
	struct sps sps;		/* sequence parameter set */
	struct ppss ppss;	/* picture parameter set */
	struct vp8buffer buffer[4];	/* stream buffer per partition */
	struct qp qpY1[QINDEX_RANGE];/* quant table for 1'st order luminance */
	struct qp qpY2[QINDEX_RANGE];/* quant table for 2'nd order luminance */
	struct qp qp_ch[QINDEX_RANGE];/* quant table for chrominance */
	struct mbs mbs;
	struct asic_data_s asic;
	u32 *p_out_buf;		/* user given stream output buffer */
	const void *inst;	/* pointer to this instance for checking */
#ifdef VIDEOSTAB_ENABLED
	struct _hw_stab_data vs_hw_data;
	struct _sw_stb_data vs_sw_data;
#endif
	struct entropy entropy[1];
};

#endif
