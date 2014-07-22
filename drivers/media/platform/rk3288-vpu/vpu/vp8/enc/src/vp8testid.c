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
#include "../include/vp8testid.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. Local function prototypes
-----------------------------------------------------------------------------*/
static void _vp8_frame_quantization_test(struct vp8_instance_s *inst);
static void _vp8_stream_buffer_limit_test(struct vp8_instance_s *inst);
static void _vp8_filter_test(struct vp8_instance_s *inst);
static void _vp8_filter_delta_test(struct vp8_instance_s *inst);
static void _vp8_filter_delta_disable(struct vp8_instance_s *inst);
static void _vp8_segment_test(struct vp8_instance_s *inst);
static void _vp8_segment_map_test(struct vp8_instance_s *inst);
static void _vp8_ref_frame_test(struct vp8_instance_s *inst);
static void _vp8_intra16_favor_test(struct vp8_instance_s *inst);
static void _vp8_inter_favor_test(struct vp8_instance_s *inst);
static void _vp8_cropping_test(struct vp8_instance_s *inst);
static void _vp8_rgb_input_mask_test(struct vp8_instance_s *inst);
static void _vp8_mv_test(struct vp8_instance_s *inst);
static void _vp8DMV_penalty_test(struct vp8_instance_s *inst);
static void _vp8_max_overfill_mv(struct vp8_instance_s *inst);
static void _vp8_roi_test(struct vp8_instance_s *inst);
static void _vp8_intra_area_test(struct vp8_instance_s *inst);
static void _vp8_cir_test(struct vp8_instance_s *inst);

/*------------------------------------------------------------------------------

    testID defines a test configuration for the encoder. if the encoder control
    software is compiled with INTERNAL_TEST flag the test ID will force the
    encoder operation according to the test vector.

    testID  _description
    0       _no action, normal encoder operation
    1       _frame quantization test, adjust qp for every frame, qp = 0..127
    4       _stream buffer limit test, test limit on all partitions
    5       _filter delta disable
    6       _filter delta test, set filter delta values
    7       _filter test, set disable_deblocking and filter_offsets A and B
    8       _segment test, set segment map and update, segment qps and filters
    9       _reference frame test, all combinations of reference and refresh.
    10      _segment map test
    15      _intra16_favor test, set to maximum value
    16      _cropping test, set cropping values for every frame
    19      RGB input mask test, set all values
    21      _inter_favor test, set to maximum value
    22      MV test, set cropping offsets so that max M_vs are tested
    23      DMV penalty test, set to minimum/maximum values
    24      _max overfill MV
    26      ROI test
    27      _intra area test
    28      CIR test

-----------------------------------------------------------------------------*/

/*------------------------------------------------------------------------------

    _vp8_configure_test_before_frame

    _function configures the encoder instance before starting frame encoding

-----------------------------------------------------------------------------*/
void _vp8_configure_test_before_frame(struct vp8_instance_s *inst)
{
	ASSERT(inst);

	switch (inst->test_id) {
	case 1:
		_vp8_frame_quantization_test(inst);
		break;
	case 4:
		_vp8_stream_buffer_limit_test(inst);
		break;
	case 5:
		_vp8_filter_delta_disable(inst);
		break;
	case 6:
		_vp8_filter_delta_test(inst);
		break;
	case 7:
		_vp8_filter_test(inst);
		break;
	case 8:
		_vp8_segment_test(inst);
		break;
	case 9:
		_vp8_ref_frame_test(inst);
		break;
	case 10:
		_vp8_segment_map_test(inst);
		break;
	case 15:
		_vp8_intra16_favor_test(inst);
		break;
	case 16:
		_vp8_cropping_test(inst);
		break;
	case 19:
		_vp8_rgb_input_mask_test(inst);
		break;
	case 21:
		_vp8_inter_favor_test(inst);
		break;
	case 22:
		_vp8_mv_test(inst);
		break;
	case 23:
		_vp8DMV_penalty_test(inst);
		break;
	case 24:
		_vp8_max_overfill_mv(inst);
		break;
	case 26:
		_vp8_roi_test(inst);
		break;
	case 27:
		_vp8_intra_area_test(inst);
		break;
	case 28:
		_vp8_cir_test(inst);
		break;
	default:
		break;
	}
}

