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
------------------------------------------------------------------------------
--
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
-
-    Table of contents
-
-     1. Include headers
-     2. External compiler flags
-     3. Module defines
-     4. Local function prototypes
-     5. Functions
-          DecodeInterleavedMap
-          DecodeDispersedMap
-          DecodeForegroundLeftOverMap
-          DecodeBoxOutMap
-          DecodeRasterScanMap
-          DecodeWipeMap
-          h264bsdDecodeSliceGroupMap
-
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include <linux/vmalloc.h>

#include "../include/dwl.h"
#include "../include/basetype.h"
#include "../include/h264hwd_slice_group_map.h"
#include "../include/h264hwd_cfg.h"
#include "../include/h264hwd_pic_param_set.h"
#include "../include/h264hwd_util.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. Local function prototypes
-----------------------------------------------------------------------------*/

static void _decode_interleaved_map(u32 *map,
				    u32 num_slice_groups,
				    u32 *run_length, u32 pic_size);

static void _decode_dispersed_map(u32 *map,
				  u32 num_slice_groups, u32 pic_width,
				  u32 pic_height);

static void _decode_foreground_left_over_map(u32 *map,
					     u32 num_slice_groups,
					     u32 *top_left,
					     u32 *bottom_right,
					     u32 pic_width, u32 pic_height);

static void _decode_box_out_map(u32 *map,
				u32 slice_group_change_direction_flag,
				u32 units_in_slice_group0,
				u32 pic_width, u32 pic_height);

static void _decode_raster_scan_map(u32 *map,
				    u32 slice_group_change_direction_flag,
				    u32 size_of_upper_left_group, u32 pic_size);

static void _decode_wipe_map(u32 *map,
			     u32 slice_group_change_direction_flag,
			     u32 size_of_upper_left_group,
			     u32 pic_width, u32 pic_height);

/*----------------------------------------------------------------------------
-
-  function: _decode_interleaved_map
-
-      functional description:
-          function to decode interleaved slice group map type, i.e. slice
-          group map type 0.
-
-      inputs:
-          map             pointer to the map
-          num_slice_groups  number of slice groups
-          run_length       run_length[] values for each slice group
-          pic_size         picture size in macroblocks
-
-      outputs:
-          map             slice group map is stored here
-
-      returns:
-          none
-
-----------------------------------------------------------------------------*/

void _decode_interleaved_map(u32 *map,
			     u32 num_slice_groups, u32 *run_length,
			     u32 pic_size)
{
	u32 i, j, group;

	ASSERT(map);
	ASSERT(num_slice_groups >= 1 &&
	       num_slice_groups <= MAX_NUM_SLICE_GROUPS);
	ASSERT(run_length);

	i = 0;

	do {
		for (group = 0; group < num_slice_groups && i < pic_size;
		     i += run_length[group++]) {
			ASSERT(run_length[group] <= pic_size);
			for (j = 0; j < run_length[group] && i + j < pic_size;
			     j++)
				map[i + j] = group;
		}
	} while (i < pic_size);
}

/*----------------------------------------------------------------------------
-
-   _function: _decode_dispersed_map
-
-       _functional description:
-           _function to decode dispersed slice group map type, i.e. slice
-           group map type 1.
-
-       _inputs:
-           map               pointer to the map
-           num_slice_groups    number of slice groups
-           pic_width          picture width in macroblocks
-           pic_height         picture height in macroblocks
-
-       _outputs:
-           map               slice group map is stored here
-
-       _returns:
-           none
-
-----------------------------------------------------------------------------*/

void _decode_dispersed_map(u32 *map,
			   u32 num_slice_groups, u32 pic_width, u32 pic_height)
{
	u32 i, pic_size;

	ASSERT(map);
	ASSERT(num_slice_groups >= 1 &&
	       num_slice_groups <= MAX_NUM_SLICE_GROUPS);
	ASSERT(pic_width);
	ASSERT(pic_height);

	pic_size = pic_width * pic_height;

	for (i = 0; i < pic_size; i++)
		map[i] =
		    ((i % pic_width) +
		     (((i / pic_width) * num_slice_groups) >> 1)) %
		    num_slice_groups;
}

/*----------------------------------------------------------------------------
-
-   function: _decode_foreground_left_over_map
-
-       functional description:
-           _function to decode foreground with left-over slice group map type,
-           i.e. slice group map type 2.
-
-       inputs:
-           map               pointer to the map
-           num_slice_groups    number of slice groups
-           top_left           top_left[] values
-           bottom_right       bottom_right[] values
-           pic_width          picture width in macroblocks
-           pic_height         picture height in macroblocks
-
-       outputs:
-           map               slice group map is stored here
-
-       returns:
-           none
-
-----------------------------------------------------------------------------*/

