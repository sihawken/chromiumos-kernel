/*-----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2013 ROCKCHIP PRODUCTS OY                 --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 The entire notice above must be reproduced                --
--                  on all copies and should not be removed.                 --
--                                                                           --
-------------------------------------------------------------------------------
--
--  Description : Reference buffer control functions.
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

#include <linux/slab.h>

#include "../include/basetype.h"
#include "../include/regdrv.h"
#include "../include/deccfg.h"
#include "../include/refbuffer.h"

#define DEC_X170_MODE_H264	(0)
#define DEC_X170_MODE_MPEG4	(1)
#define DEC_X170_MODE_H263	(2)
#define DEC_X170_MODE_VC1	(4)
#define DEC_X170_MODE_MPEG2	(5)
#define DEC_X170_MODE_MPEG1	(6)
#define DEC_X170_MODE_VP6	(7)
#define DEC_X170_MODE_RV	(8)
#define DEC_X170_MODE_VP7	(9)
#define DEC_X170_MODE_VP8	(10)
#define DEC_X170_MODE_AVS	(11)

#define THR_ADJ_MAX		(8)
#define THR_ADJ_MIN		(1)

#define MAX_DIRECT_MVS		(3000)

#ifndef DEC_X170_REFBU_ADJUST_VALUE
#define DEC_X170_REFBU_ADJUST_VALUE	130
#endif

/* Read direct MV from output memory; indexes i0..i2 used to
 * handle both big- and little-endian modes. */
#define DIR_MV_VER(p, i0, i1, i2)		\
		((((u32)(p[(i0)])) << 3) | \
		(((u32)(p[(i1)])) >> 5) | \
		(((u32)(p[(i2)] & 0x3)) << 11))
#define DIR_MV_BE_VER(p)		\
		((((u32)(p[1])) << 3) | \
		(((u32)(p[0])) >> 5) | \
		(((u32)(p[2] & 0x3)) << 11))
#define DIR_MV_LE_VER(p)		\
		((((u32)(p[2])) << 3) | \
		(((u32)(p[3])) >> 5) | \
		(((u32)(p[1] & 0x3)) << 11))
#define SIGN_EXTEND(value, bits)	\
		((value) = (((value) << (32 - bits)) >> (32-bits)))

/* Distribution ranges and zero point */
#define VER_DISTR_MIN		(-256)
#define VER_DISTR_MAX		(255)
#define VER_DISTR_RANGE		(512)
#define VER_DISTR_ZERO_POINT	(256)
#define VER_MV_RANGE		(16)
#define HOR_CALC_WIDTH		(32)

/* macro to get absolute value */
#define ABS(a)		(((a) < 0) ? -(a) : (a))

static const struct mem_access_t mem_stats_per_format[] = {
	{307, 36, 150},		/* H.264 (upped 20%) */
	{236, 29, 112},		/* MPEG-4 */
	{228, 25, 92},		/* H.263 (based on MPEG-2) */
	{0, 0, 0},		/* JPEG */
	{240, 29, 112},		/* VC-1 */
	{302, 25, 92},		/* MPEG-2 */
	{228, 25, 92},		/* MPEG-1 */
	{240, 29, 112},		/* AVS (based on VC-1) */
	{240, 29, 112},		/* VP6 (based on VC-1) */
	{240, 29, 112},		/* R_vx (based on VC-1) */
	{240, 29, 112},		/* VP7 (based on VC-1) */
	{240, 29, 112},		/* VP8 (based on VC-1) */
	{240, 29, 112}		/* AVS (based on VC-1) */
};

static const s32 mb_data_per_format[][2] = {
	{734, 880},		/* H.264 (upped 20%) */
	{464, 535},		/* MPEG-4 */
	{435, 486},		/* H.263 (same as MPEG-2 used) */
	{0, 0},			/* JPEG   */
	{533, 644},		/* VC-1   */
	{435, 486},		/* MPEG-2 */
	{435, 486},		/* MPEG-1 */
	{533, 486},		/* AVS (based now on VC-1) */
	{533, 486},		/* VP6 (based now on VC-1) */
	{533, 486},		/* R_vx (based on VC-1) */
	{533, 486},		/* VP7 (based now on VC-1) */
	{533, 486},		/* VP8 (based now on VC-1) */
	{533, 486}		/* AVS (based now on VC-1) */
};

static u32 _get_settings(struct ref_buffer_t *p_refbu, s32 *p_x, s32 *p_y,
			 u32 is_bpic, u32 is_field_pic);
static void _intra_frame(struct ref_buffer_t *p_refbu);

