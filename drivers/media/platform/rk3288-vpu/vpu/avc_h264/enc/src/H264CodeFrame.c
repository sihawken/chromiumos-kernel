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
--  Description :  Encode picture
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
#include "../include/enccommon.h"
#include "../include/ewl.h"
#include "../include/H264CodeFrame.h"
#include "../../../common/include/vpu_def.h"
/*----------------------------------------------------------------------------
    2. _external compiler flags
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    3. _module defines
-----------------------------------------------------------------------------*/

static const u32 h264_intra16_favor[52] = {
	24, 24, 24, 26, 27, 30, 32, 35, 39, 43, 48, 53, 58, 64, 71, 78,
	85, 93, 102, 111, 121, 131, 142, 154, 167, 180, 195, 211, 229,
	248, 271, 296, 326, 361, 404, 457, 523, 607, 714, 852, 1034,
	1272, 1588, 2008, 2568, 3318, 4323, 5672, 7486, 9928, 13216,
	17648
};

static const u32 h264_inter_favor[52] = {
	40, 40, 41, 42, 43, 44, 45, 48, 51, 53, 55, 60, 62, 67, 69, 72,
	78, 84, 90, 96, 110, 120, 135, 152, 170, 189, 210, 235, 265,
	297, 335, 376, 420, 470, 522, 572, 620, 670, 724, 770, 820,
	867, 915, 970, 1020, 1076, 1132, 1180, 1230, 1275, 1320, 1370
};

static const u32 h264_skip_sad_penalty[52] =	/*rk29*/
{ 255, 255, 255, 255, 255, 255, 255, 255, 255, 224,
	208, 192, 176, 160, 144, 128, 112, 96, 80, 64,
	56, 48, 44, 40, 36, 32, 28, 24, 22, 20,
	18, 16, 12, 11, 10, 9, 8, 7, 5, 5,
	4, 4, 3, 3, 2, 2, 1, 1, 1, 1,
	0, 0
};

/* penalty factor in 1/256 units for skip mode, 2550/(qp-1)-50 *//*rk30*/
u32 h264_skip_sad_penalty_rk30[52] = {
	255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 233, 205, 182, 163,
	146,
	132, 120, 109, 100, 92, 84, 78, 71, 66, 61, 56, 52, 48, 44, 41,
	38, 35, 32, 30, 27, 25, 23, 21, 19, 17, 15, 14, 12, 11, 9,
	8, 7, 5, 4, 3, 2, 1
};

u32 *h264_skip_sad_penalty_rk30_get()
{
	return h264_skip_sad_penalty_rk30;
}

/*----------------------------------------------------------------------------
    4. local function prototypes
-----------------------------------------------------------------------------*/
static void H264_set_new_frame(struct h264_instance_s *inst);

enum h264_encode_frame_e _h264_code_frame(struct h264_instance_s *inst)
{
	struct asic_data_s *asic = &inst->asic;
	enum h264_encode_frame_e ret;

	H264_set_new_frame(inst);

	_enc_asic_frame_start(inst->asic.ewl, &inst->asic.regs);

	{
		/* _encode one frame */
		s32 ewl_ret;

		/* _wait for IRQ */
		/* ewl_ret = EWL_wait_hw_rdy(asic->ewl); */
		{
			enum VPU_CMD_TYPE cmd;
			s32 len;
			u32 registerlen = 0;

			if (inst->asic.regs.vpuid == 0x30)
				registerlen = 164;
			else
				registerlen = ENC8270_REGISTERS;

			ewl_ret =
			    vpu_client_wait_result(inst->asic.regs.socket,
						   inst->asic.regs.reg_mirror,
						   registerlen
						   /*ENC8270_REGISTERS */ ,
						   &cmd, &len);
			VPU_DRV_DBG
			    ("VPU_client_wait_result: ret %d, cmd %d, len %d\n",
			     ewl_ret, cmd, len);
			if (VPU_SUCCESS != ewl_ret ||
			    cmd != VPU_SEND_CONFIG_ACK_OK)
				ewl_ret = EWL_HW_WAIT_ERROR;

			VPU_DRV_DBG("VPU_client_wait_result: ret %d\n",
				    ewl_ret);
		}

		/*getchar();*/

		if (ewl_ret != EWL_OK) {
			if (ewl_ret == EWL_ERROR) {
				/* IRQ error => _stop and release HW */
				ret = H264ENCODE_SYSTEM_ERROR;
			} else {	/*if(ewl_ret == EWL_HW_WAIT_TIMEOUT) */

				/* IRQ _timeout => _stop and release HW */
				ret = H264ENCODE_TIMEOUT;
			}

			_enc_asic_stop(asic->ewl);
			/* release HW so that it can be used by other codecs */
			/*EWL_release_hw(asic->ewl);*/

		} else {
			s32 status = _enc_asic_check_status_V2(asic);

			switch (status) {
			case ASIC_STATUS_ERROR:
				ret = H264ENCODE_HW_ERROR;
				break;
			case ASIC_STATUS_BUFF_FULL:
				ret = H264ENCODE_OK;
				inst->stream.overflow = ENCHW_YES;
				break;
			case ASIC_STATUS_HW_RESET:
				ret = H264ENCODE_HW_RESET;
				break;
			case ASIC_STATUS_FRAME_READY:
				{
					/* last not full 64-bit counted
					   in HW data */
					const u32 hw_offset =
					    inst->stream.byte_cnt & (0x07U);

					inst->stream.byte_cnt +=
					    (asic->regs.output_strm_size -
					     hw_offset);
					inst->stream.stream +=
					    (asic->regs.output_strm_size -
					     hw_offset);

					ret = H264ENCODE_OK;
					break;
				}
			default:
				/* should never get here */
				ASSERT(0);
				ret = H264ENCODE_HW_ERROR;
			}
		}
	}

