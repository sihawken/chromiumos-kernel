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
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/
#include "../include/enccommon.h"
#include "../include/ewl.h"
#include "../include/encasiccontroller.h"
#include "../include/vp8codeframe.h"
#include "../include/vp8ratecontrol.h"
#include "../include/vp8header.h"
#include "../include/vp8entropy.h"
#include "../../../common/include/vpu_def.h"

/*----------------------------------------------------------------------------
    2. external compiler flags
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    3. module defines
-----------------------------------------------------------------------------*/

/* _intra 16x16 mode tree penalty values */
static const s32 const intra16_mode_tree_penalty[] = {
	305, 841, 914, 1082
};

/* _intra 4x4 mode tree penalty values */
static const s32 const intra4_mode_tree_penalty[] = {
	280, 622, 832, 1177, 1240, 1341, 1085, 1259, 1357, 1495
};

/* _this is visually fitted. TODO use GNUPLOT or octave to fit curve at
 * given data. ~round((2*(2+exp((x+22)/39)) + (2+exp((x+15)/32)))/3) */
const s32 const weight[128] = {
	4, 4, 4, 4, 4, 4, 4, 4, 4, 4,
	4, 4, 4, 4, 4, 5, 5, 5, 5, 5,
	5, 5, 5, 5, 5, 5, 5, 6, 6, 6,
	6, 6, 6, 6, 6, 6, 6, 7, 7, 7,
	7, 7, 7, 7, 7, 8, 8, 8, 8, 8,
	8, 8, 9, 9, 9, 9, 9, 10, 10, 10,
	10, 11, 11, 11, 12, 12, 13, 13, 13, 13,
	14, 14, 14, 14, 15, 15, 15, 16, 16, 17,
	17, 18, 18, 19, 19, 20, 20, 20, 21, 22,
	23, 23, 24, 24, 25, 25, 26, 27, 28, 28,
	29, 30, 31, 32, 32, 33, 34, 35, 36, 37,
	38, 39, 40, 41, 42, 44, 44, 46, 47, 48,
	50, 51, 52, 54, 55, 57, 58, 61
};

/* experimentally fitted, 24.893*exp(0.02545*qp) */
const s32 vp8_split_penalty[128] = {
	24, 25, 26, 26, 27, 28, 29, 29, 30, 31, 32, 32, 33, 34, 35, 36,
	37, 38, 39, 40, 41, 42, 43, 44, 45, 47, 48, 49, 50, 52, 53, 54,
	56, 57, 59, 60, 62, 63, 65, 67, 68, 70, 72, 74, 76, 78, 80, 82,
	84, 86, 88, 91, 93, 95, 98, 100, 103, 106, 108, 111, 114, 117, 120, 123,
	126, 130, 133, 136, 140, 144, 147, 151, 155, 159, 163, 167, 172, 176,
	181, 185,
	190, 195, 200, 205, 211, 216, 222, 227, 233, 239, 245, 252, 258, 265,
	272, 279,
	286, 293, 301, 309, 317, 325, 333, 342, 351, 360, 369, 379, 388, 398,
	409, 419,
	430, 441, 453, 464, 476, 488, 501, 514, 527, 541, 555, 569, 584, 599,
	614, 630
};

/*----------------------------------------------------------------------------
    4. _local function prototypes
-----------------------------------------------------------------------------*/
static void _vp8_set_new_frame(struct vp8_instance_s *inst);
static void _set_intra_prediction_penalties(struct reg_values_s *regs, u32 qp);
static void _set_segmentation(struct vp8_instance_s *inst);
static void _set_filter_parameters(struct vp8_instance_s *inst);
static void _update_asic_stream(struct vp8_instance_s *inst);

/*----------------------------------------------------------------------------

    VP8_set_frame_params

-----------------------------------------------------------------------------*/
void _vp8_set_frame_params(struct vp8_instance_s *inst)
{
	struct pps *pps = inst->ppss.pps;	/* active picture parameters */
	struct sps *sps = &inst->sps;
	s32 qp = inst->rate_control.qp_hdr;
	s32 i;

	/* segment parameters, test_id/ROI may override qp_sgm and
	 * auto filter level setting may override level_sgm. */
	for (i = 0; i < 4; i++) {
		pps->qp_sgm[i] = qp;
		pps->level_sgm[i] = sps->filter_level;
	}
}

