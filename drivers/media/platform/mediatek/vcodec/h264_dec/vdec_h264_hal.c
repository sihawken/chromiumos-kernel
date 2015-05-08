/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: PC Chen <pc.chen@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/slab.h>

#include "vdec_drv_base.h"
#include "vdec_reg.h"

#include "vdec_h264_decode.h"
#include "vdec_h264_header.h"
#include "vdec_h264_hal.h"

#define LSB19(val)			((val) & 0x7ffff)
#define LSB18(val)			((val) & 0x3ffff)

static void vdec_r_crc(struct reg *base, unsigned int addr, unsigned int *out)
{
	*out = readl(base->misc + addr);
}

static void vdec_w_ad(struct reg *base, unsigned int addr, unsigned int *out)
{
	*out = readl(base->ad + addr);
}

static void vdec_r_top(struct reg *base, unsigned int addr, unsigned int *out)
{
	*out = readl(base->top + addr);
}

static void vdec_r_cm(struct reg *base, unsigned int addr, unsigned int *out)
{
	*out = readl(base->cm + addr);
}

static void vdec_r_sys(struct reg *base, unsigned int addr, unsigned int *out)
{
	*out = readl(base->sys + addr);
}

static void vdec_w_sys(struct reg *base, unsigned int addr, unsigned int val)
{
	writel(val, base->sys + addr);
}

static void vdec_w_misc(struct reg *base, unsigned int addr, unsigned int val)
{
	writel(val, base->misc + addr);
}

void vdec_r_misc(struct reg *base, unsigned int addr, unsigned int *out)
{
	*out = readl(base->misc + addr);
}

int h264_hal_get_err_msg(struct dec_prm *prm)
{
	unsigned int val, reg_val2;

	vdec_w_ad(&prm->hw_base, 0x270, &val);
	vdec_w_ad(&prm->hw_base, 0x280, &reg_val2);
	vdec_w_ad(&prm->hw_base, 0x284, &val);

	return (val & reg_val2);
}

bool h264_hal_dec_pic_complete(struct dec_prm *prm)
{
	unsigned int val = 0;

	vdec_w_ad(&prm->hw_base, 0x278, &val);
	if (val & ((unsigned)(0x1) << 31))
		return true;
	else
		return false;
}

void h264_hal_get_ycbcr_crc(struct dec_prm *prm)
{
	struct reg *b = &prm->hw_base;
	int i;

	if (prm->curr_fld == 0) {
		for (i = 0; i < 8; i++)
			vdec_r_crc(b, 8 + i*4, &prm->crc[i]);

		pr_debug(" Y CRC >> 0x%08x 0x%08x 0x%08x 0x%08x\n",
			 prm->crc[0], prm->crc[1], prm->crc[2], prm->crc[3]);
		pr_debug(" C CRC >> 0x%08x 0x%08x 0x%08x 0x%08x\n",
			 prm->crc[4], prm->crc[5], prm->crc[6], prm->crc[7]);
	} else {
		for (i = 0; i < 8; i++)
			vdec_r_crc(b, 8 + i*4, &prm->crc_sec_fld[i]);

		pr_debug(" 2nd Y CRC >> 0x%08x 0x%08x 0x%08x 0x%08x\n",
			 prm->crc_sec_fld[0], prm->crc_sec_fld[1],
			 prm->crc_sec_fld[2], prm->crc_sec_fld[3]);
		pr_debug(" 2nd C CRC >> 0x%08x 0x%08x 0x%08x 0x%08x\n",
			 prm->crc_sec_fld[4], prm->crc_sec_fld[5],
			 prm->crc_sec_fld[6], prm->crc_sec_fld[7]);
	}
}

void h264_hal_post_decode(struct dec_prm *prm)
{
	unsigned int val;

	vdec_r_sys(&prm->hw_base, 0, &val);
	pr_debug("[DEC Status] = 0x%x\n", val);

	vdec_w_misc(&prm->hw_base, 0xC8, 0xF7);
	vdec_w_misc(&prm->hw_base, 0xCC, 0x13A20100);
}

void h264_hal_init_vdec(struct dec_prm *prm)
{
	unsigned int val;

	vdec_r_sys(&prm->hw_base, 0, &val);
	val = 0x00000001 | (val & 0xFFFFFFFE);
	vdec_w_sys(&prm->hw_base, 0, val);
}

