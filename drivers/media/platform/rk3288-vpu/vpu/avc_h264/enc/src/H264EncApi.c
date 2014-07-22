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


-----------------------------------------------------------------------------*/

#define H264ENC_MAJOR_VERSION 1
#define H264ENC_MINOR_VERSION 0

#define H264ENC_BUILD_MAJOR 1
#define H264ENC_BUILD_MINOR 33
#define H264ENC_BUILD_REVISION 0
#define H264ENC_SW_BUILD ((H264ENC_BUILD_MAJOR * 1000000) + \
(H264ENC_BUILD_MINOR * 1000) + H264ENC_BUILD_REVISION)

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "../include/h264encapi.h"
#include "../include/enccommon.h"
#include "../include/H264Instance.h"
#include "../include/H264Init.h"
#include "../include/H264PutBits.h"
#include "../include/H264CodeFrame.h"
#include "../include/H264Sei.h"
#include "../include/H264RateControl.h"
#include "../include/H264Cabac.h"
#define LOG_TAG "H264_ENC"
/*#include <utils/Log.h>*/
#ifdef INTERNAL_TEST
#include "../include/H264TestId.h"
#endif

#ifdef VIDEOSTAB_ENABLED
#include "../include/vidstabcommon.h"
#endif

#include "../include/ewl.h"

/*----------------------------------------------------------------------------
    2. _external compiler flags
------------------------------------------------------------------------------

#define EVALUATION_LIMIT 300    max number of frames to encode

------------------------------------------------------------------------------
    3. _module defines
-----------------------------------------------------------------------------*/

/* parameter limits */
#define H264ENCSTRMSTART_MIN_BUF	64
#define H264ENCSTRMENCODE_MIN_BUF	4096
#define H264ENC_MAX_PP_INPUT_WIDTH	4096
#define H264ENC_MAX_PP_INPUT_HEIGHT	4096
#define H264ENC_MAX_BITRATE		(50000*1200)/* _level 4.1 limit */
#define H264ENC_MAX_USER_DATA_SIZE	2048

#define H264ENC_IDR_ID_MODULO		16

#define H264_BUS_ADDRESS_VALID(bus_address)	(((bus_address) != 0)/* &&*/ \
						/*((bus_address & 0x07) == 0)*/)

/* HW ID check. H264_enc_init() will fail if HW doesn't match. */
#define HW_ID_MASK	0xFFFF0000
#define HW_ID		0x82700000

/*#define H264ENC_TRACE*/

void H264_enc_trace(const char *msg)
{
	VPU_DRV_ERR("%s\n", msg);
}

/* _tracing macro */
#ifdef H264ENC_TRACE
#define APITRACE(str) H264_enc_trace(str)
#else
#define APITRACE(str)
#endif

/*----------------------------------------------------------------------------
    4. local function prototypes
-----------------------------------------------------------------------------*/

static void H264_get_nal_unit_sizes(const struct h264_instance_s *p_enc_inst,
	u32 *p_nalu_size_buf);

static s32 _vs_check_size(u32 input_width, u32 input_height,
	u32 stabilized_width, u32 stabilized_height);

/*----------------------------------------------------------------------------
-
-    function name : H264_enc_get_api_version
-    description   : _return the API version info
-
-    return type   : H264_enc_api_version
-    argument      : void
-----------------------------------------------------------------------------*/
struct _h264_enc_api_version H264_enc_get_api_version(void)
{
	struct _h264_enc_api_version ver;

	ver.major = H264ENC_MAJOR_VERSION;
	ver.minor = H264ENC_MINOR_VERSION;

	APITRACE("H264_enc_get_api_version# OK");
	return ver;
}

/*----------------------------------------------------------------------------
-    function name : H264_enc_get_build
-    description   : _return the SW and HW build information
-
-    return type   : H264_enc_build
-    argument      : void
-----------------------------------------------------------------------------*/
struct _h264_enc_build H264_enc_get_build(void)
{
	struct _h264_enc_build ver;

	ver.sw_build = H264ENC_SW_BUILD;
	ver.hw_build = 0x82701110;	/*EWL_read_asicID();*/

	APITRACE("H264_enc_get_build# OK");

	return ver;
}

/*----------------------------------------------------------------------------
-    function name : H264_enc_init
-    description   : initialize an encoder instance and returns it to
-                    application
-
-    return type   : H264_enc_ret
-    argument      : p_enc_cfg - initialization parameters
-                    inst_addr - where to save the created instance
-----------------------------------------------------------------------------*/
enum _h264_enc_ret H264_enc_init(const struct _h264_enc_config *p_enc_cfg,
			   struct h264_instance_s *inst_addr)
{
	enum _h264_enc_ret ret;
	struct h264_instance_s *p_enc_inst = inst_addr;

	APITRACE("H264_enc_init#");

	/* check that right shift on negative numbers is performed signed */
	/*lint -save -e* following check causes multiple lint messages */
#if (((-1) >> 1) != (-1))
#error _right bit-shifting (>>) does not preserve the sign
#endif
	/*lint -restore */

	/* _check for illegal inputs */
	if (p_enc_cfg == NULL || inst_addr == NULL) {
		APITRACE("ERROR null argument");
		return H264ENC_NULL_ARGUMENT;
	}

	/* _check for correct HW */
	if ((0x82701110 & HW_ID_MASK) != HW_ID) {
		APITRACE("ERROR invalid HW ID");
		return H264ENC_ERROR;
	}

	/* _check that configuration is valid */
	if (_h264_check_cfg(p_enc_cfg) == ENCHW_NOK) {
		APITRACE("ERROR invalid configuration");
		return H264ENC_INVALID_ARGUMENT;
	}

	/* _initialize encoder instance and allocate memories */
	ret = _h264_init(p_enc_cfg, p_enc_inst);
	if (ret != H264ENC_OK) {
		APITRACE("ERROR initialization failed");
		return ret;
	}

	/* _status == INIT   _initialization succesful */
	p_enc_inst->enc_status = H264ENCSTAT_INIT;

	p_enc_inst->inst = p_enc_inst;	/* used as checksum */

	/* *inst_addr = (H264_enc_inst) p_enc_inst;*/

	APITRACE("H264_enc_init: OK");
	return H264ENC_OK;
}

