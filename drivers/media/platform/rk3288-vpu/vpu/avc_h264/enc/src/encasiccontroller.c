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
--  Description : ASIC low level controller
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    Include headers
-----------------------------------------------------------------------------*/

#include "../include/enccommon.h"
#include "../include/encasiccontroller.h"
#include "../include/encpreprocess.h"
#include "../include/ewl.h"
#include "../include/H264CodeFrame.h"

/*----------------------------------------------------------------------------
    External compiler flags
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    Module defines
-----------------------------------------------------------------------------*/

#define _ENC_ASIC_FRAME_CONTINUE_ENABLE		0
#define GET_STABILIZATION_RESULTS_ENABLE	0

/* Mask fields */
#define mask_2b		((u32)0x00000003)
#define mask_3b		((u32)0x00000007)
#define mask_4b		((u32)0x0000000F)
#define mask_5b		((u32)0x0000001F)
#define mask_6b		((u32)0x0000003F)
#define mask_11b	((u32)0x000007FF)
#define mask_14b	((u32)0x00003FFF)
#define mask_16b	((u32)0x0000FFFF)

#define HSWREG(n)	((n)*4)

/* MPEG-4 motion estimation parameters */
static const s32 mpeg4_inter_favor[32] = { 0,
	0, 120, 140, 160, 200, 240, 280, 340, 400, 460, 520, 600, 680,
	760, 840, 920, 1000, 1080, 1160, 1240, 1320, 1400, 1480, 1560,
	1640, 1720, 1800, 1880, 1960, 2040, 2120
};

static const u32 mpeg4_diff_mv_penalty[32] = { 0,
	4, 5, 6, 7, 8, 9, 10, 11, 14, 17, 20, 23, 27, 31, 35, 38, 41,
	44, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59
};

/* H.264 motion estimation parameters */
static const u32 h264_prev_mode_favor[52] = {
	7, 7, 8, 8, 9, 9, 10, 10, 11, 12, 12, 13, 14, 15, 16, 17, 18,
	19, 20, 21, 22, 24, 25, 27, 29, 30, 32, 34, 36, 38, 41, 43, 46,
	49, 51, 55, 58, 61, 65, 69, 73, 78, 82, 87, 93, 98, 104, 110,
	117, 124, 132, 140
};

/*rk29*/
static const u32 h264_diff_mv_penalty[52] = {
	1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
	1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 6, 6, 7, 8, 9, 10,
	11, 13, 14, 16, 18, 20, 23, 25, 29, 32, 36, 40, 45, 51, 57, 64,
	72, 81, 91
};

/* sqrt(2^((qp-12)/3))*8 */
/*rk30*/
static const u32 h264_diff_mv_penalty_rk30[52] = {
	2, 2, 3, 3, 3, 4, 4, 4, 5, 6,
	6, 7, 8, 9, 10, 11, 13, 14, 16, 18,
	20, 23, 26, 29, 32, 36, 40, 45, 51, 57,
	64, 72, 81, 91, 102, 114, 128, 144, 161, 181,
	203, 228, 256, 287, 323, 362, 406, 456, 512, 575,
	645, 724
};

/* 31*sqrt(2^((qp-12)/3))/4 */
/*rk30*/
static const u32 h264_diff_mv_penalty4p_rk30[52] = {
	2, 2, 2, 3, 3, 3, 4, 4, 5, 5,
	6, 7, 8, 9, 10, 11, 12, 14, 16, 17,
	20, 22, 25, 28, 31, 35, 39, 44, 49, 55,
	62, 70, 78, 88, 98, 110, 124, 139, 156, 175,
	197, 221, 248, 278, 312, 351, 394, 442, 496, 557,
	625, 701
};

