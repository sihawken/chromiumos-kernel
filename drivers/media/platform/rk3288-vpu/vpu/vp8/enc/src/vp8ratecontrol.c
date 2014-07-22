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
#include "../include/vp8ratecontrol.h"
#include "../include/vp8quanttable.h"

/*----------------------------------------------------------------------------
  Module defines
-----------------------------------------------------------------------------*/

#ifdef TRACE_RC
#include <stdio.h>
FILE *fp_rc_trc;
/* select debug output: fp_rc_trc (==file rc.trc) or stdout */
#define DBGOUTPUT fp_rc_trc
/* select debug level: 0 = minimum, 2 = maximum */
#define DBG_LEVEL 2
#define DBG(l, str)		\
			do { \
				if (l <= DBG_LEVEL) \
					printk(str); \
			} while (0)
#else
#define DBG(l, str)
#endif

#define INITIAL_BUFFER_FULLNESS   60	/* decoder buffer in procents */
#define MIN_PIC_SIZE              50	/* procents from pic_per_pic */

#define DIV(a, b)               (((a) + (SIGN(a) * (b)) / 2) / (b))
#define DSCY                    64	/* n * 64 */
#define I32_MAX                 2147483647	/* 2 ^ 31 - 1 */
#define QP_DELTA                4
#define RC_ERROR_RESET          0x7fffffff

/*----------------------------------------------------------------------------
  local structures
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
  local function prototypes
-----------------------------------------------------------------------------*/

static s32 _initial_qp(s32 bits, s32 pels);
static void _pic_skip(struct vp8_rate_control_s *rc);
static void _pic_quant_limit(struct vp8_rate_control_s *rc);
static s32 _virtual_buffer(struct vp8_virtual_buffer_s *vb, s32 time_inc);
static void _pic_quant(struct vp8_rate_control_s *rc);
static s32 avg_rc_error(struct lin_reg_s *p);
static void update_rc_error(struct lin_reg_s *p, s32 bits);
static s32 gop_avg_qp(struct vp8_rate_control_s *rc);
static s32 new_pic_quant(struct lin_reg_s *p, s32 bits,
	enum true_e use_qp_delta_limit);
static void update_tables(struct lin_reg_s *p, s32 qp, s32 bits);
static void update_model(struct lin_reg_s *p);
static s32 lin_sy(s32 *qp, s32 *r, s32 n);
static s32 lin_sx(s32 *qp, s32 n);
static s32 lin_sxy(s32 *qp, s32 *r, s32 n);
static s32 lin_nsxx(s32 *qp, s32 n);

/*----------------------------------------------------------------------------
  VP8_init_rc() _initialize rate control.
-----------------------------------------------------------------------------*/
void _vp8_init_rc(struct vp8_rate_control_s *rc, u32 new_stream)
{
	struct vp8_virtual_buffer_s *vb = &rc->virtual_buffer;
	s32 max_bps;

#if defined(TRACE_RC) && (DBGOUTPUT == fp_rc_trc)
	if (!fp_rc_trc)
		fp_rc_trc = fopen("rc.trc", "w");
#endif

	if (rc->qp_max >= QINDEX_RANGE)
		rc->qp_max = QINDEX_RANGE - 1;

	if (rc->qp_min < 0)
		rc->qp_min = 0;

	/* limit bitrate settings that are way over head.
	 * maximum limit is half of the uncompressed YUV bitrate (12bpp). */
	max_bps = rc->mb_per_pic * 16 * 16 * 6;	/* _max bits per frame */
	max_bps = _vp8_calculate(max_bps, rc->out_rate_num, rc->out_rate_denom);
	if (max_bps < 0)
		max_bps = I32_MAX;
	vb->bit_rate = MIN(vb->bit_rate, max_bps);

	vb->bit_per_pic =
	    _vp8_calculate(vb->bit_rate, rc->out_rate_denom, rc->out_rate_num);

	/* QP -1: _initial QP estimation done by RC */
	if (rc->qp_hdr == -1)
		rc->qp_hdr =
		    _initial_qp(vb->bit_per_pic, rc->mb_per_pic * 16 * 16);

	_pic_quant_limit(rc);

	DBG(0, (DBGOUTPUT, "\n_init_rc:\n  pic_rc\t\t%i\n  pic_skip\t%i\n",
		rc->pic_rc, rc->pic_skip));
	DBG(0, (DBGOUTPUT, "  qp_hdr\t\t%i\n  qp_min,_max\t%i,%i\n",
		rc->qp_hdr, rc->qp_min, rc->qp_max));

	DBG(0, (DBGOUTPUT, "  _bit_rate\t%i\n  _bit_per_pic\t%i\n",
		vb->bit_rate, vb->bit_per_pic));

	/* _if changing QP/bitrate between frames don't reset GOP RC */
	if (!new_stream)
		return;

	rc->qp_hdr_prev = rc->qp_hdr;
	rc->fixed_qp = rc->qp_hdr;
	rc->frame_coded = ENCHW_YES;
	rc->curr_frame_intra = 1;
	rc->prev_frame_intra = 0;
	rc->frame_cnt = 0;
	rc->gop_qp_sum = 0;
	rc->gop_qp_div = 0;
	rc->target_pic_size = 0;
	rc->frame_bit_cnt = 0;

	memset(&rc->lin_reg, 0, sizeof(struct lin_reg_s));
	rc->lin_reg.qs[0] = _ac_q_lookup[QINDEX_RANGE - 1];
	rc->lin_reg.qp_prev = rc->qp_hdr;

	vb->gop_rem = rc->gop_len;
	vb->time_scale = rc->out_rate_num;

	update_rc_error(&rc->r_error, RC_ERROR_RESET);
}

