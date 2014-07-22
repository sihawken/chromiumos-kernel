/*-----------------------------------------------------------------------------
--                                                                           --
--       _this software is confidential and proprietary and may be used      --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2006 ROCKCHIP PRODUCTS OY                 --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 _the entire notice above must be reproduced               --
--                  on all copies and should not be removed.                 --
--                                                                           --
-------------------------------------------------------------------------------
--
--
------------------------------------------------------------------------------
--
--  _version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------

    _table of contents

    1. _include headers
    2. _module defines
    3. _data types
    4. _function prototypes

-----------------------------------------------------------------------------*/

#ifndef H264HWD_NAL_UNIT_H
#define H264HWD_NAL_UNIT_H

/*----------------------------------------------------------------------------
    1. _include headers
-----------------------------------------------------------------------------*/

#include "basetype.h"
#include "h264hwd_stream.h"

/*----------------------------------------------------------------------------
    2. _module defines
-----------------------------------------------------------------------------*/

/* macro to determine if NAL unit pointed by p_nal_unit contains an IDR slice */
#define IS_IDR_NAL_UNIT(p_nal_unit) \
		((p_nal_unit)->nal_unit_type == NAL_CODED_SLICE_IDR || \
		 ((p_nal_unit)->nal_unit_type == NAL_CODED_SLICE_EXT && \
		  (p_nal_unit)->non_idr_flag == 0))

/*----------------------------------------------------------------------------
    3. _data types
-----------------------------------------------------------------------------*/

enum nal_unit_type_e {
	NAL_UNSPECIFIED = 0,
	NAL_CODED_SLICE = 1,
	NAL_CODED_SLICE_DP_A = 2,
	NAL_CODED_SLICE_DP_B = 3,
	NAL_CODED_SLICE_DP_C = 4,
	NAL_CODED_SLICE_IDR = 5,
	NAL_SEI = 6,
	NAL_SEQ_PARAM_SET = 7,
	NAL_PIC_PARAM_SET = 8,
	NAL_ACCESS_UNIT_DELIMITER = 9,
	NAL_END_OF_SEQUENCE = 10,
	NAL_END_OF_STREAM = 11,
	NAL_FILLER_DATA = 12,
	NAL_SPS_EXT = 13,
	NAL_PREFIX = 14,
	NAL_SUBSET_SEQ_PARAM_SET = 15,
	NAL_CODED_SLICE_AUX = 19,
	NAL_CODED_SLICE_EXT = 20,
	NAL_MAX_TYPE_VALUE = 31
};

struct nal_unit_t {
	enum nal_unit_type_e nal_unit_type;
	u32 nal_ref_idc;
	u32 non_idr_flag;
	u32 priority_id;
	u32 view_id;
	u32 temporal_id;
	u32 anchor_pic_flag;
	u32 inter_view_flag;
};

/*----------------------------------------------------------------------------
    4. _function prototypes
-----------------------------------------------------------------------------*/

u32 h264bsd_decode_nal_unit(struct strm_data_t *p_strm_data,
			    struct nal_unit_t *p_nal_unit);

#endif				/* #ifdef H264HWD_NAL_UNIT_H */
