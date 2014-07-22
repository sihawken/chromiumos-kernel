/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                           --
--                                                                           --
--                   (C) COPYRIGHT 2013 ROCKCHIP PRODUCTS OY                  --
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

#define ALOG_TAG "decapi"

#include <linux/vmalloc.h>

#include "../include/basetype.h"
#include "../include/h264hwd_container.h"
#include "../include/h264decapi.h"
#include "../include/h264hwd_decoder.h"
#include "../include/h264hwd_util.h"
#include "../include/h264hwd_dpb.h"
#include "../include/h264hwd_asic.h"
#include "../include/h264hwd_regdrv.h"
#include "../include/h264hwd_byte_stream.h"
#include "../include/deccfg.h"
#include "../../../common/include/vpu.h"
#include "../../../common/include/vpu_def.h"

#include "../include/dwl.h"

/*----------------------------------------------------------------------------
       Version Information - DO NOT CHANGE!
-----------------------------------------------------------------------------*/

#define H264DEC_MAJOR_VERSION 1
#define H264DEC_MINOR_VERSION 1

#define H264DEC_BUILD_MAJOR 2
#define H264DEC_BUILD_MINOR 177
#define H264DEC_SW_BUILD	((H264DEC_BUILD_MAJOR * 1000) +\
				H264DEC_BUILD_MINOR)

/*
 *H264DEC_TRACE         Trace H264 Decoder API function calls. H264DecTrace
 *                      must be implemented externally.
 *H264DEC_EVALUATION    Compile evaluation version, restricts number of frames
 *                      that can be decoded
 */

static void h264_update_after_picture_decode(
	struct dec_container_t *p_dec_cont);
static u32 h264_sps_supported(const struct dec_container_t *p_dec_cont);
static u32 h264_pps_supported(const struct dec_container_t *p_dec_cont);
static u32 h264_stream_is_baseline(const struct dec_container_t *p_dec_cont);

static u32 h264_allocate_resources(struct dec_container_t *p_dec_cont);
static void h264_get_sar_info(const struct storage_t *p_storage,
			      u32 *sar_width, u32 *sar_height);
/*-----------------------------------------------------------------------------

-    _function: H264_dec_init()
-
-        _functional description:
-            _initialize decoder software. _function reserves memory for the
-            decoder instance and calls h264bsd_init to initialize the
-            instance data.
-
-        _inputs:
-            no_output_reordering  flag to indicate decoder that it doesn't
-                                have to try to provide output pictures in
-                                display order, saves memory
-            use_video_freeze_concealment
-                                flag to enable error concealment method where
-                                decoding starts at next intra picture after
-                                error in bitstream.
-            use_display_smooothing
-                                flag to enable extra buffering in DPB output
-                                so that application may read output pictures
-                                one by one
-        _outputs:
-            dec_inst            pointer to initialized instance is stored here
-
-        _returns:
-            H264DEC_OK        successfully initialized the instance
-            H264DEC_INITFAIL  initialization failed
-            H264DEC_PARAM_ERROR invalid parameters
-            H264DEC_MEMFAIL   memory allocation failed
-            H264DEC_DWL_ERROR error initializing the system interface
-----------------------------------------------------------------------------*/

enum H264_dec_ret H264_dec_init(struct dec_container_t *_h264deccont,
			   u32 use_video_freeze_concealment)
{
	/*@null@ */ struct dec_container_t *p_dec_cont;
	/*@null@ */ int socket;

	struct vpu_dec_conf hw_cfg;
	VPU_DRV_DBG("\n");

	/* check that right shift on negative numbers is performed signed */
	/*lint -save -e* following check causes multiple lint messages */
#if (((-1) >> 1) != (-1))
#error _right bit-shifting (>>) does not preserve the sign
#endif
	/*lint -restore */

	socket = vpu_client_init(VPU_DEC);
	if (socket < 0) {
		VPU_DRV_DBG("H264_dec_init# ERROR: DWL _init failed\n");
		return H264DEC_DWL_ERROR;
	}

	/* check that H.264 decoding supported in HW */
	memset(&hw_cfg, 0, sizeof(struct _dwl_hw_config_t));
	if (vpu_client_get_hw_cfg(socket,
				  (RK_U32 *)&hw_cfg,
				  sizeof(hw_cfg))) {
		VPU_DRV_DBG("get_hw_cfg failed\n");
		vpu_client_release(socket);
		return H264DEC_DWL_ERROR;
	}

	if (!hw_cfg.h264_support) {
		VPU_DRV_DBG("ERROR: H264 not supported in HW\n");
		return H264DEC_FORMAT_NOT_SUPPORTED;
	}

	p_dec_cont = _h264deccont;

	if (p_dec_cont == NULL) {
		(void)vpu_client_release(socket);

		VPU_DRV_DBG("ERROR: _memory allocation failed\n");
		return H264DEC_MEMFAIL;
	}

	memset(p_dec_cont, 0, sizeof(struct dec_container_t));
	p_dec_cont->socket = socket;

	h264bsd_init(&p_dec_cont->storage);

	p_dec_cont->dec_stat = H264DEC_INITIALIZED;

	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_MODE,
			  DEC_X170_MODE_H264);

	/* these parameters are defined in deccfg.h */

	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_OUT_ENDIAN,
			  DEC_X170_OUTPUT_PICTURE_ENDIAN);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_IN_ENDIAN,
			  DEC_X170_INPUT_DATA_ENDIAN);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_STRENDIAN_E,
			  DEC_X170_INPUT_STREAM_ENDIAN);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_OUT_TILED_E,
			  DEC_X170_OUTPUT_FORMAT);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_MAX_BURST,
			  DEC_X170_BUS_BURST_LENGTH);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_SCMD_DIS,
			  DEC_X170_SCMD_DISABLE);
	DEC_SET_APF_THRESHOLD(p_dec_cont->h264_regs);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_LATENCY,
			  DEC_X170_LATENCY_COMPENSATION);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_DATA_DISC_E,
			  DEC_X170_DATA_DISCARD_ENABLE);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_OUTSWAP32_E,
			  DEC_X170_OUTPUT_SWAP_32_ENABLE);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_INSWAP32_E,
			  DEC_X170_INPUT_DATA_SWAP_32_ENABLE);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_STRSWAP32_E,
			  DEC_X170_INPUT_STREAM_SWAP_32_ENABLE);

