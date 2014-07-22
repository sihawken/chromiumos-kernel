/*----------------------------------------------------------------------------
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
------------------------------------------------------------------------------
--
--  Description : Rate control
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/
/*
 * Using only one leaky bucket (Multible buckets is supported by std).
 * Constant bit rate (CBR) operation, ie. leaky bucket drain rate equals
 * average rate of the stream, is enabled if RC_CBR_HRD = 1. Frame skiping and
 * filler data are minimum requirements for the CBR conformance.
 *
 * Constant HRD parameters:
 *   low_delay_hrd_flag = 0, assumes constant delay mode.
 *       cpb_cnt_minus1 = 0, only one leaky bucket used.
 *         (cbr_flag[0] = RC_CBR_HRD, CBR mode.)
 */
#include "../include/H264RateControl.h"
#include "../include/H264Slice.h"
#ifdef ROI_SUPPORT
#include "../include/H264RoiModel.h"
#endif

/*----------------------------------------------------------------------------
  module defines
-----------------------------------------------------------------------------*/

#ifdef TRACE_RC
#include <stdio.h>
FILE *fp_rc_trc;
/* select debug output: fp_rc_trc or stdout */
#define DBGOUTPUT fp_rc_trc
/* select debug level: 0 = minimum, 2 = maximum */
#define DBG_LEVEL 2
#define DBG(l, str)	do \
			{ \
				if (l <= DBG_LEVEL) \
					fprintf str; \
			} while (0)
#else
#define DBG(l, str)
#endif

#define INITIAL_BUFFER_FULLNESS	60	/* decoder buffer in procents */
#define MIN_PIC_SIZE		50	/* procents from pic_per_pic */

/*#define CLIP3(min, max, val)	\
	((val) < (min) ? (min) : ((val) > (max) ? (max) : (val)))*/
#define DIV(a, b)		(((a) + (SIGN(a) * (b)) / 2) / (b))
#define DSCY			32	/* n * 32 */
#define I32_MAX			2147483647	/* 2 ^ 31 - 1 */
#define QP_DELTA		2
#define INTRA_QP_DELTA		(0)
#define WORD_CNT_MAX		65535

/*----------------------------------------------------------------------------
  local structures
-----------------------------------------------------------------------------*/
/* q_step values scaled up by 4 and evenly rounded */
static const s32 q_step[53] = {
	3, 3, 3, 4, 4, 5, 5, 6, 7, 7, 8, 9, 10, 11,
	13, 14, 16, 18, 20, 23, 25, 28, 32, 36, 40, 45, 51, 57, 64, 72, 80, 90,
	101, 114, 128, 144, 160, 180, 203, 228, 256, 288, 320, 360, 405, 456,
	513, 577, 640, 720, 810, 896
};

/*----------------------------------------------------------------------------
  _local function prototypes
-----------------------------------------------------------------------------*/

static s32 _initial_qp(s32 bits, s32 pels);
static void _mb_quant(struct h264_rate_control_s *rc);
static void _linear_model(struct h264_rate_control_s *rc);
static void _adaptive_model(struct h264_rate_control_s *rc);
static void _source_parameter(struct h264_rate_control_s *rc,
	s32 non_zero_cnt);
static void _pic_skip(struct h264_rate_control_s *rc);
static void _pic_quant_limit(struct h264_rate_control_s *rc);
static s32 _virtual_buffer(struct h264_virtual_buffer_s *vb, s32 time_inc,
			   enum true_e hrd);
static void _pic_quant(struct h264_rate_control_s *rc);
static s32 avg_rc_error(struct lin_reg_s *p);
static void update_rc_error(struct lin_reg_s *p, s32 bits);
static s32 avg_overhead(struct lin_reg_s *p);
static void update_overhead(struct lin_reg_s *p, s32 bits, s32 clen);
static s32 gop_avg_qp(struct h264_rate_control_s *rc);
static s32 new_pic_quant(struct lin_reg_s *p, s32 bits,
	enum true_e use_qp_delta_limit);
static void update_tables(struct lin_reg_s *p, s32 qp, s32 bits);
static void update_model(struct lin_reg_s *p);
static s32 lin_sy(s32 *qp, s32 *r, s32 n);
static s32 lin_sx(s32 *qp, s32 n);
static s32 lin_sxy(s32 *qp, s32 *r, s32 n);
static s32 lin_nsxx(s32 *qp, s32 n);

/*----------------------------------------------------------------------------

  H264_init_rc() _initialize rate control.

-----------------------------------------------------------------------------*/
enum bool_e _h264_init_rc(struct h264_rate_control_s *rc)
{
	struct h264_virtual_buffer_s *vb = &rc->virtual_buffer;

	if ((rc->qp_max > 51))
		return ENCHW_NOK;

	/* QP -1: _initial QP estimation done by RC */
	if (rc->qp_hdr == -1) {
		s32 tmp = _h264_calculate(vb->bit_rate, rc->out_rate_denom,
					 rc->out_rate_num);
		rc->qp_hdr = _initial_qp(tmp, rc->mb_per_pic * 16 * 16);
		_pic_quant_limit(rc);
	}

	if ((rc->qp_hdr > rc->qp_max) || (rc->qp_hdr < rc->qp_min))
		return ENCHW_NOK;

	rc->mb_qp_adjustment = MIN(7, MAX(-8, rc->mb_qp_adjustment));

	/* HRD needs frame RC and macroblock RC */
	if (rc->hrd == ENCHW_YES) {
		rc->pic_rc = ENCHW_YES;
		rc->mb_rc = ENCHW_YES;
	}

	/* _macroblock RC needs frame RC */
	if (rc->mb_rc == ENCHW_YES)
		rc->pic_rc = ENCHW_YES;

	/* ROI disables macroblock RC */
	if (rc->roi_rc && rc->mb_rc)
		rc->mb_rc = ENCHW_NO;

