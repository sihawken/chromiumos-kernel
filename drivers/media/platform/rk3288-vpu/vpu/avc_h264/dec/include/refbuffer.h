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
--  Description : Hardware interface read/write
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/
#ifndef __REFBUFFER_H__
#define __REFBUFFER_H__

#include "basetype.h"

enum refbu_mode_e {
	REFBU_FRAME,
	REFBU_FIELD,
	REFBU_MBAFF
};

/* Feature support flags */
#define REFBU_SUPPORT_GENERIC		(1)
#define REFBU_SUPPORT_INTERLACED	(2)
#define REFBU_SUPPORT_DOUBLE		(4)
#define REFBU_SUPPORT_OFFSET		(8)

/* Buffering info */
#define REFBU_BUFFER_SINGLE_FIELD	(1)
#define REFBU_MULTIPLE_REF_FRAMES	(2)
#define REFBU_GOLDEN_FRAME_EXISTS	(4)

#ifndef ROCKCHIP_TRUE
#define ROCKCHIP_TRUE			(1)
#endif				/* ROCKCHIP_TRUE */

#ifndef ROCKCHIP_FALSE
#define ROCKCHIP_FALSE			(0)
#endif				/* ROCKCHIP_FALSE */

#ifndef MIN
/* macro to get smaller of two values */
#define MIN(a, b)	(((a) < (b)) ? (a) : (b))
#endif

#ifndef MAX
/* macro to get greater of two values */
#define MAX(a, b)	(((a) > (b)) ? (a) : (b))
#endif

struct mem_access_t {
	u32 latency;
	u32 nonseq;
	u32 seq;
};

struct ref_buffer_t {
	s32 dec_mode_mb_weights[2];
	s32 mb_weight;
	s32 oy[3];
	s32 pic_width_in_mbs;
	s32 pic_height_in_mbs;
	s32 frm_size_in_mbs;
	s32 fld_size_in_mbs;
	s32 num_intra_blk[3];
	s32 coverage[3];
	s32 fld_hitsP[3][2];
	s32 fld_hitsB[3][2];
	s32 fld_cnt;
	s32 mvs_per_mb;
	s32 filter_size;
	/* _thresholds */
	s32 pred_intra_blk;
	s32 pred_coverage;
	s32 checkpoint;
	u32 dec_mode;
	u32 data_excess_max_pct;

	s32 bus_width_in_bits;
	s32 prev_latency;
	s32 num_cycles_for_buffering;
	s32 total_data_for_buffering;
	s32 buffer_penalty;
	s32 avg_cycles_per_mb;
	u32 prev_was_field;
	u32 prev_used_double;
	s32 thr_adj;
	/* _clocks per operation, modifiable from testbench. */
	struct mem_access_t curr_mem_model;
	/* _approximate counts for operations, set based on format */
	struct mem_access_t mem_access_stats;
	u32 mem_access_stats_flag;

	/* Support flags */
	u32 interlaced_support;
	u32 double_support;
	u32 offset_support;
};

void _refbu_init(struct ref_buffer_t *p_refbu, u32 dec_mode,
		 u32 pic_width_in_mbs, u32 pic_height_in_mbs,
		 u32 support_flags);

void _refbu_mv_statistics(struct ref_buffer_t *p_refbu, u32 *reg_base,
			  u32 *p_mv, u32 direct_mvs_available,
			  u32 is_intra_picture);

void _refbu_mv_statistics_b(struct ref_buffer_t *p_refbu, u32 *reg_base);

void _refbu_setup(struct ref_buffer_t *p_refbu, u32 *reg_base,
		  enum refbu_mode_e mode,
		  u32 is_intra_frame, u32 is_bframe,
		  u32 ref_pic_id0, u32 refpic_id1, u32 flags);

#endif				/* __REFBUFFER_H__ */