#if (DEC_X170_HW_TIMEOUT_INT_ENA != 0)
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_TIMEOUT_E, 1);
#else
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_TIMEOUT_E, 0);
#endif

#if (DEC_X170_INTERNAL_CLOCK_GATING != 0)
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_CLK_GATE_E, 1);
#else
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_CLK_GATE_E, 0);
#endif

#if (DEC_X170_USING_IRQ == 0)
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_IRQ_DIS, 1);
#else
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_IRQ_DIS, 0);
#endif

	/* set AXI RW IDs */
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_AXI_RD_ID,
			  (DEC_X170_AXI_ID_R & 0xFFU));
	_set_dec_register(p_dec_cont->h264_regs, HWIF_DEC_AXI_WR_ID,
			  (DEC_X170_AXI_ID_W & 0xFFU));

	/* Set prediction filter taps */
	_set_dec_register(p_dec_cont->h264_regs, HWIF_PRED_BC_TAP_0_0, 1);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_PRED_BC_TAP_0_1,
			  (u32) (-5));
	_set_dec_register(p_dec_cont->h264_regs, HWIF_PRED_BC_TAP_0_2, 20);

	/* save HW version so we dont need to check it all the
	   time when deciding the control stuff */
	p_dec_cont->h264_profile_support = hw_cfg.h264_support;

	/* save ref buffer support status */
	p_dec_cont->ref_buf_support = 0;/*hw_cfg.ref_buf_support;*/
/*#ifndef _DISABLE_PIC_FREEZE
	p_dec_cont->storage.intra_freeze = use_video_freeze_concealment;
#endif*/
	p_dec_cont->storage.picture_broken = ROCKCHIP_FALSE;

	/* max decodable picture width */
	p_dec_cont->max_dec_pic_width = hw_cfg.max_dec_pic_width;

	p_dec_cont->checksum = p_dec_cont;/* save instance as a checksum */

	VPU_DRV_DBG("H264_dec_init# OK\n");

	return H264DEC_OK;
}

/*-----------------------------------------------------------------------------
--    function: H264_dec_get_info()
-
-        functional description:
-            this function provides read access to decoder information. _this
-            function should not be called before H264_dec_decode function has
-            indicated that headers are ready.
-
-        inputs:
-            dec_inst     decoder instance
-
-        outputs:
-            p_dec_info    pointer to info struct where data is written
-
-        returns:
-            H264DEC_OK            success
-            H264DEC_PARAM_ERROR     invalid parameters
-            H264DEC_HDRS_NOT_RDY  information not available yet
-
-----------------------------------------------------------------------------*/
enum H264_dec_ret H264_dec_get_info(struct dec_container_t *p_dec_cont,
			       struct H264_dec_info *p_dec_info)
{
	u32 cropping_flag;
	struct storage_t *p_storage;

	VPU_DRV_DBG("H264_dec_get_info#");

	if (p_dec_cont == NULL || p_dec_info == NULL) {
		VPU_DRV_DBG("ERROR: dec_inst or p_dec_info is NULL\n");
		return H264DEC_PARAM_ERROR;
	}

	/* Check for valid decoder instance */
	if (p_dec_cont->checksum != p_dec_cont) {
		VPU_DRV_DBG("ERROR: _decoder not initialized\n");
		return H264DEC_NOT_INITIALIZED;
	}

	p_storage = &p_dec_cont->storage;

	if (p_storage->active_sps == NULL || p_storage->active_pps == NULL) {
		VPU_DRV_DBG("ERROR: _headers not decoded yet\n");
		return H264DEC_HDRS_NOT_RDY;
	}

	/* h264bsd_pic_width and height return dimensions in macroblock units,
	 *pic_width and -height in pixels */
	p_dec_info->pic_width = h264bsd_pic_width(p_storage) << 4;
	p_dec_info->pic_height = h264bsd_pic_height(p_storage) << 4;
	p_dec_info->video_range = h264bsd_video_range(p_storage);
	p_dec_info->matrix_coefficients =
	    h264bsd_matrix_coefficients(p_storage);
	p_dec_info->mono_chrome = h264bsd_is_mono_chrome(p_storage);
	p_dec_info->interlaced_sequence =
	    p_storage->active_sps->frm_mbs_only_flag == 0 ? 1 : 0;
	p_dec_info->pic_buff_size = p_storage->dpb->dpb_size + 1;

	h264_get_sar_info(p_storage, &p_dec_info->sar_width,
			  &p_dec_info->sar_height);

	h264bsd_cropping_params(p_storage,
				&cropping_flag,
				&p_dec_info->crop_params.crop_left_offset,
				&p_dec_info->crop_params.crop_out_width,
				&p_dec_info->crop_params.crop_top_offset,
				&p_dec_info->crop_params.crop_out_height);

	if (cropping_flag == 0) {
		p_dec_info->crop_params.crop_left_offset = 0;
		p_dec_info->crop_params.crop_top_offset = 0;
		p_dec_info->crop_params.crop_out_width = p_dec_info->pic_width;
		p_dec_info->crop_params.crop_out_height =
		    p_dec_info->pic_height;
	}

	if (p_dec_info->mono_chrome)
		p_dec_info->output_format = H264DEC_YUV400;
	else if (_get_dec_register(p_dec_cont->h264_regs,
				   HWIF_DEC_OUT_TILED_E))
		p_dec_info->output_format = H264DEC_TILED_YUV420;
	else
		p_dec_info->output_format = H264DEC_SEMIPLANAR_YUV420;

	VPU_DRV_DBG("H264_dec_get_info# OK\n");

