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
       Version Information
-----------------------------------------------------------------------------*/

#define VP8ENC_MAJOR_VERSION 0
#define VP8ENC_MINOR_VERSION 4

#define VP8ENC_BUILD_MAJOR 0
#define VP8ENC_BUILD_MINOR 13
#define VP8ENC_BUILD_REVISION 0
#define VP8ENC_SW_BUILD ((VP8ENC_BUILD_MAJOR * 1000000) + \
(VP8ENC_BUILD_MINOR * 1000) + VP8ENC_BUILD_REVISION)

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "../include/vp8encapi.h"
#include "../include/enccommon.h"
#include "../include/vp8instance.h"
#include "../include/vp8init.h"
#include "../include/vp8codeframe.h"
#include "../include/vp8ratecontrol.h"
#include "../include/vp8putbits.h"

#ifdef INTERNAL_TEST
#include "../include/vp8testid.h"
#endif

#ifdef VIDEOSTAB_ENABLED
#include "../include/vidstabcommon.h"
#endif

/*----------------------------------------------------------------------------
    2. _external compiler flags
------------------------------------------------------------------------------

#define EVALUATION_LIMIT 300    max number of frames to encode

------------------------------------------------------------------------------
    3. _module defines
-----------------------------------------------------------------------------*/

/* _parameter limits */
#define VP8ENCSTRMENCODE_MIN_BUF       4096
#define VP8ENC_MAX_PP_INPUT_WIDTH      8176
#define VP8ENC_MAX_PP_INPUT_HEIGHT     8176
#define VP8ENC_MAX_BITRATE             (50000*1200)

#define VP8_BUS_ADDRESS_VALID(bus_address)	(((bus_address) != 0) && \
						 ((bus_address & 0x07) == 0))

/* HW ID check. VP8_enc_init() will fail if HW doesn't match. */
#define HW_ID_MASK	0xFFFF0000
#define HW_ID		0x48310000

/* _tracing macro */
#ifdef VP8ENC_TRACE
#define APITRACE(str)	_vp8_enc_trace(str)
#else
#define APITRACE(str)
#endif

/*----------------------------------------------------------------------------
    4. _local function prototypes
-----------------------------------------------------------------------------*/

static s32 _vs_check_size(u32 input_width, u32 input_height,
	u32 stabilized_width, u32 stabilized_height);

/*----------------------------------------------------------------------------
-
-    function name : VP8_enc_get_api_version
-    description   : _return the API version info
-
-    return type   : VP8_enc_api_version
-    argument      : void
-----------------------------------------------------------------------------*/
struct _vp8_enc_api_version _vp8_enc_get_api_version(void)
{
	struct _vp8_enc_api_version ver;

	ver.major = VP8ENC_MAJOR_VERSION;
	ver.minor = VP8ENC_MINOR_VERSION;

	APITRACE("VP8_enc_get_api_version# OK");
	return ver;
}

/*----------------------------------------------------------------------------
-    function name : VP8_enc_get_build
-    description   : _return the SW and HW build information
-
-    return type   : VP8_enc_build
-    argument      : void
-----------------------------------------------------------------------------*/
struct _vp8_enc_build _vp8_enc_get_build(void)
{
	struct _vp8_enc_build ver;

	ver.sw_build = VP8ENC_SW_BUILD;
	ver.hw_build = 0;	/*EWL_read_asicID();*/

	APITRACE("VP8_enc_get_build# OK");

	return ver;
}

/*----------------------------------------------------------------------------
-  function name : VP8_enc_init
-  description   : initialize an encoder instance and returns it to application
-
-  return type   : VP8_enc_ret
-  argument      : p_enc_cfg - initialization parameters
-                  inst_addr - where to save the created instance
-----------------------------------------------------------------------------*/
enum VP8_ENC_RET _vp8_enc_init(const struct _vp8_enc_config *p_enc_cfg,
			 _vp8_enc_inst *inst_addr)
{
	enum VP8_ENC_RET ret;
	struct vp8_instance_s *p_enc_inst = NULL;

	APITRACE("VP8_enc_init#");

	/* check that right shift on negative numbers is performed signed */
	/*lint -save -e* following check causes multiple lint messages */
#if (((-1) >> 1) != (-1))
#error _right bit-shifting (>>) does not preserve the sign
#endif
	/*lint -restore */

	/* _check for illegal inputs */
	if (p_enc_cfg == NULL || inst_addr == NULL) {
		APITRACE("ERROR null argument");
		return VP8ENC_NULL_ARGUMENT;
	}

	/* _check for correct HW */
	/*if ((EWL_read_asicID() & HW_ID_MASK) != HW_ID)
	   {
	   APITRACE("VP8_enc_init: ERROR _invalid HW ID");
	   return VP8ENC_ERROR;
	   } */

	/* _check that configuration is valid */
	if (_vp8_check_cfg(p_enc_cfg) == ENCHW_NOK) {
		APITRACE("ERROR invalid configuration");
		return VP8ENC_INVALID_ARGUMENT;
	}

	/* _initialize encoder instance and allocate memories */
	ret = _vp8_init(p_enc_cfg, &p_enc_inst);

	if (ret != VP8ENC_OK) {
		APITRACE("ERROR initialization failed");
		return ret;
	}

	/* _status == INIT   _initialization succesful */
	p_enc_inst->enc_status = VP8ENCSTAT_INIT;

	p_enc_inst->inst = p_enc_inst;	/* used as checksum */

	*inst_addr = (_vp8_enc_inst) p_enc_inst;

	/*get socket*/
	p_enc_inst->asic.regs.socket = vpu_client_init(VPU_ENC);

	APITRACE("OK");
	return VP8ENC_OK;
}

