/*------------------------------------------------------------------------------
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
-----------------------------------------------------------------------------*/

#ifndef VP8PUT_BITS_H
#define VP8PUT_BITS_H

/*------------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "basetype.h"

/*------------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/
struct vp8buffer {
	u8 *data;	/* pointer to next byte of data buffer */
	u8 *p_data;	/* pointer to beginning of data buffer */
	s32 size;	/* size of *data in bytes */
	s32 byte_cnt;	/* data buffer stream byte count */

	s32 range;	/* bool encoder range [128, 255] */
	s32 bottom;	/* bool encoder left endpoint */
	s32 bits_left;	/* bool encoder bits left before flush bottom */
};

struct tree {
	s32 value;	/* bits describe the bool tree  */
	s32 number;	/* number, valid bit count in above tree */
	s32 index[9];	/* probability table index */
};

/*------------------------------------------------------------------------------
    4. _function prototypes
-----------------------------------------------------------------------------*/
s32 _vp8_set_buffer(struct vp8buffer *, u8 *, s32);
s32 _vp8_buffer_overflow(struct vp8buffer *);
s32 _vp8_buffer_gap(struct vp8buffer *buffer, s32 gap);
void _vp8_put_byte(struct vp8buffer *buffer, s32 byte);
void _vp8_put_lit(struct vp8buffer *, s32, s32);
void _vp8_put_bool(struct vp8buffer *buffer, s32 prob, s32 bool_value);
void _vp8_put_tree(struct vp8buffer *buffer, struct tree const *tree,
	s32 *prob);
void _vp8_flush_buffer(struct vp8buffer *buffer);

#endif
