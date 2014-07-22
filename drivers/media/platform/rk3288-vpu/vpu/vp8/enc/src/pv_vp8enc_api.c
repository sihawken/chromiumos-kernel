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
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include <linux/slab.h>

/* For SW/HW shared memory allocation */
#include "../include/ewl.h"

/* For accessing the EWL instance inside the enc->encoder */
/*#include "vp8instance.h"*/

/* For compiler flags, test data, debug and tracing */
#include "../include/enccommon.h"

/* For Rockchip VP8 enc->encoder */
#include "../include/vp8encapi.h"

#include "../include/pv_vp8enc_api.h"

/*----------------------------------------------------------------------------
 2. External compiler flags
------------------------------------------------------------------------------

NO_OUTPUT_WRITE:	Output stream is not written to file.
			This should be used
			when running performance simulations.
NO_INPUT_READ:		Input frames are not read from file.
			This should be used
			when running performance simulations.
PSNR:			Enable PSNR calculation with --psnr option,
			only works with system model

------------------------------------------------------------------------------
 3. Module defines
-----------------------------------------------------------------------------*/

#define VP8ERR_OUTPUT stdout

/* Value for parameter to use API default */
#define DEFAULT			-100

/* Intermediate Video File Format */
#define IVF_HDR_BYTES		32
#define IVF_FRM_BYTES		12

/*----------------------------------------------------------------------------
    4. Local function prototypes
-----------------------------------------------------------------------------*/

static int _alloc_res(struct testbench_s *cml, _vp8_enc_inst enc);
static void _free_res(struct testbench_s *cml, _vp8_enc_inst enc);

static int pv_rkvp8encoder_init(struct rk_vcodec_ctx *ctx,
				struct vpu_enc_param *enc_parms,
				uint8_t *a_out_buffer,
				uint32_t *a_output_length)
{
	struct rk_vp8_encoder *enc = ctx_to_codec(ctx, struct rk_vp8_encoder);
	s32 ret;
	struct testbench_s *cml = &enc->cmdl;

	/*VPU_DRV_PRT(0, "pv_rkvp8encoder_init");*/

	/* _parse command line parameters */
	if (_parameter(cml) != 0) {
		VPU_DRV_PRT(0, "_input parameter error\n");
		return -1;
	}
	cml->lum_width_src = enc_parms->width;
	cml->lum_height_src = enc_parms->height;
	cml->width = enc_parms->width;
	cml->height = enc_parms->height;
	cml->bit_per_second = enc_parms->bit_per_second;
	cml->output_rate_numer = enc_parms->frmrate_numer;
	cml->output_rate_denom = enc_parms->frmrate_denom;
	cml->input_rate_numer = enc_parms->frmrate_numer;
	cml->input_rate_denom = enc_parms->frmrate_denom;
	cml->input_format = enc_parms->input_format;
	cml->pic_rc = enc_parms->pic_rc;
	cml->qp_max = enc_parms->qp_max;
	cml->qp_min = enc_parms->qp_min;

	/* _encoder initialization */
	ret = _open_encoder(cml, &enc->encoder);
	if (ret != 0)
		return -ret;/* return positive value for test scripts */

	/* _set the test ID for internal testing,
	 * the SW must be compiled with testing flags */
	_vp8_enc_set_test_id(enc->encoder, cml->test_id);

	/* _allocate input and output buffers */
	if (_alloc_res(cml, enc->encoder) != 0) {
		VPU_DRV_PRT(0, "failed to allocate the external resources!\n");
		_free_res(cml, enc->encoder);
		_close_encoder(enc->encoder);
		return -VP8ENC_MEMORY_ERROR;
	}

	enc->enc_in.p_out_buf = cml->outbuf_mem.vir_addr;
	enc->enc_in.bus_out_buf = cml->outbuf_mem.phy_addr;
	enc->enc_in.out_buf_size = cml->outbuf_mem.size;

	_ivf_header(cml, a_out_buffer);
	cml->stream_size = IVF_HDR_BYTES;
	_print_title(cml);

	/* first frame is always intra with zero time increment */
	enc->enc_in.coding_type = VP8ENC_INTRA_FRAME;
	enc->enc_in.time_increment = 0;
	enc->enc_in.bus_luma_stab = cml->picture_stab_mem.phy_addr;

	*a_output_length = cml->stream_size;

	return 0;
}

static int pv_rkvp8encoder_oneframe(struct rk_vcodec_ctx *ctx,
				    uint8_t *a_out_buffer,
				    uint32_t *a_output_length,
				    RK_U32 in_y_addr, RK_U32 in_uv_addr,
				    RK_U32 in_v_addr,
				    uint32_t *a_out_time_stamp,
				    bool *a_sync_flag)
{
	struct rk_vp8_encoder *enc = ctx_to_codec(ctx, struct rk_vp8_encoder);
	enum VP8_ENC_RET ret;
	struct testbench_s *cml = &enc->cmdl;

	cml->ma.pos = 0;
	cml->ma.count = 0;
	cml->ma.frame_rate_numer = cml->output_rate_numer;
	cml->ma.frame_rate_denom = cml->output_rate_denom;
	if (cml->output_rate_denom) {
		s32 tmp = MIN(cml->output_rate_numer / cml->output_rate_denom,
			      MOVING_AVERAGE_FRAMES);
		cml->ma.length = MAX(1, tmp);
	} else {
		cml->ma.length = MOVING_AVERAGE_FRAMES;
	}

	enc->enc_in.p_out_buf = cml->outbuf_mem.vir_addr;
	enc->enc_in.bus_out_buf = cml->outbuf_mem.phy_addr;
	enc->enc_in.out_buf_size = cml->outbuf_mem.size;

	/* _source _image _size */
	if (cml->input_format <= 1)
		enc->src_img_size = cml->lum_width_src * cml->lum_height_src +
		    2 * (((cml->lum_width_src + 1) >> 1) *
			 ((cml->lum_height_src + 1) >> 1));
	else if ((cml->input_format <= 9) || (cml->input_format == 14))
		/* 422 YUV or 16-bit RGB */
		enc->src_img_size =
		    cml->lum_width_src * cml->lum_height_src * 2;
	else
		/* 32-bit RGB */
		enc->src_img_size =
		    cml->lum_width_src * cml->lum_height_src * 4;

	/*cml->stream_size = 0;*/

	_vp8_enc_get_rate_ctrl(enc->encoder, &cml->rc);

	/* setup enc->encoder input */
	enc->enc_in.bus_luma = in_y_addr;
	enc->enc_in.bus_chroma_u = in_uv_addr;
	enc->enc_in.bus_chroma_v = in_v_addr;

	/* main encoding loop */
	/* select frame type */
	if ((cml->intra_pic_rate != 0) &&
	    (enc->intra_period_cnt >= cml->intra_pic_rate))
		enc->enc_in.coding_type = VP8ENC_INTRA_FRAME;
	else
		enc->enc_in.coding_type = VP8ENC_PREDICTED_FRAME;

	if (enc->enc_in.coding_type == VP8ENC_INTRA_FRAME)
		enc->intra_period_cnt = 0;

	/* this applies for PREDICTED frames only. by default always predict
	 * from the previous frame only. */
	enc->enc_in.ipf = VP8ENC_REFERENCE_AND_REFRESH;
	enc->enc_in.grf = VP8ENC_REFERENCE;
	enc->enc_in.arf = VP8ENC_REFERENCE;

	/* force odd frames to be coded as droppable. */
	if (cml->droppable && cml->frame_cnt & 1) {
		enc->enc_in.coding_type = VP8ENC_PREDICTED_FRAME;
		enc->enc_in.ipf = VP8ENC_REFERENCE;
		enc->enc_in.grf = VP8ENC_REFERENCE;
		enc->enc_in.arf = VP8ENC_REFERENCE;
	}
	/*_set_frame_internal_test(enc->encoder, cml);*/
	vpu_mem_invalidate(&cml->outbuf_mem);

	/* _encode one frame */
	ret = _vp8_enc_strm_encode(enc->encoder,
				   &enc->enc_in,
				   &cml->enc_out,
				   cml);

	_vp8_enc_get_rate_ctrl(enc->encoder, &cml->rc);

	if (cml->enc_out.frame_size)
		cml->stream_size += (IVF_FRM_BYTES + cml->enc_out.frame_size);
	_ma_add_frame(&cml->ma, cml->enc_out.frame_size * 8);

	switch (ret) {
	case VP8ENC_FRAME_READY:
		_print_frame(cml, enc->encoder, enc->next, ret);
		if (cml->enc_out.coding_type == VP8ENC_INTRA_FRAME)
			*a_sync_flag = 1;
		else
			*a_sync_flag = 0;
		/* write stream to file in IVF format, max 3 partitions
		   supported */
		/*if (cml->enc_out.frame_size) _ivf_frame(cml,a_out_buffer);
		   a_out_buffer += IVF_FRM_BYTES;
		   *a_output_length = IVF_FRM_BYTES; */
		vpu_mem_invalidate(&cml->outbuf_mem);
		*a_output_length = 0;
		memcpy(a_out_buffer, cml->enc_out.p_out_buf[0],
		       cml->enc_out.stream_size[0]);
		a_out_buffer += cml->enc_out.stream_size[0];
		*a_output_length += cml->enc_out.stream_size[0];
		memcpy(a_out_buffer, cml->enc_out.p_out_buf[1],
		       cml->enc_out.stream_size[1]);
		a_out_buffer += cml->enc_out.stream_size[1];
		*a_output_length += cml->enc_out.stream_size[1];
		memcpy(a_out_buffer, cml->enc_out.p_out_buf[2],
		       cml->enc_out.stream_size[2]);
		a_out_buffer += cml->enc_out.stream_size[2];
		*a_output_length += cml->enc_out.stream_size[2];

		VPU_DRV_PRT(0, "stream_size=%d, %d, %d",
			    cml->enc_out.stream_size[0],
			    cml->enc_out.stream_size[1],
			    cml->enc_out.stream_size[2]);
		/*_write_strm(fout, cml->enc_out.p_out_buf[0],
		  cml->enc_out.stream_size[0], 0);*/
		/*_write_strm(fout, cml->enc_out.p_out_buf[1],
		  cml->enc_out.stream_size[1], 0);*/
		/*_write_strm(fout, cml->enc_out.p_out_buf[2],
		  cml->enc_out.stream_size[2], 0);*/

		/*_write_motion_vectors(fmv, cml->enc_out.motion_vectors,
		  cml->frame_cnt,*/
		/* cml->width, cml->height);*/
		break;

	case VP8ENC_OUTPUT_BUFFER_OVERFLOW:
		_print_frame(cml, enc->encoder, enc->next, ret);
		break;

	default:
		_print_error_value("VP8_enc_strm_encode() failed.", ret);
		_print_frame(cml, enc->encoder, enc->next, ret);
		/* _for debugging, can be removed */
		/*_ivf_frame(cml, fout);
		   _write_strm(fout, cml->enc_out.p_out_buf[0],
		   cml->enc_out.stream_size[0], 0);
		   _write_strm(fout, cml->enc_out.p_out_buf[1],
		   cml->enc_out.stream_size[1], 0);
		   _write_strm(fout, cml->enc_out.p_out_buf[2],
		   cml->enc_out.stream_size[2], 0); */
		/* _we try to continue encoding the enc->next frame */
		break;
	}

	enc->enc_in.time_increment = cml->output_rate_denom;

	cml->frame_cnt++;
	cml->frame_cnt_total++;

	if (cml->enc_out.coding_type != VP8ENC_NOTCODED_FRAME) {
		enc->intra_period_cnt++;
		enc->coded_frame_cnt++;
	}
	/* end of main encoding loop */

	return ret;
}