	/* mb_qp_adjustment disables macroblock RC */
	if (rc->mb_qp_adjustment && rc->mb_rc)
		rc->mb_rc = ENCHW_NO;

	rc->coeff_cnt_max = rc->mb_per_pic * 24 * 16;
	rc->frame_coded = ENCHW_YES;
	rc->slice_type_cur = ISLICE;
	rc->slice_type_prev = PSLICE;

	rc->qp_hdr_prev = rc->qp_hdr;
	rc->fixed_qp = rc->qp_hdr;

	vb->bit_per_pic =
	    _h264_calculate(vb->bit_rate,
			    rc->out_rate_denom,
			    rc->out_rate_num);

	/* _check points are smootly distributed except last one */
	{
		struct h264_qp_ctrl_s *qp_ctrl = &rc->qp_ctrl;

		qp_ctrl->check_points = MIN(rc->mb_rows - 1, CHECK_POINTS_MAX);

		if (rc->mb_rc == ENCHW_YES)
			qp_ctrl->check_point_distance =
			    rc->mb_per_pic / (qp_ctrl->check_points + 1);
		else
			qp_ctrl->check_point_distance = 0;
	}

#if defined(TRACE_RC) && (DBGOUTPUT == fp_rc_trc)
	if (!fp_rc_trc)
		fp_rc_trc = fopen("rc.trc", "wt");
#endif

	/* new rate control algorithm */
	update_rc_error(&rc->r_error, 0x7fffffff);
	rc->frame_cnt = 0;
	rc->lin_reg.pos = 0;
	rc->lin_reg.len = 0;
	rc->lin_reg.a1 = 0;
	rc->lin_reg.a2 = 0;
	rc->lin_reg.qs[0] = q_step[51];
	rc->lin_reg.bits[0] = 0;
	rc->lin_reg.qp_prev = rc->qp_hdr;
	rc->gop_qp_sum = 0;
	rc->gop_qp_div = 0;
	vb->gop_rem = rc->gop_len;
	rc->sad = 768 * rc->mb_per_pic;
	rc->target_pic_size = 0;
	rc->frame_bit_cnt = 0;

	DBG(0, (DBGOUTPUT, "\n_init_rc: pic_rc\t\t%i  hrd\t%i  pic_skip\t%i\n",
		rc->pic_rc, rc->hrd, rc->pic_skip));
	DBG(0,
	    (DBGOUTPUT,
	     "  mb_rc\t\t\t%i  roi_rc\t%i  qp_hdr\t%i  _min,_max\t%i,%i\n",
	     rc->mb_rc, rc->roi_rc, rc->qp_hdr, rc->qp_min, rc->qp_max));
	DBG(0,
	    (DBGOUTPUT, "  check_point_distance\t%i\n",
	     rc->qp_ctrl.check_point_distance));

	DBG(0,
	    (DBGOUTPUT, "  CP_bsize\t%i\n _bit_rate\t%i\n _bit_per_pic\t%i\n",
	     vb->buffer_size, vb->bit_rate, vb->bit_per_pic));

	rc->sei.hrd = rc->hrd;

	if (rc->hrd) {
		vb->bucket_fullness =
		    _h264_calculate(vb->buffer_size, INITIAL_BUFFER_FULLNESS,
				   100);
		rc->g_delay_sum =
		    _h264_calculate(90000, vb->buffer_size, vb->bit_rate);
		rc->g_initial_delay =
		    _h264_calculate(90000, vb->bucket_fullness, vb->bit_rate);
		rc->g_initial_doffs = rc->g_delay_sum - rc->g_initial_delay;
		vb->bucket_fullness = vb->buffer_size - vb->bucket_fullness;
		/* because is the first frame. avoids if clauses
		   in virtual_buffer() */
		vb->bucket_fullness += vb->bit_per_pic;
#ifdef TRACE_RC
		rc->g_buffer_min = vb->buffer_size;
		rc->g_buffer_max = 0;
#endif
		rc->sei.icrd = (u32) rc->g_initial_delay;
		rc->sei.icrdo = (u32) rc->g_initial_doffs;

		DBG(1, (DBGOUTPUT, "\n _initial_delay\t%i\n _offset\t\t%i\n",
			rc->g_initial_delay, rc->g_initial_doffs));
	}
	return ENCHW_OK;
}

/*----------------------------------------------------------------------------

  _initial_qp()  _returns sequence initial quantization parameter.

-----------------------------------------------------------------------------*/
static s32 _initial_qp(s32 bits, s32 pels)
{
	const s32 qp_tbl[2][9] = {
		{27, 44, 72, 119, 192, 314, 453, 653, 0x7FFFFFFF},
		/*{26, 38, 59, 96, 173, 305, 545, 0x7FFFFFFF}, */
		{49, 45, 41, 37, 33, 29, 25, 21, 17}
	};
	const s32 upscale = 1000;
	s32 i = -1;

	/* prevents overflow, QP would anyway be 17 with this high bitrate
	   for all resolutions under and including 1920x1088 */
	if (bits > 1000000)
		return 17;

	/* _make room for multiplication */
	pels >>= 8;
	bits >>= 2;

	/* _adjust the bits value for the current resolution */
	bits *= pels + 250;
	ASSERT(pels > 0);
	ASSERT(bits > 0);
	bits /= 350 + (3 * pels) / 4;
	bits = _h264_calculate(bits, upscale, pels << 6);

	while (qp_tbl[0][++i] < bits)
		;

	return qp_tbl[1][i];
}

/*----------------------------------------------------------------------------
-
-      H264_filler_rc
-
-      stream watermarking. insert filler NAL unit of certain size after each
-      Nth frame.
-
-----------------------------------------------------------------------------*/
u32 _h264_filler_rc(struct h264_rate_control_s *rc, u32 frame_cnt)
{
	const u8 filler[] = {
		0, 9, 0, 9, 9, 9, 0, 2, 2, 0
	};
	u32 idx;

	if (rc->filler_idx == (u32) (-1))
		rc->filler_idx = sizeof(filler) / sizeof(*filler) - 1;

	idx = rc->filler_idx;
	if (frame_cnt != 0 && ((frame_cnt % 128) == 0))
		idx++;
	idx %= sizeof(filler) / sizeof(*filler);

	if (idx != rc->filler_idx) {
		rc->filler_idx = idx;
		return filler[idx] + 1;
	}
	return 0;
}