/* JPEG QUANT table order */
static const u32 qp_reorder_table[64] = {
	0, 8, 16, 24, 1, 9, 17, 25, 32, 40, 48, 56, 33, 41, 49, 57,
	2, 10, 18, 26, 3, 11, 19, 27, 34, 42, 50, 58, 35, 43, 51, 59,
	4, 12, 20, 28, 5, 13, 21, 29, 36, 44, 52, 60, 37, 45, 53, 61,
	6, 14, 22, 30, 7, 15, 23, 31, 38, 46, 54, 62, 39, 47, 55, 63
};

/*extern u32 h264_skip_sad_penalty_rk30[52];*/

static s32 _exp_golomb_signed(s32 val);

/*----------------------------------------------------------------------------
    local function prototypes
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
-   initialize empty structure with default values.
-----------------------------------------------------------------------------*/
s32 _enc_asic_controller_init(struct asic_data_s *asic)
{
	ASSERT(asic != NULL);

	/* _initialize default values from defined configuration */
	asic->regs.irq_disable = ENC8270_IRQ_DISABLE;

	asic->regs.asic_cfg_reg =
	    ((ENC8270_AXI_READ_ID & (255)) << 24) |
	    ((ENC8270_AXI_WRITE_ID & (255)) << 16) |
	    ((ENC8270_OUTPUT_SWAP_16 & (1)) << 15) |
	    ((ENC8270_BURST_LENGTH & (63)) << 8) |
	    ((ENC8270_BURST_INCR_TYPE_ENABLED & (1)) << 6) |
	    ((ENC8270_BURST_DATA_DISCARD_ENABLED & (1)) << 5) |
	    ((ENC8270_ASIC_CLOCK_GATING_ENABLED & (1)) << 4) |
	    ((ENC8270_OUTPUT_SWAP_32 & (1)) << 3) |
	    ((ENC8270_OUTPUT_SWAP_8 & (1)) << 1);

	/* _initialize default values */
	asic->regs.rounding_ctrl = 0;
	asic->regs.cp_distance_mbs = 0;
	asic->regs.rice_enable = 0;

	/* _user must set these */
	asic->regs.input_lum_base = 0;
	asic->regs.input_cb_base = 0;
	asic->regs.input_cr_base = 0;

	asic->internal_image_luma[0].vir_addr = NULL;
	asic->internal_image_chroma[0].vir_addr = NULL;
	asic->internal_image_luma[1].vir_addr = NULL;
	asic->internal_image_chroma[1].vir_addr = NULL;
	asic->cabac_ctx.vir_addr = NULL;
	asic->rice_read.vir_addr = NULL;
	asic->rice_write.vir_addr = NULL;

#ifdef ASIC_WAVE_TRACE_TRIGGER
	asic->regs.vop_count = 0;
#endif

	/* get ASIC ID value */
	asic->regs.asic_hw_id = _enc_asic_get_id(asic->ewl);

/* we do NOT reset hardware at this point because */
/* of the multi-instance support                  */

	return ENCHW_OK;
}

/*----------------------------------------------------------------------------
-
-    _enc_asic_set_quant_table
-
-    set new jpeg quantization table to be used by ASIC
-
-----------------------------------------------------------------------------*/
void _enc_asic_set_quant_table(struct asic_data_s *asic,
			       const u8 *lum_table, const u8 *ch_table)
{
	s32 i;

	ASSERT(lum_table);
	ASSERT(ch_table);

	for (i = 0; i < 64; i++)
		asic->regs.quant_table[i] = lum_table[qp_reorder_table[i]];
	for (i = 0; i < 64; i++)
		asic->regs.quant_table[64 + i] = ch_table[qp_reorder_table[i]];
}

/*----------------------------------------------------------------------------
-----------------------------------------------------------------------------*/
u32 _enc_asic_get_id(const void *ewl)
{
	return 0x82701110;
}

