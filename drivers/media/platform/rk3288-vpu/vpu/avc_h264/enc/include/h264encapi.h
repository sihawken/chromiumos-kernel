/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2006 ROCKCHIP PRODUCTS OY                 --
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

#ifndef __H264ENCAPI_H__
#define __H264ENCAPI_H__

#include "../../dec/include/basetype.h"

#include "H264Instance.h"

/*----------------------------------------------------------------------------
1. _type definition for encoder instance
-----------------------------------------------------------------------------*/

/*typedef const void *_h264_enc_inst;*/
#define _h264_enc_inst	const void *

/*----------------------------------------------------------------------------
2. Enumerations for API parameters
-----------------------------------------------------------------------------*/

/* Function return values */
enum _h264_enc_ret {
	H264ENC_OK = 0,
	H264ENC_FRAME_READY = 1,

	H264ENC_ERROR = -1,
	H264ENC_NULL_ARGUMENT = -2,
	H264ENC_INVALID_ARGUMENT = -3,
	H264ENC_MEMORY_ERROR = -4,
	H264ENC_EWL_ERROR = -5,
	H264ENC_EWL_MEMORY_ERROR = -6,
	H264ENC_INVALID_STATUS = -7,
	H264ENC_OUTPUT_BUFFER_OVERFLOW = -8,
	H264ENC_HW_BUS_ERROR = -9,
	H264ENC_HW_DATA_ERROR = -10,
	H264ENC_HW_TIMEOUT = -11,
	H264ENC_HW_RESERVED = -12,
	H264ENC_SYSTEM_ERROR = -13,
	H264ENC_INSTANCE_ERROR = -14,
	H264ENC_HRD_ERROR = -15,
	H264ENC_HW_RESET = -16
};

/* Stream type for initialization */
enum _h264_enc_stream_type {
	/* H.264 annex B: NAL unit starts with
	 * hex bytes '00 00 00 01' */
	H264ENC_BYTE_STREAM = 0,
	/* Plain NAL units without startcode */
	H264ENC_NAL_UNIT_STREAM = 1
};

/* Level for initialization */
enum _h264_enc_level {
	H264ENC_LEVEL_1 = 10,
	H264ENC_LEVEL_1_b = 99,
	H264ENC_LEVEL_1_1 = 11,
	H264ENC_LEVEL_1_2 = 12,
	H264ENC_LEVEL_1_3 = 13,
	H264ENC_LEVEL_2 = 20,
	H264ENC_LEVEL_2_1 = 21,
	H264ENC_LEVEL_2_2 = 22,
	H264ENC_LEVEL_3 = 30,
	H264ENC_LEVEL_3_1 = 31,
	H264ENC_LEVEL_3_2 = 32,
	H264ENC_LEVEL_4_0 = 40,
	H264ENC_LEVEL_4_1 = 41
};

/* Picture YUV type for initialization */
enum _h264_enc_picture_type {
	H264ENC_YUV420_PLANAR = 0,	/* YYYY... UUUU... VVVV */
	H264ENC_YUV420_SEMIPLANAR = 1,	/* YYYY... UVUVUV... */
	H264ENC_YUV422_INTERLEAVED_YUYV = 2,	/* YUYVYUYV... */
	H264ENC_YUV422_INTERLEAVED_UYVY = 3,/* UYVYUYVY... */
	H264ENC_RGB565 = 4,	/* 16-bit RGB           */
	H264ENC_BGR565 = 5,	/* 16-bit RGB           */
	H264ENC_RGB555 = 6,	/* 15-bit RGB           */
	H264ENC_BGR555 = 7,	/* 15-bit RGB           */
	H264ENC_RGB444 = 8,	/* 12-bit RGB           */
	H264ENC_BGR444 = 9,	/* 12-bit RGB           */
	H264ENC_RGB888 = 10,	/* 24-bit RGB           */
	H264ENC_BGR888 = 11,	/* 24-bit RGB           */
	H264ENC_RGB101010 = 12,	/* 30-bit RGB           */
	H264ENC_BGR101010 = 13	/* 30-bit RGB           */
};

