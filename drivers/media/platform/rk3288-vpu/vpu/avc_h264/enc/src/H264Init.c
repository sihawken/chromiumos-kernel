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
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "../include/H264Init.h"
#include "../include/enccommon.h"
#include "../include/ewl.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/
#define H264ENC_MIN_ENC_WIDTH		96
#define H264ENC_MAX_ENC_WIDTH		1920
#define H264ENC_MIN_ENC_HEIGHT		96
#define H264ENC_MAX_ENC_HEIGHT		1920

#define H264ENC_MAX_MBS_PER_PIC		8160 /* 1920x1088 */

#define H264ENC_MAX_LEVEL		41

#define H264ENC_DEFAULT_QP		26

/*----------------------------------------------------------------------------
    4. local function prototypes
-----------------------------------------------------------------------------*/
static enum bool_e _set_parameter(struct h264_instance_s *inst,
			     const struct _h264_enc_config *p_enc_cfg);
static enum bool_e _check_parameter(const struct  h264_instance_s *inst);

/*----------------------------------------------------------------------------
-
-    H264_check_cfg
-
-    function checks that the configuration is valid.
-
-    input   p_enc_cfg _pointer to configuration structure.
-
-    return  ENCHW_OK   the configuration is valid.
-            ENCHW_NOK  some of the parameters in configuration are not valid.
-
-----------------------------------------------------------------------------*/
enum bool_e _h264_check_cfg(const struct _h264_enc_config *p_enc_cfg)
{
	ASSERT(p_enc_cfg);

	if ((p_enc_cfg->stream_type != H264ENC_BYTE_STREAM) &&
	    (p_enc_cfg->stream_type != H264ENC_NAL_UNIT_STREAM))
		return ENCHW_NOK;

	/* _encoded image width limits, multiple of 4 */
	if (p_enc_cfg->width < H264ENC_MIN_ENC_WIDTH ||
	    p_enc_cfg->width > H264ENC_MAX_ENC_WIDTH ||
	    (p_enc_cfg->width & 0x3) != 0)
		return ENCHW_NOK;

	/* _encoded image height limits, multiple of 2 */
	if (p_enc_cfg->height < H264ENC_MIN_ENC_HEIGHT ||
	    p_enc_cfg->height > H264ENC_MAX_ENC_HEIGHT ||
	    (p_enc_cfg->height & 0x1) != 0)
		return ENCHW_NOK;

	/* total macroblocks per picture limit */
	if (((p_enc_cfg->height + 15) / 16) * ((p_enc_cfg->width + 15) / 16) >
	    H264ENC_MAX_MBS_PER_PIC) {
		return ENCHW_NOK;
	}

	/* _check frame rate */
	if (p_enc_cfg->frame_rate_num < 1 ||
	    p_enc_cfg->frame_rate_num > ((1 << 16) - 1))
		return ENCHW_NOK;

	if (p_enc_cfg->frame_rate_denom < 1)
		return ENCHW_NOK;

	/* special allowal of 1000/1001, 0.99 fps by customer request */
	if (p_enc_cfg->frame_rate_denom > p_enc_cfg->frame_rate_num &&
	    !(p_enc_cfg->frame_rate_denom == 1001 &&
	      p_enc_cfg->frame_rate_num == 1000)) {
		return ENCHW_NOK;
	}

	/* check level */
	if ((p_enc_cfg->level > H264ENC_MAX_LEVEL) &&
	    (p_enc_cfg->level != H264ENC_LEVEL_1_b)) {
		return ENCHW_NOK;
	}

	return ENCHW_OK;
}

/*----------------------------------------------------------------------------
-
-  H264_init
-
-  function initializes the _encoder and create new encoder instance.
-
-  input   p_enc_cfg     _encoder configuration.
-          inst_addr    _pointer to instance will be stored in this address
-
-  return  H264ENC_OK
-          H264ENC_MEMORY_ERROR
-          H264ENC_EWL_ERROR
-          H264ENC_EWL_MEMORY_ERROR
-          H264ENC_INVALID_ARGUMENT
-
-----------------------------------------------------------------------------*/
enum _h264_enc_ret _h264_init(const struct _h264_enc_config *p_enc_cfg,
	struct h264_instance_s *pinst)
{
	struct h264_instance_s *inst = pinst;
	/*const void *ewl = NULL;*/