/*------------------------------------------------------------------------------
  _vp8_quantization_test
-----------------------------------------------------------------------------*/
void _vp8_frame_quantization_test(struct vp8_instance_s *inst)
{
	s32 vop_num = inst->frame_cnt;
	struct pps *pps = inst->ppss.pps;

	/* inter frame qp start zero */
	inst->rate_control.qp_hdr =
	    MIN(127, MAX(0, (vop_num - 1) % 128));
	pps->qp_sgm[0] = inst->rate_control.qp_hdr;

	VPU_DRV_DBG("_vp8_frame_quant_test# qp_hdr %d\n",
		    inst->rate_control.qp_hdr);
}

/*------------------------------------------------------------------------------
  _vp8_stream_buffer_limit_test
-----------------------------------------------------------------------------*/
void _vp8_stream_buffer_limit_test(struct vp8_instance_s *inst)
{
	/* inst->frame_cnt doesn't increase for discarded frames. */
	static u32 frame_cnt;

	/* limits customized for case 3801 so that first frame will overflow
	 * only first partition, second frame only second partition etc. */
	inst->asic.regs.output_strm_size = 80;
	if (frame_cnt >= 1)
		inst->asic.regs.output_strm_size += 1500;
	if (frame_cnt >= 3)
		inst->asic.regs.output_strm_size = frame_cnt * 1000;
	inst->pre_process.ver_offset_src = (frame_cnt / 2) * 16;
	if (_vp8__enc_pre_process_check(&inst->pre_process) == ENCHW_NOK)
		inst->pre_process.ver_offset_src = 0;
	frame_cnt++;

	VPU_DRV_DBG
	    ("stream_buffer_limit %d bytes, Y-offset %d\n",
	     inst->asic.regs.output_strm_size,
	     inst->pre_process.ver_offset_src);
}

/*------------------------------------------------------------------------------
  _vp8_filter_test
-----------------------------------------------------------------------------*/
void _vp8_filter_test(struct vp8_instance_s *inst)
{
	s32 vop_num = inst->frame_cnt;
	struct sps *sps = &inst->sps;

	sps->filter_type = (vop_num / 2) % 2;
	sps->filter_level = (vop_num / 2) % 64;
	sps->filter_sharpness = vop_num % 8;

	VPU_DRV_DBG
	    ("filter_type = %d filter_level = %i filter_sharpnesss = %i\n",
	     sps->filter_type, sps->filter_level, sps->filter_sharpness);
}

/*------------------------------------------------------------------------------
  _vp8_filter_delta_test
-----------------------------------------------------------------------------*/
void _vp8_filter_delta_test(struct vp8_instance_s *inst)
{
	s32 frame = inst->frame_cnt;
	struct sps *sps = &inst->sps;
	s32 i;

	sps->filter_delta_enable = 2;/* special meaning, test ID set deltas */

	if (frame & 1)
		frame = -frame;

	for (i = 0; i < 4; i++) {
		sps->ref_delta[i] = CLIP3((frame + i) % 64, -0x3f, 0x3f);
		sps->mode_delta[i] = CLIP3((2 * frame + i) % 64, -0x3f, 0x3f);
	}

	VPU_DRV_DBG
	    ("ref_delta = %d,%d,%d,%d  mode_delta = %d,%d,%d,%d\n",
	     sps->ref_delta[0], sps->ref_delta[1], sps->ref_delta[2],
	     sps->ref_delta[3], sps->mode_delta[0], sps->mode_delta[1],
	     sps->mode_delta[2], sps->mode_delta[3]);
}

/*------------------------------------------------------------------------------
  _vp8_filter_delta_disable
-----------------------------------------------------------------------------*/
void _vp8_filter_delta_disable(struct vp8_instance_s *inst)
{
	struct sps *sps = &inst->sps;

	sps->filter_delta_enable = 0;

	VPU_DRV_DBG("_vp8_filter_delta_disable#\n");
}