/* Picture rotation for pre-processing */
enum _h264_enc_picture_rotation {
	H264ENC_ROTATE_0 = 0,
	/* Rotate 90 degrees clockwise */
	H264ENC_ROTATE_90R = 1,
	/* Rotate 90 degrees counter-clockwise */
	H264ENC_ROTATE_90L = 2
};

/* Picture color space conversion (RGB input) for pre-processing */
enum _h264_enc_color_conversion_type {
	/* Color conversion according to BT.601 */
	H264ENC_RGBTOYUV_BT601 = 0,
	/* Color conversion according to BT.709 */
	H264ENC_RGBTOYUV_BT709 = 1,
	/* User defined color conversion */
	H264ENC_RGBTOYUV_USER_DEFINED = 2
};

/* Picture type for encoding */
enum _h264_enc_picture_coding_type {
	H264ENC_INTRA_FRAME = 0,
	H264ENC_PREDICTED_FRAME = 1,
	H264ENC_NOTCODED_FRAME	/* Used just as a return value */
};

/* Complexity level */
enum _h264_enc_complexity_level {
	H264ENC_COMPLEXITY_1 = 1
};

/*----------------------------------------------------------------------------
3. Structures for API function parameters
-----------------------------------------------------------------------------*/

/* Configuration info for initialization
*Width and height are picture dimensions after rotation
*Width and height are restricted by level limitations
*/
struct _h264_enc_config {
	/* byte stream / plain NAL units */
	enum _h264_enc_stream_type stream_type;
	/* _stream _profile will be automatically decided,
	 *CABAC -> main/high, 8x8-transform -> high */
	enum _h264_enc_level level;
	/* encoded picture width in pixels, multiple of 4 */
	u32 width;
	/* encoded picture height in pixels, multiple of 2 */
	u32 height;
	/* the stream time scale, [1..65535] */
	u32 frame_rate_num;
	/* maximum frame rate is frame_rate_num/frame_rate_denom
	 * in frames/second. the actual frame rate will be
	 * defined by time_increment of encoded pictures,
	 * [1..frame_rate_num] */
	u32 frame_rate_denom;
	/* _for compatibility */
	enum _h264_enc_complexity_level complexity_level;
};

/* Coding control parameters */
struct _h264_enc_coding_ctrl {
	/* slice size in macroblock rows,
	 * 0 to encode each picture in one slice,
	 * [0..height/16]
	 */
	u32 slice_size;
	/* insert picture timing and buffering
	 * period SEI messages into the stream,
	 * [0,1]
	 */
	u32 sei_messages;
	/* _input video signal sample range, [0,1]
	 * 0 = Y range in [16..235],
	 * cb &cr range in [16..240]
	 * 1 = Y, cb and cr range in [0..255]
	 */
	u32 video_full_range;
	/* 0 = no constrains,
	 * 1 = only use intra neighbours */
	u32 constrained_intra_prediction;
	/* 0 = filter enabled,
	 * 1 = filter disabled,
	 * 2 = filter disabled on slice edges */
	u32 disable_deblocking_filter;
	/* horizontal size of the sample aspect
	 * ratio (in arbitrary units), 0 for
	 * unspecified, [0..65535]
	 */
	u32 sample_aspect_ratio_width;
	/* _vertical size of the sample aspect ratio
	 *(in same units as sample_aspect_ratio_width)
	 *0 for unspecified, [0..65535]
	 */
	u32 sample_aspect_ratio_height;
	/* 0 = CAVLC - _base profile,
	 * 1 = CABAC - _main profile */
	u32 enable_cabac;
	/* [0,2] */
	u32 cabac_init_idc;
	/* enable 8x8 transform mode, _high profile
	 * 0=disabled, 1=adaptive 8x8, 2=always 8x8 */
	u32 transform8x8_mode;
};

