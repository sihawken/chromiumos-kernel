/*----------------------------------------------------------------------------
--                                                                           --
--       _this software is confidential and proprietary and may be used      --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2006 ROCKCHIP PRODUCTS OY                 --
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

/*----------------------------------------------------------------------------
-
-    Table of contents
-
-    1. Include headers
-    2. Module defines
-    3. Data types
-    4. Function prototypes
-
-----------------------------------------------------------------------------*/

#ifndef H264HWD_PIC_ORDER_CNT_H
#define H264HWD_PIC_ORDER_CNT_H

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include "basetype.h"
#include "h264hwd_seq_param_set.h"
#include "h264hwd_slice_header.h"
#include "h264hwd_nal_unit.h"

/*----------------------------------------------------------------------------
    2. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    3. Data types
-----------------------------------------------------------------------------*/

/* structure to store information computed for previous picture, needed for
 * POC computation of a picture. Two first fields for POC type 0, last two
 * for types 1 and 2 */
struct poc_storage_t {
	u32 prev_pic_order_cnt_lsb;
	s32 prev_pic_order_cnt_msb;
	u32 prev_frame_num;
	u32 prev_frame_num_offset;
	u32 contains_mmco5;
	s32 pic_order_cnt[2];
	s32 minus_poc;
};

/*----------------------------------------------------------------------------
    4. Function prototypes
-----------------------------------------------------------------------------*/

void h264bsd_decode_pic_order_cnt(struct poc_storage_t *poc,
				  const struct seq_param_set_t *sps,
				  const struct slice_header_t *slice_header,
				  const struct nal_unit_t *p_nal_unit);

#endif				/* #ifdef H264HWD_PIC_ORDER_CNT_H */