/*----------------------------------------------------------------------------
-
-    function name : H264_enc_release
-    description   : _releases encoder instance and all associated resource
-
-    return type   : H264_enc_ret
-    argument      : inst - the instance to be released
-----------------------------------------------------------------------------*/
enum _h264_enc_ret H264_enc_release(_h264_enc_inst inst)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;

	APITRACE("H264_enc_release#");

	/* check for illegal inputs */
	if (p_enc_inst == NULL) {
		APITRACE("ERROR null argument");
		return H264ENC_NULL_ARGUMENT;
	}

	/* check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("ERROR invalid instance");
		return H264ENC_INSTANCE_ERROR;
	}
#ifdef TRACE_STREAM
	_enc_close_stream_trace();
#endif

	_h264_shutdown(p_enc_inst);

	APITRACE("H264_enc_release: OK");
	return H264ENC_OK;
}

/*----------------------------------------------------------------------------
-
-    _function name : H264_enc_set_coding_ctrl
-    _description   : _sets encoding parameters
-
-    _return type   : H264_enc_ret
-    _argument      : inst - the instance in use
-                    p_code_params - user provided parameters
-----------------------------------------------------------------------------*/
enum _h264_enc_ret H264_enc_set_coding_ctrl(_h264_enc_inst inst,
	const struct _h264_enc_coding_ctrl *p_code_params)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;

	APITRACE("H264_enc_set_coding_ctrl#");

	/* _check for illegal inputs */
	if ((p_enc_inst == NULL) || (p_code_params == NULL)) {
		APITRACE("ERROR null argument");
		return H264ENC_NULL_ARGUMENT;
	}

	/* _check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("ERROR invalid instance");
		return H264ENC_INSTANCE_ERROR;
	}

	/* _check for invalid values */
	if (p_code_params->slice_size > p_enc_inst->mb_per_col) {
		APITRACE("ERROR invalid slice_size");
		return H264ENC_INVALID_ARGUMENT;
	}

	/* _check status, only slice size allowed to be altered after start */
	if (p_enc_inst->enc_status != H264ENCSTAT_INIT)
		goto set_slice_size;

	if (p_code_params->constrained_intra_prediction > 1 ||
	    p_code_params->disable_deblocking_filter > 2 ||
	    p_code_params->enable_cabac > 1 ||
	    p_code_params->transform8x8_mode > 2 ||
	    p_code_params->sei_messages > 1 ||
	    p_code_params->video_full_range > 1) {
		APITRACE("ERROR invalid enable/disable");
		return H264ENC_INVALID_ARGUMENT;
	}

	if (p_code_params->sample_aspect_ratio_width > 65535 ||
	    p_code_params->sample_aspect_ratio_height > 65535) {
		APITRACE("ERROR invalid sample_aspect_ratio");
		return H264ENC_INVALID_ARGUMENT;
	}

	if (p_code_params->cabac_init_idc > 2) {
		APITRACE("ERROR invalid cabac_init_idc");
		return H264ENC_INVALID_ARGUMENT;
	}

	/* _configure the values */
	if (p_code_params->constrained_intra_prediction == 0)
		p_enc_inst->pic_parameter_set.const_intra_pred = ENCHW_NO;
	else
		p_enc_inst->pic_parameter_set.const_intra_pred = ENCHW_YES;

	/* filter control header always present */
	p_enc_inst->pic_parameter_set.deblocking_filter_control_present =
	    ENCHW_YES;
	p_enc_inst->slice.disable_deblocking =
	    p_code_params->disable_deblocking_filter;

	if (p_code_params->enable_cabac == 0) {
		p_enc_inst->pic_parameter_set.entropy_coding_mode = ENCHW_NO;
	} else {
		p_enc_inst->pic_parameter_set.entropy_coding_mode = ENCHW_YES;
		p_enc_inst->slice.cabac_init_idc =
		    p_code_params->cabac_init_idc;
	}

	/* 8x8 mode: 2=enable, 1=adaptive (720p or bigger frame) */
	if ((p_code_params->transform8x8_mode == 2) ||
	    ((p_code_params->transform8x8_mode == 1) &&
	     (p_enc_inst->mb_per_frame >= 3600)))
		p_enc_inst->pic_parameter_set.transform8x8_mode = ENCHW_YES;

	_h264_sps_set_vui_aspect_ratio
		(&p_enc_inst->seq_parameter_set,
		 p_code_params->sample_aspect_ratio_width,
		 p_code_params->sample_aspect_ratio_height);

	_h264_sps_set_vui_video_info(&p_enc_inst->seq_parameter_set,
				     p_code_params->video_full_range);

	/* SEI messages are written in the beginning of each frame */
	if (p_code_params->sei_messages)
		p_enc_inst->rate_control.sei.enabled = ENCHW_YES;
	else
		p_enc_inst->rate_control.sei.enabled = ENCHW_NO;

set_slice_size:
	/* _slice size is set in macroblock rows => convert to macroblocks */
	p_enc_inst->slice.slice_size =
	    p_code_params->slice_size * p_enc_inst->mb_per_row;

	APITRACE("H264_enc_set_coding_ctrl: OK");
	return H264ENC_OK;
}

/*----------------------------------------------------------------------------
-
-    function name : H264_enc_get_coding_ctrl
-    description   : _returns current encoding parameters
-
-    return type   : H264_enc_ret
-    argument      : inst - the instance in use
-                    p_code_params - palce where parameters are returned
-----------------------------------------------------------------------------*/
enum _h264_enc_ret H264_enc_get_coding_ctrl(_h264_enc_inst inst,
	struct _h264_enc_coding_ctrl *p_code_params)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;
	struct sps_s *p_sps = &p_enc_inst->seq_parameter_set;

	APITRACE("H264_enc_get_coding_ctrl#");

	/* _check for illegal inputs */
	if ((p_enc_inst == NULL) || (p_code_params == NULL)) {
		APITRACE("ERROR null argument");
		return H264ENC_NULL_ARGUMENT;
	}

	/* _check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("ERROR invalid instance");
		return H264ENC_INSTANCE_ERROR;
	}

	/* get values */
	p_code_params->constrained_intra_prediction =
	    (p_enc_inst->pic_parameter_set.const_intra_pred == ENCHW_NO)
		? 0 : 1;

	/* _slice size from macroblocks to macroblock rows */
	p_code_params->slice_size =
	    p_enc_inst->slice.slice_size / p_enc_inst->mb_per_row;

	p_code_params->sei_messages =
	    (p_enc_inst->rate_control.sei.enabled == ENCHW_YES) ? 1 : 0;
	p_code_params->video_full_range =
	    (p_sps->vui.video_full_range ==
	     ENCHW_YES) ? 1 : 0;
	p_code_params->sample_aspect_ratio_width =
	    p_sps->vui.sar_width;
	p_code_params->sample_aspect_ratio_height =
	    p_sps->vui.sar_height;
	p_code_params->disable_deblocking_filter =
	    p_enc_inst->slice.disable_deblocking;
	p_code_params->enable_cabac =
	    p_enc_inst->pic_parameter_set.entropy_coding_mode;
	p_code_params->cabac_init_idc = p_enc_inst->slice.cabac_init_idc;
	p_code_params->transform8x8_mode =
	    p_enc_inst->pic_parameter_set.transform8x8_mode;

	APITRACE("H264_enc_get_coding_ctrl: OK");
	return H264ENC_OK;
}

