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
--  Description : Sytem Wrapper Layer
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/
#ifndef __DWL_H__
#define __DWL_H__

#include "basetype.h"
#include "decapicommon.h"
#include "../../../common/include/vpu_mem.h"
#include "../../../common/include/vpu.h"

#define DWL_OK				0
#define DWL_ERROR			-1

#define DWL_HW_WAIT_OK			DWL_OK
#define DWL_HW_WAIT_ERROR		DWL_ERROR
#define DWL_HW_WAIT_TIMEOUT		1

#define DWL_CLIENT_TYPE_H264_DEC	1U
#define DWL_CLIENT_TYPE_MPEG4_DEC	2U
#define DWL_CLIENT_TYPE_JPEG_DEC	3U
#define DWL_CLIENT_TYPE_PP		4U
#define DWL_CLIENT_TYPE_VC1_DEC		5U
#define DWL_CLIENT_TYPE_MPEG2_DEC	6U
#define DWL_CLIENT_TYPE_VP6_DEC		7U
#define DWL_CLIENT_TYPE_AVS_DEC		9U
#define DWL_CLIENT_TYPE_RV_DEC		8U
#define DWL_CLIENT_TYPE_VP8_DEC		10U

/* _linear memory display buffer */
struct _disp_linear_mem {
	u32 *vir_addr;
	u32 phy_addr;
	u32 size;
	u32 width;
	u32 height;
	u32 _isdisplay;
};

/* _hardware configuration description */
struct _dwl_hw_config_t {
	u32 max_dec_pic_width;	/* maximum video decoding width supported  */
	u32 max_pp_out_pic_width;/* maximum output width of post-processor */
	u32 h264_support;	/* HW supports h.264 */
	u32 jpeg_support;	/* HW supports JPEG */
	u32 mpeg4_support;	/* HW supports MPEG-4 */
	u32 custom_mpeg4_support;/* HW supports custom MPEG-4 features */
	u32 vc1_support;	/* HW supports VC-1 simple */
	u32 mpeg2_support;	/* HW supports MPEG-2 */
	u32 pp_support;		/* HW supports post-processor */
	u32 pp_config;		/* HW post-processor functions bitmask */
	u32 sorenson_spark_support;	/* HW supports _sorenson _spark */
	u32 ref_buf_support;	/* HW supports reference picture buffering */
	u32 vp6_support;	/* HW supports VP6 */
	u32 vp7_support;	/* HW supports VP7 */
	u32 vp8_support;	/* HW supports VP8 */
	u32 avs_support;	/* HW supports AVS */
	u32 jpeg_e_support;	/* HW supports JPEG extensions */
	u32 rv_support;		/* HW supports REAL */
	u32 mvc_support;	/* HW supports H264 MVC extension */
};

/* DWL initilaization and release */
int vpu_client_init(enum VPU_CLIENT_TYPE type);
s32 vpu_client_release(int socket);
s32 vpu_client_send_reg(int socket, u32 *regs, u32 nregs);
s32 vpu_client_wait_result(int socket, u32 *regs, u32 nregs,
			   enum VPU_CMD_TYPE *cmd, s32 *len);

#endif				/* __DWL_H__ */