	return H264DEC_OK;
}

/*----------------------------------------------------------------------------
-	function: H264_dec_release()
-
-	functional description:
-		release the decoder instance. _function calls
-		h264bsd_shut_down to release instance data and frees the
-		memory allocated for the
-		instance.
-
-	inputs:
-		dec_inst     _decoder instance
-
-	outputs:
-		none
-
-	returns:
-		none
-----------------------------------------------------------------------------*/

void H264_dec_release(struct dec_container_t *p_dec_cont)
{
	u32 i;

	VPU_DRV_DBG("H264_dec_release#\n");

	if (p_dec_cont == NULL) {
		VPU_DRV_DBG("H264_dec_release# ERROR: dec_inst == NULL\n");
		return;
	}

	/* _check for valid decoder instance */
	if (p_dec_cont->checksum != p_dec_cont) {
		VPU_DRV_DBG
		    ("H264_dec_release# ERROR: _decoder not initialized\n");
		return;
	}

	vpu_client_release(p_dec_cont->socket);

	for (i = 0; i < MAX_NUM_SEQ_PARAM_SETS; i++) {
		if (p_dec_cont->storage.sps[i]) {
			h264bsd_free_seq_param_set_by_id(&p_dec_cont->storage,
							 i);
		}
	}

#if H264_USE_PREALLOC_VPU_MEMORY
	struct storage_t *p_storage = &p_dec_cont->storage;
	vpumem_linear *vpu_mem = NULL;
	if (p_storage->dpb->pre_alloc.allocated) {
		vpu_mem = &p_storage->dpb->pre_alloc.vpu_mem;
		vpu_free_linear(vpu_mem);
		p_storage->dpb->pre_alloc.allocated = 0;
	}
#endif

	h264bsd_free_dpb(p_dec_cont->storage.dpbs[0]);

	_release_asic_buffers(p_dec_cont->asic_buff);

	p_dec_cont->checksum = NULL;

	VPU_DRV_DBG("H264_dec_release# OK\n");

	return;
}

/*----------------------------------------------------------------------------
	function: H264_dec_decode

	functional description:
		decode stream data. _calls h264bsd_decode to do the actual
		decoding.

	input:
		dec_inst     decoder instance
		p_input      pointer to input struct

	outputs:
		p_output     pointer to output struct

	returns:
		H264DEC_NOT_INITIALIZED   decoder instance not initialized yet
		H264DEC_PARAM_ERROR         invalid parameters

		H264DEC_STRM_PROCESSED    stream buffer decoded
		H264DEC_HDRS_RDY    headers decoded, stream buffer not finished
		H264DEC_PIC_DECODED decoding of a picture finished
		H264DEC_STRM_ERROR  serious error in decoding, no valid
				parameter sets available to decode picture
				data
		H264DEC_PENDING_FLUSH   next invocation of H264_dec_decode()
				function flushed decoded picture buffer,
				application needs to read all output pictures
				(using H264_dec_next_picture function) before
				calling H264_dec_decode() again.used only when
				use_display_smoothing was enabled in init.

		H264DEC_HW_BUS_ERROR    decoder HW detected a bus error
		H264DEC_SYSTEM_ERROR    wait for hardware has failed
		H264DEC_MEMFAIL         decoder failed to allocate memory
		H264DEC_DWL_ERROR   _system wrapper failed to initialize
		H264DEC_HW_TIMEOUT  HW timeout
		H264DEC_HW_RESERVED HW could not be reserved
-----------------------------------------------------------------------------*/
enum H264_dec_ret H264_dec_decode(struct dec_container_t *p_dec_cont,
			     const struct H264_dec_input *p_input,
			     struct H264_dec_output *p_output)
{
	u32 strm_len;
	const u8 *tmp_stream;
	enum H264_dec_ret return_value = H264DEC_STRM_PROCESSED;
	u32 i;

	enum RET_E dec_result;
	u32 num_read_bytes = 0;
	struct storage_t *p_storage = &p_dec_cont->storage;

	u32 is_high_supported =
		(p_dec_cont->h264_profile_support == H264_HIGH_PROFILE)
			? 1 : 0;

	/* _check that function input parameters are valid */
	if (p_input == NULL || p_output == NULL || p_dec_cont == NULL) {
		VPU_DRV_DBG("H264_dec_decode# ERROR: NULL arg(s)\n");
		return H264DEC_PARAM_ERROR;
	}

	/* _check for valid decoder instance */
	if (p_dec_cont->checksum != p_dec_cont) {
		VPU_DRV_DBG
		    ("H264_dec_decode# ERROR: _decoder not initialized\n");
		return H264DEC_NOT_INITIALIZED;
	}

	if (p_input->data_len == 0 ||
	    p_input->data_len > DEC_X170_MAX_STREAM ||
	    X170_CHECK_VIRTUAL_ADDRESS(p_input->p_stream) ||
	    X170_CHECK_BUS_ADDRESS(p_input->stream_bus_address)) {
		VPU_DRV_ERR("H264_dec_decode# ERROR: _invalid arg value\n");
		return H264DEC_PARAM_ERROR;
	}

	p_dec_cont->stream_pos_updated = 0;
	p_dec_cont->hw_stream_start_offset = 0;
	p_dec_cont->hw_stream_start_bus = p_input->stream_bus_address;
	p_dec_cont->p_hw_stream_start = p_input->p_stream;
	p_dec_cont->hw_length = p_input->data_len;
	strm_len = p_dec_cont->hw_length;
	tmp_stream = p_input->p_stream;

redo:
	dec_result = 0;
	num_read_bytes = 0;
	p_storage = &p_dec_cont->storage;