static int pv_rkvp8encoder_deinit(struct rk_vcodec_ctx *ctx)
{
	struct rk_vp8_encoder *enc = ctx_to_codec(ctx, struct rk_vp8_encoder);
	u8 out[64];
	struct testbench_s *cml = &enc->cmdl;

	/* _print information about encoded frames */
	VPU_DRV_PRT(0, "\n_bitrate target %d bps, actual %d bps (%d%%).\n",
		    cml->rc.bit_per_second, cml->bitrate,
		    (cml->rc.bit_per_second) ? cml->bitrate * 100 /
		    cml->rc.bit_per_second : 0);
	VPU_DRV_PRT(0, "total of %u frm processed, %d frm encoded, %d bytes\n",
		    cml->frame_cnt_total,
		    enc->coded_frame_cnt,
		    cml->stream_size);

	if (cml->psnr_cnt)
		VPU_DRV_PRT(0, "_average PSNR %d.%02d\n",
			    (cml->psnr_sum / cml->psnr_cnt) / 100,
			    (cml->psnr_sum / cml->psnr_cnt) % 100);

	/* rewrite ivf header with correct frame count */
	_ivf_header(cml, out);

	_free_res(cml, enc->encoder);

	_close_encoder(enc->encoder);

	return 0;
}

void V_p8enc_setintra_period_cnt(struct rk_vcodec_ctx *ctx)
{
	struct rk_vp8_encoder *enc = ctx_to_codec(ctx, struct rk_vp8_encoder);
	enc->intra_period_cnt = enc->cmdl.intra_pic_rate;

	return;
}

static int _vp8enc_set_input_format(struct rk_vcodec_ctx *ctx,
				    enum VP8_ENC_PICTURE_TYPE input_format)
{
	struct rk_vp8_encoder *enc = ctx_to_codec(ctx, struct rk_vp8_encoder);
	struct _vp8_enc_pre_processing_cfg pre_proc_cfg;
	enum VP8_ENC_RET ret;

	ret = _vp8_enc_get_pre_processing(enc->encoder, &pre_proc_cfg);
	if (ret != VP8ENC_OK) {
		_print_error_value("VP8_enc_get_pre_processing() failed.",
				   ret);
		return -1;
	}
	if (input_format != pre_proc_cfg.input_type)
		enc->intra_period_cnt = enc->cmdl.intra_pic_rate;
	pre_proc_cfg.input_type = (enum VP8_ENC_PICTURE_TYPE) input_format;
	ret = _vp8_enc_set_pre_processing(enc->encoder, &pre_proc_cfg);
	if (ret != VP8ENC_OK) {
		_print_error_value("VP8_enc_set_pre_processing() failed.",
				   ret);
		return -1;
	}

	return 0;
}

static void pv_rkvp8encoder_getconfig(struct rk_vcodec_ctx *ctx,
				      struct vpu_enc_param *enc_parms)
{
	struct rk_vp8_encoder *enc = ctx_to_codec(ctx, struct rk_vp8_encoder);

	enc_parms->width = enc->cmdl.lum_width_src;
	enc_parms->height = enc->cmdl.lum_height_src;
	enc_parms->bit_per_second = enc->cmdl.bit_per_second;
	enc_parms->frmrate_numer = enc->cmdl.output_rate_numer;
	enc_parms->frmrate_denom = enc->cmdl.output_rate_denom;
	enc_parms->mb_rc = 0;
	enc_parms->pic_rc = enc->cmdl.pic_rc;
	enc_parms->qp_max = enc->cmdl.qp_max;
	enc_parms->qp_min = enc->cmdl.qp_min;
	enc_parms->intra_pic_rate = enc->cmdl.intra_pic_rate;
	enc_parms->input_format = enc->cmdl.input_format;

	return;
}

static void pv_rkvp8encoder_setconfig(struct rk_vcodec_ctx *ctx,
				      struct vpu_enc_param *enc_parms)
{
	struct rk_vp8_encoder *enc = ctx_to_codec(ctx, struct rk_vp8_encoder);
	u32 testid = 0;
	struct testbench_s *cml = &enc->cmdl;

	_vp8_enc_get_rate_ctrl(enc->encoder, &enc->cmdl.rc);

	cml->bit_per_second = enc_parms->bit_per_second;
	cml->output_rate_numer = enc_parms->frmrate_numer;
	cml->output_rate_denom = enc_parms->frmrate_denom;
	cml->input_rate_numer = enc_parms->frmrate_numer;
	cml->input_rate_denom = enc_parms->frmrate_denom;
	cml->pic_rc = enc_parms->pic_rc;

