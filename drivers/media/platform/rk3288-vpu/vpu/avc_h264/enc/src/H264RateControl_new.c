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
  Module defines
-----------------------------------------------------------------------------*/

/* Define this if strict bitrate control is needed, each window has a strict
 * bit budget. Otherwise a moving window is used for smoother quality.
#define RC_WINDOW_STRICT*/

#ifdef TRACE_RC
#include <stdio.h>
FILE *fp_rc_trc;
/* _select debug output: fp_rc_trc or stdout */
#define DBGOUTPUT fp_rc_trc
/* _select debug level: 0 = minimum, 2 = maximum */
#define DBG_LEVEL 2
#define DBG(l, str)	do \
			{ \
				if (l <= DBG_LEVEL) \
					printk(str); \
			} while (0)
#else
#define DBG(l, str)
#endif

#define INITIAL_BUFFER_FULLNESS		60/* decoder _buffer in procents */
#define MIN_PIC_SIZE			50/* procents from pic_per_pic */

#define DIV(a, b)	((b) ? ((a) + (SIGN(a) * (b)) / 2) / (b) : (a))
#define DSCY		32	/* n * 32 */
#define I32_MAX		2147483647	/* 2 ^ 31 - 1 */
#define QP_DELTA	2
#define QP_DELTA_LIMIT	10
#define INTRA_QP_DELTA	(0)
#define WORD_CNT_MAX	65535

/*----------------------------------------------------------------------------
  _local structures
-----------------------------------------------------------------------------*/
/* q_step values scaled up by 4 and evenly rounded */
s32 q_step[53] = {
	3, 3, 3, 4, 4, 5, 5, 6, 7, 7, 8, 9, 10, 11,
	13, 14, 16, 18, 20, 23, 25, 28, 32, 36, 40, 45, 51, 57, 64, 72, 80, 90,
	101, 114, 128, 144, 160, 180, 203, 228, 256, 288, 320, 360, 405, 456,
	513, 577, 640, 720, 810, 896
};

/*----------------------------------------------------------------------------
  _local function prototypes
-----------------------------------------------------------------------------*/

static s32 _initial_qp_new(s32 bits, s32 pels);
static void _mb_quant_new(struct h264_rate_control_s *rc);
static void _linear_model_new(struct h264_rate_control_s *rc);
static void _adaptive_model_new(struct h264_rate_control_s *rc);
static void _source_parameter_new(struct h264_rate_control_s *rc,
	s32 non_zero_cnt);
static void _pic_skip_new(struct h264_rate_control_s *rc);
static void _pic_quant_limit_new(struct h264_rate_control_s *rc);
static s32 _virtual_buffer_new(struct h264_virtual_buffer_s *vb,
	s32 time_inc, enum true_e hrd);
static void _pic_quant_new(struct h264_rate_control_s *rc);
static s32 avg_rc_error_new(struct lin_reg_s *p);
static void update_rc_error_new(struct lin_reg_s *p, s32 bits);
static s32 gop_avg_qp_new(struct h264_rate_control_s *rc);
static s32 new_pic_quant_new(struct lin_reg_s *p, s32 bits,
			     enum true_e use_qp_delta_limit);
static s32 get_avg_bits_new(struct lin_reg_s *p, s32 n);
static void update_tables_new(struct lin_reg_s *p, s32 qp, s32 bits);
static void update_model_new(struct lin_reg_s *p);
static s32 lin_sy_new(s32 *qp, s32 *r, s32 n);
static s32 lin_sx_new(s32 *qp, s32 n);
static s32 lin_sxy_new(s32 *qp, s32 *r, s32 n);
static s32 lin_nsxx_new(s32 *qp, s32 n);

enum bool_e _h264_init_rc_new(struct h264_rate_control_s *rc)
{
	struct h264_virtual_buffer_s *vb = &rc->virtual_buffer;

	if ((rc->qp_max > 51))
		return ENCHW_NOK;