/*----------------------------------------------------------------------------
- _initial_qp()   returns sequence initial quantization parameter based on the
-                configured resolution and bitrate.
-----------------------------------------------------------------------------*/
static s32 _initial_qp(s32 bits, s32 pels)
{
	/* _table with resulting average bits/pixel as a function of QP.
	 * _the table is calculated by encoding a set of 4CIF resolution video
	 * clips with fixed QP. */
	const s32 qp_tbl[2][12] = {
		{
			47, 57, 73, 93, 122, 155, 214, 294, 373, 506, 781,
			0x7FFFFFFF
		},
		{
			120, 110, 100, 90, 80, 70, 60, 50, 40, 30, 20, 10
		}
	};
	const s32 upscale = 8000;
	s32 i = -1;

	/* prevents overflow, QP would anyway be 10 with this high bitrate
	   for all resolutions under and including 1920x1088 */
	if (bits > 1000000)
		return 10;

	/* _make room for multiplication */
	pels >>= 8;
	bits >>= 5;

	/* _adjust the bits value for the current resolution */
	bits *= pels + 250;
	ASSERT(pels > 0);
	ASSERT(bits > 0);
	bits /= 350 + (3 * pels) / 4;
	bits = _vp8_calculate(bits, upscale, pels << 6);

	while (qp_tbl[0][++i] < bits)
		;

	DBG(0, (DBGOUTPUT, "BPP\t\t%d\n", bits));

	return qp_tbl[1][i];
}

/*----------------------------------------------------------------------------
  _virtual_buffer()  _return difference of target and real buffer fullness.
  _virtual buffer and real bit count grow until one second.  _after one second
  output bit rate per second is removed from virtual_bit_cnt and real_bit_cnt.
  bit drifting has been taken care.

  if the leaky bucket in VBR mode becomes empty (e.g. underflow), those R *T_e
  bits are lost and must be decremented from virtual_bit_cnt. (NOTE: _drift
  calculation will mess virtual_bit_cnt up, so the loss is added to
  real_bit_cnt)
-----------------------------------------------------------------------------*/
static s32 _virtual_buffer(struct vp8_virtual_buffer_s *vb, s32 time_inc)
{
	s32 drift, target;

	/* saturate real_bit_cnt, this is to prevent overflows caused by much
	   greater bitrate setting than is really possible to reach */
	if (vb->real_bit_cnt > 0x1FFFFFFF)
		vb->real_bit_cnt = 0x1FFFFFFF;
	if (vb->real_bit_cnt < -0x1FFFFFFF)
		vb->real_bit_cnt = -0x1FFFFFFF;

	vb->pic_time_inc += time_inc;
	vb->virtual_bit_cnt +=
	    _vp8_calculate(vb->bit_rate, time_inc, vb->time_scale);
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
	drift = _vp8_calculate(vb->bit_rate, vb->pic_time_inc, vb->time_scale);
	drift -= vb->virtual_bit_cnt;
	vb->virtual_bit_cnt += drift;

	DBG(1, (DBGOUTPUT, "virtual_bit_cnt:\t%7i\nreal_bit_cnt:\t%7i",
		vb->virtual_bit_cnt, vb->real_bit_cnt));
	DBG(1, (DBGOUTPUT, "  diff bits:\t%7i\n", target));

	return target;
}