	switch (p_dec_cont->dec_stat) {
	case H264DEC_NEW_HEADERS:
		{
			dec_result = H264BSD_HDRS_RDY;
			p_dec_cont->dec_stat = H264DEC_INITIALIZED;
		}
		break;
	default:
		dec_result = (enum RET_E)h264bsd_decode(p_dec_cont, tmp_stream,
			strm_len, p_input->pic_id, &num_read_bytes);
		if (H264BSD_MEMFAIL == dec_result)
			return H264DEC_MEMFAIL;

		ASSERT(num_read_bytes <= strm_len);

		tmp_stream += num_read_bytes;
		strm_len -= num_read_bytes;
		break;
	}

	switch (dec_result) {
	case H264BSD_HDRS_RDY:
		if (p_storage->dpb->flushed && p_storage->dpb->num_out) {
			/* output first all DPB stored pictures */
			p_storage->dpb->flushed = 0;
			p_dec_cont->dec_stat = H264DEC_NEW_HEADERS;
			/* if display smoothing used ->
			   indicate that all pictures
			 *have to be read out */
			/*
			   if (p_storage->dpb->tot_buffers >
			   p_storage->dpb->dpb_size + 1)
			   return_value = H264DEC_PENDING_FLUSH;
			   else
			   return_value = H264DEC_PIC_DECODED;
			 */
			return_value = H264DEC_PENDING_FLUSH;

			VPU_DRV_DBG("H264DEC_PIC_DECODED ");
			VPU_DRV_PRT(4, "(DPB flush caused by new SPS)\n");
			strm_len = 0;
			break;
		}

		if (!h264_sps_supported(p_dec_cont)) {
			struct seq_param_set_t *sps = NULL;

			p_storage->active_sps_id = MAX_NUM_SEQ_PARAM_SETS;
			p_storage->active_pps_id = MAX_NUM_PIC_PARAM_SETS;

			sps = p_dec_cont->storage.active_sps;
			if (sps->pic_width_in_mbs > (4096 >> 4) ||
			    sps->pic_height_in_mbs > (2304 >> 4)) {
				return_value = H264DEC_SIZE_TOO_LARGE;
				VPU_DRV_DBG("H264DEC_SIZE_TOO_LARGE\n");
			} else {
				return_value = H264DEC_STREAM_NOT_SUPPORTED;
				VPU_DRV_DBG("H264DEC_STREAM_NOT_SUPPORTED\n");
			}
		} else if ((h264bsd_allocate_sw_resources(p_storage,
				is_high_supported, p_dec_cont->ts_en) != 0) ||
			   (h264_allocate_resources(p_dec_cont) != 0)) {
			/* signal that decoder failed to init parameter sets */
			/* TODO: miten viewit */
			p_storage->active_sps_id = MAX_NUM_SEQ_PARAM_SETS;
			p_storage->active_pps_id = MAX_NUM_PIC_PARAM_SETS;

			return_value = H264DEC_MEMFAIL;
			VPU_DRV_DBG("H264_dec_decode# H264DEC_MEMFAIL\n");
		} else {
			if ((p_storage->active_pps->num_slice_groups != 1) &&
			    (h264_stream_is_baseline(p_dec_cont) == 0)) {
				p_storage->active_sps_id =
					MAX_NUM_SEQ_PARAM_SETS;
				p_storage->active_pps_id =
					MAX_NUM_PIC_PARAM_SETS;

				return_value = H264DEC_STREAM_NOT_SUPPORTED;
				VPU_DRV_DBG("H264DEC_STREAM_NOT_SUPPORTED,");
				VPU_DRV_PRT(4, " FMO in main/high profile\n");
			}

			p_dec_cont->asic_buff->enable_dmv_and_poc = 0;
			p_storage->dpb->interlaced =
				(p_storage->active_sps->frm_mbs_only_flag == 0)
					? 1 : 0;

			/* FMO always decoded in rlc mode */
			if (p_storage->active_pps->num_slice_groups != 1) {
				int i;
				/* set to uninit state */
				p_storage->active_sps_id =
					MAX_NUM_SEQ_PARAM_SETS;

				for (i = 0; i < MAX_NUM_VIEWS; i++) {
					p_storage->active_view_sps_id[i] =
						MAX_NUM_SEQ_PARAM_SETS;
				}

				p_storage->active_pps_id =
					MAX_NUM_PIC_PARAM_SETS;
				p_storage->pic_started = ROCKCHIP_FALSE;
				p_dec_cont->dec_stat = H264DEC_INITIALIZED;

				/*p_dec_cont->rlc_mode = 1;*/
				VPU_DRV_INF("FMO found\n");
				p_storage->prev_buf_not_finished =
					ROCKCHIP_FALSE;
				VPU_DRV_DBG("H264DEC_ADVANCED_TOOLS, FMO\n");

				return_value = H264DEC_ADVANCED_TOOLS;
			} else {
				/* enable direct MV writing and POC tables for
				 *high/main streams
				 *enable it also for any "baseline"
				 *stream which have
				 *main/high tools enabled */
				struct seq_param_set_t *act_sps =
					p_storage->active_sps;
				if ((act_sps->profile_idc > 66 &&
				     act_sps->constrained_set0_flag == 0) ||
				    (h264_stream_is_baseline(p_dec_cont) == 0))
					p_dec_cont->asic_buff
						->enable_dmv_and_poc = 1;

				VPU_DRV_DBG("H264DEC_HDRS_RDY\n");
				return_value = H264DEC_HDRS_RDY;
			}
		}

		/*if (!p_storage->view)*/
		{
			/* reset strm_len only for phy_base view -> no HDRS_RDY
			 *to application when param sets activated for stereo
			 *view */
			strm_len = 0;
			/*p_dec_cont->storage.second_field = 0;*/
		}
		break;

	case H264BSD_PIC_RDY:
		{
			u32 asic_status;
			struct _dec_asic_buffers_t *p_asic_buff =
				p_dec_cont->asic_buff;
			struct dpb_storage_t *dpb = p_storage->dpb;
			struct dpb_picture_t **buffer = dpb->buffer;
			u32 tmp_addr, dec_reval = 0;

			if (dpb->current_out == dpb->previous_out) {
				dpb->current_out->_time_low =
					p_input->_time_low;
				dpb->current_out->_time_high =
					p_input->_time_high;
			}

			/* setup the reference frame list;
			   just at picture start */
			/* list in reorder */
			if (!h264_pps_supported(p_dec_cont)) {
				p_storage->active_sps_id =
					MAX_NUM_SEQ_PARAM_SETS;
				p_storage->active_pps_id =
					MAX_NUM_PIC_PARAM_SETS;

				return_value = H264DEC_STREAM_NOT_SUPPORTED;
				VPU_DRV_DBG("H264DEC_STREAM_NOT_SUPPORTED,");
				VPU_DRV_PRT(4, " main/high profile detected\n");
				goto end;
			}

			tmp_addr = 0;

			for (i = 0; i < dpb->dpb_size; i++) {
				if (buffer[i] && buffer[i]->data) {
					if ((buffer[i]->status[0] != EMPTY) &&
					    (buffer[i]->status[1] != EMPTY)) {
						tmp_addr =
							buffer[i]->data
								->phy_addr;
						break;
					}
				}
			}

			if (tmp_addr == 0)
				tmp_addr = dpb->current_phy_addr;

			for (i = 0; i < dpb->dpb_size; i++) {
				if (buffer[i] && buffer[i]->data)
					p_asic_buff->ref_pic_list[i] =
						buffer[i]->data->phy_addr;
				else
					p_asic_buff->ref_pic_list[i] =
						tmp_addr;

				if (buffer[i] && buffer[i]->data) {
					VPU_DRV_DBG("ref_pic_list[%d]\n", i);
					VPU_DRV_PRT(4, "poc0=%d, poc1=%d\n",
						    buffer[i]->
							pic_order_cnt[0],
						    buffer[i]->
							pic_order_cnt[1]);
				} else {
					VPU_DRV_DBG("ref_pic_list[%d]=0x%x\n",
						    i, dpb->current_phy_addr);
				}
			}

			p_asic_buff->max_ref_frm = dpb->max_ref_frames;
			p_asic_buff->out_phy_addr = dpb->current_phy_addr;
			p_asic_buff->out_vir_addr = dpb->current_vir_addr;
			p_asic_buff->chroma_qp_index_offset =
				p_storage->active_pps->chroma_qp_index_offset;
			p_asic_buff->chroma_qp_index_offset2 =
				p_storage->active_pps->chroma_qp_index_offset2;
			p_asic_buff->filter_disable = 0;

			h264bsd_decode_pic_order_cnt(p_storage->poc,
						     p_storage->active_sps,
						     p_storage->slice_header,
						     p_storage->prev_nal_unit);
			dpb->minus_poc = p_storage->poc->minus_poc;
			p_dec_cont->hw_stream_start_offset +=
				p_input->start_offset;
			H264_setup_vlc_regs(p_dec_cont);

			VPU_DRV_DBG("save DPB status\n");
			/* we trust our memcpy; ignore return value */
			memcpy(&p_storage->dpb[1], &p_storage->dpb[0],
			       sizeof(*p_storage->dpb));

			VPU_DRV_DBG("save POC status\n");
			memcpy(&p_storage->poc[1], &p_storage->poc[0],
			       sizeof(*p_storage->poc));

			/* determine initial reference picture lists */
			H264_init_ref_pic_list(p_dec_cont);

			/* run asic and react to the status */
			asic_status = H264_run_asic(p_dec_cont, p_asic_buff);

			h264dec_error_con_ceal_ment(p_dec_cont);

			/* create output picture list */
			h264_update_after_picture_decode(p_dec_cont);

			if ((p_dec_cont->dommco5) && p_dec_cont->ts_en) {
				mark_error_dpb_slot(p_storage->dpb);
				_mmcop5(p_storage->dpb, 0);
				p_storage->dpb->fieldmark = 0;
				p_dec_cont->dommco5 = 0;
				dec_reval = 1;
			}

			if (asic_status == X170_DEC_SYSTEM_ERROR) {
				VPU_DRV_DBG("H264DEC_SYSTEM_ERROR\n");
				return_value = H264DEC_SYSTEM_ERROR;
				goto end;
			}

			/* _handle possible common HW error situations */
			if (asic_status & (DEC_X170_IRQ_BUS_ERROR |
					   DEC_X170_IRQ_TIMEOUT |
					   DEC_X170_IRQ_BUFFER_EMPTY |
					   DEC_X170_IRQ_ASO |
					   DEC_X170_IRQ_STREAM_ERROR)) {
				VPU_DRV_DBG("reset pic_started\n");
				p_dec_cont->storage.pic_started =
					ROCKCHIP_FALSE;

				/*p_output->data_left = p_input->data_len;*/
				p_output->data_left = 0;

				VPU_DRV_DBG("recover DPB status\n");
				/* we trust our memcpy; ignore return value */
				memcpy(&p_storage->dpb[0], &p_storage->dpb[1],
				       sizeof(*p_storage->dpb));
				VPU_DRV_DBG("recover POC status\n");
				memcpy(&p_storage->poc[0], &p_storage->poc[1],
				       sizeof(*p_storage->poc));

				p_dec_cont->stream_pos_updated = 0;
				p_storage->dpb->last_pic_order_cnt =
					0x7FFFFFF0;
				VPU_DRV_ERR("HW found stream error!\n");

				return_value = H264DEC_NUMSLICE_ERROR;
				goto end;
			}

			if (IS_IDR_NAL_UNIT(p_storage->prev_nal_unit))
				p_dec_cont->storage.picture_broken =
					ROCKCHIP_FALSE;

			VPU_DRV_DBG("_skip redundant VLC\n");
			p_storage->skip_redundant_slices = ROCKCHIP_TRUE;

			return_value = H264DEC_PIC_DECODED;
			strm_len = 0;
			if (dec_reval)
				return_value = H264DEC_STRM_ERROR;
		}
		break;

	case H264BSD_PARAM_SET_ERROR:
		if (!h264bsd_check_valid_param_sets(&p_dec_cont->storage) &&
		    strm_len == 0) {
			VPU_DRV_DBG("H264DEC_STRM_ERROR, ");
			VPU_DRV_PRT(4, "_invalid parameter ");
			VPU_DRV_PRT(4, "set(s)\n");
			return_value = H264DEC_STRM_ERROR;
		}

		/* update HW buffers if VLC mode */
		p_dec_cont->hw_length -= num_read_bytes;
		p_dec_cont->hw_stream_start_bus = p_input->stream_bus_address;
		p_dec_cont->hw_stream_start_offset =
			(u32)(tmp_stream - p_input->p_stream);
		p_dec_cont->p_hw_stream_start = tmp_stream;
		break;

	case H264BSD_NEW_ACCESS_UNIT:
		{
			p_dec_cont->stream_pos_updated = 0;
			p_dec_cont->storage.picture_broken = ROCKCHIP_TRUE;
			/*h264_init_pic_freeze_output(p_dec_cont, 0);*/
			h264_update_after_picture_decode(p_dec_cont);
			VPU_DRV_DBG("H264DEC_PIC_DECODED,");
			VPU_DRV_PRT(4, " NEW_ACCESS_UNIT\n");
			return_value = H264DEC_PIC_DECODED;
			strm_len = 0;
		}
		break;

	case H264BSD_FMO:
		{
			VPU_DRV_DBG("FMO dedected\n");
			VPU_DRV_DBG("H264DEC_ADVANCED_TOOLS, FMO\n");
			return_value = H264DEC_ADVANCED_TOOLS;
			strm_len = 0;
		}
		break;

	case H264BSD_UNPAIRED_FIELD:
		{
			/* unpaired field detected and PP still
			   running (wait after second field decoded)
			   -> wait here */
			VPU_DRV_DBG("H264_dec_decode# ");
			VPU_DRV_PRT(4, "H264DEC_PIC_DECODED,");
			VPU_DRV_PRT(4, " UNPAIRED_FIELD\n");
			return_value = H264DEC_STRM_ERROR;
			strm_len = 0;
		}
		break;

	case H264BSD_ERROR:
		mark_error_dpb_slot(p_dec_cont->storage.dpb);
		/* VPU_DRV_ERR("h264bsd_decode ret H264BSD_ERROR\n");
		    _mmcop5(p_dec_cont->storage.dpb, 0);
		    goto end;*/
	case H264BSD_NONREF_PIC_SKIPPED:
		if (dec_result == H264BSD_NONREF_PIC_SKIPPED)
			return_value = H264DEC_NONREF_PIC_SKIPPED;
		/* fall through */
	default:	/* case H264BSD_ERROR, H264BSD_RDY */
		{
			p_dec_cont->hw_length -= num_read_bytes;
			p_dec_cont->hw_stream_start_bus =
				p_input->stream_bus_address;
			p_dec_cont->hw_stream_start_offset =
				(u32)(tmp_stream - p_input->p_stream);

			p_dec_cont->p_hw_stream_start = tmp_stream;
		}
	}