/*----------------------------------------------------------------------------
-  _function name : _update_mem_model
-  _description   : _update memory model for reference buffer
-
-  _return type   :
-  _argument      :
-----------------------------------------------------------------------------*/
void _update_mem_model(struct ref_buffer_t *p_refbu)
{
	/*s32 non_seq_per_fr; */
	/*s32 seq_per_fr; */
	s32 width_in_mbs;
	s32 height_in_mbs;
	s32 latency;
	s32 nonseq;
	s32 seq;

	s32 bus_width;
	s32 tmp, tmp2;

#define DIV_CEIL(a, b)	(((a) + (b) - 1) / (b))

	width_in_mbs = p_refbu->pic_width_in_mbs;
	height_in_mbs = p_refbu->pic_height_in_mbs;
	bus_width = p_refbu->bus_width_in_bits;

	/* initially buffered mbs per row */
	tmp = bus_width >> 2;
	/* n:o of mbs buffered at refresh */
	tmp2 = bus_width >> 3;
	/* latencies per mb row */
	tmp = (1 + DIV_CEIL(width_in_mbs - tmp, tmp2));
	/* _number of rows to buffer in total */
	tmp2 = 24 * height_in_mbs;
	/* _latencies per frame */
	latency = 2 * tmp * height_in_mbs;
	nonseq = tmp2 * tmp;
	seq = (DIV_CEIL(16 * width_in_mbs, bus_width >> 3)) * tmp2 - nonseq;

	p_refbu->num_cycles_for_buffering =
	    latency * p_refbu->curr_mem_model.latency +
	    nonseq * (1 + p_refbu->curr_mem_model.nonseq) +
	    seq * (1 + p_refbu->curr_mem_model.seq);

	p_refbu->buffer_penalty =
	    p_refbu->mem_access_stats.nonseq + p_refbu->mem_access_stats.seq;
	if (bus_width == 32)
		p_refbu->buffer_penalty >>= 1;

	p_refbu->avg_cycles_per_mb =
	    ((p_refbu->mem_access_stats.latency *
	      p_refbu->curr_mem_model.latency) / 100) +
	    p_refbu->mem_access_stats.nonseq * (1 +
						p_refbu->
						curr_mem_model.nonseq) +
	    p_refbu->mem_access_stats.seq * (1 + p_refbu->curr_mem_model.seq);

#ifdef REFBUFFER_TRACE
	ALOGV("***** ref buffer mem model trace *****\n");
	ALOGV("latency             = %7d clk\n",
	      p_refbu->curr_mem_model.latency);
	ALOGV("sequential          = %7d clk\n",
	      p_refbu->curr_mem_model.nonseq);
	ALOGV("non-sequential      = %7d clk\n", p_refbu->curr_mem_model.seq);

	ALOGV("latency (mb)        = %7d\n",
	      p_refbu->mem_access_stats.latency);
	ALOGV("sequential (mb)     = %7d\n", p_refbu->mem_access_stats.nonseq);
	ALOGV("non-sequential (mb) = %7d\n", p_refbu->mem_access_stats.seq);

	ALOGV("bus-width           = %7d\n", bus_width);

	ALOGV("buffering cycles    = %7d\n", p_refbu->num_cycles_for_buffering);
	ALOGV("buffer penalty      = %7d\n", p_refbu->buffer_penalty);
	ALOGV("avg cycles per mb   = %7d\n", p_refbu->avg_cycles_per_mb);

	ALOGV("***** ref buffer mem model trace *****\n");
#endif				/* REFBUFFER_TRACE */

#undef DIV_CEIL
}

/*----------------------------------------------------------------------------
-    _function name : _intra_frame
-    _description   : _clear history buffers on intra frames
-
-    _return type   :
-    _argument      :
-----------------------------------------------------------------------------*/
void _intra_frame(struct ref_buffer_t *p_refbu)
{
	p_refbu->oy[0] = 0;
	p_refbu->oy[1] = 0;
	p_refbu->oy[2] = 0;
	p_refbu->num_intra_blk[0] = -1;
	p_refbu->num_intra_blk[1] = -1;
	p_refbu->num_intra_blk[2] = -1;
	p_refbu->coverage[0] = -1;/*4 * tmp;*/
	p_refbu->coverage[1] = -1;
	p_refbu->coverage[2] = -1;
	/* initial value */
}

/*----------------------------------------------------------------------------
-  _function name : _refbu_get_hit_threshold
-  _description   :
-
-  _return type   :
-  _argument      :
-----------------------------------------------------------------------------*/
s32 _refbu_get_hit_threshold(struct ref_buffer_t *p_refbu)
{
	s32 required_hits_clk = 0;
	s32 required_hits_data = 0;
	/*s32 threshold; */
	s32 divisor;
	s32 tmp;
	s32 pred_miss;

#ifdef REFBUFFER_TRACE
	ALOGV("***** ref buffer threshold trace *****\n");
#endif				/* REFBUFFER_TRACE */

	divisor = p_refbu->avg_cycles_per_mb - p_refbu->buffer_penalty;

	if (divisor > 0)
		required_hits_clk =
		    (4 * p_refbu->num_cycles_for_buffering) / divisor;

	divisor = p_refbu->mb_weight;
#ifdef REFBUFFER_TRACE
	ALOGV("mb weight           = %7d\n", divisor);
#endif				/* REFBUFFER_TRACE */

	if (divisor > 0 && p_refbu->data_excess_max_pct >= 0) {
		pred_miss =
		    4 * p_refbu->frm_size_in_mbs - p_refbu->pred_intra_blk -
		    p_refbu->pred_coverage;

		divisor = (divisor * p_refbu->data_excess_max_pct) / 100;

#ifdef REFBUFFER_TRACE
		ALOGV("predicted misses    = %7d\n", pred_miss);
		ALOGV("data excess %%       = %7d\n",
		      p_refbu->data_excess_max_pct);
		ALOGV("divisor             = %7d\n", divisor);
#endif				/* REFBUFFER_TRACE */

		/*tmp = (( DATA_EXCESS_MAX_PCT - 100 ) *
		  p_refbu->mb_weight * pred_miss ) / 400; */
		tmp = 0;
		required_hits_data =
		    (4 * p_refbu->total_data_for_buffering - tmp);
		required_hits_data /= divisor;
	}

	if (p_refbu->pic_height_in_mbs) {
		required_hits_clk /= p_refbu->pic_height_in_mbs;
		required_hits_data /= p_refbu->pic_height_in_mbs;
	}
#ifdef REFBUFFER_TRACE
	ALOGV("target (clk)        = %7d\n", required_hits_clk);
	ALOGV("target (data)       = %7d\n", required_hits_data);
	ALOGV("***** ref buffer threshold trace *****\n");

#endif				/* REFBUFFER_TRACE */

	return required_hits_clk > required_hits_data ?
	    required_hits_clk : required_hits_data;
}

