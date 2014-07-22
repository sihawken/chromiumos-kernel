/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2007 ROCKCHIP PRODUCTS OY                 --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 The entire notice above must be reproduced                --
--                  on all copies and should not be removed.                 --
--                                                                           --
------------------------------------------------------------------------------
--
--  Description : Common Decoder API definitions
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/
#ifndef __DECAPICOMMON_H__
#define __DECAPICOMMON_H__

#include "basetype.h"

/* macro to copy support flags and picture max width from DWL HW config
 * to decoder HW config */
#define SET_DEC_BUILD_SUPPORT(dec_hw_cfg, dwl_hw_cfg) \
	dec_hw_cfg.max_dec_pic_width = dwl_hw_cfg.max_dec_pic_width; \
	dec_hw_cfg.max_pp_out_pic_width = dwl_hw_cfg.max_pp_out_pic_width; \
	dec_hw_cfg.h264_support = dwl_hw_cfg.h264_support; \
	dec_hw_cfg.jpeg_support = dwl_hw_cfg.jpeg_support; \
	dec_hw_cfg.jpege_support = dwl_hw_cfg.jpege_support; \
	dec_hw_cfg.mpeg2_support = dwl_hw_cfg.mpeg2_support; \
	dec_hw_cfg.mpeg4_support = dwl_hw_cfg.mpeg4_support; \
	dec_hw_cfg.vc1_support = dwl_hw_cfg.vc1_support; \
	dec_hw_cfg.pp_support = dwl_hw_cfg.pp_support; \
	dec_hw_cfg.pp_config = dwl_hw_cfg.pp_config; \
	dec_hw_cfg.sorenson_spark_support = dwl_hw_cfg.sorenson_spark_support; \
	dec_hw_cfg.vp6_support = dwl_hw_cfg.vp6_support; \
	dec_hw_cfg.vp7_support = dwl_hw_cfg.vp7_support; \
	dec_hw_cfg.vp8_support = dwl_hw_cfg.vp8_support; \
	dec_hw_cfg.ref_buf_support = dwl_hw_cfg.ref_buf_support; \
	dec_hw_cfg.avs_support = dwl_hw_cfg.avs_support; \
	dec_hw_cfg.rv_support = dwl_hw_cfg.rv_support; \
	dec_hw_cfg.custom_mpeg4_support = dwl_hw_cfg.custom_mpeg4_support; \
	dec_hw_cfg.mvc_support = dwl_hw_cfg.mvc_support;

struct _dec_hw_config {
	u32 mpeg4_support;	/* one of the MPEG4 values defined above */
	/* one of the MPEG4 custom values defined above */
	u32 custom_mpeg4_support;
	u32 h264_support;	/* one of the H264 values defined above */
	u32 vc1_support;	/* one of the VC1 values defined above */
	u32 mpeg2_support;	/* one of the MPEG2 values defined above */
	u32 jpeg_support;	/* one of the JPEG values defined above */
	/* one of the _progressive JPEG values defined above */
	u32 jpeg_prog_support;
	u32 max_dec_pic_width;	/* maximum picture width in decoder */
	u32 pp_support;		/* PP_SUPPORTED or PP_NOT_SUPPORTED */
	u32 pp_config;		/* bitwise list of PP function */
	/* maximum post-processor output picture width */
	u32 max_pp_out_pic_width;
	/* one of the SORENSON_SPARK values defined above */
	u32 sorenson_spark_support;
	u32 ref_buf_support;	/* one of the REF_BUF values defined above */
	u32 vp6_support;	/* one of the VP6 values defined above */
	u32 vp7_support;	/* one of the VP7 values defined above */
	u32 vp8_support;	/* one of the VP8 values defined above */
	u32 avs_support;	/* one of the AVS values defined above */
	u32 jpeg_e_support;	/* one of the JPEG EXT values defined above */
	u32 rv_support;		/* one of the HUKKA values defined above */
	u32 mvc_support;	/* one of the MVC values defined above */
};

#endif				/* __DECAPICOMMON_H__ */
