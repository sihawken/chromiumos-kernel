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
--  Description : Hardware interface read/write
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/
#ifndef __H264ASIC_H__
#define __H264ASIC_H__

#include "basetype.h"
#include "dwl.h"
#include "h264hwd_container.h"
#include "h264hwd_storage.h"

#define ASIC_MB_RLC_BUFFER_SIZE		880	/* bytes */
#define ASIC_MB_CTRL_BUFFER_SIZE	8	/* bytes */
#define ASIC_MB_MV_BUFFER_SIZE		64	/* bytes */
#define ASIC_MB_I4X4_BUFFER_SIZE	8	/* bytes */
#define ASIC_CABAC_INIT_BUFFER_SIZE	3680	/* bytes */
#define ASIC_SCALING_LIST_SIZE		(6 * 16 + 2 * 64)
#define ASIC_POC_BUFFER_SIZE		(34 * 4)

#define X170_DEC_TIMEOUT		0x00FFU
#define X170_DEC_SYSTEM_ERROR		0x0FFFU
#define X170_DEC_HW_RESERVED		0xFFFFU

/* asic macroblock types */
enum h264_asic_mb_types_t {
	HW_P_16x16 = 0,
	HW_P_16x8 = 1,
	HW_P_8x16 = 2,
	HW_P_8x8 = 3,
	HW_I_4x4 = 4,
	HW_I_16x16 = 5,
	HW_I_PCM = 6,
	HW_P_SKIP = 7
};

u32 _allocate_asic_buffers(struct dec_container_t *p_dec_cont,
			   struct _dec_asic_buffers_t *asic_buff, u32 mbs);
void _release_asic_buffers(struct _dec_asic_buffers_t *asic_buff);

void H264_setup_vlc_regs(struct dec_container_t *p_dec_cont);

void H264_init_ref_pic_list(struct dec_container_t *p_dec_cont);

u32 H264_run_asic(struct dec_container_t *p_dec_cont,
		  struct _dec_asic_buffers_t *p_asic_buff);

#endif				/* __H264ASIC_H__ */