/*----------------------------------------------------------------------------
-    when the frame is successfully encoded the internal image is recycled
-    so that during the next frame the current internal image is read and
-    the new reconstructed image is written two macroblock rows earlier.
-----------------------------------------------------------------------------*/
void _enc_asic_recycle_internal_image(struct reg_values_s *val)
{
	/* _the next encoded frame will use current reconstructed frame as */
	/* the reference */
	u32 tmp;

	tmp = val->internal_image_lum_base_w;
	val->internal_image_lum_base_w = val->internal_image_lum_base_r;
	val->internal_image_lum_base_r = tmp;

	tmp = val->internal_image_chr_base_w;
	val->internal_image_chr_base_w = val->internal_image_chr_base_r;
	val->internal_image_chr_base_r = tmp;

	tmp = val->rice_read_base;
	val->rice_read_base = val->rice_write_base;
	val->rice_write_base = tmp;
}

void _check_register_values(struct reg_values_s *val)
{
	u32 i;

	ASSERT(val->irq_disable <= 1);
	ASSERT(val->rlc_limit_space / 2 < (1 << 20));
	ASSERT(val->mbs_in_col <= 511);
	ASSERT(val->mbs_in_row <= 511);
	ASSERT(val->filter_disable <= 2);
	ASSERT(val->mad_threshold <= 63);
	ASSERT(val->mad_qp_delta >= -8 && val->mad_qp_delta <= 7);
	ASSERT(val->qp <= 51);
	ASSERT(val->constrained_intra_prediction <= 1);
	ASSERT(val->rounding_ctrl <= 1);
	ASSERT(val->frame_coding_type <= 1);
	ASSERT(val->coding_type <= 3);
	/* max input for cropping */
	ASSERT(val->pixels_on_row >= 16 && val->pixels_on_row <= 8192);
	ASSERT(val->x_fill <= 3);
	ASSERT(val->y_fill <= 14 && ((val->y_fill & 0x01) == 0));
	ASSERT(val->slice_alpha_offset >= -6 && val->slice_alpha_offset <= 6);
	ASSERT(val->slice_beta_offset >= -6 && val->slice_beta_offset <= 6);
	ASSERT(val->chroma_qp_index_offset >= -12 &&
	       val->chroma_qp_index_offset <= 12);
	ASSERT(val->slice_size_mb_rows <= 127);
	ASSERT(val->input_image_format <= ASIC_INPUT_RGB101010);
	ASSERT(val->input_image_rotation <= 2);
	ASSERT(val->cp_distance_mbs >= 0 && val->cp_distance_mbs <= 2047);
	ASSERT(val->vp_mb_bits <= 15);
	ASSERT(val->vp_size <= 65535);

	if (val->coding_type != ASIC_JPEG && val->cp_target != NULL) {
		ASSERT(val->cp_target_results != NULL);

		for (i = 0; i < 10; i++)
			ASSERT(*val->cp_target < (1 << 16));

		ASSERT(val->target_error != NULL);

		for (i = 0; i < 7; i++)
			ASSERT((*val->target_error) >= -32768 &&
			       (*val->target_error) < 32768);

		ASSERT(val->delta_qp != NULL);

		for (i = 0; i < 7; i++)
			ASSERT((*val->delta_qp) >= -8 && (*val->delta_qp) < 8);
	}

	/*(void)val;*/
}

