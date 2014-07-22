/*-----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2013 ROCKCHIP PRODUCTS OY                 --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 The entire notice above must be reproduced                --
--                  on all copies and should not be removed.                 --
--                                                                           --
-------------------------------------------------------------------------------
--
--
-------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
-
-    Table of contents
-
-     1. Include headers
-     2. External compiler flags
-     3. Module defines
-     4. Local function prototypes
-     5. Functions
-          h264bsdDecodeExpGolombUnsigned
-          h264bsdDecodeExpGolombSigned
-          h264bsdDecodeExpGolombMapped
-          h264bsdDecodeExpGolombTruncated
-
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include "../include/h264hwd_vlc.h"
#include "../include/basetype.h"
#include "../include/h264hwd_stream.h"
#include "../include/h264hwd_util.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/* definition of special code num, this along with the return value is used
 * to handle code num in the range [0, 2^32] in the DecodeExpGolombUnsigned
 * function */
#define BIG_CODE_NUM	0xFFFFFFFFU

/* _mapping tables for coded_block_pattern, used for decoding of mapped
 * _exp-_golomb codes */
static const u8 coded_block_pattern_intra4x4[48] = {
	47, 31, 15, 0, 23, 27, 29, 30, 7, 11, 13, 14, 39, 43, 45, 46, 16, 3, 5,
	10, 12, 19, 21, 26, 28, 35,
	37, 42, 44, 1, 2, 4, 8, 17, 18, 20, 24, 6, 9, 22, 25, 32, 33, 34, 36,
	40, 38, 41
};

static const u8 coded_block_pattern_inter[48] = {
	0, 16, 1, 2, 4, 8, 32, 3, 5, 10, 12, 15, 47, 7, 11, 13, 14, 6, 9, 31,
	35, 37, 42, 44, 33, 34, 36, 40,
	39, 43, 45, 46, 17, 18, 20, 24, 19, 21, 26, 28, 23, 27, 29, 30, 22, 25,
	38, 41
};

/*----------------------------------------------------------------------------
    4. _local function prototypes
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
-
- 5.1  _function: h264bsd_decode_exp_golomb_unsigned
-
-      _functional description:
-          _decode unsigned _exp-_golomb code. _this is the same as code_num
-          used in other _exp-_golomb code mappings. _code num (i.e. the
-          decoded symbol) is determined as
-
-              code_num = 2^leading_zeros - 1 + _get_bits(leading_zeros)
-
-          _normal decoded symbols are in the range [0, 2^32 - 2]. _symbol
-          2^32-1 is indicated by BIG_CODE_NUM with return value ROCKCHIP_OK
-          while symbol 2^32  is indicated by BIG_CODE_NUM with return value
-          ROCKCHIP_NOK.  _these two symbols are special cases with code length
-          of 65, i.e.  32 '0' bits, a '1' bit, and either 0 or 1 represented
-          by 32 bits.
-
-          _symbol 2^32 is out of unsigned 32-bit range but is needed for
-          _decode_exp_golomb_signed to express value -2^31.
-
-      _inputs:
-          p_strm_data       pointer to stream data structure
-
-      _outputs:
-          code_num         decoded code word is stored here
-
-      _returns:
-          ROCKCHIP_OK       success
-          ROCKCHIP_NOK      failure, no valid code word found, note exception
-                          with BIG_CODE_NUM
-
-----------------------------------------------------------------------------*/

