/*----------------------------------------------------------------------------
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
-----------------------------------------------------------------------------*/

#include "../include/enccommon.h"
#include "../include/vp8putbits.h"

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
-    SetBuffer
-    Input   buffer  Pointer to the buffer structure.
-        data    Pointer to data buffer.
-        size    Size of data buffer.
-    Return  ENCHW_OK    Buffer status is OK.
-        ENCHW_NOK   Buffer overflow.
-----------------------------------------------------------------------------*/
s32 _vp8_set_buffer(struct vp8buffer *buffer, u8 *data, s32 size)
{
	if ((buffer == NULL) || (data == NULL) || (size < 1))
		return ENCHW_NOK;

	buffer->data = data;
	buffer->p_data = data;	/* _first position of buffer */
	buffer->size = size;	/* _buffer size in bytes */

	buffer->range = 255;
	buffer->bottom = 0;	/* _put_bool bottom */
	buffer->bits_left = 24;

	buffer->byte_cnt = 0;

	return ENCHW_OK;
}

/*----------------------------------------------------------------------------
-    buffer_overflow checks fullness of buffer.
-    input   buffer  _pointer to the buffer stucture.
-    return  ENCHW_OK    buffer is OK.
-        ENCHW_NOK   buffer overflow
-----------------------------------------------------------------------------*/
s32 _vp8_buffer_overflow(struct vp8buffer *buffer)
{
	if (buffer->size > 0)
		return ENCHW_OK;

	return ENCHW_NOK;
}

/*----------------------------------------------------------------------------
-    _buffer_gap checks fullness of buffer. _if bytes left less than gap, set
-    size to zero.
-    input   buffer  pointer to the buffer stucture.
-    return  ENCHW_OK    bytes left >= gap
-            ENCHW_NOK   byter left < gap
-----------------------------------------------------------------------------*/
s32 _vp8_buffer_gap(struct vp8buffer *buffer, s32 gap)
{
	if ((buffer->data - buffer->p_data) + gap > buffer->size) {
		buffer->size = 0;
		return ENCHW_NOK;
	}

	return ENCHW_OK;
}

/*----------------------------------------------------------------------------
-    _put_byte write byte literallyt to next place of buffer and advance data
-    pointer to next place
-
-    input   buffer      pointer to the buffer stucture
-            value       byte
-----------------------------------------------------------------------------*/
void _vp8_put_byte(struct vp8buffer *buffer, s32 byte)
{
	ASSERT((u32) byte < 256);
	ASSERT(buffer->data < buffer->p_data + buffer->size);
	*buffer->data++ = byte;
	buffer->byte_cnt++;
}

/*----------------------------------------------------------------------------
-  _put_lit write "literal" bits to stream using _put_bool() where probability
-  is 128. _note that real bits written to stream are not necessarily same
-  than literal value. _bit write order: MSB...LSB.
-----------------------------------------------------------------------------*/
void _vp8_put_lit(struct vp8buffer *buffer, s32 value, s32 number)
{
	ASSERT(number < 32 && number > 0);
	ASSERT(((value & (-1 << number)) == 0));

	while (number--)
		_vp8_put_bool(buffer, 128, (value >> number) & 0x1);
}

void _vp8_put_bool(struct vp8buffer *buffer, s32 prob, s32 bool_value)
{
	s32 split = 1 + ((buffer->range - 1) * prob >> 8);
	s32 length_bits = 0;
	s32 bits = 0;

	if (bool_value) {
		buffer->bottom += split;
		buffer->range -= split;
	} else {
		buffer->range = split;
	}

	while (buffer->range < 128) {
		/* detect carry and add carry bit to already written
		 * buffer->data if needed */
		if (buffer->bottom < 0) {
			u8 *data = buffer->data;
			while (*--data == 255)
				*data = 0;
			(*data)++;
		}
		buffer->range <<= 1;
		buffer->bottom <<= 1;

		if (!--buffer->bits_left) {
			length_bits += 8;
			bits <<= 8;
			bits |= (buffer->bottom >> 24) & 0xff;
			TRACE_BIT_STREAM(bits & 0xff, 8);
			*buffer->data++ = (buffer->bottom >> 24) & 0xff;
			buffer->byte_cnt++;
			buffer->bottom &= 0xffffff;	/* _keep 3 bytes */
			buffer->bits_left = 8;
			/* TODO use big enough buffer and check buffer status
			 * for example in the beginning of mb row */
			ASSERT(buffer->data <
			       buffer->p_data + buffer->size - 1);
		}
	}
}

void _vp8_put_tree(struct vp8buffer *buffer, struct tree const *tree, s32 *prob)
{
	s32 value = tree->value;
	s32 number = tree->number;
	s32 const *index = tree->index;

	while (number--)
		_vp8_put_bool(buffer, prob[*index++], (value >> number) & 1);
}

/*----------------------------------------------------------------------------
    _flush_buffer put remaining buffer->bottom bits to the stream
-----------------------------------------------------------------------------*/
void _vp8_flush_buffer(struct vp8buffer *buffer)
{
	s32 bits_left = buffer->bits_left;
	s32 bottom = buffer->bottom;

	/* detect (unlikely) carry and add carry bit to already written
	 * buffer->data if needed */
	if (bottom & (1 << (32 - bits_left))) {
		u8 *data = buffer->data;
		while (*--data == 255)
			*data = 0;
		(*data)++;
	}

	/* move remaining bits to left until byte boundary */
	bottom <<= (bits_left & 0x7);

	/* move remaining bytes to left until word boundary */
	bottom <<= (bits_left >> 3) * 8;

	/* write valid (and possibly padded) bits to stream */
	*buffer->data++ = 0xff & (bottom >> 24);
	*buffer->data++ = 0xff & (bottom >> 16);
	*buffer->data++ = 0xff & (bottom >> 8);
	*buffer->data++ = 0xff & bottom;
	buffer->byte_cnt += 4;

	TRACE_BIT_STREAM(bottom, 32);

	COMMENT("flush");
}
