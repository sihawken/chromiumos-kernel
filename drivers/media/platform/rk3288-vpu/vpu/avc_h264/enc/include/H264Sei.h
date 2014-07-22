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
-- Description : H.264 SEI Messages.
--
-----------------------------------------------------------------------------*/

#ifndef H264_SEI_H
#define H264_SEI_H

#include "../../dec/include/basetype.h"
#include "H264PutBits.h"

struct time_stamp_s {
	u32 fts;		/* _full time stamp */
	u32 time_scale;
	u32 nuit;		/* number of units in tick */
	u32 time;		/* _modulo time */
	u32 secf;
	u32 sec;		/* _seconds */
	u32 minf;
	u32 min;		/* _minutes */
	u32 hrf;
	u32 hr;			/* _hours */
};

struct sei_s {
	struct time_stamp_s ts;
	u32 nal_unit_size;
	u32 enabled;
	enum true_e byte_stream;
	u32 hrd;		/* HRD conformance */
	u32 seq_id;
	u32 icrd;		/* initial cpb removal delay */
	u32 icrd_len;
	u32 icrdo;		/* initial cpb removal delay offset */
	u32 icrdo_len;
	u32 crd;		/* CPB removal delay */
	u32 crd_len;
	u32 dod;		/* DPB removal delay */
	u32 dod_len;
	u32 psp;
	u32 ps;
	u32 cts;
	u32 cnt_type;
	u32 cdf;
	u32 nframes;
	u32 toffs;
	u32 toffs_len;
	u32 user_data_enabled;
	const u8 *p_user_data;
	u32 user_data_size;
};

void _h264_init_sei(struct sei_s *sei, enum true_e byte_stream, u32 hrd,
	u32 time_scale, u32 nuit);
void _h264_update_sei_ts(struct sei_s *sei, u32 time_inc);
void _h264_filler_sei(struct stream_s *sp, struct sei_s *sei, s32 cnt);
void _h264_buffering_sei(struct stream_s *stream, struct sei_s *sei);
void _h264_pic_timing_sei(struct stream_s *stream, struct sei_s *sei);
void _h264_user_data_unreg_sei(struct stream_s *sp, struct sei_s *sei);

#endif
