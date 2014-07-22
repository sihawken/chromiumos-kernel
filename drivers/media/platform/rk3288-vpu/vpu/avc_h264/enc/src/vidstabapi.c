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
-
-  Description : Video stabilization standalone API
-
------------------------------------------------------------------------------
-
-  Version control information, please leave untouched.
-
-
-----------------------------------------------------------------------------*/
#include <linux/slab.h>

#include "../../../common/include/vpu_def.h"
#include "../include/vidstbapi.h"
#include "../include/vidstabinternal.h"
#include "../include/vidstabcommon.h"

#include "../include/ewl.h"

/* _tracing macro */
#ifdef VIDEOSTB_TRACE
#define APITRACE(str) _video_stb__trace(str)
#else
#define APITRACE(str)
#endif

#define VIDEOSTB_MAJOR_VERSION 1
#define VIDEOSTB_MINOR_VERSION 0

#define VIDEOSTB_BUILD_MAJOR 1
#define VIDEOSTB_BUILD_MINOR 33
#define VIDEOSTB_BUILD_REVISION 0
#define VIDEOSTB_SW_BUILD ((VIDEOSTB_BUILD_MAJOR * 1000000) + \
(VIDEOSTB_BUILD_MINOR * 1000) + VIDEOSTB_BUILD_REVISION)

#define VS_BUS_ADDRESS_VALID(bus_address)	(((bus_address) != 0) && \
						 ((bus_address & 0x07) == 0))

/*----------------------------------------------------------------------------

    _function name : _video_stb_get_api_version
    _description   : _return the API version info

    _return type   : _video_stb_api_version
    _argument      : void
-----------------------------------------------------------------------------*/
struct _video_stb_api_version _video_stb_get_api_version(void)
{
	struct _video_stb_api_version ver;

	ver.major = VIDEOSTB_MAJOR_VERSION;
	ver.minor = VIDEOSTB_MINOR_VERSION;

	APITRACE("_video_stb_get_api_version# OK");
	return ver;
}

/*----------------------------------------------------------------------------
    _function name : _video_stb_get_build
    _description   : _return the SW and HW build information

    _return type   : _video_stb_build
    _argument      : void
-----------------------------------------------------------------------------*/
struct _video_stb_build _video_stb_get_build(void)
{
	struct _video_stb_build ver;

	ver.sw_build = VIDEOSTB_SW_BUILD;
	ver.hw_build = 0x82701110;	/*EWL_read_asicID();*/

	APITRACE("_video_stb_get_build# OK");

	return ver;
}

/*----------------------------------------------------------------------------
-    function name   : _video_stb_init
-    description     : _initilaizes a stabilization instance
-    return type     : _video_stb_ret
-    argument        : _video_stb_inst * inst_addr
-    argument        : const _video_stb_param * param
-----------------------------------------------------------------------------*/
#if 1
enum _video_stb_ret _video_stb_init(_video_stb_inst *inst_addr,
			       const struct _video_stb_param *param)
{
	struct _video_stb *p_video_stb = NULL;
	const void *ewl = NULL;
	struct _ewl_init_param_t ewl_param;

	APITRACE("_video_stb_init#");

	/* _check for illegal inputs */
	if (inst_addr == NULL || param == NULL) {
		APITRACE("_video_stb_init: ERROR _null argument");
		return VIDEOSTB_NULL_ARGUMENT;
	}

	if (_vs_check_input(param) != 0) {
		APITRACE("_video_stb_init: ERROR _invalid argument(s)");
		return VIDEOSTB_INVALID_ARGUMENT;
	}

	/* _init EWL */
	ewl_param.client_type = EWL_CLIENT_TYPE_VIDEOSTAB;
	/*if((ewl = EWL_init(&ewl_param)) == NULL)
	   {
	   APITRACE("_video_stb_init: ERROR EWL_init failed");
	   return VIDEOSTB_EWL_ERROR;
	   } */

	/* allocate camstab instance */
	p_video_stb = kzalloc(sizeof(struct _video_stb), GFP_KERNEL);
	if (p_video_stb == NULL) {
		APITRACE("_video_stb_init: ERROR _initialization failed");
		return VIDEOSTB_MEMORY_ERROR;
	}

	p_video_stb->ewl = ewl;	/* store EWL instance */
	p_video_stb->checksum = p_video_stb;	/* this is used as a checksum */

	_vs_init_asic_ctrl(p_video_stb);

	_vs_alg_init(&p_video_stb->data, param->input_width,
		     param->input_height, param->stabilized_width,
		     param->stabilized_height);

	p_video_stb->stride = param->stride;
	p_video_stb->yuv_format = param->format;

	*inst_addr = (_video_stb_inst) p_video_stb;

	APITRACE("_video_stb_init: VIDEOSTB_OK");
	return VIDEOSTB_OK;
}
#endif