void _decode_foreground_left_over_map(u32 *map,
				      u32 num_slice_groups,
				      u32 *top_left,
				      u32 *bottom_right, u32 pic_width,
				      u32 pic_height)
{
	u32 i, y, x, y_top_left, y_bottom_right, x_top_left, x_bottom_right,
	    pic_size;
	u32 group;

	ASSERT(map);
	ASSERT(num_slice_groups >= 1 &&
	       num_slice_groups <= MAX_NUM_SLICE_GROUPS);
	ASSERT(top_left);
	ASSERT(bottom_right);
	ASSERT(pic_width);
	ASSERT(pic_height);

	pic_size = pic_width * pic_height;

	for (i = 0; i < pic_size; i++)
		map[i] = num_slice_groups - 1;

	for (group = num_slice_groups - 1; group--;) {
		ASSERT(top_left[group] <= bottom_right[group] &&
		       bottom_right[group] < pic_size);
		y_top_left = top_left[group] / pic_width;
		x_top_left = top_left[group] % pic_width;
		y_bottom_right = bottom_right[group] / pic_width;
		x_bottom_right = bottom_right[group] % pic_width;
		ASSERT(x_top_left <= x_bottom_right);

		for (y = y_top_left; y <= y_bottom_right; y++)
			for (x = x_top_left; x <= x_bottom_right; x++)
				map[y * pic_width + x] = group;
	}
}

/*----------------------------------------------------------------------------
-
-   _function: _decode_box_out_map
-
-       _functional description:
-           _function to decode box-out slice group map type, i.e. slice group
-           map type 3.
-
-       _inputs:
-           map                               pointer to the map
-           slice_group_change_direction_flag slice_group_change_direction_flag
-           units_in_slice_group0                mbs on slice group 0
-           pic_width                          picture width in macroblocks
-           pic_height                         picture height in macroblocks
-
-       _outputs:
-           map                               slice group map is stored here
-
-       _returns:
-           none
-
-----------------------------------------------------------------------------*/

void _decode_box_out_map(u32 *map,
			 u32 slice_group_change_direction_flag,
			 u32 units_in_slice_group0, u32 pic_width,
			 u32 pic_height)
{
	u32 i, k, pic_size;
	s32 x, y, x_dir, y_dir, left_bound, top_bound, right_bound,
	    bottom_bound;
	u32 map_unit_vacant;

	ASSERT(map);
	ASSERT(pic_width);
	ASSERT(pic_height);

	pic_size = pic_width * pic_height;
	ASSERT(units_in_slice_group0 <= pic_size);

	for (i = 0; i < pic_size; i++)
		map[i] = 1;

	x = (pic_width - (u32) slice_group_change_direction_flag) >> 1;
	y = (pic_height - (u32) slice_group_change_direction_flag) >> 1;

	left_bound = x;
	top_bound = y;

	right_bound = x;
	bottom_bound = y;

	x_dir = (s32) slice_group_change_direction_flag - 1;
	y_dir = (s32) slice_group_change_direction_flag;

	for (k = 0; k < units_in_slice_group0; k += map_unit_vacant ? 1 : 0) {
		map_unit_vacant =
		    (map[(u32) y * pic_width + (u32) x] ==
		     1) ? ROCKCHIP_TRUE : ROCKCHIP_FALSE;

		if (map_unit_vacant)
			map[(u32) y * pic_width + (u32) x] = 0;

		if (x_dir == -1 && x == left_bound) {
			left_bound = MAX(left_bound - 1, 0);
			x = left_bound;
			x_dir = 0;
			y_dir = 2 * (s32) slice_group_change_direction_flag - 1;
		} else if (x_dir == 1 && x == right_bound) {
			right_bound = MIN(right_bound + 1, (s32) pic_width - 1);
			x = right_bound;
			x_dir = 0;
			y_dir = 1 - 2 * (s32) slice_group_change_direction_flag;
		} else if (y_dir == -1 && y == top_bound) {
			top_bound = MAX(top_bound - 1, 0);
			y = top_bound;
			x_dir = 1 - 2 * (s32) slice_group_change_direction_flag;
			y_dir = 0;
		} else if (y_dir == 1 && y == bottom_bound) {
			bottom_bound =
			    MIN(bottom_bound + 1, (s32) pic_height - 1);
			y = bottom_bound;
			x_dir = 2 * (s32) slice_group_change_direction_flag - 1;
			y_dir = 0;
		} else {
			x += x_dir;
			y += y_dir;
		}
	}
}

/*----------------------------------------------------------------------------
-
-   _function: _decode_raster_scan_map
-
-       _functional description:
-           _function to decode raster scan slice group map type, i.e. slice
-           group map type 4.
-
-       _inputs:
-           map                               pointer to the map
-           slice_group_change_direction_flag slice_group_change_direction_flag
-           size_of_upper_left_group              mbs in upper_left_group
-           pic_size                           picture size in macroblocks
-
-       _outputs:
-           map                               slice group map is stored here
-
-       _returns:
-           none
-
-----------------------------------------------------------------------------*/