	if (enc->cmdl.rc.bit_per_second != enc->cmdl.bit_per_second) {
		enc->cmdl.rc.bit_per_second = enc->cmdl.bit_per_second;
		testid = 1;
	}

	if (enc->cmdl.rc.picture_rc != enc->cmdl.pic_rc) {
		enc->cmdl.rc.picture_rc = enc->cmdl.pic_rc;
		testid = 1;
	}

	if (enc->cmdl.rc.out_rate_num != enc->cmdl.output_rate_numer) {
		enc->cmdl.rc.out_rate_num = enc->cmdl.output_rate_numer;
		testid = 1;
	}

	if (testid) {
		int ret;
		ret = _vp8_enc_set_rate_ctrl(enc->encoder, &enc->cmdl.rc);
		VPU_DRV_PRT(0, "w %d h %d bitrate %d ", enc_parms->width,
			    enc_parms->height, enc_parms->bit_per_second);
		VPU_DRV_PRT(0, "rc %d fps %d / %d", enc_parms->pic_rc,
			    enc_parms->frmrate_numer,
			    enc_parms->frmrate_denom);
		VPU_DRV_PRT(0, " qphdr %d qpmax %d qpmin %d ",
			    enc->cmdl.qp_hdr, enc->cmdl.qp_min,
			    enc->cmdl.qp_max);
		VPU_DRV_PRT(0, "intraqp %d ret %d fixintraqp %d testid %d",
			    enc->cmdl.intra_qp_delta, ret,
			    enc->cmdl.fixed_intra_qp, testid);
	}

	return;
}

static int32_t pv_rkvp8encoder_perform(struct rk_vcodec_ctx *ctx, int32_t cmd,
				       void *data_in, void *data_out)
{
	int32_t ret = 0;

	switch (cmd) {
	case VPU_API_ENC_SETCFG:
		{
			pv_rkvp8encoder_setconfig(ctx, data_in);
		}
		break;
	case VPU_API_ENC_GETCFG:
		{
			pv_rkvp8encoder_getconfig(ctx, data_out);
		}
		break;
	case VPU_API_ENC_SETFORMAT:
		ret = _vp8enc_set_input_format
			(ctx, *(enum VP8_ENC_PICTURE_TYPE *)data_in);
		break;
	default:
		VPU_DRV_ERR("unknown cmd %d\n", cmd);
		ret = -EINVAL;
	}

	return ret;
}

/*----------------------------------------------------------------------------
-
-    _alloc_res
-
-    allocation of the physical memories used by both SW and HW:
-    the input pictures and the output stream buffer.
-
-    NOTE! the implementation uses the EWL instance from the enc->encoder
-          for OS independence. _this is not recommended in final environment
-          because the enc->encoder will release the EWL instance in case of
-          error. instead, the memories should be allocated from the OS the
-          same way as inside EWL_malloc_linear().
-
-----------------------------------------------------------------------------*/
static int _alloc_res(struct testbench_s *cml, _vp8_enc_inst enc)
{
	s32 ret;
	u32 picture_size;
	u32 outbuf_size;

	if (cml->input_format <= 1)
		/* input picture in planar YUV 4:2:0 format */
		picture_size = ((cml->lum_width_src + 15) & (~15)) *
		    cml->lum_height_src * 3 / 2;
	else if ((cml->input_format <= 9) || (cml->input_format == 14))
		/* input picture in YUYV 4:2:2 or 16-bit RGB format */
		picture_size = ((cml->lum_width_src + 15) & (~15)) *
		    cml->lum_height_src * 2;
	else
		/* input picture in 32-bit RGB format */
		picture_size = ((cml->lum_width_src + 15) & (~15)) *
		    cml->lum_height_src * 4;

	VPU_DRV_PRT(0, "_input %dx%d encoding at %dx%d\n", cml->lum_width_src,
		    cml->lum_height_src, cml->width, cml->height);

	cml->picture_mem.vir_addr = NULL;
	cml->outbuf_mem.vir_addr = NULL;
	cml->picture_stab_mem.vir_addr = NULL;

	/* _here we use the EWL instance directly from the enc->encoder
	 * because it is the easiest way to allocate the linear memories */
	ret = vpu_malloc_linear(&cml->picture_mem, picture_size);
	if (ret != EWL_OK) {
		VPU_DRV_PRT(0, "_failed to allocate input picture!\n");
		cml->picture_mem.vir_addr = NULL;
		return 1;
	}

	if (cml->video_stab > 0) {
		ret = vpu_malloc_linear(&cml->picture_stab_mem, picture_size);
		if (ret != EWL_OK) {
			VPU_DRV_PRT(0, "failed to alloc stab input picture!\n");
			cml->picture_stab_mem.vir_addr = NULL;
			return 1;
		}
	}
	/*outbuf_size = 4 * cml->picture_mem.size < (1024 * 1024 * 8) ?*/
	/*4 * cml->picture_mem.size : (1024 * 1024 * 8);*/
	/*output buffer half of picture_mem, that is enough*/
	outbuf_size = cml->picture_mem.size / 2;

	ret = vpu_malloc_linear(&cml->outbuf_mem, outbuf_size);
	if (ret != EWL_OK) {
		VPU_DRV_PRT(0, "_failed to allocate output buffer!\n");
		cml->outbuf_mem.vir_addr = NULL;
		return 1;
	}

	VPU_DRV_PRT(0, "input buffer size:          %d bytes\n",
		    cml->picture_mem.size);
	VPU_DRV_PRT(0, "input buffer bus address:   0x%08x\n",
		    cml->picture_mem.phy_addr);
	VPU_DRV_PRT(0, "input buffer user address:  0x%08x\n",
		    (u32) cml->picture_mem.vir_addr);
	VPU_DRV_PRT(0, "output buffer size:         %d bytes\n",
		    cml->outbuf_mem.size);
	VPU_DRV_PRT(0, "output buffer bus address:  0x%08x\n",
		    cml->outbuf_mem.phy_addr);
	VPU_DRV_PRT(0, "output buffer user address: 0x%08x\n",
		    (u32) cml->outbuf_mem.vir_addr);

	return 0;
}

/*----------------------------------------------------------------------------
-
-    _free_res
-
-    release all resources allcoated byt _alloc_res()
-
-----------------------------------------------------------------------------*/
static void _free_res(struct testbench_s *cml, _vp8_enc_inst enc)
{
	if (cml->picture_mem.vir_addr != NULL)
		vpu_free_linear(&cml->picture_mem);
	if (cml->picture_stab_mem.vir_addr != NULL)
		vpu_free_linear(&cml->picture_stab_mem);
	if (cml->outbuf_mem.vir_addr != NULL)
		vpu_free_linear(&cml->outbuf_mem);
}

void _set_frame_internal_test(struct rk_vcodec_ctx *ctx, _vp8_enc_inst encoder,
			      struct testbench_s *cml)
{
	/*struct rk_vp8_encoder *enc =
	  ctx_to_codec(ctx, struct rk_vp8_encoder);*/
	/* set some values outside the product API for internal testing
	   purposes. */

#ifdef INTERNAL_TEST
	if (cml->intra16_favor)
		((struct vp8_instance_s *)encoder)->asic.regs.intra16_favor =
		    cml->intra16_favor;
	if (cml->intra_penalty)
		((struct vp8_instance_s *)encoder)->asic.regs.inter_favor =
		    cml->intra_penalty;
	if (cml->trace_recon)
		((struct vp8_instance_s *)encoder)->asic.trace_recon = 1;
#endif
}

