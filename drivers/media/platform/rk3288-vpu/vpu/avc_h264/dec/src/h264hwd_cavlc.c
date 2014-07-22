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
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------

    _table of contents

     1. _include headers
     2. _external compiler flags
     3. _module defines
     4. _local function prototypes
     5. _functions
	  h264bsd_decode_slice_header
	  _num_slice_group_change_cycle_bits
	  _ref_pic_list_reordering
	  _dec_ref_pic_marking
	  _check_pps_id
	  _check_frame_num
	  _check_idr_pic_id
	  _check_pic_order_cnt_lsb
	  _check_delta_pic_order_cnt_bottom
	  _check_delta_pic_order_cnt
	  _check_redundant_pic_cnt

-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include <linux/printk.h>
#include <linux/vmalloc.h>

#include "../include/h264hwd_slice_header.h"
#include "../include/h264hwd_util.h"
#include "../include/h264hwd_vlc.h"
#include "../include/h264hwd_nal_unit.h"
#include "../include/h264hwd_dpb.h"
#include "../include/dwl.h"
/*#include "stdlib.h"*/

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. Local function prototypes
-----------------------------------------------------------------------------*/
#define H264BSD_DECODE_CAVLC_ENABLE		1
#define H264_CAVLC_CREAT_STREAM_ENABLE		1

/*----------------struct VLC-CREAT-STREAM------------------------------------*/
#define	EXP_SKIP_RUN			0
#define	EXP_MB_TYPE			(EXP_SKIP_RUN + 1)
#define	EXP_REF_IDX_L0			(EXP_MB_TYPE + 1)
#define	EXP_REF_IDX_L1			(EXP_REF_IDX_L0 + 1)
#define	EXP_MVD_X			(EXP_REF_IDX_L1 + 1)
#define	EXP_MVD_Y			(EXP_MVD_X + 1)
#define	EXP_CBP				(EXP_MVD_Y + 1)
#define	EXP_QP_DELTA			(EXP_CBP + 1)
#define	EXP_COEFF_TOKEN_CB		(EXP_QP_DELTA + 1)
#define	EXP_COEFF_TOKEN_CR		(EXP_COEFF_TOKEN_CB + 1)
#define	EXP_PREFIX_LEVEL_CB		(EXP_COEFF_TOKEN_CR + 1)
#define	EXP_PREFIX_LEVEL_CR		(EXP_PREFIX_LEVEL_CB + 1)
#define	EXP_TOTAL_ZEROS_CB		(EXP_PREFIX_LEVEL_CR + 1)
#define	EXP_TOTAL_ZEROS_CR		(EXP_TOTAL_ZEROS_CB + 1)	/*12*/
#define	TERMINATE_BIT			(EXP_TOTAL_ZEROS_CR + 1)	/*12*/

#define TOTRUN_NUM	15

/*!
 ***********************************************************************
 * \brief
 *    main function for TML decoder
 ***********************************************************************
 */
const unsigned char NCBP_test[2][48][2] = {
	{/* 0  1  2  3  4  5  6  7  8  9  10  11*/
		{15, 0}, {0, 1}, {7, 2}, {11, 4}, {13, 8}, {14, 3}, {3, 5},
		{5, 10}, {10, 12}, {12, 15}, {1, 7}, {2, 11}, {4, 13},
		{8, 14}, {6, 6}, {9, 9}, {0, 0}, {0, 0}, {0, 0}, {0, 0},
		{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0},
		{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0},
		{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0},
		{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}
	},
	{
		{47, 0}, {31, 16}, {15, 1}, {0, 2}, {23, 4}, {27, 8},
		{29, 32}, {30, 3}, {7, 5}, {11, 10}, {13, 12}, {14, 15},
		{39, 47}, {43, 7}, {45, 11}, {46, 13}, {16, 14}, {3, 6},
		{5, 9}, {10, 31}, {12, 35}, {19, 37}, {21, 42}, {26, 44},
		{28, 33}, {35, 34}, {37, 36}, {42, 40}, {44, 39}, {1, 43},
		{2, 45}, {4, 46}, {8, 17}, {17, 18}, {18, 20}, {20, 24},
		{24, 19}, {6, 21}, {9, 26}, {22, 28}, {25, 23}, {32, 27},
		{33, 29}, {34, 30}, {36, 22}, {40, 25}, {38, 38}, {41, 41}
	}
};

