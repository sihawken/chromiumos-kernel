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
    1. Include headers
-----------------------------------------------------------------------------*/

#include "../include/h264hwd_util.h"
#include "../include/h264hwd_stream.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. Local function prototypes
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
-
-  _function: h264bsd_get_bits
-
-      _functional description:
-          _read and remove bits from the stream buffer.
-
-      _input:
-          p_strm_data   pointer to stream data structure
-          num_bits     number of bits to read
-
-      _output:
-          none
-
-      _returns:
-          bits read from stream
-          END_OF_STREAM if not enough bits left
-
-----------------------------------------------------------------------------*/

u32 h264bsd_get_bits(struct strm_data_t *p_strm_data, u32 num_bits)
{
	u32 out;

	ASSERT(p_strm_data);
	ASSERT(num_bits < 32);

	out = h264bsd_show_bits(p_strm_data, 32) >> (32 - num_bits);

	if (h264bsd_flush_bits(p_strm_data, num_bits) == ROCKCHIP_OK)
		return out;
	else
		return END_OF_STREAM;
}

/*----------------------------------------------------------------------------
-
- 5.2  _function: _hw_show_bits
-
-      _functional description:
-        _read bits from input stream. _bits are located right
-        aligned in the 32-bit output word. _in case stream ends,
-        function fills the word with zeros. _for example, num_bits = 18 and
-        there are 7 bits left in the stream buffer -> return
-            00000000000000xxxxxxx00000000000,
-        where 'x's represent actual bits read from buffer.
-
-      _input:
-
-      _output:
-
-----------------------------------------------------------------------------*/

u32 h264bsd_show_bits(struct strm_data_t *p_strm_data, u32 num_bits)
{
	s32 bits;
	u32 out, out_bits;
	u32 tmp_read_bits;
	const u8 *p_strm;

	ASSERT(p_strm_data);
	ASSERT(p_strm_data->p_strm_curr_pos);
	ASSERT(p_strm_data->bit_pos_in_word < 8);
	ASSERT(p_strm_data->bit_pos_in_word ==
	       (p_strm_data->strm_buff_read_bits & 0x7));
	ASSERT(num_bits <= 32);

	p_strm = p_strm_data->p_strm_curr_pos;

	/* bits left in the buffer */
	bits =
	    (s32) p_strm_data->strm_buff_size * 8 -
	    (s32) p_strm_data->strm_buff_read_bits;

	if (/*!num_bits || */!bits)
		/* for the moment is always called  with num_bits = 32 */
		return 0;

	if (!p_strm_data->remove_emul3_byte) {
		out = 0;
		out_bits = 0;
		tmp_read_bits = p_strm_data->strm_buff_read_bits;

		if (p_strm_data->bit_pos_in_word) {
			out = p_strm[0] << (24 + p_strm_data->bit_pos_in_word);
			p_strm++;
			out_bits = 8 - p_strm_data->bit_pos_in_word;
			bits -= out_bits;
			tmp_read_bits += out_bits;
		}

		while (bits && out_bits < num_bits) {
			/* check emulation prevention byte */
			if (tmp_read_bits >= 16 &&
			    p_strm[-2] == 0x0 && p_strm[-1] == 0x0 &&
			    p_strm[0] == 0x3) {
				p_strm++;
				tmp_read_bits += 8;
				bits -= 8;
				/* emulation prevention byte shall
				   not be the last byte of the stream */
				if (bits <= 0)
					break;
			}

			tmp_read_bits += 8;

			if (out_bits <= 24)
				out |= (u32) (*p_strm++) << (24 - out_bits);
			else
				out |= (u32) (*p_strm++) >> (out_bits - 24);

			out_bits += 8;
			bits -= 8;
		}

		return out >> (32 - num_bits);

	} else {
		u32 shift;

		/* at least 32-bits in the buffer */
		if (bits >= 32) {
			u32 bit_pos_in_word = p_strm_data->bit_pos_in_word;

			out = ((u32) p_strm[3]) | ((u32) p_strm[2] << 8) |
			    ((u32) p_strm[1] << 16) | ((u32) p_strm[0] << 24);

			if (bit_pos_in_word) {
				out <<= bit_pos_in_word;
				out |= (u32) p_strm[4] >> (8 - bit_pos_in_word);
			}

			return out >> (32 - num_bits);
		}
		/* at least one bit in the buffer */
		else if (bits > 0) {
			shift = (s32) (24 + p_strm_data->bit_pos_in_word);
			out = (u32) (*p_strm++) << shift;
			bits -= (s32) (8 - p_strm_data->bit_pos_in_word);
			while (bits > 0) {
				shift -= 8;
				out |= (u32) (*p_strm++) << shift;
				bits -= 8;
			}
			return out >> (32 - num_bits);
		} else
			return 0;
	}
}

/*----------------------------------------------------------------------------
-
-  _function: h264bsd_flush_bits
-
-      _functional description:
-          _remove bits from the stream buffer
-
-      _input:
-          p_strm_data       pointer to stream data structure
-          num_bits         number of bits to remove
-
-      _output:
-          none
-
-      _returns:
-          ROCKCHIP_OK       success
-          END_OF_STREAM   not enough bits left
-
-----------------------------------------------------------------------------*/

