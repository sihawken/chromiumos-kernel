/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: PC Chen <pc.chen@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef _VDEC_DRV_IF_H_
#define _VDEC_DRV_IF_H_

enum vdec_fb_status {
	FB_ST_NORMAL = 0,
	FB_ST_REPEAT_LAST = (1 << 0),
	FB_ST_NOT_DISPLAY = (1 << 1),
	FB_ST_NOT_USED = (1 << 2),
};

enum vdec_video_fmt {
	VIDEO_FMT_UNKNOWN_VIDEO_FORMAT = 0,
	VIDEO_FMT_DIVX311 = (1 << 0),
	VIDEO_FMT_DIVX4 = (1 << 1),
	VIDEO_FMT_DIVX5 = (1 << 2),
	VIDEO_FMT_XVID = (1 << 3),
	VIDEO_FMT_MPEG1 = (1 << 4),
	VIDEO_FMT_MPEG2 = (1 << 5),
	VIDEO_FMT_MPEG4 = (1 << 6),
	VIDEO_FMT_H263 = (1 << 7),
	VIDEO_FMT_H264 = (1 << 8),
	VIDEO_FMT_H265 = (1 << 9),
	VIDEO_FMT_WMV7 = (1 << 10),
	VIDEO_FMT_WMV8 = (1 << 11),
	VIDEO_FMT_WMV9 = (1 << 12),
	VIDEO_FMT_VC1 = (1 << 13),
	VIDEO_FMT_REALVIDEO8 = (1 << 14),
	VIDEO_FMT_REALVIDEO9 = (1 << 15),
	VIDEO_FMT_VP6 = (1 << 16),
	VIDEO_FMT_VP7 = (1 << 17),
	VIDEO_FMT_VP8 = (1 << 18),
	VIDEO_FMT_VP8_WEBP_PICTURE_MODE = (1 << 19),
	VIDEO_FMT_VP8_WEBP_MB_ROW_MODE = (1 << 20),
	VIDEO_FMT_AVS = (1 << 21),
	VIDEO_FMT_MJPEG = (1 << 22),
	VIDEO_FMT_S263 = (1 << 23),
	VIDEO_FMT_H264HP = (1 << 24),
	VIDEO_FMT_H264SEC = (1 << 25),
	VIDEO_FMT_VP9 = (1 << 26),
};

enum vdec_h264_profile {
	PROFILE_UNKNOWN = 0,
	PROFILE_H264_BASELINE = (1 << 0),
	PROFILE_H264_CONSTRAINED_BASELINE = (1 << 1),
	PROFILE_H264_MAIN = (1 << 2),
	PROFILE_H264_EXTENDED = (1 << 3),
	PROFILE_H264_HIGH = (1 << 4),
	PROFILE_H264_HIGH_10 = (1 << 5),
	PROFILE_H264_HIGH422 = (1 << 6),
	PROFILE_H264_HIGH444 = (1 << 7),
	PROFILE_H264_HIGH_10_INTRA = (1 << 8),
	PROFILE_H264_HIGH422_INTRA = (1 << 9),
	PROFILE_H264_HIGH444_INTRA = (1 << 10),
	PROFILE_H264_CAVLC444_INTRA = (1 << 11),
	PROFILE_H264_HIGH444_PREDICTIVE = (1 << 12),
	PROFILE_H264_SCALABLE_BASELINE = (1 << 13),
	PROFILE_H264_SCALABLE_HIGH = (1 << 14),
	PROFILE_H264_SCALABLE_HIGH_INTRA = (1 << 15),
	PROFILE_H264_MULTIVIEW_HIGH = (1 << 16)
};