/*------------------------------------------------------------------------------
  _vp8_segment_test
-----------------------------------------------------------------------------*/
void _vp8_segment_test(struct vp8_instance_s *inst)
{
	u32 frame = (u32) inst->frame_cnt;
	u32 *map = inst->asic.segment_map.vir_addr;
	struct sps *sps = &inst->sps;
	struct pps *pps = inst->ppss.pps;
	/* rounded upwards to 8 */
	u32 mb_per_frame = (inst->mb_per_frame + 7) / 8 * 8;
	s32 i, j;
	u32 mask;

	pps->segment_enabled = 1;
	pps->sgm.map_modified = ((frame % 2) == 0);
	if (pps->sgm.map_modified) {
		if (frame < 2) {
			for (i = 0; i < mb_per_frame / 8 / 4; i++) {
				map[i * 4 + 0] = 0x00000000;
				map[i * 4 + 1] = 0x11111111;
				map[i * 4 + 2] = 0x22222222;
				map[i * 4 + 3] = 0x33333333;
			}
		} else {
			for (i = 0; i < mb_per_frame / 8; i++) {
				mask = 0;
				for (j = 0; j < 8; j++)
					mask |=
					    ((j + (frame - 2) / 2 +
					      j * frame / 3) % 4) << (28 -
								      j * 4);
				map[i] = mask;
			}
		}
		vpu_mem_clean(&inst->asic.segment_map);
	}

	/* _disable auto setting so that it won't overwrite this. */
	sps->auto_filter_level = 0;
	for (i = 0; i < 4; i++) {
		pps->qp_sgm[i] = (64 + i + frame / 2 + frame * i) % 128;
		pps->level_sgm[i] = (32 + i + frame / 2 + frame * i) % 64;
	}
	inst->rate_control.qp_hdr = pps->qp_sgm[0];
	sps->filter_level = pps->level_sgm[0];

	VPU_DRV_DBG
	    ("enable=%d update=%d map=0x%08x%08x%08x%08x\n",
	     pps->segment_enabled, pps->sgm.map_modified, map[0], map[1],
	     map[2], map[3]);
	VPU_DRV_DBG("qp=%d,%d,%d,%d level=%d,%d,%d,%d\n",
		    pps->qp_sgm[0], pps->qp_sgm[1], pps->qp_sgm[2],
		    pps->qp_sgm[3], pps->level_sgm[0], pps->level_sgm[1],
		    pps->level_sgm[2], pps->level_sgm[3]);
}

/*------------------------------------------------------------------------------
  _vp8_segment_map_test
-----------------------------------------------------------------------------*/
void _vp8_segment_map_test(struct vp8_instance_s *inst)
{
	u32 frame = (u32) inst->frame_cnt;
	u32 *map = inst->asic.segment_map.vir_addr;
	struct sps *sps = &inst->sps;
	struct pps *pps = inst->ppss.pps;
	/* rounded upwards to 8 */
	u32 mb_per_frame = (inst->mb_per_frame + 7) / 8 * 8;
	s32 i, j;
	u32 mask;

	pps->segment_enabled = 1;
	pps->sgm.map_modified = 1;
	for (i = 0; i < mb_per_frame / 8; i++) {
		mask = 0;
		for (j = 0; j < 8; j++)
			mask |= ((j + frame) % 4) << (28 - j * 4);
		map[i] = mask;
	}

	sps->auto_filter_level = 1;
	for (i = 0; i < 4; i++)
		pps->qp_sgm[i] = (64 + i * frame) % 128;
	inst->rate_control.qp_hdr = pps->qp_sgm[0];

	VPU_DRV_DBG
	    ("enable=%d update=%d map=0x%08x%08x%08x%08x\n",
	     pps->segment_enabled, pps->sgm.map_modified, map[0], map[1],
	     map[2], map[3]);
	VPU_DRV_DBG("_vp8_segment_map_test# qp=%d,%d,%d,%d level=%d,%d,%d,%d\n",
		    pps->qp_sgm[0], pps->qp_sgm[1], pps->qp_sgm[2],
		    pps->qp_sgm[3], pps->level_sgm[0], pps->level_sgm[1],
		    pps->level_sgm[2], pps->level_sgm[3]);
}