/*----------------------------------------------------------------------------
-
-    function name : VP8_enc_release
-    description   : _releases encoder instance and all associated resource
-
-    return type   : VP8_enc_ret
-    argument      : inst - the instance to be released
-----------------------------------------------------------------------------*/
enum VP8_ENC_RET _vp8_enc_release(_vp8_enc_inst inst)
{
	struct vp8_instance_s *p_enc_inst = (struct vp8_instance_s *)inst;

	APITRACE("VP8_enc_release#");

	/* _check for illegal inputs */
	if (p_enc_inst == NULL) {
		APITRACE("ERROR null argument");
		return VP8ENC_NULL_ARGUMENT;
	}

	/* _check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("ERROR invalid instance");
		return VP8ENC_INSTANCE_ERROR;
	}
#ifdef TRACE_STREAM
	_enc_close_stream_trace();
#endif

	vpu_client_release(p_enc_inst->asic.regs.socket);

	_vp8_shutdown(p_enc_inst);

	APITRACE("VP8_enc_release: OK");
	return VP8ENC_OK;
}

/*----------------------------------------------------------------------------
-
-    function name : VP8_enc_set_coding_ctrl
-    description   : _sets encoding parameters
-
-    return type   : VP8_enc_ret
-    argument      : inst - the instance in use
-                    p_code_params - user provided parameters
-----------------------------------------------------------------------------*/
enum VP8_ENC_RET _vp8_enc_set_coding_ctrl(_vp8_enc_inst inst,
	const struct _vp8_enc_coding_ctrl *p_code_params)
{
	struct vp8_instance_s *p_enc_inst = (struct vp8_instance_s *)inst;
	struct reg_values_s *regs;
	struct sps *sps;
	u32 area1 = 0, area2 = 0;

	APITRACE("VP8_enc_set_coding_ctrl#");

	/* _check for illegal inputs */
	if ((p_enc_inst == NULL) || (p_code_params == NULL)) {
		APITRACE("ERROR null argument");
		return VP8ENC_NULL_ARGUMENT;
	}

	/* _check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("ERROR invalid instance");
		return VP8ENC_INSTANCE_ERROR;
	}

	/* check limits */
	if (p_code_params->filter_level > VP8ENC_FILTER_LEVEL_AUTO ||
	    p_code_params->filter_sharpness > VP8ENC_FILTER_SHARPNESS_AUTO) {
		APITRACE("ERROR invalid parameter");
		return VP8ENC_INVALID_ARGUMENT;
	}

	if (p_code_params->cir_start > p_enc_inst->mb_per_frame ||
	    p_code_params->cir_interval > p_enc_inst->mb_per_frame) {
		APITRACE("ERROR invalid CIR value");
		return VP8ENC_INVALID_ARGUMENT;
	}

	if (p_code_params->intra_area.enable) {
		if (!(p_code_params->intra_area.top <=
		     p_code_params->intra_area.bottom &&
		      p_code_params->intra_area.bottom <
		     p_enc_inst->mb_per_col &&
		      p_code_params->intra_area.left <=
		     p_code_params->intra_area.right &&
		      p_code_params->intra_area.right <
		     p_enc_inst->mb_per_row)) {
			APITRACE("ERROR invalid intra_area");
			return VP8ENC_INVALID_ARGUMENT;
		}
	}

	if (p_code_params->roi1_area.enable) {
		if (!(p_code_params->roi1_area.top <=
		     p_code_params->roi1_area.bottom &&
		     p_code_params->roi1_area.bottom <
		     p_enc_inst->mb_per_col &&
		     p_code_params->roi1_area.left <=
		     p_code_params->roi1_area.right &&
		     p_code_params->roi1_area.right <
		     p_enc_inst->mb_per_row)) {
			APITRACE("ERROR invalid roi1_area");
			return VP8ENC_INVALID_ARGUMENT;
		}
		area1 = (p_code_params->roi1_area.right + 1 -
			 p_code_params->roi1_area.left) *
			(p_code_params->roi1_area.bottom + 1 -
			 p_code_params->roi1_area.top);
	}

	if (p_code_params->roi2_area.enable) {
		if (!p_code_params->roi1_area.enable) {
			APITRACE("ERROR roi2 enabled but not roi1");
			return VP8ENC_INVALID_ARGUMENT;
		}
		if (!(p_code_params->roi2_area.top <=
		     p_code_params->roi2_area.bottom &&
		     p_code_params->roi2_area.bottom <
		     p_enc_inst->mb_per_col &&
		     p_code_params->roi2_area.left <=
		     p_code_params->roi2_area.right &&
		     p_code_params->roi2_area.right <
		     p_enc_inst->mb_per_row)) {
			APITRACE("ERROR invalid roi2_area");
			return VP8ENC_INVALID_ARGUMENT;
		}
		area2 =
		    (p_code_params->roi2_area.right + 1 -
		     p_code_params->roi2_area.left) *
		    (p_code_params->roi2_area.bottom + 1 -
		     p_code_params->roi2_area.top);
	}

	if (area1 + area2 >= p_enc_inst->mb_per_frame) {
		APITRACE("ERROR invalid roi (whole frame)");
		return VP8ENC_INVALID_ARGUMENT;
	}

	if (p_code_params->roi1_delta_qp < -50 ||
	    p_code_params->roi1_delta_qp > 0 ||
	    p_code_params->roi2_delta_qp < -50 ||
	    p_code_params->roi2_delta_qp > 0) {
		APITRACE("ERROR invalid ROI delta QP");
		return VP8ENC_INVALID_ARGUMENT;
	}

	sps = &p_enc_inst->sps;

	/* TODO check limits */
	sps->filter_type = p_code_params->filter_type;
	if (p_code_params->filter_level == VP8ENC_FILTER_LEVEL_AUTO) {
		sps->auto_filter_level = 1;
		sps->filter_level = 0;
	} else {
		sps->auto_filter_level = 0;
		sps->filter_level = p_code_params->filter_level;
	}

	if (p_code_params->filter_sharpness == VP8ENC_FILTER_SHARPNESS_AUTO) {
		sps->auto_filter_sharpness = 1;
		sps->filter_sharpness = 0;
	} else {
		sps->auto_filter_sharpness = 0;
		sps->filter_sharpness = p_code_params->filter_sharpness;
	}

	sps->dct_partitions = p_code_params->dct_partitions;
	sps->partition_cnt = 2 + (1 << sps->dct_partitions);
	sps->refresh_entropy = p_code_params->error_resilient ? 0 : 1;
	sps->quarter_pixel_mv = p_code_params->quarter_pixel_mv;
	sps->split_mv = p_code_params->split_mv;

	regs = &p_enc_inst->asic.regs;
	regs->cir_start = p_code_params->cir_start;
	regs->cir_interval = p_code_params->cir_interval;
	if (p_code_params->intra_area.enable) {
		regs->intra_area_top = p_code_params->intra_area.top;
		regs->intra_area_left = p_code_params->intra_area.left;
		regs->intra_area_bottom = p_code_params->intra_area.bottom;
		regs->intra_area_right = p_code_params->intra_area.right;
	}
	if (p_code_params->roi1_area.enable) {
		regs->roi1_top = p_code_params->roi1_area.top;
		regs->roi1_left = p_code_params->roi1_area.left;
		regs->roi1_bottom = p_code_params->roi1_area.bottom;
		regs->roi1_right = p_code_params->roi1_area.right;
	}
	if (p_code_params->roi2_area.enable) {
		regs->roi2_top = p_code_params->roi2_area.top;
		regs->roi2_left = p_code_params->roi2_area.left;
		regs->roi2_bottom = p_code_params->roi2_area.bottom;
		regs->roi2_right = p_code_params->roi2_area.right;
	}

	/* ROI setting updates the segmentation map usage */
	if (p_code_params->roi1_area.enable ||
	    p_code_params->roi2_area.enable) {
		p_enc_inst->ppss.pps->segment_enabled = 1;
	} else {
		p_enc_inst->ppss.pps->segment_enabled = 0;
		/* disabling ROI will clear the segment ID map */
		memset(p_enc_inst->asic.segment_map.vir_addr, 0,
		       p_enc_inst->asic.segment_map.size);
	}
	p_enc_inst->ppss.pps->sgm.map_modified = true;

	regs->roi1_delta_qp = -p_code_params->roi1_delta_qp;
	regs->roi2_delta_qp = -p_code_params->roi2_delta_qp;

	APITRACE("VP8_enc_set_coding_ctrl: OK");
	return VP8ENC_OK;
}

/*----------------------------------------------------------------------------
-
-    function name : VP8_enc_get_coding_ctrl
-    description   : _returns current encoding parameters
-
-    return type   : VP8_enc_ret
-    argument      : inst - the instance in use
-                    p_code_params - palce where parameters are returned
-----------------------------------------------------------------------------*/
enum VP8_ENC_RET _vp8_enc_get_coding_ctrl(_vp8_enc_inst inst,
				    struct _vp8_enc_coding_ctrl *p_code_params)
{
	struct vp8_instance_s *p_enc_inst = (struct vp8_instance_s *)inst;
	struct reg_values_s *regs;
	struct sps *sps;