/*----------------------------------------------------------------------------
-
-    function name : H264_enc_set_rate_ctrl
-    description   : _sets rate control parameters
-
-    return type   : H264_enc_ret
-    argument      : inst - the instance in use
-                    p_rate_ctrl - user provided parameters
-----------------------------------------------------------------------------*/
enum _h264_enc_ret H264_enc_set_rate_ctrl(_h264_enc_inst inst,
	const struct _h264_enc_rate_ctrl *p_rate_ctrl)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;
	struct h264_rate_control_s *rc;
	const u32 *H264_maxCPBS = _h264_seq_parameter_set_max_cpbs();
	const u32 *H264_maxBR = _h264_seq_parameter_set_max_br();

	u32 i, tmp;

	APITRACE("H264_enc_set_rate_ctrl#");

	/* check for illegal inputs */
	if ((p_enc_inst == NULL) || (p_rate_ctrl == NULL)) {
		APITRACE("ERROR null argument");
		return H264ENC_NULL_ARGUMENT;
	}

	/* check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("ERROR invalid instance");
		return H264ENC_INSTANCE_ERROR;
	}

	rc = &p_enc_inst->rate_control;

	/* after stream was started with HRD ON,
	 * it is not allowed to change RC params */
	if (p_enc_inst->enc_status == H264ENCSTAT_START_FRAME &&
	    rc->hrd == ENCHW_YES) {
		APITRACE("ERROR stream started with HRD ON.");
		APITRACE("not allowed to change any aprameters");
		return H264ENC_INVALID_STATUS;
	}

	/* check for invalid input values */
	if (p_rate_ctrl->picture_rc > 1 ||
	    p_rate_ctrl->mb_rc > 1 ||
	    p_rate_ctrl->picture_skip > 1 ||
	    p_rate_ctrl->hrd > 1) {
		APITRACE("ERROR invalid enable/disable value");
		return H264ENC_INVALID_ARGUMENT;
	}

	if (p_rate_ctrl->qp_hdr > 51 ||
	    p_rate_ctrl->qp_min > 51 ||
	    p_rate_ctrl->qp_max > 51 ||
	    p_rate_ctrl->qp_max < p_rate_ctrl->qp_min) {
		APITRACE(" ERROR invalid QP");
		return H264ENC_INVALID_ARGUMENT;
	}

	if ((p_rate_ctrl->qp_hdr != -1) &&
	    (p_rate_ctrl->qp_hdr < (s32) p_rate_ctrl->qp_min ||
	     p_rate_ctrl->qp_hdr > (s32) p_rate_ctrl->qp_max)) {
		APITRACE("ERROR QP out of range");
		return H264ENC_INVALID_ARGUMENT;
	}
	if ((u32) (p_rate_ctrl->intra_qp_delta + 12) > 24) {
		APITRACE("ERROR intra_qp_delta out of range");
		return H264ENC_INVALID_ARGUMENT;
	}
	if (p_rate_ctrl->fixed_intra_qp > 51) {
		APITRACE("ERROR fixed_intra_qp out of range");
		return H264ENC_INVALID_ARGUMENT;
	}
	if (p_rate_ctrl->gop_len < 1 || p_rate_ctrl->gop_len > 150) {
		APITRACE("ERROR invalid GOP length");
		return H264ENC_INVALID_ARGUMENT;
	}

	/* _bitrate affects only when rate control is enabled */
	if ((p_rate_ctrl->picture_rc || p_rate_ctrl->mb_rc ||
	     p_rate_ctrl->picture_skip || p_rate_ctrl->hrd) &&
	    (p_rate_ctrl->bit_per_second < 10000 ||
	     p_rate_ctrl->bit_per_second > H264ENC_MAX_BITRATE)) {
		APITRACE("ERROR invalid bit_per_second");
		return H264ENC_INVALID_ARGUMENT;
	}

	{
		struct sps_s *p_sps = &p_enc_inst->seq_parameter_set;
		u32 cpb_size = p_rate_ctrl->hrd_cpb_size;
		u32 bps = p_rate_ctrl->bit_per_second;
		u32 level = p_sps->level_idx;

		/* _saturates really high settings */
		/* bits per unpacked frame */
		tmp = 3 * 8 * p_enc_inst->mb_per_frame * 256 / 2;
		/* bits per second */
		tmp = _h264_calculate(tmp,
				      rc->out_rate_num,
				      rc->out_rate_denom);
		if (bps > (tmp / 2))
			bps = tmp / 2;

		if (cpb_size == 0)
			cpb_size = H264_maxCPBS[level];
		else if (cpb_size == (u32) (-1))
			cpb_size = bps;

		if (p_enc_inst->asic.regs.vpuid == 0x30) {
			/* limit minimum CPB size based on
			   average bits per frame */
			tmp = _h264_calculate(bps,
					      rc->out_rate_denom,
					      rc->out_rate_num);
			cpb_size = MAX(cpb_size, tmp);
		}

		/* cpb_size must be rounded so it is exactly
		   the size written in stream */
		i = 0;
		tmp = cpb_size;
		while (4095 < (tmp >> (4 + i++)))
			;

		cpb_size = (tmp >> (4 + i)) << (4 + i);

		/* if HRD is ON we have to obay all its limits */
		if (p_rate_ctrl->hrd != 0) {
			if (cpb_size > H264_maxCPBS[level]) {
				APITRACE("ERROR. HRD is ON.");
				APITRACE("hrd_cpb_size higher than");
				APITRACE("maximum allowed for stream level");
				return H264ENC_INVALID_ARGUMENT;
			}

			if (bps > H264_maxBR[level]) {
				APITRACE("ERROR. HRD is ON.");
				APITRACE("bit_per_second higher than maximum");
				APITRACE("allowed for stream level");
				return H264ENC_INVALID_ARGUMENT;
			}
		}

		rc->virtual_buffer.buffer_size = cpb_size;

		/* _set the parameters to rate control */
		if (p_rate_ctrl->picture_rc != 0)
			rc->pic_rc = ENCHW_YES;
		else
			rc->pic_rc = ENCHW_NO;

		/* ROI and MB RC can't be used at the same time */
		if ((p_rate_ctrl->mb_rc != 0) && (rc->roi_rc == ENCHW_NO))
			rc->mb_rc = ENCHW_YES;
		else
			rc->mb_rc = ENCHW_NO;

		if (p_rate_ctrl->picture_skip != 0)
			rc->pic_skip = ENCHW_YES;
		else
			rc->pic_skip = ENCHW_NO;

		if (p_rate_ctrl->hrd != 0) {
			rc->hrd = ENCHW_YES;
			rc->pic_rc = ENCHW_YES;
		} else {
			rc->hrd = ENCHW_NO;
		}

		rc->qp_hdr = p_rate_ctrl->qp_hdr;
		rc->qp_min = p_rate_ctrl->qp_min;
		rc->qp_max = p_rate_ctrl->qp_max;
		rc->virtual_buffer.bit_rate = bps;
		rc->gop_len = p_rate_ctrl->gop_len;
	}
	rc->intra_qp_delta = p_rate_ctrl->intra_qp_delta;
	rc->fixed_intra_qp = p_rate_ctrl->fixed_intra_qp;
	rc->mb_qp_adjustment = p_rate_ctrl->mb_qp_adjustment;
	if (p_enc_inst->asic.regs.vpuid == 0x30)
		/* new parameters checked already */
		(void)_h264_init_rc_new(rc);
	else
		/* new parameters checked already */
		(void)_h264_init_rc(rc);

	APITRACE("OK");
	return H264ENC_OK;
}

/*----------------------------------------------------------------------------
-
-    function name : H264_enc_get_rate_ctrl
-    description   : _return current rate control parameters
-
-    return type   : H264_enc_ret
-    argument      : inst - the instance in use
-                    p_rate_ctrl - place where parameters are returned
-----------------------------------------------------------------------------*/
enum _h264_enc_ret H264_enc_get_rate_ctrl(_h264_enc_inst inst,
				    struct _h264_enc_rate_ctrl *p_rate_ctrl)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;
	struct h264_rate_control_s *rc;

	APITRACE("H264_enc_get_rate_ctrl#");

	/* _check for illegal inputs */
	if ((p_enc_inst == NULL) || (p_rate_ctrl == NULL)) {
		APITRACE("ERROR null argument");
		return H264ENC_NULL_ARGUMENT;
	}

	/* _check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("ERROR invalid instance");
		return H264ENC_INSTANCE_ERROR;
	}

	/* _get the values */
	rc = &p_enc_inst->rate_control;

	p_rate_ctrl->picture_rc = rc->pic_rc == ENCHW_NO ? 0 : 1;
	p_rate_ctrl->mb_rc = rc->mb_rc == ENCHW_NO ? 0 : 1;
	p_rate_ctrl->picture_skip = rc->pic_skip == ENCHW_NO ? 0 : 1;
	p_rate_ctrl->qp_hdr = rc->qp_hdr;
	p_rate_ctrl->qp_min = rc->qp_min;
	p_rate_ctrl->qp_max = rc->qp_max;
	p_rate_ctrl->bit_per_second = rc->virtual_buffer.bit_rate;
	p_rate_ctrl->hrd = rc->hrd == ENCHW_NO ? 0 : 1;
	p_rate_ctrl->gop_len = rc->gop_len;

	p_rate_ctrl->hrd_cpb_size = (u32) rc->virtual_buffer.buffer_size;
	p_rate_ctrl->intra_qp_delta = rc->intra_qp_delta;
	p_rate_ctrl->fixed_intra_qp = rc->fixed_intra_qp;

	APITRACE("OK");
	return H264ENC_OK;
}