u32 h264bsd_decode_exp_golomb_unsigned(struct strm_data_t *p_strm_data,
				       u32 *code_num)
{
	u32 bits, num_zeros;

	ASSERT(p_strm_data);
	ASSERT(code_num);

	bits = h264bsd_show_bits(p_strm_data, 32);

	if (bits >= 0x80000000) {
		/* first bit is 1 -> code length 1 */
		if (h264bsd_flush_bits(p_strm_data, 1) == END_OF_STREAM)
			return ROCKCHIP_NOK;
		*code_num = 0;
		return ROCKCHIP_OK;
	} else if (bits >= 0x40000000) {
		/* second bit is 1 -> code length 3 */
		if (h264bsd_flush_bits(p_strm_data, 3) == END_OF_STREAM)
			return ROCKCHIP_NOK;
		*code_num = 1 + ((bits >> 29) & 0x1);
		return ROCKCHIP_OK;
	} else if (bits >= 0x20000000) {
		/* third bit is 1 -> code length 5 */
		if (h264bsd_flush_bits(p_strm_data, 5) == END_OF_STREAM)
			return ROCKCHIP_NOK;
		*code_num = 3 + ((bits >> 27) & 0x3);
		return ROCKCHIP_OK;
	} else if (bits >= 0x10000000) {
		/* fourth bit is 1 -> code length 7 */
		if (h264bsd_flush_bits(p_strm_data, 7) == END_OF_STREAM)
			return ROCKCHIP_NOK;
		*code_num = 7 + ((bits >> 25) & 0x7);
		return ROCKCHIP_OK;
	} else {
		/* other code lengths */
		num_zeros = 4 + h264bsd_count_leading_zeros(bits, 28);

		/* all 32 bits are zero */
		if (num_zeros == 32) {
			*code_num = 0;
			if (h264bsd_flush_bits(p_strm_data, 32) ==
			    END_OF_STREAM)
				return ROCKCHIP_NOK;
			bits = h264bsd_get_bits(p_strm_data, 1);
			/* check 33rd bit, must be 1 */
			if (bits == 1) {
				/* cannot use h264bsd_get_bits, limited
				   to 31 bits */
				bits = h264bsd_show_bits(p_strm_data, 32);
				if (h264bsd_flush_bits(p_strm_data, 32) ==
				    END_OF_STREAM)
					return ROCKCHIP_NOK;
				/* code num 2^32 - 1, needed for
				   unsigned mapping */
				if (bits == 0) {
					*code_num = BIG_CODE_NUM;
					return ROCKCHIP_OK;
				}
				/* code num 2^32, needed for unsigned mapping
				 * (results in -2^31) */
				else if (bits == 1) {
					*code_num = BIG_CODE_NUM;
					return ROCKCHIP_NOK;
				}
			}
			/* if more zeros than 32, it is an error */
			return ROCKCHIP_NOK;
		} else if (h264bsd_flush_bits(p_strm_data, num_zeros + 1) ==
			END_OF_STREAM)
			return ROCKCHIP_NOK;

		bits = h264bsd_get_bits(p_strm_data, num_zeros);
		if (bits == END_OF_STREAM)
			return ROCKCHIP_NOK;

		*code_num = (1 << num_zeros) - 1 + bits;
	}

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
- 5.2  _function: h264bsd_decode_exp_golomb_signed
-
-      _functional description:
-          _decode signed _exp-_golomb code. _code num is determined by
-          h264bsd_decode_exp_golomb_unsigned and then mapped to signed
-          representation as
-
-              symbol = (-1)^(code_num+1) * (code_num+1)/2
-
-          _signed symbols shall be in the range [-2^31, 2^31 - 1]. _symbol
-          -2^31 is obtained when code_num is 2^32, which cannot be expressed
-          by unsigned 32-bit value. _this is signaled as a special case from
-          the h264bsd_decode_exp_golomb_unsigned by setting code_num to
-          BIG_CODE_NUM and returning ROCKCHIP_NOK status.
-
-      _inputs:
-          p_strm_data       pointer to stream data structure
-
-      _outputs:
-          value           decoded code word is stored here
-
-      _returns:
-          ROCKCHIP_OK       success
-          ROCKCHIP_NOK      failure, no valid code word found
-
-----------------------------------------------------------------------------*/

u32 h264bsd_decode_exp_golomb_signed(struct strm_data_t *p_strm_data,
	s32 *value)
{
	u32 status, code_num = 0;

	ASSERT(p_strm_data);
	ASSERT(value);

	status = h264bsd_decode_exp_golomb_unsigned(p_strm_data, &code_num);

	if (code_num == BIG_CODE_NUM) {
		/* BIG_CODE_NUM and ROCKCHIP_OK status means code_num 2^32-1
		 * which would result in signed integer valued 2^31 (i.e.
		 * out of 32-bit signed integer range) */
		if (status == ROCKCHIP_OK) {
			return ROCKCHIP_NOK;
		} else {
			/* BIG_CODE_NUM and ROCKCHIP_NOK status means
			   code_num 2^32 which results in signed integer
			   valued -2^31 */
			*value = (s32) (2147483648U);
			return ROCKCHIP_OK;
		}
	} else if (status == ROCKCHIP_OK) {
		/* (-1)^(code_num+1) results in positive sign if code_num
		 * is odd, negative when it is even. (code_num+1)/2 is
		 * obtained as (code_num+1)>>1 when value is positive and as
		 * (-code_num)>>1 for negative value */
		/*lint -e702 */
		*value = (code_num & 0x1) ? (s32)((code_num + 1) >> 1) :
		    -(s32)((code_num + 1) >> 1);
		/*lint +e702 */
		return ROCKCHIP_OK;
	}

	return ROCKCHIP_NOK;
}