	if (strm_len)
		goto redo;

end:

	/*  if hw decodes stream, update stream buffers from "storage" */
	if (p_dec_cont->stream_pos_updated) {
		p_output->data_left = p_dec_cont->hw_length;
		if (p_dec_cont->ts_en ||
		    (p_dec_cont->storage.slice_header[1].field_pic_flag == 0))
			p_output->data_left = 0;
	} else {
		/* else update based on SW stream decode stream values */
		p_output->data_left =
			p_input->data_len -
			(u32)(tmp_stream - p_input->p_stream);
	}

	if (return_value == H264DEC_PIC_DECODED)
		p_dec_cont->gaps_checked_for_this = ROCKCHIP_FALSE;

	if (return_value < 0) {
		mark_error_dpb_slot(p_dec_cont->storage.dpb);
		p_dec_cont->storage.dpb->previous_out = NULL;
	}

	p_dec_cont->storage.dpb->current_out = NULL;

	return return_value;
}

void H264_dec_reset(struct dec_container_t *p_dec_cont)
{
	VPU_DRV_DBG("H264_dec_reset#\n");

	if (p_dec_cont == NULL) {
		VPU_DRV_DBG("H264_dec_reset# ERROR: dec_inst == NULL\n");
		return;
	}

	/* _check for valid decoder instance */
	if (p_dec_cont->checksum != p_dec_cont) {
		VPU_DRV_DBG
		    ("H264_dec_reset# ERROR: _decoder not initialized\n");
		return;
	}

	h264bsd_flush_dpb(p_dec_cont->storage.dpbs[0]);

	VPU_DRV_DBG("H264_dec_reset# OK\n");

	return;
}