/*----------------------------------------------------------------------------
-
-    _open_encoder
-        create and configure an enc->encoder instance.
-
-    params:
-        cml     - processed comand line options
-        p_enc    - place where to save the new enc->encoder instance
-    return:
-        0   - for success
-        -1  - error
-
-----------------------------------------------------------------------------*/
int _open_encoder(struct testbench_s *cml, _vp8_enc_inst *p_enc)
{
	enum VP8_ENC_RET ret;
	struct _vp8_enc_config cfg;
	struct _vp8_enc_coding_ctrl coding_cfg;
	struct _vp8_enc_rate_ctrl rc_cfg;
	struct _vp8_enc_pre_processing_cfg pre_proc_cfg;

	_vp8_enc_inst encoder;

	/* _default resolution, try parsing input file name */
	if (cml->lum_width_src == DEFAULT || cml->lum_height_src == DEFAULT) {
		if (_get_resolution(cml->input,
				    &cml->lum_width_src,
				    &cml->lum_height_src)) {
			/* no dimensions found in filename,
			   using default QCIF */
			cml->lum_width_src = 176;
			cml->lum_height_src = 144;
		}
	}

	/* input resolution == encoded resolution if not defined */
	if (cml->width == DEFAULT)
		cml->width = cml->lum_width_src;
	if (cml->height == DEFAULT)
		cml->height = cml->lum_height_src;

	/* output frame rate == input frame rate if not defined */
	if (cml->output_rate_numer == DEFAULT)
		cml->output_rate_numer = cml->input_rate_numer;
	if (cml->output_rate_denom == DEFAULT)
		cml->output_rate_denom = cml->input_rate_denom;

	if (cml->rotation) {
		cfg.width = cml->height;
		cfg.height = cml->width;
	} else {
		cfg.width = cml->width;
		cfg.height = cml->height;
	}

	cfg.frame_rate_denom = cml->output_rate_denom;
	cfg.frame_rate_num = cml->output_rate_numer;
	cfg.ref_frame_amount = cml->ref_frame_amount;

	VPU_DRV_PRT(0, "init config: size %dx%d   %d/%d fps  %d ref_frames\n",
		    cfg.width, cfg.height, cfg.frame_rate_num,
		    cfg.frame_rate_denom, cfg.ref_frame_amount);

	ret = _vp8_enc_init(&cfg, p_enc);
	if (ret != VP8ENC_OK) {
		_print_error_value("VP8_enc_init() failed.", ret);
		return ret;
	}

	encoder = *p_enc;

	/* encoder setup: rate control */
	ret = _vp8_enc_get_rate_ctrl(encoder, &rc_cfg);
	if (ret != VP8ENC_OK) {
		_print_error_value("VP8_enc_get_rate_ctrl() failed.", ret);
		_close_encoder(encoder);
		return -1;
	} else {
		VPU_DRV_PRT(0, "get rate control:");
		VPU_DRV_PRT(0, "qp=%2d [%2d..%2d] %8d bps, pic_rc=%d gop=%d\n",
			    rc_cfg.qp_hdr, rc_cfg.qp_min, rc_cfg.qp_max,
			    rc_cfg.bit_per_second, rc_cfg.picture_rc,
			    rc_cfg.bitrate_window);

		if (cml->pic_rc != DEFAULT)
			rc_cfg.picture_rc = cml->pic_rc;
		if (cml->pic_skip != DEFAULT)
			rc_cfg.picture_skip = cml->pic_skip;
		if (cml->qp_hdr != DEFAULT)
			rc_cfg.qp_hdr = cml->qp_hdr;
		if (cml->qp_min != DEFAULT)
			rc_cfg.qp_min = cml->qp_min;
		if (cml->qp_max != DEFAULT)
			rc_cfg.qp_max = cml->qp_max;
		if (cml->bit_per_second != DEFAULT)
			rc_cfg.bit_per_second = cml->bit_per_second;
		if (cml->gop_length != DEFAULT)
			rc_cfg.bitrate_window = cml->gop_length;
		if (cml->intra_qp_delta != DEFAULT)
			rc_cfg.intra_qp_delta = cml->intra_qp_delta;
		if (cml->fixed_intra_qp != DEFAULT)
			rc_cfg.fixed_intra_qp = cml->fixed_intra_qp;

		VPU_DRV_PRT(0, "set rate control:");
		VPU_DRV_PRT(0, "qp=%2d [%2d..%2d] %8d bps, pic_rc=%d gop=%d\n",
			    rc_cfg.qp_hdr, rc_cfg.qp_min, rc_cfg.qp_max,
			    rc_cfg.bit_per_second, rc_cfg.picture_rc,
			    rc_cfg.bitrate_window);

		ret = _vp8_enc_set_rate_ctrl(encoder, &rc_cfg);
		if (ret != VP8ENC_OK) {
			_print_error_value("VP8_enc_set_rate_ctrl() failed.",
					   ret);
			_close_encoder(encoder);
			return -1;
		}
	}

	/* encoder setup: coding control */
	ret = _vp8_enc_get_coding_ctrl(encoder, &coding_cfg);
	if (ret != VP8ENC_OK) {
		_print_error_value("VP8_enc_get_coding_ctrl() failed.", ret);
		_close_encoder(encoder);
		return -1;
	} else {
		if (cml->dct_partitions != DEFAULT)
			coding_cfg.dct_partitions = cml->dct_partitions;
		if (cml->error_resilient != DEFAULT)
			coding_cfg.error_resilient = cml->error_resilient;
		if (cml->ipol_filter != DEFAULT)
			coding_cfg.interpolation_filter = cml->ipol_filter;
		if (cml->filter_type != DEFAULT)
			coding_cfg.filter_type = cml->filter_type;
		if (cml->filter_level != DEFAULT)
			coding_cfg.filter_level = cml->filter_level;
		if (cml->filter_sharpness != DEFAULT)
			coding_cfg.filter_sharpness = cml->filter_sharpness;
		if (cml->quarter_pixel_mv != DEFAULT)
			coding_cfg.quarter_pixel_mv = cml->quarter_pixel_mv;
		if (cml->split_mv != DEFAULT)
			coding_cfg.split_mv = cml->split_mv;

		coding_cfg.cir_start = cml->cir_start;
		coding_cfg.cir_interval = cml->cir_interval;
		coding_cfg.intra_area.enable = cml->intra_area_enable;
		coding_cfg.intra_area.top = cml->intra_area_top;
		coding_cfg.intra_area.left = cml->intra_area_left;
		coding_cfg.intra_area.bottom = cml->intra_area_bottom;
		coding_cfg.intra_area.right = cml->intra_area_right;
		coding_cfg.roi1_area.enable = cml->roi1_area_enable;
		coding_cfg.roi1_area.top = cml->roi1_area_top;
		coding_cfg.roi1_area.left = cml->roi1_area_left;
		coding_cfg.roi1_area.bottom = cml->roi1_area_bottom;
		coding_cfg.roi1_area.right = cml->roi1_area_right;
		coding_cfg.roi2_area.enable = cml->roi2_area_enable;
		coding_cfg.roi2_area.top = cml->roi2_area_top;
		coding_cfg.roi2_area.left = cml->roi2_area_left;
		coding_cfg.roi2_area.bottom = cml->roi2_area_bottom;
		coding_cfg.roi2_area.right = cml->roi2_area_right;
		coding_cfg.roi1_delta_qp = cml->roi1_delta_qp;
		coding_cfg.roi2_delta_qp = cml->roi2_delta_qp;

		VPU_DRV_PRT(0, "set coding control:");
		VPU_DRV_PRT(0, "dct_partitions=%d ipol_filter=%d",
			    coding_cfg.dct_partitions,
			    coding_cfg.interpolation_filter);
		VPU_DRV_PRT(0, "error_resilient=%d\n",
			    coding_cfg.error_resilient);
		VPU_DRV_PRT(0, "filter_type=%d filter_level=%d",
			    coding_cfg.filter_type, coding_cfg.filter_level);
		VPU_DRV_PRT(0, "filter_sharpness=%d quarter_pixel_mv=%d",
			    coding_cfg.filter_sharpness,
			    coding_cfg.quarter_pixel_mv);
		VPU_DRV_PRT(0, "split_mv=%d\n", coding_cfg.split_mv);

		if (coding_cfg.cir_interval)
			VPU_DRV_PRT(0, "  CIR: %d %d\n",
				    coding_cfg.cir_start,
				    coding_cfg.cir_interval);

		if (coding_cfg.intra_area.enable)
			VPU_DRV_PRT(0, "  _intra_area: %dx%d-%dx%d\n",
				    coding_cfg.intra_area.left,
				    coding_cfg.intra_area.top,
				    coding_cfg.intra_area.right,
				    coding_cfg.intra_area.bottom);

		if (coding_cfg.roi1_area.enable)
			VPU_DRV_PRT(0, "  ROI 1: %d  %dx%d-%dx%d\n",
				    coding_cfg.roi1_delta_qp,
				    coding_cfg.roi1_area.left,
				    coding_cfg.roi1_area.top,
				    coding_cfg.roi1_area.right,
				    coding_cfg.roi1_area.bottom);

		if (coding_cfg.roi2_area.enable)
			VPU_DRV_PRT(0, "  ROI 2: %d  %dx%d-%dx%d\n",
				    coding_cfg.roi2_delta_qp,
				    coding_cfg.roi2_area.left,
				    coding_cfg.roi2_area.top,
				    coding_cfg.roi2_area.right,
				    coding_cfg.roi2_area.bottom);

		ret = _vp8_enc_set_coding_ctrl(encoder, &coding_cfg);
		if (ret != VP8ENC_OK) {
			_print_error_value("VP8_enc_set_coding_ctrl() failed.",
					   ret);
			_close_encoder(encoder);
			return -1;
		}
	}

	/* PreP setup */
	ret = _vp8_enc_get_pre_processing(encoder, &pre_proc_cfg);
	if (ret != VP8ENC_OK) {
		_print_error_value("VP8_enc_get_pre_processing() failed.",
				   ret);
		_close_encoder(encoder);
		return -1;
	}
	VPU_DRV_PRT(0, "get prep:");
	VPU_DRV_PRT(0, "input %4dx%d, offset %4dx%d, format=%d",
		    pre_proc_cfg.orig_width, pre_proc_cfg.orig_height,
		    pre_proc_cfg.x_offset, pre_proc_cfg.y_offset,
		    pre_proc_cfg.input_type);
	VPU_DRV_PRT(0, "rotation=%d stab=%d cc=%d\n",
		    pre_proc_cfg.rotation,
		    pre_proc_cfg.video_stabilization,
		    pre_proc_cfg.color_conversion.type);

	pre_proc_cfg.input_type = (enum VP8_ENC_PICTURE_TYPE)cml->input_format;
	pre_proc_cfg.rotation = (enum VP8_ENC_PICTURE_ROTATION)cml->rotation;

	pre_proc_cfg.orig_width = cml->lum_width_src;
	pre_proc_cfg.orig_height = cml->lum_height_src;

	if (cml->hor_offset_src != DEFAULT)
		pre_proc_cfg.x_offset = cml->hor_offset_src;
	if (cml->ver_offset_src != DEFAULT)
		pre_proc_cfg.y_offset = cml->ver_offset_src;
	if (cml->video_stab != DEFAULT)
		pre_proc_cfg.video_stabilization = cml->video_stab;
	if (cml->color_conversion != DEFAULT)
		pre_proc_cfg.color_conversion.type =
		    (enum VP8_ENC_COLOR_CONVERTION_TYPE)cml->color_conversion;
	if (pre_proc_cfg.color_conversion.type ==
	    VP8ENC_RGBTOYUV_USER_DEFINED) {
		pre_proc_cfg.color_conversion.coeff_a = 20000;
		pre_proc_cfg.color_conversion.coeff_b = 44000;
		pre_proc_cfg.color_conversion.coeff_c = 5000;
		pre_proc_cfg.color_conversion.coeff_e = 35000;
		pre_proc_cfg.color_conversion.coeff_f = 38000;
	}

	VPU_DRV_PRT(0, "set prep:");
	VPU_DRV_PRT(0, "input %4dx%d, offset %4dx%d, format=%d",
		    pre_proc_cfg.orig_width, pre_proc_cfg.orig_height,
		    pre_proc_cfg.x_offset, pre_proc_cfg.y_offset,
		    pre_proc_cfg.input_type);
	VPU_DRV_PRT(0, "rotation=%d stab=%d cc=%d\n",
		    pre_proc_cfg.rotation,
		    pre_proc_cfg.video_stabilization,
		    pre_proc_cfg.color_conversion.type);

	ret = _vp8_enc_set_pre_processing(encoder, &pre_proc_cfg);
	if (ret != VP8ENC_OK) {
		_print_error_value("VP8_enc_set_pre_processing() failed.",
				   ret);
		_close_encoder(encoder);
		return ret;
	}

	return 0;
}