/*----------------------------------------------------------------------------
  VP8_before_pic_rc()  update virtual buffer and calculate pic_init_qp for
  current picture.
-----------------------------------------------------------------------------*/
void _vp8_before_pic_rc(struct vp8_rate_control_s *rc, u32 time_inc,
		       u32 frame_type_intra)
{
	struct vp8_virtual_buffer_s *vb = &rc->virtual_buffer;
	s32 tmp = 0;

	rc->frame_coded = ENCHW_YES;
	rc->curr_frame_intra = frame_type_intra;

	DBG(1, (DBGOUTPUT, "\nBEFORE PIC RC: pic=%d\n", rc->frame_cnt));
	DBG(1, (DBGOUTPUT, "_frame type:\t%7i  time_inc:\t%7i\n",
		frame_type_intra, time_inc));

	if (rc->curr_frame_intra || vb->gop_rem == 1)
		vb->gop_rem = rc->gop_len;
	else
		vb->gop_rem--;

	/* _use virtual buffer to calculate the difference of target bitrate
	 * and actual bitrate */
	tmp = _virtual_buffer(&rc->virtual_buffer, (s32) time_inc);

	/* _calculate target size for this picture */
	rc->target_pic_size =
	    vb->bit_per_pic + DIV(tmp, MAX(rc->virtual_buffer.gop_rem, 3));
	rc->target_pic_size = MAX(0, rc->target_pic_size);

	if (rc->pic_skip)
		_pic_skip(rc);

	/* determine initial quantization parameter for current picture */
	_pic_quant(rc);
	/* quantization parameter user defined limitations */
	_pic_quant_limit(rc);
	/* _store the start QP, before any adjustment */
	rc->qp_hdr_prev = rc->qp_hdr;

	if (rc->curr_frame_intra) {
		if (rc->fixed_intra_qp)
			rc->qp_hdr = rc->fixed_intra_qp;
		else if (!rc->prev_frame_intra)
			rc->qp_hdr += rc->intra_qp_delta;

		/* quantization parameter user defined limitations still
		   apply */
		_pic_quant_limit(rc);
	} else {
		/* trace the QP over GOP, excluding _intra QP */
		rc->gop_qp_sum += rc->qp_hdr;
		rc->gop_qp_div++;
	}

	DBG(0, (DBGOUTPUT, "_frame coded\t%7d  ", rc->frame_coded));
	DBG(0, (DBGOUTPUT, "_frame qp_hdr\t%7d  ", rc->qp_hdr));
	DBG(0, (DBGOUTPUT, "_gop_rem:\t%7d  ", vb->gop_rem));
	DBG(0, (DBGOUTPUT, "_target bits:\t%7d  ", rc->target_pic_size));
	DBG(1, (DBGOUTPUT, "\n_rd:\t\t%7d\n", avg_rc_error(&rc->r_error)));
}

/*----------------------------------------------------------------------------
  VP8_after_pic_rc()  _update RC statistics after encoding frame.
-----------------------------------------------------------------------------*/
void VP8_after_pic_rc(struct vp8_rate_control_s *rc, u32 byte_cnt)
{
	struct vp8_virtual_buffer_s *vb = &rc->virtual_buffer;
	s32 tmp, bit_cnt = (s32) byte_cnt * 8;

	rc->frame_cnt++;
	rc->frame_bit_cnt = bit_cnt;
	rc->prev_frame_intra = rc->curr_frame_intra;
	vb->real_bit_cnt += bit_cnt;

	if (rc->target_pic_size)
		tmp = ((bit_cnt - rc->target_pic_size) * 100) /
		    rc->target_pic_size;
	else
		tmp = -1;

	DBG(1, (DBGOUTPUT, "\nAFTER PIC RC:\n"));
	DBG(0, (DBGOUTPUT, "_bit_cnt\t\t%7d\n", bit_cnt));
	DBG(1, (DBGOUTPUT, "_bit_err/avg\t%6d%%  ",
		((bit_cnt - vb->bit_per_pic) * 100) / (vb->bit_per_pic + 1)));
	DBG(1, (DBGOUTPUT, "_bit_err/target\t%6d%%\n", tmp));

	/* _needs number of bits used for residual */
	if ((!rc->curr_frame_intra) || (rc->gop_len == 1)) {
		update_tables(&rc->lin_reg, rc->qp_hdr_prev,
			      _vp8_calculate(bit_cnt, 256, rc->mb_per_pic));

		if (vb->gop_rem == rc->gop_len - 1) {
			/* _first INTER frame of GOP */
			update_rc_error(&rc->r_error, RC_ERROR_RESET);
			DBG(2,
			    (DBGOUTPUT,
			     "P\t\t    ---  I\t\t    ---  D\t    ---\n"));
		} else {
			/* store the error between target and actual frame size
			 * saturate the error to avoid inter frames with
			 * mostly intra M_bs to affect too much */
			update_rc_error(&rc->r_error,
					MIN(bit_cnt - rc->target_pic_size,
					    2 * rc->target_pic_size));
		}
		update_model(&rc->lin_reg);
	} else {
		DBG(2, (DBGOUTPUT, "P\t\t    xxx  I\t\t    xxx  D\t   xxx\n"));
	}
}

