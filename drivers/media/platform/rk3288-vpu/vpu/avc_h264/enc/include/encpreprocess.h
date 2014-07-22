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
--  Description : Preprocessor setup
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/
#ifndef __ENC_PRE_PROCESS_H__
#define __ENC_PRE_PROCESS_H__

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "../../dec/include/basetype.h"
#include "encasiccontroller.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

#define    ROTATE_0     0U
#define    ROTATE_90R   1U	/* Rotate 90 degrees clockwise */
#define    ROTATE_90L   2U	/* Rotate 90 degrees counter-clockwise */

/* maximum input picture width set by the available bits in ASIC regs */
#define    MAX_INPUT_IMAGE_WIDTH   (8192)

struct pre_process_s {
	u32 lum_width_src;	/* _source input image width */
	u32 lum_height_src;	/* _source input image height */
	u32 lum_width;		/* _encoded image width */
	u32 lum_height;		/* _encoded image height */
	u32 hor_offset_src;	/* _encoded frame offset, reference is ... */
	u32 ver_offset_src;	/* ...top  left corner of source image */
	u32 input_format;
	u32 rotation;
	u32 video_stab;
	u32 color_conversion_type;/* 0 = bt601, 1 = bt709, 2 = user defined */
	u32 color_conversion_coeff_a;
	u32 color_conversion_coeff_b;
	u32 color_conversion_coeff_c;
	u32 color_conversion_coeff_e;
	u32 color_conversion_coeff_f;
};

/*----------------------------------------------------------------------------
    4. _function prototypes
-----------------------------------------------------------------------------*/
s32 _enc_pre_process_check(const struct pre_process_s *pre_process);
void _enc_pre_process(struct asic_data_s *asic,
	const struct pre_process_s *pre_process);
void _enc_set_color_conversion(struct pre_process_s *pre_process,
	struct asic_data_s *asic);

#endif
