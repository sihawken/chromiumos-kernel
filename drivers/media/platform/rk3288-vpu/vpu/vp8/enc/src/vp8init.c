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

#include "../include/vp8init.h"
#include "../include/vp8macroblocktools.h"
#include "../include/enccommon.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/
#define VP8ENC_MIN_ENC_WIDTH		132	/* 144 - 12 pixels overfill */
#define VP8ENC_MAX_ENC_WIDTH		4080
#define VP8ENC_MIN_ENC_HEIGHT		96
#define VP8ENC_MAX_ENC_HEIGHT		4080

#define VP8ENC_MAX_MBS_PER_PIC		65025	/* 4080x4080 */

/*----------------------------------------------------------------------------
    4. local function prototypes
-----------------------------------------------------------------------------*/
static enum bool_e _set_parameter(struct vp8_instance_s *inst,
			     const struct _vp8_enc_config *p_enc_cfg);
static enum bool_e _check_parameter(struct vp8_instance_s *inst);

static s32 _set_picture_buffer(struct vp8_instance_s *inst);

/*----------------------------------------------------------------------------
-
-    VP8_check_cfg
-
-    function checks that the configuration is valid.
-
-    input   p_enc_cfg _pointer to configuration structure.
-
-    return  ENCHW_OK    the configuration is valid.
-            ENCHW_NOK   some of the parameters in configuration are not valid.
-
-----------------------------------------------------------------------------*/
enum bool_e _vp8_check_cfg(const struct _vp8_enc_config *p_enc_cfg)
{
	ASSERT(p_enc_cfg);

	/* _encoded image width limits, multiple of 4 */
	if (p_enc_cfg->width < VP8ENC_MIN_ENC_WIDTH ||
	    p_enc_cfg->width > VP8ENC_MAX_ENC_WIDTH ||
	    (p_enc_cfg->width & 0x3) != 0)
		return ENCHW_NOK;

	/* _encoded image height limits, multiple of 2 */
	if (p_enc_cfg->height < VP8ENC_MIN_ENC_HEIGHT ||
	    p_enc_cfg->height > VP8ENC_MAX_ENC_HEIGHT ||
	    (p_enc_cfg->height & 0x1) != 0)
		return ENCHW_NOK;

	/* total macroblocks per picture limit */
	if (((p_enc_cfg->height + 15) / 16) *
	    ((p_enc_cfg->width + 15) / 16) >
	    VP8ENC_MAX_MBS_PER_PIC)
		return ENCHW_NOK;

	/* _check frame rate */
	if (p_enc_cfg->frame_rate_num < 1 ||
	    p_enc_cfg->frame_rate_num > ((1 << 20) - 1))
		return ENCHW_NOK;

	if (p_enc_cfg->frame_rate_denom < 1)
		return ENCHW_NOK;

	/* special allowal of 1000/1001, 0.99 fps by customer request */
	if (p_enc_cfg->frame_rate_denom > p_enc_cfg->frame_rate_num &&
	    !(p_enc_cfg->frame_rate_denom == 1001 &&
	      p_enc_cfg->frame_rate_num == 1000))
		return ENCHW_NOK;

	return ENCHW_OK;
}

/*----------------------------------------------------------------------------
-
-    VP8_init
-
-    function initializes the _encoder and create new encoder instance.
-
-    input   p_enc_cfg     _encoder configuration.
-            inst_addr    _pointer to instance will be stored in this address
-
-    return  VP8ENC_OK
-            VP8ENC_MEMORY_ERROR
-            VP8ENC_EWL_ERROR
-            VP8ENC_EWL_MEMORY_ERROR
-            VP8ENC_INVALID_ARGUMENT
-
-----------------------------------------------------------------------------*/
enum VP8_ENC_RET _vp8_init(const struct _vp8_enc_config *p_enc_cfg,
		     struct vp8_instance_s **inst_addr)
{
	struct vp8_instance_s *inst = NULL;
	const void *ewl = NULL;
	enum VP8_ENC_RET ret = VP8ENC_OK;
	struct _ewl_init_param_t param;
	s32 i;

	ASSERT(p_enc_cfg);
	ASSERT(inst_addr);

	*inst_addr = NULL;

	param.client_type = EWL_CLIENT_TYPE_VP8_ENC;

	/* init EWL */
	/*if((ewl = EWL_init(&param)) == NULL)
		return VP8ENC_EWL_ERROR; */

	/* encoder instance */
	inst = kzalloc(sizeof(struct vp8_instance_s), GFP_KERNEL);

	if (inst == NULL) {
		ret = VP8ENC_MEMORY_ERROR;
		goto err;
	}

	memset(inst, 0, sizeof(struct vp8_instance_s));	/*struct initial 0*/

	/* set parameters depending on user config */
	if (_set_parameter(inst, p_enc_cfg) != ENCHW_OK) {
		ret = VP8ENC_INVALID_ARGUMENT;
		goto err;
	}