/*----------------------------------------------------------------------------
-
-    _close_encoder
-       release an encoder insatnce.
-
-   params:
-        encoder - the instance to be released
-----------------------------------------------------------------------------*/
void _close_encoder(_vp8_enc_inst encoder)
{
	enum VP8_ENC_RET ret;

	ret = _vp8_enc_release(encoder);
	if (ret != VP8ENC_OK)
		_print_error_value("VP8_enc_release() failed.", ret);
	VPU_DRV_PRT(0, "VP8_enc_release ret=%d", ret);
}

int _parse_delim(char *opt_arg, char delim)
{
	s32 i;

	for (i = 0; i < (s32) strlen(opt_arg); i++)
		if (opt_arg[i] == delim) {
			opt_arg[i] = 0;
			return i;
		}

	return -1;
}

/*----------------------------------------------------------------------------
-
-    VP8_parameter
-        process the testbench calling arguments.
-
-    params:
-        argc    - number of arguments to the application
-        argv    - argument list as provided to the application
-        cml     - processed comand line options
-    return:
-        0   - for success
-        -1  - error
-
-----------------------------------------------------------------------------*/
int _parameter(struct testbench_s *cml)
{
	/*s32 ret, i; */
	memset(cml, 0, sizeof(struct testbench_s));

	/* default setting tries to parse resolution from file name */
	/*width of encoded output image. [--lum_width_src]*/
	cml->width = 176;
	/*height of encoded output image. [--lum_height_src]*/
	cml->height = 144;
	/*width of source image. [176]*/
	cml->lum_width_src = 176;
	/*height of source image. [144]*/
	cml->lum_height_src = 144;
	/*output image horizontal cropping offset. [0]*/
	cml->hor_offset_src = 0;
	/*output image vertical cropping offset. [0]*/
	cml->ver_offset_src = 0;

	/*input YUV format. [1]*/
	cml->input_format = VP8ENC_YUV420_SEMIPLANAR;
	/*read input video sequence from file. [input.yuv]*/
	cml->input = NULL;
	/*write output VP8 stream to file. [stream.ivf]*/
	cml->output = NULL;
	/*first picture of input file to encode. [0]*/
	cml->first_pic = 0;
	/*last picture of input file to encode. [100]*/
	cml->last_pic = 0xffff;
	/*1..1048575 input picture rate numerator. [30]*/
	cml->input_rate_numer = 30;
	/*1..1048575 input picture rate denominator. [1]*/
	cml->input_rate_denom = 1;
	/*1..1048575 output picture rate numerator. [--input_rate_numer]*/
	cml->output_rate_numer = 30;
	/*1..1048575 output picture rate denominator. [--input_rate_denom]*/
	cml->output_rate_denom = 1;
	/*1..3 amount of buffered reference frames. [1]*/
	cml->ref_frame_amount = 1;

	/* default settings are get from API and not changed in testbench */
	/*RGB to YCbCr color conversion type. [0]*/
	cml->color_conversion = VP8ENC_RGBTOYUV_BT601;
	/*enable video stabilization or scene change detection. [0]*/
	cml->video_stab = 0;
	/*rotate input image. [0]*/
	cml->rotation = 0;

	/*-1..127, initial QP used for the first frame. [36]*/
	cml->qp_hdr = 36;
	/*0..127, minimum frame header QP. [10]*/
	cml->qp_min = 10;
	/*0..127, maximum frame header QP. [51]*/
	cml->qp_max = 127;
	/*10000..60000000, target bitrate for rate control [1000000]*/
	cml->bit_per_second = 1000000;
	/*0=OFF, 1=ON, picture rate control enable. [1]*/
	cml->pic_rc = 0;
	/*0=OFF, 1=ON, picture skip rate control. [0]*/
	cml->pic_skip = 0;
	/*-12..12, intra QP delta. [0]*/
	cml->intra_qp_delta = 0;
	/*0..127, fixed intra QP, 0 = disabled. [0]*/
	cml->fixed_intra_qp = 0;

	/*intra picture rate in frames. [0]*/
	cml->intra_pic_rate = 30;
	/*1..300, group of pictures length in frames. [--intra_pic_rate]*/
	cml->gop_length = cml->intra_pic_rate;
	/*0=1, 1=2, 2=4, 3=8, amount of DCT partitions to create*/
	cml->dct_partitions = 0;
	/*enable error resilient stream mode. [0]*/
	cml->error_resilient = 0;
	/*0=bicubic, 1=bilinear, 2=none, interpolation filter mode. [1]*/
	cml->ipol_filter = 1;
	/*0=normal, 1=simple, type of in-loop deblocking filter. [0]*/
	cml->filter_type = 0;
	/*0..64, 64=auto, filter strength level for deblocking. [64]*/
	cml->filter_level = 64;
	/*0..8, 8=auto, filter sharpness for deblocking. [8]*/
	cml->filter_sharpness = 8;
	/*0=OFF, 1=adaptive, 2=ON, use 1/4 pixel MVs. [1]*/
	cml->quarter_pixel_mv = 1;
	/*0=OFF, 1=adaptive, 2=ON, allowed to to use more than 1 MV/MB. [1]*/
	cml->split_mv = 1;

	/*start:interval for cyclic intra refresh, forces MBs intra.*/
	cml->cir_start = 0;
	/*start:interval for cyclic intra refresh, forces MBs intra.*/
	cml->cir_interval = 0;
	/*left:top:right:bottom macroblock coordinates*/
	cml->intra_area_left = 0;
	/*left:top:right:bottom macroblock coordinates*/
	cml->intra_area_top = 0;
	/*left:top:right:bottom macroblock coordinates*/
	cml->intra_area_right = 0;
	/*left:top:right:bottom macroblock coordinates*/
	cml->intra_area_bottom = 0;
	/*left:top:right:bottom macroblock coordinates*/
	cml->intra_area_enable = 0;

	/*left:top:right:bottom macroblock coordinates*/
	cml->roi1_area_left = 0;
	/*left:top:right:bottom macroblock coordinates*/
	cml->roi1_area_top = 0;
	/*left:top:right:bottom macroblock coordinates*/
	cml->roi1_area_right = 0;
	/*left:top:right:bottom macroblock coordinates*/
	cml->roi1_area_bottom = 0;
	/*left:top:right:bottom macroblock coordinates*/
	cml->roi1_area_enable = 0;
	/*left:top:right:bottom macroblock coordinates*/
	cml->roi2_area_left = 0;
	/*left:top:right:bottom macroblock coordinates*/
	cml->roi2_area_top = 0;
	/*left:top:right:bottom macroblock coordinates*/
	cml->roi2_area_right = 0;
	/*left:top:right:bottom macroblock coordinates*/
	cml->roi2_area_bottom = 0;
	/*left:top:right:bottom macroblock coordinates*/
	cml->roi2_area_enable = 0;

	/*QP delta value for 1st region-of-interest. [-50,0]*/
	cml->roi1_delta_qp = 0;
	/*QP delta value for 2nd region-of-interest. [-50,0]*/
	cml->roi2_delta_qp = 0;
	cml->roi1_area_enable = cml->roi1_delta_qp;
	cml->roi2_area_enable = cml->roi2_delta_qp;

	/*enables PSNR calculation for each frame. [0]*/
	cml->psnr_sum = 0;
	/*enables PSNR calculation for each frame. [0]*/
	cml->psnr_cnt = 0;

	/*enable MV writing in <mv.txt> [0]*/
	cml->mv_output = 0;
	/*internal test ID. [0]*/
	cml->test_id = 0;
	/*file holding names of trace files to create. []*/
	/*cml->trace_file_config    = 0;*/

	/*first picture for tracing. [0]*/
	/*cml->first_trace_pic      = 0;*/
	/*favor value for i16x16 mode in I16/I4*/
	cml->intra16_favor = 0;
	/*penalty value for intra mode in intra/inter*/
	cml->intra_penalty = 0;
	/*enable writing sw_recon_internal.yuv*/
	cml->trace_recon = 0;
	/*code all odd frames as droppable.*/
	cml->droppable = 0;

	return 0;
}

