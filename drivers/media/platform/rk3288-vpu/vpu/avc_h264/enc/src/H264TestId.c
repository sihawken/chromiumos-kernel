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
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "../include/H264TestId.h"

/*#include <stdio.h>
#include <stdlib.h>*/

/*----------------------------------------------------------------------------
    2. _external compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. _module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. _local function prototypes
-----------------------------------------------------------------------------*/
static void _h264_frame_quantization_test(struct h264_instance_s *inst);
static void _h264_slice_test(struct h264_instance_s *inst);
static void _h264_stream_buffer_limit_test(struct h264_instance_s *inst);
static void _h264_mb_quantization_test(struct h264_instance_s *inst);
static void _h264_filter_test(struct h264_instance_s *inst);
static void _h264_user_data_test(struct h264_instance_s *inst);
static void _h264_intra16_favor_test(struct h264_instance_s *inst);
static void _h264_inter_favor_test(struct h264_instance_s *inst);
static void _h264_cropping_test(struct h264_instance_s *inst);
static void _h264_disable_qpme(struct h264_instance_s *inst);
static void _h264_disable_rice(struct h264_instance_s *inst);
static void _h264_rgb_input_mask_test(struct h264_instance_s *inst);
static void _h264_mad_test(struct h264_instance_s *inst);

/*----------------------------------------------------------------------------
-
-    testID defines a test configuration for the encoder. if the encoder
-    control
-    software is compiled with INTERNAL_TEST flag the test ID will force the
-    encoder operation according to the test vector.
-
-    _testID  _description
-    0       _no action, normal encoder operation
-    1       _frame quantization test, adjust qp for every frame, qp = 0..51
-    2       _slice test, adjust slice amount for each frame
-    4       _stream buffer limit test, limit=500 (4kB) for first frame
-    6       _checkpoint quantization test.
-            _checkpoints with minimum and maximum values. _gradual increase of
-            checkpoint values.
-    7       _filter test, set disable_deblocking and filter_offsets A and B
-    12      _user data test
-    15      _intra16_favor test, set to maximum value
-    16      _cropping test, set cropping values for every frame
-    17      _disable quarter pixel motion search
-    18      _disable RICE
-    19      RGB input mask test, set all values
-    20      MAD test, test all MAD QP change values
-    21      _inter_favor test, set to maximum value
-
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
-
-    H264_configure_test_before_stream
-
-    function configures the encoder instance before starting stream encoding
-
-----------------------------------------------------------------------------*/
void _h264_configure_test_before_stream(struct h264_instance_s *inst)
{
	ASSERT(inst);

	switch (inst->test_id) {
	default:
		break;
	}
}

/*----------------------------------------------------------------------------
-
-    H264_configure_test_before_frame
-
-    function configures the encoder instance before starting frame encoding
-
-----------------------------------------------------------------------------*/
void _h264_configure_test_before_frame(struct h264_instance_s *inst)
{
	ASSERT(inst);

	switch (inst->test_id) {
	case 1:
		_h264_frame_quantization_test(inst);
		break;
	case 2:
		_h264_slice_test(inst);
		break;
	case 4:
		_h264_stream_buffer_limit_test(inst);
		break;
	case 6:
		_h264_mb_quantization_test(inst);
		break;
	case 7:
		_h264_filter_test(inst);
		break;
	case 12:
		_h264_user_data_test(inst);
		break;
	case 15:
		_h264_intra16_favor_test(inst);
		break;
	case 16:
		_h264_cropping_test(inst);
		break;
	case 17:
		_h264_disable_qpme(inst);
		break;
	case 18:
		_h264_disable_rice(inst);
		break;
	case 19:
		_h264_rgb_input_mask_test(inst);
		break;
	case 20:
		_h264_mad_test(inst);
		break;
	case 21:
		_h264_inter_favor_test(inst);
		break;
	default:
		break;
	}
}