/*----------------------------------------------------------------------------
  _virtual_buffer()  _return difference of target and real buffer fullness.
  _virtual buffer and real bit count grow until one second.  _after one second
  output bit rate per second is removed from virtual_bit_cnt and real_bit_cnt
  bit drifting has been taken care.

  _if the leaky bucket in VBR mode becomes empty (e.g. underflow), those
  R * T_e bits are lost and must be decremented from virtual_bit_cnt. (NOTE:
  drift calculation will mess virtual_bit_cnt up, so the loss is added to
  real_bit_cnt)
-----------------------------------------------------------------------------*/
static s32 _virtual_buffer(struct h264_virtual_buffer_s *vb,
	s32 time_inc, enum true_e hrd)
{
	s32 drift, target, bit_per_pic = vb->bit_per_pic;
	if (hrd) {
#if RC_CBR_HRD
		/* in CBR mode, bucket _must not_ underflow. insert filler when
		 * needed. */
		vb->bucket_fullness -= bit_per_pic;
#else
		if (vb->bucket_fullness >= bit_per_pic) {
			vb->bucket_fullness -= bit_per_pic;
		} else {
			vb->real_bit_cnt += (bit_per_pic - vb->bucket_fullness);
			vb->bucket_fullness = 0;
		}
#endif
	}

	/* _saturate real_bit_cnt, this is to prevent overflows caused
	   by much greater bitrate setting than is really possible
	   to reach */
	if (vb->real_bit_cnt > 0x1FFFFFFF)
		vb->real_bit_cnt = 0x1FFFFFFF;
	if (vb->real_bit_cnt < -0x1FFFFFFF)
		vb->real_bit_cnt = -0x1FFFFFFF;

	vb->pic_time_inc += time_inc;
	vb->virtual_bit_cnt +=
	    _h264_calculate(vb->bit_rate, time_inc, vb->time_scale);
	target = vb->virtual_bit_cnt - vb->real_bit_cnt;

	/* saturate target, prevents rc going totally out of control.
	   this situation should never happen. */
	if (target > 0x1FFFFFFF)
		target = 0x1FFFFFFF;
	if (target < -0x1FFFFFFF)
		target = -0x1FFFFFFF;

	/* pic_time_inc must be in range of [0, time_scale) */
	while (vb->pic_time_inc >= vb->time_scale) {
		vb->pic_time_inc -= vb->time_scale;
		vb->virtual_bit_cnt -= vb->bit_rate;
		vb->real_bit_cnt -= vb->bit_rate;
	}
	drift = _h264_calculate(vb->bit_rate,
				vb->pic_time_inc,
				vb->time_scale);
	drift -= vb->virtual_bit_cnt;
	vb->virtual_bit_cnt += drift;

	DBG(1, (DBGOUTPUT, "virtual_bit_cnt:\t\t%6i  real_bit_cnt: %i  ",
		vb->virtual_bit_cnt, vb->real_bit_cnt));
	DBG(1, (DBGOUTPUT, "target: %i  time_inc: %i\n", target, time_inc));
	return target;
}

