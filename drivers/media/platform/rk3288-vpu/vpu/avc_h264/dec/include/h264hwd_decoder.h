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
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/
#ifndef H264HWD_DECODER_H
#define H264HWD_DECODER_H

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include "basetype.h"
#include "h264hwd_storage.h"
#include "h264hwd_container.h"
#include "h264hwd_dpb.h"

/*----------------------------------------------------------------------------
    2. Module defines
-----------------------------------------------------------------------------*/

/* enumerated return values of the functions */
enum RET_E {
	H264BSD_RDY,
	H264BSD_PIC_RDY,
	H264BSD_HDRS_RDY,
	H264BSD_ERROR,
	H264BSD_PARAM_SET_ERROR,
	H264BSD_NEW_ACCESS_UNIT,
	H264BSD_FMO,
	H264BSD_UNPAIRED_FIELD,
	H264BSD_NONREF_PIC_SKIPPED,
	H264BSD_MEMFAIL
};

/*----------------------------------------------------------------------------
    3. Data types
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. Function prototypes
-----------------------------------------------------------------------------*/

void h264bsd_init(struct storage_t *p_storage);
u32 h264bsd_decode(struct dec_container_t *p_dec_cont, const u8 *byte_strm,
		   u32 len, u32 pic_id, u32 *read_bytes);
void h264bsd_shutdown(struct storage_t *p_storage);

struct dpb_out_picture_t *h264bsd_next_output_picture(
	struct storage_t *p_storage);

u32 h264bsd_pic_width(struct storage_t *p_storage);
u32 h264bsd_pic_height(struct storage_t *p_storage);
u32 h264bsd_video_range(struct storage_t *p_storage);
u32 h264bsd_matrix_coefficients(struct storage_t *p_storage);
u32 h264bsd_is_mono_chrome(struct storage_t *p_storage);
void h264bsd_cropping_params(struct storage_t *p_storage, u32 *cropping_flag,
			     u32 *left, u32 *width, u32 *top, u32 *height);

u32 h264bsd_check_valid_param_sets(struct storage_t *p_storage);

u32 h264bsd_aspect_ratio_idc(const struct storage_t *p_storage);
void h264bsd_sar_size(const struct storage_t *p_storage, u32 *sar_width,
		      u32 *sar_height);
/*extern s32 _get_poc(struct dpb_picture_t *pic);*/

#endif				/* #ifdef H264HWD_DECODER_H */