enum vp8_encode_frame_e _vp8_code_frame(struct vp8_instance_s *inst,
	struct testbench_s *cml)
{
	struct asic_data_s *asic = &inst->asic;
	enum vp8_encode_frame_e ret;
	s32 status = ASIC_STATUS_ERROR;

	/* initialize probability tables for frame header. */
	_init_entropy(inst);

	_set_segmentation(inst);

	_set_filter_parameters(inst);

	/* write frame headers, also updates segmentation probs. */
	_vp8_frame_header(inst);

	_vp8_set_new_frame(inst);
	vpu_mem_clean(&cml->outbuf_mem);

	/* write final probability tables for ASIC. */
	_write_entropy_tables(inst);

	_vp8__enc_asic_frame_start(inst->asic.ewl, &inst->asic.regs);

	do {
		/* encode one frame */
		s32 ewl_ret;

		/*ewl_ret = EWL_wait_hw_rdy(asic->ewl, NULL);*/
		{
			enum VPU_CMD_TYPE cmd;
			s32 len;
			ewl_ret =
			    vpu_client_wait_result(inst->asic.regs.socket,
						   inst->asic.regs.reg_mirror,
						   ASIC_SWREG_AMOUNT, &cmd,
						   &len);
			VPU_DRV_DBG
			    ("vpu_client_wait_result:ret %d, cmd %d, len %d\n",
			     ewl_ret, cmd, len);
			if ((VPU_SUCCESS != ewl_ret) ||
			    (cmd != VPU_SEND_CONFIG_ACK_OK))
				ewl_ret = EWL_HW_WAIT_ERROR;

			VPU_DRV_DBG("VPU_client_wait_result: ret %d\n",
				    ewl_ret);
		}

		if (ewl_ret != EWL_OK) {
			status = ASIC_STATUS_ERROR;

			if (ewl_ret == EWL_ERROR) {
				/* IRQ error => _stop and release HW */
				ret = VP8ENCODE_SYSTEM_ERROR;
			} else {
				/*if(ewl_ret == EWL_HW_WAIT_TIMEOUT) */
				/* IRQ _timeout => _stop and release HW */
				ret = VP8ENCODE_TIMEOUT;
			}

			_vp8__enc_asic_stop(asic->ewl);
			/* _release HW so that it can be used by other codecs */
			/*EWL_release_hw(asic->ewl);*/

		} else {
			/* _check ASIC status bits and possibly release HW */
			status = _vp8__enc_asic_check_status_v2(asic);

			switch (status) {
			case ASIC_STATUS_ERROR:
				/* output the stream for debugging */
				_update_asic_stream(inst);
				ret = VP8ENCODE_HW_ERROR;
				break;
			case ASIC_STATUS_HW_TIMEOUT:
				/* output the stream for debugging */
				_update_asic_stream(inst);
				ret = VP8ENCODE_TIMEOUT;
				break;
			case ASIC_STATUS_SLICE_READY:
				ret = VP8ENCODE_OK;
				break;
			case ASIC_STATUS_BUFF_FULL:
				/* one of the buffers overflowed,
				   API checks control buffer */
				inst->buffer[1].size = 0;
				ret = VP8ENCODE_OK;
				break;
			case ASIC_STATUS_HW_RESET:
				ret = VP8ENCODE_HW_RESET;
				break;
			case ASIC_STATUS_FRAME_READY:
				_update_asic_stream(inst);
				ret = VP8ENCODE_OK;
				break;
			default:
				/* should never get here */
				ASSERT(0);
				ret = VP8ENCODE_HW_ERROR;
			}
		}
	} while (status == ASIC_STATUS_SLICE_READY);

	vpu_mem_invalidate(&cml->outbuf_mem);
	_vp8_frame_tag(inst);
	vpu_mem_clean(&cml->outbuf_mem);
	/* check that there's space in the end of control partition to write
	 * the size of second residual partition. */
	if (_vp8_buffer_gap(&inst->buffer[1], 4) == ENCHW_OK)
		_vp8_data_partition_sizes(inst);