/*----------------------------------------------------------------------------
  H264_after_pic_rc()  _update source model, bit rate target error and linear
  regression model for frame QP calculation.if HRD enabled, check leaky bucket
  status and return RC_OVERFLOW if coded frame must be skipped. _otherwise
  returns number of required filler payload bytes.
-----------------------------------------------------------------------------*/
s32 _h264_after_pic_rc(struct h264_rate_control_s *rc,
	u32 non_zero_cnt, u32 byte_cnt, u32 qp_sum)
{
	struct h264_virtual_buffer_s *vb = &rc->virtual_buffer;
	s32 bit_per_pic = rc->virtual_buffer.bit_per_pic;
	s32 tmp, stat, bit_cnt = (s32) byte_cnt * 8;

	(void)bit_per_pic;
	rc->qp_sum = (s32) qp_sum;
	rc->frame_bit_cnt = bit_cnt;
	rc->non_zero_cnt = non_zero_cnt;
	rc->slice_type_prev = rc->slice_type_cur;

	if (rc->target_pic_size)
		tmp =
		    ((bit_cnt - rc->target_pic_size) * 100) /
		    rc->target_pic_size;
	else
		tmp = -1;

	DBG(0, (DBGOUTPUT, "\nAFTER PIC RC:\n"));
	DBG(0, (DBGOUTPUT, "_bit_cnt %3d  _bit_err/avg %3d%%  ", bit_cnt,
		((bit_cnt - bit_per_pic) * 100) / (bit_per_pic + 1)));
	DBG(1, (DBGOUTPUT, "_bit_err/target %3i%%  qp_hdr %2i  avg_qp %4i\n",
		tmp, rc->qp_hdr, rc->qp_sum / rc->mb_per_pic));

	/* _calculate the source parameter only for INTER frames */
	if (rc->slice_type_cur != ISLICE && rc->slice_type_cur != ISLICES)
		_source_parameter(rc, rc->non_zero_cnt);

	/* _needs number of bits used for residual */
	if ((rc->slice_type_cur != ISLICE && rc->slice_type_cur != ISLICES) ||
	    (rc->gop_len == 1)) {
		s32 frame_avg_qp = DIV(rc->qp_sum, rc->mb_per_pic);

		/* ROI and MB QP adjusting can mess up average QP,
		 * so we always use the RC target QP for comparison */
		frame_avg_qp = rc->qp_hdr_prev;

		update_tables(&rc->lin_reg, frame_avg_qp,
			      _h264_calculate(bit_cnt, 131072, rc->sad));
		update_overhead(&rc->overhead, 0, 2);

		if (vb->gop_rem == rc->gop_len - 1) {
			/* _first INTER frame of GOP */
			update_rc_error(&rc->r_error, 0x7fffffff);
			DBG(1, (DBGOUTPUT, "P    --- I     --- D     ---\n"));
		} else {
			/* store the error between target and actual frame
			 * size saturate the error to avoid inter frames with
			 * mostly intra M_bs to affect too much */
			update_rc_error(&rc->r_error,
					MIN(bit_cnt - rc->target_pic_size,
					    2 * rc->target_pic_size));
		}
		update_model(&rc->lin_reg);
	} else {
		DBG(1, (DBGOUTPUT, "P    xxx I     xxx D     xxx\n"));
	}

	/* _post-frame skip if HRD buffer overflow */
	if ((rc->hrd == ENCHW_YES) &&
	    (bit_cnt > (vb->buffer_size - vb->bucket_fullness))) {
		DBG(1, (DBGOUTPUT, "_be: %7i  ", vb->bucket_fullness));
		DBG(1, (DBGOUTPUT, "filler_bits %5i  ", 0));
		DBG(1, (DBGOUTPUT, "bit_cnt %d  space_left %d  ",
			bit_cnt, (vb->buffer_size - vb->bucket_fullness)));
		DBG(1,
		    (DBGOUTPUT,
		     "buf_size %d  bucket_fullness %d  bit_per_pic %d\n",
		     vb->buffer_size, vb->bucket_fullness, bit_per_pic));
		DBG(0, (DBGOUTPUT, "HRD overflow, frame discard\n"));
		rc->frame_coded = ENCHW_NO;
		return H264RC_OVERFLOW;
	} else {
		vb->bucket_fullness += bit_cnt;
		vb->real_bit_cnt += bit_cnt;
	}

	if (rc->hrd == ENCHW_NO)
		return 0;

	tmp = 0;

#if RC_CBR_HRD
	/* _bits needed to prevent bucket underflow */
	tmp = bit_per_pic - vb->bucket_fullness;

	if (tmp > 0) {
		tmp = (tmp + 7) / 8;
		vb->bucket_fullness += tmp * 8;
		vb->real_bit_cnt += tmp * 8;
	} else {
		tmp = 0;
	}
#endif

	/* _update _buffering _info */
	stat = vb->buffer_size - vb->bucket_fullness;

	rc->g_initial_delay = _h264_calculate(90000, stat, vb->bit_rate);
	rc->g_initial_doffs = rc->g_delay_sum - rc->g_initial_delay;

	rc->sei.icrd = (u32) rc->g_initial_delay;
	rc->sei.icrdo = (u32) rc->g_initial_doffs;

	DBG(1, (DBGOUTPUT, "initial_delay: %5i  ", rc->g_initial_delay));
	DBG(1, (DBGOUTPUT, "initial_doffs: %5i\n", rc->g_initial_doffs));
	DBG(1, (DBGOUTPUT, "_be: %7i  ", vb->bucket_fullness));
	DBG(1, (DBGOUTPUT, "filler_bits %5i\n", tmp * 8));

#ifdef TRACE_RC
	if (vb->bucket_fullness < rc->g_buffer_min)
		rc->g_buffer_min = vb->bucket_fullness;
	if (vb->bucket_fullness > rc->g_buffer_max)
		rc->g_buffer_max = vb->bucket_fullness;
	DBG(1,
	    (DBGOUTPUT, "\n_leaky _bucket _min: %i (%d%%)  _max: %i (%d%%)\n",
	     rc->g_buffer_min, rc->g_buffer_min * 100 / vb->buffer_size,
	     rc->g_buffer_max, rc->g_buffer_max * 100 / vb->buffer_size));
#endif
	return tmp;
}

/*----------------------------------------------------------------------------
  H264_before_pic_rc()  _update virtual buffer, and calculate pic_init_qp
  for current picture , and coded status.
-----------------------------------------------------------------------------*/
void _h264_before_pic_rc(struct h264_rate_control_s *rc,
	u32 time_inc, u32 slice_type)
{
	struct h264_virtual_buffer_s *vb = &rc->virtual_buffer;
	s32 i, tmp = 0;

	ASSERT((rc->roi_rc && rc->mb_rc) == 0);

	rc->frame_coded = ENCHW_YES;
	rc->slice_type_cur = slice_type;

	DBG(0, (DBGOUTPUT, "\nBEFORE PIC RC:\n"));
	DBG(0, (DBGOUTPUT, "_frame type current\t%2i\n", slice_type));

	tmp = _virtual_buffer(&rc->virtual_buffer, (s32) time_inc, rc->hrd);

	for (i = 0; i < CHECK_POINTS_MAX; i++)
		rc->qp_ctrl.word_cnt_target[i] = 0;

	if (rc->slice_type_cur == ISLICE ||
	    rc->slice_type_cur == ISLICES ||
	    vb->gop_rem == 1)
		vb->gop_rem = rc->gop_len;
	else
		vb->gop_rem--;

	/* _calculate target size for this picture */
	rc->target_pic_size =
	    vb->bit_per_pic + DIV(tmp, MAX(rc->virtual_buffer.gop_rem, 3));

	rc->target_pic_size = MAX(0, rc->target_pic_size);

	DBG(1, (DBGOUTPUT, "_gop_rem: %4i  ", vb->gop_rem));
	DBG(1, (DBGOUTPUT, "_rd: %6d  ", avg_rc_error(&rc->r_error)));
	DBG(1, (DBGOUTPUT, "_tr: %7d\n", rc->target_pic_size));

	if (rc->pic_skip)
		_pic_skip(rc);

	/* determine initial quantization parameter for current picture */
	_pic_quant(rc);

	/* quantization parameter user defined limitations */
	_pic_quant_limit(rc);
	/* _store the start QP, before ROI adjustment */
	rc->qp_hdr_prev = rc->qp_hdr;

	if (rc->slice_type_cur == ISLICE || rc->slice_type_cur == ISLICES) {
		if (rc->fixed_intra_qp)
			rc->qp_hdr = rc->fixed_intra_qp;
		else if (rc->slice_type_prev != ISLICE &&
			 rc->slice_type_prev != ISLICES)
			rc->qp_hdr += rc->intra_qp_delta;

		/* quantization parameter user defined limitations
		   still apply */
		_pic_quant_limit(rc);
	} else {
		/* trace the QP over GOP, excluding _intra QP */
		rc->gop_qp_sum += rc->qp_hdr;
		rc->gop_qp_div++;
	}

	/* mb rate control (check point rate control) */
#ifdef ROI_SUPPORT
	if (rc->roi_rc) {
		H264_enc_roi_model(rc);
		_pic_quant_limit(rc);
	} else
#endif
	if (rc->mb_rc)
		_mb_quant(rc);

	/* reset counters */
	rc->qp_sum = 0;
	rc->qp_last_coded = rc->qp_hdr;
	rc->qp_target = rc->qp_hdr;
	rc->non_zero_cnt = 0;

	DBG(0, (DBGOUTPUT, "_frame type current\t%i\n", rc->slice_type_cur));
	DBG(0, (DBGOUTPUT, "_frame coded\t\t%2i\n", rc->frame_coded));
	DBG(0, (DBGOUTPUT, "_frame qp_hdr\t\t%2i\n", rc->qp_hdr));

	for (i = 0; i < CHECK_POINTS_MAX; i++)
		DBG(1, (DBGOUTPUT, "CP %i  mb_num %4i  w_targ %5i\n", i,
			(rc->qp_ctrl.check_point_distance * (i + 1)),
			rc->qp_ctrl.word_cnt_target[i] * 4));

	rc->sei.crd += time_inc;

	rc->sei.dod = 0;
}

