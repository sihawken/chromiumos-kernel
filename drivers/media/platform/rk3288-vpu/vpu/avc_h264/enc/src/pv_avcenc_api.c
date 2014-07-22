#include <linux/slab.h>

#include "../../../common/framemanager.h"
#include "../include/pv_avcenc_api.h"
#include "../include/ewl.h"

/* For command line structure */
#include "../include/H264TestBench.h"

/* For parameter parsing */
#include "../include/EncGetOption.h"

/* For accessing the EWL instance inside the encoder */
#include "../include/H264Instance.h"

/* For compiler flags, test data, debug and tracing */
#include "../include/enccommon.h"

#ifdef INTERNAL_TEST
#include "../include/h264encapi_ext.h"
#endif

#include "../../../common/include/vpu_mem.h"

#ifdef USE_EFENCE
#include "../include/efence.h"
#endif

#define NALU_TABLE_SIZE     ((1920/16) + 3)
#define MAX_GOP_LEN 150

#define NO_INPUT_READ

static char *stream_type[2] = {
	"BYTE_STREAM", "NAL_UNITS"
};

static int _alloc_res(struct rk_vcodec_ctx *ctx);
static int h264enc_framerate_scale(struct rk_vcodec_ctx *ctx, int inframerate,
				   int outframerate);

/*----------------------------------------------------------------------------

    _free_res

    _release all resources allcoated byt _alloc_res()

-----------------------------------------------------------------------------*/
static void _free_res(struct rk_vcodec_ctx *ctx)
{
	struct rk_avc_encoder *enc = ctx_to_codec(ctx, struct rk_avc_encoder);

	if (enc->picture_mem.vir_addr != NULL)
		vpu_free_linear(&enc->picture_mem);
	if (enc->picture_stab_mem.vir_addr != NULL)
		vpu_free_linear(&enc->picture_stab_mem);
	if (enc->outbuf_mem.vir_addr != NULL)
		vpu_free_linear(&enc->outbuf_mem);
}

static void _print_error_value(char *error_desc, u32 ret_val)
{
	char *str;

	switch (ret_val) {
	case H264ENC_ERROR:
		str = "H264ENC_ERROR";
		break;
	case H264ENC_NULL_ARGUMENT:
		str = "H264ENC_NULL_ARGUMENT";
		break;
	case H264ENC_INVALID_ARGUMENT:
		str = "H264ENC_INVALID_ARGUMENT";
		break;
	case H264ENC_MEMORY_ERROR:
		str = "H264ENC_MEMORY_ERROR";
		break;
	case H264ENC_EWL_ERROR:
		str = "H264ENC_EWL_ERROR";
		break;
	case H264ENC_EWL_MEMORY_ERROR:
		str = "H264ENC_EWL_MEMORY_ERROR";
		break;
	case H264ENC_INVALID_STATUS:
		str = "H264ENC_INVALID_STATUS";
		break;
	case H264ENC_OUTPUT_BUFFER_OVERFLOW:
		str = "H264ENC_OUTPUT_BUFFER_OVERFLOW";
		break;
	case H264ENC_HW_BUS_ERROR:
		str = "H264ENC_HW_BUS_ERROR";
		break;
	case H264ENC_HW_DATA_ERROR:
		str = "H264ENC_HW_DATA_ERROR";
		break;
	case H264ENC_HW_TIMEOUT:
		str = "H264ENC_HW_TIMEOUT";
		break;
	case H264ENC_HW_RESERVED:
		str = "H264ENC_HW_RESERVED";
		break;
	case H264ENC_SYSTEM_ERROR:
		str = "H264ENC_SYSTEM_ERROR";
		break;
	case H264ENC_INSTANCE_ERROR:
		str = "H264ENC_INSTANCE_ERROR";
		break;
	case H264ENC_HRD_ERROR:
		str = "H264ENC_HRD_ERROR";
		break;
	case H264ENC_HW_RESET:
		str = "H264ENC_HW_RESET";
		break;
	default:
		str = "UNDEFINED";
	}

	VPU_DRV_PRT(0, "%s _return value: %s\n", error_desc, str);
}

/*----------------------------------------------------------------------------
-   _printPSNR
-  calculate and print frame PSNR
-----------------------------------------------------------------------------*/
static u32 _print_psnr(u8 *a, u8 *b, s32 scanline, s32 wdh, s32 hgt)
{
#ifdef PSNR
	float mse = 0.0;
	u32 tmp, i, j;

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

	if (mse == 0.0) {
		VPU_DRV_PRT(0, "--.-- | ");
	} else {
		mse = 10.0 * log10f(65025.0 / mse);
		VPU_DRV_PRT(0, "%5.2f | ", mse);
	}

	return u32) roundf(mse * 100;
#else
	VPU_DRV_PRT(0, "xx.xx | ");
	return 0;
#endif
}

