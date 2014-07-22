/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2006 ROCKCHIP PRODUCTS OY                --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 The entire notice above must be reproduced                --
--                  on all copies and should not be removed.                 --
--                                                                           --
------------------------------------------------------------------------------
--
--
-----------------------------------------------------------------------------*/

#ifndef __VP8ENCAPI_H__
#define __VP8ENCAPI_H__

#include "basetype.h"
#include "ewl.h"

/* The maximum amount of frames for bitrate moving average calculation */
#define MOVING_AVERAGE_FRAMES    30

/*----------------------------------------------------------------------------
    1. Type definition for encoder instance
-----------------------------------------------------------------------------*/

#define _vp8_enc_inst	void *

/*----------------------------------------------------------------------------
    2. enumerations for API parameters
-----------------------------------------------------------------------------*/

/* function return values */
enum VP8_ENC_RET {
	VP8ENC_OK = 0,
	VP8ENC_FRAME_READY = 1,

	VP8ENC_ERROR = -1,
	VP8ENC_NULL_ARGUMENT = -2,
	VP8ENC_INVALID_ARGUMENT = -3,
	VP8ENC_MEMORY_ERROR = -4,
	VP8ENC_EWL_ERROR = -5,
	VP8ENC_EWL_MEMORY_ERROR = -6,
	VP8ENC_INVALID_STATUS = -7,
	VP8ENC_OUTPUT_BUFFER_OVERFLOW = -8,
	VP8ENC_HW_BUS_ERROR = -9,
	VP8ENC_HW_DATA_ERROR = -10,
	VP8ENC_HW_TIMEOUT = -11,
	VP8ENC_HW_RESERVED = -12,
	VP8ENC_SYSTEM_ERROR = -13,
	VP8ENC_INSTANCE_ERROR = -14,
	VP8ENC_HRD_ERROR = -15,
	VP8ENC_HW_RESET = -16
};

/* picture YUV type for pre-processing */
enum VP8_ENC_PICTURE_TYPE {
	VP8ENC_YUV420_PLANAR = 0,	/* YYYY... UUUU... VVVV */
	VP8ENC_YUV420_SEMIPLANAR = 1,	/* YYYY... UVUVUV...    */
	VP8ENC_YUV422_INTERLEAVED_YUYV = 2,	/* YUYVYUYV...          */
	VP8ENC_YUV422_INTERLEAVED_UYVY = 3,	/* UYVYUYVY...          */
	VP8ENC_RGB565 = 4,	/* 16-bit RGB           */
	VP8ENC_BGR565 = 5,	/* 16-bit RGB           */
	VP8ENC_RGB555 = 6,	/* 15-bit RGB           */
	VP8ENC_BGR555 = 7,	/* 15-bit RGB           */
	VP8ENC_RGB444 = 8,	/* 12-bit RGB           */
	VP8ENC_BGR444 = 9,	/* 12-bit RGB           */
	VP8ENC_RGB888 = 10,	/* 24-bit RGB           */
	VP8ENC_BGR888 = 11,	/* 24-bit RGB           */
	VP8ENC_RGB101010 = 12,	/* 30-bit RGB           */
	VP8ENC_BGR101010 = 13	/* 30-bit RGB           */
};

/* picture rotation for pre-processing */
enum VP8_ENC_PICTURE_ROTATION {
	VP8ENC_ROTATE_0 = 0,
	VP8ENC_ROTATE_90R = 1,	/* rotate 90 degrees clockwise           */
	VP8ENC_ROTATE_90L = 2	/* rotate 90 degrees counter-clockwise   */
};

/* picture color space conversion (RGB input) for pre-processing */
enum VP8_ENC_COLOR_CONVERTION_TYPE {
	/* color conversion according to BT.601  */
	VP8ENC_RGBTOYUV_BT601 = 0,
	/* color conversion according to BT.709  */
	VP8ENC_RGBTOYUV_BT709 = 1,
	/* user defined color conversion */
	VP8ENC_RGBTOYUV_USER_DEFINED = 2
};

/* picture type for encoding */
enum VP8_ENC_PICTURE_CODING_TYPE {
	VP8ENC_INTRA_FRAME = 0,
	VP8ENC_PREDICTED_FRAME = 1,
	VP8ENC_NOTCODED_FRAME	/* used just as a return value  */
};

