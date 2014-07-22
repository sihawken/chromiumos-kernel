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
------------------------------------------------------------------------------
--
--  Description : Rate control structures and function prototypes
--
-----------------------------------------------------------------------------*/

#ifndef VP8_RATE_CONTROL_H
#define VP8_RATE_CONTROL_H

#include "enccommon.h"

enum { VP8RC_OVERFLOW = -1 };

struct lin_reg_s {
	s32 a1;			/* model parameter */
	s32 a2;			/* model parameter */
	s32 qp_prev;		/* previous QP */
	s32 qs[15];		/* quantization step size */
	s32 bits[15];		/* Number of bits needed to code residual */
	s32 pos;		/* current position */
	s32 len;		/* current lenght */
	s32 zero_div;		/* a1 divisor is 0 */
};

/* virtual buffer */
struct vp8_virtual_buffer_s {
	s32 buffer_size;	/* size of the virtual buffer */
	s32 bit_rate;		/* input bit rate per second */
	s32 bit_per_pic;	/* average number of bits per picture */
	s32 pic_time_inc;	/* time_inc since last coded picture */
	s32 time_scale;		/* input frame rate numerator */
	s32 units_in_tic;	/* input frame rate denominator */
	s32 virtual_bit_cnt;	/* virtual (channel) bit count */
	s32 real_bit_cnt;	/* real bit count */
	s32 buffer_occupancy;	/* number of bits in the buffer */
	s32 skip_frame_target;	/* how many frames should be skipped in a row */
	s32 skipped_frames;	/* how many frames have been skipped in a row */
	s32 bucket_fullness;	/* _leaky _bucket fullness */
	s32 gop_rem;		/* _number of frames remaining in this GOP */
};

struct vp8_rate_control_s {
	enum true_e pic_rc;
	enum true_e pic_skip;	/* _frame _skip enable */
	enum true_e frame_coded;	/* _frame coded or not */
	s32 mb_per_pic;		/* _number of macroblock per picture */
	s32 mb_rows;		/* MB rows in picture */
	s32 curr_frame_intra;	/* _is current frame intra frame? */
	s32 prev_frame_intra;	/* _was previous frame intra frame? */
	s32 fixed_qp;		/* _pic header qp when fixed */
	s32 qp_hdr;		/* _pic header qp of current voded picture */
	s32 qp_min;		/* _pic header minimum qp, user set */
	s32 qp_max;		/* _pic header maximum qp, user set */
	s32 qp_hdr_prev;	/* _pic header qp of previous coded picture */
	s32 out_rate_num;
	s32 out_rate_denom;
	struct vp8_virtual_buffer_s virtual_buffer;
	/* for frame QP rate control */
	struct lin_reg_s lin_reg;	/* _data for R-Q model */
	struct lin_reg_s r_error;	/* _rate prediction error (bits) */
	s32 target_pic_size;
	s32 frame_bit_cnt;
	/* for GOP rate control */
	s32 gop_qp_sum;
	s32 gop_qp_div;
	s32 frame_cnt;
	s32 gop_len;
	s32 intra_qp_delta;
	s32 fixed_intra_qp;
	s32 mb_qp_adjustment;	/* QP delta for MAD macroblock QP adjustment */
	s32 intra_picture_rate;
	s32 golden_picture_rate;
	s32 altref_picture_rate;
};

/*------------------------------------------------------------------------------
    _function prototypes
-----------------------------------------------------------------------------*/
void _vp8_init_rc(struct vp8_rate_control_s *rc, u32 new_stream);
void _vp8_before_pic_rc(struct vp8_rate_control_s *rc, u32 time_inc,
		       u32 frame_type_intra);
void VP8_after_pic_rc(struct vp8_rate_control_s *rc, u32 byte_cnt);
s32 _vp8_calculate(s32 a, s32 b, s32 c);
#endif				/* VP8_RATE_CONTROL_H */