	/* check and init the rest of parameters */
	if (_check_parameter(inst) != ENCHW_OK) {
		ret = VP8ENC_INVALID_ARGUMENT;
		goto err;
	}

	if (_set_picture_buffer(inst) != ENCHW_OK) {
		ret = VP8ENC_INVALID_ARGUMENT;
		goto err;
	}

	_vp8_init_rc(&inst->rate_control, 1);

	/* initialize ASIC */
	inst->asic.ewl = ewl;
	(void)_vp8__enc_asic_controller_init(&inst->asic);

	/* _allocate internal SW/HW shared memories */
	ret = _vp8__enc_asic_mem_alloc_v2(&inst->asic,
					  (u32)inst->pre_process.lum_width,
					  (u32)inst->pre_process.lum_height,
					  ASIC_VP8, inst->num_ref_buffs_lum,
					  inst->num_ref_buffs_chr);
	if ((enum bool_e)ret != ENCHW_OK) {
		ret = VP8ENC_EWL_MEMORY_ERROR;
		goto err;
	}

	/* assign allocated HW frame buffers into picture buffer */
	inst->pic_buffer.size = inst->num_ref_buffs_lum;
	for (i = 0; i < inst->num_ref_buffs_lum; i++)
		inst->pic_buffer.ref_pic[i].picture.lum =
		    inst->asic.internal_image_luma[i].phy_addr;
	for (i = 0; i < inst->num_ref_buffs_chr; i++)
		inst->pic_buffer.ref_pic[i].picture.cb =
		    inst->asic.internal_image_chroma[i].phy_addr;

	*inst_addr = inst;

	inst->asic.regs.intra16_favor = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.prev_mode_favor = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.inter_favor = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.skip_penalty = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.diff_mv_penalty[0] = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.diff_mv_penalty[1] = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.diff_mv_penalty[2] = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.split_penalty[0] = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.split_penalty[1] = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.split_penalty[2] = 0x3FF;/* no 8x4 M_vs in VP8 */
	inst->asic.regs.split_penalty[3] = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.zero_mv_favor_div2 = 0;	/* no favor for VP8 */

	/* disable intra and ROI areas by default */
	inst->asic.regs.intra_area_top = 255;
	inst->asic.regs.intra_area_bottom = 255;
	inst->asic.regs.intra_area_left = 255;
	inst->asic.regs.intra_area_right = 255;
	inst->asic.regs.roi1_top = 255;
	inst->asic.regs.roi1_bottom = 255;
	inst->asic.regs.roi1_left = 255;
	inst->asic.regs.roi1_right = 255;
	inst->asic.regs.roi2_top = 255;
	inst->asic.regs.roi2_bottom = 255;
	inst->asic.regs.roi2_left = 255;
	inst->asic.regs.roi2_right = 255;

	return ret;

err:
	kfree(inst);
	/*if(ewl != NULL)
		(void)EWL_release(ewl); */

	return ret;
}

/*----------------------------------------------------------------------------
-
-    VP8_shutdown
-
-    function frees the encoder instance.
-
-    input   vp8_instance_s *    pointer to the encoder instance to be freed.
-                            after this the pointer is no longer valid.
-
-----------------------------------------------------------------------------*/
void _vp8_shutdown(struct vp8_instance_s *data)
{
	const void *ewl;

	ASSERT(data);

	ewl = data->asic.ewl;

	_vp8__enc_asic_mem_free_v2(&data->asic);

	/*free(data);*/

	_picture_buffer_free(&data->pic_buffer);

	_pic_parameter_set_free(&data->ppss);

	kfree(data);

	/*(void)EWL_release(ewl);*/
}