/*------------------------------------------------------------------------------
  _vp8_ref_frame_test
-----------------------------------------------------------------------------*/
void _vp8_ref_frame_test(struct vp8_instance_s *inst)
{
	s32 pic = inst->frame_cnt;
	struct pic_buffer *pic_buffer = &inst->pic_buffer;

	/* _only adjust for p-frames */
	if (pic_buffer->cur_pic->p_frame) {
		pic_buffer->cur_pic->ipf = pic & 0x1 ? 1 : 0;
		pic_buffer->cur_pic->grf = pic & 0x2 ? 1 : 0;
		pic_buffer->cur_pic->arf = pic & 0x4 ? 1 : 0;
		pic_buffer->ref_pic_list[0].search = pic & 0x8 ? 1 : 0;
		pic_buffer->ref_pic_list[1].search = pic & 0x10 ? 1 : 0;
		pic_buffer->ref_pic_list[2].search = pic & 0x20 ? 1 : 0;
	}

	VPU_DRV_DBG("_vp8_ref_frame_test#\n");
}

/*------------------------------------------------------------------------------
  _vp8_intra16_favor_test
-----------------------------------------------------------------------------*/
void _vp8_intra16_favor_test(struct vp8_instance_s *inst)
{
	/* _force intra16 favor to maximum value */
	inst->asic.regs.intra16_favor = 65535;

	VPU_DRV_DBG("_vp8_intra16_favor_test# intra16_favor %d\n",
		    inst->asic.regs.intra16_favor);
}

/*------------------------------------------------------------------------------
  _vp8_inter_favor_test
-----------------------------------------------------------------------------*/
void _vp8_inter_favor_test(struct vp8_instance_s *inst)
{
	/* force combinations of inter favor and skip penalty values */

	if ((inst->frame_cnt % 3) == 0) {
		inst->asic.regs.skip_penalty = ASIC_PENALTY_UNDEFINED;
		inst->asic.regs.inter_favor = 0x7FFF;
	} else if ((inst->frame_cnt % 3) == 1) {
		inst->asic.regs.skip_penalty = 0;
		inst->asic.regs.inter_favor = 0x7FFF;
	} else {
		inst->asic.regs.skip_penalty = 0;
		inst->asic.regs.inter_favor = ASIC_PENALTY_UNDEFINED;
	}

	VPU_DRV_DBG("_vp8_inter_favor_test# inter_favor %d skip_penalty %d\n",
		    inst->asic.regs.inter_favor, inst->asic.regs.skip_penalty);
}

/*------------------------------------------------------------------------------
  _vp8_cropping_test
-----------------------------------------------------------------------------*/
void _vp8_cropping_test(struct vp8_instance_s *inst)
{
	inst->pre_process.hor_offset_src = inst->frame_cnt % 8;
	if (_vp8__enc_pre_process_check(&inst->pre_process) == ENCHW_NOK)
		inst->pre_process.hor_offset_src = 0;
	inst->pre_process.ver_offset_src = inst->frame_cnt / 2;
	if (_vp8__enc_pre_process_check(&inst->pre_process) == ENCHW_NOK)
		inst->pre_process.ver_offset_src = 0;

	VPU_DRV_DBG
	    ("_vp8_cropping_test# hor_offset_src %d  ver_offset_src %d\n",
	     inst->pre_process.hor_offset_src,
	     inst->pre_process.ver_offset_src);
}

/*------------------------------------------------------------------------------
  _vp8_rgb_input_mask_test
-----------------------------------------------------------------------------*/
void _vp8_rgb_input_mask_test(struct vp8_instance_s *inst)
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

	VPU_DRV_DBG("_vp8_rgb_input_mask_test#  %d %d %d\n",
		    inst->asic.regs.r_mask_msb, inst->asic.regs.g_mask_msb,
		    inst->asic.regs.b_mask_msb);
}

/*------------------------------------------------------------------------------
  _vp8_mv_test
-----------------------------------------------------------------------------*/
void _vp8_mv_test(struct vp8_instance_s *inst)
{
	u32 frame = (u32) inst->frame_cnt;

	/* _set cropping offsets according to max MV length, decrement by frame
	 * x = 32, 160, 32, 159, 32, 158, ..
	 * y = 48, 80, 48, 79, 48, 78, .. */
	inst->pre_process.hor_offset_src =
	    32 + (frame % 2) * 128 - (frame % 2) * (frame / 2);
	if (_vp8__enc_pre_process_check(&inst->pre_process) == ENCHW_NOK)
		inst->pre_process.hor_offset_src = 0;
	inst->pre_process.ver_offset_src =
	    48 + (frame % 2) * 32 - (frame % 2) * (frame / 2);
	if (_vp8__enc_pre_process_check(&inst->pre_process) == ENCHW_NOK)
		inst->pre_process.ver_offset_src = 0;

	VPU_DRV_DBG("_vp8_mv_test# hor_offset_src %d  ver_offset_src %d\n",
		    inst->pre_process.hor_offset_src,
		    inst->pre_process.ver_offset_src);
}