static int _parameter(struct command_line_s *cml)
{
	/*s32 ret, i;
	char *opt_arg;
	struct argument_s argument;
	s32 status = 0;
	s32 bps_adjust_count = 0; */

	memset(cml, 0, sizeof(struct command_line_s));

	/*cml->input = input;*/
	/*cml->output = output;*/
	cml->first_pic = 0;
	cml->last_pic = 0xffff;
	cml->lum_width_src = 1280;
	cml->lum_height_src = 720;

	cml->width = 1280;	/*output width*/
	cml->height = 720;	/*output height*/
	cml->hor_offset_src = 0;	/*output image horizontal offset*/
	cml->ver_offset_src = 0;	/*output image vertical offset*/

	cml->output_rate_numer = 30;
	cml->output_rate_denom = 1;
	cml->input_rate_numer = 30;
	cml->input_rate_denom = 1;

	cml->level = H264ENC_LEVEL_4_0;
	cml->byte_stream = 1;	/*nal stream:1; byte stream:0;*/

	cml->sei = 0;		/*enable/disable SEI messages.[0]*/

	cml->rotation = 0;
	cml->input_format = H264ENC_YUV420_SEMIPLANAR;
	/*RGB to Y_cb_cr color conversion type---BT.601*/
	cml->color_conversion = 0;
	/*0..1 _video range.*/
	cml->video_range = 0;

	/*_video stabilization. n > 0 enabled [0]*/
	cml->video_stab = 0;

	/*0=OFF, 1=ON _constrained intra pred flag [0]*/
	cml->const_intra_pred = 0;
	/*0..2 _value of disable_deblocking_filter_idc [0]*/
	cml->disable_deblocking = 0;
	/*intra picture rate. [0]*/
	cml->intra_pic_rate = 30;
	/*slice size in macroblocks. should be a multiple of M_bs per row. [0]*/
	cml->mb_per_slice = 0;

	/*0=OFF, 1=_adaptive, 2=ON [0]\n"*/
	cml->trans8x8 = 0;
	/*0=OFF, 1=ON [0]\n"*/
	cml->enable_cabac = 0;
	/*0..2\n");*/
	cml->cabac_init_idc = 0;

	/*_bitrate, 10000..level_max [64000]\n"*/
	cml->bit_per_second = 4 * 1024 * 1024 / 2;
	/*0=OFF, 1=ON _picture rate control. [1]\n"*/
	cml->pic_rc = 0;
	/*0=OFF, 1=ON _mb rc (_check point rc). [1]\n"*/
	cml->mb_rc = 0;
	/*0=OFF, 1=ON HRD conformance. [0]\n"*/
	cml->hrd_conformance = 0;
	/*HRD coded picture buffer size in bits. [0]\n"*/
	cml->cpb_size = 30000000;
	/*GOP length, 1..150 [intra_pic_rate]\n");*/
	cml->gop_length = cml->intra_pic_rate;

	cml->qp_min = 18;
	cml->qp_hdr = 26;
	cml->qp_max = 30;

	/*-3; //_intra QP delta*/
	cml->intra_qp_delta = 4;
	/*0..51, _fixed _intra QP, 0 = disabled. [0]*/
	cml->fixed_intra_qp = 0;
	/*-8..7, MAD based MB QP adjustment, 0 = disabled*/
	cml->mb_qp_adjustment = 4;

	/*SEI _user data file name.\n"*/
	cml->user_data = NULL;
	/* frame:bitrate for adjusting bitrate on the fly. */
	/*cml->bps_adjust = 0;*/
	/*enables PSNR calculation for each frame.\n");*/
	cml->psnr = 0;

	cml->chroma_qp_offset = 2;
	cml->filter_offset_a = 0;
	cml->filter_offset_b = 0;
	/*burst_size*/
	cml->burst = 16;
	/*0=SIGLE, 1=INCR HW bus burst type. [0]*/
	cml->bursttype = 0;
	cml->quarter_pixel_mv = 1;
	cml->test_id = 0;
	/*logic _analyzer trigger at picture*/
	/* trigger_point = -1;*/

	cml->pic_skip = 0;
	/*test_param = cml->test_param = 0;*/

	return 0;
}

static void _close_encoder(_h264_enc_inst encoder)
{
	enum _h264_enc_ret ret;
	struct h264_instance_s *p_enc264;
	p_enc264 = (struct h264_instance_s *)encoder;
	vpu_client_release(p_enc264->asic.regs.socket);

	ret = H264_enc_release(encoder);
	if (ret != H264ENC_OK)
		_print_error_value("H264_enc_release() failed.", ret);
}

static int _open_encoder(struct command_line_s *cml,
	struct h264_instance_s *p_enc)
{
	enum _h264_enc_ret ret;
	struct _h264_enc_config cfg;
	struct _h264_enc_coding_ctrl coding_cfg;
	struct _h264_enc_rate_ctrl rc_cfg;
	struct _h264_enc_pre_processing_cfg pre_proc_cfg;

	_h264_enc_inst encoder;
	struct h264_instance_s *p_enc264;
	u32 vpuid;

	/* encoder initialization */
	if (cml->width == DEFAULT)
		cml->width = cml->lum_width_src;

	if (cml->height == DEFAULT)
		cml->height = cml->lum_height_src;

	/* output_rate_numer */
	if (cml->output_rate_numer == DEFAULT)
		cml->output_rate_numer = cml->input_rate_numer;

	/* output_rate_denom */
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
	if (cml->byte_stream)
		cfg.stream_type = H264ENC_BYTE_STREAM;
	else
		cfg.stream_type = H264ENC_NAL_UNIT_STREAM;

	cfg.level = H264ENC_LEVEL_3;

	if (cml->level != DEFAULT && cml->level != 0)
		cfg.level = (enum _h264_enc_level) cml->level;

	VPU_DRV_PRT(0, "init config: size %dx%d   %d/%d fps  %s P&L %d\n",
		    cfg.width, cfg.height, cfg.frame_rate_num,
		    cfg.frame_rate_denom, stream_type[cfg.stream_type],
		    cfg.level);

	ret = H264_enc_init(&cfg, p_enc);
	if (ret != H264ENC_OK) {
		_print_error_value("H264_enc_init() failed.", ret);
		return -1;
	}

	encoder = (_h264_enc_inst)p_enc;

	/*get socket*/
	p_enc264 = (struct h264_instance_s *)encoder;
	p_enc264->asic.regs.socket = vpu_client_init(VPU_ENC);

	{
		struct vpu_hw_enc_config_t hw_cfg;
		memset(&hw_cfg, 0, sizeof(struct vpu_hw_enc_config_t));
		ret = vpu_client_get_hw_cfg(p_enc264->asic.regs.socket,
					    (RK_U32 *)&hw_cfg, sizeof(hw_cfg));
		if (ret) {
			VPU_DRV_ERR("h264enc # _get _hw_cfg failed\n");
			vpu_client_release(p_enc264->asic.regs.socket);
			return -1;
		}

		if (hw_cfg.reg_size == (164 * 4))
			vpuid = 0x30;
		else
			vpuid = 0x29;
	}

	/*remark vpuid 30 or 29*/
	p_enc264->asic.regs.vpuid = vpuid;