/*----------------------------------------------------------------------------
-    _function name : _init_mem_access
-    _description   :
-
-    _return type   :
-    _argument      :
-----------------------------------------------------------------------------*/
void _init_mem_access(struct ref_buffer_t *p_refbu, u32 dec_mode, u32 bus_width)
{
	/* _initialize stream format memory model */
	p_refbu->mem_access_stats = mem_stats_per_format[dec_mode];
	p_refbu->mem_access_stats_flag = 0;
	if (bus_width == 64) {
		p_refbu->mem_access_stats.seq >>= 1;
		p_refbu->mb_weight = mb_data_per_format[dec_mode][1];
	} else {
		p_refbu->mb_weight = mb_data_per_format[dec_mode][0];
	}
}

/*----------------------------------------------------------------------------
-    _function name : _refbu_init
-    _description   :
-
-    _return type   :
-    _argument      :
-----------------------------------------------------------------------------*/
void _refbu_init(struct ref_buffer_t *p_refbu, u32 dec_mode,
	u32 pic_width_in_mbs, u32 pic_height_in_mbs, u32 support_flags)
{
	u32 tmp;
	u32 i;

	/* _ignore init's if image size doesn't change. for example
	 * H264 SW may call here when moving to RLC mode. */
	if (p_refbu->pic_width_in_mbs == pic_width_in_mbs &&
	    p_refbu->pic_height_in_mbs == pic_height_in_mbs)
		return;
#ifdef REFBUFFER_TRACE
	ALOGV("***** ref buffer initialized to %dx%d *****\n",
	      pic_width_in_mbs, pic_height_in_mbs);
#endif				/* REFBUFFER_TRACE */

	p_refbu->dec_mode = dec_mode;
	p_refbu->pic_width_in_mbs = pic_width_in_mbs;
	p_refbu->pic_height_in_mbs = pic_height_in_mbs;
	tmp = pic_width_in_mbs * pic_height_in_mbs;
	p_refbu->frm_size_in_mbs = tmp;

	p_refbu->total_data_for_buffering = p_refbu->frm_size_in_mbs * 384;
	tmp = pic_width_in_mbs * ((pic_height_in_mbs + 1) / 2);
	p_refbu->fld_size_in_mbs = tmp;

	p_refbu->offset_support =
	    (support_flags & REFBU_SUPPORT_OFFSET) ? 1 : 0;
	p_refbu->interlaced_support =
	    (support_flags & REFBU_SUPPORT_INTERLACED) ? 1 : 0;
	p_refbu->double_support =
	    (support_flags & REFBU_SUPPORT_DOUBLE) ? 1 : 0;
	p_refbu->thr_adj = THR_ADJ_MAX;
	p_refbu->data_excess_max_pct = DEC_X170_REFBU_ADJUST_VALUE;

	p_refbu->pred_coverage = 0;
	p_refbu->pred_intra_blk = 0;
	_intra_frame(p_refbu);
	if (dec_mode == DEC_X170_MODE_H264) {
		p_refbu->mvs_per_mb = 16;
		p_refbu->filter_size = 3;
	} else if (dec_mode == DEC_X170_MODE_VC1) {
		p_refbu->mvs_per_mb = 2;
		p_refbu->filter_size = 2;
	} else {
		p_refbu->mvs_per_mb = 1;
		p_refbu->filter_size = 1;
	}

	/* _initialize buffer memory model */
	p_refbu->bus_width_in_bits = DEC_X170_REFBU_WIDTH;
	p_refbu->curr_mem_model.latency = DEC_X170_REFBU_LATENCY;
	p_refbu->curr_mem_model.nonseq = DEC_X170_REFBU_NONSEQ;
	p_refbu->curr_mem_model.seq = DEC_X170_REFBU_SEQ;
	p_refbu->prev_latency = -1;
	p_refbu->num_cycles_for_buffering = 0;

	for (i = 0; i < 3; ++i) {
		p_refbu->fld_hitsP[i][0] = -1;
		p_refbu->fld_hitsP[i][1] = -1;
		p_refbu->fld_hitsB[i][0] = -1;
		p_refbu->fld_hitsB[i][1] = -1;
	}
	p_refbu->fld_cnt = 0;

	/* _initialize stream format memory model */
	_init_mem_access(p_refbu, dec_mode, DEC_X170_REFBU_WIDTH);

	p_refbu->dec_mode_mb_weights[0] = mb_data_per_format[dec_mode][0];
	p_refbu->dec_mode_mb_weights[1] = mb_data_per_format[dec_mode][1];
}

