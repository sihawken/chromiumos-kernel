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
-
-  Description : Video stabilization algorithms. Quarter pixel ME, Motion filter
-
------------------------------------------------------------------------------
-
-  Version control information, please leave untouched.
-
-
-----------------------------------------------------------------------------*/
#include "../../dec/include/basetype.h"
#include "../include/vidstabcommon.h"

#ifdef TEST_DATA
#include <stdio.h>
#endif

#define ABS(x)          ((x) < (0) ? -(x) : (x))
#define MAX(a, b)       ((a) > (b) ?  (a) : (b))
#define MIN(a, b)       ((a) < (b) ?  (a) : (b))

static void _quarter_pixel_motion(struct _sw_stb_data *data,
	s32 min_x, s32 min_y);
static void _interpolate_motion(s32 (*data)[5], s32 *half_hor, s32 *half_ver);
static void _filter_motion(struct _sw_stb_data *data, s32 *min_x, s32 *min_y);

#ifdef TEST_DATA
/*----------------------------------------------------------------------------
-    function name   : _print_trace_file
-    description     :
-    return type     : void
-    argument        : x
-    argument        : y
-----------------------------------------------------------------------------*/
void _print_trace_file(s32 x, s32 y)
{
	static FILE *f_trc;

	if (f_trc == NULL) {
		f_trc = fopen("video_stab_result.trc", "w");
		if (f_trc)
			fprintf(f_trc, "offX, offY\n");
	}

	if (f_trc)
		fprintf(f_trc, "%4d, %4d\n", x, y);
}
#endif

/*----------------------------------------------------------------------------
-    function name   : _filter_motion
-    description     :
-    return type     : void
-    argument        : _sw_stb_data *data
-    argument        : s32 *min_x
-    argument        : s32 *min_y
-----------------------------------------------------------------------------*/
void _filter_motion(struct _sw_stb_data *data, s32 *min_x, s32 *min_y)
{
	s32 mean_x, mean_y;
	s32 edge_x, edge_y;

	edge_x = (data->input_width - data->stabilized_width) / 2;
	edge_y = (data->input_height - data->stabilized_height) / 2;

	data->filter_x += *min_x;
	data->filter_y += *min_y;

	data->filter_x += data->filter_error_x;
	data->filter_y += data->filter_error_y;

	data->filter_x -= data->filter_error_xp;
	data->filter_y -= data->filter_error_yp;

	mean_x = data->filter_x / data->filter_length_x;
	mean_y = data->filter_y / data->filter_length_y;

	data->filter_error_xp = data->filter_error_x;
	data->filter_error_yp = data->filter_error_y;

	data->filter_error_x = data->filter_x - mean_x * data->filter_length_x;
	data->filter_error_y = data->filter_y - mean_y * data->filter_length_y;

	data->filter_x -= mean_x;
	data->filter_y -= mean_y;

	data->filter_sum_stab_x += mean_x;
	data->filter_sum_stab_y += mean_y;

	data->filter_sum_mot_x += *min_x;
	data->filter_sum_mot_y += *min_y;

	/* _compensate motion with filter */
	*min_x -= mean_x;
	*min_y -= mean_y;

	/* _adjust the filter length */
	if ((ABS(data->filter_sum_mot_x - data->filter_sum_stab_x) >=
	     3 * edge_x / 4) && data->filter_length_x > 4)
		data->filter_length_x -= 2;

	if ((ABS(data->filter_sum_mot_x - data->filter_sum_stab_x) <=
	     edge_x / 4) && data->filter_length_x < 40)
		data->filter_length_x += 2;

	if ((ABS(data->filter_sum_mot_y - data->filter_sum_stab_y) >=
	     3 * edge_y / 4) && data->filter_length_y > 4)
		data->filter_length_y -= 2;

	if ((ABS(data->filter_sum_mot_y - data->filter_sum_stab_y) <=
	     edge_y / 4) && data->filter_length_y < 40)
		data->filter_length_y += 2;
}