/*----------------------------------------------------------------------------
  _pic_skip()  _decrease framerate if not enough bits available.
-----------------------------------------------------------------------------*/
void _pic_skip(struct vp8_rate_control_s *rc)
{
	struct vp8_virtual_buffer_s *vb = &rc->virtual_buffer;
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
-ant()  calculate quantization parameter for next frame. in the
-       beginning of GOP use previous GOP average QP and otherwise
-       find new QP using the target size and previous frames Q_ps
-       and bit counts.
-----------------------------------------------------------------------------*/
void _pic_quant(struct vp8_rate_control_s *rc)
{
	s32 tmp = 0;
	s32 tmp_value, avg_rc_err;
	enum true_e use_qp_delta_limit = ENCHW_YES;

	if (rc->pic_rc != ENCHW_YES) {
		rc->qp_hdr = rc->fixed_qp;
		DBG(2, (DBGOUTPUT,
			"R/cx:\t\t xxxxQP:\t\t xx xx D:\t xxxx  newQP: xx\n"));
		return;
	}

	/* determine initial quantization parameter for current picture */
	if (rc->curr_frame_intra) {
		/* if all frames or every other frame is intra we calculate
		   new QP for intra the same way as for inter */
		if (rc->gop_len == 1 || rc->gop_len == 2) {
			tmp = new_pic_quant(&rc->lin_reg,
					    _vp8_calculate(rc->target_pic_size,
							  256, rc->mb_per_pic),
					    use_qp_delta_limit);
		} else {
			DBG(2,
			    (DBGOUTPUT,
			     "R/cx:\t\txxxxQP:\t\txx xx D:\txxxx newQP:xx\n"));
			tmp = gop_avg_qp(rc);
		}
		if (tmp)
			rc->qp_hdr = tmp;
	} else if (rc->prev_frame_intra) {
		/* previous frame was intra, use the same QP */
		DBG(2, (DBGOUTPUT,
			"R/cx:\t\txxxx  QP:\t\t  == ==  D:\t==== newQP:==\n"));
		rc->qp_hdr = rc->qp_hdr_prev;
	} else {
		/* calculate new QP by matching to previous frames R-Q curve */
		avg_rc_err = avg_rc_error(&rc->r_error);
		tmp_value = _vp8_calculate(rc->target_pic_size - avg_rc_err,
					  256, rc->mb_per_pic);
		rc->qp_hdr =
		    new_pic_quant(&rc->lin_reg, tmp_value, use_qp_delta_limit);
	}
}

void _pic_quant_limit(struct vp8_rate_control_s *rc)
{
	rc->qp_hdr = MIN(rc->qp_max, MAX(rc->qp_min, rc->qp_hdr));
}

/*----------------------------------------------------------------------------
  _calculate()  I try to avoid overflow and calculate good enough result
  of a*b/c
-----------------------------------------------------------------------------*/
s32 _vp8_calculate(s32 a, s32 b, s32 c)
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
	left--;		/* unsigned values have one more bit on left,
			   we want signed accuracy. shifting signed values gives
			   lint warnings */

	while (((u32) b >> right) > (u32) c)
		right++;

	if (right > left) {
		return 0x7FFFFFFF * sign;
	} else {
		shift = left - right;
		return (s32) ((((u32) a << shift) / (u32) c *
			       (u32) b) >> shift) * sign;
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
  update_rc_error()  _update PI(D)-control values
-----------------------------------------------------------------------------*/
static void update_rc_error(struct lin_reg_s *p, s32 bits)
{
	p->len = 3;

	if (bits == (s32) RC_ERROR_RESET) {
		/* RESET */
		p->bits[0] = 0;
		p->bits[1] = 0;
		p->bits[2] = 0;
		return;
	}
	p->bits[0] = bits - p->bits[2];	/* _derivative */
	p->bits[1] = bits + p->bits[1];	/* _integral */
	p->bits[2] = bits;	/* _proportional */

	DBG(2, (DBGOUTPUT, "P\t\t%7d  I\t\t%7d  D\t\t%7d\n",
		p->bits[2], p->bits[1], p->bits[0]));
}

/*----------------------------------------------------------------------------
  gop_avg_qp()  average quantization parameter of P frames of the previous GOP.
-----------------------------------------------------------------------------*/
s32 gop_avg_qp(struct vp8_rate_control_s *rc)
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
  equation. further adjust _qp for "smoother" visual quality.
-----------------------------------------------------------------------------*/
static s32 new_pic_quant(struct lin_reg_s *p, s32 bits,
	enum true_e use_qp_delta_limit)
{
	s32 tmp, qp_best = p->qp_prev, qp = p->qp_prev, diff;
	s32 diff_prev = 0, qp_prev = 0, diff_best = 0x7FFFFFFF;

	DBG(2, (DBGOUTPUT, "R/cx:\t\t%7d ", bits));

	if (p->a1 == 0 && p->a2 == 0) {
		DBG(2,
		    (DBGOUTPUT, "  QP:\t\t  xx xx  D:\t\t   ====  newQP: %2d\n",
		     qp));
		return qp;
	}

	/* target bits is negative => increase QP by maximum allowed */
	if (bits <= 0) {
		if (use_qp_delta_limit)
			qp = MIN(QINDEX_RANGE - 1, MAX(0, qp + QP_DELTA));
		else
			qp = MIN(QINDEX_RANGE - 1, MAX(0, qp + 10));

		DBG(2,
		    (DBGOUTPUT, "  QP:\t\t  xx xx  D:\t\t   ----  newQP: %2d\n",
		     qp));
		return qp;
	}

	/* find the qp that has the best match on fitted curve */
	do {
		tmp = DIV(p->a1, _ac_q_lookup[qp]);
		tmp += DIV(p->a2, _ac_q_lookup[qp] * _ac_q_lookup[qp]);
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
				if (qp >= QINDEX_RANGE - 1)
					break;
				qp++;
			}
		} else {
			break;
		}
	} while ((qp >= 0) && (qp < QINDEX_RANGE));
	qp = qp_best;

	DBG(2,
	    (DBGOUTPUT, "  QP:\t\t  %2d %2d  D:\t\t%7d", qp, qp_prev,
	     diff_prev - diff_best));

	/* _one unit change in _qp changes rate about 12% ca. 1/8. _if the
	 * difference is less than half use the one closer to previous value
	 if (ABS(diff_prev - diff_best) <= ABS(bits) / 16) {
	 qp = qp_prev;
	 }*/
	DBG(2, (DBGOUTPUT, "  newQP: %2d\n", qp));

	/* _limit _qp change for smoother visual quality */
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
	p->qs[tmp] = _ac_q_lookup[qp];
	p->bits[tmp] = bits;

	if (++p->pos >= clen)
		p->pos = 0;
	if (p->len < clen)
		p->len++;
}