/*----------------------------------------------------------------------------
-    _function name : _get_settings
-    _description   : _determine whether or not to enable buffer, and calculate
-                    buffer offset.
-
-    _return type   : u32
-    _argument      :
-----------------------------------------------------------------------------*/
u32 _get_settings(struct ref_buffer_t *p_refbu, s32 *p_x, s32 *p_y, u32 is_bpic,
		  u32 is_field_pic)
{
	s32 tmp;
	u32 enable = ROCKCHIP_TRUE;
	u32 frm_size_in_mbs;
	s32 cov;
	s32 sign;
	s32 num_cycles_for_buffering;

	frm_size_in_mbs = p_refbu->frm_size_in_mbs;
	*p_x = 0;
	*p_y = 0;

	/* disable automatically for pictures less than 16MB wide */
	if (p_refbu->pic_width_in_mbs <= 16)
		return ROCKCHIP_FALSE;

	num_cycles_for_buffering = p_refbu->num_cycles_for_buffering;
	if (is_field_pic)
		num_cycles_for_buffering /= 2;

	if (p_refbu->prev_used_double) {
		cov = p_refbu->coverage[0];
		tmp = p_refbu->avg_cycles_per_mb * cov / 4;

		/* _check whether it is viable to enable buffering */
		tmp = (2 * num_cycles_for_buffering < tmp);
		if (!tmp) {
			p_refbu->thr_adj -= 2;
			if (p_refbu->thr_adj < THR_ADJ_MIN)
				p_refbu->thr_adj = THR_ADJ_MIN;
		} else {
			p_refbu->thr_adj++;
			if (p_refbu->thr_adj > THR_ADJ_MAX)
				p_refbu->thr_adj = THR_ADJ_MAX;
		}
	}

	if (!is_bpic) {
		if (p_refbu->coverage[1] != -1) {
			cov =
			    (5 * p_refbu->coverage[0] -
			     1 * p_refbu->coverage[1]) / 4;
			if (p_refbu->coverage[2] != -1) {
				cov =
				    cov + (p_refbu->coverage[0] +
					   p_refbu->coverage[1] +
					   p_refbu->coverage[2]) / 3;
				cov /= 2;
			}

		} else if (p_refbu->coverage[0] != -1) {
			cov = p_refbu->coverage[0];
		} else {
			cov = 4 * frm_size_in_mbs;
		}
	} else {
		cov = p_refbu->coverage[0];
		if (cov == -1) {
			cov = 4 * frm_size_in_mbs;
		} else if (p_refbu->pred_intra_blk < 4 * frm_size_in_mbs &&
			 p_refbu->dec_mode == DEC_X170_MODE_MPEG4) {
			/* MPEG-4 B-frames have no intra coding possibility,
			 * so extrapolate hit rate to match it */
			cov *=
			    (128 * 4 * frm_size_in_mbs) /
			    (4 * frm_size_in_mbs - p_refbu->pred_intra_blk);
			cov /= 128;
		} else {
			/* _assume that other formats have less intra M_bs in
			 B pictures */
			cov *=
			    (128 * 4 * frm_size_in_mbs) /
			    (4 * frm_size_in_mbs -
			     p_refbu->pred_intra_blk / 2);
			cov /= 128;
		}
	}
	if (cov < 0)
		cov = 0;
	p_refbu->pred_coverage = cov;

	/* _check whether it is viable to enable buffering */
	/* 1.criteria = cycles */
	tmp = p_refbu->avg_cycles_per_mb * cov / 4;
	num_cycles_for_buffering += p_refbu->buffer_penalty * cov / 4;
	enable = (num_cycles_for_buffering < tmp);
	/* 2.criteria = data */
	/*
	   tmp = ( DATA_EXCESS_MAX_PCT * cov ) / 400;
	   tmp = tmp * p_refbu->mb_weight;
	   enable = enable && (p_refbu->total_data_for_buffering < tmp);
	 */

#ifdef REFBUFFER_TRACE
	ALOGV("***** ref buffer algorithm trace *****\n");
	ALOGV("predicted coverage  = %7d\n", cov);
	ALOGV("coverage history    = %7d%7d%7d\n",
	      p_refbu->coverage[0], p_refbu->coverage[1],
	      p_refbu->coverage[2]);
	ALOGV("enable = %d (%8d<%8d)\n", enable,
	      num_cycles_for_buffering, tmp);
#endif				/* REFBUFFER_TRACE */

	/* _if still enabled, calculate offsets */
	if (enable) {
		/* _round to nearest 16 multiple */
		tmp = (p_refbu->oy[0] + p_refbu->oy[1] + 1) / 2;
		sign = (tmp < 0);
		if (p_refbu->prev_was_field)
			tmp /= 2;
		tmp = ABS(tmp);
		tmp = tmp & ~15;
		if (sign)
			tmp = -tmp;
		*p_y = tmp;
	}
#ifdef REFBUFFER_TRACE
	ALOGV("offset_x            = %7d\n", *p_x);
	ALOGV("offset_y            = %7d (%d %d)\n", *p_y, p_refbu->oy[0],
	      p_refbu->oy[1]);
	ALOGV("***** ref buffer algorithm trace *****\n");
#endif				/* REFBUFFER_TRACE */

	return enable;
}

/*----------------------------------------------------------------------------
-    _function name : _build_distribution
-    _description   :
-
-    _return type   :
-    _argument      :
-----------------------------------------------------------------------------*/
void _build_distribution(u32 *p_distr_ver,
			 u32 *p_mv, s32 frm_size_in_mbs,
			 u32 mvs_per_mb, u32 big_endian,
			 s32 *min_y, s32 *max_y)
{
	s32 mb;
	s32 ver;
	u8 *p_mv_tmp;
	u32 mvs;
	u32 skip_mv = mvs_per_mb * 4;
	u32 multiplier = 4;
	u32 div = 2;

	mvs = frm_size_in_mbs;
	/* _try to keep total n:o of mvs checked under MAX_DIRECT_MVS */
	if (mvs > MAX_DIRECT_MVS) {
		while (mvs / div > MAX_DIRECT_MVS)
			div++;

		mvs /= div;
		skip_mv *= div;
		multiplier *= div;
	}

	p_mv_tmp = (u8 *)p_mv;
	if (big_endian) {
		for (mb = 0; mb < mvs; ++mb) {
			{
				ver = DIR_MV_BE_VER(p_mv_tmp);
				SIGN_EXTEND(ver, 13);
				/* _cut fraction and saturate */
				/*lint -save -e702 */
				ver >>= 2;
				/*lint -restore */
				if (ver >= VER_DISTR_MIN &&
				    ver <= VER_DISTR_MAX) {
					p_distr_ver[ver] += multiplier;
					if (ver < *min_y)
						*min_y = ver;
					if (ver > *max_y)
						*max_y = ver;
				}
			}
			/* _skip all other blocks for macroblock */
			p_mv_tmp += skip_mv;
		}
	} else {
		for (mb = 0; mb < mvs; ++mb) {
			{
				ver = DIR_MV_LE_VER(p_mv_tmp);
				SIGN_EXTEND(ver, 13);
				/* _cut fraction and saturate */
				/*lint -save -e702 */
				ver >>= 2;
				/*lint -restore */
				if (ver >= VER_DISTR_MIN &&
				    ver <= VER_DISTR_MAX) {
					p_distr_ver[ver] += multiplier;
					if (ver < *min_y)
						*min_y = ver;
					if (ver > *max_y)
						*max_y = ver;
				}
			}
			/* _skip all other blocks for macroblock */
			p_mv_tmp += skip_mv;
		}
	}
}