/*----------------------------------------------------------------------------
-    function name   : _interpolate_motion
-    description     :
-    return type     : void
-    argument        : s32 ** data
-    argument        : s32 * hor
-    argument        : s32 * ver
-----------------------------------------------------------------------------*/
void _interpolate_motion(s32 (*data)[5], s32 *hor, s32 *ver)
{
	s32 i, j, tmp;
	s32 min = 0;

	for (i = 0; i < 5; i += 2)
		for (j = 1; j < 5; j += 2)
			data[i][j] = (data[i][j - 1] + data[i][j + 1] + 1) / 2;

	for (i = 1; i < 5; i += 2)
		for (j = 0; j < 5; j++)
			data[i][j] = (data[i - 1][j] + data[i + 1][j] + 1) / 2;

	/* find minimum */
	for (i = 1; i < 4; i++) {
		for (j = 1; j < 4; j++) {
			tmp = data[i - 1][j - 1]
			    + data[i - 1][j]
			    + data[i - 1][j + 1]
			    + data[i][j - 1]
			    + data[i][j]
			    + data[i][j + 1]
			    + data[i + 1][j - 1]
			    + data[i + 1][j]
			    + data[i + 1][j + 1];

			if ((i == 1) && (j == 1)) {
				min = tmp;
				*ver = i - 2;
				*hor = j - 2;
			}

			if (tmp < min) {
				min = tmp;
				*ver = i - 2;
				*hor = j - 2;
			}
		}
	}
}

/*----------------------------------------------------------------------------
-    function name   : _quarter_pixel_motion
-    description     :
-    return type     : void
-    argument        : _sw_stb_data * data
-    argument        : s32 minX
-    argument        : s32 minY
-----------------------------------------------------------------------------*/
void _quarter_pixel_motion(struct _sw_stb_data *data, s32 min_x, s32 min_y)
{
	const u32 *motion = data->motion;

	s32 (*half)[5] = data->half;
	s32 (*quarter)[5] = data->quarter;
	s32 ver = 0;
	s32 hor = 0;
	s32 i, j;

	/* 1/4 pixel is not calculated for +-16 pixel GMV */
	if ((ABS(min_x - 16) < 16) && (ABS(min_y - 16) < 16)) {
		/* _get full pixel samples around minimum */
		for (i = 0; i < 3; i++)
			for (j = 0; j < 3; j++)
				half[2 * i][2 * j] = motion[i * 3 + j];

		/* _interpolate to half pixel */
		_interpolate_motion(half, &hor, &ver);

		data->qp_motion_x += 2 * hor;
		data->qp_motion_y += 2 * ver;

		/* _get half pixel samples around minimum */
		for (i = 0; i < 3; i++)
			for (j = 0; j < 3; j++)
				quarter[2 * i][2 * j] =
				    half[1 + ver + i][1 + hor + j];

		/* _interpolate to quarter pixel */
		_interpolate_motion(quarter, &hor, &ver);

		data->qp_motion_x += hor;
		data->qp_motion_y += ver;
	}
}

/*----------------------------------------------------------------------------
-    function name   : VS_alg_stabilize
-    description     :
-    return type     : u32
-    argument        : _sw_stb_data *data
-    argument        : const HW_stab_data *hw_stab_data
-----------------------------------------------------------------------------*/
u32 _vs_alg_stabilize(struct _sw_stb_data *data,
	const struct _hw_stab_data *hw_stab_data)
{
	s32 min_x, min_y;
	s32 edge_x, edge_y;
	u32 min, mean;

	/* input_image = whole frame from the camera
	 * stabilized_image = area to be encoded */

	/* _quarter pixel motion in [-2, 2] */
	if ((data->qp_motion_x < -2) || (data->qp_motion_x > 2))
		data->qp_motion_x = 0;

	if ((data->qp_motion_y < -2) || (data->qp_motion_y > 2))
		data->qp_motion_y = 0;

	edge_x = (data->input_width - data->stabilized_width) / 2;
	edge_y = (data->input_height - data->stabilized_height) / 2;

	mean = hw_stab_data->r_motion_sum / 1089;
	min = hw_stab_data->r_motion_min;
	min_x = hw_stab_data->r_gmv_x + 16; /* alg is using [0, 32] range */
	min_y = hw_stab_data->r_gmv_y + 16; /* alg is using [0, 32] range */

	data->motion = hw_stab_data->r_matrix_val;

	/* scene change detection */
	if ((min > (3 * data->prev_min / 2)) &&
	    (mean > (3 * data->prev_mean / 2))) {
		/* _scene change works like a start of sequence
		 * _the internal variables will be zeroed for the next frame */

		data->prev_min = min;
		data->prev_mean = mean;
		data->scene_change = 1;	/* signal scene change */

#ifdef TRACE_VIDEOSTAB_INTERNAL
		DEBUG_PRINT(("VS: _scene change detected\n"));
#endif
#ifdef TEST_DATA
		_print_trace_file((data->input_width -
				   data->stabilized_width) / 2,
				  (data->input_height -
				   data->stabilized_height) / 2);
#endif
		return 1;	/* reset stab also */
	} else {
		data->scene_change = 0;	/* no scene change */
		data->prev_min = min;
		data->prev_mean = mean;
	}

	/* _threshold for not finding significant overall motion */
	if ((mean == 0) || ((85 * mean / 100) < min)) {
		/* _the internal variables will be zeroed for the next frame */

#ifdef TRACE_VIDEOSTAB_INTERNAL
		DEBUG_PRINT(("VS: _no motion detected\n"));
#endif
#ifdef TEST_DATA
		_print_trace_file((data->input_width -
				   data->stabilized_width) / 2,
				  (data->input_height -
				   data->stabilized_height) / 2);
#endif
		return 1;
	}

	/* _half-pixel and quarter-pixel motion */
	_quarter_pixel_motion(data, min_x, min_y);

	/* _add half pixel motion */
	if (data->qp_motion_x > 2) {
		min_x += 1;
		data->qp_motion_x -= 4;
	}
	if (data->qp_motion_x < -2) {
		min_x -= 1;
		data->qp_motion_x += 4;
	}
	if (data->qp_motion_y > 2) {
		min_y += 1;
		data->qp_motion_y -= 4;
	}
	if (data->qp_motion_y < -2) {
		min_y -= 1;
		data->qp_motion_y += 4;
	}

	/* _compensated motion */
	min_x = 16 - min_x;
	min_y = 16 - min_y;

	_filter_motion(data, &min_x, &min_y);

	/* _calculate the new stabilized picture offset */
	data->filter_pos_x = data->filter_pos_x + min_x;
	data->filter_pos_y = data->filter_pos_y + min_y;

	/* _saturate the stabilized window into input picture */
	data->stab_offset_x = MIN(MAX(data->filter_pos_x, 0), 2 * edge_x);
	data->stab_offset_y = MIN(MAX(data->filter_pos_y, 0), 2 * edge_y);

#ifdef TRACE_VIDEOSTAB_INTERNAL
	DEBUG_PRINT(("VS: _new _result %d, %d\n", data->stab_offset_x,
		     data->stab_offset_y));
#endif
#ifdef TEST_DATA
	_print_trace_file(data->stab_offset_x, data->stab_offset_y);
#endif

	return 0;
}