	APITRACE("VP8_enc_get_coding_ctrl#");

	/* _check for illegal inputs */
	if ((p_enc_inst == NULL) || (p_code_params == NULL)) {
		APITRACE("VP8_enc_get_coding_ctrl: ERROR _null argument");
		return VP8ENC_NULL_ARGUMENT;
	}

	/* _check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("VP8_enc_get_coding_ctrl: ERROR _invalid instance");
		return VP8ENC_INSTANCE_ERROR;
	}

	sps = &p_enc_inst->sps;

	p_code_params->interpolation_filter = 1;/* only bicubic supported */
	p_code_params->dct_partitions = sps->dct_partitions;
	p_code_params->quarter_pixel_mv = sps->quarter_pixel_mv;
	p_code_params->split_mv = sps->split_mv;
	p_code_params->filter_type = sps->filter_type;
	p_code_params->error_resilient = !sps->refresh_entropy;

	if (sps->auto_filter_level)
		p_code_params->filter_level = VP8ENC_FILTER_LEVEL_AUTO;
	else
		p_code_params->filter_level = sps->filter_level;

	if (sps->auto_filter_sharpness)
		p_code_params->filter_sharpness = VP8ENC_FILTER_SHARPNESS_AUTO;
	else
		p_code_params->filter_sharpness = sps->filter_sharpness;

	regs = &p_enc_inst->asic.regs;
	p_code_params->cir_start = regs->cir_start;
	p_code_params->cir_interval = regs->cir_interval;
	p_code_params->intra_area.enable =
	    regs->intra_area_top < p_enc_inst->mb_per_col ? 1 : 0;
	p_code_params->intra_area.top = regs->intra_area_top;
	p_code_params->intra_area.left = regs->intra_area_left;
	p_code_params->intra_area.bottom = regs->intra_area_bottom;
	p_code_params->intra_area.right = regs->intra_area_right;