/* reference picture mode for reading and writing */
enum VP8_ENC_REF_PICTURE_MODE {
	VP8ENC_NO_REFERENCE_NO_REFRESH = 0,
	VP8ENC_REFERENCE = 1,
	VP8ENC_REFRESH = 2,
	VP8ENC_REFERENCE_AND_REFRESH = 3
};

/* enumerations to enable encoder internal control of filter parameters */
enum {
	VP8ENC_FILTER_LEVEL_AUTO = 64,
	VP8ENC_FILTER_SHARPNESS_AUTO = 8
};

/*----------------------------------------------------------------------------
    3. _structures for API function parameters
-----------------------------------------------------------------------------*/

/* _configuration info for initialization
 *_width and height are picture dimensions after rotation
 */
struct _vp8_enc_config {
	/* _amount of reference frame buffers, [1..3]
	 *1 = only last frame buffered,
	 *    always predict from and refresh ipf,
	 *    stream buffer overflow causes new key frame
	 *2 = last and golden frames buffered
	 *3 = last and golden and altref frame buffered  */
	u32 ref_frame_amount;
	/* encoded picture width in pixels, multiple of 4 */
	u32 width;
	/* encoded picture height in pixels, multiple of 2 */
	u32 height;
	/* the stream time scale, [1..1048575]            */
	u32 frame_rate_num;
	/* maximum frame rate is frame_rate_num/frame_rate_denom
	 *in frames/second. [1..frame_rate_num] */
	u32 frame_rate_denom;
};

/* defining rectangular macroblock area in encoded picture */
struct _vp8_enc_picture_area {
	/* [0,1] _enables this area */
	u32 enable;
	/* top mb row inside area [0..height_mbs-1]      */
	u32 top;
	/* left mb row inside area [0..width_mbs-1]      */
	u32 left;
	/* bottom mb row inside area [top..height_mbs-1] */
	u32 bottom;
	/* right mb row inside area [left..width_mbs-1]  */
	u32 right;
};

/* _coding control parameters */
struct _vp8_enc_coding_ctrl {
	/* the following parameters can only be adjusted before stream is
	 *started. they affect the stream profile and decoding complexity. */
	/* _defines the type of interpolation filter
	 *for reconstruction. [0..2]
	 *0 = _bicubic (6-tap interpolation filter),
	 *1 = _bilinear (2-tap interpolation filter),
	 *2 = _none (_full pixel motion vectors)     */
	u32 interpolation_filter;
	/* _deblocking loop filter type,
	 *0 = _normal deblocking filter,
	 *1 = _simple deblocking filter             */
	u32 filter_type;

	/* the following parameters can be adjusted between frames. */
	/* deblocking filter level [0..64]
	 *0 = no filtering,
	 *higher level => more filtering,
	 *VP8ENC_FILTER_LEVEL_AUTO = calculate
	 *     filter level based on quantization  */
	u32 filter_level;
	/* deblocking filter sharpness [0..8],
	 * VP8ENC_FILTER_SHARPNESS_AUTO = calculate
	 *     filter sharpness automatically      */
	u32 filter_sharpness;
	/* _amount of DCT coefficient partitions to
	 *create for each frame, subject to HW
	 *limitations on maximum partition amount.
	 *0 = 1 DCT residual partition,
	 *1 = 2 DCT residual partitions,
	 *2 = 4 DCT residual partitions,
	 *3 = 8 DCT residual partitions            */
	u32 dct_partitions;
	/* enable error resilient stream mode. [0,1]
	 * this prevents cumulative probability
	 * updates.                                 */
	u32 error_resilient;
	/* split MV mode ie. using more than 1 MV/MB
	 *0=disabled, 1=adaptive, 2=enabled        */
	u32 split_mv;
	/* 1/4 pixel motion estimation
	 * 0=disabled, 1=adaptive, 2=enabled        */
	u32 quarter_pixel_mv;
	/* [0..mb_total] _first macroblock for
	 * cyclic intra refresh                     */
	u32 cir_start;
	/* [0..mb_total] _macroblock interval for
	 * cyclic intra refresh, 0=disabled         */
	u32 cir_interval;
	/* area for forcing intra macroblocks */
	struct _vp8_enc_picture_area intra_area;
	/* area for 1st region-of-interest */
	struct _vp8_enc_picture_area roi1_area;
	/* area for 2nd region-of-interest */
	struct _vp8_enc_picture_area roi2_area;
	/* [-50..0] QP delta value for 1st ROI */
	s32 roi1_delta_qp;
	/* [-50..0] QP delta value for 2nd ROI */
	s32 roi2_delta_qp;
};