enum vdec_vid_level {
	VIDEO_LEVEL_UNKNOWN = 0,
	VIDEO_LEVEL_0,
	VIDEO_LEVEL_1,
	VIDEO_HIGH_TIER_LEVEL_1,
	VIDEO_LEVEL_1b,
	VIDEO_LEVEL_1_1,
	VIDEO_LEVEL_1_2,
	VIDEO_LEVEL_1_3,
	VIDEO_LEVEL_2,
	VIDEO_HIGH_TIER_LEVEL_2,
	VIDEO_LEVEL_2_1,
	VIDEO_HIGH_TIER_LEVEL_2_1,
	VIDEO_LEVEL_2_2,
	VIDEO_LEVEL_3,
	VIDEO_HIGH_TIER_LEVEL_3,
	VIDEO_LEVEL_3_1,
	VIDEO_HIGH_TIER_LEVEL_3_1,
	VIDEO_LEVEL_3_2,
	VIDEO_LEVEL_4,
	VIDEO_HIGH_TIER_LEVEL_4,
	VIDEO_LEVEL_4_1,
	VIDEO_HIGH_TIER_LEVEL_4_1,
	VIDEO_LEVEL_4_2,
	VIDEO_LEVEL_5,
	VIDEO_HIGH_TIER_LEVEL_5,
	VIDEO_LEVEL_5_1,
	VIDEO_HIGH_TIER_LEVEL_5_1,
	VIDEO_LEVEL_5_2,
	VIDEO_HIGH_TIER_LEVEL_5_2,
	VIDEO_LEVEL_6,
	VIDEO_HIGH_TIER_LEVEL_6,
	VIDEO_LEVEL_6_1,
	VIDEO_HIGH_TIER_LEVEL_6_1,
	VIDEO_LEVEL_6_2,
	VIDEO_HIGH_TIER_LEVEL_6_2,
	VIDEO_LEVEL_LOW,
	VIDEO_LEVEL_MEDIUM,
	VIDEO_LEVEL_HIGH1440,
	VIDEO_LEVEL_HIGH
};

enum vdec_status {
	VDEC_ST_RESOULTION_CHANGED = (1 << 0)
};

enum vdec_mpeg_profile {
	MPEG_PROFILE_H263_0 = (1 << 0),
	MPEG_PROFILE_H263_1 = (1 << 1),
	MPEG_PROFILE_H263_2 = (1 << 2),
	MPEG_PROFILE_H263_3 = (1 << 3),
	MPEG_PROFILE_H263_4 = (1 << 4),
	MPEG_PROFILE_H263_5 = (1 << 5),
	MPEG_PROFILE_H263_6 = (1 << 6),
	MPEG_PROFILE_H263_7 = (1 << 7),
	MPEG_PROFILE_H263_8 = (1 << 8),
	MPEG_PROFILE_MPEG2_SIMPLE = (1 << 9),
	MPEG_PROFILE_MPEG2_MAIN = (1 << 10),
	MPEG_PROFILE_MPEG2_SNR = (1 << 11),
	MPEG_PROFILE_MPEG2_SPATIAL = (1 << 12),
	MPEG_PROFILE_MPEG2_HIGH = (1 << 13),
	MPEG_PROFILE_MPEG4_SIMPLE = (1 << 14),
	MPEG_PROFILE_MPEG4_ADVANCED_SIMPLE = (1 << 15)
};

enum vdec_query_type {
	QUERY_TYPE_FBTYPE,
	QUERY_TYPE_VIDEO_FORMAT,
	QUERY_TYPE_PROPERTY,
	QUERY_TYPE_CHIP_NAME,
	QUERY_TYPE_BUFFER_CONTROL,
	QUERY_TYPE_FEATURE_SUPPORTED
};

enum vdec_get_type {
	GET_TYPE_QUERY_REF_POOL_SIZE,
	GET_TYPE_QUERY_DISP_POOL_SIZE,
	GET_TYPE_DISP_FRAME_BUFFER,
	GET_TYPE_FREE_FRAME_BUFFER,
	GET_TYPE_GET_PICTURE_INFO,
	GET_TYPE_GET_STATISTIC_INFO,
	GET_TYPE_GET_FRAME_MODE,
	GET_TYPE_GET_FRAME_CROP_INFO,
	GET_TYPE_QUERY_REORDER_ABILITY,
	GET_TYPE_QUERY_DOWNSIZE_ABILITY,
	GET_TYPE_QUERY_RESIZE_ABILITY,
	GET_TYPE_QUERY_DEBLOCK_ABILITY,
	GET_TYPE_QUERY_DEINTERLACE_ABILITY,
	GET_TYPE_QUERY_DROPFRAME_ABILITY,
	GET_TYPE_GET_DECODE_STATUS_INFO,
	GET_TYPE_GET_PIXEL_FORMAT,
	GET_TYPE_GET_CPU_LOADING_INFO,
	GET_TYPE_GET_HW_CRC,
	GET_TYPE_GET_CODEC_TIDS,
	GET_TYPE_GET_FRAME_INTERVAL,
	GET_TYPE_FREE_INPUT_BUFFER,
	GET_TYPE_QUERY_VIDEO_DPB_SIZE
};

