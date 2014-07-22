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

#ifndef H264HWD_STREAM_H
#define H264HWD_STREAM_H

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include "basetype.h"

/*----------------------------------------------------------------------------
    2. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    3. Data types
-----------------------------------------------------------------------------*/

struct strm_data_t {
	/* pointer to start of stream buffer */
	const u8 *p_strm_buff_start;
	/* current read address in stream buffer */
	const u8 *p_strm_curr_pos;
	/* bit position in stream buffer byte */
	u32 bit_pos_in_word;
	/* size of stream buffer (bytes) */
	u32 strm_buff_size;
	/* number of bits read from stream buffer */
	u32 strm_buff_read_bits;
	/* signal the pre-removal of emulation prevention 3 bytes */
	u32 remove_emul3_byte;
	/* counter incremented for each removed byte */
	u32 emul_byte_count;
};

/*----------------------------------------------------------------------------
    4. Function prototypes
-----------------------------------------------------------------------------*/

u32 h264bsd_get_bits(struct strm_data_t *p_strm_data, u32 num_bits);

u32 h264bsd_show_bits(struct strm_data_t *p_strm_data, u32 num_bits);

u32 h264bsd_flush_bits(struct strm_data_t *p_strm_data, u32 num_bits);

u32 h264bsd_is_byte_aligned(struct strm_data_t *);

#endif				/* #ifdef H264HWD_STREAM_H */