	APITRACE("OK");
	return VP8ENC_OK;
}

/*----------------------------------------------------------------------------
-
-    function name : VP8_enc_set_rate_ctrl
-    description   : _sets rate control parameters
-
-    return type   : VP8_enc_ret
-    argument      : inst - the instance in use
-                    p_rate_ctrl - user provided parameters
-----------------------------------------------------------------------------*/
enum VP8_ENC_RET _vp8_enc_set_rate_ctrl(_vp8_enc_inst inst,
	const struct _vp8_enc_rate_ctrl *p_rate_ctrl)
{
	struct vp8_instance_s *p_enc_inst = (struct vp8_instance_s *)inst;
	struct vp8_rate_control_s rc_tmp;

	APITRACE("VP8_enc_set_rate_ctrl#");

	/* _check for illegal inputs */
	if ((p_enc_inst == NULL) || (p_rate_ctrl == NULL)) {
		APITRACE("ERROR null argument");
		return VP8ENC_NULL_ARGUMENT;
	}

	/* _check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("ERROR invalid instance");
		return VP8ENC_INSTANCE_ERROR;
	}

	/* TODO _check for invalid values */

	rc_tmp = p_enc_inst->rate_control;
	rc_tmp.qp_hdr = p_rate_ctrl->qp_hdr;
	rc_tmp.pic_rc = p_rate_ctrl->picture_rc;
	rc_tmp.pic_skip = p_rate_ctrl->picture_skip;
	rc_tmp.qp_min = p_rate_ctrl->qp_min;
	rc_tmp.qp_max = p_rate_ctrl->qp_max;
	rc_tmp.virtual_buffer.bit_rate = p_rate_ctrl->bit_per_second;
	rc_tmp.gop_len = p_rate_ctrl->bitrate_window;
	rc_tmp.intra_qp_delta = p_rate_ctrl->intra_qp_delta;
	rc_tmp.fixed_intra_qp = p_rate_ctrl->fixed_intra_qp;
	rc_tmp.intra_picture_rate = p_rate_ctrl->intra_picture_rate;
	rc_tmp.golden_picture_rate = p_rate_ctrl->golden_picture_rate;
	rc_tmp.altref_picture_rate = p_rate_ctrl->altref_picture_rate;
	rc_tmp.out_rate_denom = p_rate_ctrl->out_rate_denom;
	rc_tmp.out_rate_num = p_rate_ctrl->out_rate_num;

	_vp8_init_rc(&rc_tmp, p_enc_inst->enc_status == VP8ENCSTAT_INIT);

	/* set final values into instance */
	p_enc_inst->rate_control = rc_tmp;

	APITRACE("VP8_enc_set_rate_ctrl: OK");
	return VP8ENC_OK;
}

/*----------------------------------------------------------------------------
-
-    function name : VP8_enc_get_rate_ctrl
-    description   : _return current rate control parameters
-
-    return type   : VP8_enc_ret
-    argument      : inst - the instance in use
-                    p_rate_ctrl - place where parameters are returned
-----------------------------------------------------------------------------*/
enum VP8_ENC_RET _vp8_enc_get_rate_ctrl(_vp8_enc_inst inst,
	struct _vp8_enc_rate_ctrl *p_rate_ctrl)
{
	struct vp8_instance_s *p_enc_inst = (struct vp8_instance_s *)inst;

	APITRACE("VP8_enc_get_rate_ctrl#");

	/* _check for illegal inputs */
	if ((p_enc_inst == NULL) || (p_rate_ctrl == NULL)) {
		APITRACE("ERROR null argument");
		return VP8ENC_NULL_ARGUMENT;
	}

	/* _check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("ERROR invalid instance");
		return VP8ENC_INSTANCE_ERROR;
	}

	p_rate_ctrl->qp_hdr = p_enc_inst->rate_control.qp_hdr;
	p_rate_ctrl->picture_rc = p_enc_inst->rate_control.pic_rc;
	p_rate_ctrl->picture_skip = p_enc_inst->rate_control.pic_skip;
	p_rate_ctrl->qp_min = p_enc_inst->rate_control.qp_min;
	p_rate_ctrl->qp_max = p_enc_inst->rate_control.qp_max;
	p_rate_ctrl->bit_per_second =
	    p_enc_inst->rate_control.virtual_buffer.bit_rate;
	p_rate_ctrl->bitrate_window = p_enc_inst->rate_control.gop_len;
	p_rate_ctrl->intra_qp_delta = p_enc_inst->rate_control.intra_qp_delta;
	p_rate_ctrl->fixed_intra_qp = p_enc_inst->rate_control.fixed_intra_qp;
	p_rate_ctrl->intra_picture_rate =
	    p_enc_inst->rate_control.intra_picture_rate;
	p_rate_ctrl->golden_picture_rate =
	    p_enc_inst->rate_control.golden_picture_rate;
	p_rate_ctrl->altref_picture_rate =
	    p_enc_inst->rate_control.altref_picture_rate;
	p_rate_ctrl->out_rate_num = p_enc_inst->rate_control.out_rate_num;
	p_rate_ctrl->out_rate_denom = p_enc_inst->rate_control.out_rate_denom;

	APITRACE("OK");
	return VP8ENC_OK;
}

/*----------------------------------------------------------------------------
-    function name   : VS_check_size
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
	/* input picture minimum dimensions */
	if ((input_width < 104) || (input_height < 104))
		return 1;

	/* stabilized picture minimum  values */
	if ((stabilized_width < 96) || (stabilized_height < 96))
		return 1;

	/* stabilized dimensions multiple of 4 */
	if (((stabilized_width & 3) != 0) || ((stabilized_height & 3) != 0))
		return 1;