/*----------------------------------------------------------------------------
-    function name   : _vs_check_size
-    description     :
-    return type     : s32
-    argument        : u32 input_width
-    argument        : u32 input_height
-    argument        : u32 stabilized_width
-    argument        : u32 stabilized_height
-----------------------------------------------------------------------------*/
s32 _vs_check_size(u32 input_width, u32 input_height, u32 stabilized_width,
		  u32 stabilized_height)
{
	/* _input picture minimum dimensions */
	if ((input_width < 104) || (input_height < 104))
		return 1;

	/* _stabilized picture minimum  values */
	if ((stabilized_width < 96) || (stabilized_height < 96))
		return 1;

	/* _stabilized dimensions multiple of 4 */
	if (((stabilized_width & 3) != 0) || ((stabilized_height & 3) != 0))
		return 1;

	/* _edge >= 4 pixels, not checked because stabilization can be
	 * used without cropping for scene detection */
	/*if((input_width < (stabilized_width + 8)) ||
	     (input_height < (stabilized_height + 8)))
		return 1; */

	return 0;
}

/*----------------------------------------------------------------------------
-    function name   : H264_enc_set_pre_processing
-    description     : sets the preprocessing parameters
-    return type     : H264_enc_ret
-    argument        : inst - encoder instance in use
-    argument        : p_pre_proc_cfg - user provided parameters
-----------------------------------------------------------------------------*/
enum _h264_enc_ret H264_enc_set_pre_processing(_h264_enc_inst inst,
	const struct _h264_enc_pre_processing_cfg *p_pre_proc_cfg)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;
	struct pre_process_s pp_tmp;

	APITRACE("H264_enc_set_pre_processing#");

	/* check for illegal inputs */
	if ((inst == NULL) || (p_pre_proc_cfg == NULL)) {
		APITRACE("ERROR null argument");
		return H264ENC_NULL_ARGUMENT;
	}

	/* check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("ERROR invalid instance");
		return H264ENC_INSTANCE_ERROR;
	}

	if (p_pre_proc_cfg->orig_width > H264ENC_MAX_PP_INPUT_WIDTH ||
	    p_pre_proc_cfg->orig_height > H264ENC_MAX_PP_INPUT_HEIGHT) {
		APITRACE("ERROR too big input image");
		return H264ENC_INVALID_ARGUMENT;
	}

	if (p_pre_proc_cfg->input_type > H264ENC_BGR101010) {
		APITRACE("ERROR invalid YUV type");
		return H264ENC_INVALID_ARGUMENT;
	}

	if (p_pre_proc_cfg->rotation > H264ENC_ROTATE_90L) {
		APITRACE("ERROR invalid rotation");
		return H264ENC_INVALID_ARGUMENT;
	}

	pp_tmp.lum_height_src = p_pre_proc_cfg->orig_height;
	pp_tmp.lum_width_src = p_pre_proc_cfg->orig_width;

	if (p_pre_proc_cfg->video_stabilization == 0) {
		pp_tmp.hor_offset_src = p_pre_proc_cfg->x_offset;
		pp_tmp.ver_offset_src = p_pre_proc_cfg->y_offset;
	} else {
		pp_tmp.hor_offset_src = 0;
		pp_tmp.ver_offset_src = 0;
	}

	pp_tmp.lum_width = p_enc_inst->pre_process.lum_width;
	pp_tmp.lum_height = p_enc_inst->pre_process.lum_height;

	pp_tmp.rotation = p_pre_proc_cfg->rotation;
	pp_tmp.input_format = p_pre_proc_cfg->input_type;

	pp_tmp.video_stab = (p_pre_proc_cfg->video_stabilization != 0) ? 1 : 0;

	/* _check for invalid values */
	if (_enc_pre_process_check(&pp_tmp) != ENCHW_OK) {
		APITRACE("ERROR invalid cropping values");
		return H264ENC_INVALID_ARGUMENT;
	}

	/* _set cropping parameters if required */
	if (p_enc_inst->pre_process.lum_width % 16 ||
	    p_enc_inst->pre_process.lum_height % 16) {
		struct sps_s *p_sps = &p_enc_inst->seq_parameter_set;
		u32 fill_right =
		    (p_enc_inst->pre_process.lum_width + 15) / 16 * 16 -
		    p_enc_inst->pre_process.lum_width;
		u32 fill_bottom =
		    (p_enc_inst->pre_process.lum_height + 15) / 16 * 16 -
		    p_enc_inst->pre_process.lum_height;

		p_sps->frame_cropping = ENCHW_YES;
		p_sps->frame_crop_left_offset = 0;
		p_sps->frame_crop_right_offset = 0;
		p_sps->frame_crop_top_offset = 0;
		p_sps->frame_crop_bottom_offset = 0;

		if (p_pre_proc_cfg->rotation == 0) {
			/* _no rotation */
			p_sps->frame_crop_right_offset = fill_right / 2;
			p_sps->frame_crop_bottom_offset = fill_bottom / 2;
		} else if (p_pre_proc_cfg->rotation == 1) {
			/* _rotate right */
			p_sps->frame_crop_left_offset = fill_right / 2;
			p_sps->frame_crop_bottom_offset = fill_bottom / 2;
		} else {
			/* _rotate left */
			p_sps->frame_crop_right_offset = fill_right / 2;
			p_sps->frame_crop_top_offset = fill_bottom / 2;
		}
	}

	if (pp_tmp.video_stab != 0) {
		u32 width = pp_tmp.lum_width;
		u32 height = pp_tmp.lum_height;

		if (pp_tmp.rotation) {
			u32 tmp;

			tmp = width;
			width = height;
			height = tmp;
		}

		if (_vs_check_size(pp_tmp.lum_width_src,
				   pp_tmp.lum_height_src,
				   width, height) != 0) {
			APITRACE("ERROR invalid size for stabilization");
			return H264ENC_INVALID_ARGUMENT;
		}
#ifdef VIDEOSTAB_ENABLED
		_vs_alg_init(&p_enc_inst->vs_sw_data, pp_tmp.lum_width_src,
			     pp_tmp.lum_height_src, width, height);

		_vs_alg_get_result(&p_enc_inst->vs_sw_data,
				   &pp_tmp.hor_offset_src,
				   &pp_tmp.ver_offset_src);
#endif
	}

	pp_tmp.color_conversion_type = p_pre_proc_cfg->color_conversion.type;
	pp_tmp.color_conversion_coeff_a =
	    p_pre_proc_cfg->color_conversion.coeff_a;
	pp_tmp.color_conversion_coeff_b =
	    p_pre_proc_cfg->color_conversion.coeff_b;
	pp_tmp.color_conversion_coeff_c =
	    p_pre_proc_cfg->color_conversion.coeff_c;
	pp_tmp.color_conversion_coeff_e =
	    p_pre_proc_cfg->color_conversion.coeff_e;
	pp_tmp.color_conversion_coeff_f =
	    p_pre_proc_cfg->color_conversion.coeff_f;
	_enc_set_color_conversion(&pp_tmp, &p_enc_inst->asic);

	{
		struct pre_process_s *pp = &p_enc_inst->pre_process;

		if (memcpy(pp, &pp_tmp, sizeof(struct pre_process_s)) != pp) {
			APITRACE("H264_enc_set_pre_processing: memcpy failed");
			return H264ENC_SYSTEM_ERROR;
		}
	}

	APITRACE("OK");

	return H264ENC_OK;
}