/*----------------------------------------------------------------------------
-    function name   : _enc_asic_frame_start
-    description     :
-    return type     : void
-    argument        : const void *ewl
-    argument        : reg_values_s *val
-----------------------------------------------------------------------------*/
void _enc_asic_frame_start(const void *ewl, struct reg_values_s *val)
{
	u32 inter_favor = 0, diff_mv_penalty = 0, prev_mode_favor = 0;
	u32 *h264_skip_sad_penalty_rk30 = h264_skip_sad_penalty_rk30_get();

	/* _set the interrupt interval in macroblock rows (JPEG) or
	 * in macroblocks (video) */
	if (val->coding_type != ASIC_JPEG) {
		switch (val->coding_type) {
		case ASIC_MPEG4:
		case ASIC_H263:
			inter_favor = mpeg4_inter_favor[val->qp];
			diff_mv_penalty = mpeg4_diff_mv_penalty[val->qp];
			break;
		case ASIC_H264:
			prev_mode_favor = h264_prev_mode_favor[val->qp];
			diff_mv_penalty = h264_diff_mv_penalty[val->qp];
			break;
		default:
			break;
		}
	}

	_check_register_values(val);

	memset(val->reg_mirror, 0, sizeof(val->reg_mirror));

	/* encoder interrupt */
	val->reg_mirror[1] = (val->irq_disable << 1);

	/* system configuration */
	if (val->input_image_format < ASIC_INPUT_RGB565)
		/* YUV input */
		val->reg_mirror[2] = val->asic_cfg_reg |
		    ((ENC8270_INPUT_SWAP_16_YUV & (1)) << 14) |
		    ((ENC8270_INPUT_SWAP_32_YUV & (1)) << 2) |
		    (ENC8270_INPUT_SWAP_8_YUV & (1));
	else if (val->input_image_format < ASIC_INPUT_RGB888)
		/* 16-bit RGB input */
		val->reg_mirror[2] = val->asic_cfg_reg |
		    ((ENC8270_INPUT_SWAP_16_RGB16 & (1)) << 14) |
		    ((ENC8270_INPUT_SWAP_32_RGB16 & (1)) << 2) |
		    (ENC8270_INPUT_SWAP_8_RGB16 & (1));
	else
		/* 32-bit RGB input */
		val->reg_mirror[2] = val->asic_cfg_reg |
		    ((ENC8270_INPUT_SWAP_16_RGB32 & (1)) << 14) |
		    ((ENC8270_INPUT_SWAP_32_RGB32 & (1)) << 2) |
		    (ENC8270_INPUT_SWAP_8_RGB32 & (1));

	/* output stream buffer */
	{
		val->reg_mirror[5] = val->output_strm_base;

		if (val->coding_type == ASIC_H264) {
			/* NAL size buffer or MB control buffer */
			val->reg_mirror[6] = val->size_tbl_base.nal;
			if (val->size_tbl_base.nal)
				val->size_tbl_present = 1;
		} else if (val->coding_type == ASIC_H263) {
			/* GOB size buffer or MB control buffer */
			val->reg_mirror[6] = val->size_tbl_base.gob;
			if (val->size_tbl_base.gob)
				val->size_tbl_present = 1;
		} else {
			/* VP size buffer or MB control buffer */
			val->reg_mirror[6] = val->size_tbl_base.vp;
			if (val->size_tbl_base.vp)
				val->size_tbl_present = 1;
		}
	}

	/* _video encoding reference picture buffers */
	if (val->coding_type != ASIC_JPEG) {
		val->reg_mirror[7] = val->internal_image_lum_base_r;
		val->reg_mirror[8] = val->internal_image_chr_base_r;
		val->reg_mirror[9] = val->internal_image_lum_base_w;
		val->reg_mirror[10] = val->internal_image_chr_base_w;
	}

	/* _input picture buffers */
	val->reg_mirror[11] = val->input_lum_base;
	val->reg_mirror[12] = val->input_cb_base;
	val->reg_mirror[13] = val->input_cr_base;

	/* _common control register */
	val->reg_mirror[14] = (ENC8270_TIMEOUT_INTERRUPT << 31) |
	    (val->rice_enable << 30) |
	    (val->size_tbl_present << 29) |
	    (val->mbs_in_row << 19) |
	    (val->mbs_in_col << 10) |
	    (val->frame_coding_type << 3) | (val->coding_type << 1);

	/* _preP control */
	val->reg_mirror[15] =
	    (val->input_chroma_base_offset << 29) |
	    (val->input_luma_base_offset << 26) |
	    (val->pixels_on_row << 12) |
	    (val->x_fill << 10) |
	    (val->y_fill << 6) |
	    (val->input_image_format << 2) | (val->input_image_rotation);

	/* H.264 control */
	val->reg_mirror[16] =
	    (val->pic_init_qp << 26) |
	    ((val->slice_alpha_offset & mask_4b) << 22) |
	    ((val->slice_beta_offset & mask_4b) << 18) |
	    ((val->chroma_qp_index_offset & mask_5b) << 13) |
	    (val->filter_disable << 5) |
	    (val->idr_pic_id << 1) | (val->constrained_intra_prediction);

	if (val->vpuid == 0x30) {
		val->reg_mirror[17] =
		    (val->
		     pps_id << 24) | (prev_mode_favor << 16) | (val->frame_num);

		val->reg_mirror[18] = (val->slice_size_mb_rows << 23) |
		    (val->disable_quarter_pixel_mv << 22) |
		    (val->transform8x8_mode << 21) | (val->
						      cabac_init_idc << 19) |
		    (val->
		     enable_cabac << 18) | (val->h264_inter4x4_disabled << 17) |
		    (val->h264_strm_mode << 16) | (val->intra16_favor);

		/*val->reg_mirror[19] = 0;*/

		/* _if favor has not been set earlier by test_id use default */
		{
			s32 scaler =
			    MAX(1, 200 / (val->mbs_in_row + val->mbs_in_col));
			val->skip_penalty =
			    MIN(255,
				h264_skip_sad_penalty_rk30[val->qp] * scaler);
		}

		val->split_mv_mode = 1;
		val->diff_mv_penalty[0] = h264_diff_mv_penalty4p_rk30[val->qp];
		val->diff_mv_penalty[1] = h264_diff_mv_penalty_rk30[val->qp];
		val->diff_mv_penalty[2] = h264_diff_mv_penalty_rk30[val->qp];
		val->split_penalty[0] = 0;
		val->split_penalty[1] = 0;
		val->split_penalty[2] = 0;
		val->split_penalty[3] = 0;

		val->zero_mv_favor_div2 = 10;

		val->reg_mirror[19] =
		    (val->split_mv_mode << 30) | val->
		    diff_mv_penalty[1] | (val->diff_mv_penalty[0] << 10) |
		    (val->diff_mv_penalty[2] << 20);

		val->reg_mirror[62] = val->zero_mv_favor_div2 << 28;

		val->reg_mirror[20] = 0;

		val->reg_mirror[21] =
		    (val->skip_penalty << 24) | val->inter_favor;
	} else {
		val->reg_mirror[17] =
		    (val->
		     pps_id << 24) | (prev_mode_favor << 16) |
		    (val->intra16_favor);

		val->reg_mirror[18] = (val->slice_size_mb_rows << 23) |
		    (val->disable_quarter_pixel_mv << 22) |
		    (val->transform8x8_mode << 21) | (val->
						      cabac_init_idc << 19) |
		    (val->
		     enable_cabac << 18) | (val->h264_inter4x4_disabled << 17) |
		    (val->h264_strm_mode << 16) | val->frame_num;

		val->reg_mirror[19] = val->rice_read_base;

		val->reg_mirror[20] = 0;

		/* _motion _estimation control */
		val->reg_mirror[21] = (val->skip_penalty << 24) |
		    (diff_mv_penalty << 16) | val->inter_favor;
	}

	/* stream buffer limits */
	{
		val->reg_mirror[22] = val->strm_start_msb;
		val->reg_mirror[23] = val->strm_start_lsb;
		val->reg_mirror[24] = val->output_strm_size;
	}

	val->reg_mirror[25] = ((val->mad_qp_delta & 0xF) << 28) |
	    (val->mad_threshold << 22);

	/* video encoding rate control */
	if (val->coding_type != ASIC_JPEG) {
		val->reg_mirror[27] = (val->qp << 26) | (val->qp_max << 20) |
		    (val->qp_min << 14) | (val->cp_distance_mbs);

		if (val->cp_target != NULL) {
			val->reg_mirror[28] =
			    (val->cp_target[0] << 16) | (val->cp_target[1]);
			val->reg_mirror[29] =
			    (val->cp_target[2] << 16) | (val->cp_target[3]);
			val->reg_mirror[30] =
			    (val->cp_target[4] << 16) | (val->cp_target[5]);
			val->reg_mirror[31] =
			    (val->cp_target[6] << 16) | (val->cp_target[7]);
			val->reg_mirror[32] =
			    (val->cp_target[8] << 16) | (val->cp_target[9]);

			val->reg_mirror[33] =
			    ((val->target_error[0] & mask_16b) << 16) |
			    (val->target_error[1] & mask_16b);
			val->reg_mirror[34] =
			    ((val->target_error[2] & mask_16b) << 16) |
			    (val->target_error[3] & mask_16b);
			val->reg_mirror[35] =
			    ((val->target_error[4] & mask_16b) << 16) |
			    (val->target_error[5] & mask_16b);

			val->reg_mirror[36] =
			    ((val->delta_qp[0] & mask_4b) << 24) |
			    ((val->delta_qp[1] & mask_4b) << 20) |
			    ((val->delta_qp[2] & mask_4b) << 16) |
			    ((val->delta_qp[3] & mask_4b) << 12) |
			    ((val->delta_qp[4] & mask_4b) << 8) |
			    ((val->delta_qp[5] & mask_4b) << 4) |
			    (val->delta_qp[6] & mask_4b);
		}
	}

	/* _stream start offset */
	if (val->vpuid == 0x30)
		val->reg_mirror[37] = (val->first_free_bit << 23);
	else
		val->reg_mirror[37] = (val->first_free_bit << 22);

	if (val->coding_type != ASIC_JPEG) {
		val->reg_mirror[39] = val->vs_next_luma_base;
		val->reg_mirror[40] = val->vs_mode << 30;
	}

	val->reg_mirror[51] = val->cabac_ctx_base;

	val->reg_mirror[52] = val->rice_write_base;

	val->reg_mirror[53] =
	    ((val->color_conversion_coeff_b & mask_16b) << 16) |
	    (val->color_conversion_coeff_a & mask_16b);

	val->reg_mirror[54] =
	    ((val->color_conversion_coeff_e & mask_16b) << 16) |
	    (val->color_conversion_coeff_c & mask_16b);

	val->reg_mirror[55] = ((val->b_mask_msb & mask_5b) << 26) |
	    ((val->g_mask_msb & mask_5b) << 21) |
	    ((val->r_mask_msb & mask_5b) << 16) |
	    (val->color_conversion_coeff_f & mask_16b);

	if (val->vpuid == 0x30) {
		s32 i = 0;
		/*intra area*/
		val->reg_mirror[56] = (val->intra_area_left & 0xff) << 24;
		val->reg_mirror[56] |= (val->intra_area_right & 0xff) << 16;
		val->reg_mirror[56] |= (val->intra_area_top & 0xff) << 8;
		val->reg_mirror[56] |= (val->intra_area_bottom & 0xff);
		/*roi1 area*/
		val->reg_mirror[60] = (val->roi1_left & 0xff) << 24;
		val->reg_mirror[60] |= (val->roi1_right & 0xff) << 16;
		val->reg_mirror[60] |= (val->roi1_top & 0xff) << 8;
		val->reg_mirror[60] |= (val->roi1_bottom & 0xff);
		/*roi2 area*/
		val->reg_mirror[61] = (val->roi2_left & 0xff) << 24;
		val->reg_mirror[61] |= (val->roi2_right & 0xff) << 16;
		val->reg_mirror[61] |= (val->roi2_top & 0xff) << 8;
		val->reg_mirror[61] |= (val->roi2_bottom & 0xff);

		/* DMV penalty tables */
		for (i = 0; i < ASIC_PENALTY_TABLE_SIZE; i++) {
			val->dmv_penalty[i] = i;
			val->dmv_qpel_penalty[i] =
			    MIN(255, _exp_golomb_signed(i));
		}

		/* _write DMV penalty tables to regs */
		for (i = 0; i < 128; i += 4) {
			/* swreg[96]=0x180 to swreg[127]=0x1FC */
			val->reg_mirror[96 + (i / 4)] =
			    ((val->dmv_penalty[i] << 24) |
			     (val->dmv_penalty[i + 1] << 16) |
			     (val->dmv_penalty[i + 2] << 8) |
			     (val->dmv_penalty[i + 3]));
		}
		for (i = 0; i < 128; i += 4) {
			/* swreg[128]=0x200 to swreg[159]=0x27C */
			val->reg_mirror[128 + (i / 4)] =
			    ((val->dmv_qpel_penalty[i] << 24) |
			     (val->dmv_qpel_penalty[i + 1] << 16) |
			     (val->dmv_qpel_penalty[i + 2] << 8) |
			     (val->dmv_qpel_penalty[i + 3]));
		}
	}

	/* _register with enable bit is written last */
	val->reg_mirror[14] |= ASIC_STATUS_ENABLE;

	/*EWL_enableHW(ewl, HSWREG(14), val->reg_mirror[14]);*/
	_h264enc_flush_regs(val);
}

