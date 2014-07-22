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
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

#ifndef H264BSDDEC_UTIL_H
#define H264BSDDEC_UTIL_H

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include "basetype.h"
#include "dwl.h"

#include "h264hwd_stream.h"
#include "h264hwd_debug.h"

/*----------------------------------------------------------------------------
    2. Module defines
-----------------------------------------------------------------------------*/

#define ROCKCHIP_OK		0
#define ROCKCHIP_NOK		1

#define ROCKCHIP_FALSE		(0U)
#define ROCKCHIP_TRUE		(1U)

#define MEMORY_ALLOCATION_ERROR		0xFFFF
#define PARAM_SET_ERROR			0xFFF0

/* value to be returned by GetBits if stream buffer is empty */
#define END_OF_STREAM			0xFFFFFFFFU

#define EMPTY_RESIDUAL_INDICATOR	0xFFFFFF

/* macro to mark a residual block empty, i.e. contain zero coefficients */
#define MARK_RESIDUAL_EMPTY(residual) \
	((residual)[0] = EMPTY_RESIDUAL_INDICATOR)
/* macro to check if residual block is empty */
#define IS_RESIDUAL_EMPTY(residual)	\
	((residual)[0] == EMPTY_RESIDUAL_INDICATOR)

#ifndef MIN
/* macro to get smaller of two values */
#define MIN(a, b)		(((a) < (b)) ? (a) : (b))
#endif

#ifndef MAX
/* macro to get greater of two values */
#define MAX(a, b)		(((a) > (b)) ? (a) : (b))
#endif

#ifndef ABS
/* macro to get absolute value */
#define ABS(a)			(((a) < 0) ? -(a) : (a))
#endif

/* macro to clip a value z, so that x <= z =< y */
#define CLIP3(x, y, z)		(((z) < (x)) ? (x) : (((z) > (y)) ? (y) : (z)))

/* macro to clip a value z, so that 0 <= z =< 255 */
#define CLIP1(z)		(((z) < 0) ? 0 : (((z) > 255) ? 255 : (z)))

/* macro to allocate memory */
/*#define ALLOCATE(ptr, count, type) \
{ \
    ptr = malloc((count) *sizeof(type)); \
}*/

/* macro to free allocated memory */
#define FREE(ptr) \
	{ \
		if (ptr != NULL) { \
			free(ptr); \
			ptr = NULL; \
		} \
	}

/*----------------------------------------------------------------------------
    3. Data types
-----------------------------------------------------------------------------*/

enum pic_struct_e {
	TOPFIELD = 0,
	BOTFIELD = 1,
	FRAME = 2
};

/*----------------------------------------------------------------------------
    4. Function prototypes
-----------------------------------------------------------------------------*/

u32 h264bsd_count_leading_zeros(u32 value, u32 length);

u32 h264bsd_rbsp_trailing_bits(struct strm_data_t *strm_data);

u32 h264bsd_more_rbsp_data(struct strm_data_t *strm_data);

u32 h264bsd_next_mb_address(u32 *p_slice_group_map, u32 pic_size_in_mbs,
			    u32 curr_mb_addr);

u32 h264_check_cabac_zero_words(struct strm_data_t *strm_data);

#endif				/* #ifdef H264BSDDEC_UTIL_H */