	/* encoder setup: rate control */
	ret = H264_enc_get_rate_ctrl(encoder, &rc_cfg);
	if (ret != H264ENC_OK) {
		_print_error_value("H264_enc_get_rate_ctrl() failed.", ret);
		_close_encoder(encoder);
		return -1;
	} else {
		VPU_DRV_PRT(0, "get rate control:qp %2d [%2d, %2d] %8d bps\n",
			    rc_cfg.qp_hdr, rc_cfg.qp_min, rc_cfg.qp_max,
			    rc_cfg.bit_per_second);
		VPU_DRV_PRT(0, "pic %d mb %d skip %d  hrd %d\n",
			    rc_cfg.picture_rc, rc_cfg.mb_rc,
			    rc_cfg.picture_skip, rc_cfg.hrd);
		VPU_DRV_PRT(0, "cpb_size %d gop_len %d intra_qp_delta %2d\n",
			    rc_cfg.hrd_cpb_size, rc_cfg.gop_len,
			    rc_cfg.intra_qp_delta);

		if (cml->qp_hdr != DEFAULT)
			rc_cfg.qp_hdr = cml->qp_hdr;
		if (cml->qp_min != DEFAULT)
			rc_cfg.qp_min = cml->qp_min;
		if (cml->qp_max != DEFAULT)
			rc_cfg.qp_max = cml->qp_max;
		if (cml->pic_skip != DEFAULT)
			rc_cfg.picture_skip = cml->pic_skip;
		if (cml->pic_rc != DEFAULT)
			rc_cfg.picture_rc = cml->pic_rc;
		if (cml->mb_rc != DEFAULT)
			rc_cfg.mb_rc = cml->mb_rc != 0 ? 1 : 0;
		if (cml->bit_per_second != DEFAULT)
			rc_cfg.bit_per_second = cml->bit_per_second;

		if (cml->hrd_conformance != DEFAULT)
			rc_cfg.hrd = cml->hrd_conformance;

		if (cml->cpb_size != DEFAULT)
			rc_cfg.hrd_cpb_size = cml->cpb_size;

		if (cml->intra_pic_rate != 0)
			rc_cfg.gop_len = MIN(cml->intra_pic_rate, MAX_GOP_LEN);

		if (cml->gop_length != DEFAULT)
			rc_cfg.gop_len = cml->gop_length;

		if (cml->intra_qp_delta != DEFAULT)
			rc_cfg.intra_qp_delta = cml->intra_qp_delta;

		rc_cfg.fixed_intra_qp = cml->fixed_intra_qp;
		rc_cfg.mb_qp_adjustment = cml->mb_qp_adjustment;

		VPU_DRV_PRT(0, "set rate control: qp %2d [%2d, %2d] %8d bps\n",
			    rc_cfg.qp_hdr, rc_cfg.qp_min, rc_cfg.qp_max,
			    rc_cfg.bit_per_second);
		VPU_DRV_PRT(0, "pic %d mb %d skip %d  hrd %d\n",
			    rc_cfg.picture_rc, rc_cfg.mb_rc,
			    rc_cfg.picture_skip, rc_cfg.hrd);
		VPU_DRV_PRT(0, "cpb_size %d gop_len %d intra_qp_delta %2d\n",
			    rc_cfg.hrd_cpb_size, rc_cfg.gop_len,
			    rc_cfg.intra_qp_delta);
		VPU_DRV_PRT(0, "fixed_intra_qp %2d mb_qp_adjustment %d\n",
			    rc_cfg.fixed_intra_qp, rc_cfg.mb_qp_adjustment);

		ret = H264_enc_set_rate_ctrl(encoder, &rc_cfg);
		if (ret != H264ENC_OK) {
			_print_error_value("H264_enc_set_rate_ctrl() failed.",
					   ret);
			_close_encoder(encoder);
			return -1;
		}
	}

	/* _encoder setup: coding control */
	ret = H264_enc_get_coding_ctrl(encoder, &coding_cfg);
	if (ret != H264ENC_OK) {
		_print_error_value("H264_enc_get_coding_ctrl() failed.", ret);
		_close_encoder(encoder);
		return -1;
	} else {
		if (cml->mb_per_slice != DEFAULT)
			coding_cfg.slice_size =
				cml->mb_per_slice / (cfg.width / 16);

		if (cml->const_intra_pred != DEFAULT) {
			if (cml->const_intra_pred != 0)
				coding_cfg.constrained_intra_prediction = 1;
			else
				coding_cfg.constrained_intra_prediction = 0;
		}

		if (cml->disable_deblocking != 0)
			coding_cfg.disable_deblocking_filter = 1;
		else
			coding_cfg.disable_deblocking_filter = 0;

		if ((cml->disable_deblocking != 1) &&
		    ((cml->filter_offset_a != 0) ||
		     (cml->filter_offset_b != 0)))
			coding_cfg.disable_deblocking_filter = 1;

		if (cml->enable_cabac != DEFAULT) {
			coding_cfg.enable_cabac = cml->enable_cabac;
			if (cml->cabac_init_idc != DEFAULT)
				coding_cfg.cabac_init_idc = cml->cabac_init_idc;
		}

		coding_cfg.transform8x8_mode = cml->trans8x8;

		if (cml->video_range != DEFAULT) {
			if (cml->video_range != 0)
				coding_cfg.video_full_range = 1;
			else
				coding_cfg.video_full_range = 0;
		}

		if (cml->sei)
			coding_cfg.sei_messages = 1;
		else
			coding_cfg.sei_messages = 0;

		VPU_DRV_PRT(0, "set coding control:\n");
		VPU_DRV_PRT(0, "SEI %d slice %5d deblocking %d\n",
			    coding_cfg.sei_messages,
			    coding_cfg.slice_size,
			    coding_cfg.disable_deblocking_filter);
		VPU_DRV_PRT(0, "constrained intra %d video range %d\n",
			    coding_cfg.constrained_intra_prediction,
			    coding_cfg.video_full_range);
		VPU_DRV_PRT(0, "cabac %d cabac initial idc %d\n",
			    coding_cfg.enable_cabac,
			    coding_cfg.cabac_init_idc);
		VPU_DRV_PRT(0, "adaptive 8x8 transform %d\n",
			    coding_cfg.transform8x8_mode);

		ret = H264_enc_set_coding_ctrl(encoder, &coding_cfg);
		if (ret != H264ENC_OK) {
			_print_error_value("H264_enc_set_coding_ctrl() failed",
					   ret);
			_close_encoder(encoder);
			return -1;
		}
#ifdef INTERNAL_TEST
		/* _set some values outside the product API for internal
		 * testing purposes */

		H264_enc_set_chroma_qp_index_offset(encoder,
						    cml->chroma_qp_offset);
		VPU_DRV_PRT(0, "_set _chroma_qp_index_offset: %d\n",
			    cml->chroma_qp_offset);

		H264_enc_set_hw_burst_size(encoder, cml->burst);
		VPU_DRV_PRT(0, "_set HW _burst _size: %d\n", cml->burst);
		H264_enc_set_hw_burst_type(encoder, cml->bursttype);
		VPU_DRV_PRT(0, "_set HW _burst _type: %d\n", cml->bursttype);
		if (coding_cfg.disable_deblocking_filter == 1) {
			struct _h264_enc_filter adv_coding;

			H264_enc_get_filter(encoder, &adv_coding);

			adv_coding.disable_deblocking =
				cml->disable_deblocking;

			adv_coding.filter_offset_a = cml->filter_offset_a * 2;
			adv_coding.filter_offset_b = cml->filter_offset_b * 2;

			VPU_DRV_PRT(0, "set filter params:\n");
			VPU_DRV_PRT(0, "disable_deblocking %d\n",
				    adv_coding.disable_deblocking);
			VPU_DRV_PRT(0, "filter_offsetA = %i\n",
				    adv_coding.filter_offset_a);
			VPU_DRV_PRT(0, "filter_offsetB = %i\n",
				    adv_coding.filter_offset_b);

			ret = H264_enc_set_filter(encoder, &adv_coding);
			if (ret != H264ENC_OK) {
				_print_error_value
				    ("H264_enc_set_filter() failed.", ret);
				_close_encoder(encoder);
				return -1;
			}
		}
		if (cml->quarter_pixel_mv != DEFAULT) {
			H264_enc_set_quarter_pixel_mv(encoder,
						      cml->quarter_pixel_mv);
			VPU_DRV_PRT(0, "_set _quarter _pixel MV: %d\n",
				    cml->quarter_pixel_mv);
		}
#endif
	}