void _ivf_header(struct testbench_s *tb, u8 *out)
{
	u8 data[IVF_HDR_BYTES] = { 0 };

	/* _file header signature */
	data[0] = 'D';
	data[1] = 'K';
	data[2] = 'I';
	data[3] = 'F';

	/* _file format version and file header size */
	data[6] = 32;

	/* _video data _fourCC */
	data[8] = 'V';
	data[9] = 'P';
	data[10] = '8';
	data[11] = '0';

	/* _video _image width and height */
	data[12] = tb->width & 0xff;
	data[13] = (tb->width >> 8) & 0xff;
	data[14] = tb->height & 0xff;
	data[15] = (tb->height >> 8) & 0xff;

	/* _frame rate rate */
	data[16] = tb->output_rate_numer & 0xff;
	data[17] = (tb->output_rate_numer >> 8) & 0xff;
	data[18] = (tb->output_rate_numer >> 16) & 0xff;
	data[19] = (tb->output_rate_numer >> 24) & 0xff;

	/* _frame rate scale */
	data[20] = tb->output_rate_denom & 0xff;
	data[21] = (tb->output_rate_denom >> 8) & 0xff;
	data[22] = (tb->output_rate_denom >> 16) & 0xff;
	data[23] = (tb->output_rate_denom >> 24) & 0xff;

	/* _video length in frames */
	data[24] = tb->frame_cnt_total & 0xff;
	data[25] = (tb->frame_cnt_total >> 8) & 0xff;
	data[26] = (tb->frame_cnt_total >> 16) & 0xff;
	data[27] = (tb->frame_cnt_total >> 24) & 0xff;

	/* _the _ivf "_file _header" is in the beginning of the file */
	/*_write_strm(fp_out, (u32*)data, IVF_HDR_BYTES, 0);*/
	memcpy(out, data, IVF_HDR_BYTES);
}

void _ivf_frame(struct testbench_s *tb, u8 *out)
{
	s32 byte_cnt = 0;
	u8 data[IVF_FRM_BYTES];

	/* _frame size (4 bytes) */
	byte_cnt = tb->enc_out.frame_size;
	data[0] = byte_cnt & 0xff;
	data[1] = (byte_cnt >> 8) & 0xff;
	data[2] = (byte_cnt >> 16) & 0xff;
	data[3] = (byte_cnt >> 24) & 0xff;

	/* _timestamp (8 bytes) */
	data[4] = (tb->frame_cnt_total) & 0xff;
	data[5] = ((tb->frame_cnt_total) >> 8) & 0xff;
	data[6] = ((tb->frame_cnt_total) >> 16) & 0xff;
	data[7] = ((tb->frame_cnt_total) >> 24) & 0xff;
	/*data[8]  = ((tb->frame_cnt_total) >> 32) & 0xff;
	   data[9]  = ((tb->frame_cnt_total) >> 40) & 0xff;
	   data[10] = ((tb->frame_cnt_total) >> 48) & 0xff;
	   data[11] = ((tb->frame_cnt_total) >> 56) & 0xff; */

	/*_write_strm(fp_out, (u32*)data, IVF_FRM_BYTES, 0);*/
	memcpy(out, data, IVF_FRM_BYTES);
}

/*----------------------------------------------------------------------------
-
-    _next_pic
-
-    function calculates enc->next input picture depending input and output
-    frame rates.
-
-    input   input_rate_numer  (input.yuv) frame rate numerator.
-            input_rate_denom  (input.yuv) frame rate denominator
-            output_rate_numer (stream.mpeg4) frame rate numerator.
-            output_rate_denom (stream.mpeg4) frame rate denominator.
-            frame_cnt        _frame counter.
-            first_pic        _the first picture of input.yuv sequence.
-
-    _return  enc->next    _the enc->next picture of input.yuv sequence.
-
-----------------------------------------------------------------------------*/
s32 _next_pic(s32 input_rate_numer, s32 input_rate_denom,
	s32 output_rate_numer, s32 output_rate_denom, s32 frame_cnt,
	s32 first_pic)
{
	u32 sift;
	u32 skip;
	u32 numer;
	u32 denom;
	u32 next;

	numer = (u32)input_rate_numer * (u32)output_rate_denom;
	denom = (u32)input_rate_denom * (u32)output_rate_numer;

	if (numer >= denom) {
		sift = 9;
		do {
			sift--;
		} while (((numer << sift) >> sift) != numer);
	} else {
		sift = 17;
		do {
			sift--;
		} while (((numer << sift) >> sift) != numer);
	}
	skip = (numer << sift) / denom;
	next = (((u32)frame_cnt * skip) >> sift) + (u32) first_pic;

	return (s32)next;
}