void h264_hal_set_prl_reg(struct vpu_fi *fi, struct p_ref_prm *ref_p)
{
	char fb_idx;
	char fld;
	char reg_idx;
	unsigned int tmp;
	char l_ref_pic;
	unsigned int idx = fi->p_list_num;
	struct ref_p_list *p = &fi->p_list[idx];

	pr_debug("%s()->\n", __func__);

	fld = ref_p->fbi & 0xff;
	reg_idx = ((ref_p->fbi >> 16) & 0xff);

	fb_idx = ref_p->fb_idx;
	l_ref_pic = (ref_p->list_idx > 3) ? 1 : 0;

	p->reg_idx = reg_idx;
	p->fld = fld;
	p->mc_p_list0 = ref_p->fb_y_sa;
	p->reord_p0_rpl = l_ref_pic << 19;
	tmp = l_ref_pic << 20;

	switch (fld) {
	case FRAME:
		p->reord_p0_rpl += l_ref_pic ? LSB19(ref_p->lt_pic_num) :
					       LSB19(ref_p->pic_num);

		tmp |= (((ref_p->t_poc <= ref_p->b_poc) &&
			    (ref_p->t_poc != 0x7fffffff)) ? 1 : 0) << 21;
		tmp |= ((fb_idx)<<1<<22) + ref_p->t_para;
		p->p_ref_para0 = tmp;

		tmp = l_ref_pic << 20;
		tmp |= (((ref_p->t_poc <= ref_p->b_poc) &&
			(ref_p->t_poc != 0x7fffffff)) ? 1 : 0) << 21;
		tmp |= ((((fb_idx)<<1) + 1)<<22) + ref_p->b_para;
		p->p_ref_para1 = tmp;
		break;

	case TOP_FIELD:
		p->reord_p0_rpl += l_ref_pic ? LSB19(ref_p->t_lt_pic_num) :
					       LSB19(ref_p->t_pic_num);
		tmp |= ((fb_idx)<<1<<22) + ref_p->t_para;
		p->p_ref_para0 = tmp;
		break;

	case BOT_FIELD:
		p->reord_p0_rpl += l_ref_pic ? LSB19(ref_p->b_lt_pic_num) :
					       LSB19(ref_p->b_pic_num);

		tmp |= (((fb_idx<<1) + 1)<<22) + ref_p->b_para;
		p->p_ref_para0 = tmp;
		break;

	default:
		break;
	}

	fi->p_list_num++;
}