	/* _preP setup */
	ret = _h264_enc_get_pre_processing(encoder, &pre_proc_cfg);
	if (ret != H264ENC_OK) {
		_print_error_value("H264_enc_get_pre_processing() failed.",
				   ret);
		_close_encoder(encoder);
		return -1;
	}
	VPU_DRV_PRT(0, "getprep: input %4dx%d : offset %4dx%d :",
		    pre_proc_cfg.orig_width, pre_proc_cfg.orig_height,
		    pre_proc_cfg.x_offset, pre_proc_cfg.y_offset);
	VPU_DRV_PRT(0, " format %d : rotation %d : stab %d : cc %d\n",
		    pre_proc_cfg.input_type, pre_proc_cfg.rotation,
		    pre_proc_cfg.video_stabilization,
		    pre_proc_cfg.color_conversion.type);

	pre_proc_cfg.input_type =
		(enum _h264_enc_picture_type)cml->input_format;
	pre_proc_cfg.rotation = (enum _h264_enc_picture_rotation)cml->rotation;

	pre_proc_cfg.orig_width =
		cml->lum_width_src/*(cml->lum_width_src + 15) & (~0x0F) */;
	pre_proc_cfg.orig_height = cml->lum_height_src;

	if (cml->hor_offset_src != DEFAULT)
		pre_proc_cfg.x_offset = cml->hor_offset_src;
	if (cml->ver_offset_src != DEFAULT)
		pre_proc_cfg.y_offset = cml->ver_offset_src;
	if (cml->video_stab != DEFAULT)
		pre_proc_cfg.video_stabilization = cml->video_stab;
	if (cml->color_conversion != DEFAULT)
		pre_proc_cfg.color_conversion.type =
			cml->color_conversion;
	if (pre_proc_cfg.color_conversion.type ==
	    H264ENC_RGBTOYUV_USER_DEFINED) {
		pre_proc_cfg.color_conversion.coeff_a = 20000;
		pre_proc_cfg.color_conversion.coeff_b = 44000;
		pre_proc_cfg.color_conversion.coeff_c = 5000;
		pre_proc_cfg.color_conversion.coeff_e = 35000;
		pre_proc_cfg.color_conversion.coeff_f = 38000;
	}

	VPU_DRV_PRT(0, "set prep: input %4dx%d : offset %4dx%d :",
		    pre_proc_cfg.orig_width, pre_proc_cfg.orig_height,
		    pre_proc_cfg.x_offset, pre_proc_cfg.y_offset);
	VPU_DRV_PRT(0, " format %d : rotation %d : stab %d : cc %d\n",
		    pre_proc_cfg.input_type, pre_proc_cfg.rotation,
		    pre_proc_cfg.video_stabilization,
		    pre_proc_cfg.color_conversion.type);

	ret = H264_enc_set_pre_processing(encoder, &pre_proc_cfg);
	if (ret != H264ENC_OK) {
		_print_error_value("H264_enc_set_pre_processing() failed.",
				   ret);
		_close_encoder(encoder);
		return -1;
	}
	return 0;
}