void _h264enc_flush_regs(struct reg_values_s *val)
{
	u32 registerlen = 0;

	VPU_DRV_DBG("_h264enc_flush_regs\n");

	/*{
		int i;
		for(i=0;i<164;i++)
			printk("val->reg_mirror[%d]=0x%x\n",
			       i, val->reg_mirror[i]);
	}*/

	if (val->vpuid == 0x30)
		registerlen = 164;
	else
		registerlen = ENC8270_REGISTERS;

	if (vpu_client_send_reg(val->socket, val->reg_mirror,
				/*ENC8270_REGISTERS*/registerlen))
		VPU_DRV_DBG("_h264enc_flush_regs fail\n");
	else
		VPU_DRV_DBG("_h264enc_flush_regs success\n");
}

#if _ENC_ASIC_FRAME_CONTINUE_ENABLE
void _enc_asic_frame_continue(const void *ewl, reg_values_s *val)
{
	/* clear status bits, clear IRQ => HW restart */
	u32 status = val->reg_mirror[1];

	status &= (~ASIC_STATUS_ALL);
	status &= ~ASIC_IRQ_LINE;

	val->reg_mirror[1] = status;

	/*_check_register_values(val); */

	/* _write only registers which may be updated mid frame */
	_ewl_write_reg(ewl, HSWREG(24), (val->rlc_limit_space / 2));

	val->reg_mirror[5] = val->rlc_base;
	_ewl_write_reg(ewl, HSWREG(5), val->reg_mirror[5]);

	/* _register with status bits is written last */
	_ewl_enable_hw(ewl, HSWREG(1), val->reg_mirror[1]);

#ifdef TRACE_REGS
	_enc_trace_regs(ewl, 0);
#endif
}
#endif

