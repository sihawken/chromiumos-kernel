/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Virtio Video Decoder
 *
 * Copyright 2019 Google LLC.
 *
 * This header is BSD licensed so anyone can use the definitions to implement
 * compatible drivers/servers.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. Neither the name of IBM nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
 * FOR A PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL IBM OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF
 * USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT
 * OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */
#ifndef _LINUX_VIRTIO_VDEC_H
#define _LINUX_VIRTIO_VDEC_H
#include <linux/types.h>

#define VIRTIO_VDEC_VQ_OUT 0
#define VIRTIO_VDEC_VQ_IN 1
#define VIRTIO_VDEC_QUEUE_COUNT 2
#define VIRTIO_VDEC_NUM_FORMATS 32

/* Same with VIDEO_MAX_PLANES in videodev2.h */
#define VIRTIO_VDEC_MAX_PLANES 8

/*
 * Query
 */
struct virtio_vdec_range {
	__le32 min;
	__le32 max;
	__le32 step;
};

struct virtio_vdec_format_desc {
	__le32 fourcc;
	/*
	 * For bitstream formats: Bit (1 << N) corresponds to frame_formats[N].
	 * For frame formats:   Bit (1 << N) corresponds to bitstream_formats[N].
	 * entry is invalid if 0
	 */
	__le32 mask;
	/*
	 * For bitstream formats: Stream coded resolution.
	 * For frame formats:   Frame buffer resolution.
	 */
	struct virtio_vdec_range width;
	struct virtio_vdec_range height;
};

struct virtio_vdec_host_req_query {
	struct virtio_vdec_format_desc bitstream_formats[VIRTIO_VDEC_NUM_FORMATS];
	struct virtio_vdec_format_desc frame_formats[VIRTIO_VDEC_NUM_FORMATS];
};

/*
 * Open
 */
struct virtio_vdec_guest_req_open {
	__le32 coded_fourcc;
};

/*
 * Set Buffer Count
 */

enum virtio_vdec_buffer_type {
	VIRTIO_VDEC_GUEST_REQ_BUFFER_TYPE_BITSTREAM = 0,
	VIRTIO_VDEC_GUEST_REQ_BUFFER_TYPE_FRAME = 1,
};

struct virtio_vdec_guest_req_set_buffer_count {
	__le32 type;
	__le32 buffer_count;
};

struct virtio_vdec_host_req_set_buffer_count {
	__le32 type;
	__le32 buffer_count;
};

/*
 * Register Buffer
 */

struct virtio_vdec_guest_req_register_buffer {
	__le32 type;
	__le32 num_planes;
	struct virtio_vdec_plane {
		__le32 handle;
		__le32 offset;
		__le32 length;
	} planes[VIRTIO_VDEC_MAX_PLANES];
};

struct virtio_vdec_host_req_register_buffer {
	__le32 type;
	__le32 handles[VIRTIO_VDEC_MAX_PLANES];
};

/*
 * Decode
 */

struct virtio_vdec_guest_req_frame_buffer {
	struct virtio_vdec_frame_buffer_plane {
		__le32 handle;
		__le32 offset;
		__le32 stride;
		__le32 length; /* length of plane data */
	} planes[VIRTIO_VDEC_MAX_PLANES];
};

struct virtio_vdec_guest_req_bitstream_buffer {
	__le32 handle;
	__le32 offset;
	__le32 length; /* length of valid data */
	__le64 cookie;
};

/*
 * Stream info
 */

struct virtio_vdec_host_req_stream_info {
	__le32 raw_fourcc;
	__le32 fb_width;
	__le32 fb_height;
	__le32 min_frame_buffer_count;
	__le32 max_frame_buffer_count;
	struct virtio_vdec_host_req_stream_crop {
		__le32 left;
		__le32 top;
		__le32 width;
		__le32 height;
	} crop;
};

struct virtio_vdec_host_req_frame_buffer {
	__le32 handles[VIRTIO_VDEC_MAX_PLANES];
	__le64 cookie;
};

struct virtio_vdec_host_req_bitstream_buffer {
	__le32 handle;
};