/*----------------------------------------------------------------------------
-    function name   : _video_stb_reset
-    description     : _resets stabilization and loads new parameters
-    return type     : _video_stb_ret
-    argument        : _video_stb_inst vid_stab
-    argument        : const _video_stb_param * param
-----------------------------------------------------------------------------*/
enum _video_stb_ret _video_stb_reset(_video_stb_inst vid_stab,
				const struct _video_stb_param *param)
{
	struct _video_stb *p_video_stb = (struct _video_stb *)vid_stab;

	APITRACE("_video_stb_reset#");

	/* _check for illegal inputs */
	if (p_video_stb == NULL || param == NULL) {
		APITRACE("_video_stb_reset: ERROR _null argument");
		return VIDEOSTB_NULL_ARGUMENT;
	}

	/* _check instance */
	if (p_video_stb->checksum != p_video_stb) {
		APITRACE("_video_stb_reset: ERROR _invalid instance");
		return VIDEOSTB_INSTANCE_ERROR;
	}

	if (_vs_check_input(param) != 0) {
		APITRACE("_video_stb_reset: ERROR _invalid argument(s)");
		return VIDEOSTB_INVALID_ARGUMENT;
	}

	_vs_alg_init(&p_video_stb->data, param->input_width,
		     param->input_height, param->stabilized_width,
		     param->stabilized_height);

	p_video_stb->stride = param->stride;
	p_video_stb->yuv_format = param->format;

	APITRACE("_video_stb_reset: VIDEOSTB_OK");
	return VIDEOSTB_OK;
}

/*----------------------------------------------------------------------------
-    function name   : _video_stb_stabilize
-    description     : _stabilizes a picture based on a previous reference pict
-    return type     : _video_stb_ret
-    argument        : _video_stb_inst vid_stab
-    argument        : _video_stb_result * result
-    argument        : u32 reference_picture_lum
-    argument        : u32 stabilize_picture_lum
-----------------------------------------------------------------------------*/
enum _video_stb_ret _video_stb_stabilize(_video_stb_inst vid_stab,
				    struct _video_stb_result *result,
				    u32 reference_frame_lum,
				    u32 stabilize_frame_lum)
{
	struct _video_stb *p_video_stb = (struct _video_stb *)vid_stab;
	s32 ret;

	APITRACE("_video_stb_stabilize#");

	/* _check for illegal inputs */
	if (p_video_stb == NULL || result == NULL) {
		APITRACE("_video_stb_stabilize: ERROR _null argument");
		return VIDEOSTB_NULL_ARGUMENT;
	}

	/* _check instance */
	if (p_video_stb->checksum != p_video_stb) {
		APITRACE("_video_stb_stabilize: ERROR _invalid instance");
		return VIDEOSTB_INSTANCE_ERROR;
	}

	if (!VS_BUS_ADDRESS_VALID(reference_frame_lum) ||
	    !VS_BUS_ADDRESS_VALID(stabilize_frame_lum)) {
		APITRACE("_video_stb_stabilize: ERROR _invalid bus address(s)");
		return VIDEOSTB_INVALID_ARGUMENT;
	}

	_vs_set_cropping(p_video_stb, reference_frame_lum, stabilize_frame_lum);

	_vs_setup_asic_all(p_video_stb);

	{
		enum VPU_CMD_TYPE cmd;
		s32 len;
		ret =
		    vpu_client_wait_result(p_video_stb->socket,
					   p_video_stb->reg_mirror, 56, &cmd,
					   &len);
		VPU_DRV_DBG("VPU_client_wait_result: ret %d, cmd %d, len %d\n",
			    ret, cmd, len);
		if ((VPU_SUCCESS != ret) || (cmd != VPU_SEND_CONFIG_ACK_OK))
			ret = EWL_HW_WAIT_ERROR;

		VPU_DRV_DBG("VPU_client_wait_result: ret %d\n", ret);
	}
	/*ret = VS_wait_asic_ready(p_video_stb);*/

	/*EWL_release_hw(p_video_stb->ewl);*/

	if (ret == VIDEOSTB_OK) {
		u32 no_motion;

		_vs_read_stab_data(p_video_stb->reg_mirror,
				   &p_video_stb->regval.hw_stab_data);

		no_motion =
		    _vs_alg_stabilize(&p_video_stb->data,
				     &p_video_stb->regval.hw_stab_data);
		if (no_motion)
			_vs_alg_reset(&p_video_stb->data);

		_vs_alg_get_result(&p_video_stb->data, &result->stab_offset_x,
				   &result->stab_offset_y);

		APITRACE("_video_stb_stabilize: VIDEOSTB_OK");
	} else {
		APITRACE("_video_stb_stabilize: ERROR _waiting for HW ready");
	}

	return (enum _video_stb_ret) ret;
}

/*----------------------------------------------------------------------------
-    function name   : _video_stb_release
-    description     : _release a stabilization instance
-    return type     : _video_stb_ret
-    argument        : _video_stb_inst vid_stab
-----------------------------------------------------------------------------*/
enum _video_stb_ret _video_stb_release(_video_stb_inst vid_stab)
{
	struct _video_stb *p_video_stb = (struct _video_stb *)vid_stab;
	const void *ewl;

	APITRACE("_video_stb_release#");

	/* _check for illegal inputs */
	if (p_video_stb == NULL) {
		APITRACE("_video_stb_release: ERROR _null argument");
		return VIDEOSTB_NULL_ARGUMENT;
	}

	/* _check instance */
	if (p_video_stb->checksum != p_video_stb) {
		APITRACE("_video_stb_release: ERROR _invalid instance");
		return VIDEOSTB_INSTANCE_ERROR;
	}

	ewl = p_video_stb->ewl;

	kfree(p_video_stb);

	/*if(EWL_release(ewl) != EWL_OK)
	   {
	   APITRACE("_video_stb_release: ERROR EWL_release");
	   return VIDEOSTB_EWL_ERROR;
	   } */

	APITRACE("_video_stb_release: VIDEOSTB_OK");
	return VIDEOSTB_OK;
}