static int pv_rkavcencoder_init(struct rk_vcodec_ctx *ctx,
				struct vpu_enc_param *enc_parms,
				uint8_t *a_out_buffer,
				uint32_t *a_output_length)
{
	struct rk_avc_encoder *enc = ctx_to_codec(ctx, struct rk_avc_encoder);

	struct command_line_s *cml = &enc->cmdl;
	enum _h264_enc_ret ret;
	_h264_enc_inst encoder = (_h264_enc_inst)&enc->h264enc_inst;
	struct h264_instance_s *enc_inst = (struct h264_instance_s *)encoder;
	/*u32 vpuid = 0x30; */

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
	cml->sei = enc_parms->sei;
	cml->trans8x8 = enc_parms->trans8x8;
	cml->cpb_size = enc_parms->cpb_size;
	cml->mb_rc = enc_parms->mb_rc;
	cml->pic_rc = enc_parms->pic_rc;
	cml->qp_max = enc_parms->qp_max;
	cml->qp_min = enc_parms->qp_min;
	if (enc_parms->intra_pic_rate > 1)
		cml->intra_pic_rate = enc_parms->intra_pic_rate;
	VPU_DRV_DBG
	    ("cabacint_idc %d enabla_cabac %d intra_pic_rate %d",
	     cml->cabac_init_idc, cml->enable_cabac, cml->intra_pic_rate);
	cml->input_format = enc_parms->input_format;

	if (_open_encoder(cml, &enc->h264enc_inst) != 0) {
		VPU_DRV_PRT(0, "open encoder failure\n");
		return -1;
	}

	/* set the test ID for internal testing,
	 * the SW must be compiled with testing flags */
	H264_enc_set_test_id(encoder, enc->cmdl.test_id);

	/* _allocate input and output buffers */
	if (_alloc_res(ctx) != 0) {
		VPU_DRV_PRT(0, "failed to allocate the external resources!\n");
		_free_res(ctx);
		_close_encoder(encoder);
		return -1;
	}
	/*h264encode init*/
	enc->enc_in.p_nalu_size_buf = NULL;
	enc->enc_in.nalu_size_buf_size = 0;

	enc->enc_in.p_out_buf = enc->outbuf_mem.vir_addr;
	enc->enc_in.bus_out_buf = enc->outbuf_mem.phy_addr;
	enc->enc_in.out_buf_size = enc->outbuf_mem.size;

	/* allocate memory for NAL unit size buffer, optional */

	enc->enc_in.nalu_size_buf_size = NALU_TABLE_SIZE * sizeof(u32);
	enc->enc_in.p_nalu_size_buf =
	    kzalloc(enc->enc_in.nalu_size_buf_size, GFP_KERNEL);

	vpu_mem_invalidate(&enc->outbuf_mem);

	if (!enc->enc_in.p_nalu_size_buf)
		VPU_DRV_PRT
		    (0, "WARNING! failed to allocate NAL unit size buffer.\n");

	/* source image size */
	if (cml->input_format <= 1)
		enc->src_img_size = cml->lum_width_src * cml->lum_height_src +
		    2 * (((cml->lum_width_src + 1) >> 1) *
			 ((cml->lum_height_src + 1) >> 1));
	else if (cml->input_format <= 9)
		/* 422 YUV or 16-bit RGB */
		enc->src_img_size =
		    cml->lum_width_src * cml->lum_height_src * 2;
	else
		/* 32-bit RGB */
		enc->src_img_size =
		    cml->lum_width_src * cml->lum_height_src * 4;

	if (enc_parms->profile_idc == 66 || enc_parms->profile_idc == 77 ||
	    enc_parms->profile_idc == 100)
		enc_inst->seq_parameter_set.profile_idc =
		    enc_parms->profile_idc;
	if (enc_parms->level == 41 || enc_parms->level == 40 ||
	    enc_parms->level == 32 || enc_parms->level == 31 ||
	    enc_parms->level == 30 || enc_parms->level == 22 ||
	    enc_parms->level == 21 || enc_parms->level == 20 ||
	    enc_parms->level == 13 || enc_parms->level == 12 ||
	    enc_parms->level == 11 || enc_parms->level == 99 ||
	    enc_parms->level == 10)
		enc_inst->seq_parameter_set.level_idc = enc_parms->level;

	/* start stream */
	ret = H264_enc_strm_start(encoder, &enc->enc_in, &enc->enc_out);
	if (ret != H264ENC_OK) {
		_print_error_value("H264_enc_strm_start() failed.", ret);
		return -1;
	}

	/* fout = fopen(cml->output, "wb"); */

#ifdef ENC_DEBUG

	fp = fopen("/mnt/storage/test_dec.yuv", "rb");
	if (fp == NULL) {
		VPU_DRV_PRT(0, "_failed to create the output file.\n");
		return -1;
	}
	/* fp1 = fopen("/mnt/flash/_h264enc.yuv", "wb+");
	   if(fp1 == NULL)
	   {
	   VPU_DRV_PRT(0,  "_failed to create the output file.\n");
	   return -1;
	   } */

#ifdef VIDEOSTAB_ENABLED
	vpu_mem_invalidate(&enc->picture_mem);
	fread(enc->picture_mem.vir_addr, 1, 1280 * 720 * 3 / 2, fp);
	vpu_mem_clean(&enc->picture_mem);
#endif

#endif

	/* _write_strm(fout, enc->outbuf_mem.vir_addr,
	   enc_out.stream_size, 0);*/

	vpu_mem_clean(&enc->outbuf_mem);
	vpu_mem_invalidate(&enc->outbuf_mem);
	memcpy(a_out_buffer, (uint8_t *)(enc->outbuf_mem.vir_addr + 1),
	       (enc->enc_out.stream_size - 4));
	*a_output_length = enc->enc_out.stream_size - 4;

#ifdef ENC_DEBUG
	/*fwrite( enc->outbuf_mem.vir_addr, 1, enc_out.stream_size, fp);*/
#endif
	/*if(cml->byte_stream == 0) {
		_write_nal_sizes_to_file(nal_sizes_file,
		enc->enc_in.p_nalu_size_buf,
			    enc->enc_in.nalu_size_buf_size);
	}*/

	enc->stream_size += enc->enc_out.stream_size;

	H264_enc_get_rate_ctrl(encoder, &enc->rc);

	/* _allocate a buffer for user data and read data from file */
	/* p_user_data = _read_user_data(encoder, cml->user_data);*/

	VPU_DRV_PRT(0, "\n");
	VPU_DRV_PRT(0, "input | pic | QP | type |  BR avg  | bytecnt(inst) |");
	if (cml->psnr)
		VPU_DRV_PRT(0, " PSNR  | NALU sizes\n");
	else
		VPU_DRV_PRT(0, " NALU sizes\n");

	VPU_DRV_PRT(0, "--------------------------------------------------\n");
	VPU_DRV_PRT(0, "      |     | %2d | HDR  |          | %7i %6i | ",
		    enc->rc.qp_hdr, enc->stream_size,
		    enc->enc_out.stream_size);
	if (cml->psnr)
		VPU_DRV_PRT(0, "      | ");
	/*_print_nal_sizes(enc->enc_in.p_nalu_size_buf,
	  (u8 *) enc->outbuf_mem.vir_addr,*/
	/*enc_out.stream_size, cml->byte_stream);*/
	VPU_DRV_PRT(0, "\n");

	/* _setup encoder input */
	{
		u32 w = (cml->lum_width_src + 15) & (~0x0f);

		enc->enc_in.bus_luma = enc->picture_mem.phy_addr;

		if (!vpu_mem_judge_iommu()) {
			enc->enc_in.bus_chroma_u =
			    enc->enc_in.bus_luma + (w * cml->lum_height_src);
			enc->enc_in.bus_chroma_v =
			    enc->enc_in.bus_chroma_u +
			    (((w + 1) >> 1) * ((cml->lum_height_src + 1) >> 1));
		} else {
			enc->enc_in.bus_chroma_u =
			    enc->enc_in.bus_luma |
				((w * cml->lum_height_src) << 10);
			enc->enc_in.bus_chroma_v =
			    enc->enc_in.bus_chroma_u +
			    ((((w + 1) >> 1) * ((cml->lum_height_src +
						 1) >> 1)) << 10);
		}
	}

	/* _first frame is always intra with time increment = 0 */
	enc->enc_in.coding_type = H264ENC_INTRA_FRAME;
	enc->enc_in.time_increment = 0;

	enc->enc_in.bus_luma_stab = enc->picture_stab_mem.phy_addr;

	enc->intra_period_cnt = cml->intra_pic_rate;
	VPU_DRV_DBG("init intra_period_cnt %d", enc->intra_period_cnt);

	enc->_inframe_cnt = 0;
	enc->preframnum = -1;

	return 0;
}