/*----------------------------------------------------------------------------
-
-    _change_input
-        _change input file.
-    params:
-        argc    - number of arguments to the application
-        argv    - argument list as provided to the application
-        option  - list of accepted cmdline options
-
-    returns:
-        1 - for success
-----------------------------------------------------------------------------*/
/*int _change_input(s32 argc, char **argv, char **name, option_s *option)
{
	s32 ret;
	struct argument_s argument;
	s32 enable = 0;

	argument.opt_cnt = 1;
	while((ret = _enc_get_option(argc, argv, option, &argument)) != -1) {
		if((ret == 1) && (enable)) {
			*name = argument.opt_arg;
			printk("\nNext file: %s\n", *name);
			return 1;
		}
		if(argument.opt_arg == *name)
			enable = 1;
	}

	return 0;
}
*/

/*----------------------------------------------------------------------------
    print title for per frame prints
-----------------------------------------------------------------------------*/
void _print_title(struct testbench_s *cml)
{
	VPU_DRV_PRT(0, "\n");
	VPU_DRV_PRT(0, "input | pic |  QP | type | IP GR AR |   ");
	VPU_DRV_PRT(0, "BR avg    MA(%3d) | bytecnt (inst) |", cml->ma.length);

	if (cml->print_psnr)
		VPU_DRV_PRT(0, " PSNR  |");

	VPU_DRV_PRT(0, "\n");
	VPU_DRV_PRT(0, "---------------------------------------------------");
	VPU_DRV_PRT(0, "-------------------------------\n");

	VPU_DRV_PRT(0, "      |     | %3d | HDR  |          |       ",
		    cml->rc.qp_hdr);
	VPU_DRV_PRT(0, "              | %7i %6i |", cml->stream_size,
		    IVF_HDR_BYTES);

	if (cml->print_psnr)
		VPU_DRV_PRT(0, "       |");
	VPU_DRV_PRT(0, "\n");
}

/*----------------------------------------------------------------------------
    print information per frame
-----------------------------------------------------------------------------*/
void _print_frame(struct testbench_s *cml, _vp8_enc_inst encoder,
	u32 frame_number, enum VP8_ENC_RET ret)
{
	if ((cml->frame_cnt_total + 1) && cml->output_rate_denom) {
		/* using 64-bits to avoid overflow */
		u32 tmp = cml->stream_size / (cml->frame_cnt_total + 1);
		tmp *= (u32) cml->output_rate_numer;

		cml->bitrate = (u32) (8 * (tmp / (u32) cml->output_rate_denom));
	}

	VPU_DRV_PRT(0, "%5i | %3u | %3d | ",
		    frame_number, cml->frame_cnt_total, cml->rc.qp_hdr);

	VPU_DRV_PRT(0, "%s",
		    (ret == VP8ENC_OUTPUT_BUFFER_OVERFLOW) ? "lost" :
		    (cml->enc_out.coding_type == VP8ENC_INTRA_FRAME) ? " I  " :
		    (cml->enc_out.coding_type ==
		     VP8ENC_PREDICTED_FRAME) ? " P  " : "skip");

	/* _print reference frame usage */
	VPU_DRV_PRT(0, " | %c%c %c%c %c%c",
		    cml->enc_out.ipf & VP8ENC_REFERENCE ? 'R' : ' ',
		    cml->enc_out.ipf & VP8ENC_REFRESH ? 'W' : ' ',
		    cml->enc_out.grf & VP8ENC_REFERENCE ? 'R' : ' ',
		    cml->enc_out.grf & VP8ENC_REFRESH ? 'W' : ' ',
		    cml->enc_out.arf & VP8ENC_REFERENCE ? 'R' : ' ',
		    cml->enc_out.arf & VP8ENC_REFRESH ? 'W' : ' ');

	/* _print bitrate statistics and frame size */
	VPU_DRV_PRT(0, " | %9u %9u | %7i %6i | ",
		    cml->bitrate, _ma(&cml->ma), cml->stream_size,
		    cml->enc_out.frame_size);

#ifdef PSNR
	if (cml->print_psnr) {
		struct vp8_instance_s *enc_inst =
			(struct vp8_instance_s *)encoder;
		u8 *p1 = (u8 *)(enc_inst->asic.regs.input_lum_base +
				enc_inst->asic.regs.input_luma_base_offset);
		u8 *p2 = (u8 *)(enc_inst->asic.regs.internal_image_lum_base_w);
		psnr = _print_psnr(p1, p2, cml->lum_width_src,
				   cml->width, cml->height, cml->rotation);
	}

	if (psnr) {
		cml->psnr_sum += psnr;
		cml->psnr_cnt++;
	}
#endif

	/* _print size of each partition in bytes */
	VPU_DRV_PRT(0, "%d %d %d %d\n",
		    cml->enc_out.frame_size ? IVF_FRM_BYTES : 0,
		    cml->enc_out.stream_size[0], cml->enc_out.stream_size[1],
		    cml->enc_out.stream_size[2]);

	/* _check that partition sizes match frame size */
	if (cml->enc_out.frame_size != (cml->enc_out.stream_size[0] +
					cml->enc_out.stream_size[1] +
					cml->enc_out.stream_size[2]))
		VPU_DRV_PRT(0, "ERR: frm size doesn't match partition size\n");
}

/*----------------------------------------------------------------------------
-    _print_error_value
-        print return error value
-----------------------------------------------------------------------------*/
void _print_error_value(const char *error_desc, u32 ret_val)
{
	char *str;

	switch (ret_val) {
	case VP8ENC_ERROR:
		str = "VP8ENC_ERROR";
		break;
	case VP8ENC_NULL_ARGUMENT:
		str = "VP8ENC_NULL_ARGUMENT";
		break;
	case VP8ENC_INVALID_ARGUMENT:
		str = "VP8ENC_INVALID_ARGUMENT";
		break;
	case VP8ENC_MEMORY_ERROR:
		str = "VP8ENC_MEMORY_ERROR";
		break;
	case VP8ENC_EWL_ERROR:
		str = "VP8ENC_EWL_ERROR";
		break;
	case VP8ENC_EWL_MEMORY_ERROR:
		str = "VP8ENC_EWL_MEMORY_ERROR";
		break;
	case VP8ENC_INVALID_STATUS:
		str = "VP8ENC_INVALID_STATUS";
		break;
	case VP8ENC_OUTPUT_BUFFER_OVERFLOW:
		str = "VP8ENC_OUTPUT_BUFFER_OVERFLOW";
		break;
	case VP8ENC_HW_BUS_ERROR:
		str = "VP8ENC_HW_BUS_ERROR";
		break;
	case VP8ENC_HW_DATA_ERROR:
		str = "VP8ENC_HW_DATA_ERROR";
		break;
	case VP8ENC_HW_TIMEOUT:
		str = "VP8ENC_HW_TIMEOUT";
		break;
	case VP8ENC_HW_RESERVED:
		str = "VP8ENC_HW_RESERVED";
		break;
	case VP8ENC_SYSTEM_ERROR:
		str = "VP8ENC_SYSTEM_ERROR";
		break;
	case VP8ENC_INSTANCE_ERROR:
		str = "VP8ENC_INSTANCE_ERROR";
		break;
	case VP8ENC_HRD_ERROR:
		str = "VP8ENC_HRD_ERROR";
		break;
	case VP8ENC_HW_RESET:
		str = "VP8ENC_HW_RESET";
		break;
	default:
		str = "UNDEFINED";
		break;
	}

	/*VPU_DRV_PRT(0, "%s _return value: %s\n", error_desc, str);*/
	VPU_DRV_PRT(0, "%s, %s", error_desc, str);
}