/*----------------------------------------------------------------------------
  H264_quantization_test
-----------------------------------------------------------------------------*/
void _h264_frame_quantization_test(struct h264_instance_s *inst)
{
	s32 vop_num = inst->frame_cnt;

	/* _inter frame qp start zero */
	inst->rate_control.qp_hdr = MIN(51, MAX(0, (vop_num - 1) % 52));

	VPU_DRV_PRT(4, "H264_frame_quant_test# qp_hdr %d\n",
		    inst->rate_control.qp_hdr);
}

/*----------------------------------------------------------------------------
  H264_slice_test
-----------------------------------------------------------------------------*/
void _h264_slice_test(struct h264_instance_s *inst)
{
	s32 vop_num = inst->frame_cnt;

	inst->slice.slice_size =
	    (inst->mb_per_row * vop_num) % inst->mb_per_frame;

	VPU_DRV_DBG("slice_size %d\n", inst->slice.slice_size);
}

/*----------------------------------------------------------------------------
  H264_stream_buffer_limit_test
-----------------------------------------------------------------------------*/
void _h264_stream_buffer_limit_test(struct h264_instance_s *inst)
{
	static u32 first_frame = 1;

	if (!first_frame)
		return;

	first_frame = 0;
	inst->asic.regs.output_strm_size = 4000;

	VPU_DRV_DBG("stream_buffer_limit %d bytes\n",
		    inst->asic.regs.output_strm_size);
}

/*----------------------------------------------------------------------------
  H264_quantization_test
  NOTE: ASIC resolution for word_cnt_target and word_error is value/4
-----------------------------------------------------------------------------*/
void _h264_mb_quantization_test(struct h264_instance_s *inst)
{
	s32 vop_num = inst->frame_cnt;
	struct h264_qp_ctrl_s *qc = &inst->rate_control.qp_ctrl;
	struct h264_rate_control_s *rc = &inst->rate_control;

	s32 tmp, i;
	s32 bit_cnt = 0xffff / 200;

	rc->qp_min = MIN(51, vop_num / 4);
	rc->qp_max = MAX(0, 51 - vop_num / 4);

	rc->qp_last_coded = 26;
	rc->qp_target = 26;
	rc->qp_hdr = 26;

	for (i = 0; i < CHECK_POINTS_MAX; i++) {
		if (vop_num < 2)
			tmp = 1;
		else if (vop_num < 4)
			tmp = 0xffff;
		else
			tmp = (vop_num * bit_cnt) / 4;
		qc->word_cnt_target[i] = MIN(0xffff, tmp);
	}

	VPU_DRV_DBG("H264_mb_quant_test# word_cnt_target[] %d\n",
		    qc->word_cnt_target[0]);

	for (i = 0; i < CTRL_LEVELS; i++) {
		if (vop_num < 2)
			tmp = -0x8000;
		else if (vop_num < 4)
			tmp = 0x7fff;
		else
			tmp =
			    (-bit_cnt / 2 * vop_num +
			     vop_num * i * bit_cnt / 5) / 4;
		qc->word_error[i] = MIN(0x7fff, MAX(-0x8000, tmp));

		tmp = -8 + i * 3;
		if ((vop_num & 4) == 0)
			tmp = -tmp;
		qc->qp_change[i] = MIN(0x7, MAX(-0x8, tmp));

		VPU_DRV_DBG("word_error[%d] %d qp_change[%d] %d\n",
			    i, qc->word_error[i], i, qc->qp_change[i]);
	}
}