u32 h264bsd_flush_bits(struct strm_data_t *p_strm_data, u32 num_bits)
{
	u32 bytes_left;
	const u8 *p_strm;

	ASSERT(p_strm_data);
	ASSERT(p_strm_data->p_strm_buff_start);
	ASSERT(p_strm_data->p_strm_curr_pos);
	ASSERT(p_strm_data->bit_pos_in_word < 8);
	ASSERT(p_strm_data->bit_pos_in_word ==
	       (p_strm_data->strm_buff_read_bits & 0x7));
	if (!p_strm_data->remove_emul3_byte) {
		if ((p_strm_data->strm_buff_read_bits + num_bits) >
		    (8 * p_strm_data->strm_buff_size)) {
			p_strm_data->strm_buff_read_bits =
			    8 * p_strm_data->strm_buff_size;
			p_strm_data->bit_pos_in_word = 0;
			p_strm_data->p_strm_curr_pos =
			    p_strm_data->p_strm_buff_start +
			    p_strm_data->strm_buff_size;
			return END_OF_STREAM;
		} else {
			bytes_left =
			    (8 * p_strm_data->strm_buff_size -
			     p_strm_data->strm_buff_read_bits) / 8;
			p_strm = p_strm_data->p_strm_curr_pos;
			if (p_strm_data->bit_pos_in_word) {
				if (num_bits <
				    8 - p_strm_data->bit_pos_in_word) {
					p_strm_data->strm_buff_read_bits +=
					    num_bits;
					p_strm_data->bit_pos_in_word +=
					    num_bits;
					return ROCKCHIP_OK;
				}
				num_bits -= 8 - p_strm_data->bit_pos_in_word;
				p_strm_data->strm_buff_read_bits +=
				    8 - p_strm_data->bit_pos_in_word;
				p_strm_data->bit_pos_in_word = 0;
				p_strm++;

				if (p_strm_data->strm_buff_read_bits >= 16 &&
				    bytes_left && p_strm[-2] == 0x0 &&
				    p_strm[-1] == 0x0 && p_strm[0] == 0x3) {
					p_strm++;
					p_strm_data->strm_buff_read_bits += 8;
					bytes_left--;
					p_strm_data->emul_byte_count++;
				}
			}

			while (num_bits >= 8 && bytes_left) {
				if (bytes_left > 2 && p_strm[0] == 0 &&
				    p_strm[1] == 0 && p_strm[2] <= 1) {
					/* trying to flush part of start
					   code prefix -> error */
					return ROCKCHIP_NOK;
				}

				p_strm++;
				p_strm_data->strm_buff_read_bits += 8;
				bytes_left--;

				/* check emulation prevention byte */
				if (p_strm_data->strm_buff_read_bits >= 16 &&
				    bytes_left && p_strm[-2] == 0x0 &&
				    p_strm[-1] == 0x0 && p_strm[0] == 0x3) {
					p_strm++;
					p_strm_data->strm_buff_read_bits += 8;
					bytes_left--;
					p_strm_data->emul_byte_count++;
				}
				num_bits -= 8;
			}

			if (num_bits && bytes_left) {
				if (bytes_left > 2 && p_strm[0] == 0 &&
				    p_strm[1] == 0 && p_strm[2] <= 1) {
					/* trying to flush part of start
					   code prefix -> error */
					return ROCKCHIP_NOK;
				}

				p_strm_data->strm_buff_read_bits += num_bits;
				p_strm_data->bit_pos_in_word = num_bits;
				num_bits = 0;
			}

			p_strm_data->p_strm_curr_pos = p_strm;

			if (num_bits)
				return END_OF_STREAM;
			else
				return ROCKCHIP_OK;
		}
	} else {
		p_strm_data->strm_buff_read_bits += num_bits;
		p_strm_data->bit_pos_in_word =
		    p_strm_data->strm_buff_read_bits & 0x7;
		if ((p_strm_data->strm_buff_read_bits) <=
		    (8 * p_strm_data->strm_buff_size)) {
			p_strm_data->p_strm_curr_pos =
			    p_strm_data->p_strm_buff_start +
			    (p_strm_data->strm_buff_read_bits >> 3);
			return ROCKCHIP_OK;
		} else {
			return END_OF_STREAM;
		}
	}
}

/*----------------------------------------------------------------------------
-
-  _function: h264bsd_is_byte_aligned
-
-      _functional description:
-          _check if current stream position is byte aligned.
-
-      _inputs:
-          p_strm_data   pointer to stream data structure
-
-      _outputs:
-          none
-
-      _returns:
-          ROCKCHIP_TRUE        stream is byte aligned
-          ROCKCHIP_FALSE       stream is not byte aligned
-
-----------------------------------------------------------------------------*/

u32 h264bsd_is_byte_aligned(struct strm_data_t *p_strm_data)
{
	if (!p_strm_data->bit_pos_in_word)
		return ROCKCHIP_TRUE;
	else
		return ROCKCHIP_FALSE;
}
