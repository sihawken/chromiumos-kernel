/*****************************************************************************
	File:
		vpu_global.h
	Description:
		Global struct definition in VPU module
	Author:
		Jian Huan
		2010-11-23 21:48:40
 *****************************************************************************/
#ifndef _VPU_GLOBAL_
#define _VPU_GLOBAL_

#include <linux/types.h>

#include "vpu_macro.h"
#include "include/vpu_mem.h"

/*#define VPU_DRV_DEBUG*/
#define VPU_DRV_WARNING
#define VPU_DRV_INFO
#define VPU_DRV_PRINT
#define VPU_DRV_ERROR

#ifdef VPU_DRV_DEBUG
#define VPU_DRV_DBG(fmt, args...) \
	pr_debug("%s:%d: " fmt, __func__, __LINE__, ## args)
#else
#define VPU_DRV_DBG(fmt, args...)
#endif

#ifdef VPU_DRV_ERROR
#define VPU_DRV_ERR(fmt, args...) \
	pr_err("ERROR, %s:%d: " fmt, __func__, __LINE__, ## args)
#else
#define VPU_DRV_ERR(fmt, args...)
#endif

#ifdef VPU_DRV_WARNING
#define VPU_DRV_WRN(fmt, args...) \
	pr_warn("WARNING, %s:%d: " fmt, __func__, __LINE__, ## args)
#else
#define VPU_DRV_WRN(fmt, args...)
#endif

#ifdef VPU_DRV_INFO
#define VPU_DRV_INF(fmt, args...) \
	pr_info("%s:%d: " fmt, __func__, __LINE__, ## args)
#else
#define VPU_DRV_INF(fmt, args...)
#endif

#ifdef VPU_DRV_PRINT
#define VPU_DRV_PRT(level, fmt, args...)				\
	do {							\
		if (0 >= level)				\
			pr_info("%s:%d: " fmt,	                \
				__func__, __LINE__, ##args);	\
	} while (0)
#else
#define VPU_DRV_PRT(level, fmt, args...)
#endif

struct TIME_STAMP {
	RK_U32 time_low;
	RK_U32 time_high;
};

struct VPU_BITSTREAM {
	RK_U32 _start_code;
	RK_U32 _slice_length;
	struct TIME_STAMP _slice_time;
	RK_U32 _slice_type;
	RK_U32 _slice_num;
	RK_U32 _res[2];
};		/*completely same as RK28 */

struct VPU_POSTPROCESSING {
	RK_U32 _input_addr[2];
	RK_U32 _output_addr[2];
	RK_U32 _input_width;
	RK_U32 _input_height;
	RK_U32 _output_width;
	RK_U32 _output_height;
	RK_U32 _color_type;
	RK_U32 _scale_en;
	RK_U32 _rotate_en;
	RK_U32 _dither_en;
	RK_U32 _deblk_en;
	RK_U32 _deinterlace_en;
	RK_U32 _res[5];
};

struct VPU_FRAME {
	RK_U32 _frame_bus_addr[2];/*0: Y address; 1: UV address; */
	RK_U32 _frame_width;/* 16-align */
	RK_U32 _frame_height;/* 16-align */
	RK_U32 _output_width;/* non-align */
	RK_U32 _output_height;/* non-align */
	RK_U32 display_width;
	RK_U32 display_height;
	RK_U32 _coding_type;
	/* frame;top_field_first;bot_field_first */
	RK_U32 _frame_type;
	RK_U32 _color_type;
	RK_U32 _decode_frm_num;
	struct TIME_STAMP show_time;
	/* error info for this frame, use for debug */
	RK_U32 _error_info;
	RK_U32 employ_cnt;
	struct vpumem_linear vpumem;
	struct VPU_FRAME *next_frame;
	RK_U32 _res[4];
};

enum VPU_API_CMD {
	VPU_API_ENC_SETCFG,
	VPU_API_ENC_GETCFG,
	VPU_API_ENC_SETFORMAT,
	VPU_API_ENC_SETIDRFRAME,
	VPU_API_ENABLE_DEINTERLACE,
	VPU_API_SET_VPUMEM_CONTEXT,
	VPU_API_USE_PRESENT_TIME_ORDER,
	VPU_API_DEC_PARSE_HDR
};

enum VPU_WORK_DONE_TYPE {
	VPU_WORK_DONE_TYPE_FRM_OUT,
	VPU_WORK_DONE_TYPE_PIC_OUT,
	VPU_WORK_DONE_TYPE_INPUT_EX,
	VPU_WORK_DONE_TYPE_HDR_RDY,
	VPU_WORK_DONE_TYPE_STRM_OUT
};

enum VPU_WORK_TYPE {
	VIDEO_WORK_TYPE_INVAL = -1,

	VIDEO_WORK_TYPE_H264_DEC,
	VIDEO_WORK_TYPE_VP8_DEC,

	VIDEO_WORK_TYPE_H264_ENC = 20,
	VIDEO_WORK_TYPE_VP8_ENC
};

enum RK_VIDEO_IO_TYPE {
	RK_VIDEO_IO_TYPE_VIRT,
	RK_VIDEO_IO_TYPE_PHYS,
	RK_VIDEO_IO_TYPE_TRAN,
};

struct rk_video_io {
	union {
		RK_U32 phy_addr;
		RK_U8 *strm;
	} cookie;

	void *priv_trans;

	RK_U32 len;
	RK_U32 time_id;
};

struct vpu_init_work_param_decoder {
	void *priv;
	struct rk_vcodec_ctx *vpu_ctx;	/* out */
};

/** prototype for init_work  */
struct vpu_init_work_param_encoder {
	struct vpu_enc_param *enc_parms;
	RK_U8 *a_out_buffer;
	RK_U32 *a_output_length;
	void *priv;
	struct rk_vcodec_ctx *vpu_ctx;	/* out */
};

/** prototype for operation send_cmd */
struct vpu_api_dec_parse_hdr_in {
	RK_U8 *hdr;
	RK_U32 len;
};

struct vpu_api_dec_parse_hdr_out {
	int width;
	int height;
	int dpb_size;
};

/** prototype for operation work_done */
struct vpu_work_done_pic_out {
	struct VPU_FRAME *frm;
	void *priv;
};

struct vpu_work_done_input_ex {
	void *priv;
};

struct vpu_work_done_strm_out {
	RK_U8 *strm;
	RK_U32 len;
	bool key_frame;
	void *priv;
};

/** prototype for operation send_work */
struct vpu_work_decode {
	struct rk_video_io input;
	void *priv_in;
};

struct vpu_work_encode {
	struct rk_video_io planes[3];
	enum RK_VIDEO_IO_TYPE type;
	void *priv_in;
};

struct rk_vcodec_ctx;

struct rk_vdec_ops {
	RK_S32(*init) (struct rk_vcodec_ctx *ctx);
	RK_S32(*dec_oneframe) (struct rk_vcodec_ctx *ctx,
			       RK_U8 *output_buffer,
			       RK_U32 *output_len, RK_U8 *input_buffer,
			       RK_U32 *input_len, RK_S64 * timestamp);
	RK_S32(*flush_oneframe) (struct rk_vcodec_ctx *ctx,
				 RK_U8 *output_buffer, RK_U32 *output_len);
	RK_S32(*deinit) (struct rk_vcodec_ctx *ctx);
	RK_S32(*reset) (struct rk_vcodec_ctx *ctx);
	RK_S32(*perform) (struct rk_vcodec_ctx *ctx, RK_S32 cmd,
			  void *data_in, void *data_out);
};

struct rk_venc_ops {
	RK_S32(*init) (struct rk_vcodec_ctx *ctx,
		       struct vpu_enc_param *enc_parms, RK_U8 *a_out_buffer,
		       RK_U32 *a_output_length);
	RK_S32(*enc_oneframe) (struct rk_vcodec_ctx *ctx, RK_U8 *a_out_buffer,
			       RK_U32 *a_output_length, RK_U32 in_y_addr,
			       RK_U32 in_uv_addr, RK_U32 in_v_addr,
			       RK_U32 *a_out_time_stamp, bool *a_sync_flag);
	RK_S32(*deinit) (struct rk_vcodec_ctx *ctx);
	RK_S32(*perform) (struct rk_vcodec_ctx *ctx, RK_S32 cmd,
			  void *data_in, void *data_out);
};

struct rk_vcodec_ctx {
	struct rk_vdec_ops *dec_ops;
	struct rk_venc_ops *enc_ops;
	struct workqueue_struct *vpu_wq;
	enum VPU_WORK_TYPE type;
	atomic_t work_cnt;
	wait_queue_head_t wait;
	RK_S32(*work_done)(enum VPU_WORK_DONE_TYPE done_type, void *output);
	void *priv;
};

struct vpu_ops {
	/** @work_done callback when the work complete */
	RK_S32(*init) (enum VPU_WORK_TYPE work_type,
		       RK_S32(*work_done) (enum VPU_WORK_DONE_TYPE done_type,
					    void *output),
		       void *param);

	/** @param_in @param_out prototype can be looked up according to
	 *    @cmd */
	RK_S32(*send_cmd) (struct rk_vcodec_ctx *ctx, enum VPU_API_CMD cmd,
			   void *param_in, void *param_out);

	/** @param prototype can be looked up according to @type
	 */
	RK_S32(*send_work) (struct rk_vcodec_ctx *ctx, void *param);

	RK_S32(*finish_work) (struct rk_vcodec_ctx *ctx);

	RK_S32(*deinit) (struct rk_vcodec_ctx *ctx);
};

struct vpu_ops *rk_vpu_get_ops(void);

#endif /*_VPU_GLOBAL_*/