/*----------------------------------------------------------------------------
-    _function name : _direct_mv_statistics
-    _description   :
-
-    _return type   :
-    _argument      :
------------------------------------------------------------------------------*/
void _direct_mv_statistics(struct ref_buffer_t *p_refbu, u32 *p_mv,
			   s32 num_intra_blk, u32 big_endian)
{
	s32 *p_tmp;
	/*u8 *p_mv_tmp; */
	/*s32 mb; */
	/*u32 tmp; */
	s32 frm_size_in_mbs;
	u32 width;
	s32 i;
	/*s32 ver; */
	s32 oy = 0;
	s32 best = 0;
	s32 sum;
	s32 mvs_per_mb;
	s32 min_y = VER_DISTR_MAX, max_y = VER_DISTR_MIN;

	/* _mv distributions per component */
	u32 *distr_ver = kzalloc(VER_DISTR_RANGE * sizeof(u32), GFP_KERNEL);
	u32 *p_distr_ver = distr_ver + VER_DISTR_ZERO_POINT;

	mvs_per_mb = p_refbu->mvs_per_mb;
	width = p_refbu->pic_width_in_mbs;

	if (p_refbu->prev_was_field)
		frm_size_in_mbs = p_refbu->fld_size_in_mbs;
	else
		frm_size_in_mbs = p_refbu->frm_size_in_mbs;

	if (num_intra_blk < 4 * frm_size_in_mbs) {
		s32 y;
		s32 penalty;

		_build_distribution(p_distr_ver,
				    p_mv,
				    frm_size_in_mbs,
				    mvs_per_mb, big_endian, &min_y, &max_y);

		/* _fix _intra occurences */
		p_distr_ver[0] -= num_intra_blk;

		/* _initial sum */
		sum = 0;
		min_y += VER_DISTR_ZERO_POINT;
		max_y += VER_DISTR_ZERO_POINT;

		for (i = 0; i < 2 * VER_MV_RANGE; ++i)
			sum += distr_ver[i];
		best = 0;
		/* _other sums */
		max_y -= 2 * VER_MV_RANGE;
		for (i = 0; i < VER_DISTR_RANGE - 2 * VER_MV_RANGE - 1; ++i) {
			sum -= distr_ver[i];
			sum += distr_ver[2 * VER_MV_RANGE + i];
			y = VER_DISTR_MIN + VER_MV_RANGE + i + 1;
			if (ABS(y) > 8) {
				penalty = ABS(y) - 8;
				penalty = (frm_size_in_mbs * penalty) / 16;
			} else {
				penalty = 0;
			}
			/*if( (ABS(y) & 15) == 0 ) */
			{
				if (sum - penalty > best) {
					best = sum - penalty;
					oy = y;
				} else if (sum - penalty == best) {
					if (ABS(y) < ABS(oy))
						oy = y;
				}
			}
		}

		if (p_refbu->prev_was_field)
			best *= 2;
		p_refbu->coverage[0] = best;

		/* _store updated offsets */
		p_tmp = p_refbu->oy;
		p_tmp[2] = p_tmp[1];
		p_tmp[1] = p_tmp[0];
		p_tmp[0] = oy;

	} else {
		p_tmp = p_refbu->oy;
		p_tmp[2] = p_tmp[1];
		p_tmp[1] = p_tmp[0];
		p_tmp[0] = 0;
	}

	kfree(distr_ver);
}

/*----------------------------------------------------------------------------
-    _function name : _refbu_mv_statistics_b
-    _description   :
-
-    _return type   :
-    _argument      :
-----------------------------------------------------------------------------*/
void _refbu_mv_statistics_b(struct ref_buffer_t *p_refbu, u32 *reg_base)
{
	s32 top_fld_cnt;
	s32 bot_fld_cnt;

	top_fld_cnt = _get_dec_register(reg_base, HWIF_REFBU_TOP_SUM);
	bot_fld_cnt = _get_dec_register(reg_base, HWIF_REFBU_BOT_SUM);

	if (p_refbu->fld_cnt >= 2 &&
	    _get_dec_register(reg_base, HWIF_FIELDPIC_FLAG_E) &&
	    (top_fld_cnt || bot_fld_cnt)) {
		p_refbu->fld_hitsB[2][0] = p_refbu->fld_hitsB[1][0];
		p_refbu->fld_hitsB[2][1] = p_refbu->fld_hitsB[1][1];
		p_refbu->fld_hitsB[1][0] = p_refbu->fld_hitsB[0][0];
		p_refbu->fld_hitsB[1][1] = p_refbu->fld_hitsB[0][1];
		if (_get_dec_register(reg_base, HWIF_PIC_TOPFIELD_E)) {
			p_refbu->fld_hitsB[0][0] = top_fld_cnt;
			p_refbu->fld_hitsB[0][1] = bot_fld_cnt;
		} else {
			p_refbu->fld_hitsB[0][0] = bot_fld_cnt;
			p_refbu->fld_hitsB[0][1] = top_fld_cnt;
		}
	}
	if (_get_dec_register(reg_base, HWIF_FIELDPIC_FLAG_E))
		p_refbu->fld_cnt++;
}