/*----------------------------------------------------------------------------
-    _printPSNR
-        calculate and print frame PSNR
-----------------------------------------------------------------------------*/
u32 _print_psnr(u8 *a, u8 *b, s32 scanline, s32 wdh, s32 hgt, s32 rotation)
{
#ifdef PSNR
	float mse = 0.0;
	u32 tmp, i, j;

	if (!rotation) {
		for (j = 0; j < hgt; j++) {
			for (i = 0; i < wdh; i++) {
				tmp = a[i] - b[i];
				tmp *= tmp;
				mse += tmp;
			}
			a += scanline;
			b += wdh;
		}
		mse /= wdh * hgt;
	}

	if (mse == 0.0) {
		VPU_DRV_PRT(0, "--.-- | ");
	} else {
		mse = 10.0 * log10f(65025.0 / mse);
		VPU_DRV_PRT(0, "%5.2f | ", mse);
	}

	return (u32)roundf(mse * 100);
#else
	VPU_DRV_PRT(0, "xx.xx | ");
	return 0;
#endif
}

/*----------------------------------------------------------------------------
-    _get_resolution
-        parse image resolution from file name
-----------------------------------------------------------------------------*/
u32 _get_resolution(char *filename, s32 *p_width, s32 *p_height)
{
	s32 i;
	u32 w, h;
	s32 len = strlen(filename);
	s32 filename_begin = 0;

	/* find last '/' in the file name, it marks the beginning of
	   file name */
	for (i = len - 1; i; --i)
		if (filename[i] == '/') {
			filename_begin = i + 1;
			break;
		}

	/* if '/' found, it separates trailing path from file name */
	for (i = filename_begin; i <= len - 3; ++i) {
		if ((strncmp(filename + i, "subqcif", 7) == 0) ||
		    (strncmp(filename + i, "sqcif", 5) == 0)) {
			*p_width = 128;
			*p_height = 96;
			VPU_DRV_PRT(0, "detected resolution:");
			VPU_DRV_PRT(0, "SubQCIF (128x96) from file name.\n");
			return 0;
		}
		if (strncmp(filename + i, "qcif", 4) == 0) {
			*p_width = 176;
			*p_height = 144;
			VPU_DRV_PRT(0, "detected resolution:");
			VPU_DRV_PRT(0, "QCIF (176x144) from file name.\n");
			return 0;
		}
		if (strncmp(filename + i, "4cif", 4) == 0) {
			*p_width = 704;
			*p_height = 576;
			VPU_DRV_PRT(0, "detected resolution:");
			VPU_DRV_PRT(0, "4CIF (704x576) from file name.\n");
			return 0;
		}
		if (strncmp(filename + i, "cif", 3) == 0) {
			*p_width = 352;
			*p_height = 288;
			VPU_DRV_PRT(0, "detected resolution:");
			VPU_DRV_PRT(0, "CIF (352x288) from file name.\n");
			return 0;
		}
		if (strncmp(filename + i, "qqvga", 5) == 0) {
			*p_width = 160;
			*p_height = 120;
			VPU_DRV_PRT(0, "detected resolution:");
			VPU_DRV_PRT(0, "QQVGA (160x120) from file name.\n");
			return 0;
		}
		if (strncmp(filename + i, "qvga", 4) == 0) {
			*p_width = 320;
			*p_height = 240;
			VPU_DRV_PRT(0, "detected resolution:");
			VPU_DRV_PRT(0, "QVGA (320x240) from file name.\n");
			return 0;
		}
		if (strncmp(filename + i, "vga", 3) == 0) {
			*p_width = 640;
			*p_height = 480;
			VPU_DRV_PRT(0, "detected resolution:");
			VPU_DRV_PRT(0, "VGA (640x480) from file name.\n");
			return 0;
		}
		if (strncmp(filename + i, "720p", 4) == 0) {
			*p_width = 1280;
			*p_height = 720;
			VPU_DRV_PRT(0, "detected resolution:");
			VPU_DRV_PRT(0, "720p (1280x720) from file name.\n");
			return 0;
		}
		if (strncmp(filename + i, "1080p", 5) == 0) {
			*p_width = 1920;
			*p_height = 1080;
			VPU_DRV_PRT(0, "detected resolution:");
			VPU_DRV_PRT(0, "1080p (1920x1080) from file name.\n");
			return 0;
		}
		if (filename[i] == 'x') {
			if (sscanf(filename + i - 4, "%ux%u", &w, &h) == 2) {
				*p_width = w;
				*p_height = h;
				VPU_DRV_PRT(0, "detected resolution");
				VPU_DRV_PRT(0, "%dx%d from file name.\n",
					    w, h);
				return 0;
			} else if (sscanf(filename + i - 3, "%ux%u", &w, &h) ==
				   2) {
				*p_width = w;
				*p_height = h;
				VPU_DRV_PRT(0, "detected resolution:");
				VPU_DRV_PRT(0, "%dx%d from file name.\n",
					    w, h);
				return 0;
			} else if (sscanf(filename + i - 2, "%ux%u", &w, &h) ==
				   2) {
				*p_width = w;
				*p_height = h;
				VPU_DRV_PRT(0, "detected resolution:");
				VPU_DRV_PRT(0, "%dx%d from file name.\n",
					    w, h);
				return 0;
			}
		}
		if (filename[i] == 'w') {
			if (sscanf(filename + i, "w%uh%u", &w, &h) == 2) {
				*p_width = w;
				*p_height = h;
				VPU_DRV_PRT(0, "detected resolution:");
				VPU_DRV_PRT(0, "%dx%d from file name.\n",
					    w, h);
				return 0;
			}
		}
	}

	return 1;		/* error - no resolution found */
}

/*----------------------------------------------------------------------------
    add new frame bits for moving average bitrate calculation
-----------------------------------------------------------------------------*/
void _ma_add_frame(struct ma_s *ma, s32 frame_size_bits)
{
	ma->frame[ma->pos++] = frame_size_bits;

	if (ma->pos == ma->length)
		ma->pos = 0;

	if (ma->count < ma->length)
		ma->count++;
}

/*----------------------------------------------------------------------------
    calculate average bitrate of moving window
-----------------------------------------------------------------------------*/
s32 _ma(struct ma_s *ma)
{
	s32 i;
	u32 sum = 0;

	for (i = 0; i < ma->count; i++)
		sum += ma->frame[i];

	if (!ma->frame_rate_denom)
		return 0;

	sum = sum / ma->length;

	return sum * ma->frame_rate_numer / ma->frame_rate_denom;
}

static struct rk_venc_ops vp8_enc_ops = {
	.init = pv_rkvp8encoder_init,
	.enc_oneframe = pv_rkvp8encoder_oneframe,
	.deinit = pv_rkvp8encoder_deinit,
	.perform = pv_rkvp8encoder_perform,
};

static struct rk_vcodec_ctx *rk_vp8_encoder_alloc_ctx(void)
{
	struct rk_vp8_encoder *enc =
	    kzalloc(sizeof(struct rk_vp8_encoder), GFP_KERNEL);

	if (enc == NULL) {
		VPU_DRV_ERR("allocate decoder context failed\n");
		return NULL;
	}

	enc->ctx.enc_ops = &vp8_enc_ops;

	return &enc->ctx;
}

static void rk_vp8_encoder_free_ctx(struct rk_vcodec_ctx *ctx)
{
	struct rk_vp8_encoder *enc = ctx_to_codec(ctx, struct rk_vp8_encoder);

	kfree(enc);
}

static struct vpu_component_ops vp8_enc_comp_ops = {
	.alloc_ctx = rk_vp8_encoder_alloc_ctx,
	.free_ctx = rk_vp8_encoder_free_ctx,
};

static struct vpu_component vp8_enc_comp = {
	.type = VIDEO_WORK_TYPE_VP8_ENC,
	.ops = &vp8_enc_comp_ops,
};

static int __init vpu_vp8_enc_component_init(void)
{
	return vpu_component_register(&vp8_enc_comp);
}

static void __exit vpu_vp8_enc_component_exit(void)
{
	vpu_component_unregister(&vp8_enc_comp);
}

late_initcall(vpu_vp8_enc_component_init);
module_exit(vpu_vp8_enc_component_exit);
