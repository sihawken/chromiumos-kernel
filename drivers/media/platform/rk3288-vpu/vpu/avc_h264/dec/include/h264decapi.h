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
--  Description : API of H.264 Decoder
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

#ifndef __H264DECAPI_H__
#define __H264DECAPI_H__

#include "basetype.h"
#include "decapicommon.h"
#include "h264hwd_dpb.h"
#include "h264hwd_container.h"
#include "dwl.h"
#include "../../../common/include/vpu_mem.h"

/*----------------------------------------------------------------------------
    API type definitions
-----------------------------------------------------------------------------*/

/* Return values */
enum H264_dec_ret {
	H264DEC_OK = 0,
	H264DEC_STRM_PROCESSED = 1,
	H264DEC_PIC_RDY = 2,
	H264DEC_PIC_DECODED = 3,
	H264DEC_HDRS_RDY = 4,
	H264DEC_ADVANCED_TOOLS = 5,
	H264DEC_PENDING_FLUSH = 6,
	H264DEC_NONREF_PIC_SKIPPED = 7,	/* Skipped non-reference picture */

	H264DEC_PARAM_ERROR = -1,
	H264DEC_STRM_ERROR = -2,
	H264DEC_NOT_INITIALIZED = -3,
	H264DEC_MEMFAIL = -4,
	H264DEC_INITFAIL = -5,
	H264DEC_HDRS_NOT_RDY = -6,
	H264DEC_STREAM_NOT_SUPPORTED = -8,
	H264DEC_SIZE_TOO_LARGE = -9,

	H264DEC_HW_RESERVED = -254,
	H264DEC_HW_TIMEOUT = -255,
	H264DEC_HW_BUS_ERROR = -256,
	H264DEC_SYSTEM_ERROR = -257,
	H264DEC_DWL_ERROR = -258,

	H264DEC_EVALUATION_LIMIT_EXCEEDED = -999,
	H264DEC_FORMAT_NOT_SUPPORTED = -1000,
	H264DEC_NUMSLICE_ERROR = -384
};

/* decoder  output picture format */
enum H264_dec_out_format {
	H264DEC_SEMIPLANAR_YUV420 = 0x020001,
	H264DEC_TILED_YUV420 = 0x020002,
	H264DEC_YUV400 = 0x080000
};

/* decoder  output picture format */
enum pp_out_format {
	SCALE_PP = 0,
	ROTATE_PP = 2,
	CROPPING_PP = 4,
	DEINTELACE_PP = 8,
	DITHER_PP = 0X10,
	ALPHA_BLENDING_PP = 0X20,
	COLOR_CONVERSION_PP = 0X30,
};

/* Input structure */
struct H264_dec_input {
	u8 *p_stream;		/* _pointer to the input */
	u32 stream_bus_address;	/* DMA bus address of the input stream */
	u32 data_len;		/* _number of bytes to be decoded         */
	u32 pic_id;		/* _identifier for the picture to be decoded */
	u32 skip_non_reference;	/* _flag to enable decoder skip non-reference
				 * frames to reduce processor load */
	u32 _time_low;
	u32 _time_high;
	u32 start_offset;
};

/* Output structure */
struct H264_dec_output {
	u32 data_left;		/* how many bytes left undecoded */
};

/* cropping info */
struct H264_crop_params {
	u32 cropping_flag;
	u32 crop_left_offset;
	u32 crop_out_width;
	u32 crop_top_offset;
	u32 crop_out_height;
};

/* Output structure for H264DecNextPicture */
struct H264_dec_picture {
	/* pixels width of the picture as stored in memory */
	u32 pic_width;
	/* pixel height of the picture as stored in memory */
	u32 pic_height;
	/* cropping parameters */
	struct H264_crop_params crop_params;
	/* pointer to the picture */
	u8 *p_output_picture;
	/* DMA bus address of the output picture buffer */
	u32 output_picture_bus_address;
	/* _identifier of the picture to be displayed */
	u32 pic_id;
	/* _indicates if picture is an IDR picture */
	u32 is_idr_picture;
	/* _number of concealed MB's in the picture  */
	u32 nbr_of_err_mbs;
	/* non-zero for interlaced picture */
	u32 interlaced;
	/* non-zero if interlaced and only one field present */
	/*u32 field_picture;*/
	/* if only one field, non-zero signals TOP field otherwise BOTTOM */
	/*u32 top_field;*/
	/*u32 view_id;*/
	u32 _time_low;
	u32 _time_high;
	struct vpumem_linear lineardata;
};

/* stream info filled by H264DecGetInfo */
struct H264_dec_info {
	/* decoded picture width in pixels */
	u32 pic_width;
	/* decoded picture height in pixels */
	u32 pic_height;
	/* samples' video range */
	u32 video_range;
	u32 matrix_coefficients;
	/* display cropping information */
	struct H264_crop_params crop_params;
	/* format of the output picture */
	enum H264_dec_out_format output_format;
	/* sample aspect ratio */
	u32 sar_width;
	/* sample aspect ratio */
	u32 sar_height;
	/* is sequence monochrome */
	u32 mono_chrome;
	/* is sequence interlaced */
	u32 interlaced_sequence;
	/* number of picture buffers allocated&used by decoder */
	u32 pic_buff_size;
	/* number of picture buffers needed in decoder+postprocessor
	   multibuffer mode */
	/*u32 multi_buff_pp_size; */
};

/*----------------------------------------------------------------------------
    Prototypes of Decoder API functions
-----------------------------------------------------------------------------*/

enum H264_dec_ret H264_dec_init(struct dec_container_t *_h264deccont,
			   u32 use_video_freeze_concealment);

void H264_dec_release(struct dec_container_t *p_dec_cont);

enum H264_dec_ret H264_dec_decode(struct dec_container_t *p_dec_cont,
	const struct H264_dec_input *p_input,
	struct H264_dec_output *p_output);

void H264_dec_reset(struct dec_container_t *p_dec_cont);

enum H264_dec_ret H264_dec_next_picture(struct dec_container_t *p_dec_cont,
	struct H264_dec_picture *p_output);

enum H264_dec_ret H264_dec_get_info(struct dec_container_t *p_dec_cont,
	struct H264_dec_info *p_dec_info);

void *h264bsd_allocate_dpb_image(struct storage_t *p_storage,
	struct dpb_storage_t *dpb);

u32 h264bsd_check_gaps_in_frame_num(struct storage_t *p_storage,
	struct dpb_storage_t *dpb, u32 frame_num, u32 is_ref_pic,
	u32 gaps_allowed);

/*----------------------------------------------------------------------------
-    Prototype of the API trace funtion. Traces all API entries and returns.
-    This must be implemented by the application using the decoder API!
-    Argument:
-        string - trace message, a null terminated string
-----------------------------------------------------------------------------*/
void H264_dec_trace(char *string);

struct _disp_linear_mem *_get_dispbuff(void);

void _dispbuff_free(void);

void _dispbuff_malloc(u32 width, u32 height);

#endif				/* __H264DECAPI_H__ */
