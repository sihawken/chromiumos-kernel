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
-
-  Description : Video stabilization standalone control
-
------------------------------------------------------------------------------
-
-  Version control information, please leave untouched.
-
-
-----------------------------------------------------------------------------*/
#include "../../dec/include/basetype.h"
#include "../include/vidstabcommon.h"
#include "../include/vidstabinternal.h"
#include "../include/vidstabcfg.h"
#include "../include/ewl.h"
#include "../include/encasiccontroller.h"

/* _mask fields */
#define mask_2b		((u32)0x00000003)
#define mask_3b		((u32)0x00000007)
#define mask_4b		((u32)0x0000000F)
#define mask_5b		((u32)0x0000001F)
#define mask_6b		((u32)0x0000003F)
#define mask_11b	((u32)0x000007FF)
#define mask_14b	((u32)0x00003FFF)
#define mask_16b	((u32)0x0000FFFF)

#define HSWREG(n)	((n)*4)

/*----------------------------------------------------------------------------
    _function name   : VS_check_input
    _description     :
    _return type     : s32
    _argument        : const _video_stb_param * param
-----------------------------------------------------------------------------*/
s32 _vs_check_input(const struct _video_stb_param *param)
{
	/* _input picture minimum dimensions */
	if ((param->input_width < 104) || (param->input_height < 104))
		return 1;

	/* _stabilized picture minimum  values */
	if ((param->stabilized_width < 96) || (param->stabilized_height < 96))
		return 1;

	/* _stabilized dimensions multiple of 4 */
	if (((param->stabilized_width & 3) != 0) ||
	    ((param->stabilized_height & 3) != 0))
		return 1;

	/* _edge >= 4 pixels */
	if ((param->input_width < (param->stabilized_width + 8)) ||
	    (param->input_height < (param->stabilized_height + 8)))
		return 1;

	/* stride 8 multiple */
	if ((param->stride < param->input_width) || (param->stride & 7) != 0)
		return 1;

	/* input format */
	if (param->format > VIDEOSTB_BGR101010)
		return 1;

	return 0;
}

/*----------------------------------------------------------------------------
-    function name   : VS_init_asic_ctrl
-    description     :
-    return type     : void
-    argument        : _video_stb * p_vid_stab
-----------------------------------------------------------------------------*/
void _vs_init_asic_ctrl(struct _video_stb *p_vid_stab)
{
	struct _reg_values *val = &p_vid_stab->regval;
	u32 *reg_mirror = p_vid_stab->reg_mirror;

	ASSERT(p_vid_stab != NULL);

	/* _initialize default values from defined configuration */
	val->asic_cfg_reg =
	    ((VS8270_AXI_READ_ID & (255)) << 24) |
	    ((VS8270_AXI_WRITE_ID & (255)) << 16) |
	    ((VS8270_BURST_LENGTH & (63)) << 8) |
	    ((VS8270_BURST_INCR_TYPE_ENABLED & (1)) << 6) |
	    ((VS8270_BURST_DATA_DISCARD_ENABLED & (1)) << 5) |
	    ((VS8270_ASIC_CLOCK_GATING_ENABLED & (1)) << 4);

	val->irq_disable = VS8270_IRQ_DISABLE;
	val->rw_stab_mode = ASIC_VS_MODE_ALONE;

	memset(reg_mirror, 0, sizeof(reg_mirror));
}

/*extern void _h264enc_flush_regs(struct reg_values_s * val);*/
/*----------------------------------------------------------------------------
-    function name   : VS_setup_asic_all
-    description     :
-    return type     : void
-    argument        : _video_stb * p_vid_stab
-----------------------------------------------------------------------------*/
void _vs_setup_asic_all(struct _video_stb *p_vid_stab)
{
	/*const void *ewl = p_vid_stab->ewl; */
	struct _reg_values *val = &p_vid_stab->regval;
	u32 *reg_mirror = p_vid_stab->reg_mirror;

	reg_mirror[1] = ((val->irq_disable & 1) << 1);	/* clear IRQ status */

	/* system configuration */
	if (val->input_image_format < ASIC_INPUT_RGB565)
		/* YUV input */
		reg_mirror[2] = val->asic_cfg_reg |
		    ((VS8270_INPUT_SWAP_16_YUV & (1)) << 14) |
		    ((VS8270_INPUT_SWAP_32_YUV & (1)) << 2) |
		    (VS8270_INPUT_SWAP_8_YUV & (1));
	else if (val->input_image_format < ASIC_INPUT_RGB888)
		/* 16-bit RGB input */
		reg_mirror[2] = val->asic_cfg_reg |
		    ((VS8270_INPUT_SWAP_16_RGB16 & (1)) << 14) |
		    ((VS8270_INPUT_SWAP_32_RGB16 & (1)) << 2) |
		    (VS8270_INPUT_SWAP_8_RGB16 & (1));
	else
		/* 32-bit RGB input */
		reg_mirror[2] = val->asic_cfg_reg |
		    ((VS8270_INPUT_SWAP_16_RGB32 & (1)) << 14) |
		    ((VS8270_INPUT_SWAP_32_RGB32 & (1)) << 2) |
		    (VS8270_INPUT_SWAP_8_RGB32 & (1));

	/* _input picture buffers */
	reg_mirror[11] = val->input_lum_base;

	/* _common control register, use INTRA mode */
	reg_mirror[14] =
	    (val->mbs_in_row << 19) | (val->mbs_in_col << 10) | (1 << 3);

	/* _preP control */
	reg_mirror[15] =
	    (val->input_luma_base_offset << 26) |
	    (val->pixels_on_row << 12) |
	    (val->x_fill << 10) | (val->
				   y_fill << 6) | (val->input_image_format <<
						   2);

	reg_mirror[39] = val->rw_next_luma_base;
	reg_mirror[40] = val->rw_stab_mode << 30;

	reg_mirror[53] = ((val->color_conversion_coeff_b & mask_16b) << 16) |
	    (val->color_conversion_coeff_a & mask_16b);

	reg_mirror[54] = ((val->color_conversion_coeff_e & mask_16b) << 16) |
	    (val->color_conversion_coeff_c & mask_16b);

	reg_mirror[55] = ((val->b_mask_msb & mask_5b) << 26) |
	    ((val->g_mask_msb & mask_5b) << 21) |
	    ((val->r_mask_msb & mask_5b) << 16) |
	    (val->color_conversion_coeff_f & mask_16b);

	/*{
		s32 i;

		for(i = 1; i <= 55; i++) {
			if(i != 26)
				EWL_write_reg(ewl, HSWREG(i), reg_mirror[i]);
		}
	} */

	/* enable bit is written last */
	reg_mirror[14] |= ASIC_STATUS_ENABLE;

	/*EWL_enableHW(ewl, HSWREG(14), reg_mirror[14]);*/
	_h264enc_flush_regs((struct reg_values_s *)val);
}