/*
 * Guest/Host Requests
 */

enum virtio_vdec_guest_req_type {
	VIRTIO_VDEC_GUEST_REQ_UNDEFINED = 0,

	/* Global */
	VIRTIO_VDEC_GUEST_REQ_QUERY = 0x0100,

	/* Per instance */
	VIRTIO_VDEC_GUEST_REQ_OPEN = 0x0200,
	VIRTIO_VDEC_GUEST_REQ_SET_BUFFER_COUNT,
	VIRTIO_VDEC_GUEST_REQ_REGISTER_BUFFER,
	VIRTIO_VDEC_GUEST_REQ_BITSTREAM_BUFFER,
	VIRTIO_VDEC_GUEST_REQ_ACK_STREAM_INFO,
	VIRTIO_VDEC_GUEST_REQ_FRAME_BUFFER,
	VIRTIO_VDEC_GUEST_REQ_DRAIN,
	VIRTIO_VDEC_GUEST_REQ_FLUSH,
	VIRTIO_VDEC_GUEST_REQ_CLOSE,
};

struct virtio_vdec_guest_req {
	__le32 type;
	__le32 instance_id;
	__le32 reserved;
	union {
		struct virtio_vdec_guest_req_open open;
		struct virtio_vdec_guest_req_set_buffer_count set_buffer_count;
		struct virtio_vdec_guest_req_register_buffer register_buffer;
		struct virtio_vdec_guest_req_bitstream_buffer bitstream_buffer;
		struct virtio_vdec_guest_req_frame_buffer frame_buffer;
	};
};

enum virtio_vdec_host_req_type {
	VIRTIO_VDEC_HOST_REQ_UNDEFINED = 0,

	/* Global */
	VIRTIO_VDEC_HOST_REQ_QUERY = 0x0100,

	/* Per instance */
	VIRTIO_VDEC_HOST_REQ_OPEN = 0x0200,
	VIRTIO_VDEC_HOST_REQ_SET_BUFFER_COUNT,
	VIRTIO_VDEC_HOST_REQ_REGISTER_BUFFER,
	VIRTIO_VDEC_HOST_REQ_BITSTREAM_BUFFER,
	VIRTIO_VDEC_HOST_REQ_STREAM_INFO,
	VIRTIO_VDEC_HOST_REQ_FRAME_BUFFER,
	VIRTIO_VDEC_HOST_REQ_DRAINED,
	VIRTIO_VDEC_HOST_REQ_FLUSHED,
	VIRTIO_VDEC_HOST_REQ_CLOSE,
	VIRTIO_VDEC_HOST_REQ_EOS,

	/* Global Error response */
	VIRTIO_VDEC_HOST_REQ_NOTIFY_GLOBAL_ERROR = 0x1100,
};

enum virtio_vdec_host_req_result {
	/* Success */
	VIRTIO_VDEC_HOST_REQ_RESULT_SUCCESS = 0,

	/* Error */
	VIRTIO_VDEC_HOST_REQ_RESULT_ERROR_UNSPEC = 0x1000,
	VIRTIO_VDEC_HOST_REQ_RESULT_ERROR_INVALID_REQUEST,
	VIRTIO_VDEC_HOST_REQ_RESULT_ERROR_INVALID_INSTANCE_ID,
};

struct virtio_vdec_host_req {
	__le32 type;     /* VIRTIO_VDEC_HOST_REQ_* */
	__le32 result;   /* VIRTIO_VDEC_HOST_REQ_RESULT_ */
	__le32 instance_id;
	__le32 reserved; /* for 64-bit alignment */
	union {
		struct virtio_vdec_host_req_query query;
		struct virtio_vdec_host_req_set_buffer_count set_buffer_count;
		struct virtio_vdec_host_req_register_buffer register_buffer;
		struct virtio_vdec_host_req_bitstream_buffer bitstream_buffer;
		struct virtio_vdec_host_req_stream_info stream_info;
		struct virtio_vdec_host_req_frame_buffer frame_buffer;
	};
};
#endif /* _LINUX_VIRTIO_VDEC_H */