/*----------------------------------------------------------------------------
  H264_filter_test
-----------------------------------------------------------------------------*/
void _h264_filter_test(struct h264_instance_s *inst)
{
	s32 vop_num = inst->frame_cnt;
	struct slice_s *slice = &inst->slice;

	slice->disable_deblocking = (vop_num / 2) % 3;
	if (vop_num == 0) {
		slice->filter_offset_a = -12;
		slice->filter_offset_b = 12;
	} else if (vop_num < 77) {
		if (vop_num % 6 == 0) {
			slice->filter_offset_a += 2;
			slice->filter_offset_b -= 2;
		}
	} else if (vop_num == 78) {
		slice->filter_offset_a = -12;
		slice->filter_offset_b = -12;
	} else if (vop_num < 155) {
		if (vop_num % 6 == 0) {
			slice->filter_offset_a += 2;
			slice->filter_offset_b += 2;
		}
	}

	VPU_DRV_DBG("disable_deblock=%d, filter_offA=%i filter_offB=%i\n",
		    slice->disable_deblocking, slice->filter_offset_a,
		    slice->filter_offset_b);
}

/*----------------------------------------------------------------------------
  H264_user_data_test
-----------------------------------------------------------------------------*/
void _h264_user_data_test(struct h264_instance_s *inst)
{
	static u8 *user_data_buf;
	s32 user_data_length = (16 + inst->frame_cnt * 11) % 2048;
	s32 i;

	/* allocate a buffer for user data, encoder reads data from this buffer
	 * and writes it to the stream. _this is never freed. */

	if (!user_data_buf)
		return;

	for (i = 0; i < user_data_length; i++)
		/* _fill user data buffer with ASCII symbols from 48 to 125 */
		user_data_buf[i] = 48 + i % 78;

	/* _enable user data insertion */
	inst->rate_control.sei.user_data_enabled = ENCHW_YES;
	inst->rate_control.sei.p_user_data = user_data_buf;
	inst->rate_control.sei.user_data_size = user_data_length;

	VPU_DRV_PRT(4, "H264_user_data_test# user_data_size %d\n",
		    user_data_length);
}

/*----------------------------------------------------------------------------
  H264_intra16_favor_test
-----------------------------------------------------------------------------*/
void _h264_intra16_favor_test(struct h264_instance_s *inst)
{
	/* _force intra16 favor to maximum value */
	inst->asic.regs.intra16_favor = 65535;

	VPU_DRV_PRT(4, "H264_intra16_favor_test# intra16_favor %d\n",
		    inst->asic.regs.intra16_favor);
}

/*----------------------------------------------------------------------------
  H264_inter_favor_test
-----------------------------------------------------------------------------*/
void _h264_inter_favor_test(struct h264_instance_s *inst)
{
	/* _force combinations of inter favor and skip penalty values */
	if ((inst->frame_cnt % 3) == 0) {
		inst->asic.regs.skip_penalty = 1;	/* default value */
		inst->asic.regs.inter_favor = 65535;
	} else if ((inst->frame_cnt % 3) == 1) {
		inst->asic.regs.skip_penalty = 0;
		inst->asic.regs.inter_favor = 65535;
	} else {
		inst->asic.regs.skip_penalty = 0;
		inst->asic.regs.inter_favor = 0;	/* default value */
	}

	VPU_DRV_PRT(4, "inter_favor %d skip_penalty %d\n",
		    inst->asic.regs.inter_favor, inst->asic.regs.skip_penalty);
}

/*----------------------------------------------------------------------------
  H264_cropping_test
-----------------------------------------------------------------------------*/
void _h264_cropping_test(struct h264_instance_s *inst)
{
	inst->pre_process.hor_offset_src = inst->frame_cnt % 8;
	inst->pre_process.ver_offset_src = inst->frame_cnt / 2;

	VPU_DRV_DBG("hor_offset_src %d  ver_offset_src %d\n",
		    inst->pre_process.hor_offset_src,
		    inst->pre_process.ver_offset_src);
}

/*----------------------------------------------------------------------------
  H264_disableQPME
-----------------------------------------------------------------------------*/
void _h264_disable_qpme(struct h264_instance_s *inst)
{
	inst->asic.regs.disable_quarter_pixel_mv = 1;

	VPU_DRV_PRT(4, "1/4 pixel motion search disabled\n");
}