void _enc_asic_get_registers(const void *ewl, struct reg_values_s *val)
{
	u32 word;

	val->output_strm_size = val->reg_mirror[24] / 8;
	/*EWL_read_reg(ewl, HSWREG(24)) / 8;*/  /* bytes */

	if (val->coding_type != ASIC_JPEG && val->cp_target != NULL) {
		/* video coding with MB rate control ON */
		u32 i, reg = 28;
		u32 cpt_prev = 0;
		u32 overflow = 0;

		for (i = 0; i < 10; i += 2, reg += 1) {
			u32 cpt;

			word = val->reg_mirror[reg];
			/*EWL_read_reg(ewl, reg); */   /* 2 results per reg */

			/* first result from reg */
			cpt = (word >> 16) * 4;

			/* detect any overflow */
			if (cpt < cpt_prev)
				overflow += (1 << 18);
			cpt_prev = cpt;

			val->cp_target_results[i] = cpt + overflow;

			/* second result from same reg */
			cpt = (word & mask_16b) * 4;

			/* detect any overflow */
			if (cpt < cpt_prev)
				overflow += (1 << 18);
			cpt_prev = cpt;

			val->cp_target_results[i + 1] = cpt + overflow;
		}
	}

	/* QP sum div2, 18 bits */
	val->qp_sum = (val->reg_mirror[25] & 0x3FFFF) * 2;
	/*(EWL_read_reg(ewl, HSWREG(25)) & 0x3FFFF) * 2;*/

	/* MAD MB count, 13 bits */
	val->mad_count = (val->reg_mirror[38] & 0x3FFE000) >> 13;

	/* _non-zero coefficient count, 22-bits from swreg37 */
	val->rlc_count = val->reg_mirror[37] & 0x3FFFFF;

	/* get stabilization results if needed */
	/*if(val->vs_mode != 0) {
		s32 i;

		for(i = 40; i <= 50; i++)
			val->reg_mirror[i] = EWL_read_reg(ewl, HSWREG(i));
	} */
}