/*----------------------------------------------------------------------------

  _mb_quant()

-----------------------------------------------------------------------------*/
void _mb_quant(struct h264_rate_control_s *rc)
{
	s32 non_zero_target;

	/* disable mb rc for intra slices, because coeff_target
	   will be wrong */
	if (rc->slice_type_cur == ISLICE || rc->slice_type_cur == ISLICES ||
	    rc->src_prm == 0) {
		return;
	}

	/* required zero cnt */
	non_zero_target = _h264_calculate(rc->target_pic_size,
					  256, rc->src_prm);
	non_zero_target = MIN(rc->coeff_cnt_max, MAX(0, non_zero_target));

	non_zero_target = MIN(0x7FFFFFFFU / 1024U, (u32) non_zero_target);

	rc->virtual_buffer.non_zero_target = non_zero_target;

	/* use linear model when previous frame can't be used for prediction */
	if ((rc->slice_type_cur != rc->slice_type_prev) ||
	    (rc->non_zero_cnt == 0))
		_linear_model(rc);
	else
		_adaptive_model(rc);
}

void _linear_model(struct h264_rate_control_s *rc)
{
	const s32 sscale = 1024;
	struct h264_qp_ctrl_s *qc = &rc->qp_ctrl;
	s32 scaler;
	s32 i;
	s32 tmp, non_zero_target = rc->virtual_buffer.non_zero_target;

	ASSERT(non_zero_target < (0x7FFFFFFF / sscale));

	if (non_zero_target > 0)
		scaler = _h264_calculate(non_zero_target,
					 sscale,
					 (s32)rc->mb_per_pic);
	else
		return;

	DBG(1,
	    (DBGOUTPUT,
	     " _linear _target: %8d prev_cnt:\t %6d _scaler:\t %6d\n",
	     non_zero_target, rc->non_zero_cnt, scaler / sscale));

	for (i = 0; i < rc->qp_ctrl.check_points; i++) {
		tmp =
		    (scaler * (qc->check_point_distance * (i + 1) + 1)) /
		    sscale;
		tmp = MIN(WORD_CNT_MAX, tmp / 4 + 1);
		qc->word_cnt_target[i] = tmp;
	}

	/* calculate nz count for avg. bits per frame */
	tmp = _h264_calculate(rc->virtual_buffer.bit_per_pic,
			      256, rc->src_prm);

	DBG(1, (DBGOUTPUT, "_error _limit:\t %8d _src_prm:\t %6d\n",
		tmp, rc->src_prm / 256));

	qc->word_error[0] = -tmp * 3;
	qc->qp_change[0] = -3;
	qc->word_error[1] = -tmp * 2;
	qc->qp_change[1] = -2;
	qc->word_error[2] = -tmp * 1;
	qc->qp_change[2] = -1;
	qc->word_error[3] = tmp * 1;
	qc->qp_change[3] = 0;
	qc->word_error[4] = tmp * 2;
	qc->qp_change[4] = 1;
	qc->word_error[5] = tmp * 3;
	qc->qp_change[5] = 2;
	qc->word_error[6] = tmp * 4;
	qc->qp_change[6] = 3;

	for (i = 0; i < CTRL_LEVELS; i++) {
		tmp = qc->word_error[i];
		tmp = CLIP3(-32768, 32767, tmp / 4);
		qc->word_error[i] = tmp;
	}
}

