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
-  Table of contents
-
-   1. Include headers
-   2. External compiler flags
-   3. Module defines
-   4. Local function prototypes
-   5. Functions
-        h264bsdCountLeadingZeros
-        h264bsdRbspTrailingBits
-        h264bsdMoreRbspData
-        h264bsdNextMbAddress
-
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include "../include/h264hwd_util.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/* look-up table for expected values of stuffing bits */
static const u32 stuffing_table[8] = {
	0x1, 0x2, 0x4, 0x8, 0x10, 0x20, 0x40, 0x80
};

/* look-up table for chroma quantization parameter as a function of luma QP */
const u32 h264bsd_qpC[52] = {
	0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19,
	20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 29, 30, 31, 32, 32, 33, 34, 34,
	35, 35, 36, 36, 37, 37, 37,
	38, 38, 38, 39, 39, 39, 39
};

/*----------------------------------------------------------------------------
    4. Local function prototypes
-----------------------------------------------------------------------------*/

static u32 _more_rbsp_trailing_data(struct strm_data_t *p_strm_data);
/*----------------------------------------------------------------------------
-
- 5.1  _function: h264bsd_count_leading_zeros
-
-      _functional description:
-          _count leading zeros in a code word. _code word is assumed to be
-          right-aligned, last bit of the code word in the lsb of the value.
-
-      _inputs:
-          value   code word
-          length  number of bits in the code word
-
-      _outputs:
-          none
-
-      _returns:
-          number of leading zeros in the code word
-
-----------------------------------------------------------------------------*/

u32 h264bsd_count_leading_zeros(u32 value, u32 length)
{
	u32 zeros = 0;
	u32 mask = 1 << (length - 1);

	ASSERT(length <= 32);

	while (mask && !(value & mask)) {
		zeros++;
		mask >>= 1;
	}
	return zeros;
}

/*----------------------------------------------------------------------------
-
- 5.2  _function: h264bsd_rbsp_trailing_bits
-
-      _functional description:
-          _check _raw _byte _stream _payload (RBSP) trailing bits, i.e.
-          stuffing.rest of the current byte (whole byte if allready byte
-          aligned)
-          in the stream buffer shall contain a '1' bit followed by zero or
-          more '0' bits.
-
-      _inputs:
-          p_strm_data   pointer to stream data structure
-
-      _outputs:
-          none
-
-      _returns:
-          ROCKCHIP_OK      RBSP trailing bits found
-          ROCKCHIP_NOK     otherwise
-
-----------------------------------------------------------------------------*/