/*----------------------------------------------------------------------------
update_model() update model parameter by _linear _regression.
-----------------------------------------------------------------------------*/
static void update_model(struct lin_reg_s *p)
{
	s32 *qs = p->qs, *r = p->bits, n = p->len;
	s32 i, a1, a2, sx = lin_sx(qs, n), sy = lin_sy(qs, r, n);

	for (i = 0; i < n; i++)
		DBG(2, (DBGOUTPUT, "model: qs: %i  r: %i\n", qs[i], r[i]));

	a1 = lin_sxy(qs, r, n);
	a1 = a1 < I32_MAX / n ? a1 * n : I32_MAX;

	DBG(2, (DBGOUTPUT, "model: sy: %i  sx: %i\n", sy, sx));
	if (sy == 0)
		a1 = 0;
	else
		a1 -= (sx < I32_MAX / sy) ? sx * sy : I32_MAX;

	a2 = (lin_nsxx(qs, n) - (sx * sx));
	if (a2 == 0) {
		if (p->a1 == 0)
			/* _if encountered in the beginning */
			a1 = 0;
		else
			a1 = (p->a1 * 2) / 3;
	} else {
		a1 = _vp8_calculate(a1, DSCY, a2);
	}

	/* _value of a1 shouldn't be excessive (small) */
	a1 = MAX(a1, -4096 * DSCY);
	a1 = MIN(a1, 4096 * DSCY - 1);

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