void h264_hal_set_brl_reg(struct vpu_fi *fi, struct b_ref_prm *ref_b)
{
	char fb_idx;
	char fld;
	char reg_idx;
	unsigned int tmp;
	char l_ref_pic;
	unsigned int fld_distance = 4;
	unsigned int idx = fi->b_list_num;
	struct ref_b_list *b = &fi->b_list[idx];

	pr_debug("%s()->\n", __func__);

	fld = (ref_b->fbi & 0xff);
	reg_idx = ((ref_b->fbi >> 16) & 0xff);
	fb_idx = ref_b->fb_idx;
	l_ref_pic = ref_b->list_idx > 3 ? 1 : 0;

	b->reg_idx = reg_idx;
	b->fld = fld;

	if (fld == FRAME) {
		b->mc_b_list0 = ref_b->fb_y_sa;
		b->reord_b0_rpl = l_ref_pic << 19;
		b->reord_b0_rpl += l_ref_pic ?	LSB19(ref_b->lt_pic_num) :
						LSB19(ref_b->pic_num);

		tmp = (((ref_b->t_poc <= ref_b->b_poc) &&
			    (ref_b->t_poc != 0x7fffffff)) ? 1 : 0) << 21;
		tmp |= (l_ref_pic << 20);
		tmp += ((fb_idx)<<1<<22) + ref_b->t_para +
			  (ref_b->t_poc & 0x3ffff);
		b->amv_b0_ref_para0 = tmp;

		tmp = (((ref_b->t_poc <= ref_b->b_poc) &&
			    (ref_b->t_poc != 0x7fffffff)) ? 1 : 0) << 21;
		tmp |= (l_ref_pic << 20);
		tmp += ((((fb_idx)<<1) + 1)<<22) + ref_b->b_para +
			  (ref_b->b_poc & 0x3ffff);
		b->amv_b0_ref_para1 = tmp;

		fb_idx = ref_b->fb_idx1;

		b->mc_b_list1 = ref_b->fb_y_sa1;
		b->reord_b1_rpl = l_ref_pic << 19;
		b->reord_b1_rpl += l_ref_pic ?
						LSB19(ref_b->lt_pic_num1) :
						LSB19(ref_b->pic_num1);

		tmp = (((ref_b->t_poc1 <= ref_b->b_poc1) &&
		    (ref_b->t_poc1 != 0x7fffffff)) ? 1 : 0) << 21;
		tmp |= (l_ref_pic << 20);
		tmp += ((fb_idx)<<1<<22) + ref_b->t_para1 +
			  (ref_b->t_poc1 & 0x3ffff);
		b->amv_b1_ref_para0 = tmp;

		tmp = (((ref_b->t_poc1 <= ref_b->b_poc1) &&
			(ref_b->t_poc1 != 0x7fffffff)) ? 1 : 0) << 21;
		tmp |= (l_ref_pic << 20);
		tmp += ((((fb_idx)<<1) + 1)<<22) + ref_b->b_para1 +
			  (ref_b->b_poc1 & 0x3ffff);
		b->amv_b1_ref_para1 = tmp;

		tmp = ref_b->fb_mv_sa1;
		b->b1_ref_addr0 = tmp >> 4;
		b->b1_ref_addr1 = (tmp >> 4) + fld_distance;
	} else {
		b->ref_b0 = ((ref_b->list_idx == 0) ||
			     (ref_b->list_idx == 1) ||
			     (ref_b->list_idx == 4) ||
			     (ref_b->list_idx == 5));

		if (b->ref_b0) {
			b->mc_b_list0 = ref_b->fb_y_sa;

			if (fld == TOP_FIELD) {
				tmp = l_ref_pic << 19;
				tmp += l_ref_pic ? LSB19(ref_b->t_lt_pic_num) :
						   LSB19(ref_b->t_pic_num);
				b->reord_b0_rpl = tmp;

				tmp = LSB18(ref_b->t_poc) + ref_b->t_para;
				tmp += ((fb_idx)<<1<<22);
				tmp |= (l_ref_pic << 20);
				b->amv_b0_ref_para0 = tmp;
			} else {
				tmp = l_ref_pic << 19;
				tmp += l_ref_pic ? LSB19(ref_b->b_lt_pic_num) :
						   LSB19(ref_b->b_pic_num);

				b->reord_b0_rpl = tmp;

				tmp = LSB18(ref_b->b_poc) + ref_b->b_para;
				tmp += (((fb_idx<<1) + 1) << 22);
				tmp |= (l_ref_pic << 20);
				b->amv_b0_ref_para0 = tmp;
			}
		}

		b->ref_b1 = ((ref_b->list_idx == 2) ||
			     (ref_b->list_idx == 3) ||
			     (ref_b->list_idx == 4) ||
			     (ref_b->list_idx == 5));

		if (b->ref_b1) {
			b->mc_b_list1 = ref_b->fb_y_sa;
			if (fld == TOP_FIELD) {
				tmp = l_ref_pic << 19;
				tmp += l_ref_pic ? LSB19(ref_b->t_lt_pic_num) :
						   LSB19(ref_b->t_pic_num);
				b->reord_b1_rpl = tmp;
				b->b1_ref_addr0 = ref_b->fb_mv_sa >> 4;

				tmp = LSB18(ref_b->t_poc);
				tmp += ((fb_idx)<<1<<22) + ref_b->t_para;
				tmp |= (l_ref_pic << 20);
				b->amv_b1_ref_para0 = tmp;
			} else {
				tmp = l_ref_pic << 19;
				tmp += l_ref_pic ? LSB19(ref_b->b_lt_pic_num) :
						   LSB19(ref_b->b_pic_num);
				b->reord_b1_rpl = tmp;

				b->b1_ref_addr0 = ref_b->fb_mv_sa >> 4;

				tmp = LSB18(ref_b->b_poc) + ref_b->b_para;
				tmp += (((fb_idx<<1) + 1)<<22);
				tmp |= (l_ref_pic << 20);
				b->amv_b1_ref_para0 = tmp;
			}
		}
	}

	fi->b_list_num++;
}