void _adaptive_model(struct h264_rate_control_s *rc)
{
	const s32 sscale = 1024;
	struct h264_qp_ctrl_s *qc = &rc->qp_ctrl;
	s32 i;
	s32 tmp, non_zero_target = rc->virtual_buffer.non_zero_target;
	s32 scaler;

	ASSERT(non_zero_target < (0x7FFFFFFF / sscale));

	if ((non_zero_target > 0) && (rc->non_zero_cnt > 0))
		scaler =
		    _h264_calculate(non_zero_target, sscale, rc->non_zero_cnt);
	else
		return;
	DBG(1,
	    (DBGOUTPUT,
	     "_adaptive _target: %8d prev_cnt:\t %6d _scaler:\t %6d\n",
	     non_zero_target, rc->non_zero_cnt, scaler / sscale));

	for (i = 0; i < rc->qp_ctrl.check_points; i++) {
		tmp = (s32) (qc->word_cnt_prev[i] * scaler) / sscale;
		tmp = MIN(WORD_CNT_MAX, tmp / 4 + 1);
		qc->word_cnt_target[i] = tmp;
		DBG(2,
		    (DBGOUTPUT,
		     " CP %i  word_cnt_prev %6i  word_cnt_target %6i\n", i,
		     qc->word_cnt_prev[i], qc->word_cnt_target[i]));
	}

	/* _qp change table */
	/* calculate nz count for avg. bits per frame */
	tmp =
	    _h264_calculate(rc->virtual_buffer.bit_per_pic, 256,
			   (rc->src_prm * 3));

	DBG(1, (DBGOUTPUT, "_error _limit:\t %8d _src_prm:\t %6d\n",
		tmp, rc->src_prm / 256));

	qc->word_error[0] = -tmp * 3;
	qc->qp_change[0] = -3;
	qc->word_error[1] = -tmp * 2;
	qc->qp_change[1] = -2;
	qc->word_error[2] = -tmp * 1;
	qc->qp_change[2] = -1;
	qc->word_error[3] = tmp * 1;
	qc->qp_change[3] = 0;
	qc->word_error[4] = tmp * 2;
	qc->qp_change[4] = 1;
	qc->word_error[5] = tmp * 3;
	qc->qp_change[5] = 2;
	qc->word_error[6] = tmp * 4;
	qc->qp_change[6] = 3;

	for (i = 0; i < CTRL_LEVELS; i++) {
		tmp = qc->word_error[i];
		tmp = CLIP3(-32768, 32767, tmp / 4);
		qc->word_error[i] = tmp;
	}
}

/*----------------------------------------------------------------------------

  _source_parameter()  _source parameter of last coded frame. _parameters
  has been scaled up by factor 256.

-----------------------------------------------------------------------------*/
void _source_parameter(struct h264_rate_control_s *rc, s32 non_zero_cnt)
{
	ASSERT(rc->qp_sum <= 51 * rc->mb_per_pic);
	ASSERT(non_zero_cnt <= rc->coeff_cnt_max);
	ASSERT(non_zero_cnt >= 0 && rc->coeff_cnt_max >= 0);

	/* AVOID division by zero */
	if (non_zero_cnt == 0)
		non_zero_cnt = 1;

	rc->src_prm = _h264_calculate(rc->frame_bit_cnt, 256, non_zero_cnt);

	DBG(1, (DBGOUTPUT, "non_zero_cnt %6i, src_prm %i\n",
		non_zero_cnt, rc->src_prm / 256));
}

/*----------------------------------------------------------------------------
  _pic_skip()  _decrease framerate if not enough bits available.
-----------------------------------------------------------------------------*/
void _pic_skip(struct h264_rate_control_s *rc)
{
	struct h264_virtual_buffer_s *vb = &rc->virtual_buffer;
	s32 bit_available = vb->virtual_bit_cnt - vb->real_bit_cnt;
	s32 skip_inc_limit = -vb->bit_per_pic / 3;
	s32 skip_dec_limit = vb->bit_per_pic / 3;

	/* when frame_rc is enabled, skip_frame_target is not allowed to be > 1
	 * this makes sure that not too many frames is skipped and lets
	 * the frame_rc adjust QP instead of skipping many frames */
	if (((rc->pic_rc == ENCHW_NO) || (vb->skip_frame_target == 0)) &&
	    (bit_available < skip_inc_limit))
		vb->skip_frame_target++;

	if ((bit_available > skip_dec_limit) && vb->skip_frame_target > 0)
		vb->skip_frame_target--;

	if (vb->skipped_frames < vb->skip_frame_target) {
		vb->skipped_frames++;
		rc->frame_coded = ENCHW_NO;
	} else {
		vb->skipped_frames = 0;
	}
}

/*----------------------------------------------------------------------------
-
- pic_quant()  calculate quantization parameter for next frame.
-              in the beginning of GOP use previous GOP average QP and
-              otherwise find new QP using the target size and previous
-              frames Q_ps and bit counts.
-----------------------------------------------------------------------------*/
void _pic_quant(struct h264_rate_control_s *rc)
{
	s32 tmp = 0;
	s32 avg_overhd, tmp_value, avg_rc_err;
	enum true_e use_qp_delta_limit = ENCHW_YES;

	if (rc->pic_rc != ENCHW_YES) {
		rc->qp_hdr = rc->fixed_qp;
		DBG(1,
		    (DBGOUTPUT, "R/cx:  xxxx  QP: xx xx D: xxxx newQP: xx\n"));
		return;
	}

	/* _if HRD is enabled we must make sure this frame fits in buffer */
	if (rc->hrd == ENCHW_YES) {
		s32 bits_available =
		    (rc->virtual_buffer.buffer_size -
		     rc->virtual_buffer.bucket_fullness);

		/* if the previous frame didn't fit the buffer we don't
		   limit QP change */
		if (rc->frame_bit_cnt > bits_available)
			use_qp_delta_limit = ENCHW_NO;
	}

	/* determine initial quantization parameter for current picture */
	if (rc->slice_type_cur == ISLICE || rc->slice_type_cur == ISLICES) {
		avg_overhd = avg_overhead(&rc->overhead);
		/* _if all frames or every other frame is intra we
		 * calculate new QP for intra the same way as for inter */
		if (rc->gop_len == 1 || rc->gop_len == 2) {
			s32 ret = _h264_calculate
				(rc->target_pic_size - avg_overhd,
				 131072, rc->sad);
			tmp = new_pic_quant(&rc->lin_reg, ret,
					    use_qp_delta_limit);
		} else {
			DBG(1,
			    (DBGOUTPUT,
			     "R/cx:  xxxx  QP: xx xx D:  xxxx newQP: xx\n"));
			tmp = gop_avg_qp(rc);
		}
		if (tmp)
			rc->qp_hdr = tmp;
	} else if (rc->slice_type_prev == ISLICE ||
		   rc->slice_type_prev == ISLICES) {
		/* previous frame was intra, use the same QP */
		DBG(1,
		    (DBGOUTPUT, "R/cx:  xxxx  QP: == == D:  ==== newQP: ==\n"));
		rc->qp_hdr = rc->qp_hdr_prev;
	} else {
		/* calculate new QP by matching to previous frames R-Q curve */
		avg_rc_err = avg_rc_error(&rc->r_error);
		avg_overhd = avg_overhead(&rc->overhead);
		tmp_value = _h264_calculate(rc->target_pic_size - avg_rc_err -
					   avg_overhd, 131072, rc->sad);
		rc->qp_hdr =
		    new_pic_quant(&rc->lin_reg, tmp_value, use_qp_delta_limit);
	}
}

