/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2022 MediaTek Inc.
 * Author: Hung-Wen Hsieh <hung-wen.hsieh@mediatek.com>
 */

#ifndef __UFBC_DEF_H__
#define __UFBC_DEF_H__

/**
 * Mediatek Universal Frame Buffer Compression (UFBC) buffer header
 * Caller must follow the bit stream buffer size and length table buffer size.
 *
 * Header Size
 * Fixed size of 4096 bytes. Caller SHOULD NOT edit it.
 *
 * Bit Stream Size
 * Bit stream width must be aligned to 64 pixel.
 */

struct ufbc_buf_header {
	/** Describe image resolution, unit in pixel. */
	u32 width;
	/** Describe image resolution, unit in pixel. */
	u32 height;
	/** Describe UFBC data plane count, UFBC supports maximum 2 planes. */
	u32 plane_count;
	/** Describe the original image data bits per pixel of the given plane. */
	u32 bits_per_pixel[3];

	/**
	 * Describe the offset of the given plane bit stream data in bytes,
	 * including header size.
	 */
	u32 bitstream_offset[3];
	/** Describe the bit stream data size in bytes of the given plane. */
	u32 bitstream_size[3];
	/** Describe the encoded data size in bytes of the given plane. */
	u32 bitstream_data_size[3];

	/**
	 * Describe the offset of length table of the given plane, including
	 * header size.
	 */
	u32 table_offset[3];
	/** Describe the length table size of the given plane */
	u32 table_size[3];
	/** Describe the total buffer size, including buffer header. */
	u32 buffer_size;
};

struct ufbc_buffer_header {
	union {
		struct ufbc_buf_header header;
		u8 bits[4096];
	};
};

#endif /* __UFBC_DEF_H__ */