/* rate control parameters */
struct _vp8_enc_rate_ctrl {
	/* adjust QP between pictures, [0,1]           */
	u32 picture_rc;
	/* allow rate control to skip pictures, [0,1]  */
	u32 picture_skip;
	/* QP for next encoded picture, [-1..127]
	 *-1 = _let rate control calculate initial QP.
	 *qp_hdr is used for all pictures if
	 *picture_rc is disabled.                      */
	s32 qp_hdr;
	/* _minimum QP for any picture, [0..127]        */
	u32 qp_min;
	/* _maximum QP for any picture, [0..127]        */
	u32 qp_max;
	/* _target bitrate in bits/second
	 *[10000..60000000]                           */
	u32 bit_per_second;
	/* _number of pictures over which the target
	 *bitrate should be achieved. _smaller window
	 *maintains constant bitrate but forces rapid
	 *quality changes whereas larger window
	 *allows smoother quality changes. [1..150]   */
	u32 bitrate_window;
	/* _intra QP delta. intraQP = QP + intra_qp_delta
	 *_this can be used to change the relative
	 *quality of the _intra pictures or to decrease
	 *the size of _intra pictures. [-12..12]       */
	s32 intra_qp_delta;
	/* _fixed QP value for all _intra pictures, [0..127]
	 *0 = _rate control calculates intra QP.       */
	u32 fixed_intra_qp;
	/* _the distance of two intra pictures, [0..300]
	 *_this will force periodical intra pictures.
	 *0=disabled.                                 */
	u32 intra_picture_rate;
	/* the distance of two golden pictures, [0..300]
	 * this will force periodical golden pictures.
	 * 0=disabled.                                 */
	u32 golden_picture_rate;
	/* the distance of two altref pictures, [0..300]
	 * this will force periodical altref pictures.
	 * 0=disabled.                                 */
	u32 altref_picture_rate;
	/*framerate */
	u32 out_rate_num;
	/*=1*/
	u32 out_rate_denom;
};

/* _encoder input structure */
struct _vp8_enc_in {
	/* bus address for input picture
	 *planar format: luminance component
	 *semiplanar format: luminance component
	 *interleaved format: whole picture
	 */
	u32 bus_luma;
	/* bus address for input chrominance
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
	/* pointer to output stream buffer             */
	u32 *p_out_buf;
	/* bus address of output stream buffer         */
	u32 bus_out_buf;
	/* size of output stream buffer in bytes       */
	u32 out_buf_size;
	/* proposed picture coding type,
	 *INTRA/PREDICTED              */
	enum VP8_ENC_PICTURE_CODING_TYPE coding_type;
	/* the previous picture duration in units
	 *of 1/frame_rate_num. 0 for the very first
	 *picture and typically equal to frame_rate_denom
	 *for the rest.                               */
	u32 time_increment;
	/* bus address of next picture to stabilize,
	 *optional (luminance)                        */
	u32 bus_luma_stab;

	/* the following three parameters apply when
	 *coding_type == PREDICTED. _they define for each
	 *of the reference pictures if it should be used
	 *for prediction and if it should be refreshed
	 *with the encoded frame. _there must always be
	 *atleast one (ipf/grf/arf) that is referenced
	 *and atleast one that is refreshed.
	 *_note that ref_frame_amount may limit the
	 *availability of golden and altref frames.   */
	/* immediately previous == last frame */
	enum VP8_ENC_REF_PICTURE_MODE ipf;
	/* golden reference frame */
	enum VP8_ENC_REF_PICTURE_MODE grf;
	/* alternative reference frame */
	enum VP8_ENC_REF_PICTURE_MODE arf;
};

/* encoder output structure */
struct _vp8_enc_out {
	/* realized picture coding type,
	 *INTRA/PREDICTED/NOTCODED   */
	enum VP8_ENC_PICTURE_CODING_TYPE coding_type;
	/* pointers to start of each partition in
	 *output stream buffer,
	 *p_out_buf[0] = _frame header + mb mode partition,
	 *p_out_buf[1] = _first DCT partition,
	 *p_out_buf[2] = _second DCT partition (if exists)
	 *etc.                                          */
	u32 *p_out_buf[9];
	/* size of each partition of output stream
	 *in bytes.                                     */
	u32 stream_size[9];
	/* size of output frame in bytes
	 *(==sum of partition sizes)                    */
	u32 frame_size;
	/* pointer to buffer storing encoded frame M_vs.
	 * one pixel motion vector x and y and
	 * corresponding SAD value for every macroblock.
	 * format: mb0x mb0y mb0sad_msb mb0sad_lsb mb1x .. */
	s8 *motion_vectors;

