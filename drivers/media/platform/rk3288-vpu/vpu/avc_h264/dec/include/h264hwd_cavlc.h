/*-----------------------------------------------------------------------------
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

#ifndef H264HWD_CAVLC_H
#define H264HWD_CAVLC_H

/*------------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include "basetype.h"

void h264_cavlc_creat_stream_active_not_zero(u8 *strm, int *strmbitlen,
					     int skip_run,
					     int num_active_idx0,
					     int num_active_idx1,
					     int st_bitoffset,
					     int aft_bitoffset,
					     int mbtype, int mvdxL0,
					     int mvdyL0, int is_last_mb);

void h264_cavlc_creat_stream(u8 *strm, int *strmbitlen, int skip_run,
			     int num_refidx0, int num_refidx1,
			     int st_bitoffset, int aft_bitoffset,
			     int mbtype, int mvdxL0, int mvdyL0,
			     int is_last_mb);

void h264dec_cavlc_add__stream(struct strm_data_t *p_strm_data, u8 *strm,
			       int strmstride, int *strmbitlen,
			       int *skip_run_p, int skip_run_num);

u32 h264bsd_decode_cavlc(struct strm_data_t *p_strm_data,
			 struct seq_param_set_t *p_seq_param_set,
			 struct pic_param_set_t *p_pic_param_set,
			 struct slice_header_t *p_slicehead_cavlc,
			 struct nal_unit_t *p_nal_unit,
			 u32 num_ref_frames,
			 int *skip_run_tmp,
			 u8 *non_zero_count,
			 s32 *skip_run_num, s32 *frame_last_mb);

void h264_cavlc_creat_stream_active_not_zero(u8 *strm, int *strmbitlen,
					     int skip_run, int num_active_idx0,
					     int num_active_idx1,
					     int st_bitoffset,
					     int aft_bitoffset, int mbtype,
					     int mvdxL0, int mvdyL0,
					     int is_last_mb);

void h264dec_cavlc_add__stream(struct strm_data_t *p_strm_data, u8 *strm,
			       int strmstride, int *strmbitlen,
			       int *skip_run_p, int skip_run_num);

void h264_cavlc_creat_stream(u8 *strm, int *strmbitlen, int skip_run,
			     int num_refidx0, int num_refidx1,
			     int st_bitoffset, int aft_bitoffset,
			     int mbtype, int mvdxL0,
			     int mvdyL0, int is_last_mb);

u32 h264bsd_decode_cavlc(struct strm_data_t *p_strm_data,
			 struct seq_param_set_t *p_seq_param_set,
			 struct pic_param_set_t *p_pic_param_set,
			 struct slice_header_t *p_slicehead_cavlc,
			 struct nal_unit_t *p_nal_unit,
			 u32 num_ref_frames,
			 int *skip_run_tmp,
			 u8 *non_zero_count,
			 s32 *skip_run_num, s32 *frame_last_mb);

#endif				/* #ifdef H264HWD_CAVLC_H */