/*----------------------------------------------------------------------------
-    function name   : _h264_enc_get_pre_processing
-    description     : _returns current preprocessing parameters
-    return type     : H264_enc_ret
-    argument        : inst - encoder instance
-    argument        : p_pre_proc_cfg - place where the parameters are returned
-----------------------------------------------------------------------------*/
enum _h264_enc_ret _h264_enc_get_pre_processing(_h264_enc_inst inst,
	struct _h264_enc_pre_processing_cfg *p_pre_proc_cfg)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;
	struct pre_process_s *pp;

	APITRACE("H264_enc_get_pre_processing#");

	/* _check for illegal inputs */
	if ((inst == NULL) || (p_pre_proc_cfg == NULL)) {
		APITRACE("ERROR null argument");
		return H264ENC_NULL_ARGUMENT;
	}

	/* _check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("ERROR invalid instance");
		return H264ENC_INSTANCE_ERROR;
	}

	pp = &p_enc_inst->pre_process;

	p_pre_proc_cfg->orig_height = pp->lum_height_src;
	p_pre_proc_cfg->orig_width = pp->lum_width_src;
	p_pre_proc_cfg->x_offset = pp->hor_offset_src;
	p_pre_proc_cfg->y_offset = pp->ver_offset_src;

	p_pre_proc_cfg->rotation =
		(enum _h264_enc_picture_rotation)pp->rotation;
	p_pre_proc_cfg->input_type =
		(enum _h264_enc_picture_type)pp->input_format;

	p_pre_proc_cfg->video_stabilization = pp->video_stab;

	p_pre_proc_cfg->color_conversion.type =
	    (enum _h264_enc_color_conversion_type)pp->color_conversion_type;
	p_pre_proc_cfg->color_conversion.coeff_a =
		pp->color_conversion_coeff_a;
	p_pre_proc_cfg->color_conversion.coeff_b =
		pp->color_conversion_coeff_b;
	p_pre_proc_cfg->color_conversion.coeff_c =
		pp->color_conversion_coeff_c;
	p_pre_proc_cfg->color_conversion.coeff_e =
		pp->color_conversion_coeff_e;
	p_pre_proc_cfg->color_conversion.coeff_f =
		pp->color_conversion_coeff_f;

	APITRACE("H264_enc_get_pre_processing: OK");
	return H264ENC_OK;
}

/*----------------------------------------------------------------------------
-    function name : H264_enc_set_sei_user_data
-    description   : sets user data SEI messages
-    return type   : H264_enc_ret
-    argument      : inst - the instance in use
-                    p_user_data - pointer to user_data, this is used by the
-                                encoder so it must not be released before
-                                disabling user data
-                    user_data_size - size of user_data, minimum size 16,
-                                   maximum size H264ENC_MAX_USER_DATA_SIZE
-                                   not valid size disables user_data sei
-                                   messages
-----------------------------------------------------------------------------*/
enum _h264_enc_ret H264_enc_set_sei_user_data(_h264_enc_inst inst,
					const u8 *p_user_data,
					u32 user_data_size)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;

	/* _check for illegal inputs */
	if ((p_enc_inst == NULL) ||
	    (user_data_size != 0 && p_user_data == NULL)) {
		APITRACE("ERROR null argument");
		return H264ENC_NULL_ARGUMENT;
	}

	/* _check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("ERROR invalid instance");
		return H264ENC_INSTANCE_ERROR;
	}

	/* _disable user data */
	if ((user_data_size < 16) ||
	    (user_data_size > H264ENC_MAX_USER_DATA_SIZE)) {
		p_enc_inst->rate_control.sei.user_data_enabled = ENCHW_NO;
		p_enc_inst->rate_control.sei.p_user_data = NULL;
		p_enc_inst->rate_control.sei.user_data_size = 0;
	} else {
		p_enc_inst->rate_control.sei.user_data_enabled = ENCHW_YES;
		p_enc_inst->rate_control.sei.p_user_data = p_user_data;
		p_enc_inst->rate_control.sei.user_data_size = user_data_size;
	}

	return H264ENC_OK;
}

/*----------------------------------------------------------------------------
-
-    function name : H264_enc_strm_start
-    description   : _starts a new stream
-    return type   : H264_enc_ret
-    argument      : inst - encoder instance
-    argument      : p_enc_in - user provided input parameters
-                    p_enc_out - place where output info is returned
-----------------------------------------------------------------------------*/
enum _h264_enc_ret H264_enc_strm_start(_h264_enc_inst inst,
				 const struct _h264_enc_in *p_enc_in,
				 struct _h264_enc_out *p_enc_out)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;
	struct h264_rate_control_s *rc;
	struct sps_s *p_sps = &p_enc_inst->seq_parameter_set;

	APITRACE("H264_enc_strm_start#");

	/* check for illegal inputs */
	if ((p_enc_inst == NULL) ||
	    (p_enc_in == NULL) ||
	    (p_enc_out == NULL)) {
		APITRACE("H264_enc_strm_start: ERROR _null argument");
		return H264ENC_NULL_ARGUMENT;
	}

	/* check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("H264_enc_strm_start: ERROR _invalid instance");
		return H264ENC_INSTANCE_ERROR;
	}

	rc = &p_enc_inst->rate_control;

	/* check status */
	if (p_enc_inst->enc_status != H264ENCSTAT_INIT) {
		APITRACE("H264_enc_strm_start: ERROR _invalid status");
		return H264ENC_INVALID_STATUS;
	}

	/* check for invalid input values */
	if ((p_enc_in->p_out_buf == NULL) ||
	    (p_enc_in->out_buf_size < H264ENCSTRMSTART_MIN_BUF)) {
		APITRACE("ERROR invalid input. _stream buffer");
		return H264ENC_INVALID_ARGUMENT;
	}

	if (p_enc_in->p_nalu_size_buf != NULL &&
	    p_enc_in->nalu_size_buf_size < (3 * sizeof(u32))) {
		APITRACE("ERROR invalid input. NAL size buffer");
		return H264ENC_INVALID_ARGUMENT;
	}

	/* set stream buffer, the size has been checked */
	(void)_h264_set_buffer(&p_enc_inst->stream,
		(u8 *)p_enc_in->p_out_buf, (u32)p_enc_in->out_buf_size);

#ifdef INTERNAL_TEST
	/* configure the encoder instance according to the test vector */
	_h264_configure_test_before_stream(p_enc_inst);
#endif

#ifdef TRACE_STREAM
	/* open stream tracing */
	_enc_open_stream_trace("stream.trc");

	trace_stream.frame_num = p_enc_inst->frame_cnt;
	trace_stream.id = 0;	/* _stream generated by SW */
	trace_stream.bit_cnt = 0;	/* _new frame */