	/* the following three parameters apply when
	 *coding_type == PREDICTED. _they define for each
	 *of the reference pictures if it was used for
	 *prediction and it it was refreshed. */
	/* immediately previous == last frame */
	enum VP8_ENC_REF_PICTURE_MODE ipf;
	/* golden reference frame */
	enum VP8_ENC_REF_PICTURE_MODE grf;
	/* alternative reference frame */
	enum VP8_ENC_REF_PICTURE_MODE arf;
};

/* input pre-processing */
struct _vp8_enc_color_conversion {
	enum VP8_ENC_COLOR_CONVERTION_TYPE type;
	u16 coeff_a;		/* user defined color conversion coefficient */
	u16 coeff_b;		/* user defined color conversion coefficient */
	u16 coeff_c;		/* user defined color conversion coefficient */
	u16 coeff_e;		/* user defined color conversion coefficient */
	u16 coeff_f;		/* user defined color conversion coefficient */
};

struct _vp8_enc_pre_processing_cfg {
	u32 orig_width;
	u32 orig_height;
	u32 x_offset;
	u32 y_offset;
	enum VP8_ENC_PICTURE_TYPE input_type;
	enum VP8_ENC_PICTURE_ROTATION rotation;
	u32 video_stabilization;
	struct _vp8_enc_color_conversion color_conversion;
};

/* version information */
struct _vp8_enc_api_version {
	u32 major;		/* _encoder API major version */
	u32 minor;		/* _encoder API minor version */
};

struct _vp8_enc_build {
	u32 sw_build;		/* _software build ID */
	u32 hw_build;		/* _hardware build ID */
};

struct ma_s {
	s32 frame[MOVING_AVERAGE_FRAMES];
	s32 length;
	s32 count;
	s32 pos;
	s32 frame_rate_numer;
	s32 frame_rate_denom;
};

/* structure for command line options and testbench variables */
struct testbench_s {
	char *input;
	char *output;
	s32 first_pic;
	s32 last_pic;
	s32 width;
	s32 height;
	s32 lum_width_src;
	s32 lum_height_src;
	s32 hor_offset_src;
	s32 ver_offset_src;
	s32 output_rate_numer;
	s32 output_rate_denom;
	s32 input_rate_numer;
	s32 input_rate_denom;
	s32 ref_frame_amount;

	s32 input_format;
	s32 rotation;
	s32 color_conversion;
	s32 video_stab;

	s32 bit_per_second;
	s32 pic_rc;
	s32 pic_skip;
	s32 gop_length;
	s32 qp_hdr;
	s32 qp_min;
	s32 qp_max;
	s32 intra_qp_delta;
	s32 fixed_intra_qp;

	s32 intra_pic_rate;
	s32 dct_partitions;	/* dct data partitions 0=1, 1=2, 2=4, 3=8 */
	s32 error_resilient;
	s32 ipol_filter;
	s32 quarter_pixel_mv;
	s32 split_mv;
	s32 filter_type;
	s32 filter_level;
	s32 filter_sharpness;
	s32 cir_start;
	s32 cir_interval;
	s32 intra_area_enable;
	s32 intra_area_left;
	s32 intra_area_top;
	s32 intra_area_right;
	s32 intra_area_bottom;
	s32 roi1_area_enable;
	s32 roi2_area_enable;
	s32 roi1_area_top;
	s32 roi1_area_left;
	s32 roi1_area_bottom;
	s32 roi1_area_right;
	s32 roi2_area_top;
	s32 roi2_area_left;
	s32 roi2_area_bottom;
	s32 roi2_area_right;
	s32 roi1_delta_qp;
	s32 roi2_delta_qp;

	s32 print_psnr;
	s32 mv_output;
	s32 test_id;
	s32 droppable;

	s32 intra16_favor;
	s32 intra_penalty;
	s32 trace_recon;

	/* SW/HW shared memories for input/output buffers */
	struct vpumem_linear picture_mem;
	struct vpumem_linear picture_stab_mem;
	struct vpumem_linear outbuf_mem;

	off_t file_size;

	struct _vp8_enc_rate_ctrl rc;
	struct _vp8_enc_out enc_out;