/*------------------------------------------------------------------------------
  _vp8DMV_penalty_test
-----------------------------------------------------------------------------*/
void _vp8DMV_penalty_test(struct vp8_instance_s *inst)
{
	u32 frame = (u32) inst->frame_cnt;

	/* _set DMV penalty values to maximum and minimum */
	inst->asic.regs.diff_mv_penalty[0] =
	    frame % 2 ? 0x3FF - frame / 2 : frame / 2;
	inst->asic.regs.diff_mv_penalty[1] =
	    frame % 2 ? 0x3FF - frame / 2 : frame / 2;
	inst->asic.regs.diff_mv_penalty[2] =
	    frame % 2 ? 0x3FF - frame / 2 : frame / 2;

	VPU_DRV_DBG
	    ("penalty4p %d  penalty1p %d  penalty_qp %d\n",
	     inst->asic.regs.diff_mv_penalty[0],
	     inst->asic.regs.diff_mv_penalty[1],
	     inst->asic.regs.diff_mv_penalty[2]);
}

/*------------------------------------------------------------------------------
  _vp8_max_overfill_mv
-----------------------------------------------------------------------------*/
void _vp8_max_overfill_mv(struct vp8_instance_s *inst)
{
	u32 frame = (u32) inst->frame_cnt;

	/* _set cropping offsets according to max MV length.
	 * _in test cases the picture is selected so that this will
	 * cause maximum horizontal MV to point into overfilled area. */
	inst->pre_process.hor_offset_src = 32 + (frame % 2) * 128;
	if (_vp8__enc_pre_process_check(&inst->pre_process) == ENCHW_NOK)
		inst->pre_process.hor_offset_src = 0;

	inst->pre_process.ver_offset_src = 176;
	if (_vp8__enc_pre_process_check(&inst->pre_process) == ENCHW_NOK)
		inst->pre_process.ver_offset_src = 0;

	VPU_DRV_DBG
	    ("_vp8_max_overfill_mv# hor_offset_src %d  ver_offset_src %d\n",
	     inst->pre_process.hor_offset_src,
	     inst->pre_process.ver_offset_src);
}

/*------------------------------------------------------------------------------
  _vp8_roi_test
-----------------------------------------------------------------------------*/
void _vp8_roi_test(struct vp8_instance_s *inst)
{
	struct reg_values_s *regs = &inst->asic.regs;
	u32 frame = (u32) inst->frame_cnt;
	u32 mb_per_row = inst->mb_per_row;
	u32 mb_per_col = inst->mb_per_col;
	u32 frames = MIN(mb_per_row - 1, mb_per_col - 1);
	u32 loop = frames * 3;

	/* _loop after this many encoded frames */
	frame = frame % loop;

	regs->roi1_delta_qp = (frame % 50) + 1;
	regs->roi2_delta_qp = 50 - (frame % 50);

	/* _set two ROI areas according to frame dimensions. */
	if (frame < frames) {
		/* ROI1 in top-left corner, ROI2 in bottom-right corner */
		regs->roi1_left = 0;
		regs->roi1_top = 0;
		regs->roi1_right = frame;
		regs->roi1_bottom = frame;
		regs->roi2_left = mb_per_row - 1 - frame;
		regs->roi2_top = mb_per_col - 1 - frame;
		regs->roi2_right = mb_per_row - 1;
		regs->roi2_bottom = mb_per_col - 1;
	} else if (frame < frames * 2) {
		/* ROI1 gets smaller towards top-right corner,
		 * ROI2 towards bottom-left corner */
		frame -= frames;
		regs->roi1_left = frame + 1;
		regs->roi1_top = 0;
		regs->roi1_right = mb_per_row - 1;
		regs->roi1_bottom = mb_per_col - 2 - frame;
		regs->roi2_left = 0;
		regs->roi2_top = frame + 1;
		regs->roi2_right = mb_per_row - 2 - frame;
		regs->roi2_bottom = mb_per_col - 1;
	} else if (frame < frames * 3) {
		/* 1x1/2x2 RO_is moving diagonal across frame */
		frame -= frames * 2;
		regs->roi1_left = frame - frame % 2;
		regs->roi1_right = frame;
		regs->roi1_top = frame - frame % 2;
		regs->roi1_bottom = frame;
		regs->roi2_left = frame - frame % 2;
		regs->roi2_right = frame;
		regs->roi2_top = mb_per_col - 1 - frame;
		regs->roi2_bottom = mb_per_col - 1 - frame + frame % 2;
	}

	/* when ROI is updated we must inform that segment map has
	   been modified. */
	inst->ppss.pps->sgm.map_modified = 1;

	VPU_DRV_DBG
	    ("_vp8_roi_test# ROI1:%d x%dy%d-x%dy%d  ROI2:%d x%dy%d-x%dy%d\n",
	     regs->roi1_delta_qp, regs->roi1_left, regs->roi1_top,
	     regs->roi1_right, regs->roi1_bottom, regs->roi2_delta_qp,
	     regs->roi2_left, regs->roi2_top, regs->roi2_right,
	     regs->roi2_bottom);
}

