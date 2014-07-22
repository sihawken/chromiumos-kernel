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
-----------------------------------------------------------------------------*/

#ifndef __EWL_H__
#define __EWL_H__

#include "basetype.h"
#include "../../../common/include/vpu_mem.h"
#include "../../../common/include/vpu.h"
/*#include "vpu_drv.h"*/

/* Return values */
#define EWL_OK                      0
#define EWL_ERROR                  -1

#define EWL_HW_WAIT_OK              EWL_OK
#define EWL_HW_WAIT_ERROR           EWL_ERROR
#define EWL_HW_WAIT_TIMEOUT         1

/* HW configuration values */
#define EWL_HW_BUS_TYPE_UNKNOWN     0
#define EWL_HW_BUS_TYPE_AHB         1
#define EWL_HW_BUS_TYPE_OCP         2
#define EWL_HW_BUS_TYPE_AXI         3
#define EWL_HW_BUS_TYPE_PCI         4

#define EWL_HW_BUS_WIDTH_UNKNOWN     0
#define EWL_HW_BUS_WIDTH_32BITS      1
#define EWL_HW_BUS_WIDTH_64BITS      2
#define EWL_HW_BUS_WIDTH_128BITS     3

#define EWL_HW_SYNTHESIS_LANGUAGE_UNKNOWN     0
#define EWL_HW_SYNTHESIS_LANGUAGE_VHDL        1
#define EWL_HW_SYNTHESIS_LANGUAGE_VERILOG     2

#define EWL_HW_CONFIG_NOT_SUPPORTED    0
#define EWL_HW_CONFIG_ENABLED          1

/* hardware configuration description */
struct _ewl_hw_config_t {
	/* maximum supported width for video encoding (not JPEG) */
	u32 max_encoded_width;
	/* HW supports H.264 */
	u32 h264_enabled;
	/* HW supports JPEG */
	u32 jpeg_enabled;
	/* HW supports VP8 */
	u32 vp8_enabled;
	/* HW supports video stabilization */
	u32 vs_enabled;
	/* HW supports RGB input */
	u32 rgb_enabled;
	/* HW search area reduced */
	u32 search_area_small;
	/* HW supports tiled YUV input format */
	u32 input_yuv_tiled_enabled;
	/* HW bus type in use */
	u32 bus_type;
	u32 bus_width;
	u32 synthesis_language;
};

/* EWL_init_param is used to pass parameters when initializing the EWL */
struct _ewl_init_param_t {
	u32 client_type;
};

#define EWL_CLIENT_TYPE_H264_ENC         1U
#define EWL_CLIENT_TYPE_VP8_ENC          2U
#define EWL_CLIENT_TYPE_JPEG_ENC         3U
#define EWL_CLIENT_TYPE_VIDEOSTAB        4U

#endif /*__EWL_H__*/