/* _rate control parameters */
struct _h264_enc_rate_ctrl {
	/* adjust QP between pictures, [0,1] */
	u32 picture_rc;
	/* adjust QP inside picture, [0,1] */
	u32 mb_rc;
	/* allow rate control to skip pictures, [0,1] */
	u32 picture_skip;
	/* QP for next encoded picture, [-1..51]
	 * -1 = let rate control calculate initial QP
	 * this QP is used for all pictures if
	 * HRD and picture_rc and mb_rc are disabled
	 * if HRD is enabled it may override this QP
	 */
	s32 qp_hdr;
	/* minimum QP for any picture, [0..51] */
	u32 qp_min;
	/* maximum QP for any picture, [0..51] */
	u32 qp_max;
	/* target bitrate in bits/second, this is
	 * needed if picture_rc, mb_rc, picture_skip or
	 * hrd is enabled
	 */
	u32 bit_per_second;
	/* hypothetical reference decoder model, [0,1]
	 * restricts the instantaneous bitrate and
	 * total bit amount of every coded picture.
	 * enabling HRD will cause tight constrains
	 * on the operation of the rate control
	 */
	u32 hrd;
	/* size of coded picture buffer in HRD (bits) */
	u32 hrd_cpb_size;
	/* length for _group of _pictures, indicates
	 * the distance of two intra pictures,
	 * including first intra [1..150]
	 */
	u32 gop_len;
	/* intra QP delta. intraQP = QP + intra_qp_delta
	 * this can be used to change the relative quality
	 * of the _intra pictures or to lower the size
	 * of intra pictures.
	 */
	s32 intra_qp_delta;
	/* _fixed QP value for all _intra pictures,
	 *0 = _rate control calculates intra QP.
	 */
	u32 fixed_intra_qp;
	/* _encoder uses MAD thresholding to recognize
	 *macroblocks with least details. _this value is
	 *used to adjust the QP of these macroblocks
	 *increasing the subjective quality. [-8..7]
	 */
	s32 mb_qp_adjustment;
};

/* encoder input structure */
struct _h264_enc_in {
	/* bus address for input picture
	 *planar format: luminance component
	 *semiplanar format: luminance component
	 *interleaved format: whole picture
	 */
	u32 bus_luma;
	/*bus address for input chrominance
	 *planar format: cb component
	 *semiplanar format: both chrominance
	 *interleaved format: not used
	 */
	u32 bus_chroma_u;
	/* bus address for input chrominance
	 *planar format: cr component
	 *semiplanar format: not used
	 *interleaved format: not used
	 */
	u32 bus_chroma_v;
	/* the previous picture duration in units
	 * of frame_rate_denom/frame_rate_num.
	 * 0 for the very first picture.
	 */
	u32 time_increment;
	/* pointer to output stream buffer */
	u32 *p_out_buf;
	/* bus address of output stream buffer */
	u32 bus_out_buf;
	/* size of output stream buffer in bytes */
	u32 out_buf_size;
	/* output buffer for NAL unit sizes
	 *p_nalu_size_buf[0] = NALU 0 size in bytes
	 *p_nalu_size_buf[1] = NALU 1 size in bytes
	 *etc
	 */
	u32 *p_nalu_size_buf;
	/* size of p_nalu_size_buf in bytes */
	u32 nalu_size_buf_size;
	/* proposed picture coding type,
	 * INTRA/PREDICTED
	 */
	enum _h264_enc_picture_coding_type coding_type;
	/* bus address of next picture to stabilize (luminance) */
	u32 bus_luma_stab;
};

/* encoder output structure */
struct _h264_enc_out {
	/* _realized picture coding type,
	 * INTRA/PREDICTED/NOTCODED
	 */
	enum _h264_enc_picture_coding_type coding_type;
	u32 stream_size;	/* _size of output stream in bytes */
};

/* _input pre-processing */
struct _h264_enc_color_conversion {
	enum _h264_enc_color_conversion_type type;
	u16 coeff_a;	/* _user defined color conversion coefficient */
	u16 coeff_b;	/* _user defined color conversion coefficient */
	u16 coeff_c;	/* _user defined color conversion coefficient */
	u16 coeff_e;	/* _user defined color conversion coefficient */
	u16 coeff_f;	/* _user defined color conversion coefficient */
};