	/* _reset the favor values for next frame */
	inst->asic.regs.intra16_favor = 0;
	inst->asic.regs.inter_favor = 0;
	inst->asic.regs.skip_penalty = 1;

	return ret;
}

/*----------------------------------------------------------------------------

    _set encoding parameters at the beginning of a new frame.

-----------------------------------------------------------------------------*/
void H264_set_new_frame(struct h264_instance_s *inst)
{
	struct asic_data_s *asic = &inst->asic;
	struct reg_values_s *regs = &inst->asic.regs;

	regs->output_strm_size -= inst->stream.byte_cnt;
	regs->output_strm_size /= 8;	/* 64-bit addresses */
	regs->output_strm_size &= (~0x07);	/* 8 multiple size */

	/* 64-bit aligned stream base address */
	regs->output_strm_base += (inst->stream.byte_cnt & (~0x07));

	/* bit offset in the last 64-bit word */
	regs->first_free_bit = (inst->stream.byte_cnt & 0x07) * 8;

	/* header remainder is byte aligned, max 7 bytes = 56 bits */
	if (regs->first_free_bit != 0) {
		/* 64-bit aligned stream pointer */
		u8 *p_tmp =
		    (u8 *)((size_t)(inst->stream.stream) & (u32)(~0x07));
		u32 val;

		/* _clear remaining bits */
		for (val = 6; val >= regs->first_free_bit / 8; val--)
			p_tmp[val] = 0;

		val = p_tmp[0] << 24;
		val |= p_tmp[1] << 16;
		val |= p_tmp[2] << 8;
		val |= p_tmp[3];

		regs->strm_start_msb = val;	/* 32 bits to MSB */

		if (regs->first_free_bit > 32) {
			val = p_tmp[4] << 24;
			val |= p_tmp[5] << 16;
			val |= p_tmp[6] << 8;

			regs->strm_start_lsb = val;
		} else {
			regs->strm_start_lsb = 0;
		}
	} else {
		regs->strm_start_msb = 0;
		regs->strm_start_lsb = 0;
	}

	regs->frame_num = inst->slice.frame_num;
	regs->idr_pic_id = inst->slice.idr_pic_id;

	/* _store the final register values in the register structure */
	regs->slice_size_mb_rows = inst->slice.slice_size / inst->mb_per_row;
	regs->chroma_qp_index_offset =
	    inst->pic_parameter_set.chroma_qp_index_offset;

	regs->pic_init_qp =
	    (u32) (inst->pic_parameter_set.pic_init_qp_minus26 + 26);

	regs->qp = inst->rate_control.qp_hdr;
	regs->qp_min = inst->rate_control.qp_min;
	regs->qp_max = inst->rate_control.qp_max;

	if (inst->rate_control.mb_rc) {
		regs->cp_target =
		    (u32 *)inst->rate_control.qp_ctrl.word_cnt_target;
		regs->target_error = inst->rate_control.qp_ctrl.word_error;
		regs->delta_qp = inst->rate_control.qp_ctrl.qp_change;

		regs->cp_distance_mbs =
		    inst->rate_control.qp_ctrl.check_point_distance;

		regs->cp_target_results =
		    (u32 *)inst->rate_control.qp_ctrl.word_cnt_prev;
	} else {
		regs->cp_target = NULL;
	}

	regs->filter_disable = inst->slice.disable_deblocking;
	if (inst->slice.disable_deblocking != 1) {
		regs->slice_alpha_offset = inst->slice.filter_offset_a / 2;
		regs->slice_beta_offset = inst->slice.filter_offset_b / 2;
	} else {
		regs->slice_alpha_offset = 0;
		regs->slice_beta_offset = 0;
	}
	regs->transform8x8_mode = inst->pic_parameter_set.transform8x8_mode;
	regs->enable_cabac = inst->pic_parameter_set.entropy_coding_mode;
	if (inst->pic_parameter_set.entropy_coding_mode)
		regs->cabac_init_idc = inst->slice.cabac_init_idc;
	regs->constrained_intra_prediction =
	    (inst->pic_parameter_set.const_intra_pred == ENCHW_YES) ? 1 : 0;

	regs->frame_coding_type =
	    (inst->slice.slice_type == ISLICE) ? ASIC_INTRA : ASIC_INTER;

	/* _if favor has not been set earlier by test_id use default */
	if (regs->intra16_favor == 0)
		regs->intra16_favor = h264_intra16_favor[regs->qp];
	if (regs->inter_favor == 0)
		regs->inter_favor = h264_inter_favor[regs->qp];
	if (regs->skip_penalty == 1)
		regs->skip_penalty = h264_skip_sad_penalty[regs->qp];

	regs->size_tbl_base.nal = asic->size_tbl.nal.phy_addr;
	regs->size_tbl_present = 1;

	/* MAD threshold range [0, 63*256] register 6-bits range [0,63] */
	regs->mad_threshold = inst->mad.threshold / 256;
	regs->mad_qp_delta = inst->rate_control.mb_qp_adjustment;

#if defined(TRACE_RECON) || defined(ASIC_WAVE_TRACE_TRIGGER)
	{
		u32 index;

		if (asic->regs.internal_image_lum_base_w ==
		    asic->internal_image_luma[0].phy_addr)
			index = 0;
		else
			index = 1;

		memset(asic->internal_image_luma[index].vir_addr, 0,
		       asic->internal_image_luma[index].size);
	}
#endif
}