#endif

	/* set the profile to be used */
	if (p_sps->profile_idc != 66 &&
	    p_sps->profile_idc != 77 &&
	    p_sps->profile_idc != 100)
		/* base profile */
		p_sps->profile_idc = 66;

	/* CABAC => main profile */
	if (p_enc_inst->pic_parameter_set.entropy_coding_mode == ENCHW_YES)
		p_sps->profile_idc = 77;

	/* 8x8 transform enabled => high profile */
	if (p_enc_inst->pic_parameter_set.transform8x8_mode == ENCHW_YES)
		p_sps->profile_idc = 100;

	/* update VUI */
	if (rc->sei.enabled == ENCHW_YES)
		_h264_sps_set_vui_pict_struct_present_flag
		    (&p_enc_inst->seq_parameter_set, 1);

	if (rc->hrd == ENCHW_YES) {
		_h264_sps_set_vui_hrd(&p_enc_inst->seq_parameter_set, 1);

		_h264_sps_set_vui_hrd_bit_rate(&p_enc_inst->seq_parameter_set,
					       rc->virtual_buffer.bit_rate);

		_h264_sps_set_vui_hrd_cpb_size(&p_enc_inst->seq_parameter_set,
					       rc->virtual_buffer.buffer_size);
	}

	/* initialize cabac context tables for HW */
	if (p_enc_inst->pic_parameter_set.entropy_coding_mode == ENCHW_YES) {
		vpu_mem_invalidate(&p_enc_inst->asic.cabac_ctx);
		_h264_cabac_init(p_enc_inst->asic.cabac_ctx.vir_addr,
				 p_enc_inst->slice.cabac_init_idc);
		vpu_mem_clean(&p_enc_inst->asic.cabac_ctx);
	}
	/* use the first frame QP in the PPS */
	p_enc_inst->pic_parameter_set.pic_init_qp_minus26 =
	    (s32) (rc->qp_hdr) - 26;

	/* init SEI */
	_h264_init_sei(&rc->sei, p_sps->byte_stream,
		       rc->hrd, rc->out_rate_num, rc->out_rate_denom);

	_h264_seq_parameter_set(&p_enc_inst->stream,
				&p_enc_inst->seq_parameter_set);
	if (p_enc_in->p_nalu_size_buf != NULL)
		p_enc_in->p_nalu_size_buf[0] = p_enc_inst->stream.byte_cnt;

	_h264_pic_parameter_set(&p_enc_inst->stream,
				&p_enc_inst->pic_parameter_set);
	if (p_enc_in->p_nalu_size_buf != NULL) {
		p_enc_in->p_nalu_size_buf[1] =
		    p_enc_inst->stream.byte_cnt - p_enc_in->p_nalu_size_buf[0];
		p_enc_in->p_nalu_size_buf[2] = 0;
	}

	if (p_enc_inst->stream.overflow == ENCHW_YES) {
		p_enc_out->stream_size = 0;
		APITRACE("ERROR output buffer too small");
		return H264ENC_OUTPUT_BUFFER_OVERFLOW;
	}

	/* bytes generated */
	p_enc_out->stream_size = p_enc_inst->stream.byte_cnt;

	/* status == START_STREAM   stream started */
	p_enc_inst->enc_status = H264ENCSTAT_START_STREAM;

	p_enc_inst->slice.frame_num = 0;
	p_enc_inst->rate_control.filler_idx = (u32) (-1);

	if (rc->hrd == ENCHW_YES) {
		/* update HRD parameters to RC if needed */
		u32 bitrate =
		    _h264_sps_get_vui_hrd_bit_rate(&p_enc_inst->
						  seq_parameter_set);
		u32 cpbsize =
		    _h264_sps_get_vui_hrd_cpb_size(&p_enc_inst->
						  seq_parameter_set);

		if ((rc->virtual_buffer.bit_rate != (s32) bitrate) ||
		    (rc->virtual_buffer.buffer_size != (s32) cpbsize)) {
			rc->virtual_buffer.bit_rate = bitrate;
			rc->virtual_buffer.buffer_size = cpbsize;
			if (p_enc_inst->asic.regs.vpuid == 0x30)
				(void)_h264_init_rc_new(rc);
			else
				(void)_h264_init_rc(rc);
		}
	}
#ifdef VIDEOSTAB_ENABLED
	/* new stream so reset the stabilization */
	_vs_alg_reset(&p_enc_inst->vs_sw_data);
#endif

	APITRACE("H264_enc_strm_start: OK");
	return H264ENC_OK;
}

/*----------------------------------------------------------------------------
-
-    function name : H264_enc_strm_encode
-    description   : _encodes a new picture
-    return type   : H264_enc_ret
-    argument      : inst - encoder instance
-    argument      : p_enc_in - user provided input parameters
-                    p_enc_out - place where output info is returned
-----------------------------------------------------------------------------*/
enum _h264_enc_ret H264_enc_strm_encode(_h264_enc_inst inst,
				  const struct _h264_enc_in *p_enc_in,
				  struct _h264_enc_out *p_enc_out)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;
	struct slice_s *p_slice;
	struct reg_values_s *regs;
	enum h264_encode_frame_e ret;

	APITRACE("H264_enc_strm_encode#");

	/* _check for illegal inputs */
	if ((p_enc_inst == NULL) ||
	    (p_enc_in == NULL) ||
	    (p_enc_out == NULL)) {
		APITRACE("ERROR null argument");
		return H264ENC_NULL_ARGUMENT;
	}

	/* _check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("ERROR invalid instance");
		return H264ENC_INSTANCE_ERROR;
	}

	{
		u32 nals;

		if (p_enc_inst->slice.slice_size != 0) {
			/* how many  picture slices we have */
			nals =
			    (p_enc_inst->mb_per_frame +
			     p_enc_inst->slice.slice_size -
			     1) / p_enc_inst->slice.slice_size;
		} else {
			nals = 1;/* whole pic in one slice */
		}

		nals += 3;/* SEI, filler and "0-end" */

		if (p_enc_in->p_nalu_size_buf != NULL &&
		    p_enc_in->nalu_size_buf_size < (nals * sizeof(u32))) {
			APITRACE("ERROR invalid input. NAL size buffer");
			return H264ENC_INVALID_ARGUMENT;
		}
	}

	/* _clear the output structure */
	p_enc_out->coding_type = H264ENC_NOTCODED_FRAME;
	p_enc_out->stream_size = 0;

	/* _clear the NAL unit size table */
	if (p_enc_in->p_nalu_size_buf != NULL)
		p_enc_in->p_nalu_size_buf[0] = 0;

#ifdef EVALUATION_LIMIT
	/* _check for evaluation limit */
	if (p_enc_inst->frame_cnt >= EVALUATION_LIMIT) {
		APITRACE("H264_enc_strm_encode: OK _evaluation limit exceeded");
		return H264ENC_OK;
	}