struct _h264_enc_pre_processing_cfg {
	u32 orig_width;
	u32 orig_height;
	u32 x_offset;
	u32 y_offset;
	enum _h264_enc_picture_type input_type;
	enum _h264_enc_picture_rotation rotation;
	u32 video_stabilization;
	struct _h264_enc_color_conversion color_conversion;
};

/* _version information */
struct _h264_enc_api_version {
	u32 major;	/* _encoder API major version */
	u32 minor;	/* _encoder API minor version */
};

struct _h264_enc_build {
	u32 sw_build;	/* _software build ID */
	u32 hw_build;	/* _hardware build ID */
};

/*----------------------------------------------------------------------------
4. _encoder API function prototypes
-----------------------------------------------------------------------------*/

/* _version information */
struct _h264_enc_api_version H264_enc_get_api_version(void);
struct _h264_enc_build H264_enc_get_build(void);

/* _initialization & release */
enum _h264_enc_ret H264_enc_init(const struct _h264_enc_config *p_enc_config,
			   struct h264_instance_s *inst_addr);
enum _h264_enc_ret H264_enc_release(_h264_enc_inst inst);

/* _encoder configuration before stream generation */
enum _h264_enc_ret H264_enc_set_coding_ctrl(_h264_enc_inst inst,
				      const struct _h264_enc_coding_ctrl *
				      p_coding_params);
enum _h264_enc_ret H264_enc_get_coding_ctrl(_h264_enc_inst inst,
				      struct _h264_enc_coding_ctrl *
				      p_coding_params);

/* _encoder configuration before and during stream generation */
enum _h264_enc_ret H264_enc_set_rate_ctrl(_h264_enc_inst inst,
				    const struct _h264_enc_rate_ctrl *
				    p_rate_ctrl);
enum _h264_enc_ret H264_enc_get_rate_ctrl(_h264_enc_inst inst,
				    struct _h264_enc_rate_ctrl *p_rate_ctrl);

enum _h264_enc_ret H264_enc_set_pre_processing(_h264_enc_inst inst,
					 const
					 struct _h264_enc_pre_processing_cfg *
					 p_pre_proc_cfg);
enum _h264_enc_ret _h264_enc_get_pre_processing(_h264_enc_inst inst,
					 struct _h264_enc_pre_processing_cfg *
					 p_pre_proc_cfg);

/* encoder user data insertion during stream generation */
enum _h264_enc_ret H264_enc_set_sei_user_data(_h264_enc_inst inst,
					const u8 *p_user_data,
					u32 user_data_size);

/* stream generation */

/* H264_enc_strm_start generates the SPS and PPS. SPS is the first NAL unit
* and PPS is the second NAL unit. _nalu_size_buf indicates the size of NAL
* units.
*/
enum _h264_enc_ret H264_enc_strm_start(_h264_enc_inst inst,
				 const struct _h264_enc_in *p_enc_in,
				 struct _h264_enc_out *p_enc_out);

/* H264_enc_strm_encode encodes one video frame. if SEI messages are enabled
*the first NAL unit is a SEI message.
*/
enum _h264_enc_ret H264_enc_strm_encode(_h264_enc_inst inst,
				  const struct _h264_enc_in *p_enc_in,
				  struct _h264_enc_out *p_enc_out);

/* H264_enc_strm_end ends a stream with an EOS code. */
enum _h264_enc_ret H264_enc_strm_end(_h264_enc_inst inst,
			       const struct _h264_enc_in *p_enc_in,
			       struct _h264_enc_out *p_enc_out);

/* _rockchip internal encoder testing */
enum _h264_enc_ret H264_enc_set_test_id(_h264_enc_inst inst, u32 test_id);

/*----------------------------------------------------------------------------
5. _encoder API tracing callback function
-----------------------------------------------------------------------------*/

void H264_enc_trace(const char *msg);

#endif /*__H264ENCAPI_H__*/