/*----------------------------------------------------------------------------

	function: H264_dec_next_picture

	functional description:
		get next picture in display order if any available.

	input:
		dec_inst     decoder instance.

	output:
		p_output     pointer to output structure

	returns:
		H264DEC_OK            no pictures available for display
		H264DEC_PIC_RDY       picture available for display
		H264DEC_PARAM_ERROR     invalid parameters

-----------------------------------------------------------------------------*/
enum H264_dec_ret H264_dec_next_picture(struct dec_container_t *p_dec_cont,
				   struct H264_dec_picture *p_output)
{
	u32 get_frame = 0;
	struct dpb_storage_t *out_dpb;

	VPU_DRV_DBG("H264_dec_next_picture#\n");

	if (p_dec_cont == NULL || p_output == NULL) {
		VPU_DRV_DBG("H264_dec_next_picture# ERROR");
		VPU_DRV_PRT(4, ": p_dec_cont or p_output is NULL\n");
		return H264DEC_PARAM_ERROR;
	}

	/* _check for valid decoder instance */
	if (p_dec_cont->checksum != p_dec_cont) {
		VPU_DRV_DBG("H264_dec_next_picture# ERROR");
		VPU_DRV_PRT(4, ": _decoder not initialized\n");
		return H264DEC_NOT_INITIALIZED;
	}