/*----------------------------------------------------------------------------
  H264_disableRICE
-----------------------------------------------------------------------------*/
void _h264_disable_rice(struct h264_instance_s *inst)
{
	inst->asic.regs.rice_enable = 0;

	VPU_DRV_PRT(4, "H264_disableRICE# RICE disabled\n");
}

/*----------------------------------------------------------------------------
  H264_rgb_input_mask_test
-----------------------------------------------------------------------------*/
void _h264_rgb_input_mask_test(struct h264_instance_s *inst)
{
	u32 frame_num = (u32) inst->frame_cnt;
	static u32 r_msb;
	static u32 g_msb;
	static u32 b_msb;
	static u32 ls_mask;	/* lowest possible mask position */
	static u32 ms_mask;	/* highest possible mask position */

	/* _first frame normal
	 * 1..29 step r_mask_msb values
	 * 30..58 step g_mask_msb values
	 * 59..87 step b_mask_msb values */
	if (frame_num == 0) {
		r_msb = inst->asic.regs.r_mask_msb;
		g_msb = inst->asic.regs.g_mask_msb;
		b_msb = inst->asic.regs.b_mask_msb;
		ls_mask = MIN(r_msb, g_msb);
		ls_mask = MIN(b_msb, ls_mask);
		ms_mask = MAX(r_msb, g_msb);
		ms_mask = MAX(b_msb, ms_mask);
		if (ms_mask < 16)
			/* 16bit RGB, 13 mask positions: 3..15  */
			ms_mask = 15 - 2;
		else
			/* 32bit RGB, 29 mask positions: 3..31 */
			ms_mask = 31 - 2;
	} else if (frame_num <= ms_mask) {
		inst->asic.regs.r_mask_msb = MAX(frame_num + 2, ls_mask);
		inst->asic.regs.g_mask_msb = g_msb;
		inst->asic.regs.b_mask_msb = b_msb;
	} else if (frame_num <= ms_mask * 2) {
		inst->asic.regs.r_mask_msb = r_msb;
		inst->asic.regs.g_mask_msb =
		    MAX(frame_num - ms_mask + 2, ls_mask);
		if (inst->asic.regs.input_image_format == 4)
			/* RGB 565 special case */
			inst->asic.regs.g_mask_msb =
			    MAX(frame_num - ms_mask + 2, ls_mask + 1);
		inst->asic.regs.b_mask_msb = b_msb;
	} else if (frame_num <= ms_mask * 3) {
		inst->asic.regs.r_mask_msb = r_msb;
		inst->asic.regs.g_mask_msb = g_msb;
		inst->asic.regs.b_mask_msb =
		    MAX(frame_num - ms_mask * 2 + 2, ls_mask);
	} else {
		inst->asic.regs.r_mask_msb = r_msb;
		inst->asic.regs.g_mask_msb = g_msb;
		inst->asic.regs.b_mask_msb = b_msb;
	}

	VPU_DRV_PRT(4, "H264_rgb_input_mask_test#  %d %d %d\n",
		    inst->asic.regs.r_mask_msb, inst->asic.regs.g_mask_msb,
		    inst->asic.regs.b_mask_msb);
}

/*----------------------------------------------------------------------------
  H264_mad_test
-----------------------------------------------------------------------------*/
void _h264_mad_test(struct h264_instance_s *inst)
{
	u32 frame_num = (u32) inst->frame_cnt;

	/* _all values in range [-8,7] */
	inst->rate_control.mb_qp_adjustment = -8 + (frame_num % 16);
	/* _step 256, range [0,63*256] */
	inst->mad.threshold = 256 * ((frame_num + 1) % 64);

	VPU_DRV_PRT(4, "H264_mad_test#  %d %d\n",
		    inst->asic.regs.mad_threshold,
		    inst->asic.regs.mad_qp_delta);
}