void _enc_asic_get_registers_new(const void *ewl, struct reg_values_s *val)
{
	/* HW output stream size, bits to bytes */
	val->output_strm_size = val->reg_mirror[24] / 8;
	/*_enc_asic_get_register_value(ewl,
	  val->reg_mirror, H_enc_strm_buf_limit) / 8;*/

	if (val->coding_type != ASIC_JPEG && val->cp_target != NULL) {
		/* video coding with MB rate control ON */
		u32 i, reg = 28;
		u32 cpt_prev = 0;
		u32 overflow = 0;

		for (i = 0; i < 10; i++) {
			u32 cpt;

			/* _checkpoint result div32 */
			cpt = ((val->reg_mirror[reg] >>
				(16 - 16 * (i & 1))) & 0xffff) * 32;
			/*_enc_asic_get_register_value(ewl, val->reg_mirror,*/
			/*(reg_name)(H_encCP1_word_target+i)) * 32;*/

			/* detect any overflow, overflow div32 is
			   65536 => overflow at 21 bits */
			if (cpt < cpt_prev)
				overflow += (1 << 21);
			cpt_prev = cpt;

			val->cp_target_results[i] = cpt + overflow;
			reg = reg + (i & 1);
		}
	}

	/* QP sum div2 */
	val->qp_sum = (val->reg_mirror[25] & 0x001fffff) * 2;
	/*_enc_asic_get_register_value(ewl,
	  val->reg_mirror, H_enc_qp_sum) * 2;*/

	/* MAD MB count */
	val->mad_count = (val->reg_mirror[38] & 0xffff0000) >> 16;
	/*_enc_asic_get_register_value(ewl,
	  val->reg_mirror, H_enc_mad_count);*/

	/* _non-zero coefficient count */
	val->rlc_count = (val->reg_mirror[37] & 0x007fffff) * 4;
	/*_enc_asic_get_register_value(ewl,
	  val->reg_mirror, H_enc_rlc_sum) * 4;*/

	/* get stabilization results if needed */
	if (val->vs_mode != 0) {
#if GET_STABILIZATION_RESULTS_ENABLE
		s32 i;

		for (i = 40; i <= 50; i++)
			val->reg_mirror[i] = _ewl_read_reg(ewl, HSWREG(i));
#endif
	}
#ifdef TRACE_REGS
	_enc_trace_regs(ewl, 1,
			_enc_asic_get_register_value(ewl, val->reg_mirror,
						     _h_enc_mb_count));
#endif
}

void _enc_asic_stop(const void *ewl)
{
/*    EWL_disableHW(ewl, HSWREG(14), 0);*/
}

u32 _enc_asic_get_status(struct reg_values_s *val)
{
	return val->reg_mirror[1];
}

static s32 _exp_golomb_signed(s32 val)
{
	s32 tmp = 0;

	if (val > 0)
		val = 2 * val;
	else
		val = -2 * val + 1;

	while (val >> ++tmp)
		;

	/*
	   H264_nal_bits(stream, val, tmp*2-1);
	 */

	return tmp * 2 - 1;
}
