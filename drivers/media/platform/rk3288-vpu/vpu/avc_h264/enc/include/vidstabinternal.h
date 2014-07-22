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
-
-  Description : Standalone stabilization internal stuff
-
------------------------------------------------------------------------------
-
-  Version control information, please leave untouched.
-
-
-----------------------------------------------------------------------------*/
#ifndef __VIDSTBINTERNAL_H__
#define __VIDSTBINTERNAL_H__

#include "../../dec/include/basetype.h"
#include "vidstabcommon.h"
#include "vidstbapi.h"
#include "ewl.h"

/* HW status register bits */
#define ASIC_STATUS_IRQ_INTERVAL        0x100
#define ASIC_STATUS_TEST_IRQ2           0x080
#define ASIC_STATUS_TEST_IRQ1           0x040
#define ASIC_STATUS_BUFF_FULL           0x020
#define ASIC_STATUS_HW_RESET            0x010
#define ASIC_STATUS_ERROR               0x008
#define ASIC_STATUS_FRAME_READY         0x004

#define ASIC_IRQ_LINE                   0x001
#define ASIC_STATUS_ENABLE              0x001

#define ASIC_VS_MODE_OFF                0x00
#define ASIC_VS_MODE_ALONE              0x01
#define ASIC_VS_MODE_ENCODER            0x02

#define ASIC_INPUT_YUV420PLANAR         0x00
#define ASIC_INPUT_YUV420SEMIPLANAR     0x01
#define ASIC_INPUT_YUYV422INTERLEAVED   0x02
#define ASIC_INPUT_UYVY422INTERLEAVED   0x03
#define ASIC_INPUT_RGB565               0x04
#define ASIC_INPUT_RGB555               0x05
#define ASIC_INPUT_RGB444               0x06
#define ASIC_INPUT_RGB888               0x07
#define ASIC_INPUT_RGB101010            0x08

struct _reg_values {
	u32 irq_disable;
	u32 mbs_in_col;
	u32 mbs_in_row;
	u32 pixels_on_row;
	u32 x_fill;
	u32 y_fill;
	u32 input_image_format;
	u32 input_lum_base;
	u32 input_luma_base_offset;

	u32 rw_next_luma_base;
	u32 rw_stab_mode;

	u32 r_mask_msb;
	u32 g_mask_msb;
	u32 b_mask_msb;
	u32 color_conversion_coeff_a;
	u32 color_conversion_coeff_b;
	u32 color_conversion_coeff_c;
	u32 color_conversion_coeff_e;
	u32 color_conversion_coeff_f;

	struct _hw_stab_data hw_stab_data;

	u32 asic_cfg_reg;

#ifdef ASIC_WAVE_TRACE_TRIGGER
	u32 vop_count;
#endif
};

/*typedef u32 _sw_stb_motion_type;*/

struct _video_stb {
	const void *ewl;
	u32 reg_mirror[64];
	const void *checksum;
	struct _sw_stb_data data;
	struct _reg_values regval;
	u32 stride;
	enum _video_stb_input_format yuv_format;
	u32 socket;
};

void _vs_set_cropping(struct _video_stb *p_vid_stab, u32 current_pict_bus,
		     u32 next_pict_bus);

void _vs_init_asic_ctrl(struct _video_stb *p_vid_stab);
s32 _vs_check_input(const struct _video_stb_param *param);
void _vs_setup_asic_all(struct _video_stb *p_vid_stab);
s32 _vs_wait_asic_ready(struct _video_stb *p_vid_stab);

#endif				/* __VIDSTBINTERNAL_H__ */