	out_dpb = p_dec_cont->storage.dpbs[0];

	/* if display order is the same as decoding order and PP is used and
	 *cannot be used in pipeline (rotation) -> do not perform PP here but
	 *while decoding next picture (parallel processing instead of
	 *DEC followed by PP followed by DEC...) */
	ASSERT(p_dec_cont->storage.num_views ||
	       p_dec_cont->storage.out_view == 0);

	p_dec_cont->storage.dpb = p_dec_cont->storage.dpbs[0];

	get_frame =
	    h264bsd_dpb_output_picture(p_dec_cont->storage.dpb,
				       (void *)p_output);

	if (get_frame) {
		struct H264_crop_params *p_crop = &p_output->crop_params;
		h264bsd_cropping_params(&p_dec_cont->storage,
					&p_crop->cropping_flag,
					&p_crop->crop_left_offset,
					&p_crop->crop_out_width,
					&p_crop->crop_top_offset,
					&p_crop->crop_out_height);

		/*if (!p_dec_cont->storage.num_views)
			p_output->view_id = 0;*/

		p_output->pic_width =
		    h264bsd_pic_width(&p_dec_cont->storage) << 4;
		p_output->pic_height =
		    h264bsd_pic_height(&p_dec_cont->storage) << 4;

		if (p_crop->cropping_flag == 0) {
			p_crop->crop_left_offset = 0;
			p_crop->crop_top_offset = 0;
			p_crop->crop_out_width = p_output->pic_width;
			p_crop->crop_out_height = p_output->pic_height;
		}

		VPU_DRV_DBG("H264_dec_next_picture# H264DEC_PIC_RDY\n");
		return H264DEC_PIC_RDY;
	} else {
		VPU_DRV_DBG("H264_dec_next_picture# H264DEC_OK\n");
		return H264DEC_OK;
	}
}

/*----------------------------------------------------------------------------
    _function name : h264_update_after_picture_decode
    _description   :

    _return type   : void
    _argument      : struct dec_container_t *p_dec_cont
-----------------------------------------------------------------------------*/
void h264_update_after_picture_decode(struct dec_container_t *p_dec_cont)
{
	struct storage_t *p_storage = &p_dec_cont->storage;
	struct dpb_storage_t *dpb = p_storage->dpb;
	struct slice_header_t *slice_header = p_storage->slice_header;
	u32 pic_struct;

	/*h264bsd_reset_storage(p_storage);*/

	ASSERT((p_storage));

	if (p_storage->slice_header->field_pic_flag == 0)
		pic_struct = FRAME;
	else
		pic_struct = p_storage->slice_header->bottom_field_flag;

	if (p_storage->poc->contains_mmco5) {
		u32 tmp;

		tmp =
		    MIN(p_storage->poc->pic_order_cnt[0],
			p_storage->poc->pic_order_cnt[1]);
		p_storage->poc->pic_order_cnt[0] -= tmp;
		p_storage->poc->pic_order_cnt[1] -= tmp;
	}
	/*p_storage->current_marked = p_storage->valid_slice_in_access_unit;*/

	if (p_storage->valid_slice_in_access_unit) {
		VPU_DRV_DBG("p_storage->prev_nal_unit->nal_ref_idc=%d\n",
			    p_storage->prev_nal_unit->nal_ref_idc);
		if (p_storage->prev_nal_unit->nal_ref_idc) {
			(void)h264bsd_mark_dec_ref_pic(dpb,
						       &slice_header
							->dec_ref_pic_marking,
						       pic_struct,
						       slice_header->frame_num,
						       p_storage->poc->
						       pic_order_cnt,
						       IS_IDR_NAL_UNIT
						       (p_storage
							       ->prev_nal_unit)
						       ? ROCKCHIP_TRUE :
						       ROCKCHIP_FALSE,
						       p_storage->
						       current_pic_id,
						       p_storage->
						       num_concealed_mbs,
						       IS_I_SLICE
						       (p_storage->slice_header
							       ->slice_type));
		} else {
			/* non-reference picture, just store for
			   possible display reordering */
			(void)h264bsd_mark_dec_ref_pic(dpb, NULL,
						       pic_struct,
						       slice_header->frame_num,
						       p_storage->poc->
						       pic_order_cnt,
						       ROCKCHIP_FALSE,
						       p_storage->
						       current_pic_id,
						       p_storage->
						       num_concealed_mbs,
						       IS_I_SLICE
						       (p_storage->slice_header
							       ->slice_type));
		}

		h264_dpb_update_output_list(dpb, pic_struct);
	} else {
		;/*p_storage->second_field = 0;*/
	}

	p_storage->pic_started = ROCKCHIP_FALSE;
	p_storage->valid_slice_in_access_unit = ROCKCHIP_FALSE;
}

/*----------------------------------------------------------------------------
    _function name : h264_sps_supported
    _description   :

    _return type   : u32
    _argument      : const struct dec_container_t *p_dec_cont
-----------------------------------------------------------------------------*/
u32 h264_sps_supported(const struct dec_container_t *p_dec_cont)
{
	const struct seq_param_set_t *sps = p_dec_cont->storage.active_sps;

	/* check picture size */
	if (sps->pic_width_in_mbs * 16 > p_dec_cont->max_dec_pic_width ||
	    sps->pic_width_in_mbs < 3 || sps->pic_height_in_mbs < 3 ||
	    (sps->pic_width_in_mbs > (4096 >> 4) ||
	     sps->pic_height_in_mbs > (2304 >> 4))) {
		VPU_DRV_DBG("_picture size not supported!\n");
		return 0;
	}

	if (p_dec_cont->h264_profile_support != H264_BASELINE_PROFILE)
		return 1;

	if (sps->frm_mbs_only_flag != 1) {
		VPU_DRV_DBG
		    ("INTERLACED!!! _not supported in baseline decoder\n");
		return 0;
	}
	if (sps->chroma_format_idc != 1) {
		VPU_DRV_DBG
		    ("CHROMA!!! _only 4:2:0 supported in baseline decoder\n");
		return 0;
	}
	if (sps->scaling_matrix_present_flag != 0) {
		VPU_DRV_DBG("SCALING _matrix!!! _not supported");
		VPU_DRV_PRT(4, " in baseline decoder\n");
		return 0;
	}

	return 1;
}

