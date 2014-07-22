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
    1. Include headers
-----------------------------------------------------------------------------*/
#include "../include/H264PutBits.h"
#include "../include/enccommon.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. Local function prototypes
-----------------------------------------------------------------------------*/
static enum bool_e H264_buffer_status(struct stream_s *stream);

/*----------------------------------------------------------------------------
-
-	H264_put_bits
-
-       _write bits to stream. _for example (value=2, number=4) write 0010
-       to the stream. number of bits must be < 25, otherwise overflow occur.
-       four bytes is maximum number of bytes to put stream and there should
-       be at least 5 byte free space available because of byte buffer.
-
-    used only for NAL unit headers!
-
-	input	stream	pointer to the stream stucture
-		value	bit pattern
-		number	number of bits
-
-----------------------------------------------------------------------------*/
void _h264_put_bits(struct stream_s *buffer, s32 value, s32 number)
{
	s32 bits;
	u32 byte_buffer = buffer->byte_buffer;
	u8 *stream = buffer->stream;

	if (H264_buffer_status(buffer) != ENCHW_OK)
		return;

	TRACE_BIT_STREAM(value, number);

	/* _debug: value is too big */
	ASSERT(value < (1 << number));
	ASSERT(number < 25);

	bits = number + buffer->buffered_bits;
	value <<= (32 - bits);
	byte_buffer = byte_buffer | value;

	while (bits > 7) {
		*stream = (u8) (byte_buffer >> 24);

		bits -= 8;
		byte_buffer <<= 8;
		stream++;
		buffer->byte_cnt++;
	}

	buffer->byte_buffer = byte_buffer;
	buffer->buffered_bits = (u8) bits;
	buffer->stream = stream;

	return;
}

/*----------------------------------------------------------------------------
-
-	H264_put_nal_bits
-
-	write bits to stream. _for example (value=2, number=4) write 0010 to the
-	stream. number of bits must be < 25, otherwise overflow occur.  four
-	bytes is maximum number of bytes to put stream and there should be at
-	least 5 byte free space available because of byte buffer.
-
-    used only for NAL unit RBSP data!
-
-	input	stream	_pointer to the stream stucture
-		value	_bit pattern
-		number	_number of bits
-
-----------------------------------------------------------------------------*/
void _h264_put_nal_bits(struct stream_s *buffer, s32 value, s32 number)
{
	s32 bits;
	u8 *stream = buffer->stream;
	u32 byte_buffer = buffer->byte_buffer;

	ASSERT(value < (1 << number));
	ASSERT(number < 25);

	TRACE_BIT_STREAM(value, number);

	bits = number + buffer->buffered_bits;
	byte_buffer = byte_buffer | ((u32) value << (32 - bits));

	while (bits > 7) {
		s32 zero_bytes = buffer->zero_bytes;
		s32 byte_cnt = buffer->byte_cnt;

		if (H264_buffer_status(buffer) != ENCHW_OK)
			return;

		*stream = (u8) (byte_buffer >> 24);
		byte_cnt++;

		if ((zero_bytes == 2) && (*stream < 4)) {
			*stream++ = 3;
			*stream = (u8) (byte_buffer >> 24);
			byte_cnt++;
			zero_bytes = 0;
			buffer->emul_cnt++;
		}

		if (*stream == 0)
			zero_bytes++;
		else
			zero_bytes = 0;

		bits -= 8;
		byte_buffer <<= 8;
		stream++;
		buffer->zero_bytes = zero_bytes;
		buffer->byte_cnt = byte_cnt;
		buffer->stream = stream;
	}

	buffer->buffered_bits = (u8) bits;
	buffer->byte_buffer = byte_buffer;
}

/*----------------------------------------------------------------------------
-
-	enc_set_buffer
-
-	set stream buffer.
-
-	input	buffer	pointer to the stream_s structure.
-		stream	pointer to stream buffer.
-		size	size of stream buffer.
-
-----------------------------------------------------------------------------*/
enum bool_e _h264_set_buffer(struct stream_s *buffer, u8 *stream, s32 size)
{
	buffer->stream = stream;
	buffer->size = size;
	buffer->byte_cnt = 0;
	buffer->overflow = ENCHW_NO;
	buffer->zero_bytes = 0;
	buffer->byte_buffer = 0;
	buffer->buffered_bits = 0;

	if (H264_buffer_status(buffer) != ENCHW_OK)
		return ENCHW_NOK;
	/*buffer->stream[0] = 0;
	buffer->stream[1] = 0; */

	return ENCHW_OK;
}

/*----------------------------------------------------------------------------
-
-	buffer_status
-
-	check fullness of stream buffer.
-
-	input	stream	_pointer to the stream stucture.
-
-	return	ENCHW_OK	buffer status is ENCHW_OK.
-		ENCHW_NOK	buffer overflow.
-
-----------------------------------------------------------------------------*/
enum bool_e H264_buffer_status(struct stream_s *stream)
{
	if (stream->byte_cnt + 5 > stream->size) {
		stream->overflow = ENCHW_YES;
		return ENCHW_NOK;
	}

	return ENCHW_OK;
}

void _h264_exp_golomb_unsigned(struct stream_s *stream, u32 val)
{
	u32 num_bits = 0;

	val++;
	while (val >> ++num_bits)
		;

	if (num_bits > 12) {
		u32 tmp;
		tmp = num_bits - 1;

		if (tmp > 24) {
			tmp -= 24;
			_h264_nal_bits(stream, 0, 24);
		}

		_h264_nal_bits(stream, 0, tmp);
		COMMENT("++");

		if (num_bits > 24) {
			num_bits -= 24;
			_h264_nal_bits(stream, val >> num_bits, 24);
			val = val >> num_bits;
		}

		_h264_nal_bits(stream, val, num_bits);
	} else {
		_h264_nal_bits(stream, val, 2 * num_bits - 1);
	}
}

void _h264_exp_golomb_signed(struct stream_s *stream, s32 val)
{
	u32 tmp;

	if (val > 0)
		tmp = (u32) (2 * val - 1);
	else
		tmp = (u32) (-2 * val);

	_h264_exp_golomb_unsigned(stream, tmp);
}

/*----------------------------------------------------------------------------
-
-      H264_rbsp_trailing_bits
-
-      function add rbsp_stop_one_bit and p_alignment_zero_bit until next
-      byte aligned if needed. _note that stream->stream[1] is bits in byte
-      bufer.
-
-      input	stream	pointer to the stream structure.
-
-----------------------------------------------------------------------------*/
void _h264_rbsp_trailing_bits(struct stream_s *stream)
{
	_h264_put_nal_bits(stream, 1, 1);
	COMMENT("rbsp_stop_one_bit");
	if (stream->buffered_bits > 0) {
		_h264_put_nal_bits(stream, 0, 8 - stream->buffered_bits);
		COMMENT("bsp_alignment_zero_bit(s)");
	}

	return;
}
