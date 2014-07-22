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
--  Description : Rate control structures and function prototypes
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

#ifndef H264_RATE_CONTROL_H
#define H264_RATE_CONTROL_H

#include "enccommon.h"
#include "H264Sei.h"

enum { H264RC_OVERFLOW = -1 };

#define RC_CBR_HRD	0	/* 1 = Constant bit rate model. Must use filler
				 *data to conform */

#define CTRL_LEVELS          7	/* DO NOT CHANGE THIS */
#define CHECK_POINTS_MAX    10	/* DO NOT CHANGE THIS */
#define RC_TABLE_LENGTH     10	/* DO NOT CHANGE THIS */
#define CLIP3(v, min, max)	\
	((v) < (min) ? (min) : ((v) > (max) ? (max) : (v)))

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

struct h264_qp_ctrl_s {
	s32 word_error[CTRL_LEVELS];	/* _check point error bit */
	s32 qp_change[CTRL_LEVELS];	/* _check point qp difference */
	s32 word_cnt_target[CHECK_POINTS_MAX];	/* _required bit count */
	s32 word_cnt_prev[CHECK_POINTS_MAX];	/* _real bit count */
	s32 check_point_distance;
	s32 check_points;
};

/* Virtual buffer */
struct h264_virtual_buffer_s {
	s32 buffer_size;       /* size of the virtual buffer */
	s32 bit_rate;	       /* input bit rate per second */
	s32 bit_per_pic;       /* average number of bits per picture */
	s32 pic_time_inc;      /* time_inc since last coded picture */
	s32 time_scale;	       /* input frame rate numerator */
	s32 units_in_tic;      /* input frame rate denominator */
	s32 virtual_bit_cnt;   /* virtual (channel) bit count */
	s32 real_bit_cnt;      /* real bit count */
	s32 buffer_occupancy;  /* number of bits in the buffer */
	s32 skip_frame_target; /* how many frames should be skipped in a row */
	s32 skipped_frames;    /* how many frames have been skipped in a row */
	s32 non_zero_target;
	s32 bucket_fullness;	/* _leaky _bucket fullness */
	/* new rate control */
	s32 gop_rem;
	s32 window_rem;
};

struct h264_rate_control_s {
	enum true_e pic_rc;
	/* _mb header qp can vary, check point rc */
	enum true_e mb_rc;
	/* _frame _skip enable */
	enum true_e pic_skip;
	/* HRD restrictions followed or not */
	enum true_e hrd;
	u32 filler_idx;
	/* _number of macroblock per picture */
	s32 mb_per_pic;
	/* MB rows in picture */
	s32 mb_rows;
	/* _number of coeff per picture */
	s32 coeff_cnt_max;
	s32 non_zero_cnt;
	/* _source parameter */
	s32 src_prm;
	/* _qp sum counter */
	s32 qp_sum;
	u32 slice_type_cur;
	u32 slice_type_prev;
	/* _pic coded information */
	enum true_e frame_coded;
	/* _pic header qp when fixed */
	s32 fixed_qp;
	/* _pic header qp of current voded picture */
	s32 qp_hdr;
	/* _pic header minimum qp, user set */
	s32 qp_min;
	/* _pic header maximum qp, user set */
	s32 qp_max;
	/* _pic header qp of previous coded picture */
	s32 qp_hdr_prev;
	/* _quantization parameter of last coded mb */
	s32 qp_last_coded;
	/* _target quantrization parameter */
	s32 qp_target;
	u32 est_time_inc;
	s32 out_rate_num;
	s32 out_rate_denom;
	s32 g_delay_sum;
	s32 g_initial_delay;
	s32 g_initial_doffs;
	struct h264_qp_ctrl_s qp_ctrl;
	struct h264_virtual_buffer_s virtual_buffer;
	struct sei_s sei;
	s32 g_buffer_min, g_buffer_max;
	/* new rate control */
	/* data for R-Q model */
	struct lin_reg_s lin_reg;
	struct lin_reg_s overhead;
	/* rate prediction error (bits) */
	struct lin_reg_s r_error;
	s32 target_pic_size;
	s32 sad;
	s32 frame_bit_cnt;
	/* for gop rate control */
	s32 gop_qp_sum;
	s32 gop_qp_div;
	u32 frame_cnt;
	s32 gop_len;
	enum true_e roi_rc;
	s32 roi_qp_hdr;
	s32 roi_qp_delta;
	s32 roi_start;
	s32 roi_length;
	s32 intra_qp_delta;
	u32 fixed_intra_qp;
	/* QP delta for MAD macroblock QP adjustment */
	s32 mb_qp_adjustment;

	/*add for rk30 new ratecontrol*/
	/* data for intra frames */
	struct lin_reg_s intra;
	/* prediction error for intra frames */
	struct lin_reg_s intra_error;
	/* data for GOP */
	struct lin_reg_s gop;

	/* current GOP bit count so far */
	s32 gop_bit_cnt;
	/* previous GOP average bit count */
	s32 gop_avg_bit_cnt;

	/* bitrate window which tries to match target */
	s32 window_len;
	/* distance between two previous I-frames */
	s32 intra_interval;
	s32 intra_interval_ctr;
};

/*----------------------------------------------------------------------------
    Function prototypes
-----------------------------------------------------------------------------*/
enum bool_e _h264_init_rc(struct h264_rate_control_s *rc);
void _h264_before_pic_rc(struct h264_rate_control_s *rc, u32 time_inc,
	u32 slice_type);
s32 _h264_after_pic_rc(struct h264_rate_control_s *rc, u32 non_zero_cnt,
	u32 byte_cnt, u32 qp_sum);
u32 _h264_filler_rc(struct h264_rate_control_s *rc, u32 frame_cnt);
s32 _h264_calculate(s32 a, s32 b, s32 c);

enum bool_e _h264_init_rc_new(struct h264_rate_control_s *rc);
void _h264_before_pic_rc_new(struct h264_rate_control_s *rc, u32 time_inc,
			    u32 slice_type);
s32 _h264_after_pic_rc_new(struct h264_rate_control_s *rc, u32 non_zero_cnt,
			  u32 byte_cnt, u32 qp_sum);
#endif				/* H264_RATE_CONTROL_H */
