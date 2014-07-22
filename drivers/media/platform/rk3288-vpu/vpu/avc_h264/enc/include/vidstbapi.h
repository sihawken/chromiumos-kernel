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
-  Description : Video Stabilization Standalone API
-
------------------------------------------------------------------------------
-
-  Version control information, please leave untouched.
-
-
-----------------------------------------------------------------------------*/
#ifndef __VIDSTBAPI_H__
#define __VIDSTBAPI_H__

#include "../../dec/include/basetype.h"

/* Function return values */
enum _video_stb_ret {
	VIDEOSTB_OK = 0,
	VIDEOSTB_ERROR = -1,
	VIDEOSTB_NULL_ARGUMENT = -2,
	VIDEOSTB_INVALID_ARGUMENT = -3,
	VIDEOSTB_MEMORY_ERROR = -4,
	VIDEOSTB_EWL_ERROR = -5,
	VIDEOSTB_EWL_MEMORY_ERROR = -6,
	VIDEOSTB_HW_BUS_ERROR = -9,
	VIDEOSTB_HW_TIMEOUT = -11,
	VIDEOSTB_HW_RESERVED = -12,
	VIDEOSTB_SYSTEM_ERROR = -13,
	VIDEOSTB_INSTANCE_ERROR = -14,
	VIDEOSTB_HW_RESET = -16
};

/* YUV type for initialization */
enum _video_stb_input_format {
	VIDEOSTB_YUV420_PLANAR = 0,	/* YYYY... UUUU... VVVV */
	VIDEOSTB_YUV420_SEMIPLANAR = 1,	/* YYYY... UVUVUV...    */
	VIDEOSTB_YUV422_INTERLEAVED_YUYV = 2,	/* YUYVYUYV...          */
	VIDEOSTB_YUV422_INTERLEAVED_UYVY = 3,	/* UYVYUYVY...          */
	VIDEOSTB_RGB565 = 4,	/* 16-bit RGB           */
	VIDEOSTB_BGR565 = 5,	/* 16-bit RGB           */
	VIDEOSTB_RGB555 = 6,	/* 15-bit RGB           */
	VIDEOSTB_BGR555 = 7,	/* 15-bit RGB           */
	VIDEOSTB_RGB444 = 8,	/* 12-bit RGB           */
	VIDEOSTB_BGR444 = 9,	/* 12-bit RGB           */
	VIDEOSTB_RGB888 = 10,	/* 24-bit RGB           */
	VIDEOSTB_BGR888 = 11,	/* 24-bit RGB           */
	VIDEOSTB_RGB101010 = 12,	/* 30-bit RGB           */
	VIDEOSTB_BGR101010 = 13	/* 30-bit RGB           */
};

#define _video_stb_inst		const void *

struct _video_stb_param {
	u32 input_width;
	u32 input_height;
	u32 stride;
	u32 stabilized_width;
	u32 stabilized_height;
	enum _video_stb_input_format format;
};

struct _video_stb_result {
	u32 stab_offset_x;
	u32 stab_offset_y;
};

/* version information */
struct _video_stb_api_version {
	u32 major;	/* API major version */
	u32 minor;	/* API minor version */
};

struct _video_stb_build {
	u32 sw_build;	/* _software build ID */
	u32 hw_build;	/* _hardware build ID */
};

/*----------------------------------------------------------------------------
API prototypes
-----------------------------------------------------------------------------*/

/* _version information */
struct _video_stb_api_version _video_stb_get_api_version(void);
struct _video_stb_build _video_stb_get_build(void);

/* _initialization & release */
/*    _video_stb_ret _video_stb_init(_video_stb_inst *inst_addr,*/
/*                             const _video_stb_param *param);*/
enum _video_stb_ret _video_stb_reset(_video_stb_inst vid_stab,
				const struct _video_stb_param *param);
enum _video_stb_ret _video_stb_release(_video_stb_inst vid_stab);

/* _stabilize next image based on the current one */
enum _video_stb_ret _video_stb_stabilize(_video_stb_inst vid_stab,
				    struct _video_stb_result *result,
				    u32 reference_frame_lum,
				    u32 stabilized_fame_lum);

/* API tracing callback function */
void _video_stb__trace(const char *str);

#endif				/* __VIDSTBAPI_H__ */