/*----------------------------------------------------------------------------
    _function name   : _check_asic_status
    _description     :
    _return type     : s32
    _argument        : u32 status
-----------------------------------------------------------------------------*/
s32 _check_asic_status(u32 status)
{
	s32 ret;

	if (status & ASIC_STATUS_HW_RESET)
		ret = VIDEOSTB_HW_RESET;
	else if (status & ASIC_STATUS_FRAME_READY)
		ret = VIDEOSTB_OK;
	else
		ret = VIDEOSTB_HW_BUS_ERROR;

	return ret;
}

/*----------------------------------------------------------------------------
-    function name   : VS_set_cropping
-    description     :
-    return type     : void
-    argument        : _video_stb * p_vid_stab
-    argument        : u32 current_pict_bus
-    argument        : u32 next_pict_bus
-----------------------------------------------------------------------------*/
void _vs_set_cropping(struct _video_stb *p_vid_stab, u32 current_pict_bus,
		     u32 next_pict_bus)
{
	u32 byte_offset_current;
	u32 width, height;
	struct _reg_values *regs;

	ASSERT(p_vid_stab != NULL && current_pict_bus != 0 &&
	       next_pict_bus != 0);

	regs = &p_vid_stab->regval;

	regs->input_lum_base = current_pict_bus;
	regs->rw_next_luma_base = next_pict_bus;

	/* RGB conversion coefficients for RGB input */
	if (p_vid_stab->yuv_format >= 4) {
		regs->color_conversion_coeff_a = 19589;
		regs->color_conversion_coeff_b = 38443;
		regs->color_conversion_coeff_c = 7504;
		regs->color_conversion_coeff_e = 37008;
		regs->color_conversion_coeff_f = 46740;
	}

	/* _setup masks to separate R, G and B from RGB */
	switch ((s32) p_vid_stab->yuv_format) {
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

	if (p_vid_stab->yuv_format <= 3)
		regs->input_image_format = p_vid_stab->yuv_format;/* YUV */
	else if (p_vid_stab->yuv_format <= 5)
		regs->input_image_format = ASIC_INPUT_RGB565;	/* 16-bit RGB */
	else if (p_vid_stab->yuv_format <= 7)
		regs->input_image_format = ASIC_INPUT_RGB555;	/* 15-bit RGB */
	else if (p_vid_stab->yuv_format <= 9)
		regs->input_image_format = ASIC_INPUT_RGB444;	/* 12-bit RGB */
	else if (p_vid_stab->yuv_format <= 11)
		regs->input_image_format = ASIC_INPUT_RGB888;	/* 24-bit RGB */
	else
		regs->input_image_format = ASIC_INPUT_RGB101010;/* 30-bit RGB */

	regs->pixels_on_row = p_vid_stab->stride;

	/* cropping */

	/* _current image position */
	byte_offset_current = p_vid_stab->data.stab_offset_y;
	byte_offset_current *= p_vid_stab->stride;
	byte_offset_current += p_vid_stab->data.stab_offset_x;

	if (p_vid_stab->yuv_format >= 2 && p_vid_stab->yuv_format <= 9)
		/* YUV 422 / RGB 16bpp */
		byte_offset_current *= 2;
	else if (p_vid_stab->yuv_format > 9)
		/* RGB 32bpp */
		byte_offset_current *= 4;

	regs->input_lum_base += (byte_offset_current & (~7));
	if (p_vid_stab->yuv_format >= 10)
		/* _note: HW does the cropping AFTER RGB to YUYV conversion
		 * so the offset is calculated using 16bpp */
		regs->input_luma_base_offset = (byte_offset_current & 7) / 2;
	else
		regs->input_luma_base_offset = (byte_offset_current & 7);

	/* next picture's offset same as above */
	regs->rw_next_luma_base += (byte_offset_current & (~7));

	/* source image setup, size and fill */
	width = p_vid_stab->data.stabilized_width;
	height = p_vid_stab->data.stabilized_height;

	/* _set stabilized picture dimensions */
	regs->mbs_in_row = (width + 15) / 16;
	regs->mbs_in_col = (height + 15) / 16;

	/* _set the overfill values */
	if (width & 0x0F)
		regs->x_fill = (16 - (width & 0x0F)) / 4;
	else
		regs->x_fill = 0;

	if (height & 0x0F)
		regs->y_fill = 16 - (height & 0x0F);
	else
		regs->y_fill = 0;

	return;
}