static int pv_rkavcencoder_oneframe(struct rk_vcodec_ctx *ctx,
				    uint8_t *a_out_buffer,
				    uint32_t *a_output_length,
				    RK_U32 in_y_addr, RK_U32 in_uv_addr,
				    RK_U32 in_v_addr,
				    uint32_t *a_out_time_stamp,
				    bool *a_sync_flag)
{
	struct rk_avc_encoder *enc = ctx_to_codec(ctx, struct rk_avc_encoder);
	enum _h264_enc_ret ret;
	struct command_line_s *cml = &enc->cmdl;
	/*int i; */
	_h264_enc_inst encoder = (_h264_enc_inst)&enc->h264enc_inst;

	/* _main encoding loop */
	if (1) {
		if (h264enc_framerate_scale
		    (ctx, cml->input_rate_numer, cml->framerateout)) {
			/*scale framerate*/
			*a_output_length = 0;	/*skip curr frame*/
			ret = H264ENC_OK;
			return ret;
		}

#ifdef ENC_DEBUG
		vpu_mem_invalidate(&enc->picture_stab_mem);
		fread(enc->picture_stab_mem.vir_addr, 1, 1280 * 720 * 3 / 2,
		      fp);
		vpu_mem_clean(&enc->picture_stab_mem);
#endif

#ifdef VIDEOSTAB_ENABLED
		if (frame_cnt & 1) {
			enc->enc_in.bus_luma = enc->picture_stab_mem.phy_addr;
			enc->enc_in.bus_luma_stab = enc->picture_mem.phy_addr;
		} else {
			enc->enc_in.bus_luma = enc->picture_mem.phy_addr;
			enc->enc_in.bus_luma_stab =
				enc->picture_stab_mem.phy_addr;
		}

		{
			u32 w = (cml->lum_width_src + 15) & (~0x0f);
			if (!vpu_mem_judge_iommu()) {
				enc->enc_in.bus_chroma_u =
				    enc->enc_in.bus_luma +
				    (w * cml->lum_height_src);
				enc->enc_in.bus_chroma_v =
				    enc->enc_in.bus_chroma_u +
				    (((w + 1) >> 1) * ((cml->lum_height_src +
							1) >> 1));
			} else {
				enc->enc_in.bus_chroma_u =
				    enc->
				    enc_in.bus_luma | ((w * cml->lum_height_src)
						       << 10);
				enc->enc_in.bus_chroma_v =
				    enc->enc_in.bus_chroma_u +
				    ((((w + 1) >> 1) * ((cml->lum_height_src +
							 1) >> 1)) << 10);
			}
		}
#else
		{
			enc->enc_in.bus_luma = in_y_addr;
			enc->enc_in.bus_chroma_u = in_uv_addr;
			enc->enc_in.bus_chroma_v = in_v_addr;
		}
#endif

		/* _select frame type */

		*a_sync_flag = 0;

		if ((cml->intra_pic_rate != 0) &&
		    (enc->intra_period_cnt >= cml->intra_pic_rate))
			enc->enc_in.coding_type = H264ENC_INTRA_FRAME;
		else
			enc->enc_in.coding_type = H264ENC_PREDICTED_FRAME;

		if (enc->enc_in.coding_type == H264ENC_INTRA_FRAME)
			enc->intra_period_cnt = 0;

		ret =
		    H264_enc_strm_encode(encoder, &enc->enc_in, &enc->enc_out);

		H264_enc_get_rate_ctrl(encoder, &enc->rc);

		enc->stream_size += enc->enc_out.stream_size;

		switch (ret) {
		case H264ENC_FRAME_READY:

			VPU_DRV_PRT(0, "%5i| %3i | %2i | %s | %8u | %7i %6i |",
				    enc->next, enc->frame_cnt, enc->rc.qp_hdr,
				    enc->enc_out.coding_type ==
				    H264ENC_INTRA_FRAME ? " I  " : enc->
				    enc_out.coding_type ==
				    H264ENC_PREDICTED_FRAME ? " P  " : "skip",
				    enc->bitrate, enc->stream_size,
				    enc->enc_out.stream_size);
			if (enc->enc_out.coding_type == H264ENC_INTRA_FRAME)
				*a_sync_flag = 1;

			if (cml->psnr) {
				struct h264_instance_s *enc_inst =
					(struct h264_instance_s *)encoder;
				struct reg_values_s *regs =
					&enc_inst->asic.regs;
				u8 *t1 = (u8 *)(regs->input_lum_base +
						regs->input_luma_base_offset);
				u8 *t2 =
				    (u8 *)(regs->internal_image_lum_base_r);
				enc->psnr = _print_psnr(t1, t2,
							cml->lum_width_src,
							cml->width,
							cml->height);
			}
			if (enc->psnr) {
				enc->psnr_sum += enc->psnr;
				enc->psnr_cnt++;
			}
			VPU_DRV_PRT(0, "\n");
			/*vpu_mem_clean(&enc->outbuf_mem);*/

			vpu_mem_invalidate(&enc->outbuf_mem);
			memcpy(a_out_buffer,
			       (uint8_t *)(enc->outbuf_mem.vir_addr + 1),
			       (enc->enc_out.stream_size - 4));
			*a_output_length = enc->enc_out.stream_size - 4;
			VPU_DRV_PRT(0, "enc_out.stream_size = 0x%x\n",
				    enc->enc_out.stream_size);

			break;

		case H264ENC_OUTPUT_BUFFER_OVERFLOW:
			VPU_DRV_PRT(0,
				    "%5i | %3i | %2i | %s | %8u | %7i %6i |\n",
				    enc->next, enc->frame_cnt, enc->rc.qp_hdr,
				    "lost", enc->bitrate, enc->stream_size,
				    enc->enc_out.stream_size);
			break;

		default:
			_print_error_value("H264_enc_strm_encode() failed.",
					   ret);
			/* _for debugging, can be removed */
			/*_write_strm(fout, enc->outbuf_mem.vir_addr,
			  enc_out.stream_size, 0);*/
			/* _we try to continue encoding the next frame */
			break;
		}

		enc->enc_in.time_increment = cml->output_rate_denom;

		enc->frame_cnt++;

		if (enc->enc_out.coding_type != H264ENC_NOTCODED_FRAME) {
			enc->intra_period_cnt++;
			enc->coded_frame_cnt++;
		}
	} else {
		return -10;
	}

	return ret;
}

static int _h264enc_set_input_format(struct rk_vcodec_ctx *ctx,
				     enum _h264_enc_picture_type input_format)
{
	struct rk_avc_encoder *enc = ctx_to_codec(ctx, struct rk_avc_encoder);
	struct _h264_enc_pre_processing_cfg pre_proc_cfg;
	enum _h264_enc_ret ret;

