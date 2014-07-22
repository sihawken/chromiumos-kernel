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
--  Description : Preprocessor setup
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "../include/encpreprocess.h"
#include "../include/enccommon.h"

/*----------------------------------------------------------------------------
-
-	EncPreProcessCheck
-
-	Check image size: Cropped frame _must_ fit inside of source image
-
-	Input	preProcess Pointer to preProcess_s structure.
-
-	Return	ENCHW_OK	No errors.
-		ENCHW_NOK	Error condition.
-
-----------------------------------------------------------------------------*/
s32 _enc_pre_process_check(const struct pre_process_s *pre_process)
{
	s32 status = ENCHW_OK;
	u32 tmp;
	u32 width, height;

	if (pre_process->lum_height_src & 0x01)
		status = ENCHW_NOK;

	if (pre_process->lum_width_src > MAX_INPUT_IMAGE_WIDTH)
		status = ENCHW_NOK;

	width = pre_process->lum_width;
	height = pre_process->lum_height;
	if (pre_process->rotation) {
		u32 tmp;

		tmp = width;
		width = height;
		height = tmp;
	}

	/* _bottom right corner */
	tmp = pre_process->hor_offset_src + width;
	if (tmp > pre_process->lum_width_src)
		status = ENCHW_NOK;

	tmp = pre_process->ver_offset_src + height;
	if (tmp > pre_process->lum_height_src)
		status = ENCHW_NOK;

	return status;
}

/*----------------------------------------------------------------------------
-
-	_enc_pre_process
-
-	preform cropping
-
-	input	asic	_pointer to asic_data_s structure
-		pre_process _pointer to pre_process_s structure.
-
-----------------------------------------------------------------------------*/
void _enc_pre_process(struct asic_data_s *asic,
	const struct pre_process_s *pre_process)
{
	u32 tmp;
	u32 width, height;
	struct reg_values_s *regs;
	u32 stride;

	ASSERT(asic != NULL && pre_process != NULL);

	regs = &asic->regs;

	stride = (pre_process->lum_width_src + 15) & (~15);
	/* 16 pixel multiple stride */

	/* cropping */
	if (pre_process->input_format <= 1) {
		/* YUV 420 */
		/* _input image position after crop and stabilization */
		tmp = pre_process->ver_offset_src;
		tmp *= stride;
		tmp += pre_process->hor_offset_src;
		regs->input_lum_base += (tmp & (~7));
		regs->input_luma_base_offset = tmp & 7;

		if (pre_process->video_stab)
			regs->vs_next_luma_base += (tmp & (~7));

		/* _chroma */
		if (pre_process->input_format == 0) {
			tmp = pre_process->ver_offset_src / 2;
			tmp *= stride / 2;
			tmp += pre_process->hor_offset_src / 2;

			if (!vpu_mem_judge_iommu())
				regs->input_cb_base += (tmp & (~7));
			else
				regs->input_cb_base += (tmp & (~7)) << 10;

			if (!vpu_mem_judge_iommu())
				regs->input_cr_base += (tmp & (~7));
			else
				regs->input_cr_base += (tmp & (~7)) << 10;
			regs->input_chroma_base_offset = tmp & 7;
		} else {
			tmp = pre_process->ver_offset_src / 2;
			tmp *= stride / 2;
			tmp += pre_process->hor_offset_src / 2;
			tmp *= 2;

			regs->input_cb_base += (tmp & (~7));
			regs->input_chroma_base_offset = tmp & 7;
		}
	} else if (pre_process->input_format <= 9) {
		/* YUV 422 / RGB 16bpp */
		/* _input image position after crop and stabilization */
		tmp = pre_process->ver_offset_src;
		tmp *= stride;
		tmp += pre_process->hor_offset_src;
		tmp *= 2;

		regs->input_lum_base += (tmp & (~7));
		regs->input_luma_base_offset = tmp & 7;
		regs->input_chroma_base_offset =
		    (regs->input_luma_base_offset / 4) * 4;

		if (pre_process->video_stab)
			regs->vs_next_luma_base += (tmp & (~7));
	} else {
		/* RGB 32bpp */
		/* _input image position after crop and stabilization */
		tmp = pre_process->ver_offset_src;
		tmp *= stride;
		tmp += pre_process->hor_offset_src;
		tmp *= 4;

		regs->input_lum_base += (tmp & (~7));
		/* _note: HW does the cropping AFTER RGB to YUYV conversion
		 * so the offset is calculated using 16bpp */
		regs->input_luma_base_offset = (tmp & 7) / 2;

		if (pre_process->video_stab)
			regs->vs_next_luma_base += (tmp & (~7));
	}

	/* YUV subsampling and rotation */
	if (pre_process->input_format <= 3)
		/* YUV */
		regs->input_image_format = pre_process->input_format;
	else if (pre_process->input_format <= 5)
		/* 16-bit RGB */
		regs->input_image_format = ASIC_INPUT_RGB565;
	else if (pre_process->input_format <= 7)
		/* 15-bit RGB */
		regs->input_image_format = ASIC_INPUT_RGB555;
	else if (pre_process->input_format <= 9)
		/* 12-bit RGB */
		regs->input_image_format = ASIC_INPUT_RGB444;
	else if (pre_process->input_format <= 11)
		/* 24-bit RGB */
		regs->input_image_format = ASIC_INPUT_RGB888;
	else
		/* 30-bit RGB */
		regs->input_image_format = ASIC_INPUT_RGB101010;

	regs->input_image_rotation = pre_process->rotation;

	/* source image setup, size and fill */
	width = pre_process->lum_width;
	height = pre_process->lum_height;
	if (pre_process->rotation) {
		u32 tmp;

		tmp = width;
		width = height;
		height = tmp;
	}

	/* set mandatory input parameters in asic structure */
	regs->mbs_in_row = (width + 15) / 16;
	regs->mbs_in_col = (height + 15) / 16;
	regs->pixels_on_row = stride;

	/* set the overfill values */
	if (width & 0x0F)
		regs->x_fill = (16 - (width & 0x0F)) / 4;
	else
		regs->x_fill = 0;

	if (height & 0x0F)
		regs->y_fill = 16 - (height & 0x0F);
	else
		regs->y_fill = 0;

	/* video stabilization */
	if (regs->coding_type != ASIC_JPEG && pre_process->video_stab != 0)
		regs->vs_mode = 2;
	else
		regs->vs_mode = 0;

#ifdef TRACE_PREPROCESS
	_enc_trace_pre_process(pre_process);
#endif

	return;
}