enum vdec_resolution {
	RESOLUTION_UNKNOWN = 0,
	RESOLUTION_SUPPORT_QCIF,
	RESOLUTION_SUPPORT_QVGA,
	RESOLUTION_SUPPORT_CIF,
	RESOLUTION_SUPPORT_480I,
	RESOLUTION_SUPPORT_480P,
	RESOLUTION_SUPPORT_576I,
	RESOLUTION_SUPPORT_576P,
	RESOLUTION_SUPPORT_720P,
	RESOLUTION_SUPPORT_1080I,
	RESOLUTION_SUPPORT_1080P,
	RESOLUTION_SUPPORT_2160P
};

enum vdec_set_type {
	SET_TYPE_USE_EXT_TIMESTAMP,
	SET_TYPE_SET_BUFFER_MODE,
	SET_TYPE_SET_FRAME_BUFFER_TYPE,
	SET_TYPE_FREE_FRAME_BFFER,
	SET_TYPE_SET_REF_EXT_POOL_ADDR,
	SET_TYPE_SET_DISP_EXT_POOL_ADDR,
	SET_TYPE_SET_DECODE_MODE,
	SET_TYPE_SET_POST_PROC,
	SET_TYPE_SET_STATISTIC_ON,
	SET_TYPE_SET_STATISTIC_OFF,
	SET_TYPE_SET_FRAME_MODE,
	SET_TYPE_SET_BUF_STATUS_FOR_SPEEDY,
	SET_TYPE_SET_LAST_DISPLAY_TIME,
	SET_TYPE_SET_CURRENT_PLAY_TIME,
	SET_TYPE_SET_CONCEAL_LEVEL,
	SET_TYPE_SET_OMX_TIDS,
	SET_TYPE_SET_SWITCH_TVOUT,
	SET_TYPE_SET_CODEC_COLOR_FORAMT,
	SET_TYPE_SET_CODEC_YUV_STRIDE,
	SET_TYPE_SET_FRAMESIZE,
	SET_TYPE_SET_FIXEDMAXOUTPUTBUFFER,
};

enum vdec_pixel_fmt {
	PIXEL_FORMAT_NONE = 0,
	PIXEL_FORMAT_YUV_420_PLANAR,
	PIXEL_FORMAT_YUV_420_PLANAR_MTK,
	PIXEL_FORMAT_YUV_YV12
};

enum vdec_dec_mode {
	MODE_UNKNOWN = 0,
	MODE_NORMAL,
	MODE_I_ONLY,
	MODE_B_SKIP,
	MODE_DROPFRAME,
	MODE_NO_REORDER,
	MODE_THUMBNAIL,
	MODE_SKIP_REFERENCE_CHECK
};

enum vdec_fb_type {
	UNKNOWN_FBTYPE = 0,
	FBTYPE_YUV420_BK_16x1 = (1 << 0),
	FBTYPE_YUV420_BK_8x2 = (1 << 1),
	FBTYPE_YUV420_BK_4x4 = (1 << 2),
	FBTYPE_YUV420_RS = (1 << 3),
	FBTYPE_RGB565_RS = (1 << 4)
};

enum vdec_pic_struct {
	PIC_STRUCT_UNKNOWN = 0,
	PIC_STRUCT_CONSECUTIVE_FRAME,
	PIC_STRUCT_CONSECUTIVE_TOP_FIELD,
	PIC_STRUCT_CONSECUTIVE_BOT_FIELD,
	PIC_STRUCT_SEPARATED_TOP_FIELD,
	PIC_STRUCT_SEPARATED_BOT_FIELD,
	PIC_STRUCT_FIELD,
};

struct vdec_mem_info {
	unsigned long va;
	unsigned long pa;
	unsigned long size;
};

struct vdec_ringbuf {
	struct vdec_mem_info base;
	unsigned long r_addr;
	unsigned long w_addr;
	unsigned int time_stamp;
};