	_h264_enc_inst encoder = (_h264_enc_inst)&enc->h264enc_inst;

	ret = _h264_enc_get_pre_processing(encoder, &pre_proc_cfg);
	if (ret != H264ENC_OK) {
		_print_error_value("H264_enc_get_pre_processing() failed.",
				   ret);
		return -1;
	}
	if (input_format != pre_proc_cfg.input_type)
		enc->intra_period_cnt = enc->cmdl.intra_pic_rate;
	pre_proc_cfg.input_type = (enum _h264_enc_picture_type) input_format;
	ret = H264_enc_set_pre_processing(encoder, &pre_proc_cfg);
	if (ret != H264ENC_OK) {
		_print_error_value("H264_enc_set_pre_processing() failed.",
				   ret);
		return -1;
	}

	return 0;
}

static void pv_rkavcencoder_getconfig(struct rk_vcodec_ctx *ctx,
				      struct vpu_enc_param *enc_parms)
{
	struct rk_avc_encoder *enc = ctx_to_codec(ctx, struct rk_avc_encoder);
	struct h264_instance_s *p_enc_inst = &enc->h264enc_inst;
	struct _h264_enc_coding_ctrl p_code_params;
	H264_enc_get_coding_ctrl(&enc->h264enc_inst, &p_code_params);
	H264_enc_get_rate_ctrl(&enc->h264enc_inst, &enc->rc);

	enc_parms->width = enc->cmdl.lum_width_src;
	enc_parms->height = enc->cmdl.lum_height_src;
	enc_parms->bit_per_second = enc->rc.bit_per_second;
	enc_parms->frmrate_numer = p_enc_inst->rate_control.out_rate_num;
	enc_parms->frmrate_denom = p_enc_inst->rate_control.out_rate_denom;
	enc_parms->sei = p_code_params.sei_messages;
	enc_parms->trans8x8 = enc->cmdl.trans8x8;
	enc_parms->cpb_size = enc->rc.hrd_cpb_size;
	enc_parms->mb_rc = enc->rc.mb_rc;
	enc_parms->pic_rc = enc->rc.picture_rc;
	enc_parms->qp_max = enc->rc.qp_max;
	enc_parms->qp_min = enc->rc.qp_min;
	enc_parms->intra_pic_rate = enc->cmdl.intra_pic_rate;
	enc_parms->input_format = enc->cmdl.input_format;
}

static void pv_rkavcencoder_setconfig(struct rk_vcodec_ctx *ctx,
				      struct vpu_enc_param *enc_parms)
{
	struct rk_avc_encoder *enc = ctx_to_codec(ctx, struct rk_avc_encoder);
	struct h264_instance_s *p_enc_inst = &enc->h264enc_inst;
	u32 testid = 0;
	int ret;
	struct h264_virtual_buffer_s *vb = NULL;

	/*VPU_DRV_ERR("pv_rkavcencoder_setconfig");*/
	/*enc->cmdl.hrd_conformance = vpug->rc_mode;*/

	H264_enc_get_rate_ctrl(&enc->h264enc_inst, &enc->rc);
	/*VPU_DRV_ERR("rc bitrate w %d h %d bitrate %d rc %d fps %d "
	  "qphdr %d qpmax %d qpmin %d intraqp %d fixintraqp %d",
	vpug->width,vpug->height,vpug->bit_rate,vpug->rc_mode,
	vpug->framerate,rc.qp_hdr,rc.qp_min,rc.qp_max,rc.intra_qp_delta ,
	rc.fixed_intra_qp);*/

	enc->rc.hrd_cpb_size = enc_parms->cpb_size;
	enc->rc.bit_per_second = enc_parms->bit_per_second;
	enc->rc.hrd = 0; /*not use hrd when set bitrate*/
	enc->rc.mb_rc = enc_parms->mb_rc;
	enc->rc.picture_rc = enc_parms->pic_rc;
	enc->rc.qp_hdr = enc->cmdl.qp_hdr;
	enc->rc.qp_min = enc_parms->qp_min;
	enc->rc.qp_max = enc_parms->qp_max;
	p_enc_inst->rate_control.out_rate_num = enc_parms->frmrate_numer;
	p_enc_inst->rate_control.out_rate_num = enc_parms->frmrate_denom;

	vb = &p_enc_inst->rate_control.virtual_buffer;

	{
		ret = H264_enc_set_rate_ctrl(&enc->h264enc_inst, &enc->rc);
		vb->virtual_bit_cnt = 0;
		vb->real_bit_cnt = 0;
		vb->pic_time_inc = 0;
		vb->time_scale = enc_parms->frmrate_numer /
			enc_parms->frmrate_denom;
		enc->enc_in.time_increment = 0;
	}

	VPU_DRV_PRT(0, "w %d h %d bitrate %d rc %d fps %d / %d qpmax %d",
		    enc_parms->width,
		    enc_parms->height,
		    enc_parms->bit_per_second,
		    enc_parms->mb_rc || enc_parms->pic_rc,
		    enc_parms->frmrate_numer,
		    enc_parms->frmrate_denom,
		    enc_parms->qp_max);
	VPU_DRV_PRT(0, "qpmin %d intraqp %d ret %d fixintraqp %d",
		    enc_parms->qp_min,
		    enc->cmdl.intra_qp_delta,
		    ret,
		    enc->cmdl.fixed_intra_qp);
	VPU_DRV_PRT(0, " testid %d vpug->enabla_cabac %d",
		    testid, enc->cmdl.enable_cabac);
}

static int h264enc_framerate_scale(struct rk_vcodec_ctx *ctx, int inframerate,
				   int outframerate)
{
	struct rk_avc_encoder *enc = ctx_to_codec(ctx, struct rk_avc_encoder);
	int curframenum, ret = 1;
	/*VPU_DRV_PRT(0, "inframerate=%d, outframerate=%d\n",
	  inframerate, outframerate);*/
	if (outframerate <= 0 || outframerate > 30)
		/*check outframerate*/
		return 0;

	if (inframerate <= outframerate)
		return 0;

	curframenum = ((enc->_inframe_cnt * (outframerate << 8))
		       / inframerate) >> 8;

	enc->_inframe_cnt++;

	if (curframenum != enc->preframnum) {
		ret = 0;
		enc->preframnum = curframenum;
	}

	return ret;
}