static const int lentab_coeff_token[3][4][17] = {
	/*YUV420*/
	{
		{2, 6, 6, 6, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
		{0, 1, 6, 7, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
		{0, 0, 3, 7, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
		{0, 0, 0, 6, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}
	},
	/*YUV422*/
	{
		{1, 7, 7, 9, 9, 10, 11, 12, 13, 0, 0, 0, 0, 0, 0, 0, 0},
		{0, 2, 7, 7, 9, 10, 11, 12, 12, 0, 0, 0, 0, 0, 0, 0, 0},
		{0, 0, 3, 7, 7, 9, 10, 11, 12, 0, 0, 0, 0, 0, 0, 0, 0},
		{0, 0, 0, 5, 6, 7, 7, 10, 11, 0, 0, 0, 0, 0, 0, 0, 0}
	},
	/*YUV444*/
	{
		{1, 6, 8, 9, 10, 11, 13, 13, 13, 14, 14, 15, 15, 16, 16,
			16, 16},
		{0, 2, 6, 8, 9, 10, 11, 13, 13, 14, 14, 15, 15, 15, 16,
			16, 16},
		{0, 0, 3, 7, 8, 9, 10, 11, 13, 13, 14, 14, 15, 15, 16, 16, 16},
		{0, 0, 0, 5, 6, 7, 8, 9, 10, 11, 13, 14, 14, 15, 15, 16, 16}
	}
};

static const int codtab_coeff_token[3][4][17] = {
	/*YUV420*/
	{
		{1, 7, 4, 3, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
		{0, 1, 6, 3, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
		{0, 0, 1, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
		{0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}
	},
	/*YUV422*/
	{
		{1, 15, 14, 7, 6, 7, 7, 7, 7, 0, 0, 0, 0, 0, 0, 0, 0},
		{0, 1, 13, 12, 5, 6, 6, 6, 5, 0, 0, 0, 0, 0, 0, 0, 0},
		{0, 0, 1, 11, 10, 4, 5, 5, 4, 0, 0, 0, 0, 0, 0, 0, 0},
		{0, 0, 0, 1, 1, 9, 8, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0}
	},
	/*YUV444*/
	{
		{1, 5, 7, 7, 7, 7, 15, 11, 8, 15, 11, 15, 11, 15, 11, 7, 4},
		{0, 1, 4, 6, 6, 6, 6, 14, 10, 14, 10, 14, 10, 1, 14, 10, 6},
		{0, 0, 1, 5, 5, 5, 5, 5, 13, 9, 13, 9, 13, 9, 13, 9, 5},
		{0, 0, 0, 3, 3, 4, 4, 4, 4, 4, 12, 12, 8, 12, 8, 12, 8}
	}

};

static const int lentab_totalzeros[3][TOTRUN_NUM][16] = {
	/*YUV420*/
	{
		{1, 2, 3, 3},
		{1, 2, 2},
		{1, 1}
	},
	/*YUV422*/
	{
		{1, 3, 3, 4, 4, 4, 5, 5},
		{3, 2, 3, 3, 3, 3, 3},
		{3, 3, 2, 2, 3, 3},
		{3, 2, 2, 2, 3},
		{2, 2, 2, 2},
		{2, 2, 1},
		{1, 1}
	},
	/*YUV444*/
	{
		{1, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 9},
		{3, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 6, 6, 6, 6},
		{4, 3, 3, 3, 4, 4, 3, 3, 4, 5, 5, 6, 5, 6},
		{5, 3, 4, 4, 3, 3, 3, 4, 3, 4, 5, 5, 5},
		{4, 4, 4, 3, 3, 3, 3, 3, 4, 5, 4, 5},
		{6, 5, 3, 3, 3, 3, 3, 3, 4, 3, 6},
		{6, 5, 3, 3, 3, 2, 3, 4, 3, 6},
		{6, 4, 5, 3, 2, 2, 3, 3, 6},
		{6, 6, 4, 2, 2, 3, 2, 5},
		{5, 5, 3, 2, 2, 2, 4},
		{4, 4, 3, 3, 1, 3},
		{4, 4, 2, 1, 3},
		{3, 3, 1, 2},
		{2, 2, 1},
		{1, 1}
	}
};

static const int codtab_totalzeros[3][TOTRUN_NUM][16] = {
	/*YUV420*/
	{
		{1, 1, 1, 0},
		{1, 1, 0},
		{1, 0}
	},
	/*YUV422*/
	{
		{1, 2, 3, 2, 3, 1, 1, 0},
		{0, 1, 1, 4, 5, 6, 7},
		{0, 1, 1, 2, 6, 7},
		{6, 0, 1, 2, 7},
		{0, 1, 2, 3},
		{0, 1, 1},
		{0, 1}
	},
	/*YUV444*/
	{
		{1, 3, 2, 3, 2, 3, 2, 3, 2, 3, 2, 3, 2, 3, 2, 1},
		{7, 6, 5, 4, 3, 5, 4, 3, 2, 3, 2, 3, 2, 1, 0},
		{5, 7, 6, 5, 4, 3, 4, 3, 2, 3, 2, 1, 1, 0},
		{3, 7, 5, 4, 6, 5, 4, 3, 3, 2, 2, 1, 0},
		{5, 4, 3, 7, 6, 5, 4, 3, 2, 1, 1, 0},
		{1, 1, 7, 6, 5, 4, 3, 2, 1, 1, 0},
		{1, 1, 5, 4, 3, 3, 2, 1, 1, 0},
		{1, 1, 1, 3, 3, 2, 2, 1, 0},
		{1, 0, 1, 3, 2, 1, 1, 1,},
		{1, 0, 1, 3, 2, 1, 1,},
		{0, 1, 1, 2, 1, 3},
		{0, 1, 1, 1, 1},
		{0, 1, 1, 1},
		{0, 1, 1},
		{0, 1}
	}
};

/*----------------struct VLC-CREAT-STREAM------------------------------------*/

/*----------------struct VLC-DECODER-----------------------------------------*/
#define VLC_TYPE int16_t

struct VLC {
	int bits;
	VLC_TYPE(*table)[2];	/*/< code, bits*/
	int table_size, table_allocated;
};

struct _vl_ccode {
	uint8_t bits;
	uint16_t symbol;
	/** codeword, with the first bit-to-be-read in the msb
	 * (even if intended for a little-endian bitstream reader) */
	uint32_t code;
};

static const uint8_t golomb_to_inter_cbp_gray[16] = {
	0, 1, 2, 4, 8, 3, 5, 10, 12, 15, 7, 11, 13, 14, 6, 9,
};

static const uint8_t golomb_to_intra4x4_cbp_gray[16] = {
	15, 0, 7, 11, 13, 14, 3, 5, 10, 12, 1, 2, 4, 8, 6, 9,
};

static const uint8_t chroma_dc_coeff_token_len[4 * 5] = {
	2, 0, 0, 0,
	6, 1, 0, 0,
	6, 6, 3, 0,
	6, 7, 7, 6,
	6, 8, 8, 7,
};

static const uint8_t chroma_dc_coeff_token_bits[4 * 5] = {
	1, 0, 0, 0,
	7, 1, 0, 0,
	4, 6, 1, 0,
	3, 3, 2, 5,
	2, 3, 2, 0,
};

static const uint8_t coeff_token_len[4][4 * 17] = {
	{
	 1, 0, 0, 0,
	 6, 2, 0, 0, 8, 6, 3, 0, 9, 8, 7, 5, 10, 9, 8, 6,
	 11, 10, 9, 7, 13, 11, 10, 8, 13, 13, 11, 9, 13, 13, 13, 10,
	 14, 14, 13, 11, 14, 14, 14, 13, 15, 15, 14, 14, 15, 15, 15, 14,
	 16, 15, 15, 15, 16, 16, 16, 15, 16, 16, 16, 16, 16, 16, 16, 16,
	 },
	{
	 2, 0, 0, 0,
	 6, 2, 0, 0, 6, 5, 3, 0, 7, 6, 6, 4, 8, 6, 6, 4,
	 8, 7, 7, 5, 9, 8, 8, 6, 11, 9, 9, 6, 11, 11, 11, 7,
	 12, 11, 11, 9, 12, 12, 12, 11, 12, 12, 12, 11, 13, 13, 13, 12,
	 13, 13, 13, 13, 13, 14, 13, 13, 14, 14, 14, 13, 14, 14, 14, 14,
	 },
	{
	 4, 0, 0, 0,
	 6, 4, 0, 0, 6, 5, 4, 0, 6, 5, 5, 4, 7, 5, 5, 4,
	 7, 5, 5, 4, 7, 6, 6, 4, 7, 6, 6, 4, 8, 7, 7, 5,
	 8, 8, 7, 6, 9, 8, 8, 7, 9, 9, 8, 8, 9, 9, 9, 8,
	 10, 9, 9, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10,
	 },
	{
	 6, 0, 0, 0,
	 6, 6, 0, 0, 6, 6, 6, 0, 6, 6, 6, 6, 6, 6, 6, 6,
	 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6,
	 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6,
	 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6,
	 }
};

static const uint8_t coeff_token_bits[4][4 * 17] = {
	{
	 1, 0, 0, 0,
	 5, 1, 0, 0, 7, 4, 1, 0, 7, 6, 5, 3, 7, 6, 5, 3,
	 7, 6, 5, 4, 15, 6, 5, 4, 11, 14, 5, 4, 8, 10, 13, 4,
	 15, 14, 9, 4, 11, 10, 13, 12, 15, 14, 9, 12, 11, 10, 13, 8,
	 15, 1, 9, 12, 11, 14, 13, 8, 7, 10, 9, 12, 4, 6, 5, 8,
	 },
	{
	 3, 0, 0, 0,
	 11, 2, 0, 0, 7, 7, 3, 0, 7, 10, 9, 5, 7, 6, 5, 4,
	 4, 6, 5, 6, 7, 6, 5, 8, 15, 6, 5, 4, 11, 14, 13, 4,
	 15, 10, 9, 4, 11, 14, 13, 12, 8, 10, 9, 8, 15, 14, 13, 12,
	 11, 10, 9, 12, 7, 11, 6, 8, 9, 8, 10, 1, 7, 6, 5, 4,
	 },
	{
	 15, 0, 0, 0,
	 15, 14, 0, 0, 11, 15, 13, 0, 8, 12, 14, 12, 15, 10, 11, 11,
	 11, 8, 9, 10, 9, 14, 13, 9, 8, 10, 9, 8, 15, 14, 13, 13,
	 11, 14, 10, 12, 15, 10, 13, 12, 11, 14, 9, 12, 8, 10, 13, 8,
	 13, 7, 9, 12, 9, 12, 11, 10, 5, 8, 7, 6, 1, 4, 3, 2,
	 },
	{
	 3, 0, 0, 0,
	 0, 1, 0, 0, 4, 5, 6, 0, 8, 9, 10, 11, 12, 13, 14, 15,
	 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31,
	 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47,
	 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63,
	 }
};

static const uint8_t total_zeros_len[16][16] = {
	{1, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 9},
	{3, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 6, 6, 6, 6},
	{4, 3, 3, 3, 4, 4, 3, 3, 4, 5, 5, 6, 5, 6},
	{5, 3, 4, 4, 3, 3, 3, 4, 3, 4, 5, 5, 5},
	{4, 4, 4, 3, 3, 3, 3, 3, 4, 5, 4, 5},
	{6, 5, 3, 3, 3, 3, 3, 3, 4, 3, 6},
	{6, 5, 3, 3, 3, 2, 3, 4, 3, 6},
	{6, 4, 5, 3, 2, 2, 3, 3, 6},
	{6, 6, 4, 2, 2, 3, 2, 5},
	{5, 5, 3, 2, 2, 2, 4},
	{4, 4, 3, 3, 1, 3},
	{4, 4, 2, 1, 3},
	{3, 3, 1, 2},
	{2, 2, 1},
	{1, 1},
};

static const uint8_t total_zeros_bits[16][16] = {
	{1, 3, 2, 3, 2, 3, 2, 3, 2, 3, 2, 3, 2, 3, 2, 1},
	{7, 6, 5, 4, 3, 5, 4, 3, 2, 3, 2, 3, 2, 1, 0},
	{5, 7, 6, 5, 4, 3, 4, 3, 2, 3, 2, 1, 1, 0},
	{3, 7, 5, 4, 6, 5, 4, 3, 3, 2, 2, 1, 0},
	{5, 4, 3, 7, 6, 5, 4, 3, 2, 1, 1, 0},
	{1, 1, 7, 6, 5, 4, 3, 2, 1, 1, 0},
	{1, 1, 5, 4, 3, 3, 2, 1, 1, 0},
	{1, 1, 1, 3, 3, 2, 2, 1, 0},
	{1, 0, 1, 3, 2, 1, 1, 1},
	{1, 0, 1, 3, 2, 1, 1},
	{0, 1, 1, 2, 1, 3},
	{0, 1, 1, 1, 1},
	{0, 1, 1, 1},
	{0, 1, 1},
	{0, 1},
};

static const uint8_t chroma_dc_total_zeros_len[3][4] = {
	{1, 2, 3, 3,},
	{1, 2, 2, 0,},
	{1, 1, 0, 0,},
};

static const uint8_t chroma_dc_total_zeros_bits[3][4] = {
	{1, 1, 1, 0,},
	{1, 1, 0, 0,},
	{1, 0, 0, 0,},
};

static const uint8_t chroma422_dc_total_zeros_len[7][8] = {
	{1, 3, 3, 4, 4, 4, 5, 5},
	{3, 2, 3, 3, 3, 3, 3},
	{3, 3, 2, 2, 3, 3},
	{3, 2, 2, 2, 3},
	{2, 2, 2, 2},
	{2, 2, 1},
	{1, 1},
};

static const uint8_t chroma422_dc_total_zeros_bits[7][8] = {
	{1, 2, 3, 2, 3, 1, 1, 0},
	{0, 1, 1, 4, 5, 6, 7},
	{0, 1, 1, 2, 6, 7},
	{6, 0, 1, 2, 7},
	{0, 1, 2, 3},
	{0, 1, 1},
	{0, 1},
};

static const uint8_t run_len[7][16] = {
	{1, 1},
	{1, 2, 2},
	{2, 2, 2, 2},
	{2, 2, 2, 3, 3},
	{2, 2, 3, 3, 3, 3},
	{2, 3, 3, 3, 3, 3, 3},
	{3, 3, 3, 3, 3, 3, 3, 4, 5, 6, 7, 8, 9, 10, 11},
};

static const uint8_t run_bits[7][16] = {
	{1, 0},
	{1, 1, 0},
	{3, 2, 1, 0},
	{3, 2, 1, 1, 0},
	{3, 2, 3, 2, 1, 0},
	{3, 0, 1, 3, 2, 5, 4},
	{7, 6, 5, 4, 3, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1},
};

static struct VLC coeff_token_vlc[4];
static VLC_TYPE coeff_token_vlc_tables[520 + 332 + 280 + 256][2];
static const int coeff_token_vlc_tables_size[4] = { 520, 332, 280, 256 };

static struct VLC chroma_dc_coeff_token_vlc;
static VLC_TYPE chroma_dc_coeff_token_vlc_table[256][2];
static const int chroma_dc_coeff_token_vlc_table_size = 256;

static struct VLC total_zeros_vlc[15];
static VLC_TYPE total_zeros_vlc_tables[15][512][2];
static const int total_zeros_vlc_tables_size = 512;

static struct VLC chroma_dc_total_zeros_vlc[3];
static VLC_TYPE chroma_dc_total_zeros_vlc_tables[3][8][2];
static const int chroma_dc_total_zeros_vlc_tables_size = 8;

static struct VLC run_vlc[6];
static VLC_TYPE run_vlc_tables[6][8][2];
static const int run_vlc_tables_size = 8;

static struct VLC run7_vlc;
static VLC_TYPE run7_vlc_table[96][2];
static const int run7_vlc_table_size = 96;

#define CHROMA_DC_COEFF_TOKEN_VLC_BITS 8
#define CHROMA422_DC_COEFF_TOKEN_VLC_BITS 13
#define COEFF_TOKEN_VLC_BITS           8
#define TOTAL_ZEROS_VLC_BITS           9
#define CHROMA_DC_TOTAL_ZEROS_VLC_BITS 3
#define CHROMA422_DC_TOTAL_ZEROS_VLC_BITS 5
#define RUN_VLC_BITS                   3
#define RUN7_VLC_BITS                  6

#define LUMA_DC_BLOCK_INDEX   48
#define CHROMA_DC_BLOCK_INDEX 49

#define LEVEL_TAB_BITS 8
static int8_t cavlc_level_tab[7][1 << LEVEL_TAB_BITS][2];

#define INIT_VLC_LE         2
#define INIT_VLC_USE_NEW_STATIC 4

#define FFMAX(a, b)	((a) > (b) ? (a) : (b))
#define FFMIN(a, b)	((a) > (b) ? (b) : (a))

#define init_vlc(vlc, nb_bits, nb_codes, \
		bits, bits_wrap, bits_size, \
		codes, codes_wrap, codes_size, \
		flags) \
		ff_init_vlc_sparse(vlc, nb_bits, nb_codes, \
			bits, bits_wrap, bits_size, \
			codes, codes_wrap, codes_size, \
			NULL, 0, 0, flags)

/* this table must be here because scan8[constant]
   must be known at compiletime*/
static const uint8_t scan8[16 * 3 + 3] = {
	4 + 1 * 8, 5 + 1 * 8, 4 + 2 * 8, 5 + 2 * 8,
	6 + 1 * 8, 7 + 1 * 8, 6 + 2 * 8, 7 + 2 * 8,
	4 + 3 * 8, 5 + 3 * 8, 4 + 4 * 8, 5 + 4 * 8,
	6 + 3 * 8, 7 + 3 * 8, 6 + 4 * 8, 7 + 4 * 8,
	4 + 6 * 8, 5 + 6 * 8, 4 + 7 * 8, 5 + 7 * 8,
	6 + 6 * 8, 7 + 6 * 8, 6 + 7 * 8, 7 + 7 * 8,
	4 + 8 * 8, 5 + 8 * 8, 4 + 9 * 8, 5 + 9 * 8,
	6 + 8 * 8, 7 + 8 * 8, 6 + 9 * 8, 7 + 9 * 8,
	4 + 11 * 8, 5 + 11 * 8, 4 + 12 * 8, 5 + 12 * 8,
	6 + 11 * 8, 7 + 11 * 8, 6 + 12 * 8, 7 + 12 * 8,
	4 + 13 * 8, 5 + 13 * 8, 4 + 14 * 8, 5 + 14 * 8,
	6 + 13 * 8, 7 + 13 * 8, 6 + 14 * 8, 7 + 14 * 8,
	0 + 0 * 8, 0 + 5 * 8, 0 + 10 * 8
};

const uint8_t ff_log2_tab[256] = {
	0, 0, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4,
	4, 4, 4, 4, 4, 4, 4, 4,
	5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5,
	5, 5, 5, 5, 5, 5, 5, 5,
	6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6,
	6, 6, 6, 6, 6, 6, 6, 6,
	6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6,
	6, 6, 6, 6, 6, 6, 6, 6,
	7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,
	7, 7, 7, 7, 7, 7, 7, 7,
	7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,
	7, 7, 7, 7, 7, 7, 7, 7,
	7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,
	7, 7, 7, 7, 7, 7, 7, 7,
	7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,
	7, 7, 7, 7, 7, 7, 7, 7
};

uint8_t ff_reverse[256] = {
	0x00, 0x80, 0x40, 0xC0, 0x20, 0xA0, 0x60, 0xE0, 0x10, 0x90, 0x50, 0xD0,
	0x30, 0xB0, 0x70, 0xF0,
	0x08, 0x88, 0x48, 0xC8, 0x28, 0xA8, 0x68, 0xE8, 0x18, 0x98, 0x58, 0xD8,
	0x38, 0xB8, 0x78, 0xF8,
	0x04, 0x84, 0x44, 0xC4, 0x24, 0xA4, 0x64, 0xE4, 0x14, 0x94, 0x54, 0xD4,
	0x34, 0xB4, 0x74, 0xF4,
	0x0C, 0x8C, 0x4C, 0xCC, 0x2C, 0xAC, 0x6C, 0xEC, 0x1C, 0x9C, 0x5C, 0xDC,
	0x3C, 0xBC, 0x7C, 0xFC,
	0x02, 0x82, 0x42, 0xC2, 0x22, 0xA2, 0x62, 0xE2, 0x12, 0x92, 0x52, 0xD2,
	0x32, 0xB2, 0x72, 0xF2,
	0x0A, 0x8A, 0x4A, 0xCA, 0x2A, 0xAA, 0x6A, 0xEA, 0x1A, 0x9A, 0x5A, 0xDA,
	0x3A, 0xBA, 0x7A, 0xFA,
	0x06, 0x86, 0x46, 0xC6, 0x26, 0xA6, 0x66, 0xE6, 0x16, 0x96, 0x56, 0xD6,
	0x36, 0xB6, 0x76, 0xF6,
	0x0E, 0x8E, 0x4E, 0xCE, 0x2E, 0xAE, 0x6E, 0xEE, 0x1E, 0x9E, 0x5E, 0xDE,
	0x3E, 0xBE, 0x7E, 0xFE,
	0x01, 0x81, 0x41, 0xC1, 0x21, 0xA1, 0x61, 0xE1, 0x11, 0x91, 0x51, 0xD1,
	0x31, 0xB1, 0x71, 0xF1,
	0x09, 0x89, 0x49, 0xC9, 0x29, 0xA9, 0x69, 0xE9, 0x19, 0x99, 0x59, 0xD9,
	0x39, 0xB9, 0x79, 0xF9,
	0x05, 0x85, 0x45, 0xC5, 0x25, 0xA5, 0x65, 0xE5, 0x15, 0x95, 0x55, 0xD5,
	0x35, 0xB5, 0x75, 0xF5,
	0x0D, 0x8D, 0x4D, 0xCD, 0x2D, 0xAD, 0x6D, 0xED, 0x1D, 0x9D, 0x5D, 0xDD,
	0x3D, 0xBD, 0x7D, 0xFD,
	0x03, 0x83, 0x43, 0xC3, 0x23, 0xA3, 0x63, 0xE3, 0x13, 0x93, 0x53, 0xD3,
	0x33, 0xB3, 0x73, 0xF3,
	0x0B, 0x8B, 0x4B, 0xCB, 0x2B, 0xAB, 0x6B, 0xEB, 0x1B, 0x9B, 0x5B, 0xDB,
	0x3B, 0xBB, 0x7B, 0xFB,
	0x07, 0x87, 0x47, 0xC7, 0x27, 0xA7, 0x67, 0xE7, 0x17, 0x97, 0x57, 0xD7,
	0x37, 0xB7, 0x77, 0xF7,
	0x0F, 0x8F, 0x4F, 0xCF, 0x2F, 0xAF, 0x6F, 0xEF, 0x1F, 0x9F, 0x5F, 0xDF,
	0x3F, 0xBF, 0x7F, 0xFF,
};

static const uint8_t golomb_to_intra4x4_cbp[48] = {
	47, 31, 15, 0, 23, 27, 29, 30, 7, 11, 13, 14, 39, 43, 45, 46,
	16, 3, 5, 10, 12, 19, 21, 26, 28, 35, 37, 42, 44, 1, 2, 4,
	8, 17, 18, 20, 24, 6, 9, 22, 25, 32, 33, 34, 36, 40, 38, 41
};

static const uint8_t golomb_to_inter_cbp[48] = {
	0, 16, 1, 2, 4, 8, 32, 3, 5, 10, 12, 15, 47, 7, 11, 13,
	14, 6, 9, 31, 35, 37, 42, 44, 33, 34, 36, 40, 39, 43, 45, 46,
	17, 18, 20, 24, 19, 21, 26, 28, 23, 27, 29, 30, 22, 25, 38, 41
};

/* struct VLC decoding */
#define GET_DATA(v, table, i, wrap, size) \
	{ \
		const uint8_t *ptr = (const uint8_t *)table + i * wrap; \
		switch (size) { \
		case 1: \
			v = *(const uint8_t *)ptr; \
			break; \
		case 2: \
			v = *(const uint16_t *)ptr; \
			break; \
		default: \
			v = *(const uint32_t *)ptr; \
			break; \
		} \
	}
/*---------------struct VLC-DECODER------------------------------------------*/

/*---------------MB-TYPE-DEFINE----------------------------------------------*/
#define MB_TYPE_INTR_a4x4   0x0001
#define MB_TYPE_INTR_a16x16 0x0002	/*FIXME H.264-specific*/
#define MB_TYPE_INTRA_PCM  0x0004	/*FIXME H.264-specific*/
#define MB_TYPE_16x16      0x0008
#define MB_TYPE_16x8       0x0010
#define MB_TYPE_8x16       0x0020
#define MB_TYPE_8x8        0x0040
#define MB_TYPE_INTERLACED 0x0080
#define MB_TYPE_DIRECT2    0x0100	/*FIXME*/
#define MB_TYPE_ACPRED     0x0200
#define MB_TYPE_GMC        0x0400
#define MB_TYPE_SKIP       0x0800
#define MB_TYPE_P0L0       0x1000
#define MB_TYPE_P1L0       0x2000
#define MB_TYPE_P0L1       0x4000
#define MB_TYPE_P1L1       0x8000
#define MB_TYPE_L0         (MB_TYPE_P0L0 | MB_TYPE_P1L0)
#define MB_TYPE_L1         (MB_TYPE_P0L1 | MB_TYPE_P1L1)
#define MB_TYPE_L0L1       (MB_TYPE_L0   | MB_TYPE_L1)
#define MB_TYPE_QUANT      0x00010000
#define MB_TYPE_CBP        0x00020000

/*default mb_type if there is just one type*/
#define MB_TYPE_INTRA MB_TYPE_INTR_a4x4
#define IS_INTR_a4x4(a)   ((a)&MB_TYPE_INTR_a4x4)
#define IS_INTR_a16x16(a) ((a)&MB_TYPE_INTR_a16x16)
#define IS_PCM(a)        ((a)&MB_TYPE_INTRA_PCM)
#define IS_INTRA(a)      ((a)&7)
#define IS_INTER(a)      ((a)& \
			  (MB_TYPE_16x16| \
			  MB_TYPE_16x8| \
			   MB_TYPE_8x16| \
			   MB_TYPE_8x8))
#define IS_SKIP(a)       ((a)&MB_TYPE_SKIP)
#define IS_INTRA_PCM(a)  ((a)&MB_TYPE_INTRA_PCM)
#define IS_INTERLACED(a) ((a)&MB_TYPE_INTERLACED)
#define IS_DIRECT(a)     ((a)&MB_TYPE_DIRECT2)
#define IS_GMC(a)        ((a)&MB_TYPE_GMC)
#define IS_16X16(a)      ((a)&MB_TYPE_16x16)
#define IS_16X8(a)       ((a)&MB_TYPE_16x8)
#define IS_8X16(a)       ((a)&MB_TYPE_8x16)
#define IS_8X8(a)        ((a)&MB_TYPE_8x8)
#define IS_SUB_8X8(a)    ((a)&MB_TYPE_16x16)	/*note reused*/
#define IS_SUB_8X4(a)    ((a)&MB_TYPE_16x8)	/*note reused*/
#define IS_SUB_4X8(a)    ((a)&MB_TYPE_8x16)	/*note reused*/
#define IS_SUB_4X4(a)    ((a)&MB_TYPE_8x8)	/*note reused*/
#define IS_ACPRED(a)     ((a)&MB_TYPE_ACPRED)
#define IS_QUANT(a)      ((a)&MB_TYPE_QUANT)

#define IS_DIR(a, part, list) ((a) & (MB_TYPE_P0L0<<((part)+2*(list))))

#define MB_TYPE_REF0       MB_TYPE_ACPRED/* dirty but it fits in 16 bit*/
#define MB_TYPE_8x8DCT     0x01000000
#define IS_REF0(a)         ((a) & MB_TYPE_REF0)
#define IS_8x8DCT(a)       ((a) & MB_TYPE_8x8DCT)

struct _p_mb_info {
	uint16_t type;
	uint8_t partition_count;
};

static const struct _p_mb_info b_mb_type_info[23] = {
	{MB_TYPE_DIRECT2 | MB_TYPE_L0L1, 1,},
	{MB_TYPE_16x16 | MB_TYPE_P0L0, 1,},
	{MB_TYPE_16x16 | MB_TYPE_P0L1, 1,},
	{MB_TYPE_16x16 | MB_TYPE_P0L0 | MB_TYPE_P0L1, 1,},
	{MB_TYPE_16x8 | MB_TYPE_P0L0 | MB_TYPE_P1L0, 2,},
	{MB_TYPE_8x16 | MB_TYPE_P0L0 | MB_TYPE_P1L0, 2,},
	{MB_TYPE_16x8 | MB_TYPE_P0L1 | MB_TYPE_P1L1, 2,},
	{MB_TYPE_8x16 | MB_TYPE_P0L1 | MB_TYPE_P1L1, 2,},
	{MB_TYPE_16x8 | MB_TYPE_P0L0 | MB_TYPE_P1L1, 2,},
	{MB_TYPE_8x16 | MB_TYPE_P0L0 | MB_TYPE_P1L1, 2,},
	{MB_TYPE_16x8 | MB_TYPE_P0L1 | MB_TYPE_P1L0, 2,},
	{MB_TYPE_8x16 | MB_TYPE_P0L1 | MB_TYPE_P1L0, 2,},
	{MB_TYPE_16x8 | MB_TYPE_P0L0 | MB_TYPE_P1L0 | MB_TYPE_P1L1, 2,},
	{MB_TYPE_8x16 | MB_TYPE_P0L0 | MB_TYPE_P1L0 | MB_TYPE_P1L1, 2,},
	{MB_TYPE_16x8 | MB_TYPE_P0L1 | MB_TYPE_P1L0 | MB_TYPE_P1L1, 2,},
	{MB_TYPE_8x16 | MB_TYPE_P0L1 | MB_TYPE_P1L0 | MB_TYPE_P1L1, 2,},
	{MB_TYPE_16x8 | MB_TYPE_P0L0 | MB_TYPE_P0L1 | MB_TYPE_P1L0, 2,},
	{MB_TYPE_8x16 | MB_TYPE_P0L0 | MB_TYPE_P0L1 | MB_TYPE_P1L0, 2,},
	{MB_TYPE_16x8 | MB_TYPE_P0L0 | MB_TYPE_P0L1 | MB_TYPE_P1L1, 2,},
	{MB_TYPE_8x16 | MB_TYPE_P0L0 | MB_TYPE_P0L1 | MB_TYPE_P1L1, 2,},
	{MB_TYPE_16x8 | MB_TYPE_P0L0 | MB_TYPE_P0L1 | MB_TYPE_P1L0 |
	 MB_TYPE_P1L1, 2,},
	{MB_TYPE_8x16 | MB_TYPE_P0L0 | MB_TYPE_P0L1 | MB_TYPE_P1L0 |
	 MB_TYPE_P1L1, 2,},
	{MB_TYPE_8x8 | MB_TYPE_P0L0 | MB_TYPE_P0L1 | MB_TYPE_P1L0 |
	 MB_TYPE_P1L1, 4,},
};

static struct _p_mb_info b_sub_mb_type_info[13] = {
	{MB_TYPE_DIRECT2, 1,},
	{MB_TYPE_16x16 | MB_TYPE_P0L0, 1,},
	{MB_TYPE_16x16 | MB_TYPE_P0L1, 1,},
	{MB_TYPE_16x16 | MB_TYPE_P0L0 | MB_TYPE_P0L1, 1,},
	{MB_TYPE_16x8 | MB_TYPE_P0L0 | MB_TYPE_P1L0, 2,},
	{MB_TYPE_8x16 | MB_TYPE_P0L0 | MB_TYPE_P1L0, 2,},
	{MB_TYPE_16x8 | MB_TYPE_P0L1 | MB_TYPE_P1L1, 2,},
	{MB_TYPE_8x16 | MB_TYPE_P0L1 | MB_TYPE_P1L1, 2,},
	{MB_TYPE_16x8 | MB_TYPE_P0L0 | MB_TYPE_P0L1 | MB_TYPE_P1L0 |
	 MB_TYPE_P1L1, 2,},
	{MB_TYPE_8x16 | MB_TYPE_P0L0 | MB_TYPE_P0L1 | MB_TYPE_P1L0 |
	 MB_TYPE_P1L1, 2,},
	{MB_TYPE_8x8 | MB_TYPE_P0L0 | MB_TYPE_P1L0, 4,},
	{MB_TYPE_8x8 | MB_TYPE_P0L1 | MB_TYPE_P1L1, 4,},
	{MB_TYPE_8x8 | MB_TYPE_P0L0 | MB_TYPE_P0L1 | MB_TYPE_P1L0 |
	 MB_TYPE_P1L1, 4,},
};

static struct _p_mb_info p_mb_type_info[5] = {
	{MB_TYPE_16x16 | MB_TYPE_P0L0, 1},
	{MB_TYPE_16x8 | MB_TYPE_P0L0 | MB_TYPE_P1L0, 2},
	{MB_TYPE_8x16 | MB_TYPE_P0L0 | MB_TYPE_P1L0, 2},
	{MB_TYPE_8x8 | MB_TYPE_P0L0 | MB_TYPE_P1L0, 4},
	{MB_TYPE_8x8 | MB_TYPE_P0L0 | MB_TYPE_P1L0 | MB_TYPE_REF0, 4},
};

static struct _p_mb_info p_sub_mb_type_info[4] = {
	{MB_TYPE_16x16 | MB_TYPE_P0L0, 1},
	{MB_TYPE_16x8 | MB_TYPE_P0L0, 2},
	{MB_TYPE_8x16 | MB_TYPE_P0L0, 2},
	{MB_TYPE_8x8 | MB_TYPE_P0L0, 4},
};

struct _i_mb_info {
	uint16_t type;
	uint8_t pred_mode;
	uint8_t cbp;
};

static const struct _i_mb_info i_mb_type_info[26] = {
	{MB_TYPE_INTR_a4x4, -1, -1},
	{MB_TYPE_INTR_a16x16, 2, 0},
	{MB_TYPE_INTR_a16x16, 1, 0},
	{MB_TYPE_INTR_a16x16, 0, 0},
	{MB_TYPE_INTR_a16x16, 3, 0},
	{MB_TYPE_INTR_a16x16, 2, 16},
	{MB_TYPE_INTR_a16x16, 1, 16},
	{MB_TYPE_INTR_a16x16, 0, 16},
	{MB_TYPE_INTR_a16x16, 3, 16},
	{MB_TYPE_INTR_a16x16, 2, 32},
	{MB_TYPE_INTR_a16x16, 1, 32},
	{MB_TYPE_INTR_a16x16, 0, 32},
	{MB_TYPE_INTR_a16x16, 3, 32},
	{MB_TYPE_INTR_a16x16, 2, 15 + 0},
	{MB_TYPE_INTR_a16x16, 1, 15 + 0},
	{MB_TYPE_INTR_a16x16, 0, 15 + 0},
	{MB_TYPE_INTR_a16x16, 3, 15 + 0},
	{MB_TYPE_INTR_a16x16, 2, 15 + 16},
	{MB_TYPE_INTR_a16x16, 1, 15 + 16},
	{MB_TYPE_INTR_a16x16, 0, 15 + 16},
	{MB_TYPE_INTR_a16x16, 3, 15 + 16},
	{MB_TYPE_INTR_a16x16, 2, 15 + 32},
	{MB_TYPE_INTR_a16x16, 1, 15 + 32},
	{MB_TYPE_INTR_a16x16, 0, 15 + 32},
	{MB_TYPE_INTR_a16x16, 3, 15 + 32},
	{MB_TYPE_INTRA_PCM, -1, -1},
};

/*---------------MB-TYPE-DEFINE----------------------------------------------*/

/*----------------------------------------------------------------------------
-----------------------------------------------------------------------------*/
uint32_t bitswap_32(uint32_t x)
{
	return (uint32_t) ff_reverse[x & 0xFF] << 24
	    | (uint32_t) ff_reverse[(x >> 8) & 0xFF] << 16
	    | (uint32_t) ff_reverse[(x >> 16) & 0xFF] << 8
	    | (uint32_t) ff_reverse[x >> 24];
}

/*----------------------------------------------------------------------------
-----------------------------------------------------------------------------*/
int ff_log2_c(unsigned int v)
{
	int n = 0;
	if (v & 0xffff0000) {
		v >>= 16;
		n += 16;
	}
	if (v & 0xff00) {
		v >>= 8;
		n += 8;
	}
	n += ff_log2_tab[v];

	return n;
}

/*----------------------------------------------------------------------------
-----------------------------------------------------------------------------*/
int compare_vlcspec(const void *a, const void *b)
{
	const struct _vl_ccode *sa = (struct _vl_ccode *)a;
	const struct _vl_ccode *sb = (struct _vl_ccode *)b;
	return (sa->code >> 1) - (sb->code >> 1);
}

/*----------------------------------------------------------------------------
-----------------------------------------------------------------------------*/
/*void av_free(void *ptr)
{
    free(ptr);
}*/

/*----------------------------------------------------------------------------
-----------------------------------------------------------------------------*/
/*void av_freep(void *arg)
{
    void **ptr = (void **)arg;
    av_free(*ptr);
	if (ptr)
    *ptr = NULL;
}*/

/*----------------------------------------------------------------------------
-----------------------------------------------------------------------------*/
int alloc_table(struct VLC *vlc, int size, int use_static)
{
	int index;
	index = vlc->table_size;
	vlc->table_size += size;
	if (vlc->table_size > vlc->table_allocated) {
		if (use_static)
			return 0;

		VPU_DRV_ERR("alloc_table ERROR, vlc->table_size=%d\n",
			    vlc->table_size);
		VPU_DRV_ERR("vlc->table_allocated=%d\n", vlc->table_allocated);
		return -1;

		if (!vlc->table)
			return -1;
	}
	return index;
}

/*----------------------------------------------------------------------------
-----------------------------------------------------------------------------*/
void init_cavlc_level_tab(void)
{
	int suffix_length;
	unsigned int i;

	for (suffix_length = 0; suffix_length < 7; suffix_length++) {
		for (i = 0; i < (1 << LEVEL_TAB_BITS); i++) {
			int prefix = LEVEL_TAB_BITS - ff_log2_c(2 * i);

			if (prefix + 1 + suffix_length <= LEVEL_TAB_BITS) {
				int level_code = (prefix << suffix_length) +
				    (i >> (ff_log2_c(i) - suffix_length)) -
				    (1 << suffix_length);
				int mask = -(level_code & 1);
				level_code =
				    (((2 + level_code) >> 1) ^ mask) - mask;
				cavlc_level_tab[suffix_length][i][0] =
				    level_code;
				cavlc_level_tab[suffix_length][i][1] =
				    prefix + 1 + suffix_length;
			} else if (prefix + 1 <= LEVEL_TAB_BITS) {
				cavlc_level_tab[suffix_length][i][0] =
				    prefix + 100;
				cavlc_level_tab[suffix_length][i][1] =
				    prefix + 1;
			} else {
				cavlc_level_tab[suffix_length][i][0] =
				    LEVEL_TAB_BITS + 100;
				cavlc_level_tab[suffix_length][i][1] =
				    LEVEL_TAB_BITS;
			}
		}
	}
}

/**
 * _build struct VLC decoding tables suitable for use with get_vlc().
 *
 * @param vlc            the context to be initted
 *
 * @param table_nb_bits  max length of vlc codes to store
 *                       directly in this table (_longer codes
 *                       are delegated to subtables.)
 *
 * @param nb_codes       number of elements in codes[]
 *
 * @param codes          descriptions of the vlc codes
 *                       _these must be ordered such that codes going
 * into the same subtable are contiguous. _sorting by
 * struct _vl_ccode.code is sufficient, though not necessary.
 */
static int build_table(struct VLC *vlc, int table_nb_bits, int nb_codes,
		       struct _vl_ccode *codes, int flags)
{
	int table_size, table_index, index, code_prefix, symbol, subtable_bits;
	int i, j, k, n, nb, inc;
	uint32_t code;
	VLC_TYPE(*table)[2];

	table_size = 1 << table_nb_bits;
	if (table_nb_bits > 30)
		return -1;
	table_index =
	    alloc_table(vlc, table_size, flags & INIT_VLC_USE_NEW_STATIC);
	if (table_index < 0)
		return -1;
	table = &vlc->table[table_index];

	for (i = 0; i < table_size; i++) {
		table[i][1] = 0;	/*bits*/
		table[i][0] = -1;	/*codes*/
	}

	/* first pass: map codes and compute auxillary table sizes */
	for (i = 0; i < nb_codes; i++) {
		n = codes[i].bits;
		code = codes[i].code;
		symbol = codes[i].symbol;
		if (n <= table_nb_bits) {
			/* no need to add another table */
			j = code >> (32 - table_nb_bits);
			nb = 1 << (table_nb_bits - n);
			inc = 1;
			if (flags & INIT_VLC_LE) {
				j = bitswap_32(code);
				inc = 1 << n;
			}
			for (k = 0; k < nb; k++) {
				if (table[j][1]/*bits */ != 0)
					return -1;
				table[j][1] = n;	/*bits*/
				table[j][0] = symbol;
				j += inc;
			}
		} else {
			/* fill auxiliary table recursively */
			n -= table_nb_bits;
			code_prefix = code >> (32 - table_nb_bits);
			subtable_bits = n;
			codes[i].bits = n;
			codes[i].code = code << table_nb_bits;
			for (k = i + 1; k < nb_codes; k++) {
				n = codes[k].bits - table_nb_bits;
				if (n <= 0)
					break;
				code = codes[k].code;
				if (code >>
				    (32 - table_nb_bits) != code_prefix)
					break;
				codes[k].bits = n;
				codes[k].code = code << table_nb_bits;
				subtable_bits = FFMAX(subtable_bits, n);
			}
			subtable_bits = FFMIN(subtable_bits, table_nb_bits);
			j = (flags & INIT_VLC_LE) ? bitswap_32(code_prefix) >>
			    (32 - table_nb_bits) : code_prefix;
			table[j][1] = -subtable_bits;
			/*av_dlog(NULL, "%4x: n=%d (subtable)\n",*/
			/*        j, codes[i].bits + table_nb_bits);*/
			index =
			    build_table(vlc, subtable_bits, k - i, codes + i,
					flags);
			if (index < 0)
				return -1;
			/* note: realloc has been done, so reload tables */
			table = &vlc->table[table_index];
			table[j][0] = index;	/*code*/
			i = k - 1;
		}
	}
	return table_index;
}

#define CUTOFF 8		/* testing shows that this is good value */

/* function prototype */
static void shortsort(char *lo, char *hi, size_t width,
		      int (*comp) (const void *, const void *));
static void swap_byte(char *p, char *q, size_t width);

/* this parameter defines the cutoff between using quick sort and
   insertion sort for arrays; arrays with lengths shorter or equal to the
   below value use insertion sort */


#define CUTOFF 8		/* testing shows that this is good value */


static void shortsort(char *lo,
	char *hi,
	size_t width,
	int (*comp) (const void *, const void *))
{
	char *p, *max;
	/* _note: in assertions below, i and j are alway inside
	   original bound of array to sort. */
	while (hi > lo) {
		max = lo;
		for (p = lo + width; p <= hi; p += width)
			if (comp(p, max) > 0)
				max = p;

		swap_byte(max, hi, width);
		hi -= width;
	}
}

static void swap_byte(char *a, char *b, size_t width)
{
	char tmp;
	if (a != b)
		/* _do the swap_byte one character at a time to
		   avoid potential alignment
		   problems. */
		while (width--) {
			tmp = *a;
			*a++ = *b;
			*b++ = tmp;
		}
}

#define STKSIZ		(8 * (sizeof(void *)) - 2)
static void qsort(void *base, int nelem, int width,
		  int (*fcmp) (const void *, const void *))
{
	char *lo, *hi;		/* ends of sub-array currently sorting*/
	char *mid;		/* points to middle of subarray */
	char *loguy, *higuy;	/* traveling pointers for partition step */
	size_t size;		/* size of the sub-array */
	char *lostk[STKSIZ], *histk[STKSIZ];
	int stkptr;	/* stack for saving sub-array to be processed */

	if (nelem < 2 || width == 0)
		return;		/* nothing to do */

	stkptr = 0;		/* initialize stack */

	lo = base;
	hi = (char *)base + width * (nelem - 1);	/* initialize limits */

recurse:

	size = (hi - lo) / width + 1;	/* number of el's to sort */
	if (size <= CUTOFF) {
		shortsort(lo, hi, width, fcmp);
	} else {
		mid = lo + (size / 2) * width;	/* find middle element */

		/* _sort the first, middle, last elements into order */
		if (fcmp(lo, mid) > 0)
			swap_byte(lo, mid, width);
		if (fcmp(lo, hi) > 0)
			swap_byte(lo, hi, width);
		if (fcmp(mid, hi) > 0)
			swap_byte(mid, hi, width);

		loguy = lo;	/* traveling pointers for partition step*/
		higuy = hi;	/* traveling pointers for partition step*/

		for (;;) {
			if (mid > loguy) {
				do {
					loguy += width;
				} while (loguy < mid && fcmp(loguy, mid) <= 0);
			}

			if (mid <= loguy) {
				do {
					loguy += width;
				} while (loguy <= hi && fcmp(loguy, mid) <= 0);
			}

			do {
				higuy -= width;
			} while (higuy > mid && fcmp(higuy, mid) > 0);

			if (higuy < loguy)
				break;

			swap_byte(loguy, higuy, width);

			/* _if the partition element was moved, follow it.
			   only need
			   to check for mid == higuy, since before
			   the swap_byte,
			   A[loguy] > A[mid] implies loguy != mid. */

			if (mid == higuy)
				mid = loguy;

			/* A[loguy] <= A[mid], A[higuy] >
			   A[mid]; so condition at top
			   of loop is re-established */
		}

		/*     A[i] <= A[mid] for lo <= i < loguy,
		   A[i] > A[mid] for higuy < i < hi,
		   A[hi] >= A[mid]
		   higuy < loguy
		   implying:
		   higuy == loguy-1
		   or higuy == hi - 1, loguy == hi + 1, A[hi] == A[mid] */

		/* _find adjacent elements equal to the partition element.
		   the doubled loop is to avoid calling comp(mid,mid),
		   since some existing comparison funcs don't work when
		   passed the same value for both pointers. */

		higuy += width;
		if (mid < higuy) {
			do {
				higuy -= width;
			} while (higuy > mid && fcmp(higuy, mid) == 0);
		}
		if (mid >= higuy) {
			do {
				higuy -= width;
			} while (higuy > lo && fcmp(higuy, mid) == 0);
		}

		/* OK, now we have the following:
		   higuy < loguy
		   lo <= higuy <= hi
		   A[i]  <= A[mid] for lo <= i <= higuy
		   A[i]  == A[mid] for higuy < i < loguy
		   A[i]  >  A[mid] for loguy <= i < hi
		   A[hi] >= A[mid] */

		/* _we've finished the partition, now we
		   want to sort the subarrays
		   [lo, higuy] and [loguy, hi].
		   _we do the smaller one first to minimize stack usage.
		   _we only sort arrays of length 2 or more. */

		if (higuy - lo >= hi - loguy) {
			if (lo < higuy) {
				lostk[stkptr] = lo;
				histk[stkptr] = higuy;
				++stkptr;
			}
			/* save big recursion for later */
			if (loguy < hi) {
				lo = loguy;
				goto recurse;	/* do small recursion */
			}
		} else {
			if (loguy < hi) {
				lostk[stkptr] = loguy;
				histk[stkptr] = hi;
				++stkptr;/* save big recursion for later */
			}

			if (lo < higuy) {
				hi = higuy;
				goto recurse;	/* do small recursion */
			}
		}
	}

	/* _we have sorted the array, except for
	   any pending sorts on the stack.
	   _check if there are any, and do them. */

	--stkptr;
	if (stkptr >= 0) {
		lo = lostk[stkptr];
		hi = histk[stkptr];
		goto recurse;	/* pop subarray from stack */
	} else {
		return;		/* all subarrays done */
	}
}

/* _build struct VLC decoding tables suitable for use with get_vlc().

   'nb_bits' set thee decoding table size (2^nb_bits) entries. _the
   bigger it is, the faster is the decoding. _but it should not be too
   big to save memory and L1 cache. '9' is a good compromise.

   'nb_codes' : number of vlcs codes

   'bits' : table which gives the size (in bits) of each vlc code.

   'codes' : table which gives the bit pattern of of each vlc code.

   'symbols' : table which gives the values to be returned from get_vlc().

   'xxx_wrap' : give the number of bytes between each entry of the
   'bits' or 'codes' tables.

   'xxx_size' : gives the number of bytes of each entry of the 'bits'
   or 'codes' tables.

   'wrap' and 'size' allows to use any memory configuration and types
   (byte/word/long) to store the 'bits', 'codes', and 'symbols' tables.

   'use_static' should be set to 1 for tables, which should be freed
   with av_free_static(), 0 if ff_free_vlc() will be used.
*/
int ff_init_vlc_sparse(struct VLC *vlc, int nb_bits, int nb_codes,
		       const void *bits, int bits_wrap, int bits_size,
		       const void *codes, int codes_wrap, int codes_size,
		       const void *symbols, int symbols_wrap, int symbols_size,
		       int flags)
{
	struct _vl_ccode *buf;
	int i, j, ret;
	/*DEBUG_ALOGE("ff_init_vlc_sparse vlc->table_size=%d,
	  vlc->table_allocated=%d", vlc->table_size,
	  vlc->table_allocated);*/
	vlc->bits = nb_bits;
	if (flags & INIT_VLC_USE_NEW_STATIC) {
		if (vlc->table_size &&
		    vlc->table_size == vlc->table_allocated) {
			return 0;
		} else if (vlc->table_size) {
			VPU_DRV_ERR("fatal error");
			return -1;
			/*abort();*/
			/* fatal error, we are called on
			   a partially initialized table */
		}
	} else {
		vlc->table = NULL;
		vlc->table_allocated = 0;
		vlc->table_size = 0;
	}

	/*av_dlog(NULL, "build table nb_codes=%d\n", nb_codes);*/

	buf = vmalloc((nb_codes + 1) * sizeof(struct _vl_ccode));

	/*av_assert0(symbols_size <= 2 || !symbols);*/
	j = 0;

#define COPY(condition)\
	for (i = 0; i < nb_codes; i++) {\
		GET_DATA(buf[j].bits, bits, i, bits_wrap, bits_size);\
		if (!(condition))\
			continue;\
		GET_DATA(buf[j].code, codes, i, codes_wrap, codes_size);\
		if (flags & INIT_VLC_LE)\
			buf[j].code = bitswap_32(buf[j].code);\
		else\
			buf[j].code <<= 32 - buf[j].bits;\
		if (symbols)\
			GET_DATA(buf[j].symbol, symbols, i, symbols_wrap, \
			symbols_size)\
		else\
			buf[j].symbol = i;\
		j++;\
	}

	COPY(buf[j].bits > nb_bits);
	/* qsort is the slowest part of init_vlc,
	   and could probably be improved or avoided*/
	qsort(buf, j, sizeof(struct _vl_ccode), compare_vlcspec);
	COPY(buf[j].bits && buf[j].bits <= nb_bits);
	nb_codes = j;

	ret = build_table(vlc, nb_bits, nb_codes, buf, flags);

	if (buf)
		vfree(buf);

	if (ret < 0)
		/*av_freep(&vlc->table);*/
		return -1;

	if ((flags & INIT_VLC_USE_NEW_STATIC) &&
	    vlc->table_size != vlc->table_allocated)
		VPU_DRV_INF("needed %d had %d\n", vlc->table_size,
			    vlc->table_allocated);

	return 0;
}

/*----------------------------------------------------------------------------
-----------------------------------------------------------------------------*/
void ff_h264_decode_init_vlc(void)
{
	static int done;

	if (!done) {
		int i;
		int offset;
		done = 1;

		chroma_dc_coeff_token_vlc.table =
		    chroma_dc_coeff_token_vlc_table;
		chroma_dc_coeff_token_vlc.table_allocated =
		    chroma_dc_coeff_token_vlc_table_size;
		init_vlc(&chroma_dc_coeff_token_vlc,
			 CHROMA_DC_COEFF_TOKEN_VLC_BITS, 4 * 5,
			 &chroma_dc_coeff_token_len[0], 1, 1,
			 &chroma_dc_coeff_token_bits[0], 1, 1,
			 INIT_VLC_USE_NEW_STATIC);
		/*VPU_DRV_INF("chroma_dc_coeff_token_vlc_table");
		   for(i=0; i<16; i++)
		   {
		   VPU_DRV_INF("i=%d, 0x%x,0x%x", i,
		   chroma_dc_coeff_token_vlc_table[i][0],
		   coeff_token_vlc_tables[i][1]);
		   } */

		offset = 0;
		for (i = 0; i < 4; i++) {
			coeff_token_vlc[i].table =
			    coeff_token_vlc_tables + offset;
			coeff_token_vlc[i].table_allocated =
			    coeff_token_vlc_tables_size[i];
			init_vlc(&coeff_token_vlc[i], COEFF_TOKEN_VLC_BITS,
				 4 * 17, &coeff_token_len[i][0], 1, 1,
				 &coeff_token_bits[i][0], 1, 1,
				 INIT_VLC_USE_NEW_STATIC);
			offset += coeff_token_vlc_tables_size[i];
		}
		/*VPU_DRV_INF("coeff_token_vlc_tables");
		   offset = 0;
		   for(i=0; i<4; i++)
		   {
		   VPU_DRV_INF("i=%d, 0x%x,0x%x",
		   i, coeff_token_vlc_tables[offset+i][0],
		   coeff_token_vlc_tables[offset+i][1]);
		   offset += coeff_token_vlc_tables_size[i];
		   } */

		/*
		 * _this is a one time safety check to make sure that
		 * the packed static coeff_token_vlc table sizes
		 * were initialized correctly.
		 */
		/*av_assert0(offset==FF_ARRAY_ELEMS(coeff_token_vlc_tables));*/

		for (i = 0; i < 3; i++) {
			chroma_dc_total_zeros_vlc[i].table =
			    chroma_dc_total_zeros_vlc_tables[i];
			chroma_dc_total_zeros_vlc[i].table_allocated =
			    chroma_dc_total_zeros_vlc_tables_size;
			init_vlc(&chroma_dc_total_zeros_vlc[i],
				 CHROMA_DC_TOTAL_ZEROS_VLC_BITS, 4,
				 &chroma_dc_total_zeros_len[i][0], 1, 1,
				 &chroma_dc_total_zeros_bits[i][0], 1, 1,
				 INIT_VLC_USE_NEW_STATIC);
		}

		for (i = 0; i < 15; i++) {
			total_zeros_vlc[i].table = total_zeros_vlc_tables[i];
			total_zeros_vlc[i].table_allocated =
			    total_zeros_vlc_tables_size;
			init_vlc(&total_zeros_vlc[i], TOTAL_ZEROS_VLC_BITS, 16,
				 &total_zeros_len[i][0], 1, 1,
				 &total_zeros_bits[i][0], 1, 1,
				 INIT_VLC_USE_NEW_STATIC);
		}

		for (i = 0; i < 6; i++) {
			run_vlc[i].table = run_vlc_tables[i];
			run_vlc[i].table_allocated = run_vlc_tables_size;
			init_vlc(&run_vlc[i],
				 RUN_VLC_BITS, 7,
				 &run_len[i][0], 1, 1,
				 &run_bits[i][0], 1, 1,
				 INIT_VLC_USE_NEW_STATIC);
		}
		run7_vlc.table = run7_vlc_table,
		    run7_vlc.table_allocated = run7_vlc_table_size;
		init_vlc(&run7_vlc, RUN7_VLC_BITS, 16,
			 &run_len[6][0], 1, 1,
			 &run_bits[6][0], 1, 1, INIT_VLC_USE_NEW_STATIC);

		init_cavlc_level_tab();
	}
}

/*----------------------------------------------------------------------------
* _parse a vlc code.
* @param bits is the number of bits which will be read at once, must be
*             identical to nb_bits in init_vlc()
* @param max_depth is the number of times bits bits must be read to completely
*                  read the longest vlc code
*                  = (max_vlc_length + bits - 1) / bits
-----------------------------------------------------------------------------*/
static int get_vlc2(struct strm_data_t *p_strm_data, VLC_TYPE(*table)[2],
		    int bits, int max_depth)
{
	int n, nb_bits, code;
	unsigned int index;

	index = h264bsd_show_bits(p_strm_data, bits);
	/*index = SHOW_UBITS(name, gb, bits);*/
	code = table[index][0];
	n = table[index][1];
	if (max_depth > 1 && n < 0) {
		h264bsd_get_bits(p_strm_data, bits);
		/*LAST_SKIP_BITS(name, gb, bits);*/
		/*UPDATE_CACHE(name, gb);*/

		nb_bits = -n;

		index = h264bsd_show_bits(p_strm_data, nb_bits) + code;
		/*index = SHOW_UBITS(name, gb, nb_bits) + code;*/
		code = table[index][0];
		n = table[index][1];
		if (max_depth > 2 && n < 0) {
			h264bsd_get_bits(p_strm_data, nb_bits);
			/*LAST_SKIP_BITS(name, gb, nb_bits);*/
			/*UPDATE_CACHE(name, gb);*/

			nb_bits = -n;

			index = h264bsd_show_bits(p_strm_data, nb_bits) + code;
			/*index = SHOW_UBITS(name, gb, nb_bits) + code;*/
			code = table[index][0];
			n = table[index][1];
		}
	}

	h264bsd_get_bits(p_strm_data, n);
	/*SKIP_BITS(name, gb, n);*/

	return code;
}

/**
 * fill a rectangle.
 * @param h height of the rectangle, should be a constant
 * @param w width of the rectangle, should be a constant
 * @param size the size of val (1, 2 or 4), should be a constant
 */
void fill_rectangle(u8 *vp, int w, int h, int stride, uint32_t val, int size)
{
	uint8_t *p = (uint8_t *)vp;
	/*av_assert2(size==1 || size==2 || size==4);*/
	/*av_assert2(w<=4);*/

	w *= size;
	stride *= size;

	/*av_assert2((((long)vp)&(FFMIN(w, STRIDE_ALIGN)-1)) == 0);*/
	/*av_assert2((stride&(w-1))==0);*/
	if (w == 2) {
		const uint16_t v = size == 4 ? val : val * 0x0101;
		*(uint16_t *)(p + 0 * stride) = v;
		if (h == 1)
			return;
		*(uint16_t *)(p + 1 * stride) = v;
		if (h == 2)
			return;
		*(uint16_t *)(p + 2 * stride) = v;
		*(uint16_t *)(p + 3 * stride) = v;
	} else if (w == 4) {
		const uint32_t v =
		    size == 4 ? val : size ==
		    2 ? val * 0x00010001 : val * 0x01010101;
		*(uint32_t *)(p + 0 * stride) = v;
		if (h == 1)
			return;
		*(uint32_t *)(p + 1 * stride) = v;
		if (h == 2)
			return;
		*(uint32_t *)(p + 2 * stride) = v;
		*(uint32_t *)(p + 3 * stride) = v;
	} else if (w == 8) {
		/*gcc can't optimize 64bit math on x86_32*/
		const uint32_t v = size == 2 ? val * 0x00010001 : val;
		*(uint32_t *)(p + 0 + 0 * stride) = v;
		*(uint32_t *)(p + 4 + 0 * stride) = v;
		if (h == 1)
			return;
		*(uint32_t *)(p + 0 + 1 * stride) = v;
		*(uint32_t *)(p + 4 + 1 * stride) = v;
		if (h == 2)
			return;
		*(uint32_t *)(p + 0 + 2 * stride) = v;
		*(uint32_t *)(p + 4 + 2 * stride) = v;
		*(uint32_t *)(p + 0 + 3 * stride) = v;
		*(uint32_t *)(p + 4 + 3 * stride) = v;
	} else if (w == 16) {
		*(uint32_t *)(p + 0 + 0 * stride) = val;
		*(uint32_t *)(p + 4 + 0 * stride) = val;
		*(uint32_t *)(p + 8 + 0 * stride) = val;
		*(uint32_t *)(p + 12 + 0 * stride) = val;
		*(uint32_t *)(p + 0 + 1 * stride) = val;
		*(uint32_t *)(p + 4 + 1 * stride) = val;
		*(uint32_t *)(p + 8 + 1 * stride) = val;
		*(uint32_t *)(p + 12 + 1 * stride) = val;
		if (h == 2)
			return;
		*(uint32_t *)(p + 0 + 2 * stride) = val;
		*(uint32_t *)(p + 4 + 2 * stride) = val;
		*(uint32_t *)(p + 8 + 2 * stride) = val;
		*(uint32_t *)(p + 12 + 2 * stride) = val;
		*(uint32_t *)(p + 0 + 3 * stride) = val;
		*(uint32_t *)(p + 4 + 3 * stride) = val;
		*(uint32_t *)(p + 8 + 3 * stride) = val;
		*(uint32_t *)(p + 12 + 3 * stride) = val;
	} else {
		/*av_assert2(0);*/
	}
	/*av_assert2(h==4);*/
}

/*----------------------------------------------------------------------------
 * _get the predicted number of non-zero coefficients.
 * @param n block index
-----------------------------------------------------------------------------*/
int pred_non_zero_count(u8 *non_zero_count_cache, int n)
{
	int index8 = scan8[n];
	int left = non_zero_count_cache[index8 - 1];
	int top = non_zero_count_cache[index8 - 8];
	int i = left + top;

	if (i < 64)
		i = (i + 1) >> 1;

	return i & 31;
}

/*----------------------------------------------------------------------------
-----------------------------------------------------------------------------*/
int get_level_prefix(struct strm_data_t *p_strm_data)
{
	u32 buf, bits, logd;

	buf = h264bsd_show_bits(p_strm_data, 32);

	bits = p_strm_data->strm_buff_read_bits & 7;

	buf = (buf >> bits) << bits;

	logd = 32 - ff_log2_c(buf);
	VPU_DRV_INF("buf=0x%x, bits=%d, logd=%d\n", buf, bits, logd);
	h264bsd_get_bits(p_strm_data, logd);

	return logd - 1;
}

/*---------------------------------------------------------------------------
 * _decode a residual block.
 * @param n block index
 * @param scantable scantable
 * @param max_coeff number of coefficients in the block
 * @return <0 if an error occurred
 ----------------------------------------------------------------------------*/
int decode_residual(struct strm_data_t *p_strm_data, int n, int max_coeff,
		    u8 *non_zero_count_cache)
{
	static const int coeff_token_table_index[17] = {
		0, 0, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3
	};
	int level[16];
	int zeros_left, coeff_token, total_coeff, i, trailing_ones, run_before;
	/*int   non_zero_count_cache[16*16];*/

	/*FIXME put trailing_onex into the context*/

	if (max_coeff <= 8) {
		if (max_coeff == 4)
			coeff_token = get_vlc2
			    (p_strm_data,
			     chroma_dc_coeff_token_vlc.table,
			     CHROMA_DC_COEFF_TOKEN_VLC_BITS,
			     1);
		total_coeff = coeff_token >> 2;
	} else {
		if (n >= LUMA_DC_BLOCK_INDEX) {
			int idx;
			int cnt = (n - LUMA_DC_BLOCK_INDEX) * 16;
			total_coeff =
			    pred_non_zero_count(non_zero_count_cache, cnt);
			VPU_DRV_INF("LUMA_DC_BLOCK_INDEX n %d\n", n);
			VPU_DRV_INF("total_coeff %d\n", total_coeff);
			idx = coeff_token_table_index[total_coeff];
			coeff_token = get_vlc2(p_strm_data,
				      coeff_token_vlc[idx].table,
				      COEFF_TOKEN_VLC_BITS, 2);
			total_coeff = coeff_token >> 2;
		} else {
			int idx;
			total_coeff =
			    pred_non_zero_count(non_zero_count_cache, n);
			VPU_DRV_INF("pred_non_zero_count n %d\n", n);
			VPU_DRV_INF("total_coeff %d\n", total_coeff);
			idx = coeff_token_table_index[total_coeff];
			coeff_token = get_vlc2(p_strm_data,
					       coeff_token_vlc[idx].table,
					       COEFF_TOKEN_VLC_BITS, 2);
			total_coeff = coeff_token >> 2;
		}
	}

	non_zero_count_cache[scan8[n]] = total_coeff;

	/*FIXME set last_non_zero?*/
	if (total_coeff == 0)
		return 0;
	if (total_coeff > (unsigned)max_coeff) {
		VPU_DRV_INF("corrupted macroblock %d\n", total_coeff);
		VPU_DRV_INF("max_coeff=%d\n", max_coeff);
		VPU_DRV_INF("coeff_token=%d\n", coeff_token);
		return -3;
	}

	trailing_ones = coeff_token & 3;
	VPU_DRV_INF("trailing:%d, total:%d\n", trailing_ones, total_coeff);

	i = h264bsd_show_bits(p_strm_data, 3);
	h264bsd_get_bits(p_strm_data, trailing_ones);
	/*skip_bits(gb, trailing_ones);*/
	level[0] = 1 - ((i & 4) >> 1);
	level[1] = 1 - ((i & 2));
	level[2] = 1 - ((i & 1) << 1);

	if (trailing_ones < total_coeff) {
		int mask, prefix;
		int suffix_length = (total_coeff > 10) & (trailing_ones < 3);
		int bitsi = h264bsd_show_bits(p_strm_data, LEVEL_TAB_BITS);
		int level_code = cavlc_level_tab[suffix_length][bitsi][0];

		h264bsd_get_bits(p_strm_data,
				 cavlc_level_tab[suffix_length][bitsi][1]);
		/*skip_bits(gb, cavlc_level_tab[suffix_length][bitsi][1]);*/
		if (level_code >= 100) {
			prefix = level_code - 100;
			if (prefix == LEVEL_TAB_BITS)
				prefix += get_level_prefix(p_strm_data);
			/*first coefficient has suffix_length = 0 or 1*/
			if (prefix < 14) {
				if (suffix_length)
					level_code = (prefix << 1) +
					h264bsd_get_bits(p_strm_data, 1);
				else
					level_code = prefix;
			} else if (prefix == 14) {
				if (suffix_length)
					level_code =
					    (prefix << 1) +
					    h264bsd_get_bits(p_strm_data, 1);
				else
					level_code =
					    prefix + h264bsd_get_bits
					    (p_strm_data, 4);
			} else {
				level_code = 30;
				if (prefix >= 16) {
					if (prefix > 25 + 3) {
						VPU_DRV_ERR
						    ("invalid level prefix");
						return -1;
					}
					level_code +=
					    (1 << (prefix - 3)) - 4096;
				}
				level_code +=
				    h264bsd_get_bits(p_strm_data, prefix - 3);
			}

			if (trailing_ones < 3)
				level_code += 2;

			suffix_length = 2;
			mask = -(level_code & 1);
			level[trailing_ones] =
			    (((2 + level_code) >> 1) ^ mask) - mask;
		} else {
			level_code +=
			    ((level_code >> 31) | 1) & -(trailing_ones < 3);

			suffix_length = 1 + (level_code + 3U > 6U);
			level[trailing_ones] = level_code;
		}

		/*remaining coefficients have suffix_length > 0*/
		for (i = trailing_ones + 1; i < total_coeff; i++) {
			static const unsigned int suffix_limit[7] = {
				0, 3, 6, 12, 24, 48, INT_MAX
			};
			int bitsi =
			    h264bsd_show_bits(p_strm_data, LEVEL_TAB_BITS);
			level_code = cavlc_level_tab[suffix_length][bitsi][0];

			h264bsd_get_bits(p_strm_data,
					 cavlc_level_tab[suffix_length][bitsi]
					 [1]);
			/*skip_bits(gb,
			  cavlc_level_tab[suffix_length][bitsi][1]);*/
			if (level_code >= 100) {
				prefix = level_code - 100;
				if (prefix == LEVEL_TAB_BITS)
					prefix += get_level_prefix(p_strm_data);
				if (prefix < 15) {
					level_code =
					    (prefix << suffix_length) +
					    h264bsd_get_bits(p_strm_data,
							     suffix_length);
				} else {
					level_code = (15 << suffix_length) +
						h264bsd_get_bits(p_strm_data,
								 prefix - 3);
					if (prefix >= 16)
						level_code +=
						    (1 << (prefix - 3)) - 4096;
				}
				mask = -(level_code & 1);
				level_code =
				    (((2 + level_code) >> 1) ^ mask) - mask;
			}
			level[i] = level_code;
			suffix_length += suffix_limit[suffix_length] +
				level_code > 2U * suffix_limit[suffix_length];
		}
	}

	if (total_coeff == max_coeff) {
		zeros_left = 0;
	} else {
		if (max_coeff <= 8) {
			if (max_coeff == 4)
				zeros_left =
				    get_vlc2(p_strm_data,
					     (chroma_dc_total_zeros_vlc -
					      1)[total_coeff].table,
					     CHROMA_DC_TOTAL_ZEROS_VLC_BITS, 1);
		} else {
			zeros_left =
			    get_vlc2(p_strm_data,
				     (total_zeros_vlc - 1)[total_coeff].table,
				     TOTAL_ZEROS_VLC_BITS, 1);
		}
	}

#define STORE_BLOCK(type) \
	{ \
		if (n >= LUMA_DC_BLOCK_INDEX) { \
			for (i = 1; i < total_coeff && zeros_left > 0; i++) { \
				if (zeros_left < 7) \
					run_before = get_vlc2(p_strm_data, \
						(run_vlc-1)[zeros_left].table, \
						RUN_VLC_BITS, 1); \
				else \
					run_before = get_vlc2(p_strm_data, \
						run7_vlc.table, \
						RUN7_VLC_BITS, 2); \
				zeros_left -= run_before; \
			} \
		} else { \
			for (i = 1; i < total_coeff && zeros_left > 0; i++) { \
				if (zeros_left < 7) \
					run_before = get_vlc2(p_strm_data, \
						(run_vlc-1)[zeros_left].table, \
						RUN_VLC_BITS, 1); \
				else \
					run_before = get_vlc2(p_strm_data, \
						run7_vlc.table, \
						RUN7_VLC_BITS, 2); \
				zeros_left -= run_before; \
			} \
		} \
	}

	if (1/*h->pixel_shift */)
		STORE_BLOCK(int32_t)
	else
		STORE_BLOCK(int16_t)

	if (zeros_left < 0) {
		VPU_DRV_INF("negative number of zero coeffs at");
		return -1;
	}

	return 0;
}

void init_nnz_cache(u8 *non_zero_count, u8 *non_zero_count_cache, u32 mb_x,
		    u32 mb_y)
{
	u8 edge[8];
	/* save right edge Y and C*/
	/* luma*/
	edge[0] = non_zero_count_cache[7 + 8 * 1];
	edge[1] = non_zero_count_cache[7 + 8 * 2];
	edge[2] = non_zero_count_cache[7 + 8 * 3];
	edge[3] = non_zero_count_cache[7 + 8 * 4];

	/* chroma*/
	edge[4] = non_zero_count_cache[5 + 8 * 6];
	edge[5] = non_zero_count_cache[5 + 8 * 7];
	edge[6] = non_zero_count_cache[5 + 8 * 11];
	edge[7] = non_zero_count_cache[5 + 8 * 12];

	/* clear all nnz_cache*/
	memset(non_zero_count_cache, 0, 15 * 8);

	/* init top nnz count*/
	if (mb_y) {
		/* luma*/
		memcpy(&non_zero_count_cache[4 + 8 * 0],
		       &non_zero_count[mb_x * 8], 4);
		/* chroma*/
		non_zero_count_cache[4 + 8 * 5] = non_zero_count[mb_x * 8 + 4];
		non_zero_count_cache[5 + 8 * 5] = non_zero_count[mb_x * 8 + 5];
		non_zero_count_cache[4 + 8 * 10] =
			non_zero_count[mb_x * 8 + 6];
		non_zero_count_cache[5 + 8 * 10] =
			non_zero_count[mb_x * 8 + 7];
	} else {
		/* luma*/
		memset(&non_zero_count_cache[4 + 8 * 0], 0x40, 4);
		/* chroma*/
		non_zero_count_cache[4 + 8 * 5] = 0x40;
		non_zero_count_cache[5 + 8 * 5] = 0x40;
		non_zero_count_cache[4 + 8 * 10] = 0x40;
		non_zero_count_cache[5 + 8 * 10] = 0x40;
	}
	/* init left nnz count*/
	if (mb_x) {
		/* luma*/
		non_zero_count_cache[3 + 8 * 1] = edge[0];
		non_zero_count_cache[3 + 8 * 2] = edge[1];
		non_zero_count_cache[3 + 8 * 3] = edge[2];
		non_zero_count_cache[3 + 8 * 4] = edge[3];
		/* chroma*/
		non_zero_count_cache[3 + 8 * 6] = edge[4];
		non_zero_count_cache[3 + 8 * 7] = edge[5];
		non_zero_count_cache[3 + 8 * 11] = edge[6];
		non_zero_count_cache[3 + 8 * 12] = edge[7];
	} else {
		/* luma*/
		non_zero_count_cache[3 + 8 * 1] = 0x40;
		non_zero_count_cache[3 + 8 * 2] = 0x40;
		non_zero_count_cache[3 + 8 * 3] = 0x40;
		non_zero_count_cache[3 + 8 * 4] = 0x40;
		/* chroma*/
		non_zero_count_cache[3 + 8 * 6] = 0x40;
		non_zero_count_cache[3 + 8 * 7] = 0x40;
		non_zero_count_cache[3 + 8 * 11] = 0x40;
		non_zero_count_cache[3 + 8 * 12] = 0x40;
	}
}

void update_top_nnz(u8 *non_zero_count, u8 *non_zero_count_cache, u32 mb_w,
		    u32 *mb_x, u32 *mb_y)
{
	u8 *nnz = &non_zero_count[(*mb_x) * 8];
	u8 *nnz_cache = &non_zero_count_cache[4 + 8 * 4];
	/* update top nnz*/
	/* luma*/
	nnz[0] = nnz_cache[0];
	nnz[1] = nnz_cache[1];
	nnz[2] = nnz_cache[2];
	nnz[3] = nnz_cache[3];
	/* chroma*/
	nnz_cache += 3 * 8;
	nnz[4] = nnz_cache[0];
	nnz[5] = nnz_cache[1];
	nnz_cache += 5 * 8;
	nnz[6] = nnz_cache[0];
	nnz[7] = nnz_cache[1];

	(*mb_x)++;
	if (*mb_x >= mb_w) {
		*mb_x = 0;
		(*mb_y)++;
	}
}

/*---------------------------------------------------------------------
struct VLC CREAT STREAM
---------------------------------------------------------------------*/
int exp_golomb(unsigned long data, unsigned long *exp_data)
{
	int len;
	int i;
	for (i = 17; i >= 0; i--) {
		if (data >= (1 << 17) - 1) {
			/*assert(0);*/
		} else {
			if (data >= (1 << i) - 1) {
				*exp_data = (1 << i) | (data - ((1 << i) - 1));
				len = i;
				break;
			}
		}
	}
	return len * 2 + 1;
}

int getbits(long data, unsigned long *bits, int m_type,
	    int num_ref_idx_l0_active, int num_ref_idx_l1_active,
	    int chroma_format_idc, int coeffs, int trailing, int totalzeros)
{
	int len;
	if (m_type == EXP_SKIP_RUN)
		len = exp_golomb((unsigned long)data, bits);

	if (m_type == EXP_MB_TYPE) {
		len = exp_golomb((unsigned long)data, bits);
	} else if (m_type == EXP_REF_IDX_L0) {
		if (num_ref_idx_l0_active == 1) {
			len = 0;
			*bits = 0;
		} else if (num_ref_idx_l0_active == 2) {
			len = 1;
			*bits = data;
			/*assert(data <= 1);*/
		} else {
			len = exp_golomb((unsigned long)data, bits);
		}
	} else if (m_type == EXP_REF_IDX_L1) {
		if (num_ref_idx_l1_active == 1) {
			len = 0;
			*bits = 0;
		} else if (num_ref_idx_l1_active == 2) {
			len = 1;
			*bits = data;
			/*assert(data <= 1);*/
		} else {
			len = exp_golomb((unsigned long)data, bits);
		}
	} else if (m_type == EXP_MVD_X || m_type == EXP_MVD_Y) {
		if (data >= 0) {
			len =
			    exp_golomb((unsigned long)(data ==
						       0 ? 0 : (data * 2 - 1)),
				       bits);
		} else {
			len = exp_golomb((unsigned long)(-data * 2), bits);
		}
	} else if (m_type == EXP_CBP) {
		if (chroma_format_idc == 0 || chroma_format_idc == 3) {
			int k;
			for (k = 0; k < 16; k++) {
				if (NCBP_test[0][k][1] == data) {
					len =
					    exp_golomb((unsigned long)(k),
						       bits);
					break;
				}
			}

		} else {
			int k;
			for (k = 0; k < 16; k++) {
				if (NCBP_test[1][k][1] == data) {
					len =
					    exp_golomb((unsigned long)(k),
						       bits);
					break;
				}
			}
		}
	} else if (m_type == EXP_QP_DELTA) {
		if (data >= 0) {
			len =
			    exp_golomb((unsigned long)(data ==
						       0 ? 0 : (data * 2 - 1)),
				       bits);
		} else {
			len = exp_golomb((unsigned long)(-data * 2), bits);
		}
	} else if (m_type == EXP_COEFF_TOKEN_CB) {
		/*len = exp_golomb((unsigned long) (-data * 2 ),  bits);*/
		if (chroma_format_idc) {
			*bits =
			    codtab_coeff_token[chroma_format_idc -
					       1][trailing][coeffs];
			len =
			    lentab_coeff_token[chroma_format_idc -
					       1][trailing][coeffs];
		} else {
			*bits = 0;
			len = 0;
		}
	} else if (m_type == EXP_COEFF_TOKEN_CR) {
		/*len = exp_golomb((unsigned long) (-data * 2 ),  bits);*/
		if (chroma_format_idc) {
			*bits =
			    codtab_coeff_token[chroma_format_idc -
					       1][trailing][coeffs];
			len =
			    lentab_coeff_token[chroma_format_idc -
					       1][trailing][coeffs];
		} else {
			*bits = 0;
			len = 0;
		}
	} else if (m_type == EXP_PREFIX_LEVEL_CB) {
		*bits = 1;	/*input*/
		len = data;	/*jmj*/
	} else if (m_type == EXP_PREFIX_LEVEL_CR) {
		/*len = exp_golomb((unsigned long) (-data * 2 ),  bits);*/
		*bits = 1;	/*input*/
		len = data;	/*jmj*/
	} else if (m_type == EXP_TOTAL_ZEROS_CB) {
		if (chroma_format_idc) {
			if (coeffs > 0) {
				/*assert(coeffs == 1);*/
				*bits =
				    codtab_totalzeros[chroma_format_idc -
						      1][totalzeros][coeffs -
								     1];
				len =
				    lentab_totalzeros[chroma_format_idc -
						      1][totalzeros][coeffs -
								     1];
			} else {
				*bits = 0;
				len = 0;
			}

		} else {
			*bits = 0;
			len = 0;
		}
	} else if (m_type == EXP_TOTAL_ZEROS_CR) {
		if (chroma_format_idc) {
			if (coeffs > 0) {
				/*assert(coeffs == 1);*/
				*bits =
				    codtab_totalzeros[chroma_format_idc -
						      1][totalzeros][coeffs -
								     1];
				len =
				    lentab_totalzeros[chroma_format_idc -
						      1][totalzeros][coeffs -
								     1];
			} else {
				*bits = 0;
				len = 0;
			}

		} else {
			*bits = 0;
			len = 0;
		}
	} else if (m_type == TERMINATE_BIT) {
		*bits = 1;
		len = 1;
	}

	return len;
}

#ifdef PROCESS_FUNCTION
static void process(int fill_bits,
	int chose_table,
	long ***temp_data, int mb_type,
	int *temp_len, int num_ref_idx_l0_active,
	int num_ref_idx_l1_active, int chroma_format_idc,
	int coeffs, int trailing,
	int totalzeros, int bit_offset,
	unsigned char *m_bit, int *numbits)
{
	int i;
	int j;
	VPU_DRV_DBG("bef numbits=%d, bit_offset=%d", *numbits,
		    bit_offset);

	for (i = 0; i < fill_bits; i++) {
		if (chose_table == 0)
			/*every bit use 4 mbs*/
			temp_data[chose_table][0][0] = 3;
		else
			/*every bit use 9 mbs*/
			temp_data[chose_table][0][0] = 8;
		temp_data[chose_table][1][0] = mb_type;

		for (j = 0; j <= temp_len[chose_table]; j++) {
			unsigned long bits;
			int len;
			len = getbits(temp_data[chose_table][j]
				      [0], &bits,
				      temp_data[chose_table][j]
				      [1],
				      num_ref_idx_l0_active,
				      num_ref_idx_l1_active,
				      chroma_format_idc, coeffs,
				      trailing, totalzeros);
			while (len > 0) {
				if (bit_offset + len >= 8) {
					m_bit[*numbits] |=
					    (bits >> (len - (8 - bit_offset)));
					(*numbits)++;
					len -= (8 - bit_offset);
					bits =
					    (bits << (32 - len)) >> (32 - len);
					bit_offset = 0;
				} else {
					m_bit[*numbits] |=
					    bits << (8 - bit_offset - len);
					bit_offset += len;
					len = 0;
				}
			}
		}
	}
	VPU_DRV_DBG("aft numbits=%d, bit_offset=%d", *numbits,
		    bit_offset);
}
#endif

/*----------------------------------------------------------------------------
-	_function
-	case : num_active_idx0 is zero
-----------------------------------------------------------------------------*/
#if H264_CAVLC_CREAT_STREAM_ENABLE
void h264_cavlc_creat_stream(u8 *strm, int *strmbitlen, int skip_run,
			     int num_active_idx0, int num_active_idx1,
			     int st_bitoffset, int aft_bitoffset, int mbtype,
			     int mvdxL0, int mvdyL0, int is_last_mb)
{
	/*int len; */
	int coeffs, trailing, totalzeros;
	int chroma_format_idc = 1;
	int skip_run_tmp = skip_run;
	int num_ref_idx_l0_active = num_active_idx0;
	int num_ref_idx_l1_active = num_active_idx1;
	int bit_offset = st_bitoffset;
	/*int mvx = mvdxL0; */
	/*int mvy = mvdyL0; */
	int aft_bit_offset = aft_bitoffset;
	int prefix_level = 0;
	int numbits = 0;
	unsigned char *m_bit = strm;

	int i, j, /*k, */ skip_cnt;
	int /*nplane, */ bit_num_last_skip = 0;
	/*unsigned long m_result[48][2][2]; */
	int fill_bits = 0, calc_total_bits = 0;
	int fill_mbs = 0, bitcnt = 0;
	int mb_type = mbtype;
	int chose_table = mbtype == 3 ? 1 : 0;
	int temp_len[2] = { 5, /*12, */ 2, /*9 */  };
	long temp_data[2][16][2] = {
		{
		 /* 25 bit  mb_skip_run=0x1800-1*/
		 {0x7E90 / 4 - 1, EXP_SKIP_RUN},
		 {0, EXP_MB_TYPE},	/* 1 bit*/
		 {0, EXP_REF_IDX_L0},	/* 0 bit or 1 bit*/
		 {0, EXP_MVD_X},	/* 1 bit*/
		 {0, EXP_MVD_Y},	/* 1 bit*/
		 {0, EXP_CBP}	/* 1 bit total=29 bit or total 30 bit*/
		 },
		/*{
		   // 2*N + 1// 25 bit  mb_skip_run=0x1800-1
		   {0x7E90/4 - 1,  EXP_SKIP_RUN},
		   {0,EXP_MB_TYPE}, // 1 // 1
		   {0,EXP_REF_IDX_L0}, // 0
		   {0,EXP_MVD_X}, // 1
		   {0,EXP_MVD_Y},                                    // 1
		   {16,EXP_CBP},               //yes    //              // 3
		   {0,EXP_QP_DELTA},           //yes                    // 1
		   {0,EXP_COEFF_TOKEN_CB},     //yes                    // 6
		   {1,EXP_PREFIX_LEVEL_CB},    //yes                    // 1
		   {0,EXP_TOTAL_ZEROS_CB},     //yes                    // 1
		   {0,EXP_COEFF_TOKEN_CR},     //yes                    // 6
		   {1,EXP_PREFIX_LEVEL_CR},    //need to update         // 1
		   {0,EXP_TOTAL_ZEROS_CR}      //yes // 1total 48 bit
		   }, */
		{
		 /* 25 bit mb_skip_run=0x1800-1*/
		 {0x7E90 / 4 - 1, EXP_SKIP_RUN},
		 {0, EXP_MB_TYPE},	/* 1 bit mbtype direct 0*/
		 {0, EXP_CBP}	/* 1 bit total=27 bit*/
		 },
		/*{
		   {0x7E90/4 - 1,  EXP_SKIP_RUN},
		   {0,EXP_MB_TYPE},            // 0                    // 1
		   {16,EXP_CBP},               //yes// 3    //total 46 bit
		   {0,EXP_QP_DELTA},           //yes
		   {0,EXP_COEFF_TOKEN_CB},     //yes
		   {1,EXP_PREFIX_LEVEL_CB},    //yes
		   {0,EXP_TOTAL_ZEROS_CB},     //yes
		   {0,EXP_COEFF_TOKEN_CR},     //yes
		   {1,EXP_PREFIX_LEVEL_CR},    //need to update
		   {0,EXP_TOTAL_ZEROS_CR}      //yes
		   } */
	};

	long tail_data[2][2] = {
		{0x7E90 / 4, EXP_SKIP_RUN},
		{1, TERMINATE_BIT}
	};

	/*
	   int  fill_len_pb[2][8][2] =
	   {
	   {
	   {0, 0},
	   {4, 0},
	   {4, 4},
	   {9, 0},
	   {4, 9},
	   {1, 0},
	   {1, 4},
	   {2, 0}
	   },
	   {
	   {0, 0},
	   {9, 0},
	   {1, 4},
	   {1, 0},
	   {1, 9},
	   {2, 0},
	   {2, 9},
	   {4, 0}
	   },
	   };
	 */
	coeffs = 1;
	trailing = 0;
	prefix_level = 0;
	numbits = 0;
	memset(m_bit, 0, sizeof(m_bit));
	totalzeros = 0;
	is_last_mb = is_last_mb > 0 ? 1 : 0;
	mb_type = 0;

	/*first encode,  pre many skip run,*/
	skip_cnt = skip_run_tmp / 0x1800 - 1;
	VPU_DRV_DBG("first skip_cnt=%d, skip_run=6144, chose_table=%d",
		    skip_cnt, chose_table);
	for (i = 0; i < skip_cnt; i++) {
		temp_data[chose_table][0][0] = 0x1800 - 1;	/*skip run*/
		temp_data[chose_table][1][0] = mb_type;

		for (j = 0; j <= temp_len[chose_table]; j++) {
			unsigned long bits;
			int len;
			len =
			    getbits(temp_data[chose_table][j][0], &bits,
				    temp_data[chose_table][j][1],
				    num_ref_idx_l0_active,
				    num_ref_idx_l1_active, chroma_format_idc,
				    coeffs, trailing, totalzeros);
			while (len > 0) {
				if (bit_offset + len >= 8) {
					m_bit[numbits] |=
					    (bits >> (len - (8 - bit_offset)));
					numbits++;
					len -= (8 - bit_offset);
					bits =
					    (bits << (32 - len)) >> (32 - len);
					bit_offset = 0;
				} else {
					m_bit[numbits] |=
					    bits << (8 - bit_offset - len);
					bit_offset += len;
					len = 0;
				}
			}
		}
	}

	VPU_DRV_DBG("first finish total bits=%d, st_bitoffset=%d",
		    numbits * 8 + bit_offset, st_bitoffset);

	/*second encode*/
	{			/*get last bits number*/
		unsigned long bits;
		tail_data[0][0] = (skip_run_tmp % 0x1800);
		bit_num_last_skip =
		    getbits(tail_data[0][0], &bits, tail_data[0][1],
			    num_ref_idx_l0_active, num_ref_idx_l1_active,
			    chroma_format_idc, coeffs, trailing, totalzeros);
	}

	/*calc use mb numbers for fill bits*/
	if (chose_table == 0)
		calc_total_bits =
		    st_bitoffset + skip_cnt * 29 + 29 + bit_num_last_skip +
		    is_last_mb;
	else
		calc_total_bits =
		    st_bitoffset + skip_cnt * 27 + 27 + bit_num_last_skip +
		    is_last_mb;
	VPU_DRV_DBG("st_bitoffset=%d\n", st_bitoffset);
	VPU_DRV_DBG("skip_cnt=%d\n", skip_cnt);
	VPU_DRV_DBG("bit_num_last_skip=%d\n", bit_num_last_skip);
	VPU_DRV_DBG("is_last_mb=%d", is_last_mb);

	bitcnt = calc_total_bits & 7;

	if (bitcnt == aft_bit_offset)
		fill_bits = 8;
	else if (bitcnt < aft_bit_offset)
		fill_bits = aft_bit_offset - bitcnt;
	else			/*bitcnt > aft_bit_offset*/
		fill_bits = 8 - bitcnt + aft_bit_offset;
	{/*calc fill bits and fill_mbs*/
		if (chose_table == 0)
			/*p frames every bit use 4 mbs*/
			fill_mbs = fill_bits * 4;
		else
			/*b frames every bit use 9 mbs*/
			fill_mbs = fill_bits * 9;
		VPU_DRV_DBG("fill_bits=%d, fill_mbs=%d", fill_bits, fill_mbs);
	}

	/*use fill_mbs for pack pixel*/
	temp_data[chose_table][0][0] = 0x1800 - 1 - fill_mbs;
	temp_data[chose_table][1][0] = mb_type;

	VPU_DRV_DBG("EXP_SKIP_RUN=%d\n",
		    temp_data[chose_table][0][0] + 1);
	VPU_DRV_DBG("mb_type=%d\n", mb_type);
	VPU_DRV_DBG("EXP_REF_IDX_L0=%d\n", num_ref_idx_l0_active);
	VPU_DRV_DBG("EXP_REF_IDX_L1=%d\n", num_ref_idx_l1_active);
	VPU_DRV_DBG("mvx=%d, mvy=%d\n", mvx, mvy);

	for (j = 0; j <= temp_len[chose_table]; j++) {
		unsigned long bits;
		int len;
		len =
		    getbits(temp_data[chose_table][j][0], &bits,
			    temp_data[chose_table][j][1],
			    num_ref_idx_l0_active,
			    num_ref_idx_l1_active,
			    chroma_format_idc, coeffs, trailing,
			    totalzeros);
		while (len > 0) {
			if (bit_offset + len >= 8) {
				m_bit[numbits] |=
				    (bits >> (len - (8 - bit_offset)));
				numbits++;
				len -= (8 - bit_offset);
				bits =
				    (bits << (32 - len)) >> (32 - len);
				bit_offset = 0;
			} else {
				m_bit[numbits] |=
				    bits << (8 - bit_offset -
					     len);
				bit_offset += len;
				len = 0;
			}
		}
	}

	VPU_DRV_DBG("second finish total bits=%d, aft_bit_offset=%d",
		    numbits * 8 + bit_offset, aft_bit_offset);

	/*three encode, fill bits*/
	VPU_DRV_DBG("bef numbits=%d, bit_offset=%d", numbits,
		    bit_offset);

	for (i = 0; i < fill_bits; i++) {
		if (chose_table == 0)
			/*every bit use 4 mbs*/
			temp_data[chose_table][0][0] = 3;
		else
			/*every bit use 9 mbs*/
			temp_data[chose_table][0][0] = 8;
		temp_data[chose_table][1][0] = mb_type;

		for (j = 0; j <= temp_len[chose_table]; j++) {
			unsigned long bits;
			int len;
			len = getbits(temp_data[chose_table][j]
				      [0], &bits,
				      temp_data[chose_table][j]
				      [1],
				      num_ref_idx_l0_active,
				      num_ref_idx_l1_active,
				      chroma_format_idc, coeffs,
				      trailing, totalzeros);
			while (len > 0) {
				if (bit_offset + len >= 8) {
					m_bit[numbits] |=
					    (bits >>
					     (len -
					      (8 -
					       bit_offset)));
					numbits++;
					len -= (8 - bit_offset);
					bits =
					    (bits << (32 - len))
					    >> (32 - len);
					bit_offset = 0;
				} else {
					m_bit[numbits] |=
					    bits << (8 -
						     bit_offset
						     - len);
					bit_offset += len;
					len = 0;
				}
			}
		}
	}
	VPU_DRV_DBG("aft numbits=%d, bit_offset=%d", numbits,
		    bit_offset);

	VPU_DRV_DBG("three finish total bits=%d, aft_bit_offset=%d",
		    numbits * 8 + bit_offset, aft_bit_offset);

	/*four encode , fill last skip run*/
	tail_data[0][0] = (skip_run_tmp % 0x1800);
	VPU_DRV_DBG("is_last_mb=%d, last skip_run=%d", is_last_mb,
		    tail_data[0][0]);

	for (j = 0; j < (1 + is_last_mb); j++) {
		unsigned long bits;
		int len;
		len =
		    getbits(tail_data[j][0], &bits, tail_data[j][1],
			    num_ref_idx_l0_active,
			    num_ref_idx_l1_active, chroma_format_idc,
			    coeffs, trailing, totalzeros);
		while (len > 0) {
			if (bit_offset + len >= 8) {
				m_bit[numbits] |=
				    (bits >> (len - (8 - bit_offset)));
				numbits++;
				len -= (8 - bit_offset);
				bits =
				    (bits << (32 - len)) >> (32 - len);
				bit_offset = 0;
			} else {
				m_bit[numbits] |=
				    bits << (8 - bit_offset - len);
				bit_offset += len;
				len = 0;
			}
		}
	}

	VPU_DRV_DBG("four finish total bits=%d, aft_bit_offset=%d",
		    numbits * 8 + bit_offset, aft_bit_offset);

	*strmbitlen = (numbits * 8 + bit_offset);

	VPU_DRV_DBG("total bits %d, qiuyu %d, input bitoffset %d",
		    (numbits * 8 + bit_offset),
		    (numbits * 8 + bit_offset) & 7, st_bitoffset);
}
#endif

static void h264_cavlc_creat_stream_active_not_zero_p1(int fill_bits,
	int chose_table,
	long ***temp_data, int mb_type,
	int *temp_len, int num_ref_idx_l0_active,
	int num_ref_idx_l1_active, int chroma_format_idc,
	int coeffs, int trailing,
	int totalzeros, int bit_offset,
	unsigned char *m_bit, int *numbits)
{
	int i;
	int j;
	VPU_DRV_DBG("bef numbits=%d, bit_offset=%d", *numbits,
		    it_offset);

	for (i = 0; i < fill_bits; i++) {
		if (chose_table == 0)
			/*every bit use 4 mbs*/
			temp_data[chose_table][0][0] = 3;
		else
			/*every bit use 9 mbs*/
			temp_data[chose_table][0][0] = 8;
		temp_data[chose_table][1][0] = mb_type;

		for (j = 0; j <= temp_len[chose_table]; j++) {
			unsigned long bits;
			int len;
			len = getbits(temp_data[chose_table][j]
				      [0], &bits,
				      temp_data[chose_table][j]
				      [1],
				      num_ref_idx_l0_active,
				      num_ref_idx_l1_active,
				      chroma_format_idc, coeffs,
				      trailing, totalzeros);
			while (len > 0) {
				if (bit_offset + len >= 8) {
					m_bit[*numbits] |=
					    (bits >>
					     (len -
					      (8 -
					       bit_offset)));
					(*numbits)++;
					len -= (8 - bit_offset);
					bits =
					    (bits << (32 - len))
					    >> (32 - len);
					bit_offset = 0;
				} else {
					m_bit[*numbits] |=
					    bits << (8 -
						     bit_offset
						     - len);
					bit_offset += len;
					len = 0;
				}
			}
		}
	}
	VPU_DRV_DBG("aft numbits=%d, bit_offset=%d", *numbits,
		    bit_offset);
}

/*----------------------------------------------------------------------------
	_function
	case : num_active_idx0 is not zero
	try new case.
-----------------------------------------------------------------------------*/
void h264_cavlc_creat_stream_active_not_zero(u8 *strm, int *strmbitlen,
					     int skip_run, int num_active_idx0,
					     int num_active_idx1,
					     int st_bitoffset,
					     int aft_bitoffset, int mbtype,
					     int mvdxL0, int mvdyL0,
					     int is_last_mb)
{
	/*int len; */
	int coeffs, trailing, totalzeros;
	int chroma_format_idc = 1;
	int skip_run_tmp = skip_run;
	int num_ref_idx_l0_active = num_active_idx0;
	int num_ref_idx_l1_active = num_active_idx1;
	int bit_offset = st_bitoffset;
	/*int mvx = mvdxL0;
	   int mvy = mvdyL0; */
	int aft_bit_offset = aft_bitoffset;
	int prefix_level = 0;
	int numbits = 0;
	unsigned char *m_bit = strm;

	int i, j, /*k, */ skip_cnt;
	int /*nplane, */ bit_num_last_skip = 0;
	/*unsigned long m_result[48][2][2]; */
	int fill_bits = 0, calc_total_bits = 0;
	int fill_mbs = 0, bitcnt = 0;
	int mb_type = 0;
	int chose_table = 0;
	int temp_len[1] = { 8 };
	long temp_data[1][16][2] = {
		{
		 {0x7E90 / 4 - 1, EXP_SKIP_RUN},
		 {0, EXP_MB_TYPE},	/* 1            // 1*/
		 {0, EXP_REF_IDX_L0},	/* 1*/
		 {0, EXP_MVD_X},	/* 1*/
		 {0, EXP_MVD_Y},	/* 1*/
		 {16, EXP_CBP},	/*yes  3*/
		 {0, EXP_QP_DELTA},	/*yes 1*/
		 {0, EXP_COEFF_TOKEN_CB},	/*yes 2*/
		 {0, EXP_COEFF_TOKEN_CR},	/*yes 2 total 37 bit*/
		 },
	};

	long tail_data[2][2] = {
		{0x7E90 / 4, EXP_SKIP_RUN},
		{1, TERMINATE_BIT}
	};
	/*int   fill_len_pb[2][8][2] =
	   {
	   {
	   {0, 0},
	   {4, 0},
	   {4, 4},
	   {9, 0},
	   {4, 9},
	   {1, 0},
	   {1, 4},
	   {2, 0}
	   },
	   {
	   {0, 0},
	   {9, 0},
	   {1, 4},
	   {1, 0},
	   {1, 9},
	   {2, 0},
	   {2, 9},
	   {4, 0}
	   },
	   }; */

	coeffs = 0;
	trailing = 0;
	prefix_level = 0;
	numbits = 0;
	memset(m_bit, 0, sizeof(m_bit));
	totalzeros = 0;
	is_last_mb = is_last_mb > 0 ? 1 : 0;
	mb_type = 0;

	/*first encode,  pre many skip run,*/
	skip_cnt = skip_run_tmp / 0x1800 - 1;
	VPU_DRV_DBG("first skip_cnt=%d, skip_run=6144, chose_table=%d",
		    skip_cnt, chose_table);
	for (i = 0; i < skip_cnt; i++) {
		temp_data[chose_table][0][0] = 0x1800 - 1;	/*skip run*/
		temp_data[chose_table][1][0] = mb_type;

		for (j = 0; j <= temp_len[chose_table]; j++) {
			unsigned long bits;
			int len;
			len =
			    getbits(temp_data[chose_table][j][0], &bits,
				    temp_data[chose_table][j][1],
				    num_ref_idx_l0_active,
				    num_ref_idx_l1_active, chroma_format_idc,
				    coeffs, trailing, totalzeros);
			VPU_DRV_DBG("%d, len=%d", j, len);
			while (len > 0) {
				if (bit_offset + len >= 8) {
					m_bit[numbits] |=
					    (bits >> (len - (8 - bit_offset)));
					numbits++;
					len -= (8 - bit_offset);
					bits =
					    (bits << (32 - len)) >> (32 - len);
					bit_offset = 0;
				} else {
					m_bit[numbits] |=
					    bits << (8 - bit_offset - len);
					bit_offset += len;
					len = 0;
				}
			}
		}
	}

	VPU_DRV_DBG("first finish total bits=%d, st_bitoffset=%d",
		    numbits * 8 + bit_offset, st_bitoffset);

	/*second encode*/
	{			/*get last bits number*/
		unsigned long bits;
		tail_data[0][0] = (skip_run_tmp % 0x1800);
		bit_num_last_skip =
		    getbits(tail_data[0][0], &bits, tail_data[0][1],
			    num_ref_idx_l0_active, num_ref_idx_l1_active,
			    chroma_format_idc, coeffs, trailing, totalzeros);
	}

	/*calc use mb numbers for fill bits*/
	if (chose_table == 0)
		calc_total_bits =
		    st_bitoffset + skip_cnt * 37 + 37 + bit_num_last_skip +
		    is_last_mb;
	else
		calc_total_bits =
		    st_bitoffset + skip_cnt * 37 + 37 + bit_num_last_skip +
		    is_last_mb;
	VPU_DRV_DBG("st_bitoffset=%d\n", st_bitoffset);
	VPU_DRV_DBG("skip_cnt=%d\n", skip_cnt);
	VPU_DRV_DBG("bit_num_last_skip=%d", bit_num_last_skip);
	VPU_DRV_DBG("is_last_mb=%d\n", is_last_mb);

	bitcnt = calc_total_bits & 7;

	if (bitcnt == aft_bit_offset)
		fill_bits = 8;
	else if (bitcnt < aft_bit_offset)
		fill_bits = aft_bit_offset - bitcnt;
	else			/*bitcnt > aft_bit_offset*/
		fill_bits = 8 - bitcnt + aft_bit_offset;
	{	/*calc fill bits and fill_mbs*/
		if (chose_table == 0)
			/*p frames every bit use 4 mbs*/
			fill_mbs = fill_bits * 4;
		else
			/*b frames every bit use 9 mbs*/
			fill_mbs = fill_bits * 9;
		VPU_DRV_DBG("fill_bits=%d, fill_mbs=%d", fill_bits, fill_mbs);
	}

	{/*use fill_mbs for pack pixel*/
		temp_data[chose_table][0][0] = 0x1800 - 1 - fill_mbs;
		temp_data[chose_table][1][0] = mb_type;

		for (j = 0; j <= temp_len[chose_table]; j++) {
			unsigned long bits;
			int len;
			len =
			    getbits(temp_data[chose_table][j][0], &bits,
				    temp_data[chose_table][j][1],
				    num_ref_idx_l0_active,
				    num_ref_idx_l1_active,
				    chroma_format_idc, coeffs, trailing,
				    totalzeros);
			while (len > 0) {
				if (bit_offset + len >= 8) {
					m_bit[numbits] |=
					    (bits >> (len - (8 - bit_offset)));
					numbits++;
					len -= (8 - bit_offset);
					bits =
					    (bits << (32 - len)) >> (32 - len);
					bit_offset = 0;
				} else {
					m_bit[numbits] |=
					    bits << (8 - bit_offset - len);
					bit_offset += len;
					len = 0;
				}
			}
		}
	}

	VPU_DRV_DBG("second finish total bits=%d, aft_bit_offset=%d",
		    numbits * 8 + bit_offset, aft_bit_offset);

	/*three encode, fill bits*/
	{
		h264_cavlc_creat_stream_active_not_zero_p1
			(fill_bits, chose_table, (long ***)temp_data,
			 mb_type, temp_len, num_ref_idx_l0_active,
			 num_ref_idx_l1_active, chroma_format_idc,
			 coeffs, trailing, totalzeros, bit_offset,
			 m_bit, &numbits);
	}

	VPU_DRV_DBG("three finish total bits=%d, aft_bit_offset=%d",
		    numbits * 8 + bit_offset, aft_bit_offset);

	/*four encode , fill last skip run*/
	tail_data[0][0] = (skip_run_tmp % 0x1800);
	VPU_DRV_DBG("is_last_mb=%d, last skip_run=%d", is_last_mb,
		    tail_data[0][0]);

	for (j = 0; j < (1 + is_last_mb); j++) {
		unsigned long bits;
		int len;
		len =
		    getbits(tail_data[j][0], &bits, tail_data[j][1],
			    num_ref_idx_l0_active,
			    num_ref_idx_l1_active, chroma_format_idc,
			    coeffs, trailing, totalzeros);
		while (len > 0) {
			if (bit_offset + len >= 8) {
				m_bit[numbits] |=
				    (bits >> (len - (8 - bit_offset)));
				numbits++;
				len -= (8 - bit_offset);
				bits =
				    (bits << (32 - len)) >> (32 - len);
				bit_offset = 0;
			} else {
				m_bit[numbits] |=
				    bits << (8 - bit_offset - len);
				bit_offset += len;
				len = 0;
			}
		}
	}

	VPU_DRV_DBG("four finish total bits=%d, aft_bit_offset=%d",
		    numbits * 8 + bit_offset, aft_bit_offset);

	*strmbitlen = (numbits * 8 + bit_offset);

	VPU_DRV_DBG("total bits %d, qiuyu %d, input bitoffset %d",
		    (numbits * 8 + bit_offset),
		    (numbits * 8 + bit_offset) & 7, st_bitoffset);
}

/*----------------------------------------------------------------------------
-	function
-
-----------------------------------------------------------------------------*/
void h264dec_cavlc_add__stream(struct strm_data_t *p_strm_data, u8 *strm,
			int strmstride, int *strmbitlen, int *skip_run_p,
			int skip_run_num)
{
	int stream_add_cnt = skip_run_num, i, j;
	int mb_skip_run, st_bit, aft_bit, st_bit_src, aft_bit_src;
	int fill_strm_bytes;
	u8 *fill_strm;
	u8 tmpbyte, bitmp;
	u8 *strm_start = (u8 *)p_strm_data->p_strm_buff_start;
	u8 *stream_buf = vmalloc(512 * 1024);

	if (stream_buf == NULL ||
	    p_strm_data->strm_buff_size >= (512 * 1024 - 4)) {
		if (stream_buf)
			vfree(stream_buf);
		VPU_DRV_INF("p_strm_data->strm_buff_size %d",
			    p_strm_data->strm_buff_size);
		return;
	}

	memcpy(stream_buf, strm_start, p_strm_data->strm_buff_size);

	for (i = 0; i < stream_add_cnt; i++) {
		strm_start = (u8 *)p_strm_data->p_strm_buff_start;
		fill_strm = strm + i * strmstride;

		mb_skip_run = skip_run_p[i * 3];
		st_bit = skip_run_p[i * 3 + 1];
		aft_bit = skip_run_p[i * 3 + 2];
		st_bit_src = st_bit;
		aft_bit_src = aft_bit;
		if (i) {
			for (j = 0; j < i; j++) {
				st_bit +=
				    (strmbitlen[j] -
				     (skip_run_p[j * 3 + 2] -
				      skip_run_p[j * 3 + 1]) -
				     (skip_run_p[j * 3 + 1] & 7));
				aft_bit +=
				    (strmbitlen[j] -
				     (skip_run_p[j * 3 + 2] -
				      skip_run_p[j * 3 + 1]) -
				     (skip_run_p[j * 3 + 1] & 7));
			}
		}

		fill_strm_bytes = (strmbitlen[i] + 7) / 8;

		strm_start += st_bit / 8;

		VPU_DRV_DBG("st_bit_src=%d, aft_bit_src=%d", st_bit_src,
			    aft_bit_src);
		VPU_DRV_DBG("st_bit=%d, aft_bit=%d, fill_strm_bytes=%d", st_bit,
			    aft_bit, fill_strm_bytes);
		if (st_bit & 7) {
			bitmp = 8 - (st_bit & 7);
			tmpbyte =
			    stream_buf[st_bit_src / 8] & (~((1 << bitmp) - 1));
			tmpbyte += (fill_strm[0] & ((1 << bitmp) - 1));

			*strm_start++ = tmpbyte;

			memcpy(strm_start, &fill_strm[1],
			       (fill_strm_bytes - 1));

			strm_start += (fill_strm_bytes - 1);

			if (aft_bit_src & 7) {
				bitmp = 8 - (aft_bit_src & 7);
				tmpbyte =
				    fill_strm[fill_strm_bytes -
					      1] & (~((1 << bitmp) - 1));
				tmpbyte +=
				    (stream_buf[aft_bit_src / 8] &
				     ((1 << bitmp) - 1));

				strm_start[-1] = tmpbyte;
				memcpy(strm_start,
				       &stream_buf[aft_bit_src / 8 + 1],
				       (p_strm_data->strm_buff_size - 1 -
					(aft_bit_src / 8)));
			} else {
				memcpy(strm_start, &stream_buf[aft_bit_src / 8],
				       (p_strm_data->strm_buff_size -
					(aft_bit_src / 8)));
			}
		} else {
			memcpy(strm_start, &fill_strm[0], fill_strm_bytes);

			strm_start += fill_strm_bytes;

			if ((aft_bit & 7) == 0)
				memcpy(strm_start, &stream_buf[aft_bit_src / 8],
				       (p_strm_data->strm_buff_size -
					(aft_bit_src / 8)));
			else {
				bitmp = 8 - (aft_bit & 7);
				tmpbyte = (strm_start[-1] >> bitmp) << bitmp;
				tmpbyte +=
				    (stream_buf[aft_bit_src / 8] &
				     ((1 << bitmp) - 1));
				strm_start[-1] = tmpbyte;
				memcpy(strm_start,
				       &stream_buf[aft_bit_src / 8 + 1],
				       (p_strm_data->strm_buff_size - 1 -
					(aft_bit_src / 8)));
			}
		}
	}

	vfree(stream_buf);
}

#if H264BSD_DECODE_CAVLC_ENABLE
static int h264bsd_decode_cavlc_res_p4(struct strm_data_t *p_strm_data,
				       u32 slice_type_nos, int *sub_mb_type,
				       int *sub_partition_count,
				       unsigned int *local_ref_count,
				       u32 mb_x, u32 mb_y, int list_count,
				       int mb_type, int *dct8x8_allowed,
				       struct seq_param_set_t *p_seq_param_set)
{
	int i;
	u32 tmp;
	u32 value;
	int list;
	s32 itmp;

	if (IS_B_SLICE(slice_type_nos)) {
		for (i = 0; i < 4; i++) {
			struct _p_mb_info *p = b_sub_mb_type_info;
			tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data,
								 &value);
			sub_mb_type[i] = value;
			if (value >= 13) {
				VPU_DRV_DBG("B sub_mb_type %u", value);
				VPU_DRV_PRT(4, "out of range");
				VPU_DRV_PRT(4, " at %d %d\n", mb_x, mb_y);
				return -1;
			}
			sub_partition_count[i] = p[value].partition_count;
			sub_mb_type[i] = p[value].type;
		}
	} else if (IS_P_SLICE(slice_type_nos)) {
		for (i = 0; i < 4; i++) {
			struct _p_mb_info *p = p_sub_mb_type_info;
			/*get_ue_golomb_31*/
			tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data,
								 &value);
			if (tmp != ROCKCHIP_OK) {
				VPU_DRV_DBG("err 2=%d", tmp);
				return tmp;
			}
			sub_mb_type[i] = value;
			if (value >= 4)
				VPU_DRV_DBG("P sub_mb_type %u", value);
				VPU_DRV_PRT(4, "out of range");
				VPU_DRV_PRT(4, " at %d %d\n", mb_x, mb_y);

			sub_partition_count[i] = p[value].partition_count;
			sub_mb_type[i] = p[value].type;
		}
	}

	for (list = 0; list < list_count; list++) {
		int ref_count = IS_REF0(mb_type) ? 1 : local_ref_count[list];
		for (i = 0; i < 4; i++) {
			if (IS_DIRECT(sub_mb_type[i]))
				continue;
			if (IS_DIR(sub_mb_type[i], 0, list)) {
				unsigned int tmp;
				if (ref_count == 1) {
					tmp = 0;
				} else if (ref_count == 2) {
					tmp =
					    h264bsd_get_bits(p_strm_data,
							     1) ^ 1;
				} else {
					tmp =
					    h264bsd_decode_exp_golomb_unsigned
						(p_strm_data, &value);
					if (tmp >= ref_count) {
						VPU_DRV_DBG("ref%u overflow\n",
							    tmp);
						return -1;
					}
				}
				/*ref[list][i]= tmp;*/
			} else {
				/*FIXME*/
				/*ref[list][i] = -1;*/
			}
		}
	}

	if (*dct8x8_allowed) {
		if (p_seq_param_set->direct8x8_inference_flag) {
			int idx;
			for (idx = 0; idx < 4; idx++) {
				if (sub_mb_type[idx] &
				    (MB_TYPE_16x8 |
				     MB_TYPE_8x16 |
				     MB_TYPE_8x8)) {
					*dct8x8_allowed = 0;
					break;
				}
			}
		} else {
			int idx;
			for (idx = 0; idx < 4; idx++) {
				if (sub_mb_type[idx] &
				    (MB_TYPE_16x8 |
				     MB_TYPE_8x16 |
				     MB_TYPE_8x8 |
				     MB_TYPE_DIRECT2)) {
					*dct8x8_allowed = 0;
					break;
				}
			}
		}
	}

	for (list = 0; list < list_count; list++) {
		/*int ref_count = 1; */
		for (i = 0; i < 4; i++) {
			if (IS_DIRECT(sub_mb_type[i]))
				continue;

			if (IS_DIR(sub_mb_type[i], 0, list)) {
				int j;
				for (j = 0; j < sub_partition_count[i]; j++) {
					int mx, my;
					tmp = h264bsd_decode_exp_golomb_signed
						(p_strm_data, &itmp);
					if (tmp != ROCKCHIP_OK) {
						VPU_DRV_DBG("err 3=%d", tmp);
						return tmp;
					}
					mx = itmp;

					tmp = h264bsd_decode_exp_golomb_signed
						(p_strm_data, &itmp);
					if (tmp != ROCKCHIP_OK) {
						VPU_DRV_DBG("err 4=%d", tmp);
						return tmp;
					}
					my = itmp;
				}
			}
		}
	}

	return ROCKCHIP_OK;
}

static int h264bsd_decode_cavlc_res_o(struct strm_data_t *p_strm_data,
				      u32 slice_type_nos, int *sub_mb_type,
				      int *sub_partition_count,
				      unsigned int *local_ref_count,
				      u32 mb_x, u32 mb_y, int list_count,
				      int mb_type, int *dct8x8_allowed,
				      struct seq_param_set_t *p_seq_param_set)
{
	int list;
	u32 value;
	u32 tmp;
	s32 itmp;
	int i;

	if (IS_16X16(mb_type)) {
		for (list = 0; list < list_count; list++) {
			unsigned int val;
			if (IS_DIR(mb_type, 0, list)) {
				if (local_ref_count[list] == 1) {
					val = 0;
				} else if (local_ref_count[list] == 2) {
					val =
					    h264bsd_get_bits(p_strm_data,
							     1) ^ 1;
				} else {
					val =
					    h264bsd_decode_exp_golomb_unsigned
						(p_strm_data, &value);
					if (val >= local_ref_count[list]) {
						VPU_DRV_DBG("ref%u overflow\n",
							    val);
						return -1;
					}
				}
			}
		}

		for (list = 0; list < list_count; list++) {
			if (IS_DIR(mb_type, 0, list)) {
				int mx, my;
				tmp = h264bsd_decode_exp_golomb_signed
					(p_strm_data, &itmp);
				if (tmp != ROCKCHIP_OK) {
					VPU_DRV_DBG("err 5=%d", tmp);
					return tmp;
				}
				mx = itmp;

				tmp = h264bsd_decode_exp_golomb_signed
					(p_strm_data, &itmp);
				if (tmp != ROCKCHIP_OK) {
					VPU_DRV_DBG("err 6=%d", tmp);
					return tmp;
				}
				my = itmp;
			}
		}
	} else if (IS_16X8(mb_type)) {
		for (list = 0; list < list_count; list++) {
			for (i = 0; i < 2; i++) {
				unsigned int val;
				if (!IS_DIR(mb_type, i, list))
					continue;

				if (local_ref_count[list] == 1) {
					val = 0;
				} else if (local_ref_count[list] ==
					   2) {
					val = h264bsd_get_bits
						(p_strm_data, 1) ^ 1;
				} else {
					val =
					    h264bsd_decode_exp_golomb_unsigned
						(p_strm_data, &value);
					if (val >= local_ref_count[list]) {
						VPU_DRV_DBG("ref%u overflow\n",
							    val);
						return -1;
					}
				}
			}
		}

		for (list = 0; list < list_count; list++) {
			for (i = 0; i < 2; i++) {
				int mx, my;
				if (!IS_DIR(mb_type, i, list))
					continue;

				tmp = h264bsd_decode_exp_golomb_signed
					(p_strm_data, &itmp);
				if (tmp != ROCKCHIP_OK) {
					VPU_DRV_DBG("err 7=%d", tmp);
					return tmp;
				}
				mx = itmp;

				tmp = h264bsd_decode_exp_golomb_signed
					(p_strm_data, &itmp);
				if (tmp != ROCKCHIP_OK) {
					VPU_DRV_DBG("err 8=%d", tmp);
					return tmp;
				}
				my = itmp;
			}
		}
	} else {
		for (list = 0; list < list_count; list++) {
			for (i = 0; i < 2; i++) {
				unsigned int val;
				if (!IS_DIR(mb_type, i, list))
					continue;

				if (local_ref_count[list] == 1) {
					val = 0;
				} else if (local_ref_count[list] == 2) {
					val =
					    h264bsd_get_bits(p_strm_data,
							     1) ^ 1;
				} else {
					val =
					    h264bsd_decode_exp_golomb_unsigned
						(p_strm_data, &value);
					if (val >= local_ref_count[list]) {
						VPU_DRV_DBG("ref%u overflow\n",
							    val);
						return -1;
					}
				}
			}
		}

		for (list = 0; list < list_count; list++) {
			for (i = 0; i < 2; i++) {
				int mx, my;
				if (!IS_DIR(mb_type, i, list))
					continue;

				tmp = h264bsd_decode_exp_golomb_signed
					(p_strm_data, &itmp);
				if (tmp != ROCKCHIP_OK) {
					VPU_DRV_DBG("err 9=%d", tmp);
					return tmp;
				}
				mx = itmp;

				tmp = h264bsd_decode_exp_golomb_signed
					(p_strm_data, &itmp);
				if (tmp != ROCKCHIP_OK) {
					VPU_DRV_DBG("err 10=%d", tmp);
					return tmp;
				}
				my = itmp;
			}
		}
	}

	return ROCKCHIP_OK;
}

static int h264_bsd_decode_cavlc_res_cbp_o(struct strm_data_t *p_strm_data,
					   u8 *nonzero_cnt_cache,
					   int mb_type,
					   int cbp)
{
	int p = 0, ret = 0;
	int new_cbp = 0, i8x8, i4x4;
	for (i8x8 = 0; i8x8 < 4; i8x8++) {
		if (cbp & (1 << i8x8)) {
			if (IS_8x8DCT(mb_type)) {
				uint8_t *nnz;
				for (i4x4 = 0; i4x4 < 4; i4x4++) {
					const int index = i4x4 +
						4 * i8x8 + p * 16;
					ret = decode_residual
						(p_strm_data,
						 index,
						 16,
						 nonzero_cnt_cache);
					if (ret < 0) {
						VPU_DRV_DBG("err, %d",
							    ret);
						/*if(ret == -3)*/
						return 0x1234;
						/*else*/
						/*      return -1;*/
					}
					VPU_DRV_INF("index=%d, n=%d\n",
						    p_strm_data->
						    strm_buff_read_bits,
						    index);
				}
				nnz =
				    &nonzero_cnt_cache[scan8[4*i8x8 + p*16]];
				nnz[0] += nnz[1] + nnz[8] + nnz[9];
				new_cbp |= !!nnz[0] << i8x8;
			} else {
				for (i4x4 = 0; i4x4 < 4; i4x4++) {
					const int index
					    = i4x4 + 4 * i8x8 + p * 16;
					ret = decode_residual
						(p_strm_data,
						 index,
						 16,
						 nonzero_cnt_cache);
					if (ret < 0) {
						VPU_DRV_DBG("err ret=%d", ret);
						/*if(ret == -3)*/
						return 0x1234;
						/*else*/
						/*      return -1;*/
					}
					VPU_DRV_INF("index=%d, n=%d\n",
						    p_strm_data->
						    strm_buff_read_bits,
						    index);
					new_cbp |=
					    nonzero_cnt_cache[scan8[index]] <<
						i8x8;
				}
			}
		} else {
			uint8_t *const nnz =
				&nonzero_cnt_cache[scan8[4 * i8x8 + p * 16]];
			nnz[0] = 0;
			nnz[1] = 0;
			nnz[8] = 0;
			nnz[9] = 0;
		}
	}

	return ROCKCHIP_OK;
}

static int h264_bsd_decode_cavlc_res_cbp(struct strm_data_t *p_strm_data,
	int mb_type, u8 *nonzero_cnt_cache, int cbp,
	struct seq_param_set_t *p_seq_param_set)
{
	int chroma_idx;
	int num_c8x8;
	u32 tmp;
	s32 itmp;
	int dquant;

	tmp = h264bsd_decode_exp_golomb_signed(p_strm_data, &itmp);
	if (tmp != ROCKCHIP_OK) {
		VPU_DRV_DBG("err 11=%d", tmp);
		return tmp;
	}
	dquant = itmp;

	VPU_DRV_INF("aft 3 index=%d, mb_type=0x%x\n",
		    p_strm_data->strm_buff_read_bits, mb_type);

	/*decode_luma_residual*/
	if (IS_INTR_a16x16(mb_type)) {
		int i4x4, i8x8, p = 0;

		/*decode dc*/
		if (decode_residual(p_strm_data,
				    LUMA_DC_BLOCK_INDEX + p,
				    16,
				    nonzero_cnt_cache) < 0) {
			VPU_DRV_DBG("decode_residual dc error!");
			return -1;
		}
		VPU_DRV_INF("aft 4 index=%d,",
			    p_strm_data->strm_buff_read_bits);
		VPU_DRV_PRT(4, " cbp=0x%x, mb_type=0x%x, cbp=0x%x\n",
			    cbp, mb_type, cbp);
		/*decode ac*/
		if (cbp & 15) {
			for (i8x8 = 0; i8x8 < 4; i8x8++) {
				for (i4x4 = 0; i4x4 < 4; i4x4++) {
					int index = i4x4 + 4 * i8x8 + p * 16;
					if (decode_residual
					    (p_strm_data, index, 15,
					     nonzero_cnt_cache) < 0) {
						VPU_DRV_DBG("ac error!");
						return -1;
					}
				}
			}
			/*return 0xf;*/
		} else {
			fill_rectangle(&nonzero_cnt_cache[scan8[p * 16]],
				       4, 4, 8, 0, 1);
		}
	} else {
		tmp = h264_bsd_decode_cavlc_res_cbp_o(p_strm_data,
						      nonzero_cnt_cache,
						      mb_type,
						      cbp);
		if (tmp != ROCKCHIP_OK)
			return tmp;
	}

	VPU_DRV_INF("aft 5 index=%d, cbp=0x%x, mb_type=0x%x\n",
		    p_strm_data->strm_buff_read_bits, cbp, mb_type);

	/*decode chroma residual*/
	num_c8x8 = p_seq_param_set->chroma_format_idc;
	if (cbp & 0x30) {	/*dc*/
		for (chroma_idx = 0; chroma_idx < 2; chroma_idx++)
			if (decode_residual(p_strm_data,
					    CHROMA_DC_BLOCK_INDEX + chroma_idx,
					    4 * num_c8x8,
					    nonzero_cnt_cache) < 0) {
				VPU_DRV_DBG("decode_residual (cbp&0x30) err!");
				return -1;
			}
	}
	VPU_DRV_INF("aft 6 index=%d, cbp=0x%x, mb_type=0x%x\n",
		    p_strm_data->strm_buff_read_bits, cbp, mb_type);
	if (cbp & 0x20) {	/*ac*/
		int i4x4, i8x8;
		for (chroma_idx = 0; chroma_idx < 2; chroma_idx++) {
			for (i8x8 = 0; i8x8 < num_c8x8; i8x8++) {
				for (i4x4 = 0; i4x4 < 4; i4x4++) {
					const int index =
					    16 + 16 * chroma_idx +
						8 * i8x8 + i4x4;
					if (decode_residual
					    (p_strm_data, index,
					     15, nonzero_cnt_cache) < 0) {
						VPU_DRV_DBG("error!");
						return -1;
					}
				}
			}
		}
	} else {
		fill_rectangle(&nonzero_cnt_cache[scan8[16]], 4, 4, 8, 0, 1);
		fill_rectangle(&nonzero_cnt_cache[scan8[32]], 4, 4, 8, 0, 1);
	}

	VPU_DRV_INF("aft 7 index=%d, cbp=0x%x, mb_type=0x%x\n",
		    p_strm_data->strm_buff_read_bits, cbp, mb_type);

	return ROCKCHIP_OK;
}

static int h264bsd_decode_cavlc_res(struct strm_data_t *p_strm_data,
				    struct slice_header_t *p_slice_header,
				    struct seq_param_set_t *p_seq_param_set,
				    struct pic_param_set_t *p_pic_param_set,
				    u8 *non_zero_count,
				    s32 *skip_run_num,
				    int *skip_run_tmp,
				    s32 *frame_last_mb)
{
	/*get mb data; MB decoder*/
	int mb_cnt = 0;
	int frame_mb_cnt =
		p_seq_param_set->pic_width_in_mbs *
		p_seq_param_set->pic_height_in_mbs;
	int mb_skip_run, mb_type;
	u32 slice_type_nos = p_slice_header->slice_type;
	int dct8x8_allowed = p_pic_param_set->transform8x8_flag;
	int partition_count = 0, list_count = 1;
	int sub_mb_type[4], cbp;
	int sub_partition_count[4];
	/*int dquant;*/
	int intra16x16_pred_mode = 0;
	int intra16x16_pred_mode_chroma = 0;
	u8 nonzero_cnt_cache[15 * 8];
	int stream_bit_offset = 0;
	u32 mb_w;
	u32 mb_x;
	u32 mb_y = 0;
	u32 tmp;
	u32 value;
	int count;
	/*s32 itmp;*/
	int i;

	unsigned int local_ref_count[2] = { 0, 0 };

	/*init vlc table; move to decoder init*/
	/*ff_h264_decode_init_vlc();*/

	if (IS_I_SLICE(slice_type_nos))	/*I slice not do this*/
		return ROCKCHIP_OK;

	/*tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);*/
	/*tmp = h264bsd_decode_exp_golomb_signed(p_strm_data, &itmp);*/

	/* clear non_zero_count for last line*/
	memset(non_zero_count, 0, 1024 * 8);
	memset(nonzero_cnt_cache, 0, 15 * 8);
	mb_w = p_seq_param_set->pic_width_in_mbs;
	mb_x = 0;
	mb_y = 0;
	*skip_run_num = 0;

	if (IS_P_SLICE(slice_type_nos) || IS_B_SLICE(slice_type_nos))
		local_ref_count[0] = p_slice_header->num_ref_idx_l0_active;

	if (IS_B_SLICE(slice_type_nos)) {
		if (p_slice_header->num_ref_idx_active_override_flag)
			local_ref_count[1] =
				p_slice_header->num_ref_idx_l1_active;
		else
			local_ref_count[1] =
				p_pic_param_set->num_ref_idx_l1_active;
	}
	if (IS_B_SLICE(slice_type_nos))
		list_count = 2;
	else if (IS_P_SLICE(slice_type_nos))
		list_count = 1;

	VPU_DRV_INF("list_count=%d\n", list_count);
	VPU_DRV_INF("local_ref_count[0]=%d\n", local_ref_count[0]);
	VPU_DRV_INF("local_ref_count[1]=%d\n", local_ref_count[1]);

	for (mb_cnt = 0; mb_cnt < frame_mb_cnt; mb_cnt++) {
		stream_bit_offset = p_strm_data->strm_buff_read_bits;

		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK) {
			VPU_DRV_DBG("h264bsd_decode_exp_golomb_unsigned 0=%d",
				    tmp);
			return tmp;
		}
		mb_skip_run = value;
		if (mb_skip_run >= 8192) {
			if (IS_B_SLICE(slice_type_nos)) {
				VPU_DRV_DBG("B_SLICE mb_skip_run=%d\n",
					    mb_skip_run);
				VPU_DRV_DBG("mb_cnt=%d\n", mb_cnt);
				VPU_DRV_DBG("streamsize=%d\n",
					    p_strm_data->strm_buff_size);
			} else {
				VPU_DRV_DBG("mb_skip_run=%d\n", mb_skip_run);
				VPU_DRV_DBG("mb_cnt=%d\n", mb_cnt);
				VPU_DRV_DBG("streamsize=%d\n",
					    p_strm_data->strm_buff_size);
			}
			if (IS_B_SLICE(slice_type_nos)) {
				VPU_DRV_INF("B_SLICE mb_skip_run=%d,mb_cnt=%d",
					    mb_skip_run, mb_cnt);
			} else {
				VPU_DRV_INF("mb_skip_run=%d, mb_cnt=%d",
					    mb_skip_run, mb_cnt);
			}
			skip_run_tmp[(*skip_run_num) * 3] = mb_skip_run;
			skip_run_tmp[(*skip_run_num) * 3 + 1] =
				stream_bit_offset;	/*st_bit*/
			skip_run_tmp[(*skip_run_num) * 3 + 2] =
				p_strm_data->strm_buff_read_bits;/*aft_bit*/
			*skip_run_num = *skip_run_num + 1;
			/*return 0x1234;*/
			if (p_strm_data->strm_buff_size > 170 * 1024)
				return ROCKCHIP_OK;
		}

		mb_cnt += mb_skip_run;
		if (mb_cnt >= frame_mb_cnt - 1) {
			if (mb_skip_run >= 8192) {
				VPU_DRV_DBG("frame_last_mb mb_cnt=%d\n",
					    mb_cnt);
				VPU_DRV_DBG("mb_skip_run=%d\n",
					    mb_skip_run);
				*frame_last_mb = 1;
			}
			break;
		}
		if (mb_cnt > (frame_mb_cnt - 8192))
			/*early exit, less 8192 don't have mb_skip_run
			  more 8192*/
			return ROCKCHIP_OK;

		for (count = 0; count < mb_skip_run; count++) {
			init_nnz_cache(non_zero_count, nonzero_cnt_cache,
				       mb_x, mb_y);

			update_top_nnz(non_zero_count, nonzero_cnt_cache,
				       mb_w, &mb_x, &mb_y);
		}

		init_nnz_cache(non_zero_count, nonzero_cnt_cache,
			       mb_x, mb_y);

		VPU_DRV_INF("bef mbtype index=%d\n",
			    p_strm_data->strm_buff_read_bits);
		tmp =
		    h264bsd_decode_exp_golomb_unsigned(p_strm_data,
						       &value);
		if (tmp != ROCKCHIP_OK) {
			VPU_DRV_DBG("h264bsd_decode_exp_golomb_unsigned 1=%d",
				    tmp);
			return tmp;
		}
		mb_type = value;
		VPU_DRV_INF("mb_type %d, mby %d, mbx %d\n", mb_type,
			    mb_y, mb_x);
		if (IS_B_SLICE(slice_type_nos)) {
			if (mb_type < 23) {
				partition_count =
				    b_mb_type_info[mb_type].partition_count;
				mb_type = b_mb_type_info[mb_type].type;
			} else {
				mb_type -= 23;
				goto DECODE_INTRA_MB;
			}
		} else if (IS_P_SLICE(slice_type_nos)) {
			if (mb_type < 5) {
				partition_count =
				    p_mb_type_info[mb_type].partition_count;
				mb_type = p_mb_type_info[mb_type].type;
			} else {
				mb_type -= 5;
				goto DECODE_INTRA_MB;
			}
		} else {
			partition_count = 0;
DECODE_INTRA_MB:
			if (mb_type > 25) {
				VPU_DRV_DBG("mb_type %d in slice too large",
					    mb_type);
				VPU_DRV_INF("mb_type %d in slice too large\n",
					    mb_type);
				return -1;
			}
			partition_count = 0;
			cbp = i_mb_type_info[mb_type].cbp;
			intra16x16_pred_mode =
				i_mb_type_info[mb_type].pred_mode;
			mb_type = i_mb_type_info[mb_type].type;
		}

		if (IS_INTRA_PCM(mb_type)) {
			VPU_DRV_DBG("IS_INTRA_PCM NOT SUPPORT");
			return ROCKCHIP_NOK;
		}

		VPU_DRV_INF("aft 0 index=%d, mb_type=0x%x\n",
			    p_strm_data->strm_buff_read_bits, mb_type);
		VPU_DRV_INF("partition_count=%d, cbp=0x%x\n",
			    partition_count, cbp);
		if (IS_INTRA(mb_type)) {
			if (IS_INTR_a4x4(mb_type)) {
				int mode = 0;
				int di = 1;
				bool ret;
				int rem_mode;
				if (dct8x8_allowed &&
				    h264bsd_get_bits(p_strm_data, 1)) {
					mb_type |= MB_TYPE_8x8DCT;
					di = 4;
				}

				for (i = 0; i < 16; i += di) {
					ret = h264bsd_get_bits(p_strm_data, 1);
					if (ret)
						continue;

					rem_mode =
					    h264bsd_get_bits(p_strm_data, 3);
					mode = rem_mode + (rem_mode >= mode);
				}
			}
			/*decode chroma*/
			tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data,
								 &value);
			if (tmp != ROCKCHIP_OK) {
				VPU_DRV_DBG("err return 1.1=%d", tmp);
				return tmp;
			}
			intra16x16_pred_mode_chroma = value;
		} else if (partition_count == 4) {
			tmp = h264bsd_decode_cavlc_res_p4(p_strm_data,
							  slice_type_nos,
							  sub_mb_type,
							  sub_partition_count,
							  local_ref_count,
							  mb_x,
							  mb_y,
							  list_count,
							  mb_type,
							  &dct8x8_allowed,
							  p_seq_param_set);
			if (tmp != ROCKCHIP_OK)
				return tmp;
		} else if (IS_DIRECT(mb_type)) {
			/*ff_h264_pred_direct_motion(h, &mb_type);*/
			dct8x8_allowed &=
				p_seq_param_set->direct8x8_inference_flag;
		} else {
			tmp = h264bsd_decode_cavlc_res_o(p_strm_data,
							 slice_type_nos,
							 sub_mb_type,
							 sub_partition_count,
							 local_ref_count,
							 mb_x,
							 mb_y,
							 list_count,
							 mb_type,
							 &dct8x8_allowed,
							 p_seq_param_set);
			if (tmp != ROCKCHIP_OK)
				return tmp;
		}

		VPU_DRV_INF("aft 1 index=%d, mb_type=0x%x\n",
			    p_strm_data->strm_buff_read_bits, mb_type);
		if (!IS_INTR_a16x16(mb_type)) {
			tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data,
								 &value);
			if (tmp != ROCKCHIP_OK) {
				VPU_DRV_DBG("err 11=%d", tmp);
				return tmp;
			}
			cbp = value;

			if (cbp > 47) {
				VPU_DRV_DBG("cbp too large (%u) at %d %d\n",
					    cbp, mb_x, mb_y);
				return -1;
			}
			if (IS_INTR_a4x4(mb_type))
				cbp = golomb_to_intra4x4_cbp[cbp];
			else
				cbp = golomb_to_inter_cbp[cbp];
		}

		if (dct8x8_allowed && (cbp & 15) && !IS_INTRA(mb_type))
			mb_type |=
			    MB_TYPE_8x8DCT *
			    h264bsd_get_bits(p_strm_data, 1);

		VPU_DRV_INF("aft 2 index=%d, cbp=0x%x, mb_type=0x%x\n",
			    p_strm_data->strm_buff_read_bits, cbp, mb_type);
		if (cbp || IS_INTR_a16x16(mb_type)) {
			tmp = h264_bsd_decode_cavlc_res_cbp(p_strm_data,
							    mb_type,
							    nonzero_cnt_cache,
							    cbp,
							    p_seq_param_set);
			if (tmp != ROCKCHIP_OK)
				return tmp;
		} else {
			fill_rectangle(&nonzero_cnt_cache[scan8[0]],
				       4, 4, 8, 0, 1);
			fill_rectangle(&nonzero_cnt_cache[scan8[16]],
				       4, 4, 8, 0, 1);
			fill_rectangle(&nonzero_cnt_cache[scan8[32]],
				       4, 4, 8, 0, 1);
		}

		update_top_nnz(non_zero_count, nonzero_cnt_cache,
			       mb_w, &mb_x, &mb_y);

		VPU_DRV_INF("h264bsd_decode_mb_cavlc mb_finish ");
		VPU_DRV_PRT(0, "index=%d, mby %d, mbx %d\n",
			    p_strm_data->strm_buff_read_bits,
			    mb_y, mb_x);
	}

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
	_function