	/* QP -1: initial QP estimation done by RC */
	if (rc->qp_hdr == -1) {
		s32 tmp = _h264_calculate(vb->bit_rate, rc->out_rate_denom,
					 rc->out_rate_num);
		rc->qp_hdr = _initial_qp_new(tmp, rc->mb_per_pic * 16 * 16);
		_pic_quant_limit_new(rc);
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

	/* check points are smootly distributed except last one */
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
	update_rc_error_new(&rc->r_error, 0x7fffffff);
	update_rc_error_new(&rc->intra_error, 0x7fffffff);
	rc->frame_cnt = 0;
	rc->lin_reg.pos = 0;
	rc->lin_reg.len = 0;
	rc->lin_reg.a1 = 0;
	rc->lin_reg.a2 = 0;
	rc->lin_reg.qs[0] = q_step[51];
	rc->lin_reg.bits[0] = 0;
	rc->lin_reg.qp_prev = rc->qp_hdr;
	rc->intra.pos = 0;
	rc->intra.len = 0;
	rc->intra.a1 = 0;
	rc->intra.a2 = 0;
	rc->intra.qs[0] = q_step[51];
	rc->intra.bits[0] = 0;
	rc->intra.qp_prev = rc->qp_hdr;
	rc->gop_qp_sum = 0;
	rc->gop_qp_div = 0;
	/* API parameter is named gop_len but the actual usage is rate
	 * controlling window in frames. RC tries to match the target
	 * bitrate inside the window. each window can contain multiple
	 * GO_ps and the RC adapts to the intra rate by calculating
	 * intra_interval. */
	rc->window_len = rc->gop_len;
	vb->window_rem = rc->gop_len;
	rc->intra_interval_ctr = rc->gop_len;
	rc->intra_interval = rc->gop_len;
	rc->target_pic_size = 0;
	rc->frame_bit_cnt = 0;
	/*printf("rc->gop_len=%d\n", rc->gop_len);*/
	DBG(0,
	    (DBGOUTPUT,
	     "\n_init_rc: pic_rc\t\t%i  hrd\t%i  _pic_skip_new\t%i\n",
	     rc->pic_rc, rc->hrd, rc->_pic_skip_new));
	DBG(0,
	    (DBGOUTPUT, "  mb_rc\t\t\t%i  qp_hdr\t%i  _min,_max\t%i,%i\n",
	     rc->mb_rc, rc->qp_hdr, rc->qp_min, rc->qp_max));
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
		/* because is the first frame.
		   avoids if clauses in virtual_buffer_new() */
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

  _initial_qp_new()  _returns sequence initial quantization parameter.

-----------------------------------------------------------------------------*/
static s32 _initial_qp_new(s32 bits, s32 pels)
{
	const s32 qp_tbl[2][9] = {
		{27, 44, 72, 119, 192, 314, 453, 653, 0x7FFFFFFF},
		/*{26, 38, 59, 96, 173, 305, 545, 0x7FFFFFFF}, */
		{49, 45, 41, 37, 33, 29, 25, 21, 17}
	};
	const s32 upscale = 8000;
	s32 i = -1;

	/* prevents overflow, QP would anyway be 17 with this high bitrate
	   for all resolutions under and including 1920x1088 */
	if (bits > 1000000)
		return 17;

	/* _make room for multiplication */
	pels >>= 8;
	bits >>= 5;

	/* _adjust the bits value for the current resolution */
	bits *= pels + 250;
	ASSERT(pels > 0);
	ASSERT(bits > 0);
	bits /= 350 + (3 * pels) / 4;
	bits = _h264_calculate(bits, upscale, pels << 6);

	while (qp_tbl[0][++i] < bits)
		;

	DBG(0, (DBGOUTPUT, "BPP\t\t%d\n", bits));

	return qp_tbl[1][i];
}

/*----------------------------------------------------------------------------
  virtual_buffer_new()  _return difference of target and real buffer fullness.
  virtual buffer and real bit count grow until one second.  _after one second
  output bit rate per second is removed from virtual_bit_cnt and real_bit_cnt.
  bit drifting has been taken care.

  if the leaky bucket in VBR mode becomes empty (e.g. underflow),
  those R * T_e bits are lost and must be decremented from virtual_bit_cnt.
  (NOTE: drift calculation will mess virtual_bit_cnt up, so the loss is added
  to real_bit_cnt)
-----------------------------------------------------------------------------*/
static s32 _virtual_buffer_new(struct h264_virtual_buffer_s *vb, s32 time_inc,
			       enum true_e hrd)
{
	s32 drift, target, bit_per_pic = vb->bit_per_pic;
	if (hrd) {
#if RC_CBR_HRD
		/* in CBR mode, bucket must not underflow. insert filler when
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

	/* saturate real_bit_cnt, this is to prevent overflows caused
	   by much greater bitrate setting than is really possible to reach */
	if (vb->real_bit_cnt > 0x1FFFFFFF)
		vb->real_bit_cnt = 0x1FFFFFFF;
	if (vb->real_bit_cnt < -0x1FFFFFFF)
		vb->real_bit_cnt = -0x1FFFFFFF;

	vb->pic_time_inc += time_inc;
	vb->virtual_bit_cnt +=
	    _h264_calculate(vb->bit_rate, time_inc, vb->time_scale);
	target = vb->virtual_bit_cnt - vb->real_bit_cnt;

	/* _saturate target, prevents rc going totally out of control.
	   _this situation should never happen. */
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
	drift = _h264_calculate(vb->bit_rate, vb->pic_time_inc, vb->time_scale);
	drift -= vb->virtual_bit_cnt;
	vb->virtual_bit_cnt += drift;

	DBG(1, (DBGOUTPUT, "virtual_bit_cnt:\t\t%6i  real_bit_cnt: %i  ",
		vb->virtual_bit_cnt, vb->real_bit_cnt));
	DBG(1, (DBGOUTPUT, "target: %i  time_inc: %i\n", target, time_inc));
	return target;
}

/*----------------------------------------------------------------------------
  H264_after_pic_rc()  _update source model, bit rate target error and linear
  regression model for frame QP calculation. _if HRD enabled, check leaky bucket
  status and return RC_OVERFLOW if coded frame must be skipped. otherwise
  returns number of required filler payload bytes.
-----------------------------------------------------------------------------*/
s32 _h264_after_pic_rc_new(struct h264_rate_control_s *rc, u32 non_zero_cnt,
			  u32 byte_cnt, u32 qp_sum)
{
	struct h264_virtual_buffer_s *vb = &rc->virtual_buffer;
	s32 bit_per_pic = rc->virtual_buffer.bit_per_pic;
	s32 tmp, stat, bit_cnt = (s32) byte_cnt * 8;

	(void)bit_per_pic;
	rc->qp_sum = (s32) qp_sum;
	rc->frame_bit_cnt = bit_cnt;
	rc->non_zero_cnt = non_zero_cnt;
	rc->gop_bit_cnt += bit_cnt;
	rc->frame_cnt++;

	if (rc->target_pic_size)
		tmp = ((bit_cnt - rc->target_pic_size) * 100) /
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
		_source_parameter_new(rc, rc->non_zero_cnt);

	/* _store the error between target and actual frame size */
	if (rc->slice_type_cur != ISLICE && rc->slice_type_cur != ISLICES)
		/* _saturate the error to avoid inter frames with
		 * mostly intra M_bs to affect too much */
		update_rc_error_new(&rc->r_error,
				    MIN(bit_cnt - rc->target_pic_size,
					2 * rc->target_pic_size));
	else
		update_rc_error_new(&rc->intra_error,
				    bit_cnt - rc->target_pic_size);

	/* _update number of bits used for residual, inter or intra */
	if (rc->slice_type_cur != ISLICE && rc->slice_type_cur != ISLICES) {
		s32 ret = _h264_calculate(bit_cnt, 256, rc->mb_per_pic);
		update_tables_new(&rc->lin_reg, rc->qp_hdr_prev, ret);
		update_model_new(&rc->lin_reg);
	} else {
		s32 ret = _h264_calculate(bit_cnt, 256, rc->mb_per_pic);
		update_tables_new(&rc->intra, rc->qp_hdr_prev, ret);
		update_model_new(&rc->intra);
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

	DBG(1, (DBGOUTPUT, "plot\t%4i\t%4i\t%8i\t%8i\t%8i\t%8i\t%8i\n",
		rc->frame_cnt, rc->qp_hdr, rc->target_pic_size, bit_cnt,
		bit_per_pic, rc->gop_avg_bit_cnt,
		vb->real_bit_cnt - vb->virtual_bit_cnt));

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
  H264_before_pic_rc()  _update virtual buffer, and calculate pic_init_qp for
  current picture , and coded status.
-----------------------------------------------------------------------------*/
void _h264_before_pic_rc_new(struct h264_rate_control_s *rc, u32 time_inc,
			    u32 slice_type)
{
	struct h264_virtual_buffer_s *vb = &rc->virtual_buffer;
	s32 i, rc_window, intra_bits = 0, tmp = 0;

	rc->frame_coded = ENCHW_YES;
	rc->slice_type_cur = slice_type;

	DBG(0, (DBGOUTPUT, "\nBEFORE PIC RC:\n"));
	DBG(0, (DBGOUTPUT, "_frame type current\t%2i\n", slice_type));

	tmp = _virtual_buffer_new(&rc->virtual_buffer, (s32) time_inc, rc->hrd);
	/*printf("tmp0=%d\n", tmp);*/
	for (i = 0; i < CHECK_POINTS_MAX; i++)
		rc->qp_ctrl.word_cnt_target[i] = 0;

	if (vb->window_rem == 0) {
		vb->window_rem = rc->window_len - 1;
		/* new bitrate window, reset error counters */
		update_rc_error_new(&rc->r_error, 0x7fffffff);
		/* don't reset intra error in case of intra-only,
		   it would cause step. */
		if (rc->slice_type_cur != rc->slice_type_prev)
			update_rc_error_new(&rc->intra_error, 0x7fffffff);
	} else {
		vb->window_rem--;
	}

	/* _calculate target size for this picture. adjust the target
	 * bit_per_pic with the cumulated error between target and actual
	 * bitrates (tmp).also take into account the bits used by intra
	 * frame starting the GOP. */
	if (rc->slice_type_cur != ISLICE && rc->slice_type_cur != ISLICES &&
	    rc->intra_interval > 1) {
		/* GOP bits that are used by intra frame. _amount of bits
		 * "stolen" by intra from each inter frame in the GOP. */
		intra_bits =
		    vb->bit_per_pic * rc->intra_interval *
			get_avg_bits_new(&rc->gop, 10) / 100;
		intra_bits -= vb->bit_per_pic;
		intra_bits /= (rc->intra_interval - 1);
		intra_bits = MAX(0, intra_bits);
	}

	/* _compensate for intra "stealing" bits from inters. */
	tmp += intra_bits * (rc->intra_interval - rc->intra_interval_ctr);
	/*printf("tmp1=%d\n", tmp);*/
#ifdef RC_WINDOW_STRICT
	/* _in the end of window don't be too strict with matching the error
	 * otherwise the end of window tends to twist QP. */
	rc_window = MAX(MAX(3, rc->window_len / 8), vb->window_rem);
#else
	/* _actually we can be fairly easy with this one, let's make it
	 * a moving window to smoothen the changes. */
	rc_window = MAX(1, rc->window_len);
	/*printf("rc->window_len=%d\n", rc->window_len);*/
#endif
	/*printf("vb->bit_per_pic=%d,intra_bits=%d,tmp=%d,rc_window=%d\n",
	  vb->bit_per_pic, intra_bits, tmp, rc_window);*/
	rc->target_pic_size =
	    vb->bit_per_pic - intra_bits + DIV(tmp, rc_window);
	/* don't let the target go negative because it won't make any
	 * difference and it will confuse RC because it can never be
	 * reached. */
	rc->target_pic_size = MAX(0, rc->target_pic_size);

	DBG(1, (DBGOUTPUT, "intra_bits: %7i\tintra_ratio: %3i%%\n",
		intra_bits, get_avg_bits_new(&rc->gop, 10)));
	DBG(1, (DBGOUTPUT, "_wnd_rem: %4i  ", vb->window_rem));
	if (rc->slice_type_cur == ISLICE || rc->slice_type_cur == ISLICES)
		DBG(1,
		    (DBGOUTPUT, "_rd: %6d  ",
		     avg_rc_error_new(&rc->intra_error)));
	else
		DBG(1,
		    (DBGOUTPUT, "_rd: %6d  ", avg_rc_error_new(&rc->r_error)));
	DBG(1, (DBGOUTPUT, "_tr: %7d\n", rc->target_pic_size));

	if (rc->pic_skip)
		_pic_skip_new(rc);

	/* determine initial quantization parameter for current picture */
	_pic_quant_new(rc);

	/* quantization parameter user defined limitations */
	_pic_quant_limit_new(rc);
	/* _store the start QP, before ROI adjustment */
	rc->qp_hdr_prev = rc->qp_hdr;

	if (rc->slice_type_cur == ISLICE || rc->slice_type_cur == ISLICES) {
		if (rc->fixed_intra_qp)
			rc->qp_hdr = rc->fixed_intra_qp;
		else if (rc->slice_type_prev != ISLICE &&
			 rc->slice_type_prev != ISLICES)
			rc->qp_hdr += rc->intra_qp_delta;

		/* quantization parameter user defined
		   limitations still apply */
		_pic_quant_limit_new(rc);
		if (rc->intra_interval_ctr > 1)
			rc->intra_interval = rc->intra_interval_ctr;
		rc->intra_interval_ctr = 1;
	} else {
		/* trace the QP over GOP, excluding _intra QP */
		rc->gop_qp_sum += rc->qp_hdr;
		rc->gop_qp_div++;
		rc->intra_interval_ctr++;

		/* _check that interval is repeating */
		if (rc->intra_interval_ctr > rc->intra_interval)
			rc->intra_interval = rc->intra_interval_ctr;
	}

	/* mb rate control (check point rate control) */
#ifdef ROI_SUPPORT
	if (rc->roi_rc) {
		H264_enc_roi_model(rc);
		_pic_quant_limit_new(rc);
	} else
#endif
	if (rc->mb_rc)
		_mb_quant_new(rc);

	/* reset counters */
	rc->qp_sum = 0;
	rc->qp_last_coded = rc->qp_hdr;
	rc->qp_target = rc->qp_hdr;
	rc->non_zero_cnt = 0;
	rc->slice_type_prev = rc->slice_type_cur;

	DBG(0, (DBGOUTPUT, "_frame type current\t%i\n", rc->slice_type_cur));
	DBG(0, (DBGOUTPUT, "_frame coded\t\t%2i\n", rc->frame_coded));
	DBG(0, (DBGOUTPUT, "_frame qp_hdr\t\t%2i\n", rc->qp_hdr));

	for (i = 0; i < CHECK_POINTS_MAX; i++)
		DBG(1, (DBGOUTPUT, "CP %i  mb_num %4i  w_targ %5i\n", i,
			(rc->qp_ctrl.check_point_distance * (i + 1)),
			rc->qp_ctrl.word_cnt_target[i] * 32));

	rc->sei.crd += time_inc;

	rc->sei.dod = 0;
}

void _mb_quant_new(struct h264_rate_control_s *rc)
{
	s32 non_zero_target;

	/* disable _mb _rc for intra slices,
	   because coeff_target will be wrong */
	if (rc->slice_type_cur == ISLICE ||
	    rc->slice_type_cur == ISLICES ||
	    rc->src_prm == 0)
		return;

	/* _required zero cnt */
	non_zero_target = _h264_calculate(rc->target_pic_size,
					  256, rc->src_prm);
	non_zero_target = MIN(rc->coeff_cnt_max, MAX(0, non_zero_target));

	non_zero_target = MIN(0x7FFFFFFFU / 1024U, (u32) non_zero_target);

	rc->virtual_buffer.non_zero_target = non_zero_target;

	/* use linear model when previous frame can't be used for prediction */
	if ((rc->slice_type_cur != rc->slice_type_prev) ||
	    (rc->non_zero_cnt == 0))
		_linear_model_new(rc);
	else
		_adaptive_model_new(rc);
}

/*----------------------------------------------------------------------------

  linear_model_new()

-----------------------------------------------------------------------------*/
void _linear_model_new(struct h264_rate_control_s *rc)
{
	const s32 sscale = 256;
	struct h264_qp_ctrl_s *qc = &rc->qp_ctrl;
	s32 scaler;
	s32 i;
	s32 tmp, non_zero_target = rc->virtual_buffer.non_zero_target;

	ASSERT(non_zero_target < (0x7FFFFFFF / sscale));

	if (non_zero_target > 0)
		scaler =
		    _h264_calculate(non_zero_target, sscale,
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
		tmp = MIN(WORD_CNT_MAX, tmp / 32 + 1);
		if (tmp < 0)
			tmp = WORD_CNT_MAX;	/* _detect overflow */
		qc->word_cnt_target[i] = tmp;	/* div32 for regs */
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
		tmp = CLIP3(tmp / 4, -32768, 32767);
		qc->word_error[i] = tmp;
	}
}

/*----------------------------------------------------------------------------

  _adaptive_model_new()

-----------------------------------------------------------------------------*/
void _adaptive_model_new(struct h264_rate_control_s *rc)
{
	const s32 sscale = 256;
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
		tmp = MIN(WORD_CNT_MAX, tmp / 32 + 1);
		if (tmp < 0)
			tmp = WORD_CNT_MAX;	/* _detect overflow */
		qc->word_cnt_target[i] = tmp;	/* div32 for regs */
		DBG(2,
		    (DBGOUTPUT,
		     " CP %i  word_cnt_prev %6i  word_cnt_target_div32 %6i\n",
		     i, qc->word_cnt_prev[i], qc->word_cnt_target[i]));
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
		tmp = CLIP3(tmp / 4, -32768, 32767);
		qc->word_error[i] = tmp;
	}
}

/*----------------------------------------------------------------------------

  _source_parameter_new()  _source parameter of last coded frame. _parameters
  has been scaled up by factor 256.

-----------------------------------------------------------------------------*/
void _source_parameter_new(struct h264_rate_control_s *rc, s32 non_zero_cnt)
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
  _pic_skip_new()  _decrease framerate if not enough bits available.
-----------------------------------------------------------------------------*/
void _pic_skip_new(struct h264_rate_control_s *rc)
{
	struct h264_virtual_buffer_s *vb = &rc->virtual_buffer;
	s32 bit_available = vb->virtual_bit_cnt - vb->real_bit_cnt;
	s32 skip_inc_limit = -vb->bit_per_pic / 3;
	s32 skip_dec_limit = vb->bit_per_pic / 3;

	/* when frame_rc is enabled, skip_frame_target is not
	 * allowed to be > 1 this makes sure that not too many
	 * frames is skipped and lets the frame_rc adjust QP
	 * instead of skipping many frames */
	if (((rc->pic_rc == ENCHW_NO) ||
	     (vb->skip_frame_target == 0)) &&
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
-  _pic_quant_new()  calculate quantization parameter for next frame.
-                in the beginning of window use previous GOP average QP
-                and otherwise find new QP using the target size and
-                previous frames Q_ps and bit counts.
-----------------------------------------------------------------------------*/
void _pic_quant_new(struct h264_rate_control_s *rc)
{
	s32 norm_bits, target_bits;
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

		/* if the previous frame didn't fit the buffer we
		   don't limit QP change */
		if (rc->frame_bit_cnt > bits_available)
			use_qp_delta_limit = ENCHW_NO;
	}

	/* determine initial quantization parameter for current picture */
	if (rc->slice_type_cur == ISLICE || rc->slice_type_cur == ISLICES) {
		/* _default intra QP == prev GOP average */
		rc->qp_hdr = gop_avg_qp_new(rc);
		/* _if all frames are intra we calculate new QP
		 * for intra the same way as for inter */
		if (rc->slice_type_prev == ISLICE ||
		    rc->slice_type_prev == ISLICES) {
			target_bits =
			    rc->target_pic_size -
			    avg_rc_error_new(&rc->intra_error);
			norm_bits =
			    _h264_calculate(target_bits, 256, rc->mb_per_pic);
			rc->qp_hdr =
			    new_pic_quant_new(&rc->intra, norm_bits,
					      use_qp_delta_limit);
		} else {
			DBG(1,
			    (DBGOUTPUT,
			     "R/cx:  xxxx  QP: xx xx D:  xxxx newQP: xx\n"));
		}
	} else {
		/* calculate new QP by matching to previous
		   inter frames R-Q curve */

		target_bits =
		    rc->target_pic_size - avg_rc_error_new(&rc->r_error);
		norm_bits = _h264_calculate(target_bits, 256, rc->mb_per_pic);
		rc->qp_hdr =
		    new_pic_quant_new(&rc->lin_reg, norm_bits,
				      use_qp_delta_limit);
		/*printf("rc->target_bits=%d,use_qp_delta_limit=%d\n",
		  rc->target_pic_size, use_qp_delta_limit);*/
		/*printf("target_bits=%d,norm_bits=%d,rc->qp_hdr=%d\n",
		  target_bits, norm_bits, rc->qp_hdr);*/
	}
}

void _pic_quant_limit_new(struct h264_rate_control_s *rc)
{
	rc->qp_hdr = MIN(rc->qp_max, MAX(rc->qp_min, rc->qp_hdr));
}

/*----------------------------------------------------------------------------
  avg_rc_error_new()  PI(D)-control for rate prediction error.
-----------------------------------------------------------------------------*/
static s32 avg_rc_error_new(struct lin_reg_s *p)
{
	return DIV(p->bits[2] * 4 + p->bits[1] * 6 + p->bits[0] * 0, 100);
}

/*----------------------------------------------------------------------------
  update_overhead()  _update PI(D)-control values
-----------------------------------------------------------------------------*/
static void update_rc_error_new(struct lin_reg_s *p, s32 bits)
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
	if ((bits > 0) && (bits + p->bits[1] > p->bits[1]))
		p->bits[1] = bits + p->bits[1];	/* _integral */
	if ((bits < 0) && (bits + p->bits[1] < p->bits[1]))
		p->bits[1] = bits + p->bits[1];	/* _integral */
	p->bits[2] = bits;	/* _proportional */
	DBG(1,
	    (DBGOUTPUT, "P %6d I %7d D %7d\n", p->bits[2], p->bits[1],
	     p->bits[0]));
}

/*----------------------------------------------------------------------------
  gop_avg_qp_new()  _average quantization parameter of
  P frames since previous I.
-----------------------------------------------------------------------------*/
s32 gop_avg_qp_new(struct h264_rate_control_s *rc)
{
	s32 tmp = rc->qp_hdr_prev;

	if (rc->gop_qp_sum && rc->gop_qp_div)
		tmp = DIV(rc->gop_qp_sum, rc->gop_qp_div);
	/* average bit count per frame for previous GOP (intra + inter) */
	rc->gop_avg_bit_cnt = DIV(rc->gop_bit_cnt, (rc->gop_qp_div + 1));
	/* ratio of intra_frame_bits/all_gop_bits % for previous GOP */
	if (rc->gop_bit_cnt) {
		s32 gop_intra_bit_ratio =
		    _h264_calculate(get_avg_bits_new(&rc->intra, 1),
				   rc->mb_per_pic,
				   256) * 100;
		gop_intra_bit_ratio = DIV(gop_intra_bit_ratio, rc->gop_bit_cnt);
		/* GOP bit count must be > intra bit count,
		   so ratio must be < 100 */
		gop_intra_bit_ratio = MIN(99, gop_intra_bit_ratio);
		update_tables_new(&rc->gop, tmp, gop_intra_bit_ratio);
	}
	rc->gop_qp_sum = 0;
	rc->gop_qp_div = 0;
	rc->gop_bit_cnt = 0;

	return tmp;
}

/*----------------------------------------------------------------------------
  new_pic_quant_new()  calculate new quantization parameter from the 2nd
  degree R-Q equation. further adjust _qp for "smoother" visual quality.
-----------------------------------------------------------------------------*/
static s32 new_pic_quant_new(struct lin_reg_s *p, s32 bits,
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

	/* _limit _qp change for smoother visual quality */
	if (use_qp_delta_limit) {
		tmp = qp - p->qp_prev;
		if (tmp > QP_DELTA) {
			qp = p->qp_prev + QP_DELTA;
			/* when QP is totally wrong,
			   allow faster QP increase */
			if (tmp > QP_DELTA_LIMIT)
				qp = p->qp_prev + QP_DELTA * 2;
		} else if (tmp < -QP_DELTA) {
			qp = p->qp_prev - QP_DELTA;
		}
	}

	return qp;
}

/*----------------------------------------------------------------------------
  get_avg_bits_new()
-----------------------------------------------------------------------------*/
static s32 get_avg_bits_new(struct lin_reg_s *p, s32 n)
{
	s32 i;
	s32 sum = 0;
	s32 pos = p->pos;

	if (!p->len)
		return 0;

	if (n == -1 || n > p->len)
		n = p->len;

	i = n;
	while (i--) {
		if (pos)
			pos--;
		else
			pos = p->len - 1;
		sum += p->bits[pos];
		if (sum < 0)
			return I32_MAX / (n - i);
	}
	return DIV(sum, n);
}

/*----------------------------------------------------------------------------
  update_tables_new()  only statistics of PSLICE, please.
-----------------------------------------------------------------------------*/
static void update_tables_new(struct lin_reg_s *p, s32 qp, s32 bits)
{
	const s32 clen = RC_TABLE_LENGTH;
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
 update_model_new()  update model parameter by linear regression.
-----------------------------------------------------------------------------*/
static void update_model_new(struct lin_reg_s *p)
{
	s32 *qs = p->qs, *r = p->bits, n = p->len;
	s32 i, a1, a2, sx = lin_sx_new(qs, n), sy = lin_sy_new(qs, r, n);

	for (i = 0; i < n; i++)
		DBG(2, (DBGOUTPUT, "model: qs %i  r %i\n", qs[i], r[i]));

	a1 = lin_sxy_new(qs, r, n);
	a1 = a1 < I32_MAX / n ? a1 * n : I32_MAX;

	if (sy == 0)
		a1 = 0;
	else
		a1 -= sx < I32_MAX / sy ? sx * sy : I32_MAX;

	a2 = (lin_nsxx_new(qs, n) - (sx * sx));
	if (a2 == 0) {
		if (p->a1 == 0)
			/* if encountered in the beginning */
			a1 = 0;
		else
			a1 = (p->a1 * 2) / 3;
	} else {
		a1 = _h264_calculate(a1, DSCY, a2);
	}

	/* _value of a1 shouldn't be excessive (small) */
	a1 = MAX(a1, -262144);
	a1 = MIN(a1, 262143);
	a1 = MAX(a1, -I32_MAX / q_step[51] / RC_TABLE_LENGTH);
	a1 = MIN(a1, I32_MAX / q_step[51] / RC_TABLE_LENGTH);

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
  lin_sy_new()  calculate value of _sy for n points.
-----------------------------------------------------------------------------*/
static s32 lin_sy_new(s32 *qp, s32 *r, s32 n)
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
  lin_sx_new()  calculate value of _sx for n points.
-----------------------------------------------------------------------------*/
static s32 lin_sx_new(s32 *qp, s32 n)
{
	s32 tmp = 0;

	while (n--) {
		ASSERT(qp[n]);
		tmp += qp[n];
	}
	return tmp;
}

/*----------------------------------------------------------------------------
  lin_sxy_new()  calculate value of _sxy for n points.
-----------------------------------------------------------------------------*/
static s32 lin_sxy_new(s32 *qp, s32 *r, s32 n)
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
  lin_nsxx_new()  calculate value of n * _sxy for n points.
-----------------------------------------------------------------------------*/
static s32 lin_nsxx_new(s32 *qp, s32 n)
{
	s32 tmp = 0, sum = 0, d = n;

	while (n--) {
		tmp = qp[n];
		tmp *= tmp;
		sum += d * tmp;
	}
	return sum;
}
