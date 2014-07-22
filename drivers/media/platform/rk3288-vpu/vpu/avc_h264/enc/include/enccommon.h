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
--  Description : Encoder common definitions for control code and system model
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

#ifndef __ENC_COMMON_H__
#define __ENC_COMMON_H__

/*----------------------------------------------------------------------------
    1. External compiler flags
-----------------------------------------------------------------------------*/

/* Encoder global definitions
 *
 * _ASSERT_USED     # Asserts enabled
 * _DEBUG_PRINT     # Prints debug information on stdout
 * TRACE_STREAM     # Creates stream trace file
 * TEST_DATA        # Creates test data files
 * MPEG4_HW_VLC_MODE_ENABLED # Control: MPEG-4 ASIC supports VLC mode
 * MPEG4_HW_RLC_MODE_ENABLED # Control: MPEG-4 ASIC supports RLC mode
 * LOEFFLER_DCT              # System: MPEG-4 DCT using SW algorithm
 * LOEFFLER_ASIC_DCT         # System: MPEG-4 DCT using ASIC algorithm
 * LOEFFLER_IDCT             # System: MPEG-4 IDCT using SW algorithm
 * LOEFFLER_ASIC_IDCT        # System: MPEG-4 IDCT using ASIC algorithm
 * SW_QUANT                  # System: MPEG-4 quantization using SW algorithm
 * FIXED_POINT_QUANT         # System: MPEG-4 quantization using ASIC algorithm
 *
 * Can be defined here or using compiler flags */

#define LOEFFLER_ASIC_DCT
#define LOEFFLER_ASIC_IDCT
#define FIXED_POINT_QUANT

/*----------------------------------------------------------------------------
    2. Include headers
-----------------------------------------------------------------------------*/

#include "../../dec/include/basetype.h"
#include "ewl.h"

/* Test data generation requires stream trace */
#ifdef TEST_DATA
#ifndef TRACE_STREAM
#define TRACE_STREAM
#endif
#endif

/* Stream tracing requires encdebug.h */
#ifdef TRACE_STREAM
#ifndef H8270_HAVE_ENCDEBUG_H
#define H8270_HAVE_ENCDEBUG_H
#endif
#endif

#ifdef H8270_HAVE_ENCDEBUG_H
#include "encdebug.h"
#else
#define ASSERT(expr)
#define DEBUG_PRINT(args)
#define COMMENT(x)
#define COMMENTMBTYPE(x, y)
#define TRACE_BIT_STREAM(v, n)
#endif

#ifdef H8270_HAVE_ENCTRACE_H
#include "enctrace.h"
#endif

/*----------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

enum bool_e {
	ENCHW_NOK = -1,
	ENCHW_OK = 0
};

enum true_e {
	ENCHW_NO = 0,
	ENCHW_YES = 1
};

enum nal_unit_type_e {
	NONIDR = 1,		/* Coded slice of a non-IDR picture */
	IDR = 5,		/* Coded slice of an IDR picture */
	SEI = 6,		/* SEI message */
	SPSET = 7,		/* Sequence parameter set */
	PPSET = 8,		/* Picture parameter set */
	ENDOFSEQUENCE = 10,	/* End of sequence */
	ENDOFSTREAM = 11,	/* End of stream */
	FILLERDATA = 12		/* Filler data */
};

/* VLC TABLE */
struct table_s {
	s32 value;		/* Value of bits  */
	s32 number;		/* Number of bits */
};

/* used in stream buffer handling */
struct stream_s {
	u8 *stream;		/* Pointer to next byte of stream */
	u32 size;		/* Byte size of stream buffer */
	u32 byte_cnt;		/* _byte counter */
	u32 bit_cnt;		/* _bit counter */
	u32 byte_buffer;	/* _byte buffer */
	u32 buffered_bits;	/* _amount of bits in byte buffer, [0-7] */
	u32 zero_bytes;		/* _amount of consecutive zero bytes */
	s32 overflow;		/* _this will signal a buffer overflow */
	/* _counter for emulation_3_byte, needed in SEI */
	u32 emul_cnt;
	s32 *table;		/* _video packet or _gob sizes */
	s32 table_size;		/* _size of above table */
	s32 table_cnt;		/* _table counter of above table */
};

/* General tools */
/*#define ABS(x)          ((x) < (0) ? -(x) : (x))
#define MAX(a, b)       ((a) > (b) ?  (a) : (b))
#define MIN(a, b)       ((a) < (b) ?  (a) : (b))
#define SIGN(a)         ((a) < (0) ? (-1) : (1))*/

#endif
