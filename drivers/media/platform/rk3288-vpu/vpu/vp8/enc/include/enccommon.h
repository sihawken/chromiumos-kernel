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
-----------------------------------------------------------------------------*/

#ifndef __ENC_COMMON_H__
#define __ENC_COMMON_H__

/*------------------------------------------------------------------------------
    1. External compiler flags
-----------------------------------------------------------------------------*/

/* _encoder global definitions
 *
 * _ASSERT_USED     # _asserts enabled
 * _DEBUG_PRINT     # _prints debug information on stdout
 * TRACE_STREAM     # _creates stream trace file
 * TEST_DATA        # _creates test data files
 *
 * _can be defined here or using compiler flags */

/*------------------------------------------------------------------------------
    2. _include headers
-----------------------------------------------------------------------------*/

#include "basetype.h"
#include "ewl.h"

/* _test data generation requires stream trace */
#ifdef TEST_DATA
#ifndef TRACE_STREAM
#define TRACE_STREAM
#endif
#endif

/* _stream tracing requires encdebug.h */
#ifdef TRACE_STREAM
#ifndef H1_HAVE_ENCDEBUG_H
#define H1_HAVE_ENCDEBUG_H
#endif
#endif

#ifdef H1_HAVE_ENCDEBUG_H
#include "encdebug.h"
#else
#define ASSERT(expr)
#define DEBUG_PRINT(args)
#define COMMENT(x)
#define COMMENTMBTYPE(x, y)
#define TRACE_BIT_STREAM(v, n)
#endif

#ifdef H1_HAVE_ENCTRACE_H
#include "enctrace.h"
#endif

/*----------------------------------------------------------------------------
    3. _module defines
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
	NONIDR = 1,		/* coded slice of a non-IDR picture */
	IDR = 5,		/* coded slice of an IDR picture */
	SEI = 6,		/* SEI message */
	SPSET = 7,		/* sequence parameter set */
	PPSET = 8,		/* picture parameter set */
	ENDOFSEQUENCE = 10,	/* end of sequence */
	ENDOFSTREAM = 11,	/* end of stream */
	FILLERDATA = 12,	/* filler data */
	PREFIX = 14,		/* prefix */
	SSPSET = 15,		/* subset sequence parameter set */
	MVC = 20		/* coded slice of a view picture */
};

/* VLC TABLE */
struct table_s {
	s32 value;		/* value of bits  */
	s32 number;		/* number of bits */
};

/* used in stream buffer handling */
struct stream_s {
	u8 *stream;		/* pointer to next byte of stream */
	u32 size;		/* byte size of stream buffer */
	u32 byte_cnt;		/* byte counter */
	u32 bit_cnt;		/* bit counter */
	u32 byte_buffer;	/* byte buffer */
	u32 buffered_bits;	/* amount of bits in byte buffer, [0-7] */
	u32 zero_bytes;		/* amount of consecutive zero bytes */
	s32 overflow;		/* this will signal a buffer overflow */
	u32 emul_cnt;		/* counter for emulation_3_byte, need in SEI */
	s32 *table;		/* video packet or _gob sizes */
	s32 table_size;		/* size of above table */
	s32 table_cnt;		/* table counter of above table */
};

/* _general tools */
#define OUT_OF_RANGE(x, a, b)		\
	((((s32)x) < (a) ? (1) : (0)) || ((x) > (b) ? (1) : (0)))
#define CLIP3(v, min, max)		\
	((v) < (min) ? (min) : ((v) > (max) ? (max) : (v)))

#endif