void h264_hal_set_poc(struct vpu_fi *fi, struct poc_prm *poc_data)
{
	int cur_poc;

	fi->is_frm_pic = poc_data->is_frm_pic;
	fi->amv_cur_tpoc = poc_data->t_poc & 0x3ffff;
	fi->amv_cur_bpoc = poc_data->b_poc & 0x3ffff;

	if (poc_data->is_frm_pic)
		cur_poc = poc_data->poc & 0x3ffff;
	else
		cur_poc = (poc_data->pic_st == TOP_FIELD) ?
			  poc_data->t_poc : poc_data->b_poc;

	fi->amv_cur_poc = cur_poc;
}

void h264_hal_set_sps_avld(struct vpu_fi *fi, struct sps_data *sps)
{
	unsigned int sps_info;

	sps_info = (sps->chroma_fmt_idc & 0x3); /* 1~0 */
	sps_info |= ((sps->log2_max_frame_num_minus4 & 0xf) << 2);
	sps_info |= ((sps->pic_order_cnt_type & 0x3) << 6); /* 7~6 */
	sps_info |= ((sps->log2_max_po_cnt_lsb_m4 & 0xf) << 8);
	sps_info |= (sps->delta_pic_order_always_zero_flag << 12);
	sps_info |= ((sps->num_ref_frames & 0x1f) << 13);
	sps_info |= (sps->frame_mbs_only_flag << 18);
	sps_info |= (sps->mb_adapt_frame_fld_flag << 19);
	sps_info |= (sps->direct_8x8_inference_flag << 20);
	sps_info |= (1 << 21);

	fi->avld_sps = sps_info;
	fi->ld_pmb_sz = (sps->pic_h_in_map_units_m1 << 16) |
			 sps->pic_w_in_mbs_m1;
}

void h264_hal_set_pps_avld(struct vpu_fi *fi,
			   bool usr_sm_present_flag,
			   bool *usr_sl_present_flag, struct pps_data *pps)
{
	unsigned int pps_info;
	int i = 0;

	pps_info = pps->entropy_coding_mode_flag;
	pps_info |= (pps->bot_fld_pic_order_in_frame_present_flag << 1);
	pps_info |= (pps->weighted_pred_flag << 2);
	pps_info |= ((pps->weighted_bipred_idc & 0x03) << 3);
	pps_info |= ((pps->pic_init_qp_minus26 & 0x3f) << 5);
	pps_info |= ((pps->chroma_qp_idx_ofst & 0x1f) << 11);
	pps_info |= (pps->deblocking_filter_control_present_flag << 16);
	pps_info |= (pps->constrained_intra_pred_flag << 17);
	pps_info |= (pps->transform_8x8_mode_flag << 18);
	pps_info |= ((pps->second_chroma_qp_index_offset & 0x1f) << 19);
	fi->avld_pps1 = pps_info;

	pps_info = pps->num_ref_idx_l0_active_m1;
	pps_info |= (pps->num_ref_idx_l1_active_m1 << 5);
	for (i = 0; i < 8; i++)
		pps_info |= (usr_sl_present_flag[i] << (10 + i));

	pps_info |= (usr_sm_present_flag << 18);
	fi->avld_pps2 = pps_info;
}

void h264_hal_set_shdr_avld1(struct vpu_fi *fi, struct slice_header *hdr)
{
	unsigned int shdr;

	shdr = hdr->first_mb_in_slice & 0x1fff;
	shdr |= ((hdr->slice_type & 0xf) << 13);
	shdr |= (hdr->fld_pic_flag << 17);
	shdr |= (hdr->bot_fld_flag << 18);
	shdr |= (hdr->direct_spatial_mv_pred_flag << 19);
	shdr |= ((hdr->num_ref_idx_l0_active_m1 & 0x1f) << 20);
	shdr |= ((hdr->num_ref_idx_l1_active_m1 & 0x1f) << 25);

	fi->avld_shdr = shdr;
}

