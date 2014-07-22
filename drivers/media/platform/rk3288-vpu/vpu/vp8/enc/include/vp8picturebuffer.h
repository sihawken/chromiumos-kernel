/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2006 ROCKCHIP PRODUCTS OY                 --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 The entire notice above must be reproduced                --
--                  on all copies and should not be removed.                 --
--                                                                           --
-----------------------------------------------------------------------------*/

#ifndef VP8PICTURE_BUFFER_H
#define VP8PICTURE_BUFFER_H

/*----------------------------------------------------------------------------
	Include headers
-----------------------------------------------------------------------------*/
#include "basetype.h"
#include "vp8entropytools.h"
#include "encasiccontroller.h"

/*----------------------------------------------------------------------------
	External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
	Module defines
-----------------------------------------------------------------------------*/
#define BUFFER_SIZE	3

struct picture {
	s32 lum_width;		/* width of *lum */
	s32 lum_height;		/* height of *lum */
	s32 ch_width;		/* width of *cb and *cr */
	s32 ch_height;		/* height of *cb and *cr */
	u32 lum;
	u32 cb;
};

struct ref_pic {
	struct picture picture;	/* image data */
	struct entropy *entropy;	/* entropy store of picture */
	s32 poc;		/* picture order count */

	bool i_frame;		/* I frame (key frame), only intra mb */
	bool p_frame;		/* P frame, intra and inter mb */
	bool show;		/* frame is for display (show_frame flag) */
	bool ipf;		/* frame is immediately previous frame */
	bool arf;		/* frame is altref frame */
	bool grf;		/* frame is golden frame */
	bool search;		/* frame is used for motion estimation */
	struct ref_pic *ref_pic;	/* back reference pointer to itself */
};

struct pic_buffer {
	s32 size;		/* amount of allocated reference pictures */
	struct picture input;		/* input picture */
	struct ref_pic ref_pic[BUFFER_SIZE + 1];/* reference picture store */
	struct ref_pic ref_pic_list[BUFFER_SIZE];/* reference picture list */
	struct ref_pic *cur_pic;/* pointer to picture under reconstruction */
	struct ref_pic *last_pic;/* last picture */
};

/*------------------------------------------------------------------------------
	_function prototypes
-----------------------------------------------------------------------------*/
s32 _picture_buffer_alloc(struct pic_buffer *pic_buffer,
	s32 width, s32 height);
void _picture_buffer_free(struct pic_buffer *pic_buffer);
void _initialize_picture_buffer(struct pic_buffer *pic_buffer);
void _update_picture_buffer(struct pic_buffer *pic_buffer);
void _picture_buffer_set_ref(struct pic_buffer *pic_buffer,
	struct asic_data_s *asic);

#endif