u32 h264bsd_rbsp_trailing_bits(struct strm_data_t *p_strm_data)
{
	u32 stuffing;
	u32 stuffing_length;

	ASSERT(p_strm_data);
	ASSERT(p_strm_data->bit_pos_in_word < 8);

	stuffing_length = 8 - p_strm_data->bit_pos_in_word;

	stuffing = h264bsd_get_bits(p_strm_data, stuffing_length);
	if (stuffing == END_OF_STREAM)
		return ROCKCHIP_NOK;

#ifdef ROCKCHIP_PEDANTIC_MODE
	if (stuffing != stuffing_table[stuffing_length - 1])
		return ROCKCHIP_NOK;
	else
#endif
		return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
- 5.2  _function: h264bsd_rbsp_slice_trailing_bits
-
-      _functional description:
-          _check slice trailing bits if CABAC is on.
-
-      _inputs:
-          p_strm_data   pointer to stream data structure
-
-      _outputs:
-          none
-
-      _returns:
-          ROCKCHIP_OK      RBSP slice trailing bits found
-          ROCKCHIP_NOK     otherwise
-
-----------------------------------------------------------------------------*/
#ifdef H264_CABAC
u32 h264bsd_rbsp_slice_trailing_bits(struct strm_data_t *p_strm_data)
{
	u32 czw;
	u32 tmp;

	ASSERT(p_strm_data);
	ASSERT(p_strm_data->bit_pos_in_word < 8);

	if (p_strm_data->bit_pos_in_word > 0)
		h264bsd_rbsp_trailing_bits(p_strm_data);

	while (_more_rbsp_trailing_data(p_strm_data)) {
		/* _read 16 bits */
		czw = h264bsd_show_bits(p_strm_data, 16);
		tmp = h264bsd_flush_bits(p_strm_data, 16);
		if (tmp == END_OF_STREAM || czw)
			return END_OF_STREAM;
	}

	return ROCKCHIP_OK;
}
#endif				/* H264_CABAC */

/*----------------------------------------------------------------------------
-
- 5.6  _function: _more_rbsp_trailing_data
-
-      _functional description:
-        <++>
-      _inputs:
-        <++>
-      _outputs:
-        <++>
-
-----------------------------------------------------------------------------*/

u32 _more_rbsp_trailing_data(struct strm_data_t *p_strm_data)
{
	s32 bits;

	ASSERT(p_strm_data);
	ASSERT(p_strm_data->strm_buff_read_bits <=
		8 * p_strm_data->strm_buff_size);

	bits =
	    (s32) p_strm_data->strm_buff_size * 8 -
	    (s32) p_strm_data->strm_buff_read_bits;
	if (bits >= 8)
		return ROCKCHIP_TRUE;
	else
		return ROCKCHIP_FALSE;
}

/*----------------------------------------------------------------------------
-
- 5.3  _function: h264bsd_more_rbsp_data
-
-      _functional description:
-          _check if there is more data in the current RBSP. _the standard
-          defines this function so that there is more data if
-              -more than 8 bits left or
-              -last bits are not RBSP trailing bits
-
-      _inputs:
-          p_strm_data   pointer to stream data structure
-
-      _outputs:
-          none
-
-      _returns:
-          ROCKCHIP_TRUE    there is more data
-          ROCKCHIP_FALSE   no more data
-
-----------------------------------------------------------------------------*/

u32 h264bsd_more_rbsp_data(struct strm_data_t *p_strm_data)
{
	u32 bits;

	ASSERT(p_strm_data);
	ASSERT(p_strm_data->strm_buff_read_bits <=
	       8 * p_strm_data->strm_buff_size);

	bits =
	    p_strm_data->strm_buff_size * 8 - p_strm_data->strm_buff_read_bits;

	if (bits == 0)
		return ROCKCHIP_FALSE;

	if (bits > 8) {
		if (p_strm_data->remove_emul3_byte)
			return ROCKCHIP_TRUE;

		bits &= 0x7;
		if (!bits)
			bits = 8;
		if (h264bsd_show_bits(p_strm_data, bits) != (1 << (bits - 1)) ||
		    (h264bsd_show_bits(p_strm_data, 23 + bits) << 9))
			return ROCKCHIP_TRUE;
		else
			return ROCKCHIP_FALSE;
	} else if (h264bsd_show_bits(p_strm_data, bits) != (1 << (bits - 1))) {
		return ROCKCHIP_TRUE;
	} else {
		return ROCKCHIP_FALSE;
	}
}

/*----------------------------------------------------------------------------
-
- 5.4  _function: h264bsd_next_mb_address
-
-      _functional description:
-          _get address of the next macroblock in the current slice group.
-
-      _inputs:
-          p_slice_group_map      slice group for each macroblock
-          pic_size_in_mbs        size of the picture
-          curr_mb_addr          where to start
-
-      _outputs:
-          none
-
-      _returns:
-          address of the next macroblock
-          0   if none of the following macroblocks belong to same slice
-              group as curr_mb_addr
-
-----------------------------------------------------------------------------*/

u32 h264bsd_next_mb_address(u32 *p_slice_group_map, u32 pic_size_in_mbs,
			    u32 curr_mb_addr)
{
	u32 i, slice_group;

	ASSERT(p_slice_group_map);
	ASSERT(pic_size_in_mbs);
	ASSERT(curr_mb_addr < pic_size_in_mbs);

	slice_group = p_slice_group_map[curr_mb_addr];

	i = curr_mb_addr + 1;

	while ((i < pic_size_in_mbs) && (p_slice_group_map[i] != slice_group))
		i++;

	if (i == pic_size_in_mbs)
		i = 0;

	return i;
}

/*----------------------------------------------------------------------------
-
- 5.4  _function: h264_check_cabac_zero_words
-
-      _functional description:
-
-      _inputs:
-
-      _outputs:
-
-      _returns:
-
-----------------------------------------------------------------------------*/

u32 h264_check_cabac_zero_words(struct strm_data_t *strm_data)
{
	u32 tmp;

	ASSERT(strm_data);

	while (_more_rbsp_trailing_data(strm_data)) {
		tmp = h264bsd_get_bits(strm_data, 16);
		if (tmp == END_OF_STREAM)
			return ROCKCHIP_OK;
		else if (tmp)
			return ROCKCHIP_NOK;
	}

	return ROCKCHIP_OK;
}