	enum _h264_enc_ret ret = H264ENC_OK;
	struct _ewl_init_param_t param;

	ASSERT(p_enc_cfg);
	/*ASSERT(inst_addr);*/

	/* *inst_addr = NULL;*/

	param.client_type = EWL_CLIENT_TYPE_H264_ENC;

	/* init EWL */
	/*if((ewl = EWL_init(&param)) == NULL)
		return H264ENC_EWL_ERROR; */

	/* _encoder instance */
	/*inst = (h264_instance_s *)malloc(sizeof(h264_instance_s));

	if(inst == NULL) {
		ret = H264ENC_MEMORY_ERROR;
		goto err;
	} */

	/* default values */
	_h264_seq_parameter_set_init(&inst->seq_parameter_set);
	_h264_pic_parameter_set_init(&inst->pic_parameter_set);
	H264_slice_init(&inst->slice);

	/* set parameters depending on user config */
	if (_set_parameter(inst, p_enc_cfg) != ENCHW_OK) {
		ret = H264ENC_INVALID_ARGUMENT;
		goto err;
	}

	/* check and init the rest of parameters */
	if (_check_parameter(inst) != ENCHW_OK) {
		ret = H264ENC_INVALID_ARGUMENT;
		goto err;
	}

	if (inst->asic.regs.vpuid == 0x30) {
		if (_h264_init_rc_new(&inst->rate_control) != ENCHW_OK)
			return H264ENC_INVALID_ARGUMENT;
	} else {
		if (_h264_init_rc(&inst->rate_control) != ENCHW_OK)
			return H264ENC_INVALID_ARGUMENT;
	}

	/* initialize ASIC */
	inst->asic.ewl = NULL;	/*ewl;*/
	(void)_enc_asic_controller_init(&inst->asic);

	/* allocate internal SW/HW shared memories */
	if (_enc_asic_mem_alloc_V2(&inst->asic,
				   (u32) inst->pre_process.lum_width,
				   (u32) inst->pre_process.lum_height,
				   ASIC_H264) != ENCHW_OK) {
		ret = H264ENC_EWL_MEMORY_ERROR;
		goto err;
	}
	/* *inst_addr = inst;*/

	/* init VUI */
	{
		const struct h264_virtual_buffer_s *vb =
		    &inst->rate_control.virtual_buffer;

		_h264_sps_set_vui_timig_info(&inst->seq_parameter_set,
					     vb->time_scale, vb->units_in_tic);
	}

	if (inst->seq_parameter_set.level_idc >= 31)
		inst->asic.regs.h264_inter4x4_disabled = 1;
	else
		inst->asic.regs.h264_inter4x4_disabled = 0;

	/* _when resolution larger than 720p = 3600 macroblocks
	 * there is not enough time to do 1/4 pixel ME */
	if (inst->mb_per_frame > 3600)
		inst->asic.regs.disable_quarter_pixel_mv = 1;
	else
		inst->asic.regs.disable_quarter_pixel_mv = 0;

	inst->asic.regs.skip_penalty = 1;

	return ret;

err:
	/*if(inst != NULL)
	   free(inst); */
	/*if(ewl != NULL)
	   (void) EWL_release(ewl); */
	return ret;
}

/*----------------------------------------------------------------------------
-
-    H264_shutdown
-
-    function frees the encoder instance.
-
-    input   h264_instance_s *    pointer to the encoder instance to be freed.
-                            after this the pointer is no longer valid.
-
-----------------------------------------------------------------------------*/
void _h264_shutdown(struct h264_instance_s *data)
{
	const void *ewl;

	ASSERT(data);

	ewl = data->asic.ewl;

	_enc_asic_mem_free_V2(&data->asic);

	/*free(data);*/

	/*(void) EWL_release(ewl);*/
}