/*----------------------------------------------------------------------------
    _function name : h264_pps_supported
    _description   :

    _return type   : u32
    _argument      : const struct dec_container_t *p_dec_cont
-----------------------------------------------------------------------------*/
u32 h264_pps_supported(const struct dec_container_t *p_dec_cont)
{
	const struct pic_param_set_t *pps = p_dec_cont->storage.active_pps;

	if (p_dec_cont->h264_profile_support != H264_BASELINE_PROFILE)
		return 1;

	if (pps->entropy_coding_mode_flag != 0) {
		VPU_DRV_DBG
		    ("CABAC!!! _not supported in baseline decoder\n");
		return 0;
	}
	if (pps->weighted_pred_flag != 0 ||
	    pps->weighted_bi_pred_idc != 0) {
		VPU_DRV_DBG
		    ("WEIGHTED _pred!!! _not supported in baseline decoder\n");
		return 0;
	}
	if (pps->transform8x8_flag != 0) {
		VPU_DRV_DBG
		    ("TRANSFORM 8x8!!! _not supported in baseline decoder\n");
		return 0;
	}
	if (pps->scaling_matrix_present_flag != 0) {
		VPU_DRV_DBG("SCALING _matrix!!! ");
		VPU_DRV_PRT(4, "_not supported in baseline decoder\n");
		return 0;
	}
	return 1;
}

/*----------------------------------------------------------------------------
    _function name   : h264_stream_is_baseline
    _description     :
    _return type     : u32
    _argument        : const struct dec_container_t *p_dec_cont
-----------------------------------------------------------------------------*/
u32 h264_stream_is_baseline(const struct dec_container_t *p_dec_cont)
{
	const struct pic_param_set_t *pps = p_dec_cont->storage.active_pps;
	const struct seq_param_set_t *sps = p_dec_cont->storage.active_sps;

	if (sps->frm_mbs_only_flag != 1)
		return 0;
	if (sps->chroma_format_idc != 1)
		return 0;
	if (sps->scaling_matrix_present_flag != 0)
		return 0;
	if (pps->entropy_coding_mode_flag != 0)
		return 0;
	if (pps->weighted_pred_flag != 0 || pps->weighted_bi_pred_idc != 0)
		return 0;
	if (pps->transform8x8_flag != 0)
		return 0;
	if (pps->scaling_matrix_present_flag != 0)
		return 0;
	return 1;
}

/*----------------------------------------------------------------------------
    _function name : h264_allocate_resources
    _description   :

    _return type   : u32
    _argument      : struct dec_container_t *p_dec_cont
-----------------------------------------------------------------------------*/
u32 h264_allocate_resources(struct dec_container_t *p_dec_cont)
{
	u32 ret;
	struct _dec_asic_buffers_t *asic = p_dec_cont->asic_buff;
	struct storage_t *p_storage = &p_dec_cont->storage;

	const struct seq_param_set_t *sps = p_storage->active_sps;

	_set_dec_register(p_dec_cont->h264_regs, HWIF_PIC_MB_WIDTH,
			  sps->pic_width_in_mbs);
	_set_dec_register(p_dec_cont->h264_regs, HWIF_PIC_MB_HEIGHT_P,
			  sps->pic_height_in_mbs);

	_release_asic_buffers(asic);

	ret =
	    _allocate_asic_buffers(p_dec_cont, asic,
				   p_storage->pic_size_in_mbs);
	if (ret == 0) {
		if (p_dec_cont->h264_profile_support != H264_BASELINE_PROFILE) {
			_set_dec_register(p_dec_cont->h264_regs,
					  HWIF_QTABLE_BASE,
					  asic->cabac_init.phy_addr);
		}
	}

	return ret;
}

/*----------------------------------------------------------------------------
    _function name   : h264_get_sar_info
    _description     : _returns the sample aspect ratio size info
    _return type     : void
    _argument        : struct storage_t *p_storage - decoder storage
    _argument        : u32 *sar_width - SAR width returned here
    _argument        : u32 *sar_height - SAR height returned here
-----------------------------------------------------------------------------*/
void h264_get_sar_info(const struct storage_t *p_storage, u32 *sar_width,
		       u32 *sar_height)
{
	switch (h264bsd_aspect_ratio_idc(p_storage)) {
	case 0:
		*sar_width = 0;
		*sar_height = 0;
		break;
	case 1:
		*sar_width = 1;
		*sar_height = 1;
		break;
	case 2:
		*sar_width = 12;
		*sar_height = 11;
		break;
	case 3:
		*sar_width = 10;
		*sar_height = 11;
		break;
	case 4:
		*sar_width = 16;
		*sar_height = 11;
		break;
	case 5:
		*sar_width = 40;
		*sar_height = 33;
		break;
	case 6:
		*sar_width = 24;
		*sar_height = 1;
		break;
	case 7:
		*sar_width = 20;
		*sar_height = 11;
		break;
	case 8:
		*sar_width = 32;
		*sar_height = 11;
		break;
	case 9:
		*sar_width = 80;
		*sar_height = 33;
		break;
	case 10:
		*sar_width = 18;
		*sar_height = 11;
		break;
	case 11:
		*sar_width = 15;
		*sar_height = 11;
		break;
	case 12:
		*sar_width = 64;
		*sar_height = 33;
		break;
	case 13:
		*sar_width = 160;
		*sar_height = 99;
		break;
	case 255:
		h264bsd_sar_size(p_storage, sar_width, sar_height);
		break;
	default:
		*sar_width = 0;
		*sar_height = 0;
	}
}

void H264_dec_trace(char *string)
{
	VPU_DRV_INF("%s", string);
}