/*----------------------------------------------------------------------------
-    _function name : _refbu_mv_statistics
-    _description   :
-
-    _return type   :
-    _argument      :
-----------------------------------------------------------------------------*/
void _refbu_mv_statistics(struct ref_buffer_t *p_refbu, u32 *reg_base,
			  u32 *p_mv, u32 direct_mvs_available,
			  u32 is_intra_picture)
{
	s32 *p_tmp;
	s32 tmp;
	s32 num_intra_blk;
	s32 top_fld_cnt;
	s32 bot_fld_cnt;
	/*s32 curr_top_field; */
	u32 big_endian;

	if (is_intra_picture)
		/*_intra_frame( p_refbu ); */
		return;/* _clear buffers etc. ? */

	if (p_refbu->prev_was_field && !p_refbu->interlaced_support)
		return;

#ifdef ASIC_TRACE_SUPPORT
	/* big endian */
	big_endian = 1;
#else
	/* _determine HW endianness; this affects how we read motion vector
	 * map from HW. _map endianness is same as decoder output endianness */
	if (_get_dec_register(reg_base, HWIF_DEC_OUT_ENDIAN) == 0)
		/* big endian */
		big_endian = 1;
	else
		/* little endian */
		big_endian = 0;
#endif

	if (!p_refbu->offset_support)
		direct_mvs_available = 0;

	num_intra_blk = _get_dec_register(reg_base, HWIF_REFBU_INTRA_SUM);
	top_fld_cnt = _get_dec_register(reg_base, HWIF_REFBU_TOP_SUM);
	bot_fld_cnt = _get_dec_register(reg_base, HWIF_REFBU_BOT_SUM);

#ifdef REFBUFFER_TRACE
	ALOGV("***** ref buffer mv statistics trace *****\n");
	ALOGV("intra blocks        = %7d\n", num_intra_blk);
	ALOGV("top fields          = %7d\n", top_fld_cnt);
	ALOGV("bottom fields       = %7d\n", bot_fld_cnt);
#endif				/* REFBUFFER_TRACE */

	if (p_refbu->fld_cnt > 0 &&
	    _get_dec_register(reg_base, HWIF_FIELDPIC_FLAG_E) &&
	    (top_fld_cnt || bot_fld_cnt)) {
		p_refbu->fld_hitsP[2][0] = p_refbu->fld_hitsP[1][0];
		p_refbu->fld_hitsP[2][1] = p_refbu->fld_hitsP[1][1];
		p_refbu->fld_hitsP[1][0] = p_refbu->fld_hitsP[0][0];
		p_refbu->fld_hitsP[1][1] = p_refbu->fld_hitsP[0][1];
		if (_get_dec_register(reg_base, HWIF_PIC_TOPFIELD_E)) {
			p_refbu->fld_hitsP[0][0] = top_fld_cnt;
			p_refbu->fld_hitsP[0][1] = bot_fld_cnt;
		} else {
			p_refbu->fld_hitsP[0][0] = bot_fld_cnt;
			p_refbu->fld_hitsP[0][1] = top_fld_cnt;
		}
	}
	if (_get_dec_register(reg_base, HWIF_FIELDPIC_FLAG_E))
		p_refbu->fld_cnt++;

	p_refbu->coverage[2] = p_refbu->coverage[1];
	p_refbu->coverage[1] = p_refbu->coverage[0];
	if (direct_mvs_available) {
		_direct_mv_statistics(p_refbu, p_mv, num_intra_blk, big_endian);
	} else if (p_refbu->offset_support) {
		s32 inter_mvs;
		s32 sum;
		sum = _get_dec_register(reg_base, HWIF_REFBU_Y_MV_SUM);
		SIGN_EXTEND(sum, 22);
		inter_mvs = (4 * p_refbu->frm_size_in_mbs - num_intra_blk) / 4;
		if (p_refbu->prev_was_field)
			inter_mvs *= 2;
		if (inter_mvs == 0)
			inter_mvs = 1;
		/* _require at least 50% mvs present to calculate
		   reliable avg offset */
		if (inter_mvs * 50 >= p_refbu->frm_size_in_mbs) {
			/* _store updated offsets */
			p_tmp = p_refbu->oy;
			p_tmp[2] = p_tmp[1];
			p_tmp[1] = p_tmp[0];
			p_tmp[0] = sum / inter_mvs;
		}
	}

	/* _read buffer hits from previous frame. _if number
	   of hits < threshold for the frame, then we know that
	   HW switched buffering off. */
	tmp = _get_dec_register(reg_base, HWIF_REFBU_HIT_SUM);
	if (tmp >= p_refbu->checkpoint && p_refbu->checkpoint) {
		if (p_refbu->prev_was_field)
			tmp *= 2;
		p_refbu->coverage[0] = tmp;

#ifdef REFBUFFER_TRACE
		ALOGV("actual coverage     = %7d\n", tmp);
#endif				/* REFBUFFER_TRACE */
	} else if (!direct_mvs_available) {
		/* _buffering was disabled for previous frame, no direct mv
		 * data available either, so assume we got a bit more hits than
		 * the frame before that */
		if (p_refbu->coverage[1] != -1) {
			p_refbu->coverage[0] = (4 *
						p_refbu->pic_width_in_mbs *
						p_refbu->pic_height_in_mbs +
						5 * p_refbu->coverage[1]) / 6;
		} else {
			p_refbu->coverage[0] = p_refbu->frm_size_in_mbs * 4;
		}

#ifdef REFBUFFER_TRACE
		ALOGV("calculated coverage = %7d\n", p_refbu->coverage[0]);
#endif				/* REFBUFFER_TRACE */
	} else {
#ifdef REFBUFFER_TRACE
		ALOGV("estimated coverage  = %7d\n", p_refbu->coverage[0]);
#endif				/* REFBUFFER_TRACE */
	}

	/* _store intra counts for rate prediction */
	p_tmp = p_refbu->num_intra_blk;
	p_tmp[2] = p_tmp[1];
	p_tmp[1] = p_tmp[0];
	p_tmp[0] = num_intra_blk;

	/* _predict number of intra mbs for next frame */
	if (p_tmp[2] != -1)
		tmp = (p_tmp[0] + p_tmp[1] + p_tmp[2]) / 3;
	else if (p_tmp[1] != -1)
		tmp = (p_tmp[0] + p_tmp[1]) / 2;
	else
		tmp = p_tmp[0];
	p_refbu->pred_intra_blk = MIN(p_tmp[0], tmp);

#ifdef REFBUFFER_TRACE
	ALOGV("predicted intra blk = %7d\n", p_refbu->pred_intra_blk);
	ALOGV("***** ref buffer mv statistics trace *****\n");
#endif				/* REFBUFFER_TRACE */
}