void _pic_quant_limit(struct h264_rate_control_s *rc)
{
	rc->qp_hdr = MIN(rc->qp_max, MAX(rc->qp_min, rc->qp_hdr));
}

/*----------------------------------------------------------------------------

calculate()  I try to avoid overflow and calculate good enough result of a*b/c

-----------------------------------------------------------------------------*/
s32 _h264_calculate(s32 a, s32 b, s32 c)
{
	u32 left = 32;
	u32 right = 0;
	u32 shift;
	s32 sign = 1;
	s32 tmp;

	if (a == 0 || b == 0)
		return 0;
	else if ((a * b / b) == a && c != 0)
		return a * b / c;
	if (a < 0) {
		sign = -1;
		a = -a;
	}
	if (b < 0) {
		sign *= -1;
		b = -b;
	}
	if (c < 0) {
		sign *= -1;
		c = -c;
	}

	if (c == 0)
		return 0x7FFFFFFF * sign;

	if (b > a) {
		tmp = b;
		b = a;
		a = tmp;
	}

	for (--left; (((u32) a << left) >> left) != (u32) a; --left)
		;

	/* unsigned values have one more bit on left,
	   we want signed accuracy. shifting signed values gives
	   lint warnings */
	left--;

	while (((u32) b >> right) > (u32) c)
		right++;

	if (right > left) {
		return 0x7FFFFFFF * sign;
	} else {
		u32 tmp;
		shift = left - right;
		tmp = (u32)a << shift;
		tmp /=  (u32)c;
		tmp *= (u32)b;
		tmp >>= shift;
		return (s32)tmp * sign;
	}
}

/*----------------------------------------------------------------------------
  avg_rc_error()  PI(D)-control for rate prediction error.
-----------------------------------------------------------------------------*/
static s32 avg_rc_error(struct lin_reg_s *p)
{
	return DIV(p->bits[2] * 4 + p->bits[1] * 6 + p->bits[0] * 0, 100);
}

/*----------------------------------------------------------------------------
  update_overhead()  _update PI(D)-control values
-----------------------------------------------------------------------------*/
static void update_rc_error(struct lin_reg_s *p, s32 bits)
{
	p->len = 3;

	if (bits == (s32) 0x7fffffff) {
		/* RESET */
		p->bits[0] = 0;
		p->bits[1] = 0;
		p->bits[2] = 0;
		return;
	}
	p->bits[0] = bits - p->bits[2];	/* _derivative */
	p->bits[1] = bits + p->bits[1];	/* _integral */
	p->bits[2] = bits;	/* _proportional */
	DBG(1,
	    (DBGOUTPUT, "P %6d I %7d D %7d\n", p->bits[2], p->bits[1],
	     p->bits[0]));
}

/*----------------------------------------------------------------------------
  avg_overhead()  _average number of bits used for overhead data.
-----------------------------------------------------------------------------*/
static s32 avg_overhead(struct lin_reg_s *p)
{
	s32 i, tmp;

	if (p->len) {
		for (i = 0, tmp = 0; i < p->len; i++)
			tmp += p->bits[i];
		return DIV(tmp, p->len);
	}
	return 0;
}

/*----------------------------------------------------------------------------
  update_overhead()  _update overhead (non texture data) table. _only statistics
  of PSLICE, please.
-----------------------------------------------------------------------------*/
static void update_overhead(struct lin_reg_s *p, s32 bits, s32 clen)
{
	s32 tmp = p->pos;

	p->bits[tmp] = bits;

	if (++p->pos >= clen)
		p->pos = 0;
	if (p->len < clen)
		p->len++;
}

/*----------------------------------------------------------------------------
  gop_avg_qp()  _average quantization parameter of P frames of the previous GOP.
-----------------------------------------------------------------------------*/
s32 gop_avg_qp(struct h264_rate_control_s *rc)
{
	s32 tmp = 0;

	if (rc->gop_qp_sum)
		tmp = DIV(rc->gop_qp_sum, rc->gop_qp_div);
	rc->gop_qp_sum = 0;
	rc->gop_qp_div = 0;

	return tmp;
}

/*----------------------------------------------------------------------------
  new_pic_quant()  calculate new quantization parameter from the 2nd degree R-Q
  equation. _further adjust _qp for "smoother" visual quality.
-----------------------------------------------------------------------------*/
static s32 new_pic_quant(struct lin_reg_s *p, s32 bits,
	enum true_e use_qp_delta_limit)
{
	s32 tmp, qp_best = p->qp_prev, qp = p->qp_prev, diff;
	s32 diff_prev = 0, qp_prev = 0, diff_best = 0x7FFFFFFF;

	DBG(1, (DBGOUTPUT, "R/cx:%6d ", bits));