	return 0;
}

/*----------------------------------------------------------------------------
-    function name   : VP8_enc_set_pre_processing
-    description     : _sets the preprocessing parameters
-    return type     : VP8_enc_ret
-    argument        : inst - encoder instance in use
-    argument        : p_pre_proc_cfg - user provided parameters
-----------------------------------------------------------------------------*/
enum VP8_ENC_RET _vp8_enc_set_pre_processing(_vp8_enc_inst inst,
	const struct _vp8_enc_pre_processing_cfg *p_pre_proc_cfg)
{
	struct vp8_instance_s *p_enc_inst = (struct vp8_instance_s *)inst;
	struct pre_process_s pp_tmp;

	APITRACE("VP8_enc_set_pre_processing#");

	/* check for illegal inputs */
	if ((inst == NULL) || (p_pre_proc_cfg == NULL)) {
		APITRACE("ERROR null argument");
		return VP8ENC_NULL_ARGUMENT;
	}

	/* check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("ERROR invalid instance");
		return VP8ENC_INSTANCE_ERROR;
	}

	if (p_pre_proc_cfg->orig_width > VP8ENC_MAX_PP_INPUT_WIDTH ||
	    p_pre_proc_cfg->orig_height > VP8ENC_MAX_PP_INPUT_HEIGHT) {
		APITRACE("ERROR too big input image");
		return VP8ENC_INVALID_ARGUMENT;
	}

	if (p_pre_proc_cfg->input_type > VP8ENC_BGR101010) {
		APITRACE("ERROR invalid YUV type");
		return VP8ENC_INVALID_ARGUMENT;
	}

	if (p_pre_proc_cfg->rotation > VP8ENC_ROTATE_90L) {
		APITRACE("ERROR invalid rotation");
		return VP8ENC_INVALID_ARGUMENT;
	}

	/* _encoded frame resolution as set in _init() */
	pp_tmp.lum_width = p_enc_inst->pre_process.lum_width;
	pp_tmp.lum_height = p_enc_inst->pre_process.lum_height;

	pp_tmp.lum_height_src = p_pre_proc_cfg->orig_height;
	pp_tmp.lum_width_src = p_pre_proc_cfg->orig_width;
	pp_tmp.rotation = p_pre_proc_cfg->rotation;
	pp_tmp.input_format = p_pre_proc_cfg->input_type;
	pp_tmp.video_stab = (p_pre_proc_cfg->video_stabilization != 0) ? 1 : 0;

	if (p_pre_proc_cfg->video_stabilization == 0) {
		pp_tmp.hor_offset_src = p_pre_proc_cfg->x_offset;
		pp_tmp.ver_offset_src = p_pre_proc_cfg->y_offset;
	} else {
		pp_tmp.hor_offset_src = 0;
		pp_tmp.ver_offset_src = 0;
	}

	/* check for invalid values */
	if (_vp8__enc_pre_process_check(&pp_tmp) != ENCHW_OK) {
		APITRACE("ERROR invalid cropping values");
		return VP8ENC_INVALID_ARGUMENT;
	}

	if (pp_tmp.video_stab != 0) {
		u32 width = pp_tmp.lum_width;
		u32 height = pp_tmp.lum_height;
		s32 ret;

		if (pp_tmp.rotation) {
			u32 tmp = width;
			width = height;
			height = tmp;
		}

		ret = _vs_check_size(pp_tmp.lum_width_src,
				     pp_tmp.lum_height_src,
				     width, height);
		if (ret != 0) {
			APITRACE("ERROR invalid size for stabilization");
			return VP8ENC_INVALID_ARGUMENT;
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
	VP8__enc_set_color_conversion(&pp_tmp, &p_enc_inst->asic);

	/* _set final values into instance */
	p_enc_inst->pre_process = pp_tmp;

	APITRACE("VP8_enc_set_pre_processing: OK");

	return VP8ENC_OK;
}

/*----------------------------------------------------------------------------
-  function name   : VP8_enc_get_pre_processing
-  description     : _returns current preprocessing parameters
-  return type     : VP8_enc_ret
-  argument        : inst - encoder instance
-  argument        : p_pre_proc_cfg - place where the parameters are returned
-----------------------------------------------------------------------------*/
enum VP8_ENC_RET _vp8_enc_get_pre_processing(_vp8_enc_inst inst,
	struct _vp8_enc_pre_processing_cfg *p_pre_proc_cfg)
{
	struct vp8_instance_s *p_enc_inst = (struct vp8_instance_s *)inst;
	struct pre_process_s *pp;

	APITRACE("VP8_enc_get_pre_processing#");

	/* _check for illegal inputs */
	if ((inst == NULL) || (p_pre_proc_cfg == NULL)) {
		APITRACE("VP8_enc_get_pre_processing: ERROR _null argument");
		return VP8ENC_NULL_ARGUMENT;
	}

	/* _check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("VP8_enc_get_pre_processing: ERROR _invalid instance");
		return VP8ENC_INSTANCE_ERROR;
	}

	pp = &p_enc_inst->pre_process;

	p_pre_proc_cfg->orig_width = pp->lum_width_src;
	p_pre_proc_cfg->orig_height = pp->lum_height_src;
	p_pre_proc_cfg->x_offset = pp->hor_offset_src;
	p_pre_proc_cfg->y_offset = pp->ver_offset_src;
	p_pre_proc_cfg->input_type = pp->input_format;
	p_pre_proc_cfg->rotation = pp->rotation;
	p_pre_proc_cfg->video_stabilization = pp->video_stab;
	p_pre_proc_cfg->color_conversion.type = pp->color_conversion_type;

	APITRACE("VP8_enc_get_pre_processing: OK");
	return VP8ENC_OK;
}

/*----------------------------------------------------------------------------
-
-    function name : VP8_enc_strm_encode
-    description   : _encodes a new picture
-    return type   : VP8_enc_ret
-    argument      : inst - encoder instance
-    argument      : p_enc_in - user provided input parameters
-                    p_enc_out - place where output info is returned
-----------------------------------------------------------------------------*/
enum VP8_ENC_RET _vp8_enc_strm_encode(_vp8_enc_inst inst,
	const struct _vp8_enc_in *p_enc_in, struct _vp8_enc_out *p_enc_out,
	struct testbench_s *cml)
{
	struct vp8_instance_s *p_enc_inst = (struct vp8_instance_s *)inst;
	struct reg_values_s *regs;
	enum vp8_encode_frame_e ret;
	struct pic_buffer *pic_buffer;
	s32 i;
	enum VP8_ENC_PICTURE_CODING_TYPE ct;

	APITRACE("VP8_enc_strm_encode#");

	/* check for illegal inputs */
	if ((p_enc_inst == NULL) || (p_enc_in == NULL) || (p_enc_out == NULL)) {
		APITRACE("VP8_enc_strm_encode: ERROR _null argument");
		return VP8ENC_NULL_ARGUMENT;
	}

	/* check for existing instance */
	if (p_enc_inst->inst != p_enc_inst) {
		APITRACE("VP8_enc_strm_encode: ERROR _invalid instance");
		return VP8ENC_INSTANCE_ERROR;
	}

	/* clear the output structure */
	p_enc_out->coding_type = VP8ENC_NOTCODED_FRAME;
	p_enc_out->frame_size = 0;
	for (i = 0; i < 9; i++) {
		p_enc_out->p_out_buf[i] = NULL;
		p_enc_out->stream_size[i] = 0;
	}

#ifdef EVALUATION_LIMIT
	/* check for evaluation limit */
	if (p_enc_inst->frame_cnt >= EVALUATION_LIMIT) {
		APITRACE("VP8_enc_strm_encode: OK _evaluation limit exceeded");
		return VP8ENC_OK;
	}
#endif

	/* check status, ERROR not allowed */
	if ((p_enc_inst->enc_status != VP8ENCSTAT_INIT) &&
	    (p_enc_inst->enc_status != VP8ENCSTAT_KEYFRAME) &&
	    (p_enc_inst->enc_status != VP8ENCSTAT_START_FRAME)) {
		APITRACE("ERROR invalid status");
		return VP8ENC_INVALID_STATUS;
	}

	/* check for invalid input values */
	if ((!VP8_BUS_ADDRESS_VALID(p_enc_in->bus_out_buf)) ||
	    (p_enc_in->p_out_buf == NULL) ||
	    (p_enc_in->out_buf_size < VP8ENCSTRMENCODE_MIN_BUF) ||
	    (p_enc_in->coding_type > VP8ENC_PREDICTED_FRAME)) {
		APITRACE("ERROR invalid input. _output buffer");
		return VP8ENC_INVALID_ARGUMENT;
	}

	switch (p_enc_inst->pre_process.input_format) {
	case VP8ENC_YUV420_PLANAR:
		if (!VP8_BUS_ADDRESS_VALID(p_enc_in->bus_chroma_v)) {
			APITRACE("ERROR invalid input bus_chromaU");
			return VP8ENC_INVALID_ARGUMENT;
		}
		/* fall through */
	case VP8ENC_YUV420_SEMIPLANAR:
		if (!VP8_BUS_ADDRESS_VALID(p_enc_in->bus_chroma_u)) {
			APITRACE("ERROR invalid input bus_chromaU");
			return VP8ENC_INVALID_ARGUMENT;
		}
		/* fall through */
	case VP8ENC_YUV422_INTERLEAVED_YUYV:
	case VP8ENC_YUV422_INTERLEAVED_UYVY:
	case VP8ENC_RGB565:
	case VP8ENC_BGR565:
	case VP8ENC_RGB555:
	case VP8ENC_BGR555:
	case VP8ENC_RGB444:
	case VP8ENC_BGR444:
	case VP8ENC_RGB888:
	case VP8ENC_BGR888:
	case VP8ENC_RGB101010:
	case VP8ENC_BGR101010:
		if (!VP8_BUS_ADDRESS_VALID(p_enc_in->bus_luma)) {
			APITRACE("ERROR invalid input bus_luma");
			return VP8ENC_INVALID_ARGUMENT;
		}
		break;
	default:
		APITRACE("ERROR invalid input format");
		return VP8ENC_INVALID_ARGUMENT;
	}

	if (p_enc_inst->pre_process.video_stab) {
		if (!VP8_BUS_ADDRESS_VALID(p_enc_in->bus_luma_stab)) {
			APITRACE("ERROR invalid input bus_luma_stab");
			return VP8ENC_INVALID_ARGUMENT;
		}
	}

	/* some shortcuts */
	regs = &p_enc_inst->asic.regs;

	/* update in/out buffers */
	regs->input_lum_base = p_enc_in->bus_luma;
	regs->input_cb_base = p_enc_in->bus_chroma_u;
	regs->input_cr_base = p_enc_in->bus_chroma_v;

	/* try to reserve the HW resource */
	/*if(EWL_reserve_hw(p_enc_inst->asic.ewl) == EWL_ERROR) {
		APITRACE("VP8_enc_strm_encode: ERROR HW unavailable");
		return VP8ENC_HW_RESERVED;
	} */

	/* setup stabilization */
	if (p_enc_inst->pre_process.video_stab)
		regs->vs_next_luma_base = p_enc_in->bus_luma_stab;

	/* choose frame coding type */
	ct = p_enc_in->coding_type;

	/* status may affect the frame coding type */
	if ((p_enc_inst->enc_status == VP8ENCSTAT_INIT) ||
	    (p_enc_inst->enc_status == VP8ENCSTAT_KEYFRAME))
		ct = VP8ENC_INTRA_FRAME;

#ifdef VIDEOSTAB_ENABLED
	if (p_enc_inst->vs_sw_data.scene_change) {
		p_enc_inst->vs_sw_data.scene_change = 0;
		ct = VP8ENC_INTRA_FRAME;
	}
#endif

	/* divide stream buffer for every partition */
	{
		s32 ret;
		u8 *p_start = (u8 *)p_enc_in->p_out_buf;
		u8 *p_end;
		u32 bus_addr = p_enc_in->bus_out_buf;
		s32 buf_size = p_enc_in->out_buf_size;
		s32 status = ENCHW_OK;

		/* frame tag 10 bytes (I-frame) or 3 bytes (P-frame),
		 * written by SW at end of frame */
		p_end = p_start + 3;
		if (ct == VP8ENC_INTRA_FRAME)
			p_end += 7;
		ret = _vp8_set_buffer(&p_enc_inst->buffer[0],
				      p_start, p_end - p_start);
		if (ret == ENCHW_NOK)
			status = ENCHW_NOK;

		/* strm_base is not 64-bit aligned now but that
		   will be taken care of in _code_frame() */
		bus_addr += p_end - p_start;
		regs->output_strm_base = bus_addr;

		/* 10% for frame header and mb control partition. */
		p_start = p_end;
		p_end = p_start + buf_size / 10;
		/* 64-bit aligned address */
		p_end = (u8 *)((size_t)p_end & ~0x7);
		ret = _vp8_set_buffer(&p_enc_inst->buffer[1],
				      p_start, p_end - p_start);
		if (ret == ENCHW_NOK)
			status = ENCHW_NOK;

		bus_addr += p_end - p_start;
		regs->partition_base[0] = bus_addr;

		/* the rest is divided for one or two DCT partitions */
		p_start = p_end;
		if (p_enc_inst->sps.dct_partitions)
			p_end = p_start + 9 * buf_size / 20;
		else
			p_end = ((u8 *)p_enc_in->p_out_buf) + buf_size;
		/* 64-bit aligned address */
		p_end = (u8 *)((size_t)p_end & ~0x7);
		ret = _vp8_set_buffer(&p_enc_inst->buffer[2],
				      p_start, p_end - p_start);
		if (ret == ENCHW_NOK)
			status = ENCHW_NOK;

		bus_addr += p_end - p_start;
		regs->partition_base[1] = bus_addr;
		/* ASIC stream buffer limit, the same limit is
		   used for all partitions */
		regs->output_strm_size = p_end - p_start;

		p_start = p_end;
		if (p_enc_inst->sps.dct_partitions) {
			p_end = ((u8 *)p_enc_in->p_out_buf) + buf_size;
			ret = _vp8_set_buffer(&p_enc_inst->buffer[3],
					      p_start, p_end - p_start);
			if (ret == ENCHW_NOK)
				status = ENCHW_NOK;
		}

		if (status == ENCHW_NOK) {
			APITRACE("ERROR invalid output buffer");
			return VP8ENC_INVALID_ARGUMENT;
		}
	}

	/* initialize picture buffer and ref pic list according to frame type*/
	pic_buffer = &p_enc_inst->pic_buffer;
	pic_buffer->cur_pic->show = 1;
	pic_buffer->cur_pic->poc = p_enc_inst->frame_cnt;
	pic_buffer->cur_pic->i_frame = (ct == VP8ENC_INTRA_FRAME);
	_initialize_picture_buffer(pic_buffer);

	/* set picture buffer according to frame coding type */
	if (ct == VP8ENC_PREDICTED_FRAME) {
		pic_buffer->cur_pic->p_frame = 1;
		pic_buffer->cur_pic->arf =
		    (p_enc_in->arf & VP8ENC_REFRESH) ? 1 : 0;
		pic_buffer->cur_pic->grf =
		    (p_enc_in->grf & VP8ENC_REFRESH) ? 1 : 0;
		pic_buffer->cur_pic->ipf =
		    (p_enc_in->ipf & VP8ENC_REFRESH) ? 1 : 0;
		pic_buffer->ref_pic_list[0].search =
		    (p_enc_in->ipf & VP8ENC_REFERENCE) ? 1 : 0;
		pic_buffer->ref_pic_list[1].search =
		    (p_enc_in->grf & VP8ENC_REFERENCE) ? 1 : 0;
		pic_buffer->ref_pic_list[2].search =
		    (p_enc_in->arf & VP8ENC_REFERENCE) ? 1 : 0;
	}

	/* rate control */
	_vp8_before_pic_rc(&p_enc_inst->rate_control, p_enc_in->time_increment,
			   pic_buffer->cur_pic->i_frame);

	/* rate control may choose to skip the frame */
	if (p_enc_inst->rate_control.frame_coded == ENCHW_NO) {
		APITRACE("OK, frame skipped");
		/*EWL_release_hw(p_enc_inst->asic.ewl);*/
		return VP8ENC_FRAME_READY;
	}

	/* TODO: RC can set frame to grf and copy grf to arf */
	if (p_enc_inst->rate_control.golden_picture_rate) {
		pic_buffer->cur_pic->grf = 1;
		if (!pic_buffer->cur_pic->arf)
			pic_buffer->ref_pic_list[1].arf = 1;
	}

	/* set some frame coding parameters before internal test configure */
	_vp8_set_frame_params(p_enc_inst);

#ifdef TRACE_STREAM
	trace_stream.frame_num = p_enc_inst->frame_cnt;
	trace_stream.id = 0;	/* _stream generated by SW */
	trace_stream.bit_cnt = 0;	/* _new frame */
#endif

#ifdef INTERNAL_TEST
	/* configure the encoder instance according to the test vector */
	_vp8_configure_test_before_frame(p_enc_inst);
#endif

	/* update any cropping/rotation/filling */
	VP8__enc_pre_process(&p_enc_inst->asic, &p_enc_inst->pre_process);

	/* get the reference frame buffers from picture buffer */
	_picture_buffer_set_ref(pic_buffer, &p_enc_inst->asic);

	/* code one frame */
	ret = _vp8_code_frame(p_enc_inst, cml);

#ifdef TRACE_RECON
	_enc_dump_recon(&p_enc_inst->asic);
#endif

	if (ret != VP8ENCODE_OK) {
		/* error has occured and the frame is invalid */
		enum VP8_ENC_RET to_user;

		switch (ret) {
		case VP8ENCODE_TIMEOUT:
			APITRACE("ERROR HW/IRQ timeout");
			to_user = VP8ENC_HW_TIMEOUT;
			break;
		case VP8ENCODE_HW_RESET:
			APITRACE("ERROR HW reset detected");
			to_user = VP8ENC_HW_RESET;
			break;
		case VP8ENCODE_HW_ERROR:
			APITRACE("ERROR HW bus access error");
			to_user = VP8ENC_HW_BUS_ERROR;
			break;
		case VP8ENCODE_SYSTEM_ERROR:
		default:
			/* system error has occured, encoding can't continue */
			p_enc_inst->enc_status = VP8ENCSTAT_ERROR;
			APITRACE("ERROR fatal system error");
			to_user = VP8ENC_SYSTEM_ERROR;
		}

		return to_user;
	}
#ifdef VIDEOSTAB_ENABLED
	/* finalize video stabilization */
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

	p_enc_out->motion_vectors = (s8 *)p_enc_inst->asic.mv_output.vir_addr;

	/* _after stream buffer overflow discard the coded frame */
	if (_vp8_buffer_overflow(&p_enc_inst->buffer[1]) == ENCHW_NOK) {
		/* frame discarded, reference frame corrupted,
		   next must be intra. */
		p_enc_inst->enc_status = VP8ENCSTAT_KEYFRAME;
		p_enc_inst->prev_frame_lost = 1;
		APITRACE("ERROR output buffer too small");
		return VP8ENC_OUTPUT_BUFFER_OVERFLOW;
	}

	/* _store the stream size and frame coding type in output structure */
	p_enc_out->p_out_buf[0] = (u32 *)p_enc_inst->buffer[0].p_data;
	p_enc_out->p_out_buf[1] = (u32 *)p_enc_inst->buffer[2].p_data;
	if (p_enc_inst->sps.dct_partitions)
		p_enc_out->p_out_buf[2] = (u32 *)p_enc_inst->buffer[3].p_data;
	p_enc_out->stream_size[0] = p_enc_inst->buffer[0].byte_cnt +
	    p_enc_inst->buffer[1].byte_cnt;
	p_enc_out->stream_size[1] = p_enc_inst->buffer[2].byte_cnt;
	if (p_enc_inst->sps.dct_partitions)
		p_enc_out->stream_size[2] = p_enc_inst->buffer[3].byte_cnt;

	/* _total frame size */
	p_enc_out->frame_size =
	    p_enc_out->stream_size[0] + p_enc_out->stream_size[1] +
	    p_enc_out->stream_size[2];

	/* _rate control action after frame */
	VP8_after_pic_rc(&p_enc_inst->rate_control, p_enc_out->frame_size);

	if (pic_buffer->cur_pic->i_frame) {
		p_enc_out->coding_type = VP8ENC_INTRA_FRAME;
		p_enc_out->arf = 0;
		p_enc_out->grf = 0;
		p_enc_out->ipf = 0;
	} else {
		p_enc_out->coding_type = VP8ENC_PREDICTED_FRAME;
		p_enc_out->ipf =
		    pic_buffer->ref_pic_list[0].search ? VP8ENC_REFERENCE : 0;
		p_enc_out->grf =
		    pic_buffer->ref_pic_list[1].search ? VP8ENC_REFERENCE : 0;
		p_enc_out->arf =
		    pic_buffer->ref_pic_list[2].search ? VP8ENC_REFERENCE : 0;
	}

	/* _mark which reference frame was refreshed */
	p_enc_out->arf |= pic_buffer->cur_pic->arf ? VP8ENC_REFRESH : 0;
	p_enc_out->grf |= pic_buffer->cur_pic->grf ? VP8ENC_REFRESH : 0;
	p_enc_out->ipf |= pic_buffer->cur_pic->ipf ? VP8ENC_REFRESH : 0;

	_update_picture_buffer(pic_buffer);

	/* _frame was encoded so increment frame number */
	p_enc_inst->frame_cnt++;
	p_enc_inst->enc_status = VP8ENCSTAT_START_FRAME;
	p_enc_inst->prev_frame_lost = 0;

	APITRACE("VP8_enc_strm_encode: OK");
	return VP8ENC_FRAME_READY;
}

/*----------------------------------------------------------------------------
-  function name : VP8_enc_set_test_id
-  description   : _sets the encoder configuration according to a test vector
-  return type   : VP8_enc_ret
-  argument      : inst - encoder instance
-  argument      : test_id - test vector ID
-----------------------------------------------------------------------------*/
enum VP8_ENC_RET _vp8_enc_set_test_id(_vp8_enc_inst inst, u32 test_id)
{
	struct vp8_instance_s *p_enc_inst = (struct vp8_instance_s *)inst;
	(void)p_enc_inst;
	(void)test_id;

	APITRACE("VP8_enc_set_test_id#");

#ifdef INTERNAL_TEST
	p_enc_inst->test_id = test_id;

	APITRACE("VP8_enc_set_test_id# OK");
	return VP8ENC_OK;
#else
	/* _software compiled without testing support, return error always */
	APITRACE
	    ("VP8_enc_set_test_id# ERROR, testing disabled at compile time");
	return VP8ENC_ERROR;
#endif
}