#endif

	/* check status, INIT and ERROR not allowed */
	if ((p_enc_inst->enc_status != H264ENCSTAT_START_STREAM) &&
	    (p_enc_inst->enc_status != H264ENCSTAT_START_FRAME)) {
		APITRACE("ERROR invalid status");
		return H264ENC_INVALID_STATUS;
	}

	/* _check for invalid input values */
	if ((!H264_BUS_ADDRESS_VALID(p_enc_in->bus_out_buf)) ||
	    (p_enc_in->p_out_buf == NULL) ||
	    (p_enc_in->out_buf_size < H264ENCSTRMENCODE_MIN_BUF) ||
	    (p_enc_in->coding_type > H264ENC_PREDICTED_FRAME)) {
		APITRACE("ERROR invalid input. _output buffer");
		return H264ENC_INVALID_ARGUMENT;
	}

	switch (p_enc_inst->pre_process.input_format) {
	case H264ENC_YUV420_PLANAR:
		if (!H264_BUS_ADDRESS_VALID(p_enc_in->bus_chroma_v)) {
			APITRACE("ERROR invalid input bus_chromaU");
			return H264ENC_INVALID_ARGUMENT;
		}
		/* fall through */
	case H264ENC_YUV420_SEMIPLANAR:
		if (!H264_BUS_ADDRESS_VALID(p_enc_in->bus_chroma_u)) {
			APITRACE("ERROR invalid input bus_chromaU");
			return H264ENC_INVALID_ARGUMENT;
		}
		/* fall through */
	case H264ENC_YUV422_INTERLEAVED_YUYV:
	case H264ENC_YUV422_INTERLEAVED_UYVY:
	case H264ENC_RGB565:
	case H264ENC_BGR565:
	case H264ENC_RGB555:
	case H264ENC_BGR555:
	case H264ENC_RGB444:
	case H264ENC_BGR444:
	case H264ENC_RGB888:
	case H264ENC_BGR888:
	case H264ENC_RGB101010:
	case H264ENC_BGR101010:
		if (!H264_BUS_ADDRESS_VALID(p_enc_in->bus_luma)) {
			APITRACE("ERROR invalid input bus_luma");
			return H264ENC_INVALID_ARGUMENT;
		}
		break;
	default:
		APITRACE("ERROR invalid input format");
		return H264ENC_INVALID_ARGUMENT;
	}

	if (p_enc_inst->pre_process.video_stab)
		if (!H264_BUS_ADDRESS_VALID(p_enc_in->bus_luma_stab)) {
			APITRACE("ERROR invalid input bus_luma_stab");
			return H264ENC_INVALID_ARGUMENT;
		}

	/* some shortcuts */
	p_slice = &p_enc_inst->slice;
	regs = &p_enc_inst->asic.regs;

	/* set stream buffer, the size has been checked */
	if (_h264_set_buffer(&p_enc_inst->stream, (u8 *)p_enc_in->p_out_buf,
			     (s32)p_enc_in->out_buf_size) == ENCHW_NOK) {
		APITRACE("ERROR invalid output buffer");
		return H264ENC_INVALID_ARGUMENT;
	}

	/* try to reserve the HW resource */
	/*if(EWL_reserve_hw(p_enc_inst->asic.ewl) == EWL_ERROR) {
		APITRACE("H264_enc_strm_encode: ERROR HW unavailable");
		return H264ENC_HW_RESERVED;
	}*/
	/* update in/out buffers */
	regs->input_lum_base = p_enc_in->bus_luma;
	regs->input_cb_base = p_enc_in->bus_chroma_u;
	regs->input_cr_base = p_enc_in->bus_chroma_v;

	regs->output_strm_base = p_enc_in->bus_out_buf;
	regs->output_strm_size = p_enc_in->out_buf_size;

	/* setup stabilization */
	if (p_enc_inst->pre_process.video_stab)
		regs->vs_next_luma_base = p_enc_in->bus_luma_stab;

	{
		enum _h264_enc_picture_coding_type ct = p_enc_in->coding_type;

		/* _status may affect the frame coding type */
		if (p_enc_inst->enc_status == H264ENCSTAT_START_STREAM)
			ct = H264ENC_INTRA_FRAME;
#ifdef VIDEOSTAB_ENABLED
		if (p_enc_inst->vs_sw_data.scene_change) {
			p_enc_inst->vs_sw_data.scene_change = 0;
			ct = H264ENC_INTRA_FRAME;
		}
#endif
		p_slice->prev_frame_num = p_slice->frame_num;

		/* _frame coding type defines the NAL unit type */
		switch (ct) {
		case H264ENC_INTRA_FRAME:
			/* IDR-slice */
			p_slice->nal_unit_type = IDR;
			p_slice->slice_type = ISLICE;
			p_slice->frame_num = 0;
			_h264_mad_init(&p_enc_inst->mad,
				       p_enc_inst->mb_per_frame);
			break;
		case H264ENC_PREDICTED_FRAME:
		default:
			/* non-IDR slice */
			p_slice->nal_unit_type = NONIDR;
			p_slice->slice_type = PSLICE;
			break;
		}
	}

	if (p_enc_inst->asic.regs.vpuid == 0x30)
		/* _rate control */
		_h264_before_pic_rc_new(&p_enc_inst->rate_control,
					p_enc_in->time_increment,
					p_slice->slice_type);
	else
		_h264_before_pic_rc(&p_enc_inst->rate_control,
				    p_enc_in->time_increment,
				    p_slice->slice_type);

	/* time stamp updated */
	_h264_update_sei_ts(&p_enc_inst->rate_control.sei,
			    p_enc_in->time_increment);

	/* rate control may choose to skip the frame */
	if (p_enc_inst->rate_control.frame_coded == ENCHW_NO) {
		APITRACE("H264_enc_strm_encode: OK, frame skipped");
		/* restore frame_num */
		p_slice->frame_num = p_slice->prev_frame_num;

		/*EWL_release_hw(p_enc_inst->asic.ewl);*/

		return H264ENC_FRAME_READY;
	}
#ifdef TRACE_STREAM
	trace_stream.frame_num = p_enc_inst->frame_cnt;
	trace_stream.id = 0;	/* _stream generated by SW */
	trace_stream.bit_cnt = 0;	/* _new frame */
#endif

#ifdef INTERNAL_TEST
	/* _configure the encoder instance according to the test vector */
	_h264_configure_test_before_frame(p_enc_inst);
#endif

	/* update any cropping/rotation/filling */
	_enc_pre_process(&p_enc_inst->asic, &p_enc_inst->pre_process);

	/* SEI message */
	{
		struct sei_s *sei = &p_enc_inst->rate_control.sei;

		if (sei->enabled == ENCHW_YES ||
		    sei->user_data_enabled == ENCHW_YES) {
			_h264_nal_unit_hdr(&p_enc_inst->stream, 0, SEI,
					   sei->byte_stream);

			if (sei->enabled == ENCHW_YES) {
				if (p_slice->nal_unit_type == IDR)
					_h264_buffering_sei
					    (&p_enc_inst->stream, sei);

				_h264_pic_timing_sei(&p_enc_inst->stream, sei);
			}

			if (sei->user_data_enabled == ENCHW_YES)
				_h264_user_data_unreg_sei(&p_enc_inst->stream,
							  sei);

			_h264_rbsp_trailing_bits(&p_enc_inst->stream);

			sei->nal_unit_size = p_enc_inst->stream.byte_cnt;
		}
	}

	/* _code one frame */
	ret = _h264_code_frame(p_enc_inst);

#ifdef TRACE_RECON
	_enc_dump_recon(&p_enc_inst->asic);
#endif

	if (ret != H264ENCODE_OK) {
		/* _error has occured and the frame is invalid */
		enum _h264_enc_ret to_user;

		switch (ret) {
		case H264ENCODE_TIMEOUT:
			APITRACE("H264_enc_strm_encode: ERROR HW timeout");
			to_user = H264ENC_HW_TIMEOUT;
			break;
		case H264ENCODE_HW_RESET:
			APITRACE
			    ("H264_enc_strm_encode: ERROR HW reset detected");
			to_user = H264ENC_HW_RESET;
			break;
		case H264ENCODE_HW_ERROR:
			APITRACE
			    ("H264_enc_strm_encode: ERROR HW bus access error");
			to_user = H264ENC_HW_BUS_ERROR;
			break;
		case H264ENCODE_SYSTEM_ERROR:
		default:
			/* _system error has occured, encoding can't continue */
			p_enc_inst->enc_status = H264ENCSTAT_ERROR;
			APITRACE
			    ("H264_enc_strm_encode: ERROR _fatal system error");
			to_user = H264ENC_SYSTEM_ERROR;
		}

		return to_user;
	}
#ifdef VIDEOSTAB_ENABLED
	/* _finalize video stabilization */
	if (p_enc_inst->pre_process.video_stab) {
		u32 no_motion;

		_vs_read_stab_data(p_enc_inst->asic.regs.reg_mirror,
				   &p_enc_inst->vs_hw_data);

		no_motion =
		    _vs_alg_stabilize(&p_enc_inst->vs_sw_data,
				     &p_enc_inst->vs_hw_data);
		if (no_motion)
			_vs_alg_reset(&p_enc_inst->vs_sw_data);

		/* update offset after stabilization */
		_vs_alg_get_result(&p_enc_inst->vs_sw_data,
				   &p_enc_inst->pre_process.hor_offset_src,
				   &p_enc_inst->pre_process.ver_offset_src);
	}