/*----------------------------------------------------------------------------
-
-    _set_parameter
-
-    set all parameters in instance to valid values depending on user config.
-
-----------------------------------------------------------------------------*/
enum bool_e _set_parameter(struct vp8_instance_s *inst,
	const struct _vp8_enc_config *p_enc_cfg)
{
	s32 width, height;
	struct sps *sps = &inst->sps;

	ASSERT(inst);

	/* internal images, next macroblock boundary */
	width = 16 * ((p_enc_cfg->width + 15) / 16);
	height = 16 * ((p_enc_cfg->height + 15) / 16);

	/* _luma ref buffers can be read and written at the same time,
	 * but chroma buffers must be one for reading and one for writing */
	inst->num_ref_buffs_lum = p_enc_cfg->ref_frame_amount;
	inst->num_ref_buffs_chr = inst->num_ref_buffs_lum + 1;

	/* macroblock */
	inst->mb_per_frame = width / 16 * height / 16;
	inst->mb_per_row = width / 16;
	inst->mb_per_col = height / 16;

	/* sequence parameter set */
	sps->pic_width_in_pixel = width;
	sps->pic_height_in_pixel = height;
	sps->pic_width_in_mbs = width / 16;
	sps->pic_height_in_mbs = height / 16;

	sps->horizontal_scaling = 0;	/* TODO, not supported yet */
	sps->vertical_scaling = 0;	/* TODO, not supported yet */
	sps->color_type = 0;	/* TODO, not supported yet */
	sps->clamp_type = 0;	/* TODO, not supported yet */
	sps->dct_partitions = 0;/* dct data partitions 0=1, 1=2, 2=4, 3=8 */
	sps->partition_cnt = 2 + (1 << sps->dct_partitions);
	sps->profile = 1;/* currently ASIC only supports bilinear ipol */
	sps->filter_type = 0;
	sps->filter_level = 0;
	sps->filter_sharpness = 0;
	sps->auto_filter_level = 1;/* automatic filter values by default. */
	sps->auto_filter_sharpness = 1;
	sps->quarter_pixel_mv = 1;/* 1=adaptive by default */
	sps->split_mv = 1;	/* 1=adaptive by default */
	sps->refresh_entropy = 1;/* 0=default probs, 1=prev frame probs */
	memset(sps->sing_bias, 0, sizeof(sps->sing_bias));

	sps->filter_delta_enable = true;
	memset(sps->ref_delta, 0, sizeof(sps->ref_delta));
	memset(sps->mode_delta, 0, sizeof(sps->mode_delta));

	/* rate control */
	inst->rate_control.virtual_buffer.bit_rate = 1000000;
	inst->rate_control.qp_hdr = -1;
	inst->rate_control.pic_rc = ENCHW_YES;
	inst->rate_control.pic_skip = ENCHW_NO;
	inst->rate_control.qp_min = 0;
	inst->rate_control.qp_max = 127;
	inst->rate_control.gop_len = 150;
	inst->rate_control.mb_per_pic = inst->mb_per_frame;
	inst->rate_control.out_rate_denom = p_enc_cfg->frame_rate_denom;
	inst->rate_control.out_rate_num = p_enc_cfg->frame_rate_num;

	/* _pre processing */
	inst->pre_process.lum_width = p_enc_cfg->width;
	inst->pre_process.lum_width_src =
	    _vp8_get_allowed_width(p_enc_cfg->width, VP8ENC_YUV420_PLANAR);

	inst->pre_process.lum_height = p_enc_cfg->height;
	inst->pre_process.lum_height_src = p_enc_cfg->height;
	inst->pre_process.hor_offset_src = 0;
	inst->pre_process.ver_offset_src = 0;
	inst->pre_process.rotation = ROTATE_0;
	inst->pre_process.input_format = VP8ENC_YUV420_PLANAR;
	inst->pre_process.video_stab = 0;

	inst->pre_process.color_conversion_type = 0;
	VP8__enc_set_color_conversion(&inst->pre_process, &inst->asic);

	return ENCHW_OK;
}

enum bool_e _check_parameter(struct vp8_instance_s *inst)
{
	/* check crop */
	if (_vp8__enc_pre_process_check(&inst->pre_process) != ENCHW_OK)
		return ENCHW_NOK;

	/* initialize quant tables */
	_init_quant_tables(inst);

	return ENCHW_OK;
}

s32 _set_picture_buffer(struct vp8_instance_s *inst)
{
	struct pic_buffer *pic_buffer = &inst->pic_buffer;
	struct sps *sps = &inst->sps;
	s32 width, height;

	width = sps->pic_width_in_mbs * 16;
	height = sps->pic_height_in_mbs * 16;
	if (_picture_buffer_alloc(pic_buffer, width, height) != ENCHW_OK)
		return ENCHW_NOK;

	width = sps->pic_width_in_mbs;
	height = sps->pic_height_in_mbs;
	if (_pic_parameter_set_alloc(&inst->ppss, width * height) != ENCHW_OK)
		return ENCHW_NOK;

	inst->ppss.pps = inst->ppss.store;
	/* segmentation disabled by default. */
	inst->ppss.pps->segment_enabled = 0;
	inst->ppss.pps->sgm.map_modified = 0;

	return ENCHW_OK;
}

/*----------------------------------------------------------------------------
-
-    round the width to the next multiple of 8 or 16 depending on YUV type.
-
-----------------------------------------------------------------------------*/
s32 _vp8_get_allowed_width(s32 width, enum VP8_ENC_PICTURE_TYPE input_type)
{
	if (input_type == VP8ENC_YUV420_PLANAR)
		/* width must be multiple of 16 to make
		 * chrominance row 64-bit aligned */
		return (width + 15) / 16 * 16;
	else
		/* VP8ENC_YUV420_SEMIPLANAR */
		/* VP8ENC_YUV422_INTERLEAVED_YUYV */
		/* VP8ENC_YUV422_INTERLEAVED_UYVY */
		return (width + 7) / 8 * 8;
}