/*----------------------------------------------------------------------------
-    _function name : _decide_parity_mode
-    _description   : _setup reference buffer for next frame.
-
-    _return type   :
-    _argument      : p_refbu              _reference buffer descriptor
-                    is_bframe            _is frame B-coded
-----------------------------------------------------------------------------*/
u32 _decide_parity_mode(struct ref_buffer_t *p_refbu, u32 is_bframe)
{
	s32 same, opp;

	if (p_refbu->dec_mode != DEC_X170_MODE_H264)
		/* _don't use parity mode for other formats than H264
		 * for now */
		return 0;

	/* _read history */
	if (is_bframe) {
		same = p_refbu->fld_hitsB[0][0];
		/*
		   if( p_refbu->fld_hitsB[1][0] >= 0 )
		   same += p_refbu->fld_hitsB[1][0];
		   if( p_refbu->fld_hitsB[2][0] >= 0 )
		   same += p_refbu->fld_hitsB[2][0];
		 */
		opp = p_refbu->fld_hitsB[0][1];
		/*
		   if( p_refbu->fld_hitsB[1][1] >= 0 )
		   opp += p_refbu->fld_hitsB[1][1];
		   if( p_refbu->fld_hitsB[2][0] >= 0 )
		   opp += p_refbu->fld_hitsB[2][1]; */
	} else {
		same = p_refbu->fld_hitsP[0][0];
		/*
		   if( p_refbu->fld_hitsP[1][0] >= 0 )
		   same += p_refbu->fld_hitsP[1][0];
		   if( p_refbu->fld_hitsP[2][0] >= 0 )
		   same += p_refbu->fld_hitsP[2][0];
		 */
		opp = p_refbu->fld_hitsP[0][1];
		/*
		   if( p_refbu->fld_hitsP[1][1] >= 0 )
		   opp += p_refbu->fld_hitsP[1][1];
		   if( p_refbu->fld_hitsP[2][0] >= 0 )
		   opp += p_refbu->fld_hitsP[2][1];
		 */
	}

	/* _if not enough data yet, bail out */
	if (same == -1 || opp == -1)
		return 0;

	if (opp * 2 <= same)
		return 1;

	return 0;
}

static void _refbu_setup_p0(struct ref_buffer_t *p_refbu,
	u32 *reg_base, enum refbu_mode_e mode, u32 is_bframe,
	u32 multiple_ref_frames, u32 golden_frame_exists,
	u32 ref_pic_id0, u32 ref_pic_id1)
{
	s32 oy;
	u32 pic0 = 0, pic1 = 0;
	s32 thr2 = 0;
	u32 single_ref_field = 0;
	u32 multiple_ref_fields = 1;
	u32 use_double_mode = 0;
	u32 use_adaptive_mode = 0;

	/* _figure out which features to enable */
	if (p_refbu->double_support) {
		if (!is_bframe) {	/* P field/frame */
			if (mode == REFBU_FIELD) {
				if (single_ref_field) {
					;/* _buffer only
					reference field
					given in
					ref_pic_id0 */
				} else if (multiple_ref_fields) {
					/* _let's not try to guess */
					use_double_mode = 1;
					use_adaptive_mode = 1;
					p_refbu->checkpoint /=
						p_refbu->thr_adj;
					thr2 = p_refbu->checkpoint;
				} else {
					/* _buffer both reference
					   fields explicitly */
					use_double_mode = 1;
					p_refbu->checkpoint /=
					    p_refbu->thr_adj;
					thr2 =
					    p_refbu->checkpoint;
				}
			} else if (multiple_ref_frames) {
				/*
				   use_adaptive_mode = 1;
				   use_double_mode = 1;
				 */
				p_refbu->checkpoint /=
				    p_refbu->thr_adj;
				thr2 = p_refbu->checkpoint;
			} else if (golden_frame_exists) {
				use_double_mode = 1;
				p_refbu->checkpoint /=
				    p_refbu->thr_adj;
				thr2 = p_refbu->checkpoint;
			} else {
				;/* _content to buffer
				just one ref pic */
			}
		} else {	/* B field/frame */
			if (mode == REFBU_FIELD) {
				/* _let's not try to guess */
				use_adaptive_mode = 1;
				use_double_mode = 1;
				p_refbu->checkpoint /=
				    p_refbu->thr_adj;
				/*p_refbu->checkpoint /= 2; */
				thr2 = p_refbu->checkpoint;
			} else if (!multiple_ref_frames) {
				/* _buffer forward and
				   backward pictures as
				   given in ref_pic_id0
				   and ref_pic_id1 */
				use_double_mode = 1;
				p_refbu->checkpoint /=
				    p_refbu->thr_adj;
				thr2 = p_refbu->checkpoint;
			} else {
				/* _let's not try to guess */
				use_double_mode = 1;
				use_adaptive_mode = 1;
				p_refbu->checkpoint /=
				    p_refbu->thr_adj;
				thr2 = p_refbu->checkpoint;
			}
		}
	} else {/* _just single buffering supported */
		if (!is_bframe) {	/* P field/frame */
			if (mode == REFBU_FIELD)
				use_adaptive_mode = 1;
			else if (multiple_ref_frames)
				;/*use_adaptive_mode = 1; */
			else if (golden_frame_exists)
				;/* what here */
			else
				;
		} else {	/* B field/frame */
			use_adaptive_mode = 1;
		}
	}

	if (!use_adaptive_mode) {
		pic0 = ref_pic_id0;
		if (use_double_mode)
			pic1 = ref_pic_id1;
	}

	_set_dec_register(reg_base, HWIF_REFBU_EVAL_E, use_adaptive_mode);

	/* _calculate amount of hits required for first
	   mb row */

	if (mode == REFBU_MBAFF) {
		p_refbu->checkpoint *= 2;
		thr2 *= 2;
	}

	if (use_double_mode)
		oy = 0;	/* _disable offset */

	/* _limit offset */
	{
		s32 limit, height;
		height = p_refbu->pic_height_in_mbs;
		if (mode == REFBU_FIELD)
			height /= 2;/*adjust to field height */

		if (mode == REFBU_MBAFF)
			limit = 64;	/* 4 macroblock rows */
		else
			limit = 48;	/* 3 macroblock rows */

		if ((s32)(oy + limit) > (s32) (height * 16))
			oy = height * 16 - limit;
		if ((s32)((-oy) + limit) > (s32) (height * 16))
			oy = -(height * 16 - limit);
	}

	/* _disable offset just to make sure */
	if (!p_refbu->offset_support || 1)
		/* NOTE: always disabled for now */
		oy = 0;

	_set_dec_register(reg_base, HWIF_REFBU_THR, p_refbu->checkpoint);
	_set_dec_register(reg_base, HWIF_REFBU_PICID, pic0);
	_set_dec_register(reg_base, HWIF_REFBU_Y_OFFSET, oy);

	if (p_refbu->double_support) {
		/* _very much TODO */
		_set_dec_register(reg_base, HWIF_REFBU2_BUF_E, use_double_mode);
		_set_dec_register(reg_base, HWIF_REFBU2_THR, thr2);
		_set_dec_register(reg_base, HWIF_REFBU2_PICID, pic1);
		p_refbu->prev_used_double = use_double_mode;
	}
}