/*----------------------------------------------------------------------------
-
-	_enc_set_color_conversion
-
-	set color conversion coefficients and RGB input mask
-
-	input	asic	_pointer to asic_data_s structure
-		pre_process _pointer to pre_process_s structure.
-
-----------------------------------------------------------------------------*/
void _enc_set_color_conversion(struct pre_process_s *pre_process,
	struct asic_data_s *asic)
{
	struct reg_values_s *regs;

	ASSERT(asic != NULL && pre_process != NULL);

	regs = &asic->regs;

	switch (pre_process->color_conversion_type) {
	case 0:		/* BT.601 */
	default:
		/* Y  = 0.2989 R + 0.5866 G + 0.1145 B
		 * _cb = 0.5647 (B - Y) + 128
		 * _cr = 0.7132 (R - Y) + 128
		 */
		pre_process->color_conversion_type = 0;
		regs->color_conversion_coeff_a =
		    pre_process->color_conversion_coeff_a = 19589;
		regs->color_conversion_coeff_b =
		    pre_process->color_conversion_coeff_b = 38443;
		regs->color_conversion_coeff_c =
		    pre_process->color_conversion_coeff_c = 7504;
		regs->color_conversion_coeff_e =
		    pre_process->color_conversion_coeff_e = 37008;
		regs->color_conversion_coeff_f =
		    pre_process->color_conversion_coeff_f = 46740;
		break;
	case 1:		/* BT.709 */
		/* Y  = 0.2126 R + 0.7152 G + 0.0722 B
		 * _cb = 0.5389 (B - Y) + 128
		 * _cr = 0.6350 (R - Y) + 128
		 */
		regs->color_conversion_coeff_a =
		    pre_process->color_conversion_coeff_a = 13933;
		regs->color_conversion_coeff_b =
		    pre_process->color_conversion_coeff_b = 46871;
		regs->color_conversion_coeff_c =
		    pre_process->color_conversion_coeff_c = 4732;
		regs->color_conversion_coeff_e =
		    pre_process->color_conversion_coeff_e = 35317;
		regs->color_conversion_coeff_f =
		    pre_process->color_conversion_coeff_f = 41615;
		break;
	case 2:		/* _user defined */
		/* _limitations for coefficients: A+B+C <= 65536 */
		regs->color_conversion_coeff_a =
		    pre_process->color_conversion_coeff_a;
		regs->color_conversion_coeff_b =
		    pre_process->color_conversion_coeff_b;
		regs->color_conversion_coeff_c =
		    pre_process->color_conversion_coeff_c;
		regs->color_conversion_coeff_e =
		    pre_process->color_conversion_coeff_e;
		regs->color_conversion_coeff_f =
		    pre_process->color_conversion_coeff_f;
	}

	/* _setup masks to separate R, G and B from RGB */
	switch (pre_process->input_format) {
	case 4:		/* RGB565 */
		regs->r_mask_msb = 15;
		regs->g_mask_msb = 10;
		regs->b_mask_msb = 4;
		break;
	case 5:		/* BGR565 */
		regs->b_mask_msb = 15;
		regs->g_mask_msb = 10;
		regs->r_mask_msb = 4;
		break;
	case 6:		/* RGB555 */
		regs->r_mask_msb = 14;
		regs->g_mask_msb = 9;
		regs->b_mask_msb = 4;
		break;
	case 7:		/* BGR555 */
		regs->b_mask_msb = 14;
		regs->g_mask_msb = 9;
		regs->r_mask_msb = 4;
		break;
	case 8:		/* RGB444 */
		regs->r_mask_msb = 11;
		regs->g_mask_msb = 7;
		regs->b_mask_msb = 3;
		break;
	case 9:		/* BGR444 */
		regs->b_mask_msb = 11;
		regs->g_mask_msb = 7;
		regs->r_mask_msb = 3;
		break;
	case 10:		/* RGB888 */
		regs->r_mask_msb = 23;
		regs->g_mask_msb = 15;
		regs->b_mask_msb = 7;
		break;
	case 11:		/* BGR888 */
		regs->b_mask_msb = 23;
		regs->g_mask_msb = 15;
		regs->r_mask_msb = 7;
		break;
	case 12:		/* RGB101010 */
		regs->r_mask_msb = 29;
		regs->g_mask_msb = 19;
		regs->b_mask_msb = 9;
		break;
	case 13:		/* BGR101010 */
		regs->b_mask_msb = 29;
		regs->g_mask_msb = 19;
		regs->r_mask_msb = 9;
		break;
	default:
		/* _no masks needed for YUV format */
		regs->r_mask_msb = 0;
		regs->g_mask_msb = 0;
		regs->b_mask_msb = 0;
		break;
	}
}