struct vdec_fb {
	struct vdec_mem_info base;
	unsigned int buf_w;
	unsigned int buf_h;
	unsigned int disp_w;
	unsigned int disp_h;
	unsigned int disp_pitch;
	unsigned int time_stamp;
	unsigned int aspect_ratio_w;
	unsigned int aspect_ratio_h;
	unsigned int fb_type;
	unsigned int pic_st;
	unsigned int fb_status;
};

struct vdec_pic_info {
	unsigned int pic_w;
	unsigned int pic_h;
	unsigned int buf_w;
	unsigned int buf_h;
	unsigned int time_stamp;
	unsigned int aspect_ratio_w;
	unsigned int aspect_ratio_h;
	unsigned int frame_rate;
	unsigned int pic_st;
	unsigned int is_progressive_only;
};

/**
 * struct vdec_seq_info - video sequence information
 * @width      : sequence buffer width
 * @height     : sequence buffer height
 * @pic_w      : sequence picture width
 * @pic_h      : sequence picture height
 * @ref_f_num  : number of reference frame
 */
struct vdec_seq_info {
	unsigned int width;
	unsigned int height;
	unsigned int pic_w;
	unsigned int pic_h;
	unsigned int ref_f_num;
};

struct vdec_crop_info {
	bool cropping_flag;
	unsigned int left;
	unsigned int right;
	unsigned int top;
	unsigned int bot;
};

struct vdec_set_dec_mode {
	enum vdec_dec_mode mode;
	unsigned int disp_frm_num;
	unsigned int drop_frm_num;
};

struct vdec_query_vid_fmt {
	unsigned int vid_fmt;
	unsigned int profile;
	unsigned int level;
	unsigned int resolution;
	unsigned int width;
	unsigned int height;
	unsigned int stride_align;
	unsigned int slice_height_align;
	enum vdec_pixel_fmt pixel_fmt;
};

/**
 * vdec_if_query_capability() - query decode driver capability
 * @type: driver query type, such as fb type, video format, etc
 * @in  : input parameter for each type of query
 * @out : store query result, such as fb type, video format, etc
 */
int vdec_if_query_capability(enum vdec_query_type type, void *in, void *out);

/**
 * vdec_if_create() - create driver handle according video format
 * @ctx   : v4l2 context
 * @handle: driver handle
 * @fmt   : video format, such as H264, VP8, etc
 */
int vdec_if_create(void *ctx, unsigned long *handle, enum vdec_video_fmt fmt);

/**
 * vdec_if_release() - release decode driver.
 * @handle: driver handle to be released
 *
 * need to perform driver deinit before driver release.
 */
int vdec_if_release(unsigned long handle);

/**
 * vdec_if_init() - initialize decode driver
 * @handle: driver handle
 * @bs    : input bitstream (contain SPS data)
 * @seq   : width and height of bitstream
 */
int vdec_if_init(unsigned long handle, struct vdec_ringbuf *bs,
		 struct vdec_seq_info *seq);

/**
 * vdec_if_deinit() - deinitialize driver.
 * @handle: driver handle to be deinit
 */
int vdec_if_deinit(unsigned long handle);

/**
 * vdec_if_get_param() - get driver's parameter
 * @handle: driver handle
 * @type  : input parameter type
 * @in    : input argument for query parameter
 * @out   : buffer to store query result
 */
int vdec_if_get_param(unsigned long handle, enum vdec_get_type type,
		      void *in, void *out);

/**
 * vdec_if_set_param() - set driver's parameter
 * @handle: driver handle
 * @type  : input parameter type
 * @in    : input argument for setting
 */
int vdec_if_set_param(unsigned long handle, enum vdec_set_type type,
		      void *in);

/**
 * vdec_if_decode() - trigger decode
 * handle : driver handle
 * bs     : input bitstream
 * fb     : input frame buffer
 * dec_status : vdec_status, such as resolution change
 *
 * while decode the last frame, we need to set input
 * bitstream as NULL and still give free frame buffer.
 */
int vdec_if_decode(unsigned long handle, struct vdec_ringbuf *bs,
		   struct vdec_fb *fb, unsigned int *dec_status);

#endif