void _vp8_intra_area_test(struct vp8_instance_s *inst)
{
	struct reg_values_s *regs = &inst->asic.regs;
	u32 frame = (u32)inst->frame_cnt;
	u32 mb_per_row = inst->mb_per_row;
	u32 mb_per_col = inst->mb_per_col;
	u32 frames = MIN(mb_per_row, mb_per_col);
	u32 loop = frames * 3;

	/* loop after this many encoded frames */
	frame = frame % loop;

	if (frame < frames) {
		/* intra area in top-left corner, gets bigger every frame */
		regs->intra_area_left = 0;
		regs->intra_area_top = 0;
		regs->intra_area_right = frame;
		regs->intra_area_bottom = frame;
	} else if (frame < frames * 2) {
		/* intra area gets smaller towards top-right corner */
		frame -= frames;
		regs->intra_area_left = frame;
		regs->intra_area_top = 0;
		regs->intra_area_right = mb_per_row - 1;
		regs->intra_area_bottom = mb_per_col - 1 - frame;
	} else if (frame < frames * 3) {
		/* 1x1/2x2 intra area moving diagonal across frame */
		frame -= frames * 2;
		regs->intra_area_left = frame - frame % 2;
		regs->intra_area_right = frame;
		regs->intra_area_top = frame - frame % 2;
		regs->intra_area_bottom = frame;
	}

	VPU_DRV_DBG("vp8_intra_area_test# x%dy%d-x%dy%d\n",
		    regs->intra_area_left, regs->intra_area_top,
		    regs->intra_area_right, regs->intra_area_bottom);
}

void _vp8_cir_test(struct vp8_instance_s *inst)
{
	struct reg_values_s *regs = &inst->asic.regs;
	u32 frame = (u32) inst->frame_cnt;
	u32 mb_per_row = inst->mb_per_row;
	u32 mb_per_frame = inst->mb_per_frame;
	u32 loop = inst->mb_per_frame + 6;

	/* _loop after this many encoded frames */
	frame = frame % loop;

	switch (frame) {
	case 0:
	case 1:
		regs->cir_start = 0;
		regs->cir_interval = 1;
		break;
	case 2:
		regs->cir_start = 0;
		regs->cir_interval = 2;
		break;
	case 3:
		regs->cir_start = 0;
		regs->cir_interval = 3;
		break;
	case 4:
		regs->cir_start = 0;
		regs->cir_interval = mb_per_row;
		break;
	case 5:
		regs->cir_start = 0;
		regs->cir_interval = mb_per_row + 1;
		break;
	case 6:
		regs->cir_start = 0;
		regs->cir_interval = mb_per_frame - 1;
		break;
	case 7:
		regs->cir_start = mb_per_frame - 1;
		regs->cir_interval = 1;
		break;
	default:
		regs->cir_start = frame - 7;
		regs->cir_interval = (mb_per_frame - frame) % (mb_per_row * 2);
		break;
	}

	VPU_DRV_DBG("_vp8_cir_test# start:%d interval:%d\n",
		    regs->cir_start, regs->cir_interval);
}