	if (p->a1 == 0 && p->a2 == 0) {
		DBG(1, (DBGOUTPUT, " QP: xx xx D:  ==== newQP: %2d\n", qp));
		return qp;
	}
	if (bits <= 0) {
		if (use_qp_delta_limit)
			qp = MIN(51, MAX(0, qp + QP_DELTA));
		else
			qp = MIN(51, MAX(0, qp + 10));

		DBG(1, (DBGOUTPUT, " QP: xx xx D:  ---- newQP: %2d\n", qp));
		return qp;
	}

	do {
		tmp = DIV(p->a1, q_step[qp]);
		tmp += DIV(p->a2, q_step[qp] * q_step[qp]);
		diff = ABS(tmp - bits);

		if (diff < diff_best) {
			if (diff_best == 0x7FFFFFFF) {
				diff_prev = diff;
				qp_prev = qp;
			} else {
				diff_prev = diff_best;
				qp_prev = qp_best;
			}
			diff_best = diff;
			qp_best = qp;
			if ((tmp - bits) <= 0) {
				if (qp < 1)
					break;
				qp--;
			} else {
				if (qp > 50)
					break;
				qp++;
			}
		} else {
			break;
		}
	} while ((qp >= 0) && (qp <= 51));
	qp = qp_best;

	DBG(1,
	    (DBGOUTPUT, " QP: %2d %2d D: %5d", qp, qp_prev,
	     diff_prev - diff_best));

	/* _one unit change in _qp changes rate about 12% ca. 1/8. _if the
	 * difference is less than half use the one closer to previous value */
	if (ABS(diff_prev - diff_best) <= ABS(bits) / 16)
		qp = qp_prev;
	DBG(1, (DBGOUTPUT, " newQP: %2d\n", qp));

	/* limit qp change for smoother visual quality */
	if (use_qp_delta_limit) {
		tmp = qp - p->qp_prev;
		if (tmp > QP_DELTA)
			qp = p->qp_prev + QP_DELTA;
		else if (tmp < -QP_DELTA)
			qp = p->qp_prev - QP_DELTA;
	}

	return qp;
}

/*----------------------------------------------------------------------------
  update_tables()  only statistics of PSLICE, please.
-----------------------------------------------------------------------------*/
static void update_tables(struct lin_reg_s *p, s32 qp, s32 bits)
{
	const s32 clen = 10;
	s32 tmp = p->pos;

	p->qp_prev = qp;
	p->qs[tmp] = q_step[qp];
	p->bits[tmp] = bits;

	if (++p->pos >= clen)
		p->pos = 0;
	if (p->len < clen)
		p->len++;
}

/*----------------------------------------------------------------------------
update_model()  update model parameter by linear regression.
-----------------------------------------------------------------------------*/
static void update_model(struct lin_reg_s *p)
{
	s32 *qs = p->qs, *r = p->bits, n = p->len;
	s32 i, a1, a2, sx = lin_sx(qs, n), sy = lin_sy(qs, r, n);

	for (i = 0; i < n; i++)
		DBG(2, (DBGOUTPUT, "model: qs %i  r %i\n", qs[i], r[i]));

	a1 = lin_sxy(qs, r, n);
	a1 = a1 < I32_MAX / n ? a1 * n : I32_MAX;

	if (sy == 0)
		a1 = 0;
	else
		a1 -= sx < I32_MAX / sy ? sx * sy : I32_MAX;

	a2 = (lin_nsxx(qs, n) - (sx * sx));
	if (a2 == 0) {
		if (p->a1 == 0)
			/* _if encountered in the beginning */
			a1 = 0;
		else
			a1 = (p->a1 * 2) / 3;
	} else {
		a1 = _h264_calculate(a1, DSCY, a2);
	}

	/* _value of a1 shouldn't be excessive (small) */
	a1 = MAX(a1, -262144);
	a1 = MIN(a1, 262143);

	ASSERT(ABS(a1) * sx >= 0);
	ASSERT(sx * DSCY >= 0);
	a2 = DIV(sy * DSCY, n) - DIV(a1 * sx, n);

	DBG(2, (DBGOUTPUT, "model: a2:%9d  a1:%8d\n", a2, a1));

	if (p->len > 0) {
		p->a1 = a1;
		p->a2 = a2;
	}
}

/*----------------------------------------------------------------------------
  lin_sy()  calculate value of _sy for n points.
-----------------------------------------------------------------------------*/
static s32 lin_sy(s32 *qp, s32 *r, s32 n)
{
	s32 sum = 0;

	while (n--) {
		sum += qp[n] * qp[n] * r[n];
		if (sum < 0)
			return I32_MAX / DSCY;
	}
	return DIV(sum, DSCY);
}

/*----------------------------------------------------------------------------
  lin_sx()  calculate value of _sx for n points.
-----------------------------------------------------------------------------*/
static s32 lin_sx(s32 *qp, s32 n)
{
	s32 tmp = 0;

	while (n--) {
		ASSERT(qp[n]);
		tmp += qp[n];
	}
	return tmp;
}

/*----------------------------------------------------------------------------
  lin_sxy()  calculate value of _sxy for n points.
-----------------------------------------------------------------------------*/
static s32 lin_sxy(s32 *qp, s32 *r, s32 n)
{
	s32 tmp, sum = 0;

	while (n--) {
		tmp = qp[n] * qp[n] * qp[n];
		if (tmp > r[n])
			sum += DIV(tmp, DSCY) * r[n];
		else
			sum += tmp * DIV(r[n], DSCY);
		if (sum < 0)
			return I32_MAX;
	}
	return sum;
}

/*----------------------------------------------------------------------------
  lin_nsxx()  calculate value of n * _sxy for n points.
-----------------------------------------------------------------------------*/
static s32 lin_nsxx(s32 *qp, s32 n)
{
	s32 tmp = 0, sum = 0, d = n;

	while (n--) {
		tmp = qp[n];
		tmp *= tmp;
		sum += d * tmp;
	}
	return sum;
}