static int _alloc_res(struct rk_vcodec_ctx *ctx)
{
	s32 ret;
	u32 picture_size;
	u32 outbuf_size;

	struct rk_avc_encoder *enc = ctx_to_codec(ctx, struct rk_avc_encoder);

	struct command_line_s *cml = &enc->cmdl;

	if (cml->input_format <= 1) {
		/* _input picture in planar YUV 4:2:0 format */
		picture_size =
		    ((cml->lum_width_src +
		      15) & (~15)) * cml->lum_height_src * 3 / 2;
	} else if (cml->input_format <= 9) {
		/* _input picture in YUYV 4:2:2 or 16-bit RGB format */
		picture_size =
		    ((cml->lum_width_src +
		      15) & (~15)) * cml->lum_height_src * 2;
	} else {
		/* _input picture in 32-bit RGB format */
		picture_size =
		    ((cml->lum_width_src +
		      15) & (~15)) * cml->lum_height_src * 4;
	}

	VPU_DRV_PRT(0, "_input %dx%d encoding at %dx%d\n", cml->lum_width_src,
		    cml->lum_height_src, cml->width, cml->height);

	enc->picture_mem.vir_addr = NULL;
	enc->outbuf_mem.vir_addr = NULL;
	enc->picture_stab_mem.vir_addr = NULL;

	/* _here we use the EWL instance directly from the encoder
	 * because it is the easiest way to allocate the linear memories */
	ret = vpu_malloc_linear(&enc->picture_mem, picture_size);
	if (ret != EWL_OK) {
		VPU_DRV_PRT(0, "_failed to allocate input picture!\n");
		enc->picture_mem.vir_addr = NULL;
		return 1;
	}

	if (cml->video_stab > 0) {
		ret = vpu_malloc_linear(&enc->picture_stab_mem, picture_size);
		if (ret != EWL_OK) {
			VPU_DRV_PRT(0,
				    "failed to allocate stab input pic\n");
			enc->picture_stab_mem.vir_addr = NULL;
			return 1;
		}
	}

	outbuf_size = (1024 * 1024 * 2);

	ret = vpu_malloc_linear(&enc->outbuf_mem, outbuf_size);
	if (ret != EWL_OK) {
		VPU_DRV_PRT(0, "_failed to allocate output buffer!\n");
		enc->outbuf_mem.vir_addr = NULL;
		return 1;
	}

	VPU_DRV_PRT(0, "_input buffer size:          %d bytes\n",
		    enc->picture_mem.size);
	VPU_DRV_PRT(0, "_input buffer bus address:   0x%08x\n",
		    enc->picture_mem.phy_addr);
	VPU_DRV_PRT(0, "_input buffer user address:  0x%08x\n",
		    (u32) enc->picture_mem.vir_addr);
	VPU_DRV_PRT(0, "_output buffer size:         %d bytes\n",
		    enc->outbuf_mem.size);
	VPU_DRV_PRT(0, "_output buffer bus address:  0x%08x\n",
		    enc->outbuf_mem.phy_addr);
	VPU_DRV_PRT(0, "_output buffer user address: 0x%08x\n",
		    (u32) enc->outbuf_mem.vir_addr);

	return 0;
}

static int pv_rkavcencoder_deinit(struct rk_vcodec_ctx *ctx)
{
	struct rk_avc_encoder *enc = ctx_to_codec(ctx, struct rk_avc_encoder);
	enum _h264_enc_ret ret;
	/*command_line_s * cml = &enc->cmdl; */
	_h264_enc_inst encoder = (_h264_enc_inst)&enc->h264enc_inst;
	/* _end stream */
#ifdef ENC_DEBUG
	if (fp) {
		fclose(fp);
		fp = NULL;
	}
	if (fp1) {
		fclose(fp1);
		fp1 = NULL;
	}
#endif

	ret = H264_enc_strm_end(encoder, &enc->enc_in, &enc->enc_out);
	_close_encoder(encoder);
	if (ret != H264ENC_OK) {
		_print_error_value("H264_enc_strm_end() failed.", ret);
	} else {
		enc->stream_size += enc->enc_out.stream_size;
		VPU_DRV_PRT(0, "     |     |    | END  |         | %7i %6i | ",
			    enc->stream_size, enc->enc_out.stream_size);
	}
	_free_res(ctx);
	return 0;
}

static int32_t pv_rkavcencoder_perform(struct rk_vcodec_ctx *ctx, int32_t cmd,
				       void *data_in, void *data_out)
{
	int32_t ret = 0;

	switch (cmd) {
	case VPU_API_ENC_SETCFG:
		{
			pv_rkavcencoder_setconfig(ctx, data_in);
		}
		break;
	case VPU_API_ENC_GETCFG:
		{
			pv_rkavcencoder_getconfig(ctx, data_out);
		}
		break;
	case VPU_API_ENC_SETFORMAT:
		ret = _h264enc_set_input_format
			(ctx, *(enum _h264_enc_picture_type *)data_in);
		break;
	default:
		VPU_DRV_ERR("unknown cmd %d\n", cmd);
		ret = -EINVAL;
	}

	return ret;
}

static struct rk_venc_ops avc_enc_ops = {
	.init = pv_rkavcencoder_init,
	.enc_oneframe = pv_rkavcencoder_oneframe,
	.deinit = pv_rkavcencoder_deinit,
	.perform = pv_rkavcencoder_perform,
};

static struct rk_vcodec_ctx *rk_avc_encoder_alloc_ctx(void)
{
	struct rk_avc_encoder *enc =
	    kzalloc(sizeof(struct rk_avc_encoder), GFP_KERNEL);

	if (enc == NULL) {
		VPU_DRV_ERR("allocate decoder context failed\n");
		return NULL;
	}

	enc->ctx.enc_ops = &avc_enc_ops;

	return &enc->ctx;
}

static void rk_avc_encoder_free_ctx(struct rk_vcodec_ctx *ctx)
{
	struct rk_avc_encoder *enc = ctx_to_codec(ctx, struct rk_avc_encoder);

	kfree(enc->enc_in.p_nalu_size_buf);

	kfree(enc);
}

static struct vpu_component_ops avc_enc_comp_ops = {
	.alloc_ctx = rk_avc_encoder_alloc_ctx,
	.free_ctx = rk_avc_encoder_free_ctx,
};

static struct vpu_component avc_enc_comp = {
	.type = VIDEO_WORK_TYPE_H264_ENC,
	.ops = &avc_enc_comp_ops,
};

static int __init vpu_avc_enc_component_init(void)
{
	return vpu_component_register(&avc_enc_comp);
}

static void __exit vpu_avc_enc_component_exit(void)
{
	vpu_component_unregister(&avc_enc_comp);
}

late_initcall(vpu_avc_enc_component_init);
module_exit(vpu_avc_enc_component_exit);