	/* _reset the favor values for next frame */
	inst->asic.regs.intra16_favor = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.inter_favor = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.diff_mv_penalty[0] = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.diff_mv_penalty[1] = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.diff_mv_penalty[2] = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.skip_penalty = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.golden_penalty = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.split_penalty[0] = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.split_penalty[1] = ASIC_PENALTY_UNDEFINED;
	inst->asic.regs.split_penalty[3] = ASIC_PENALTY_UNDEFINED;

	return ret;
}

/*----------------------------------------------------------------------------
set encoding parameters at the beginning of a new frame.
-----------------------------------------------------------------------------*/
void _vp8_set_new_frame(struct vp8_instance_s *inst)
{
	struct reg_values_s *regs = &inst->asic.regs;
	struct sps *sps = &inst->sps;
	s32 qp, i;

	/* we tell HW the size of DCT partition buffers, they all are
	 * equal size. there is no overflow check for control partition on
	 * ASIC, but since the stream buffers are in one linear memory the
	 * overflow of control partition will only corrupt the first DCT
	 * partition and SW will notice this and discard the frame. */
	regs->output_strm_size /= 8;	/* 64-bit addresses */
	regs->output_strm_size &= (~0x07);	/* 8 multiple size */

	/* since frame tag is 10 bytes the stream base is not 64-bit aligned.
	 * now the frame headers have been written so we must align the base
	 * for HW and set the header remainder properly. */
	regs->output_strm_base += inst->buffer[1].byte_cnt;

	/* bit offset in the last 64-bit word */
	regs->first_free_bit = (regs->output_strm_base & 0x07) * 8;

	/* 64-bit aligned HW base */
	regs->output_strm_base = regs->output_strm_base & (~0x07);

	/* header remainder is byte aligned, max 7 bytes = 56 bits */
	if (regs->first_free_bit != 0) {
		/* 64-bit aligned stream pointer */
		u8 *p_tmp =
		    (u8 *)((size_t)(inst->buffer[1].data) & (u32) (~0x07));
		u32 val;

		/* clear remaining bits */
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

	/* quarter pixel MV mode */
	if (sps->quarter_pixel_mv == 0) {
		regs->disable_quarter_pixel_mv = 1;
	} else if (sps->quarter_pixel_mv == 1) {
		/* adaptive setting. _when resolution larger than 1080p =
		   8160 macroblocks
		 * there is not enough time to do 1/4 pixel ME */
		if (inst->mb_per_frame > 8160)
			regs->disable_quarter_pixel_mv = 1;
		else
			regs->disable_quarter_pixel_mv = 0;
	} else {
		regs->disable_quarter_pixel_mv = 0;
	}

	/* cabac enable bit signals ASIC to read probability tables */
	regs->enable_cabac = 1;

	/* split MV mode */
	if (sps->split_mv == 0) {
		regs->split_mv_mode = 0;
	} else if (sps->split_mv == 1) {
		/* adaptive setting. _when resolution larger than 4CIF =
		   1584 macroblocks
		 * there is no benefit from using split MVs */
		if (inst->mb_per_frame > 1584)
			regs->split_mv_mode = 0;
		else
			regs->split_mv_mode = 1;
	} else {
		regs->split_mv_mode = 1;
	}

	qp = inst->rate_control.qp_hdr;

	/* _if favor has not been set earlier by test_id use default */
	if (regs->inter_favor == ASIC_PENALTY_UNDEFINED) {
		s32 tmp = 128 - inst->entropy->intra_prob;

		/* this is called intra_penalty in system model */
		if (tmp < 0) {
			/* signed 16-bit value */
			regs->inter_favor = tmp & 0xFFFF;
		} else {
			tmp = qp * 2 - 40;
			regs->inter_favor = MAX(0, tmp);
		}
	}
	if (regs->diff_mv_penalty[0] == ASIC_PENALTY_UNDEFINED)
		regs->diff_mv_penalty[0] = 64 / 2;
	if (regs->diff_mv_penalty[1] == ASIC_PENALTY_UNDEFINED)
		regs->diff_mv_penalty[1] = 60 / 2 * 32;
	if (regs->diff_mv_penalty[2] == ASIC_PENALTY_UNDEFINED)
		regs->diff_mv_penalty[2] = 8;
	if (regs->skip_penalty == ASIC_PENALTY_UNDEFINED)
		regs->skip_penalty = (qp >= 100) ? (3 * qp / 4) : 0;
	/* zero/nearest/near */
	if (regs->golden_penalty == ASIC_PENALTY_UNDEFINED)
		regs->golden_penalty = MAX(0, 5 * qp / 4 - 10);
	if (regs->split_penalty[0] == ASIC_PENALTY_UNDEFINED)
		regs->split_penalty[0] = MIN(1023, vp8_split_penalty[qp] / 2);
	if (regs->split_penalty[1] == ASIC_PENALTY_UNDEFINED)
		regs->split_penalty[1] =
		    MIN(1023, (2 * vp8_split_penalty[qp] + 40) / 4);
	if (regs->split_penalty[3] == ASIC_PENALTY_UNDEFINED)
		regs->split_penalty[3] =
		    MIN(511, (8 * vp8_split_penalty[qp] + 500) / 16);

	/* DMV penalty tables */
	for (i = 0; i < ASIC_PENALTY_TABLE_SIZE; i++) {
		s32 y, x;

		regs->dmv_penalty[i] = i * 2;
		y = _cost_mv(i * 2, inst->entropy->mv_prob[0]);	/* mv y */
		x = _cost_mv(i * 2, inst->entropy->mv_prob[1]);	/* mv x */
		regs->dmv_qpel_penalty[i] =
		    MIN(255, (y + x + 1) / 2 * weight[qp] >> 8);
	}

	/* _quantization tables for each segment */
	for (i = 0; i < SGM_CNT; i++) {
		qp = inst->ppss.pps->qp_sgm[i];
		regs->qpY1_quant_dc[i] = inst->qpY1[qp].quant[0];
		regs->qpY1_quant_ac[i] = inst->qpY1[qp].quant[1];
		regs->qpY2_quant_dc[i] = inst->qpY2[qp].quant[0];
		regs->qpY2_quant_ac[i] = inst->qpY2[qp].quant[1];
		regs->qp_ch_quant_dc[i] = inst->qp_ch[qp].quant[0];
		regs->qp_ch_quant_ac[i] = inst->qp_ch[qp].quant[1];
		regs->qpY1_zbin_dc[i] = inst->qpY1[qp].zbin[0];
		regs->qpY1_zbin_ac[i] = inst->qpY1[qp].zbin[1];
		regs->qpY2_zbin_dc[i] = inst->qpY2[qp].zbin[0];
		regs->qpY2_zbin_ac[i] = inst->qpY2[qp].zbin[1];
		regs->qp_ch_zbin_dc[i] = inst->qp_ch[qp].zbin[0];
		regs->qp_ch_zbin_ac[i] = inst->qp_ch[qp].zbin[1];
		regs->qpY1_round_dc[i] = inst->qpY1[qp].round[0];
		regs->qpY1_round_ac[i] = inst->qpY1[qp].round[1];
		regs->qpY2_round_dc[i] = inst->qpY2[qp].round[0];
		regs->qpY2_round_ac[i] = inst->qpY2[qp].round[1];
		regs->qp_ch_round_dc[i] = inst->qp_ch[qp].round[0];
		regs->qp_ch_round_ac[i] = inst->qp_ch[qp].round[1];
		regs->qpY1_dequant_dc[i] = inst->qpY1[qp].dequant[0];
		regs->qpY1_dequant_ac[i] = inst->qpY1[qp].dequant[1];
		regs->qpY2_dequant_dc[i] = inst->qpY2[qp].dequant[0];
		regs->qpY2_dequant_ac[i] = inst->qpY2[qp].dequant[1];
		regs->qp_ch_dequant_dc[i] = inst->qp_ch[qp].dequant[0];
		regs->qp_ch_dequant_ac[i] = inst->qp_ch[qp].dequant[1];

		regs->filter_level[i] = inst->ppss.pps->level_sgm[i];
	}

	regs->bool_enc_value = inst->buffer[1].bottom;
	regs->bool_enc_value_bits = 24 - inst->buffer[1].bits_left;
	regs->bool_enc_range = inst->buffer[1].range;

	regs->cp_target = NULL;

	/* _select frame type */
	if (inst->pic_buffer.cur_pic->i_frame)
		regs->frame_coding_type = ASIC_INTRA;
	else
		regs->frame_coding_type = ASIC_INTER;

	/* HW base address for partition sizes */
	regs->size_tbl_base = inst->asic.size_tbl.phy_addr;

	/* HW base must be 64-bit aligned */
	ASSERT(regs->size_tbl_base % 8 == 0);

	regs->dct_partitions = sps->dct_partitions;
	regs->filter_disable = sps->filter_type;
	regs->filter_sharpness = sps->filter_sharpness;
	regs->segment_enable = inst->ppss.pps->segment_enabled;
	regs->segment_map_update = inst->ppss.pps->sgm.map_modified;

	/* for next frame the segmentation map is not needed unless
	   it is modified. */
	inst->ppss.pps->sgm.map_modified = false;

	for (i = 0; i < 4; i++) {
		regs->lf_ref_delta[i] = sps->ref_delta[i];
		regs->lf_mode_delta[i] = sps->mode_delta[i];
	}

	_set_intra_prediction_penalties(regs, qp);

	memset(inst->asic.prob_count.vir_addr, 0, inst->asic.prob_count.size);

#if defined(ASIC_WAVE_TRACE_TRIGGER)
	{
		u32 index;

		for (index = 0; index < inst->num_ref_buffs_lum; index++) {
			if (inst->asic.regs.internal_image_lum_base_w ==
			    inst->asic.internal_image_luma[index].phy_addr) {
				memset(inst->asic.
				       internal_image_luma[index].vir_addr, 0,
				       inst->asic.
				       internal_image_luma[index].size);
				break;
			}
		}
	}
#endif
}

/*----------------------------------------------------------------------------
    _set_intra_prediction_penalties
-----------------------------------------------------------------------------*/
void _set_intra_prediction_penalties(struct reg_values_s *regs, u32 qp)
{
	s32 i, tmp;

	/* intra 4x4 mode */
	tmp = qp * 2 + 8;
	for (i = 0; i < 10; i++)
		regs->intra_bmode_penalty[i] =
		    (intra4_mode_tree_penalty[i] * tmp) >> 8;


	/* intra 16x16 mode */
	tmp = qp * 2 + 64;
	for (i = 0; i < 4; i++)
		regs->intra_mode_penalty[i] =
		    (intra16_mode_tree_penalty[i] * tmp) >> 8;

	/* if favor has not been set earlier by test_id use default */
	if (regs->intra16_favor == ASIC_PENALTY_UNDEFINED)
		regs->intra16_favor = qp * 1024 / 128;
}

/*----------------------------------------------------------------------------
    _set_segmentation
-----------------------------------------------------------------------------*/
void _set_segmentation(struct vp8_instance_s *inst)
{
	struct reg_values_s *regs = &inst->asic.regs;
	u32 *map = inst->asic.segment_map.vir_addr;
	struct ppss *ppss = &inst->ppss;
	struct pps *pps = inst->ppss.pps;	/* active picture parameters */
	s32 qp = inst->rate_control.qp_hdr;
	u32 x, y, mb, mask, id;
	u32 map_size = (inst->mb_per_frame + 15) / 16 * 8;
	/* bytes, 64-bit multiple */

	/* set the segmentation parameters according to ROI settings.
	 * this will override any earlier segmentation settings. */

	if (regs->roi1_delta_qp)
		pps->qp_sgm[1] = CLIP3(qp - regs->roi1_delta_qp, 0, 127);

	if (regs->roi2_delta_qp)
		pps->qp_sgm[2] = CLIP3(qp - regs->roi2_delta_qp, 0, 127);

	if (regs->roi1_delta_qp || regs->roi2_delta_qp) {
		pps->segment_enabled = 1;

		memset(pps->sgm.id_cnt, 0, sizeof(pps->sgm.id_cnt));

		/* set ROI 1 (ID == 1) and ROI 2 (ID == 2) into map */
		for (y = 0, mb = 0, mask = 0; y < inst->mb_per_col; y++) {
			for (x = 0; x < inst->mb_per_row; x++) {
				id = 0;
				if ((x >= regs->roi1_left) &&
				    (x <= regs->roi1_right) &&
				    (y >= regs->roi1_top) &&
				    (y <= regs->roi1_bottom))
					id = 1;
				if ((x >= regs->roi2_left) &&
				    (x <= regs->roi2_right) &&
				    (y >= regs->roi2_top) &&
				    (y <= regs->roi2_bottom))
					id = 2;

				pps->sgm.id_cnt[id]++;

				mask |= id << (28 - 4 * (mb % 8));
				if ((mb % 8) == 7) {
					*map++ = mask;
					mask = 0;
				}
				mb++;
			}
		}
		*map++ = mask;
		_enc_swap_endianess((u32 *)inst->asic.segment_map.vir_addr,
				    map_size);
		vpu_mem_clean(&inst->asic.segment_map);
	} else if (pps->segment_enabled && pps->sgm.map_modified) {
		memset(pps->sgm.id_cnt, 0, sizeof(pps->sgm.id_cnt));

		/* use the map to calculate id counts */
		for (mb = 0, mask = 0; mb < map_size / 4; mb++) {
			mask = map[mb];
			for (x = 0; x < 8; x++) {
				if (mb * 8 + x < inst->mb_per_frame) {
					id = (mask >> (28 - 4 * x)) & 0xF;
					pps->sgm.id_cnt[id]++;
				}
			}
		}
		_enc_swap_endianess((u32 *)inst->asic.segment_map.vir_addr,
				    map_size);
	}

	/* if current frame is key frame or segmentation is not enabled old
	 * segmentation data is not valid anymore, set out of range data to
	 * inform segmentation(). */
	if (inst->pic_buffer.cur_pic->i_frame || !pps->segment_enabled) {
		memset(ppss->qp_sgm, 0xff, sizeof(ppss->qp_sgm));
		memset(ppss->level_sgm, 0xff, sizeof(ppss->level_sgm));
		ppss->prev_pps = NULL;
	} else {
		ppss->prev_pps = ppss->pps;
	}
}

/*----------------------------------------------------------------------------
    _set_filter_parameters
-----------------------------------------------------------------------------*/
void _set_filter_parameters(struct vp8_instance_s *inst)
{
	struct sps *sps = &inst->sps;
	struct pps *pps = inst->ppss.pps;/* active picture parameters */
	u32 qp = inst->rate_control.qp_hdr;
	u32 tmp, i;
	u32 iframe = inst->pic_buffer.cur_pic->i_frame;
	const s32 const inter_level[128] = {
		8, 8, 8, 9, 9, 9, 9, 9, 9, 9,
		9, 9, 9, 9, 9, 9, 10, 10, 10, 10,
		10, 10, 10, 10, 10, 11, 11, 11, 11, 11,
		11, 11, 12, 12, 12, 12, 12, 12, 13, 13,
		13, 13, 13, 14, 14, 14, 14, 15, 15, 15,
		15, 16, 16, 16, 16, 17, 17, 17, 18, 18,
		18, 19, 19, 20, 20, 20, 21, 21, 22, 22,
		23, 23, 24, 24, 25, 25, 26, 26, 27, 28,
		28, 29, 30, 30, 31, 32, 33, 33, 34, 35,
		36, 37, 38, 39, 40, 41, 42, 43, 44, 45,
		46, 48, 49, 50, 51, 53, 54, 56, 57, 59,
		60, 62, 63, 63, 63, 63, 63, 63, 63, 63,
		63, 63, 63, 63, 63, 63, 63, 63
	};

	/* auto level */
	if (sps->auto_filter_level) {
		if (iframe) {
			tmp = (qp * 64) / 128 + 8;
			sps->filter_level = CLIP3(tmp, 0, 63);
			pps->level_sgm[0] =
			    CLIP3((pps->qp_sgm[0] * 64) / 128 + 8, 0, 63);
			pps->level_sgm[1] =
			    CLIP3((pps->qp_sgm[1] * 64) / 128 + 8, 0, 63);
			pps->level_sgm[2] =
			    CLIP3((pps->qp_sgm[2] * 64) / 128 + 8, 0, 63);
			pps->level_sgm[3] =
			    CLIP3((pps->qp_sgm[3] * 64) / 128 + 8, 0, 63);
		} else {
			sps->filter_level = inter_level[qp];
			pps->level_sgm[0] = inter_level[pps->qp_sgm[0]];
			pps->level_sgm[1] = inter_level[pps->qp_sgm[1]];
			pps->level_sgm[2] = inter_level[pps->qp_sgm[2]];
			pps->level_sgm[3] = inter_level[pps->qp_sgm[3]];
		}
	}
	/* auto sharpness */
	if (sps->auto_filter_sharpness)
		sps->filter_sharpness = 0;

	if (!sps->filter_delta_enable)
		return;

	if (sps->filter_delta_enable == 2) {
		/* _special meaning, test ID set filter delta values */
		sps->filter_delta_enable = true;
		return;
	}

	/* force deltas to 0 if filter_level == 0 (assumed to mean that
	   filtering is completely disabled) */
	if (sps->filter_level == 0) {
		sps->ref_delta[0] = 0;	/* intra frame */
		sps->ref_delta[1] = 0;	/* last frame */
		sps->ref_delta[2] = 0;	/* golden frame */
		sps->ref_delta[3] = 0;	/* altref frame */
		sps->mode_delta[0] = 0;	/* BPRED */
		sps->mode_delta[1] = 0;	/* zero */
		sps->mode_delta[2] = 0;	/* new mv */
		sps->mode_delta[3] = 0;	/* split mv */
		return;
	}

	if (!inst->pic_buffer.cur_pic->ipf && !inst->pic_buffer.cur_pic->grf &&
	    !inst->pic_buffer.cur_pic->arf) {
		/* frame is droppable, ie. doesn't update ipf,
		   grf nor arf so don't update the filter level deltas. */
		memcpy(sps->ref_delta, sps->old_ref_delta,
		       sizeof(sps->ref_delta));
		memcpy(sps->mode_delta, sps->old_mode_delta,
		       sizeof(sps->mode_delta));
		return;
	}

	/* adjustment based on reference frame */
	sps->ref_delta[0] = 2;	/* intra frame */
	sps->ref_delta[1] = 0;	/* last frame */
	sps->ref_delta[2] = -2;	/* golden frame */
	sps->ref_delta[3] = -2;	/* altref frame */

	/* adjustment based on mb mode */
	sps->mode_delta[0] = 4;	/* BPRED */
	sps->mode_delta[1] = -2;/* zero */
	sps->mode_delta[2] = 2;	/* new mv */
	sps->mode_delta[3] = 4;	/* split mv */

	/* ABS(delta) is 6bits, see _filter_level_delta() */
	for (i = 0; i < 4; i++) {
		sps->ref_delta[i] = CLIP3(sps->ref_delta[i], -0x3f, 0x3f);
		sps->mode_delta[i] = CLIP3(sps->mode_delta[i], -0x3f, 0x3f);
	}
}

/*----------------------------------------------------------------------------
    update_asic_stream
-----------------------------------------------------------------------------*/
void _update_asic_stream(struct vp8_instance_s *inst)
{
	/* update the stream pointers with the stream created by the ASIC. */

	/* stream header remainder ie. last not full 64-bit address
	 * of stream headers is also counted in HW data so we
	 * have to take care that it is not counted twice. */
	const u32 hw_offset = inst->asic.regs.first_free_bit / 8;
	u32 *partition_sizes = (u32 *)inst->asic.size_tbl.vir_addr;

#ifdef TRACE_HWOUTPUT_PIC
	/* _dump out the memories written by HW for debugging */
	if (inst->frame_cnt == TRACE_HWOUTPUT_PIC) {
		_enc_dump_mem((u32 *)inst->asic.size_tbl.vir_addr,
			      inst->asic.size_tbl_size, "strm_size");
		_enc_dump_mem((u32 *)(inst->buffer[1].data - hw_offset),
			      inst->buffer[1].size, "strm_ctrl");
		_enc_dump_mem((u32 *)inst->buffer[2].p_data,
			      inst->buffer[2].size, "strm_resi_1");
		_enc_dump_mem((u32 *)inst->buffer[3].p_data,
			      inst->buffer[3].size, "strm_resi_2");
	}
#endif

	/* control partition */
	inst->buffer[1].byte_cnt += partition_sizes[0] - hw_offset;
	inst->buffer[1].data += partition_sizes[0] - hw_offset;

	/* DCT partitions, completely written by HW */
	inst->buffer[2].byte_cnt = partition_sizes[1];
	inst->buffer[2].data += partition_sizes[1];
	inst->buffer[3].byte_cnt = partition_sizes[2];
	inst->buffer[3].data += partition_sizes[2];
}