	u32 stream_size;/* size of output stream in bytes */
	u32 bitrate;	/* calculate average bitrate of encoded frames */
	struct ma_s ma;	/* calculate moving average of bitrate */
	u32 psnr_sum;	/* calculate average PSNR over encoded frames */
	u32 psnr_cnt;

	s32 frame_cnt;		/* frame counter of input file */
	u32 frame_cnt_total;	/* frame counter of all frames */
};

/*----------------------------------------------------------------------------
    4. _encoder API function prototypes
-----------------------------------------------------------------------------*/

/* _version information */
struct _vp8_enc_api_version _vp8_enc_get_api_version(void);
struct _vp8_enc_build _vp8_enc_get_build(void);

/* _initialization & release */
enum VP8_ENC_RET _vp8_enc_init(const struct _vp8_enc_config *p_enc_config,
			_vp8_enc_inst*inst_addr);
enum VP8_ENC_RET _vp8_enc_release(_vp8_enc_inst inst);

/* _encoder configuration before stream generation */
enum VP8_ENC_RET _vp8_enc_set_coding_ctrl(_vp8_enc_inst inst,
				    const struct _vp8_enc_coding_ctrl *
				    p_coding_params);
enum VP8_ENC_RET _vp8_enc_get_coding_ctrl(_vp8_enc_inst inst,
	struct _vp8_enc_coding_ctrl *p_coding_params);

/* _encoder configuration before and during stream generation */
enum VP8_ENC_RET _vp8_enc_set_rate_ctrl(_vp8_enc_inst inst,
	const struct _vp8_enc_rate_ctrl *p_rate_ctrl);
enum VP8_ENC_RET _vp8_enc_get_rate_ctrl(_vp8_enc_inst inst,
				  struct _vp8_enc_rate_ctrl *p_rate_ctrl);

enum VP8_ENC_RET _vp8_enc_set_pre_processing(_vp8_enc_inst inst,
	const struct _vp8_enc_pre_processing_cfg *p_pre_proc_cfg);
enum VP8_ENC_RET _vp8_enc_get_pre_processing(_vp8_enc_inst inst,
	struct _vp8_enc_pre_processing_cfg *p_pre_proc_cfg);

/* _stream generation */

/* VP8_enc_strm_encode encodes one video frame.
 */
enum VP8_ENC_RET _vp8_enc_strm_encode(_vp8_enc_inst inst,
	const struct _vp8_enc_in *p_enc_in, struct _vp8_enc_out *p_enc_out,
	struct testbench_s *cml);

/* rockchip internal encoder testing */
enum VP8_ENC_RET _vp8_enc_set_test_id(_vp8_enc_inst inst, u32 test_id);

/*----------------------------------------------------------------------------
    5. _encoder API tracing callback function
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
	4. _local function prototypes
-----------------------------------------------------------------------------*/
/*static int _alloc_res(testbench_s *tb, VP8_enc_inst enc);*/
/*static void _free_res(testbench_s *tb, VP8_enc_inst enc);*/
void _vp8_enc_trace(const char *msg);

int _open_encoder(struct testbench_s *tb, _vp8_enc_inst *encoder);
s32 _encode(_vp8_enc_inst inst, struct testbench_s *tb);
void _close_encoder(_vp8_enc_inst encoder);

int _parameter(struct testbench_s *tb);
s32 _next_pic(s32 input_rate_numer, s32 input_rate_denom,
	s32 output_rate_numer, s32 output_rate_denom, s32 frame_cnt,
	s32 first_pic);
int _read_pic(struct testbench_s *cml, u8 *image, s32 size, s32 nro);
/* int _change_input(s32 argc, char **argv, char **name, option_s *option);*/
void _ivf_header(struct testbench_s *tb, u8 *out);
void _ivf_frame(struct testbench_s *tb, u8 *out);

u32 _get_resolution(char *filename, s32 *p_width, s32 *p_height);
void _print_title(struct testbench_s *cml);
void _print_frame(struct testbench_s *cml, _vp8_enc_inst encoder,
	u32 frame_number, enum VP8_ENC_RET ret);
void _print_error_value(const char *error_desc, u32 ret_val);
u32 _print_psnr(u8 *a, u8 *b, s32 scanline, s32 wdh, s32 hgt, s32 rotation);

void _ma_add_frame(struct ma_s *ma, s32 frame_size_bits);
s32 _ma(struct ma_s *ma);

#endif /*__VP8ENCAPI_H__*/
