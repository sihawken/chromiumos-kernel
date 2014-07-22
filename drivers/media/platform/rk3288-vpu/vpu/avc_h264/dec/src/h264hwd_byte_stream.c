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
    1. Include headers
-----------------------------------------------------------------------------*/

#include <linux/printk.h>

#include "../include/h264hwd_byte_stream.h"
#include "../include/h264hwd_util.h"
#include "../include/deccfg.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

#define BYTE_STREAM_ERROR  0xFFFFFFFF

#define	swap32bit(x) ((x>>24)|((x>>8)&0xff00)|((x<<8)&0xff0000)|(x<<24))

/*----------------------------------------------------------------------------
    4. Local function prototypes
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
-
-    function name: _extract_nal_unit
-
-        functional description:
-            _extracts one NAL unit from the byte stream buffer. _removes
-            emulation prevention bytes if present. _the original stream buffer
-            is used directly and is therefore modified if emulation prevention
-            bytes are present in the stream.
-
-            _stream buffer is assumed to contain either exactly one NAL unit
-            and nothing else, or one or more NAL units embedded in byte
-            stream format described in the _annex B of the standard. _function
-            detects which one is used based on the first bytes in the buffer.
-
-        inputs:
-            p_byte_stream     pointer to byte stream buffer
-            len             length of the stream buffer (in bytes)
-
-        outputs:
-            p_strm_data       stream information is stored here
-            read_bytes       number of bytes "consumed" from the stream buffer
-
-        returns:
-            ROCKCHIP_OK       success
-            ROCKCHIP_NOK      error in byte stream
-
-----------------------------------------------------------------------------*/

u32 h264bsd_extract_nal_unit(const u8 *p_byte_stream, u32 len,
			     struct strm_data_t *p_strm_data, u32 *read_bytes)
{
	u32 byte_count, init_byte_count;
	u32 zero_count;
	u8 byte;
	u32 invalid_stream = ROCKCHIP_FALSE;
	u32 has_emulation = ROCKCHIP_FALSE;
	const u8 *read_ptr;

	ASSERT(p_byte_stream);
	ASSERT(len);
	ASSERT(len < BYTE_STREAM_ERROR);
	ASSERT(p_strm_data);

	/* byte stream format if starts with 0x000001 or 0x000000 */
	if (len > 3 && p_byte_stream[0] == 0x00 && p_byte_stream[1] == 0x00 &&
	    (p_byte_stream[2] & 0xFE) == 0x00) {
		DEBUG_PRINT(("BYTE STREAM detected\n"));
		/* search for NAL unit start point, i.e. point after first
		 * start code prefix in the stream */
		zero_count = 2;
		byte_count = 2;
		read_ptr = p_byte_stream + 2;
		/*lint -e(716) while(1) used consciously */
		while (1) {
			byte = *read_ptr++;
			byte_count++;

			if (byte_count == len) {
				/* no start code prefix found -> error */
				*read_bytes = len;

				ERR_PRINT("NO START CODE PREFIX");
				return ROCKCHIP_NOK;
			}

			if (!byte)
				zero_count++;
			else if ((byte == 0x01) && (zero_count >= 2))
				break;
			else
				zero_count = 0;
		}

		init_byte_count = byte_count;
		p_strm_data->p_strm_buff_start =
		    p_byte_stream + init_byte_count;
		p_strm_data->p_strm_curr_pos = p_strm_data->p_strm_buff_start;
		p_strm_data->bit_pos_in_word = 0;
		p_strm_data->strm_buff_read_bits = 0;
		p_strm_data->strm_buff_size = len - init_byte_count;
		*read_bytes = len;
		return ROCKCHIP_OK;
	}
	/* separate NAL units as input -> just set stream params */
	else {
		DEBUG_PRINT(("SINGLE NAL unit detected\n"));

		init_byte_count = 0;
		zero_count = 0;
		p_strm_data->strm_buff_size = len;
		has_emulation = ROCKCHIP_TRUE;
	}

	p_strm_data->p_strm_buff_start = p_byte_stream + init_byte_count;
	p_strm_data->p_strm_curr_pos = p_strm_data->p_strm_buff_start;
	p_strm_data->bit_pos_in_word = 0;
	p_strm_data->strm_buff_read_bits = 0;

	/* return number of bytes "consumed" */
	*read_bytes =
	    p_strm_data->strm_buff_size + init_byte_count + zero_count;

	if (invalid_stream) {
		ERR_PRINT("INVALID STREAM");
		return ROCKCHIP_NOK;
	}

	/* remove emulation prevention bytes before rbsp processing */
	if (has_emulation && p_strm_data->remove_emul3_byte) {
		s32 i = p_strm_data->strm_buff_size;
		u8 *write_ptr = (u8 *)p_strm_data->p_strm_buff_start;

		read_ptr = p_strm_data->p_strm_buff_start;

		zero_count = 0;
		while (i--) {
			if ((zero_count == 2) && (*read_ptr == 0x03)) {
				/* emulation prevention byte shall be followed
				 * by one of the following bytes: 0x00, 0x01,
				 * 0x02, 0x03. _this implies that emulation
				 * prevention 0x03 byte shall not be the last
				 * byte of the stream. */
				if ((i == 0) || (*(read_ptr + 1) > 0x03))
					return ROCKCHIP_NOK;

				DEBUG_PRINT(("EMULATION PREVENTION 3"));
				DEBUG_PRINT((" BYTE REMOVED\n"));

				/* do not write emulation prevention byte */
				read_ptr++;
				zero_count = 0;
			} else {
				/* NAL unit shall not contain byte sequences
				 * 0x000000, * 0x000001 or 0x000002 */
				if ((zero_count == 2) && (*read_ptr <= 0x02))
					return ROCKCHIP_NOK;

				if (*read_ptr == 0)
					zero_count++;
				else
					zero_count = 0;

				*write_ptr++ = *read_ptr++;
			}
		}

		/* (read_ptr - write_ptr) indicates number of "removed"
		 * emulation prevention bytes -> subtract from stream buffer
		 * size */
		p_strm_data->strm_buff_size -= (u32) (read_ptr - write_ptr);
	}

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
    _function name   : h264bsd_find_next_start_code
    _description     :
    _return type     : const u8 *
    _argument        : const u8 * p_byte_stream
    _argument        : u32 len
-----------------------------------------------------------------------------*/
const u8 *h264bsd_find_next_start_code(const u8 *p_byte_stream, u32 len)
{
	u32 byte_count = 0;
	u32 zero_count = 0;
	const u8 *start = NULL;

	/* determine size of the NAL unit. _search for next start code prefix
	 * or end of stream  */

	/* start from second byte */
	p_byte_stream++;
	len--;

	while (byte_count++ < len) {
		u32 byte = *p_byte_stream++;

		if (byte == 0) {
			zero_count++;
		} else {
			if ((byte == 0x01) && (zero_count >= 2)) {
				start = p_byte_stream - MIN(zero_count, 3) - 1;
				break;
			}

			zero_count = 0;
		}
	}

	return start;
}