-----------------------------------------------------------------------------*/
u32 h264bsd_decode_cavlc(struct strm_data_t *p_strm_data,
			 struct seq_param_set_t *p_seq_param_set,
			 struct pic_param_set_t *p_pic_param_set,
			 struct slice_header_t *p_slicehead_cavlc,
			 struct nal_unit_t *p_nal_unit,
			 u32 num_ref_frames,
			 int *skip_run_tmp,
			 u8 *non_zero_count,
			 s32 *skip_run_num, s32 *frame_last_mb)
{
/* _variables */

	u32 tmp, i, value;
	s32 itmp;
	u32 pic_size_in_mbs;
	u32 strm_pos;
	struct strm_data_t _strm_data_cavlc;
	struct slice_header_t *p_slice_header = NULL;

/* _code */

	ASSERT(p_strm_data);
	ASSERT(p_slice_header);
	ASSERT(p_seq_param_set);
	ASSERT(p_pic_param_set);
	ASSERT(p_nal_unit->nal_unit_type == NAL_CODED_SLICE ||
	       p_nal_unit->nal_unit_type == NAL_CODED_SLICE_IDR ||
	       p_nal_unit->nal_unit_type == NAL_CODED_SLICE_EXT);

	p_slice_header = p_slicehead_cavlc;

	memset(p_slice_header, 0, sizeof(struct slice_header_t));
	memcpy(&_strm_data_cavlc, p_strm_data, sizeof(struct strm_data_t));
	p_strm_data = &_strm_data_cavlc;

	pic_size_in_mbs =
	    p_seq_param_set->pic_width_in_mbs *
	    p_seq_param_set->pic_height_in_mbs;
	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	p_slice_header->first_mb_in_slice = value;
	if (value >= pic_size_in_mbs) {
		/*ERROR_PRINT("first_mb_in_slice");*/
		return ROCKCHIP_NOK;
	}

	VPU_DRV_DBG("\tfirst_mb_in_slice %4d\n", value);

	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
	VPU_DRV_DBG("slice_type %d, %d\n", tmp, value);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	p_slice_header->slice_type = value;
	/* slice type has to be either I, P or B slice. _only I slice is
	 * allowed when current NAL unit is an IDR NAL unit or num_ref_frames
	 * is 0 */
	if (!(IS_I_SLICE(p_slice_header->slice_type) ||
	      ((IS_P_SLICE(p_slice_header->slice_type) ||
		IS_B_SLICE(p_slice_header->slice_type)) &&
	       p_nal_unit->nal_unit_type != NAL_CODED_SLICE_IDR &&
	       p_seq_param_set->num_ref_frames && num_ref_frames))) {
		VPU_DRV_DBG("num_ref_frames %d, %d\n",
			    p_seq_param_set->num_ref_frames, num_ref_frames);
		return ROCKCHIP_NOK;
	}

	tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	p_slice_header->pic_parameter_set_id = value;
	if (p_slice_header->pic_parameter_set_id !=
	    p_pic_param_set->pic_parameter_set_id) {
		ERR_PRINT("pic_parameter_set_id");
		return ROCKCHIP_NOK;
	}

	/* log2(max_frame_num) -> num bits to represent frame_num */
	i = 0;
	while (p_seq_param_set->max_frame_num >> i)
		i++;
	i--;

	tmp = h264bsd_get_bits(p_strm_data, i);
	if (tmp == END_OF_STREAM)
		return ROCKCHIP_NOK;
	/* removed for XXXXXXXX compliance */
	/*
	   if(IS_IDR_NAL_UNIT(p_nal_unit) && tmp != 0)
	   {
	   ERROR_PRINT("frame_num");
	   return ROCKCHIP_NOK;
	   }
	 */
	p_slice_header->frame_num = tmp;

	if (!p_seq_param_set->frm_mbs_only_flag) {
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		p_slice_header->field_pic_flag = tmp;
		if (p_slice_header->field_pic_flag) {
			tmp = h264bsd_get_bits(p_strm_data, 1);
			if (tmp == END_OF_STREAM)
				return ROCKCHIP_NOK;
			p_slice_header->bottom_field_flag = tmp;
		}
	}

	if (IS_IDR_NAL_UNIT(p_nal_unit)) {
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		p_slice_header->idr_pic_id = value;
		if (value > 65535) {
			ERR_PRINT("idr_pic_id");
			return ROCKCHIP_NOK;
		}
	}

	strm_pos = p_strm_data->strm_buff_read_bits;
	p_strm_data->emul_byte_count = 0;
	if (p_seq_param_set->pic_order_cnt_type == 0) {
		/* log2(max_pic_order_cnt_lsb) -> num bits to represent
		   pic_order_cnt_lsb */
		i = 0;
		while (p_seq_param_set->max_pic_order_cnt_lsb >> i)
			i++;
		i--;

		tmp = h264bsd_get_bits(p_strm_data, i);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		p_slice_header->pic_order_cnt_lsb = tmp;

		if (p_pic_param_set->pic_order_present_flag &&
		    !p_slice_header->field_pic_flag) {
			tmp =
			    h264bsd_decode_exp_golomb_signed(p_strm_data,
							     &itmp);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			p_slice_header->delta_pic_order_cnt_bottom = itmp;
		}

		/* check that pic_order_cnt for IDR picture will be zero. _see
		 * decode_pic_order_cnt function to understand the logic here*/
		/* removed for XXXXXXXX compliance */
		/*
		   if(IS_IDR_NAL_UNIT(p_nal_unit) &&
		   ((p_slice_header->pic_order_cnt_lsb >
		   p_seq_param_set->max_pic_order_cnt_lsb / 2) ||
		   MIN((s32) p_slice_header->pic_order_cnt_lsb,
		   (s32) p_slice_header->pic_order_cnt_lsb +
		   p_slice_header->delta_pic_order_cnt_bottom) != 0))
		   {
		   return ROCKCHIP_NOK;
		   }
		 */
	}

	if ((p_seq_param_set->pic_order_cnt_type == 1) &&
	    !p_seq_param_set->delta_pic_order_always_zero_flag) {
		tmp = h264bsd_decode_exp_golomb_signed(p_strm_data, &itmp);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		p_slice_header->delta_pic_order_cnt[0] = itmp;

		if (p_pic_param_set->pic_order_present_flag &&
		    !p_slice_header->field_pic_flag) {
			tmp =
			    h264bsd_decode_exp_golomb_signed(p_strm_data,
							     &itmp);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			p_slice_header->delta_pic_order_cnt[1] = itmp;
		}

		/* check that pic_order_cnt for IDR picture will be zero. _see
		 * decode_pic_order_cnt function to understand the logic here*/
		if (IS_IDR_NAL_UNIT(p_nal_unit) &&
		    (p_slice_header->field_pic_flag ?
		     p_slice_header->bottom_field_flag ?
		     p_slice_header->delta_pic_order_cnt[0] +
		     p_seq_param_set->offset_for_top_to_bottom_field +
		     p_slice_header->delta_pic_order_cnt[1] != 0 :
		     p_slice_header->delta_pic_order_cnt[0] != 0 :
		     MIN(p_slice_header->delta_pic_order_cnt[0],
			 p_slice_header->delta_pic_order_cnt[0] +
			 p_seq_param_set->offset_for_top_to_bottom_field +
			 p_slice_header->delta_pic_order_cnt[1]) != 0)) {
			return ROCKCHIP_NOK;
		}
	}

	p_slice_header->poc_length =
	    p_strm_data->strm_buff_read_bits - strm_pos;
	p_slice_header->poc_length_hw =
	    p_strm_data->strm_buff_read_bits - strm_pos -
	    8 * p_strm_data->emul_byte_count;
	if (p_pic_param_set->redundant_pic_cnt_present_flag) {
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		p_slice_header->redundant_pic_cnt = value;
		if (value > 127) {
			ERR_PRINT("redundant_pic_cnt");
			return ROCKCHIP_NOK;
		}

		/* don't decode redundant slices */
		if (value != 0) {
			DEBUG_PRINT(("REDUNDANT PICTURE SLICE\n"));
			/* return ROCKCHIP_NOK; */
		}
	}

	if (IS_B_SLICE(p_slice_header->slice_type)) {
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		p_slice_header->direct_spatial_mv_pred_flag = tmp;
	}
	if (IS_P_SLICE(p_slice_header->slice_type) ||
	    IS_B_SLICE(p_slice_header->slice_type)) {
		tmp = h264bsd_get_bits(p_strm_data, 1);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_NOK;
		p_slice_header->num_ref_idx_active_override_flag = tmp;

		if (p_slice_header->num_ref_idx_active_override_flag) {
			tmp =
			    h264bsd_decode_exp_golomb_unsigned(p_strm_data,
							       &value);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			if (value > 31 ||
			    (p_slice_header->field_pic_flag == 0 &&
			     value > 15)) {
				ERR_PRINT("num_ref_idx_l0_active_minus1");
				return ROCKCHIP_NOK;
			}
			p_slice_header->num_ref_idx_l0_active = value + 1;

			if (IS_B_SLICE(p_slice_header->slice_type)) {
				tmp =
				    h264bsd_decode_exp_golomb_unsigned
				    (p_strm_data, &value);
				if (tmp != ROCKCHIP_OK)
					return tmp;
				if (value > 31 ||
				    (p_slice_header->field_pic_flag == 0 &&
				     value > 15)) {
					ERR_PRINT
					    ("num_ref_idx_l1_active_minus1");
					return ROCKCHIP_NOK;
				}
				p_slice_header->num_ref_idx_l1_active =
				    value + 1;
			}
		}
		/* set num_ref_idx_l0_active from pic param set */
		else {
			/* if value (minus1) in picture parameter
			 * set exceeds 15 and
			 * current picture is not field picture,
			 * it should have been
			 * overridden here */
			if ((p_pic_param_set->num_ref_idx_l0_active > 16 &&
			     !p_slice_header->field_pic_flag) ||
			    (IS_B_SLICE(p_slice_header->slice_type) &&
			     p_pic_param_set->num_ref_idx_l1_active > 16 &&
			     !p_slice_header->field_pic_flag)) {
				ERR_PRINT("num_ref_idx_active_override_flag");
				return ROCKCHIP_NOK;
			}
			p_slice_header->num_ref_idx_l0_active =
			    p_pic_param_set->num_ref_idx_l0_active;
			p_slice_header->num_ref_idx_l1_active =
			    p_pic_param_set->num_ref_idx_l1_active;
		}
	}

	if (!IS_I_SLICE(p_slice_header->slice_type)) {
		tmp = _ref_pic_list_reordering
			(p_strm_data,
			 &p_slice_header->ref_pic_list_reordering,
			 p_slice_header->num_ref_idx_l0_active,
			 p_slice_header->field_pic_flag ?
				2 * p_seq_param_set->max_frame_num :
				p_seq_param_set->max_frame_num,
			 p_nal_unit->nal_unit_type == NAL_CODED_SLICE_EXT);
		if (tmp != ROCKCHIP_OK)
			return tmp;
	}
	if (IS_B_SLICE(p_slice_header->slice_type)) {
		tmp = _ref_pic_list_reordering
			(p_strm_data,
			 &p_slice_header->ref_pic_list_reorderingL1,
			 p_slice_header->num_ref_idx_l1_active,
			 p_slice_header->field_pic_flag ?
				2 * p_seq_param_set->max_frame_num :
				p_seq_param_set->max_frame_num,
			 p_nal_unit->nal_unit_type == NAL_CODED_SLICE_EXT);
		if (tmp != ROCKCHIP_OK)
			return tmp;
	}

	if ((p_pic_param_set->weighted_pred_flag &&
	     IS_P_SLICE(p_slice_header->slice_type)) ||
	    (p_pic_param_set->weighted_bi_pred_idc == 1 &&
	     IS_B_SLICE(p_slice_header->slice_type))) {
		tmp =
		    _pred_weight_table(p_strm_data, p_slice_header,
				       p_seq_param_set->mono_chrome);
		if (tmp != ROCKCHIP_OK)
			return tmp;
	}

	if (p_nal_unit->nal_ref_idc != 0) {
		tmp =
		    _dec_ref_pic_marking(p_strm_data,
					 &p_slice_header->dec_ref_pic_marking,
					 IS_IDR_NAL_UNIT(p_nal_unit),
					 p_seq_param_set->num_ref_frames);
		if (tmp != ROCKCHIP_OK)
			return tmp;
	} else {
		p_slice_header->dec_ref_pic_marking.strm_len = 0;
	}

	if (p_pic_param_set->entropy_coding_mode_flag &&
	    !IS_I_SLICE(p_slice_header->slice_type)) {
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (value > 2 || tmp != ROCKCHIP_OK) {
			ERR_PRINT("cabac_init_idc");
			return ROCKCHIP_NOK;
		}
		p_slice_header->cabac_init_idc = value;
	}

	/* decode slice_qp_delta and check that initial QP for the slice will
	   be on the range [0, 51] */
	tmp = h264bsd_decode_exp_golomb_signed(p_strm_data, &itmp);
	if (tmp != ROCKCHIP_OK)
		return tmp;
	p_slice_header->slice_qp_delta = itmp;
	itmp += (s32) p_pic_param_set->pic_init_qp;
	if ((itmp < 0) || (itmp > 51)) {
		ERR_PRINT("slice_qp_delta");
		return ROCKCHIP_NOK;
	}

	if (p_pic_param_set->deblocking_filter_control_present_flag) {
		tmp = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &value);
		if (tmp != ROCKCHIP_OK)
			return tmp;
		p_slice_header->disable_deblocking_filter_idc = value;
		if (p_slice_header->disable_deblocking_filter_idc > 2) {
			ERR_PRINT("disable_deblocking_filter_idc");
			return ROCKCHIP_NOK;
		}

		if (p_slice_header->disable_deblocking_filter_idc != 1) {
			tmp =
			    h264bsd_decode_exp_golomb_signed(p_strm_data,
							     &itmp);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			if ((itmp < -6) || (itmp > 6)) {
				ERR_PRINT("slice_alpha_c0_offset_div2");
				return ROCKCHIP_NOK;
			}
			p_slice_header->slice_alpha_c0_offset = itmp/** 2*/;

			tmp =
			    h264bsd_decode_exp_golomb_signed(p_strm_data,
							     &itmp);
			if (tmp != ROCKCHIP_OK)
				return tmp;
			if ((itmp < -6) || (itmp > 6)) {
				ERR_PRINT("slice_beta_offset_div2");
				return ROCKCHIP_NOK;
			}
			p_slice_header->slice_beta_offset = itmp/* * 2 */;
		}
	}

	if ((p_pic_param_set->num_slice_groups > 1) &&
	    (p_pic_param_set->slice_group_map_type >= 3) &&
	    (p_pic_param_set->slice_group_map_type <= 5)) {
		/* set tmp to number of bits used to represent
		   slice_group_change_cycle in the stream */
		tmp = _num_slice_group_change_cycle_bits
			(pic_size_in_mbs,
			 p_pic_param_set->slice_group_change_rate);
		value = h264bsd_get_bits(p_strm_data, tmp);
		if (value == END_OF_STREAM)
			return ROCKCHIP_NOK;
		p_slice_header->slice_group_change_cycle = value;

		/* corresponds to tmp =
		   _ceil(pic_size_in_mbs / slice_group_change_rate) */
		tmp =
		    (pic_size_in_mbs +
		     p_pic_param_set->slice_group_change_rate -
		     1) / p_pic_param_set->slice_group_change_rate;
		if (p_slice_header->slice_group_change_cycle > tmp) {
			ERR_PRINT("slice_group_change_cycle");
			return ROCKCHIP_NOK;
		}
	}

	return h264bsd_decode_cavlc_res(p_strm_data,
		p_slice_header,
		p_seq_param_set,
		p_pic_param_set,
		non_zero_count,
		skip_run_num,
		skip_run_tmp,
		frame_last_mb);
}
#endif