void _decode_raster_scan_map(u32 *map,
			     u32 slice_group_change_direction_flag,
			     u32 size_of_upper_left_group, u32 pic_size)
{
	u32 i;

	ASSERT(map);
	ASSERT(pic_size);
	ASSERT(size_of_upper_left_group <= pic_size);

	for (i = 0; i < pic_size; i++)
		if (i < size_of_upper_left_group)
			map[i] = (u32) slice_group_change_direction_flag;
		else
			map[i] = 1 - (u32) slice_group_change_direction_flag;
}

/*----------------------------------------------------------------------------
-
-   function: _decode_wipe_map
-
-       functional description:
-           _function to decode wipe slice group map type, i.e. slice group map
-           type 5.
-
-       inputs:
-           slice_group_change_direction_flag slice_group_change_direction_flag
-           size_of_upper_left_group              mbs in upper_left_group
-           pic_width                          picture width in macroblocks
-           pic_height                         picture height in macroblocks
-
-       outputs:
-           map                               slice group map is stored here
-
-       returns:
-           none
-
-----------------------------------------------------------------------------*/

void _decode_wipe_map(u32 *map,
		      u32 slice_group_change_direction_flag,
		      u32 size_of_upper_left_group, u32 pic_width,
		      u32 pic_height)
{
	u32 i, j, k;

	ASSERT(map);
	ASSERT(pic_width);
	ASSERT(pic_height);
	ASSERT(size_of_upper_left_group <= pic_width * pic_height);

	k = 0;
	for (j = 0; j < pic_width; j++)
		for (i = 0; i < pic_height; i++)
			if (k++ < size_of_upper_left_group)
				map[i * pic_width + j] =
				    (u32) slice_group_change_direction_flag;
			else
				map[i * pic_width + j] = 1 -
				    (u32) slice_group_change_direction_flag;
}

/*----------------------------------------------------------------------------
-
-   _function: h264bsd_decode_slice_group_map
-
-       _functional description:
-           _function to decode macroblock to slice group map. _construction
-           of different slice group map types is handled by separate
-           functions defined above. _see standard for details how slice group
-           maps are computed.
-
-       _inputs:
-           pps                     active picture parameter set
-           slice_group_change_cycle   slice_group_change_cycle
-           pic_width                picture width in macroblocks
-           pic_height               picture height in macroblocks
-
-       _outputs:
-           map                     slice group map is stored here
-
-       _returns:
-           none
-
-----------------------------------------------------------------------------*/

void h264bsd_decode_slice_group_map(u32 *map,
				    struct pic_param_set_t *pps,
				    u32 slice_group_change_cycle,
				    u32 pic_width, u32 pic_height)
{
	u32 i, pic_size, units_in_slice_group0 = 0;
	u32 size_of_upper_left_group = 0;

	ASSERT(map);
	ASSERT(pps);
	ASSERT(pic_width);
	ASSERT(pic_height);
	ASSERT(pps->slice_group_map_type < 7);

	pic_size = pic_width * pic_height;

	/* just one slice group -> all macroblocks belong to group 0 */
	if (pps->num_slice_groups == 1) {
		memset(map, 0, pic_size * sizeof(u32));
		return;
	}

	if (pps->slice_group_map_type > 2 && pps->slice_group_map_type < 6) {
		ASSERT(pps->slice_group_change_rate &&
		       pps->slice_group_change_rate <= pic_size);

		units_in_slice_group0 =
		    MIN(slice_group_change_cycle * pps->slice_group_change_rate,
			pic_size);

		if (pps->slice_group_map_type == 4 ||
		    pps->slice_group_map_type == 5)
			size_of_upper_left_group =
			    pps->slice_group_change_direction_flag ?
			    (pic_size - units_in_slice_group0) :
			    units_in_slice_group0;
	}

	switch (pps->slice_group_map_type) {
	case 0:
		_decode_interleaved_map(map, pps->num_slice_groups,
					pps->run_length, pic_size);
		break;

	case 1:
		_decode_dispersed_map(map, pps->num_slice_groups, pic_width,
				      pic_height);
		break;

	case 2:
		_decode_foreground_left_over_map(map, pps->num_slice_groups,
						 pps->top_left,
						 pps->bottom_right, pic_width,
						 pic_height);
		break;

	case 3:
		_decode_box_out_map(map, pps->slice_group_change_direction_flag,
				    units_in_slice_group0, pic_width,
				    pic_height);
		break;

	case 4:
		_decode_raster_scan_map(map,
					pps->slice_group_change_direction_flag,
					size_of_upper_left_group, pic_size);
		break;

	case 5:
		_decode_wipe_map(map, pps->slice_group_change_direction_flag,
				 size_of_upper_left_group, pic_width,
				 pic_height);
		break;

	default:
		ASSERT(pps->slice_group_id);
		for (i = 0; i < pic_size; i++) {
			ASSERT(pps->slice_group_id[i] < pps->num_slice_groups);
			map[i] = pps->slice_group_id[i];
		}
		break;
	}
}
