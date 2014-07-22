/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                           --
--                                                                           --
--                   (C) COPYRIGHT 2013 ROCKCHIP PRODUCTS OY                  --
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
----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
-
-    Table of contents
-
-     1. Include headers
-     2. External compiler flags
-     3. Module defines
-     4. Local function prototypes
-     5. Functions
-          h264bsdDecodeNalUnit
-
----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
----------------------------------------------------------------------------*/

#include "../include/h264hwd_nal_unit.h"
#include "../include/h264hwd_util.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. Local function prototypes
----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
-
-    _function name: h264bsd_decode_nal_unit
-
-        functional description:
-            decode NAL unit header information
-
-        inputs:
-            p_strm_data       pointer to stream data structure
-
-        outputs:
-            p_nal_unit        NAL unit header information is stored here
-
-        returns:
-            ROCKCHIP_OK       success
-            ROCKCHIP_NOK      invalid NAL unit header information
-
-----------------------------------------------------------------------------*/

u32 h264bsd_decode_nal_unit(struct strm_data_t *p_strm_data,
	struct nal_unit_t *p_nal_unit)
{
	u32 tmp;

	ASSERT(p_strm_data);
	ASSERT(p_nal_unit);
	ASSERT(p_strm_data->bit_pos_in_word == 0);

	memset(p_nal_unit, 0, sizeof(struct nal_unit_t));

	/* forbidden_zero_bit (not checked to be zero, errors ignored) */
	tmp = h264bsd_get_bits(p_strm_data, 1);
	/* assuming that NAL unit starts from byte boundary, don't
	   have to check following 7 bits for END_OF_STREAM */
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;

	tmp = h264bsd_get_bits(p_strm_data, 2);
	p_nal_unit->nal_ref_idc = tmp;

	tmp = h264bsd_get_bits(p_strm_data, 5);
	p_nal_unit->nal_unit_type = (enum nal_unit_type_e) tmp;

	VPU_DRV_DBG("NAL TYPE %d\n", tmp);

	/* data partitioning NAL units not supported */
	if ((tmp == NAL_CODED_SLICE_DP_A) ||
	    (tmp == NAL_CODED_SLICE_DP_B) || (tmp == NAL_CODED_SLICE_DP_C)) {
		VPU_DRV_ERR("DP slices not allowed!!!");
		return ROCKCHIP_NOK;
	}

	/* nal_ref_idc shall not be zero for these nal_unit_types */
	if (((tmp == NAL_SEQ_PARAM_SET) || (tmp == NAL_PIC_PARAM_SET) ||
	     (tmp == NAL_CODED_SLICE_IDR)) && (p_nal_unit->nal_ref_idc == 0)) {
		VPU_DRV_ERR("nal_ref_idc shall not be zero!!!");
		return ROCKCHIP_NOK;
	}
	/* nal_ref_idc shall be zero for these nal_unit_types */
	else if (((tmp == NAL_SEI) || (tmp == NAL_ACCESS_UNIT_DELIMITER) ||
		  (tmp == NAL_END_OF_SEQUENCE) || (tmp == NAL_END_OF_STREAM) ||
		  (tmp == NAL_FILLER_DATA)) && (p_nal_unit->nal_ref_idc != 0)) {
		VPU_DRV_ERR("nal_ref_idc shall be zero!!!");
		return ROCKCHIP_NOK;
	}

	if (p_nal_unit->nal_unit_type == NAL_PREFIX ||
	    p_nal_unit->nal_unit_type == NAL_CODED_SLICE_EXT) {
		/* svc_extension_flag */
		tmp = h264bsd_get_bits(p_strm_data, 1);
		tmp = h264bsd_get_bits(p_strm_data, 1);
		p_nal_unit->non_idr_flag = tmp;
		tmp = h264bsd_get_bits(p_strm_data, 6);
		p_nal_unit->priority_id = tmp;
		tmp = h264bsd_get_bits(p_strm_data, 10);
		p_nal_unit->view_id = tmp;
		tmp = h264bsd_get_bits(p_strm_data, 3);
		p_nal_unit->temporal_id = tmp;
		tmp = h264bsd_get_bits(p_strm_data, 1);
		p_nal_unit->anchor_pic_flag = tmp;
		tmp = h264bsd_get_bits(p_strm_data, 1);
		p_nal_unit->inter_view_flag = tmp;
		/* reserved_one_bit */
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
	}

	return ROCKCHIP_OK;
}
