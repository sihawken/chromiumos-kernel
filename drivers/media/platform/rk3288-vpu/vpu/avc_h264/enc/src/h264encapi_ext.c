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
-----------------------------------------------------------------------------*/
#include "../include/h264encapi.h"
#include "../include/h264encapi_ext.h"
#include "../include/H264Instance.h"

enum _h264_enc_ret H264_enc_set_filter(_h264_enc_inst inst,
				 const struct _h264_enc_filter *p_enc_cfg)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;

	if (p_enc_inst->pic_parameter_set.deblocking_filter_control_present ==
	    ENCHW_NO)
		return H264ENC_INVALID_STATUS;

	p_enc_inst->slice.disable_deblocking = p_enc_cfg->disable_deblocking;

	p_enc_inst->slice.filter_offset_a = p_enc_cfg->filter_offset_a;
	p_enc_inst->slice.filter_offset_b = p_enc_cfg->filter_offset_b;

	return H264ENC_OK;
}

enum _h264_enc_ret H264_enc_get_filter(_h264_enc_inst inst,
				 struct _h264_enc_filter *p_enc_cfg)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;

	p_enc_cfg->disable_deblocking = p_enc_inst->slice.disable_deblocking;
	p_enc_cfg->filter_offset_a = p_enc_inst->slice.filter_offset_a;
	p_enc_cfg->filter_offset_b = p_enc_inst->slice.filter_offset_b;

	return H264ENC_OK;
}

enum _h264_enc_ret H264_enc_set_chroma_qp_index_offset(_h264_enc_inst inst,
	s32 offset)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;

	ASSERT(inst != NULL);

	if (offset < -12 || offset > 12)
		return H264ENC_INVALID_ARGUMENT;

	/* _check status, only INIT is allowed */
	if (p_enc_inst->enc_status != H264ENCSTAT_INIT)
		return H264ENC_INVALID_STATUS;

	p_enc_inst->pic_parameter_set.chroma_qp_index_offset = offset;

	return H264ENC_OK;
}

enum _h264_enc_ret H264_enc_set_hw_burst_size(_h264_enc_inst inst, u32 burst)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;

	ASSERT(inst != NULL);
	ASSERT(burst < 64);

	p_enc_inst->asic.regs.asic_cfg_reg &= ~(63 << 8);
	p_enc_inst->asic.regs.asic_cfg_reg |= ((burst & (63)) << 8);

	return H264ENC_OK;
}

enum _h264_enc_ret H264_enc_set_hw_burst_type(_h264_enc_inst inst,
	u32 bursttype)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;

	ASSERT(inst != NULL);

	p_enc_inst->asic.regs.asic_cfg_reg &= ~(1 << 6);
	p_enc_inst->asic.regs.asic_cfg_reg |= ((bursttype & (1)) << 6);

	return H264ENC_OK;
}

enum _h264_enc_ret H264_enc_set_quarter_pixel_mv(_h264_enc_inst inst,
	u32 enable)
{
	struct h264_instance_s *p_enc_inst = (struct h264_instance_s *)inst;

	ASSERT(inst != NULL);

	p_enc_inst->asic.regs.disable_quarter_pixel_mv = enable ? 0 : 1;

	return H264ENC_OK;
}