#endif

	/* filler data if needed */
	if (0) {
		u32 s =
		    _h264_filler_rc(&p_enc_inst->rate_control,
				   p_enc_inst->frame_cnt);

		if (s != 0)
			s = _h264_filler_nalu(&p_enc_inst->stream,
					    (s32)s,
					    p_enc_inst->
					    seq_parameter_set.byte_stream);
		p_enc_inst->filler_nal_size = s;
	}

	/* after stream buffer overflow discard the coded frame */
	if (p_enc_inst->stream.overflow == ENCHW_YES) {
		/* _error has occured and the frame is invalid */
		/* p_enc_out->coding_type = H264ENC_NOTCODED_FRAME; */
		APITRACE("ERROR output buffer too small");
		return H264ENC_OUTPUT_BUFFER_OVERFLOW;
	}

	/* rate control action after vop */
	{
		s32 stat;

		if (p_enc_inst->asic.regs.vpuid == 0x30)
			stat =
			    _h264_after_pic_rc_new(&p_enc_inst->rate_control,
						  regs->rlc_count,
						  p_enc_inst->stream.byte_cnt,
						  regs->qp_sum);
		else
			stat =
			    _h264_after_pic_rc(&p_enc_inst->rate_control,
					      regs->rlc_count,
					      p_enc_inst->stream.byte_cnt,
					      regs->qp_sum);
		_h264_mad_threshold(&p_enc_inst->mad, regs->mad_count);

		/* after HRD overflow discard the coded frame and go back
		   old time, just like not coded frame */
		if (stat == H264RC_OVERFLOW) {
			/* p_enc_out->coding_type = H264ENC_NOTCODED_FRAME; */
			p_slice->frame_num = p_slice->prev_frame_num;
			APITRACE("OK, frame discarded (HRD overflow)");
			return H264ENC_FRAME_READY;
		}
	}

	/* _use the reconstructed frame as the reference for the next frame */
	_enc_asic_recycle_internal_image(&p_enc_inst->asic.regs);

	/* _store the stream size and frame coding type in output structure */
	p_enc_out->stream_size = p_enc_inst->stream.byte_cnt;

	if (p_slice->nal_unit_type == IDR) {
		p_enc_out->coding_type = H264ENC_INTRA_FRAME;
		p_slice->idr_pic_id += 1;
		if (p_slice->idr_pic_id == H264ENC_IDR_ID_MODULO)
			p_slice->idr_pic_id = 0;
	} else {
		p_enc_out->coding_type = H264ENC_PREDICTED_FRAME;
	}

	/* _return NAL units' size table if requested */
	if (p_enc_in->p_nalu_size_buf != NULL)
		H264_get_nal_unit_sizes(p_enc_inst, p_enc_in->p_nalu_size_buf);

	/* frame was encoded so increment frame number */
	p_enc_inst->frame_cnt++;
	p_slice->frame_num++;
	p_slice->frame_num %= (1U << p_slice->frame_num_bits);

	p_enc_inst->enc_status = H264ENCSTAT_START_FRAME;

	APITRACE("H264_enc_strm_encode: OK");
	return H264ENC_FRAME_READY;
}

/*----------------------------------------------------------------------------
-
-    function name : H264_enc_strm_end
-    description   : ends a stream
-    return type   : H264_enc_ret
-    argument      : inst - encoder instance
-    argument      : p_enc_in - user provided input parameters
-                    p_enc_out - place where output info is returned
-----------------------------------------------------------------------------*/
enum _h264_enc_ret H264_enc_strm_end(_h264_enc_inst inst,
	const struct _h264_enc_in *p_enc_in, struct _h264_enc_out *p_enc_out)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;

	APITRACE("H264_enc_strm_end#");
	/* _check for illegal inputs */
	if ((p_enc_inst == NULL) ||
	    (p_enc_in == NULL) ||
	    (p_enc_out == NULL)) {
		APITRACE("ERROR null argument");
		return H264ENC_NULL_ARGUMENT;
	}

	/* _check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("ERROR invalid instance");
		return H264ENC_INSTANCE_ERROR;
	}

	/* _check status, this also makes sure that the instance is valid */
	if ((p_enc_inst->enc_status != H264ENCSTAT_START_FRAME) &&
	    (p_enc_inst->enc_status != H264ENCSTAT_START_STREAM)) {
		APITRACE("ERROR invalid status");
		return H264ENC_INVALID_STATUS;
	}

	p_enc_out->stream_size = 0;

	/* _check for invalid input values */
	if (p_enc_in->p_out_buf == NULL ||
	    (p_enc_in->out_buf_size < H264ENCSTRMSTART_MIN_BUF)) {
		APITRACE("ERROR invalid input. _stream buffer");
		return H264ENC_INVALID_ARGUMENT;
	}

	if (p_enc_in->p_nalu_size_buf != NULL &&
	    p_enc_in->nalu_size_buf_size < (2 * sizeof(u32))) {
		APITRACE("ERROR invalid input. NAL size buffer");
		return H264ENC_INVALID_ARGUMENT;
	}

	/* _set stream buffer and check the size */
	if (_h264_set_buffer(&p_enc_inst->stream, (u8 *)p_enc_in->p_out_buf,
			     (u32)p_enc_in->out_buf_size) != ENCHW_OK) {
		APITRACE("ERROR output buffer too small");
		return H264ENC_INVALID_ARGUMENT;
	}

	/* write end-of-stream code */
	/*H264_end_of_sequence(&p_enc_inst->stream,
	  &p_enc_inst->seq_parameter_set);*/

	/* bytes generated */
	p_enc_out->stream_size = p_enc_inst->stream.byte_cnt;

	if (p_enc_in->p_nalu_size_buf != NULL) {
		p_enc_in->p_nalu_size_buf[0] = p_enc_out->stream_size;
		p_enc_in->p_nalu_size_buf[1] = 0;
	}

	/* status == INIT   stream ended, next stream can be started */
	p_enc_inst->enc_status = H264ENCSTAT_INIT;

	APITRACE("H264_enc_strm_end: OK");
	return H264ENC_OK;
}

/*----------------------------------------------------------------------------
-
-    function name : H264_get_nal_unit_sizes
-    description   : writes each NAL unit size to the user supplied buffer.
-        takes sizes from the buffer written by HW. list ends
-        with a zero value.
-
-    return type   : void
-    argument      : p_enc_inst - encoder instance
-    argument      : p_nalu_size_buf - where to write the NAL sizes
-----------------------------------------------------------------------------*/
void H264_get_nal_unit_sizes(const struct h264_instance_s *p_enc_inst,
			     u32 *p_nalu_size_buf)
{
	const struct sei_s *sei = &p_enc_inst->rate_control.sei;
	const u32 *p_tmp;
	s32 nals = 0;

	if (sei->enabled == ENCHW_YES || sei->user_data_enabled == ENCHW_YES)
		/* first NAL is the SEI message */
		*p_nalu_size_buf++ = sei->nal_unit_size;

	if (p_enc_inst->slice.slice_size != 0)
		nals +=
		    (p_enc_inst->mb_per_frame + p_enc_inst->slice.slice_size -
		     1) / p_enc_inst->slice.slice_size;

	p_tmp = (u32 *)p_enc_inst->asic.size_tbl.nal.vir_addr;

	/* whole frame can be in one NAL unit */
	do {
		*p_nalu_size_buf++ = (*p_tmp++) / 8;	/* bits to bytes */
	} while ((--nals > 0) && (*p_tmp != 0));

	if (p_enc_inst->filler_nal_size)
		*p_nalu_size_buf++ = p_enc_inst->filler_nal_size;

	*p_nalu_size_buf = 0;	/* END of table */
}

/*----------------------------------------------------------------------------
-    function name : H264_enc_set_test_id
-    description   : _sets the encoder configuration according to a test vector
-    return type   : H264_enc_ret
-    argument      : inst - encoder instance
-    argument      : test_id - test vector ID
-----------------------------------------------------------------------------*/
enum _h264_enc_ret H264_enc_set_test_id(_h264_enc_inst inst, u32 test_id)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;
	(void)p_enc_inst;
	(void)test_id;

	APITRACE("H264_enc_set_test_id#");

#ifdef INTERNAL_TEST
	p_enc_inst->test_id = test_id;

	APITRACE("H264_enc_set_test_id# OK");
	return H264ENC_OK;
#else
	/* _software compiled without testing support, return error always */
	APITRACE
	    ("H264_enc_set_test_id# ERROR, testing disabled at compile time");
	return H264ENC_ERROR;
#endif
}
