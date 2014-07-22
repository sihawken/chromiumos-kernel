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

#include "../include/H264Mad.h"

/*----------------------------------------------------------------------------
-
-    Init MAD structure
-
-----------------------------------------------------------------------------*/
void _h264_mad_init(struct mad_table_s *mad, u32 mb_per_frame)
{
	s32 i;

	mad->mb_per_frame = mb_per_frame;

	mad->threshold = 256 * 6;

	for (i = 0; i < MAD_TABLE_LEN; i++) {
		mad->th[i] = 0;
		mad->count[i] = 0;
	}
	mad->pos = 0;
	mad->len = 0;
}

/*----------------------------------------------------------------------------
  update_tables()
-----------------------------------------------------------------------------*/
static void update_tables(struct mad_table_s *p, s32 th, s32 count)
{
	const s32 clen = 3;
	s32 tmp = p->pos;

	p->th[tmp] = th;
	p->count[tmp] = count;

	if (++p->pos >= clen)
		p->pos = 0;
	if (p->len < clen)
		p->len++;
}

/*----------------------------------------------------------------------------
  lin_sx()  calculate value of _sx for n points.
-----------------------------------------------------------------------------*/
static s32 lin_sx(s32 *x, s32 n)
{
	s32 sum = 0;

	while (n--) {
		sum += x[n];
		if (sum < 0)
			return I32_MAX;
	}
	return sum;
}

/*----------------------------------------------------------------------------
  lin_sxy()  calculate value of _sxy for n points.
-----------------------------------------------------------------------------*/
static s32 lin_sxy(s32 *qp, s32 *r, s32 n)
{
	s32 sum = 0;

	while (n--) {
		sum += qp[n] * r[n];
		if (sum < 0)
			return I32_MAX;
	}
	return sum;
}

/*----------------------------------------------------------------------------
  lin_nsxx()  calculate value of n * _sxx for n points.
-----------------------------------------------------------------------------*/
static s32 lin_nsxx(s32 *qp, s32 n)
{
	s32 sum = 0, d = n;

	while (n--) {
		sum += d * qp[n] * qp[n];
		if (sum < 0)
			return I32_MAX;
	}
	return sum;
}

/*----------------------------------------------------------------------------
    update_model()  _update model parameter by _linear _regression.
-----------------------------------------------------------------------------*/
static void update_model(struct mad_table_s *p)
{
	s32 *count = p->count, *th = p->th, n = p->len;
	s32 sx = lin_sx(p->count, n);
	s32 sy = lin_sx(p->th, n);
	s32 a1 = 0, a2 = 0;

	/*s32 i;
	for (i = 0; i < n; i++)
		printk("model: cnt %i  th %i\n", count[i], th[i]);
	*/

	ASSERT(sx >= 0);
	ASSERT(sy >= 0);

	if (n > 1) {
		a1 = lin_sxy(count, th, n);
		a1 = a1 < (I32_MAX / n) ? a1 * n : I32_MAX;

		if (sy)
			a1 -= sx < (I32_MAX / sy) ? sx * sy : I32_MAX;

		a2 = (lin_nsxx(count, n) - (sx * sx));
		if (a2)
			a1 = DIV(a1 * DSCY, a2);
		else
			a1 = 0;

		/* _value of a1 shouldn't be excessive */
		a1 = MAX(a1, 0);
		a1 = MIN(a1, 1024 * DSCY);

		if (n)
			a2 = DIV(sy, n) - DIV(a1 * sx, n * DSCY);
		else
			a2 = 0;
	}

	p->a1 = a1;
	p->a2 = a2;

	/*printf("model: a2:%9d  a1:%8d\n", p->a2, p->a1); */
}

/*----------------------------------------------------------------------------
-
-    update MAD threshold based on previous frame count of macroblocks with MAD
-    under threshold. trying to adjust threshold so that
-    mad_count == target_count.
-
-----------------------------------------------------------------------------*/
void _h264_mad_threshold(struct mad_table_s *mad, u32 mad_count)
{
	/* target to improve quality for 30% of macroblocks */
	s32 target_count = 30 * mad->mb_per_frame / 100;
	s32 threshold = mad->threshold;
	s32 low_limit, high_limit;

	update_tables(mad, mad->threshold, mad_count);
	update_model(mad);

	/* calculate new threshold for next frame using either
	   linear regression model or adjustment based on
	   current setting */
	if (mad->a1)
		threshold = mad->a1 * target_count / DSCY + mad->a2;
	else if (mad_count < target_count)
		threshold = MAX(mad->threshold * 5 / 4, mad->threshold + 256);
	else
		threshold = MIN(mad->threshold * 3 / 4, mad->threshold - 256);

	/* for small count, ensure that we increase the threshold
	   minimum 1 step */
	if (mad_count < target_count / 2)
		threshold = MAX(threshold, mad->threshold + 256);

	/* if previous frame had zero count, ensure that we
	   increase threshold */
	if (!mad_count)
		threshold = MAX(threshold, mad->threshold + 256 * 4);

	/* _limit how much the threshold can change between two frames */
	low_limit = mad->threshold / 2;
	high_limit = MAX(mad->threshold * 2, 256 * 4);
	mad->threshold = MIN(high_limit, MAX(low_limit, threshold));

	/* threshold_div256 has 6-bits range [0,63] */
	mad->threshold = ((mad->threshold + 128) / 256) * 256;
	mad->threshold = MAX(0, MIN(63 * 256, mad->threshold));
}