/*----------------------------------------------------------------------------
-    function name   : _vs_alg_init
-    description     :
-    return type     : void
-    argument        : _sw_stb_data * data
-    argument        : u32 src_width
-    argument        : u32 src_height
-    argument        : u32 width
-    argument        : u32 height
-----------------------------------------------------------------------------*/
void _vs_alg_init(struct _sw_stb_data *data, u32 src_width,
	u32 src_height, u32 width, u32 height)
{
	data->input_width = src_width;
	data->input_height = src_height;

	data->stabilized_width = width;
	data->stabilized_height = height;

	data->prev_mean = ~0;
	data->prev_min = ~0;
	data->scene_change = 0;

	_vs_alg_reset(data);
}

/*----------------------------------------------------------------------------
-    function name   : VS_alg_get_result
-    description     :
-    return type     : void
-    argument        : const _sw_stb_data * data
-    argument        : u32 * x_off
-    argument        : u32 * y_off
-----------------------------------------------------------------------------*/
void _vs_alg_get_result(const struct _sw_stb_data *data, u32 *x_off, u32 *y_off)
{
	*x_off = data->stab_offset_x;
	*y_off = data->stab_offset_y;

#ifdef TRACE_VIDEOSTAB_INTERNAL
	DEBUG_PRINT(("vs: get result %d, %d\n", data->stab_offset_x,
		     data->stab_offset_y));
#endif
}

/*----------------------------------------------------------------------------
-  function name   : VS_alg_reset
-  description     :
-  return type     : void
-  argument        : _sw_stb_data * data
-----------------------------------------------------------------------------*/
void _vs_alg_reset(struct _sw_stb_data *data)
{
	s32 edge_x, edge_y;

	edge_x = (data->input_width - data->stabilized_width) / 2;
	edge_y = (data->input_height - data->stabilized_height) / 2;

	data->qp_motion_x = 0;
	data->qp_motion_y = 0;
	data->stab_offset_x = edge_x;
	data->stab_offset_y = edge_y;
	data->filter_pos_x = edge_x;
	data->filter_pos_y = edge_y;
	data->filter_x = 0;
	data->filter_y = 0;
	data->filter_error_x = 0;
	data->filter_error_y = 0;
	data->filter_error_xp = 0;
	data->filter_error_yp = 0;
	data->filter_sum_mot_x = 0;
	data->filter_sum_mot_y = 0;
	data->filter_sum_stab_x = 0;
	data->filter_sum_stab_y = 0;

	data->filter_length_x = 16;
	data->filter_length_y = 16;
}