void h264_hal_dec_start(struct vpu_fi *fi, struct dec_prm *prm)
{
	unsigned int shdr;
	unsigned int total_mbs_in_pic = 0;
	unsigned int fld_distance = 4;
	struct dec_prm *d = prm;

	prm->cur_fbi->c_addr_offset = prm->cur_fbi->dram_pic_sz;

	if (d->is_reduce_mvbuf)
		fld_distance = 2;

	fi->reduce_mvbuf	= (unsigned int)d->is_reduce_mvbuf;
	fi->cm_addr_swap = d->addr_swap_mode;
	fi->pic_w = d->pic_w;
	fi->pic_h = d->pic_h;
	fi->mp_y_addr = d->cur_fbi->y_sa >> 9;
	fi->mp_c_addr = (d->cur_fbi->y_sa +
			d->cur_fbi->c_addr_offset) >> 8;
	fi->mp_x_range = ((d->pic_w + 15) >> 4) - 1;
	fi->mp_y_range = (((d->pic_h >> (1-(d->is_frm_pic))) + 15) >> 4) - 1;
	fi->mp_mb_width = (d->fixed_max_buf) ?
			 ((MAX_H264_WIDTH + 15) >> 4) :
			 ((d->pic_w + 15) >> 4);
	fi->mp_up_addr = (d->cur_fbi->y_sa +
			 ((d->cur_fbi->dram_pic_sz * 3) >> 1)) >> 4;

	fi->mp_low_addr = d->cur_fbi->y_sa >> 4;
	fi->cma_yout_addr = d->cur_fbi->y_sa;
	fi->cma_cbcr_offset = d->cur_fbi->c_addr_offset;
	fi->cm_pic_wmb	= (d->fixed_max_buf) ?
			  ((MAX_H264_WIDTH + 15) >> 4) :
			  ((d->pic_bw + 15) >> 4);
	fi->vma_wr_addr = (d->cur_fbi->mv_sa >> 4) +
			 ((d->pic_st == BOT_FIELD) ? fld_distance : 0);

	shdr = (d->hdr->slice_qp_delta) & 0x7f;
	shdr |= ((d->hdr->disable_deblocking_filter_idc & 0x3) << 7);
	shdr |= ((d->hdr->slice_alpha_c0_offset_div2 & 0xf) << 9);
	shdr |= ((d->hdr->slice_beta_offset_div2 & 0xf) << 13);
	shdr |= ((d->nal_ref_idc & 0x3) << 17);
	shdr |= (d->is_idr_pic << 19);
	shdr |= ((d->hdr->cabac_init_idc & 0x3) << 20);

	fi->dlva_shdr2	= shdr;
	fi->entropy_flag = d->pps->entropy_coding_mode_flag;

	if (d->sps->frame_mbs_only_flag == 0 && d->hdr->fld_pic_flag == 0)
		total_mbs_in_pic = ((d->sps->pic_h_in_map_units_m1<<1) + 2)*
				     (d->sps->pic_w_in_mbs_m1 + 1);
	else
		total_mbs_in_pic = (d->sps->pic_h_in_map_units_m1 + 1)*
				     (d->sps->pic_w_in_mbs_m1 + 1);

	fi->mbs_in_pic = total_mbs_in_pic;
	fi->cm_ld_wrapper = d->ld_wrapper_wrok;
	fi->cm_pp_wrapper = d->pp_wrapper_wrok;
	fi->csim_vderr_sa2 = d->cur_fbi->y_sa;
	fi->csim_vderr_ea2 = d->cur_fbi->y_sa +
			    ((d->cur_fbi->dram_pic_sz * 3) >> 1);

	fi->csim_vderr_sa5 = d->mv_min_buf_addr;
	fi->csim_vderr_ea5 = prm->mv_max_buf_addr + prm->mv_buf_sz;
	fi->ec_en = true;
	fi->is_idr_pic = prm->is_idr_pic;

	pr_debug("<- %s() dlva_shdr2=0x%x\n", __func__, shdr);
}

void h264_hal_get_mbxy(struct dec_prm *prm, unsigned int *mbx,
		       unsigned int *mby)
{
	vdec_r_cm(&prm->hw_base, 0x28, mbx);
	vdec_r_cm(&prm->hw_base, 0x2C, mby);
}

unsigned int h264_hal_read_hw_counter(struct dec_prm *prm)
{
	unsigned int counter;

	vdec_r_top(&prm->hw_base, 0xA0, &counter);
	return counter;
}