/*----------------------------------------------------------------------------
-    _function name : _refbu_setup
-    _description   : _setup reference buffer for next frame.
-
-    _return type   :
-    _argument      : p_refbu              _reference buffer descriptor
-                    reg_base             _pointer to SW/HW control registers
-                    is_interlaced_field
-                    is_intra_frame        _is frame intra-coded
-                                       (or IDR for H.264)
-                    is_bframe            _is frame B-coded
-                    ref_pic_id            pic_id for reference picture, if
-                                        applicable. _for H.264 pic_id for
-                                        nearest reference picture of L0.
-----------------------------------------------------------------------------*/
void _refbu_setup(struct ref_buffer_t *p_refbu, u32 *reg_base,
		  enum refbu_mode_e mode,
		  u32 is_intra_frame,
		  u32 is_bframe, u32 ref_pic_id0, u32 ref_pic_id1, u32 flags)
{
	s32 ox, oy;
	s32 enable;
	s32 tmp;
	u32 feature_disable = 0;
	u32 golden_frame_exists = 0;
	u32 multiple_ref_frames = 1;

	_set_dec_register(reg_base, HWIF_REFBU_THR, 0);
	_set_dec_register(reg_base, HWIF_REFBU2_THR, 0);
	_set_dec_register(reg_base, HWIF_REFBU_PICID, 0);
	_set_dec_register(reg_base, HWIF_REFBU_Y_OFFSET, 0);

	multiple_ref_frames = (flags & REFBU_MULTIPLE_REF_FRAMES) ? 1 : 0;
	golden_frame_exists = (flags & REFBU_GOLDEN_FRAME_EXISTS) ? 1 : 0;

	p_refbu->prev_was_field = (mode == REFBU_FIELD && !is_bframe);

	/* _check supported features */
	if (mode != REFBU_FRAME && !p_refbu->interlaced_support)
		feature_disable = 1;

	if (!is_intra_frame && !feature_disable) {
		if (p_refbu->prev_latency != p_refbu->curr_mem_model.latency) {
			_update_mem_model(p_refbu);
			p_refbu->prev_latency =
				p_refbu->curr_mem_model.latency;
		}

		enable = _get_settings(p_refbu, &ox, &oy,
				       is_bframe, mode == REFBU_FIELD);

		tmp = _refbu_get_hit_threshold(p_refbu);
		p_refbu->checkpoint = tmp;

		if (mode == REFBU_FIELD) {
			tmp = _decide_parity_mode(p_refbu, is_bframe);
			_set_dec_register(reg_base, HWIF_REFBU_FPARMOD_E, tmp);
			if (!tmp)
				p_refbu->thr_adj = 1;
		} else {
			p_refbu->thr_adj = 1;
		}

		_set_dec_register(reg_base, HWIF_REFBU_E, enable);
		if (enable)
			_refbu_setup_p0(p_refbu, reg_base, mode, is_bframe,
					multiple_ref_frames,
					golden_frame_exists,
					ref_pic_id0, ref_pic_id1);
		p_refbu->prev_was_field = (mode == REFBU_FIELD && !is_bframe);
	} else {
		p_refbu->checkpoint = 0;
		_set_dec_register(reg_base, HWIF_REFBU_E, ROCKCHIP_FALSE);
	}
}