/*----------------------------------------------------------------------------
-
-    set_parameter
-
-    set all parameters in instance to valid values depending on user config.
-
-----------------------------------------------------------------------------*/
enum bool_e _set_parameter(struct h264_instance_s *inst,
	const struct _h264_enc_config *p_enc_cfg)
{
	s32 width, height, tmp, bps;
	const u32 *H264_maxFS = _h264_seq_parameter_set_max_fs();
	const u32 *H264_maxBR = _h264_seq_parameter_set_max_br();
	const u32 *H264_maxCPBS = _h264_seq_parameter_set_max_cpbs();

	ASSERT(inst);

	/* internal images, next macroblock boundary */
	width = 16 * ((p_enc_cfg->width + 15) / 16);
	height = 16 * ((p_enc_cfg->height + 15) / 16);

	/* stream type */
	if (p_enc_cfg->stream_type == H264ENC_BYTE_STREAM) {
		inst->asic.regs.h264_strm_mode = ASIC_H264_BYTE_STREAM;
		inst->pic_parameter_set.byte_stream = ENCHW_YES;
		inst->seq_parameter_set.byte_stream = ENCHW_YES;
		inst->rate_control.sei.byte_stream = ENCHW_YES;
		inst->slice.byte_stream = ENCHW_YES;
	} else {
		inst->asic.regs.h264_strm_mode = ASIC_H264_NAL_UNIT;
		inst->pic_parameter_set.byte_stream = ENCHW_NO;
		inst->seq_parameter_set.byte_stream = ENCHW_NO;
		inst->rate_control.sei.byte_stream = ENCHW_NO;
		inst->slice.byte_stream = ENCHW_NO;
	}

	/* _slice */
	inst->slice.slice_size = 0;

	/* macroblock */
	inst->mb_per_frame = width / 16 * height / 16;
	inst->mb_per_row = width / 16;
	inst->mb_per_col = height / 16;

	/* disable intra and ROI areas by default */
	inst->asic.regs.intra_area_top = inst->mb_per_col;
	inst->asic.regs.intra_area_bottom = inst->mb_per_col;
	inst->asic.regs.intra_area_left = inst->mb_per_row;
	inst->asic.regs.intra_area_right = inst->mb_per_row;
	inst->asic.regs.roi1_top = inst->mb_per_col;
	inst->asic.regs.roi1_bottom = inst->mb_per_col;
	inst->asic.regs.roi1_left = inst->mb_per_row;
	inst->asic.regs.roi1_right = inst->mb_per_row;
	inst->asic.regs.roi2_top = inst->mb_per_col;
	inst->asic.regs.roi2_bottom = inst->mb_per_col;
	inst->asic.regs.roi2_left = inst->mb_per_row;
	inst->asic.regs.roi2_right = inst->mb_per_row;

	/* sequence parameter set */
	inst->seq_parameter_set.level_idc = p_enc_cfg->level;
	inst->seq_parameter_set.pic_width_in_mbs_minus1 = width / 16 - 1;
	inst->seq_parameter_set.pic_height_in_map_units_minus1 =
	    height / 16 - 1;

	/* _set cropping parameters if required */
	if (p_enc_cfg->width % 16 || p_enc_cfg->height % 16) {
		inst->seq_parameter_set.frame_cropping = ENCHW_YES;
		inst->seq_parameter_set.frame_crop_right_offset =
		    (width - p_enc_cfg->width) / 2;
		inst->seq_parameter_set.frame_crop_bottom_offset =
		    (height - p_enc_cfg->height) / 2;
	}

	/* level 1b is indicated with level_idc == 11 and constraint_set3 */
	if (p_enc_cfg->level == H264ENC_LEVEL_1_b) {
		inst->seq_parameter_set.level_idc = 11;
		inst->seq_parameter_set.constraint_set3 = ENCHW_YES;
	}

	/* get the index for the table of level maximum values */
	tmp = _h264_get_level_index(inst->seq_parameter_set.level_idc);
	if (tmp == INVALID_LEVEL)
		return ENCHW_NOK;

	inst->seq_parameter_set.level_idx = tmp;

	/* enforce maximum frame size in level */
	if (inst->mb_per_frame > H264_maxFS[inst->seq_parameter_set.level_idx])
		return ENCHW_NOK;

	/* _picture parameter set */
	inst->pic_parameter_set.pic_init_qp_minus26 =
	    (s32) H264ENC_DEFAULT_QP - 26;

	/* rate control setup */

	/* maximum bitrate for the specified level */
	bps = H264_maxBR[inst->seq_parameter_set.level_idx];

	{
		struct h264_rate_control_s *rc = &inst->rate_control;

		rc->out_rate_denom = p_enc_cfg->frame_rate_denom;
		rc->out_rate_num = p_enc_cfg->frame_rate_num;
		rc->mb_per_pic = (width / 16) * (height / 16);
		rc->mb_rows = height / 16;

		{
			struct h264_virtual_buffer_s *vb = &rc->virtual_buffer;

			vb->bit_rate = bps;
			vb->units_in_tic = p_enc_cfg->frame_rate_denom;
			vb->time_scale = p_enc_cfg->frame_rate_num;
			vb->buffer_size =
			    H264_maxCPBS[inst->seq_parameter_set.level_idx];
		}

		rc->hrd = ENCHW_YES;
		rc->pic_rc = ENCHW_YES;
		rc->mb_rc = ENCHW_YES;
		rc->pic_skip = ENCHW_NO;

		rc->qp_hdr = H264ENC_DEFAULT_QP;
		rc->qp_min = 10;
		rc->qp_max = 51;

		rc->frame_coded = ENCHW_YES;
		rc->slice_type_cur = ISLICE;
		rc->slice_type_prev = PSLICE;
		rc->gop_len = 150;

		/* _default initial value for intra QP delta */
		rc->intra_qp_delta = -3;
		rc->fixed_intra_qp = 0;
	}

	/* no SEI by default */
	inst->rate_control.sei.enabled = ENCHW_NO;

	/* pre processing */
	inst->pre_process.lum_width = p_enc_cfg->width;
	inst->pre_process.lum_width_src =
	    _h264_get_allowed_width(p_enc_cfg->width, H264ENC_YUV420_PLANAR);

	inst->pre_process.lum_height = p_enc_cfg->height;
	inst->pre_process.lum_height_src = p_enc_cfg->height;

	inst->pre_process.hor_offset_src = 0;
	inst->pre_process.ver_offset_src = 0;

	inst->pre_process.rotation = ROTATE_0;
	inst->pre_process.input_format = H264ENC_YUV420_PLANAR;
	inst->pre_process.video_stab = 0;

	inst->pre_process.color_conversion_type = 0;
	_enc_set_color_conversion(&inst->pre_process, &inst->asic);

	return ENCHW_OK;
}

enum bool_e _check_parameter(const struct h264_instance_s *inst)
{
	/* _check crop */
	if (_enc_pre_process_check(&inst->pre_process) != ENCHW_OK)
		return ENCHW_NOK;

	return ENCHW_OK;
}

/*----------------------------------------------------------------------------
round the width to the next multiple of 8 or 16 depending on YUV type.
-----------------------------------------------------------------------------*/
s32 _h264_get_allowed_width(s32 width, enum _h264_enc_picture_type input_type)
{
	if (input_type == H264ENC_YUV420_PLANAR)
		/* _width must be multiple of 16 to make
		 * chrominance row 64-bit aligned */
		return (width + 15) / 16 * 16;
	else
		/* H264ENC_YUV420_SEMIPLANAR */
		/* H264ENC_YUV422_INTERLEAVED_YUYV */
		/* H264ENC_YUV422_INTERLEAVED_UYVY */
		return (width + 7) / 8 * 8;
}
