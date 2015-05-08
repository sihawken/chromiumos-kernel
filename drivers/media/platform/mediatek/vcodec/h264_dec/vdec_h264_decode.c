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

#include "mtk_vcodec_intr.h"
#include "mtk_vcodec_util.h"

#include "vdec_reg.h"
#include "vdec_h264_decode.h"
#include "vdec_h264_header.h"
#include "vdec_h264_hal.h"

static int alloc_prediction_buf(struct vdec_h264_inst *inst)
{
	int data_sz = 32*1024;
	struct mtk_vcodec_mem *mem = NULL;
	int ret;

	mem = &inst->pred_buf;
	mem->size = data_sz;
	ret = mtk_vcodec_mem_alloc(inst->ctx, mem);
	if (ret) {
		pr_err("failed to create predication buf\n");
		return -ENOMEM;
	}
	memset(mem->va, 0, data_sz);

	return 0;
}

static int alloc_mv_buf(struct vdec_h264_inst *inst, struct dec_prm *prm,
			bool free)
{
	int data_sz;
	int i;
	struct mtk_vcodec_mem *mem = NULL;
	int ret;

	data_sz = (4*16)*(inst->pic.alloc_w/16)*(inst->pic.alloc_h/16);
	prm->mv_buf_sz = data_sz;

	for (i = 0; i < H264_MAX_FB_NUM; i++) {
		mem = &inst->m_mvbuf[i];
		if (free)
			ret = mtk_vcodec_mem_free(inst->ctx, mem);
		mem->size = data_sz;
		ret = mtk_vcodec_mem_alloc(inst->ctx, mem);
		if (ret) {
			pr_err("failed to create mv buf\n");
			return -ENOMEM;
		}
		memset(mem->va, 0, data_sz);
	}

	return 0;
}

static int alloc_pp_buf(struct vdec_h264_inst *inst)
{
	int data_sz = 30*4096;
	struct mtk_vcodec_mem *mem = NULL;
	int ret;

	mem = &inst->pp_buf;
	mem->size = data_sz;
	ret = mtk_vcodec_mem_alloc(inst->ctx, mem);
	if (ret) {
		pr_err("failed to create pp buf\n");
		return -ENOMEM;
	}
	memset(mem->va, 0, data_sz);

	return 0;
}

static int alloc_ld_buf(struct vdec_h264_inst *inst)
{
	int data_sz = 15*4096;
	struct mtk_vcodec_mem *mem = NULL;
	int ret;

	mem = &inst->ld_buf;
	mem->size = data_sz;
	ret = mtk_vcodec_mem_alloc(inst->ctx, mem);
	if (ret) {
		pr_err("failed to create ld buf\n");
		return -ENOMEM;
	}
	memset(mem->va, 0, data_sz);

	return 0;
}

static void free_all_working_buf(struct vdec_h264_inst *inst)
{
	int i;
	struct mtk_vcodec_mem *mem = NULL;

	if (!inst)
		return;

	pr_debug("%s()->\n", __func__);

	mem = &inst->pred_buf;
	if (mem->va)
		mtk_vcodec_mem_free(inst->ctx, mem);

	for (i = 0; i < H264_MAX_FB_NUM; i++) {
		mem = &inst->m_mvbuf[i];
		if (mem->va)
			mtk_vcodec_mem_free(inst->ctx, mem);
	}

	mem = &inst->pp_buf;
	if (mem->va)
		mtk_vcodec_mem_free(inst->ctx, mem);

	mem = &inst->ld_buf;
	if (mem->va)
		mtk_vcodec_mem_free(inst->ctx, mem);
}

static int allocate_all_working_buf(struct vdec_h264_inst *inst,
				    struct dec_prm *prm)
{
	int err = 0;

	err = alloc_prediction_buf(inst);
	if (err != 0)
		goto error;

	err = alloc_mv_buf(inst, prm, false);
	if (err != 0)
		goto error;

	err = alloc_pp_buf(inst);
	if (err != 0)
		goto error;

	err = alloc_ld_buf(inst);
	if (err != 0)
		goto error;

	return 0;

error:
	free_all_working_buf(inst);
	return err;
}

static int put_fb_to_free(struct vdec_h264_inst *inst, struct vdec_fb *fb)
{
	int i;

	if (!inst || !fb)
		return -EINVAL;

	pr_debug("[FB] put fb into free_list @(0x%lx, 0x%lx)\n",
		 fb->base.va, fb->base.pa);

	for (i = 0; i < H264_MAX_FB_NUM; i++) {
		if (NULL == inst->fb_list_free[i].fb) {
			inst->fb_list_free[i].fb = fb;
			inst->fb_list_free[i].buf_status = FB_STATUS_FREE;
			break;
		}
	}

	if (i >= H264_MAX_FB_NUM) {
		pr_err("[FB] can not find free node to set fb\n");
		return -EBUSY;
	}

	return 0;
}

int get_fb_from_free(struct vdec_h264_inst *inst, struct vdec_fb **pp_fb)
{
	int i;

	if (!inst || !pp_fb)
		return -EINVAL;

	for (i = 0; i < H264_MAX_FB_NUM; i++) {
		if (NULL != inst->fb_list_free[i].fb) {
			*pp_fb = inst->fb_list_free[i].fb;
			inst->fb_list_free[i].buf_status = FB_STATUS_NULL;
			inst->fb_list_free[i].fb = NULL;
			break;
		}
	}

	if (i >= H264_MAX_FB_NUM) {
		pr_debug("[FB] there is no free fb on the list\n");
		return -EBUSY;
	}

	pr_debug("[FB] get fb from free list @ (0x%lx)\n",
		 (*pp_fb)->base.va);

	return 0;
}

static int put_fb_to_disp(struct vdec_h264_inst *inst, struct vdec_fb *fb,
			  int poc)
{
	int i;

	if (!inst || !fb)
		return -EINVAL;

	pr_debug("[FB] put fb into disp_list @(0x%lx, 0x%lx)\n",
		 fb->base.va, fb->base.pa);

	for (i = 0; i < H264_MAX_FB_NUM; i++) {
		if (NULL == inst->fb_list_disp[i].fb) {
			inst->fb_list_disp[i].fb = fb;
			inst->fb_list_disp[i].buf_status = FB_STATUS_DISPLAY;
			inst->fb_list_disp[i].poc = poc;
			break;
		}
	}

	if (i >= H264_MAX_FB_NUM) {
		pr_err("[FB} can not find free node to set fb\n");
		return -EBUSY;
	}

	return 0;
}

static int get_fb_from_disp(struct vdec_h264_inst *inst, struct vdec_fb **pp_fb)
{
	int i;
	int min_idx = H264_MAX_FB_NUM;
	int min_poc = 0x7FFFFFFF;

	if (!inst || !pp_fb)
		return -EINVAL;

	for (i = 0; i < H264_MAX_FB_NUM; i++) {
		if (NULL != inst->fb_list_disp[i].fb &&
		    min_poc > inst->fb_list_disp[i].poc) {
			min_idx = i;
			min_poc = inst->fb_list_disp[i].poc;
		}
	}

	if (min_idx == H264_MAX_FB_NUM) {
		*pp_fb = NULL;
		pr_debug("[FB] there is no display fb on the list\n");
		return -EBUSY;
	}

	*pp_fb = inst->fb_list_disp[min_idx].fb;
	inst->fb_list_disp[min_idx].buf_status = FB_STATUS_NULL;
	inst->fb_list_disp[min_idx].fb = NULL;
	pr_debug("[FB] get fb from disp_list %p (POC %d,0x%lx)\n",
		 *pp_fb, inst->fb_list_disp[min_idx].poc,
		 (*pp_fb)->base.va);

	return 0;
}

static int init_fbinfo(struct fbuf_info *fbi)
{
	if (!fbi)
		return -EINVAL;

	fbi->non_existing = false;
	fbi->status = DPB_ST_EMPTY;
	fbi->fbm_fb_id = VDEC_FB_ID_UNKNOWN;

	fbi->b_ref_type = NREF_PIC;
	fbi->ref_type = NREF_PIC;
	fbi->t_ref_type = NREF_PIC;

	fbi->frame_num = H264_FRM_NUM_UNKNOWN;
	fbi->frame_num_wrap = H264_MAX_PIC_NUM;
	fbi->pic_num = H264_MAX_PIC_NUM;
	fbi->t_pic_num = H264_MAX_PIC_NUM;
	fbi->b_pic_num = H264_MAX_PIC_NUM;
	fbi->lt_frame_idx = H264_FRM_IDX_UNKNOWN;
	fbi->t_lt_frame_idx = H264_FRM_IDX_UNKNOWN;
	fbi->b_lt_frame_idx = H264_FRM_IDX_UNKNOWN;
	fbi->lt_pic_num = H264_MAX_PIC_NUM;
	fbi->t_lt_pic_num = H264_MAX_PIC_NUM;
	fbi->b_lt_pic_num = H264_MAX_PIC_NUM;

	fbi->fbuf_status = NO_PIC;
	fbi->t_para = 0;
	fbi->b_para = 0;

	fbi->poc = H264_MAX_POC;
	fbi->t_poc = H264_MAX_POC;
	fbi->b_poc = H264_MAX_POC;

	return 0;
}

static int set_cur_fb_idx(struct vdec_h264_inst *inst, struct dec_prm *prm,
			  unsigned int idx)
{
	if (!inst || !prm)
		return -EINVAL;

	prm->cur_fbi = NULL;

	if (idx <= inst->dpb_sz) {
		prm->cur_fbi = &inst->fbi[idx];
	} else {
		pr_err("over the frame buffer info range %s\n", __func__);
		return -EINVAL;
	}

	return 0;
}

static int set_cur_poc(struct vdec_h264_inst *inst, struct dec_prm *prm)
{
	struct slice_header *hdr;
	struct sps_data *sps;
	int poc_msb;
	int poc_lsb;
	int max_po_cnt_lsb;
	int ofst = 0;
	int abs_frm_num = 0;
	int cycle_cnt;
	int cycle;
	int expect_po_cnt = 0;
	int expect_cycle;
	int i;

	if (!inst || !prm)
		return -EINVAL;

	hdr = prm->hdr;
	sps = prm->sps;

	pr_debug("%s()-> %d\n", __func__, sps->pic_order_cnt_type);

	if (!hdr || !sps)
		return -EINVAL;

	max_po_cnt_lsb = 1 << (sps->log2_max_po_cnt_lsb_m4 + 4);

	switch (sps->pic_order_cnt_type) {
	case 0:
		if (IS_IDR_PIC(prm->nal_type)) {
			poc_msb = 0;
			poc_lsb = 0;
		} else {
			if (prm->last.mmco5) {
				if (prm->last.pic_st != BOT_FIELD) {
					poc_msb = 0;
					poc_lsb = prm->last.ref_t_poc;
				} else {
					poc_msb = 0;
					poc_lsb = 0;
				}
			} else {
				poc_msb = prm->last.ref_poc_msb;
				poc_lsb = prm->last.ref_poc_lsb;
			}
		}

		if (hdr->pic_order_cnt_lsb < poc_lsb &&
		    ((poc_lsb - hdr->pic_order_cnt_lsb) >=
		     (max_po_cnt_lsb >> 1)))
			hdr->pic_order_cnt_msb = poc_msb + max_po_cnt_lsb;
		else if ((hdr->pic_order_cnt_lsb >  poc_lsb) &&
			 ((hdr->pic_order_cnt_lsb - poc_lsb) >
			 (max_po_cnt_lsb >> 1)))
			hdr->pic_order_cnt_msb = poc_msb - max_po_cnt_lsb;
		else
			hdr->pic_order_cnt_msb = poc_msb;

		if (!hdr->fld_pic_flag || !hdr->bot_fld_flag)
			prm->cur_fbi->t_poc = hdr->pic_order_cnt_msb +
					      hdr->pic_order_cnt_lsb;

		if (!hdr->fld_pic_flag)
			prm->cur_fbi->b_poc = prm->cur_fbi->t_poc +
					      hdr->delta_po_cnt_bot;
		else if (hdr->bot_fld_flag)
			prm->cur_fbi->b_poc = hdr->pic_order_cnt_msb +
					      hdr->pic_order_cnt_lsb;

		break;
	case 1:
		if (prm->last.mmco5)
			ofst = 0;
		else
			ofst = prm->last.frame_num_offset;

		if (IS_IDR_PIC(prm->nal_type))
			prm->frm_num_offset = 0;
		else if (prm->last.frame_num > hdr->frame_num)
			prm->frm_num_offset = ofst + (int)sps->max_frame_num;
		else
			prm->frm_num_offset = ofst;

		if (sps->num_ref_frms_in_po_cnt_cycle != 0)
			abs_frm_num = prm->frm_num_offset +
				      (int)hdr->frame_num;
		else
			abs_frm_num = 0;

		if ((!IS_REF_PIC(prm->nal_ref_idc)) && abs_frm_num > 0)
			abs_frm_num--;

		cycle = 0;
		cycle_cnt = 0;
		if (abs_frm_num > 0) {
			cycle_cnt = (abs_frm_num - 1) /
				    sps->num_ref_frms_in_po_cnt_cycle;
			cycle = (abs_frm_num - 1) %
				sps->num_ref_frms_in_po_cnt_cycle;
		}

		expect_cycle = 0;
		for (i = 0; i < sps->num_ref_frms_in_po_cnt_cycle; i++)
			expect_cycle += sps->offset_for_ref_frame[i];

		if (abs_frm_num > 0) {
			expect_po_cnt = (int)cycle_cnt *
					expect_cycle;
			for (i = 0; i <= cycle; i++)
				expect_po_cnt += sps->offset_for_ref_frame[i];
		} else {
			expect_po_cnt = 0;
		}

		if (!IS_REF_PIC(prm->nal_ref_idc))
			expect_po_cnt += sps->offset_for_non_ref_pic;

		if (!hdr->fld_pic_flag) {
			prm->cur_fbi->t_poc = expect_po_cnt +
					      hdr->delta_po_cnt[0];
			prm->cur_fbi->b_poc = prm->cur_fbi->t_poc +
					      sps->ofst_for_top_to_bottom_fld +
					      hdr->delta_po_cnt[1];
		} else if (!hdr->bot_fld_flag) {
			prm->cur_fbi->t_poc = expect_po_cnt +
					      hdr->delta_po_cnt[0];
		} else {
			prm->cur_fbi->b_poc = expect_po_cnt +
					      sps->ofst_for_top_to_bottom_fld +
					      hdr->delta_po_cnt[0];
		}
		break;
	case 2:
		if (prm->last.mmco5)
			ofst = 0;
		else
			ofst = prm->last.frame_num_offset;

		if (IS_IDR_PIC(prm->nal_type))
			prm->frm_num_offset = 0;
		else if (prm->last.frame_num > hdr->frame_num)
			prm->frm_num_offset = ofst + (int)sps->max_frame_num;
		else
			prm->frm_num_offset = ofst;

		if (IS_IDR_PIC(prm->nal_type))
			abs_frm_num = 0;
		else if (!IS_REF_PIC(prm->nal_ref_idc))
			abs_frm_num = ((prm->frm_num_offset + hdr->frame_num)
				       << 1) - 1;
		else
			abs_frm_num = ((prm->frm_num_offset + hdr->frame_num)
				       << 1);

		if (!hdr->fld_pic_flag) {
			prm->cur_fbi->t_poc = abs_frm_num;
			prm->cur_fbi->b_poc = abs_frm_num;
		} else if (!hdr->bot_fld_flag) {
			prm->cur_fbi->t_poc = abs_frm_num;
		} else {
			prm->cur_fbi->b_poc = abs_frm_num;
		}
		break;
	default:
		pr_err("invalid type of POC %d %s\n",
		       sps->pic_order_cnt_type, __func__);
		break;
	}

	prm->cur_fbi->poc = (prm->cur_fbi->t_poc < prm->cur_fbi->b_poc) ?
			    prm->cur_fbi->t_poc : prm->cur_fbi->b_poc;

	pr_debug("[Info] >> POC %d (%d %d)\n", prm->cur_fbi->poc,
		 prm->cur_fbi->t_poc, prm->cur_fbi->b_poc);

	pr_debug("sps->num_ref_frms_in_po_cnt_cycle %d\n",
		 sps->num_ref_frms_in_po_cnt_cycle);

	pr_debug("ofst %d abs_frm_num %d\n", ofst, prm->frm_num_offset);
	pr_debug("expect_po_cnt %d t_poc %d\n", expect_po_cnt,
		 prm->cur_fbi->t_poc);
	pr_debug("ofst for t_to_b %d POC %d\n",
		 sps->ofst_for_top_to_bottom_fld, prm->cur_fbi->poc);

	return 0;
}

static int handle_sliding_window(struct vdec_h264_inst *inst,
				 struct dec_prm *prm)
{
	struct fbuf_info *cur_fbi;
	struct slice_header *hdr;
	struct sps_data *sps;
	struct fbuf_info *fbi, *fbi2;
	struct vdec_fb *fb;
	int i;
	int min_frm_num_wrap;
	int n;
	unsigned int st_num;
	unsigned int lt_num;
	unsigned int min_fb_idx = 0;
	unsigned int idx;

	if (!prm || !inst)
		return -EINVAL;

	pr_debug("%s()->\n", __func__);

	if (!prm->cur_fbi)
		return -EINVAL;

	cur_fbi = prm->cur_fbi;
	hdr = prm->hdr;
	sps = prm->sps;

	if (!hdr || !sps)
		return -EINVAL;

	/* If the curr pic is the 2nd field, follow the 1st field's ref info */
	if ((cur_fbi->fbuf_status == FRAME) &&	IS_BOT_FLD(prm->pic_st) &&
	    IS_S_REF(cur_fbi->t_ref_type)) {
		cur_fbi->b_ref_type = SREF_PIC;
	} else if ((cur_fbi->fbuf_status == FRAME) && IS_TOP_FLD(prm->pic_st) &&
						IS_S_REF(cur_fbi->b_ref_type)) {
		cur_fbi->t_ref_type = SREF_PIC;
	} else {
		i = 0;
		min_frm_num_wrap = 0xfffffff;
		st_num = 0;
		lt_num = 0;

		/* Remove 1 SREF pic for a new ref pic */
		for (i = 0; i < prm->max_fb_num; i++) {
			fbi = &inst->fbi[i];
			if (IS_S_REF(fbi->t_ref_type) ||
			    IS_S_REF(fbi->b_ref_type)) {
				n = (fbi->frame_num > cur_fbi->frame_num) ?
					 (fbi->frame_num - sps->max_frame_num)
					 : fbi->frame_num;
				if (min_frm_num_wrap > n) {
					min_frm_num_wrap = n;
					min_fb_idx = i;
				}
				st_num++;
			}
			if (IS_L_REF(fbi->t_ref_type) ||
			    IS_L_REF(fbi->b_ref_type))
				lt_num++;
		}
		pr_debug("st_num %d , lt_num %d, num_ref_frames %d\n",
			 st_num, lt_num, sps->num_ref_frames);

		/*
		 * Since current pic should be ref pic, the condition should be
		 * modified as "larger" only
		 * but the current one not set as ref pic at this time,
		 */

		if ((st_num + lt_num) < ((sps->num_ref_frames > 0) ?
						sps->num_ref_frames : 1))
			return 0;

		fbi = &inst->fbi[min_fb_idx];
		pr_debug("FB[%d] set to NREF_PIC POC %2d\n",
			 min_fb_idx, fbi->poc);

		if (fbi->status != DPB_ST_OUTPUTTED) {
			fb = inst->fb_list[min_fb_idx].fb;
			put_fb_to_disp(inst, fb, fbi->poc);
			fbi->status = DPB_ST_OUTPUTTED;
			for (idx = 0; idx <= inst->dpb_sz; idx++) {
				fbi2 = &inst->fbi[idx];
				if (fbi->poc > fbi2->poc &&
				    fbi2->status != DPB_ST_OUTPUTTED) {
					fb = inst->fb_list[idx].fb;
					put_fb_to_disp(inst, fb, fbi2->poc);
					fbi2->status = DPB_ST_OUTPUTTED;
				}
			}
		}
		/* Remove the smallet FrameNumWrap item */
		fbi->ref_type = NREF_PIC;
		fbi->t_ref_type = NREF_PIC;
		fbi->b_ref_type = NREF_PIC;
	}

	return 0;
}

static bool is_non_ref_fb(struct fbuf_info *fbi)
{
	if (fbi->ref_type == NREF_PIC &&
	    fbi->t_ref_type == NREF_PIC &&
	    fbi->b_ref_type == NREF_PIC)
		return true;
	else
		return false;
}

static int clr_pic_ref(struct vdec_h264_inst *inst, unsigned char pic_st,
		       unsigned int idx)
{
	struct fbuf_info *fbi = NULL;

	if (!inst || idx >= H264_MAX_FB_NUM)
		return -EINVAL;

	fbi = &inst->fbi[idx];
	pr_debug("%s() Clr %d ref value (POC %d, %d ,%d, %d)\n",
		 __func__, pic_st, fbi->poc, fbi->t_ref_type,
		 fbi->b_ref_type, fbi->ref_type);

	if (pic_st & TOP_FIELD)
		fbi->t_ref_type = NREF_PIC;

	if (pic_st & BOT_FIELD)
		fbi->b_ref_type = NREF_PIC;

	fbi->ref_type = NREF_PIC;

	if (fbi->status == DPB_ST_READY)
		fbi->status = DPB_ST_EMPTY;

	return 0;
}

static int flush_buf_ref_info(struct vdec_h264_inst *inst, struct dec_prm *prm ,
			      bool free_flag)
{
	unsigned int i = 0;
	struct fbuf_info *fbi = NULL;

	if (!inst || !prm)
		return -EINVAL;

	pr_debug("%s()->\n", __func__);

	prm->max_lt_frame_idx = H264_FRM_IDX_UNKNOWN;

	for (i = 0; i < H264_MAX_FB_NUM; i++) {
		fbi = &inst->fbi[i];
		fbi->non_existing = false;
		if (free_flag) {
			fbi->ref_type = NREF_PIC;
			fbi->t_ref_type = NREF_PIC;
			fbi->b_ref_type = NREF_PIC;
			fbi->lt_frame_idx = 0xFFFFFFFF;
			fbi->t_lt_frame_idx = 0xFFFFFFFF;
			fbi->b_lt_frame_idx = 0xFFFFFFFF;
		} else {
			clr_pic_ref(inst, FRAME, i);
			fbi->lt_frame_idx = H264_FRM_IDX_UNKNOWN;
			fbi->t_lt_frame_idx = H264_FRM_IDX_UNKNOWN;
			fbi->b_lt_frame_idx = H264_FRM_IDX_UNKNOWN;
		}
	}

	for (i = 0; i < H264_MAX_REF_PIC_LIST_NUM; i++)
		inst->m_rl[i].ref_pic_cnt = 0;

	return 0;
}

static int allocate_fb(struct vdec_h264_inst *inst, struct dec_prm *prm)
{
	int i;
	unsigned int find_fb_idx = 0xFF;
	int min_poc;
	unsigned int min_poc_fb_idx = 0;
	struct vdec_fb *fb = NULL;
	struct fbuf_info *fbi = NULL;
	bool not_output = false;
	int err;

	if (!inst || !prm)
		return -EINVAL;

	find_fb_idx = 0xFF;
	min_poc = 0x7fffffff;

	for (i = 0; i <= inst->dpb_sz; i++) {
		fbi = &inst->fbi[i];
		if (fbi->status == DPB_ST_EMPTY) {
			pr_debug("found empty FB buf info [%d]\n", i);
			find_fb_idx = i;
			break;
		}
	}

	if (0xFF == find_fb_idx) {
		fbi = &inst->fbi[min_poc_fb_idx];
		pr_debug("there is no FB Info %s (%d, %d)\n",
			 __func__, min_poc_fb_idx,
			 inst->fbi[min_poc_fb_idx].poc);

		if (not_output) {
			for (i = 0; i <= inst->dpb_sz; i++) {
				fbi = &inst->fbi[i];
				fb = inst->fb_list[i].fb;
				if (min_poc > fbi->poc &&
				    fbi->status != DPB_ST_OUTPUTTED) {
					put_fb_to_disp(inst, fb, fbi->poc);
					fbi->status = DPB_ST_OUTPUTTED;
				}
			}
		}

		find_fb_idx = min_poc_fb_idx;
		fbi = &inst->fbi[min_poc_fb_idx];
		fb = inst->fb_list[min_poc_fb_idx].fb;
		if (fb) {
			if (fbi->status != DPB_ST_OUTPUTTED)
				put_fb_to_disp(inst, fb, fbi->poc);
			put_fb_to_free(inst, fb);
			pr_debug("try to free FB %d, 0x%lx 0x%lx\n",
				 min_poc_fb_idx,
				 inst->fb_list[min_poc_fb_idx].fb->base.va,
				 inst->fb_list[min_poc_fb_idx].fb->base.pa);
		} else {
			pr_err("buf is null\n");
		}
		inst->fb_list[min_poc_fb_idx].buf_status = FB_STATUS_FREE;
		inst->fb_list[min_poc_fb_idx].fb = NULL;
	}

	init_fbinfo(&inst->fbi[find_fb_idx]);
	prm->dec_fb_idx = find_fb_idx;
	err = set_cur_fb_idx(inst, prm, find_fb_idx);
	if (err != 0) {
		pr_err("failed to set frame buf info %s\n", __func__);
		return err;
	}

	return 0;
}

static int fill_frame_num_gap(struct vdec_h264_inst *inst, struct dec_prm *prm)
{
	unsigned int frm_num;
	unsigned int unused_st_frm_num;

	if (!inst || !prm)
		return -EINVAL;

	unused_st_frm_num = (prm->last.frame_num + 1) % prm->sps->max_frame_num;
	frm_num = prm->hdr->frame_num;

	if ((prm->hdr->frame_num != prm->last.frame_num) &&
	    (frm_num != unused_st_frm_num)) {
		pr_debug("fill frame num gap works (%d %d) !\n",
			 frm_num, unused_st_frm_num);
		while (frm_num != unused_st_frm_num) {
			allocate_fb(inst, prm);
			if (prm->cur_fbi == NULL) {
				pr_err("current FB is NULL %s\n", __func__);
				return -EINVAL;
			}
			prm->cur_fbi->status = DPB_ST_READY;
			prm->cur_fbi->fbuf_status = FRAME;
			prm->cur_fbi->pic_num = unused_st_frm_num;
			prm->cur_fbi->frame_num = unused_st_frm_num;
			prm->cur_fbi->non_existing = true;
			prm->hdr->adapt_ref_pic_mm_flag = 0;

			if (prm->sps->pic_order_cnt_type == 0) {
				prm->cur_fbi->poc = prm->last.poc;
				prm->cur_fbi->t_poc = prm->last.t_poc;
				prm->cur_fbi->b_poc = prm->last.b_poc;
			} else {
				set_cur_poc(inst, prm);
			}

			handle_sliding_window(inst, prm);
			prm->cur_fbi->ref_type = SREF_PIC;
			prm->cur_fbi->t_ref_type = SREF_PIC;
			prm->cur_fbi->b_ref_type = SREF_PIC;
			prm->last.frame_num = unused_st_frm_num;
			unused_st_frm_num = (unused_st_frm_num + 1) %
							prm->sps->max_frame_num;
		}
	}

	return 0;
}

static int prepare_fbi(struct vdec_h264_inst *inst, struct dec_prm *prm)
{
	struct slice_header *hdr = NULL;
	struct sps_data *sps = NULL;
	struct fbuf_info *fbi = NULL;
	struct pic_info *pic = NULL;
	int err;

	if (!inst || !prm)
		return -EINVAL;

	pic = &inst->pic;
	hdr = prm->hdr;
	sps = prm->sps;

	if (!pic || !hdr || !sps)
		return -EINVAL;

	pr_debug("%s()->\n", __func__);

	if (IS_IDR_PIC(prm->nal_type))
		prm->last.frame_num = 0xffffffff;

	if (sps->gaps_in_frame_num_value_allowed_flag) {
		err = fill_frame_num_gap(inst, prm);
		if (err != 0)
			return err;
	}

	pr_debug("cur field %d\n", prm->curr_fld);
	if (prm->curr_fld == 0) {
		if (NULL == inst->cur_fb) {
			pr_err("there is no frame buffer %s\n", __func__);
			return -EBUSY;
		}
	}
	allocate_fb(inst, prm);

	if (prm->cur_fbi != NULL) {
		fbi = prm->cur_fbi;
		fbi->fbuf_status |= prm->pic_st;

		if (prm->pic_st & TOP_FIELD)
			fbi->t_para = ((IS_FRM_PIC(prm->pic_st) ? 0 : 1) << 19)
					+ ((IS_FRM_PIC(prm->pic_st) &&
					sps->mb_adapt_frame_fld_flag) << 18);

		if (prm->pic_st & BOT_FIELD)
			fbi->b_para = ((IS_FRM_PIC(prm->pic_st) ? 0 : 1) << 19)
					+ ((IS_FRM_PIC(prm->pic_st) &&
					sps->mb_adapt_frame_fld_flag) << 18);

		fbi->pic_st = prm->pic_st;
		pr_debug("idx =%d pic_st=%d\n", fbi->idx, fbi->pic_st);
	} else {
		pr_err("current FB is NULL %s\n", __func__);
		return -EBUSY;
	}

	return 0;
}

bool chk_ref_info(struct vdec_h264_inst *inst, struct dec_prm *prm,
		  unsigned int fbuf_idx, unsigned int ref_type)
{
	struct fbuf_info *fbi = NULL;

	if (!inst || !prm)
		return false;

	if (fbuf_idx >= H264_MAX_FB_NUM) {
		pr_err("exceed fb info arrary size %s\n", __func__);
		return false;
	}

	fbi = &inst->fbi[fbuf_idx];

	if (IS_FRM_PIC(prm->pic_st)) {
		/* According to spec 8.2.4.2.1 */
		/* NOTE: A non-pared reference fiedl is not used for inter
		   prediction for decoding a frame. */
		if ((fbi->t_ref_type == ref_type) &&
		    (fbi->b_ref_type == ref_type))
			return true;
		else
			return false;
	} else {
		if ((fbi->t_ref_type == ref_type) ||
		    (fbi->b_ref_type == ref_type))
			return true;
		else
			return false;
	}
}

static int insert_ref_pl(struct vdec_h264_inst *inst,
			 unsigned int ref_pl_idx, int cur_poc,
			 unsigned int ref_pl_info)
{
	struct ref_pic_list *ref_pl;
	int j;
	unsigned char ref_type;
	unsigned char list_type;
	unsigned char fb_idx;
	int comp0 = 0;
	int comp1 = 0;
	unsigned int tmp;
	bool swap;
	unsigned int cur, nxt;
	bool is_frm;

	if (!inst)
		return -EINVAL;

	is_frm = IS_FRM_PIC(inst->prm->pic_st);

	if (ref_pl_idx > H264_MAX_REF_LIST_NUM) {
		pr_err("exceed max ref list num %d : %d, %s\n",
		       ref_pl_idx, H264_MAX_REF_LIST_NUM, __func__);
		return -EINVAL;
	}

	ref_pl = &inst->m_rl[ref_pl_idx];
	pr_debug("insert_ref_pl Idx [%d], POC [%d], ref_pl_info [0x%x]\n",
		 ref_pl->ref_pic_cnt, cur_poc, ref_pl_info);

	ref_type = ref_pl_info & 0xf;
	list_type = (ref_pl_info >> 8) & 0xf;
	fb_idx = (ref_pl_info >> 16) & 0xff;

	if (ref_type == SREF_PIC) {
		ref_pl->fbuf_idx[ref_pl->ref_pic_cnt] = fb_idx;
		for (j = ref_pl->ref_pic_cnt - 1; j >= 0; j--) {
			swap = false;
			cur = ref_pl->fbuf_idx[j];
			nxt = ref_pl->fbuf_idx[j+1];
			if (list_type == H264_P_SREF_TFLD) {
				if (inst->fbi[nxt].t_pic_num >
				    inst->fbi[cur].t_pic_num)
					swap = true;
			} else if (list_type == H264_P_SREF_BFLD) {
				if (inst->fbi[nxt].b_pic_num >
				    inst->fbi[cur].b_pic_num)
					swap = true;
			} else if (list_type == H264_B0_SREF_TFLD ||
				   list_type == H264_B0_SREF_BFLD) {
				comp0 = (list_type == 2) ?
					 inst->fbi[cur].t_poc :
					 inst->fbi[cur].b_poc;
				comp1 = (list_type == 2) ?
					 inst->fbi[nxt].t_poc :
					 inst->fbi[nxt].b_poc;
				if ((is_frm ?
				    ((comp0 < cur_poc &&
				      comp1 < cur_poc &&
				      comp1 > comp0) ||
				     (comp0 >= cur_poc && comp1 < comp0) ||
				     (comp0 >= cur_poc && comp1 < cur_poc))
				    :
				    ((comp0 <= cur_poc &&
				      comp1 <= cur_poc &&
				      comp1 > comp0) ||
				     (comp0 > cur_poc && comp1 < comp0) ||
				     (comp0 > cur_poc && comp1 <= cur_poc))))
					swap = true;
			} else if ((list_type == H264_B1_SREF_TFLD) ||
				   (list_type == H264_B1_SREF_BFLD)) {
				comp0 = (list_type == 4) ?
					 inst->fbi[cur].t_poc :
					 inst->fbi[cur].b_poc;
				comp1 = (list_type == 4) ?
					 inst->fbi[nxt].t_poc :
					 inst->fbi[nxt].b_poc;
				if (((comp0 <= cur_poc) &&
				     (comp1 > comp0)) ||
				    ((comp0 > cur_poc) &&
				     (comp1 > cur_poc) &&
				     (comp1 < comp0)) ||
				    ((comp0 <= cur_poc) &&
				     (comp1 > cur_poc)))
					swap = true;
			}
			if (swap) {
				tmp = ref_pl->fbuf_idx[j+1];
				ref_pl->fbuf_idx[j+1] = ref_pl->fbuf_idx[j];
				ref_pl->fbuf_idx[j] = tmp;
			}
		}
		ref_pl->ref_pic_cnt++;
	} else if (ref_type == LREF_PIC) {
		ref_pl->fbuf_idx[ref_pl->ref_pic_cnt] = fb_idx;
		for (j = (int)(ref_pl->ref_pic_cnt - 1); j >= 0; j--) {
			cur = ref_pl->fbuf_idx[j];
			nxt = ref_pl->fbuf_idx[j+1];

			if (list_type == H264_P_LREF_TFLD) {
				comp0 = inst->fbi[cur].t_lt_pic_num;
				comp1 = inst->fbi[nxt].t_lt_pic_num;
			} else if (list_type == H264_P_LREF_BFLD) {
				comp0 = inst->fbi[cur].b_lt_pic_num;
				comp1 = inst->fbi[nxt].b_lt_pic_num;
			} else if (list_type == H264_B_LREF_TFLD) {
				comp0 = inst->fbi[cur].t_lt_frame_idx;
				comp1 = inst->fbi[nxt].t_lt_frame_idx;
			} else if (list_type == H264_B_LREF_BFLD) {
				comp0 = inst->fbi[cur].b_lt_frame_idx;
				comp1 = inst->fbi[nxt].b_lt_frame_idx;
			}
			if (comp1 < comp0) {
				tmp = ref_pl->fbuf_idx[j+1];
				ref_pl->fbuf_idx[j+1] = ref_pl->fbuf_idx[j];
				ref_pl->fbuf_idx[j] = tmp;
			}
		}
		ref_pl->ref_pic_cnt++;
	}

	return 0;
}

static void set_ref_p(struct p_ref_prm *ref_p, struct fbuf_info *fbi,
		      unsigned int idx, unsigned int fb_info)
{
	if (!ref_p || !fbi)
		return;

	ref_p->b_lt_pic_num = fbi->b_lt_pic_num;
	ref_p->b_pic_num = fbi->b_pic_num;
	ref_p->b_poc = fbi->b_poc;
	ref_p->pic_num = fbi->pic_num;
	ref_p->lt_pic_num = fbi->lt_pic_num;
	ref_p->t_lt_pic_num = fbi->t_lt_pic_num;
	ref_p->t_pic_num = fbi->t_pic_num;
	ref_p->t_poc = fbi->t_poc;
	ref_p->b_para = fbi->b_para;
	ref_p->fb_y_sa = fbi->y_sa;
	ref_p->fb_c_addr_offset = fbi->c_addr_offset;
	ref_p->fb_mv_sa = fbi->mv_sa;
	ref_p->t_para = fbi->t_para;
	ref_p->pic_st = fbi->pic_st;
	ref_p->list_idx = idx;
	ref_p->fbi = fb_info;
}

static int setup_pref_pl(struct vdec_h264_inst *inst, struct dec_prm *prm,
			 unsigned int *ref_idx, unsigned int idx_t,
			 unsigned int idx_b)
{
	unsigned int i;
	unsigned int total_fb;
	unsigned int fb_info;
	unsigned int tmp;
	struct p_ref_prm *ref_p;
	struct slice_header *hdr;
	struct sps_data *sps;
	struct fbuf_info *fbi;
	struct vpu_fi *fi;

	if (!inst || !prm)
		return -EINVAL;

	tmp = *ref_idx;
	pr_debug("setup_pref_pl Ref Idx [%d], idx_t [%d], idx_b [%d]\n",
		 tmp, idx_t, idx_b);

	ref_p = &inst->p_ref;
	hdr = prm->hdr;
	sps = prm->sps;
	fi = inst->vpu.fi;

	if (!hdr || !sps)
		return -EINVAL;

	total_fb = (inst->m_rl[idx_t].ref_pic_cnt >=
		    inst->m_rl[idx_b].ref_pic_cnt) ?
		   inst->m_rl[idx_t].ref_pic_cnt :
		   inst->m_rl[idx_b].ref_pic_cnt;

	if (total_fb >= H264_MAX_PL_NUM) {
		pr_err("%s() total_fb %d excced at %d", __func__,
		       total_fb, H264_MAX_PL_NUM);
		return -EINVAL;
	}

	if (prm->pic_st == FRAME)
		idx_t = (inst->m_rl[idx_t].ref_pic_cnt >=
			 inst->m_rl[idx_b].ref_pic_cnt) ?
			idx_t : idx_b;

	for (i = 0; i < total_fb; i++) {
		if (prm->pic_st == FRAME) {
			ref_p->fb_idx = inst->m_rl[idx_t].fbuf_idx[i];
			if (ref_p->fb_idx >= H264_MAX_FB_NUM) {
				pr_err("invalid fb_idx=%d, i=%d",
				       ref_p->fb_idx, i);
				return -EINVAL;
			}
			fb_info = FRAME + (i << 8) + (tmp << 16);
			fbi = &inst->fbi[ref_p->fb_idx];
			set_ref_p(ref_p, fbi, idx_t, fb_info);
			h264_hal_set_prl_reg(fi, ref_p);
			tmp++;

		} else if (prm->pic_st == TOP_FIELD) {
			if (i < inst->m_rl[idx_t].ref_pic_cnt) {
				ref_p->fb_idx = inst->m_rl[idx_t].fbuf_idx[i];
				if (ref_p->fb_idx >= H264_MAX_FB_NUM) {
					pr_err("invalid fb_idx=%d, i=%d",
					       ref_p->fb_idx, i);
					return -EINVAL;
				}
				fb_info = TOP_FIELD + (i << 8) + (tmp << 16);
				fbi = &inst->fbi[ref_p->fb_idx];
				set_ref_p(ref_p, fbi, idx_t, fb_info);
				h264_hal_set_prl_reg(fi, ref_p);
				tmp++;
			}
			if (i < inst->m_rl[idx_b].ref_pic_cnt) {
				ref_p->fb_idx = inst->m_rl[idx_b].fbuf_idx[i];
				if (ref_p->fb_idx >= H264_MAX_FB_NUM) {
					pr_err("invalid fb_idx=%d, i=%d",
					       ref_p->fb_idx, i);
					return -EINVAL;
				}
				fb_info = BOT_FIELD + (i << 8) + (tmp << 16);
				fbi = &inst->fbi[ref_p->fb_idx];
				set_ref_p(ref_p, fbi, idx_b, fb_info);
				h264_hal_set_prl_reg(fi, ref_p);
				tmp++;
			}
		} else if (prm->pic_st == BOT_FIELD) {
			if (i < inst->m_rl[idx_b].ref_pic_cnt) {
				ref_p->fb_idx = inst->m_rl[idx_b].fbuf_idx[i];
				if (ref_p->fb_idx >= H264_MAX_FB_NUM) {
					pr_err("invalid fb_idx=%d, i=%d",
					       ref_p->fb_idx, i);
					return -EINVAL;
				}
				fb_info = BOT_FIELD + (i << 8) + (tmp << 16);
				fbi = &inst->fbi[ref_p->fb_idx];
				set_ref_p(ref_p, fbi, idx_b, fb_info);
				h264_hal_set_prl_reg(fi, ref_p);
				tmp++;
			}
			if (i < inst->m_rl[idx_t].ref_pic_cnt) {
				ref_p->fb_idx = inst->m_rl[idx_t].fbuf_idx[i];
				if (ref_p->fb_idx >= H264_MAX_FB_NUM) {
					pr_err("invalid fb_idx=%d, i=%d",
					       ref_p->fb_idx, i);
					return -EINVAL;
				}
				fb_info = TOP_FIELD + (i << 8) + (tmp << 16);
				fbi = &inst->fbi[ref_p->fb_idx];
				set_ref_p(ref_p, fbi, idx_t, fb_info);
				h264_hal_set_prl_reg(fi, ref_p);
				tmp++;
			}
		}
	}

	if (tmp < (hdr->num_ref_idx_l0_active_m1 + 1))
		pr_debug("ref_idx(%d)<num_ref_idx_l0_minus1+1 (%d)(%d)(%d)\n",
			 tmp, hdr->num_ref_idx_l0_active_m1 + 1,
			 total_fb, prm->pic_st);

	*ref_idx = tmp;

	return 0;
}

static void set_ref_b(struct b_ref_prm *ref_b, struct fbuf_info *fbi,
		      unsigned int idx, unsigned int fb_info)
{
	if (!ref_b || !fbi)
		return;

	ref_b->b_lt_pic_num = fbi->b_lt_pic_num;
	ref_b->b_pic_num = fbi->b_pic_num;
	ref_b->b_poc = fbi->b_poc;
	ref_b->pic_num = fbi->pic_num;
	ref_b->lt_pic_num = fbi->lt_pic_num;
	ref_b->t_lt_pic_num = fbi->t_lt_pic_num;
	ref_b->t_pic_num = fbi->t_pic_num;
	ref_b->t_poc = fbi->t_poc;
	ref_b->b_para = fbi->b_para;
	ref_b->fb_y_sa = fbi->y_sa;
	ref_b->fb_c_addr_offset = fbi->c_addr_offset;
	ref_b->fb_mv_sa = fbi->mv_sa;
	ref_b->fbi = fb_info;
	ref_b->list_idx = idx;
	ref_b->t_para = fbi->t_para;
	ref_b->pic_st = fbi->pic_st;

	if (ref_b->list_idx < 4)
		ref_b->list_idx1 = ref_b->list_idx + 2;
	else
		ref_b->list_idx1 = ref_b->list_idx;
}

static void set_ref_b1(struct b_ref_prm *ref_b, struct fbuf_info *fbi)
{
	if (!ref_b || !fbi)
		return;

	ref_b->fb_y_sa1 = fbi->y_sa;
	ref_b->fb_c_addr_offset1 = fbi->c_addr_offset;
	ref_b->fb_mv_sa1 = fbi->mv_sa;
	ref_b->lt_pic_num1 = fbi->lt_pic_num;
	ref_b->pic_num1 = fbi->pic_num;
	ref_b->t_poc1 = fbi->t_poc;
	ref_b->b_poc1 = fbi->b_poc;
	ref_b->t_para1 = fbi->t_para;
	ref_b->b_para1 = fbi->b_para;
	ref_b->pic_st1 = fbi->pic_st;
}

static int setup_ref_b(struct vdec_h264_inst *inst, unsigned int list_idx,
		       int fb_idx, unsigned int fb_info)
{
	struct b_ref_prm *ref_b = &inst->b_ref;
	struct fbuf_info *fbi;
	struct dec_prm *prm = inst->prm;
	unsigned int b, b1;

	if (list_idx > H264_MAX_REF_LIST_NUM ||
	    fb_idx > H264_MAX_PL_NUM) {
		pr_err("%s() invalid idx (%d, %d)\n", __func__,
		       list_idx, fb_idx);
		return -EINVAL;
	}

	b = inst->m_rl[list_idx].fbuf_idx[fb_idx];
	ref_b->fb_idx = b;
	if (b >= H264_MAX_FB_NUM) {
		pr_err("%s() err fb_idx=%d\n", __func__, b);
		return -EINVAL;
	}

	fbi = &inst->fbi[b];
	set_ref_b(ref_b, fbi, list_idx, fb_info);

	b1 = inst->m_rl[ref_b->list_idx1].fbuf_idx[fb_idx];
	ref_b->fb_idx1 = b1;
	if (b1 >= H264_MAX_FB_NUM) {
		pr_err("%s() err fb_idx1=%d\n", __func__, b1);
		return -EINVAL;
	}
	fbi = &inst->fbi[b1];
	set_ref_b1(ref_b, fbi);

	pr_debug("pic struct %d %d (%d %d)\n",
		 fbi->pic_st, inst->fbi[b1].pic_st, b, b1);

	pr_debug("B Ref pic struct %d %d fb_info = 0x%x\n",
		 ref_b->pic_st, ref_b->pic_st1, fb_info);

	h264_hal_set_brl_reg(inst->vpu.fi, ref_b);

	prm->cur_fbi->c_addr_offset = prm->cur_fbi->dram_pic_sz;

	return 0;
}

static int setup_bref_pl(struct vdec_h264_inst *inst, struct dec_prm *prm,
			 unsigned int *ref_idx, unsigned int pl_idx)
{
	int i;
	unsigned int total_fb;
	unsigned int idx_t;
	unsigned int idx_b;
	unsigned int r_idx;
	unsigned int fb_info;
	struct b_ref_prm *ref_b;
	struct slice_header *hdr;
	struct sps_data *sps;

	if (!prm || !inst)
		return -EINVAL;

	r_idx = *ref_idx;

	pr_debug("%s() ref_idx [%d] pl_idx [%d]\n", __func__, r_idx, pl_idx);
	ref_b = &inst->b_ref;
	hdr = prm->hdr;
	sps = prm->sps;

	if (!hdr || !sps)
		return -EINVAL;

	idx_t = pl_idx & 0xFF;
	idx_b = (pl_idx>>8) & 0xFF;
	if (idx_t >= H264_MAX_REF_LIST_NUM ||
	    idx_b >= H264_MAX_REF_LIST_NUM)
		return -EINVAL;

	total_fb = (inst->m_rl[idx_t].ref_pic_cnt >=
		    inst->m_rl[idx_b].ref_pic_cnt) ?
		   inst->m_rl[idx_t].ref_pic_cnt :
		   inst->m_rl[idx_b].ref_pic_cnt;

	pr_debug("idx_t %d, idx_b %d (%d %d %d) (%d)\n", idx_t, idx_b,
		 inst->m_rl[idx_t].ref_pic_cnt, inst->m_rl[idx_b].ref_pic_cnt,
		 total_fb, prm->pic_st);

	if (total_fb >= H264_MAX_PL_NUM) {
		pr_err("%s() total_fb %d excced at %d",
		       __func__, total_fb, H264_MAX_PL_NUM);
		return -EINVAL;
	}

	if (prm->pic_st == FRAME)
		idx_t = (inst->m_rl[idx_t].ref_pic_cnt >=
			 inst->m_rl[idx_b].ref_pic_cnt) ?
			idx_t : idx_b;

	switch (prm->pic_st) {
	case FRAME:
		for (i = 0; i < total_fb; i++) {
			fb_info = FRAME + (i << 8) + (r_idx << 16);
			setup_ref_b(inst, idx_t, i, fb_info);
			r_idx++;
		}
		break;
	case TOP_FIELD:
		for (i = 0; i < total_fb; i++) {
			if (i < inst->m_rl[idx_t].ref_pic_cnt) {
				fb_info = TOP_FIELD + (i << 8) + (r_idx << 16);
				setup_ref_b(inst, idx_t, i, fb_info);
				if (idx_t < 4) {
					fb_info = TOP_FIELD + (i << 8) +
								(r_idx << 16);
					setup_ref_b(inst, idx_t+2, i, fb_info);
				}
				r_idx++;
			}
			if (i < inst->m_rl[idx_b].ref_pic_cnt) {
				fb_info = BOT_FIELD + (i << 8) + (r_idx << 16);
				setup_ref_b(inst, idx_b, i, fb_info);
				if (idx_b < 4) {
					fb_info = BOT_FIELD + (i << 8) +
								(r_idx << 16);
					setup_ref_b(inst, idx_b+2, i, fb_info);
				}
				r_idx++;
			}
		}
		break;

	case BOT_FIELD:
		for (i = 0; i < total_fb; i++) {
			if (i < inst->m_rl[idx_b].ref_pic_cnt) {
				fb_info = BOT_FIELD + (i << 8) + (r_idx << 16);
				setup_ref_b(inst, idx_b, i, fb_info);
				if (idx_b < 4) {
					fb_info = BOT_FIELD + (i << 8) +
								(r_idx << 16);
					setup_ref_b(inst, idx_b+2, i, fb_info);
				}
				r_idx++;
			}
			if (i < inst->m_rl[idx_t].ref_pic_cnt) {
				fb_info = TOP_FIELD + (i << 8) + (r_idx << 16);
				setup_ref_b(inst, idx_t, i, fb_info);
				if (idx_t < 4) {
					fb_info = TOP_FIELD + (i << 8) +
								(r_idx << 16);
					setup_ref_b(inst, idx_t+2, i, fb_info);
				}
				r_idx++;
			}
		}
		break;

	default:
		break;
	}

	*ref_idx = r_idx;

	return 0;
}

static int set_refb_pic_list(struct vdec_h264_inst *inst, struct dec_prm *prm)
{
	struct slice_header *hdr;
	struct sps_data *sps;
	struct fbuf_info *fbi;
	int i;
	int fb_num;
	unsigned int tmp = 0;
	int cur_poc;
	unsigned int total_rp_idx;
	unsigned int b0, b1, l;
	struct poc_prm poc_info;

	if (!inst || !prm)
		return -EINVAL;

	pr_debug("%s()->\n", __func__);

	hdr = prm->hdr;
	sps = prm->sps;

	if (!hdr || !sps)
		return -EINVAL;

	set_cur_poc(inst, prm);

	if (prm->pic_st == FRAME)
		cur_poc = prm->cur_fbi->poc;
	else
		cur_poc = (prm->pic_st == TOP_FIELD) ?
			  prm->cur_fbi->t_poc :
			  prm->cur_fbi->b_poc;

	poc_info.pic_st = prm->pic_st;
	poc_info.is_frm_pic = (prm->pic_st == FRAME);
	poc_info.b_poc = prm->cur_fbi->b_poc;
	poc_info.poc = prm->cur_fbi->poc;
	poc_info.t_poc = prm->cur_fbi->t_poc;
	h264_hal_set_poc(inst->vpu.fi, &poc_info);

	for (i = 0; i <= 5; i++)
		inst->m_rl[i].ref_pic_cnt = 0;

	fb_num = (prm->max_fb_num <= H264_MAX_FB_NUM) ?
		 prm->max_fb_num :
		 H264_MAX_FB_NUM;

	b0 = SREF_PIC + (H264_B0_SREF_TFLD << 8);
	b1 = SREF_PIC + (H264_B1_SREF_TFLD << 8);
	l = LREF_PIC + (H264_B_LREF_TFLD << 8);

	for (i = 0; i < fb_num; i++) {
		fbi = &inst->fbi[i];

		if (chk_ref_info(inst, prm, i, SREF_PIC)) {
			/* Avoid non-existing pic into ref pl when POC = 0 */
			if (fbi->t_ref_type == SREF_PIC) {
				pr_debug("%2d 0 B0 POC %2d ", i, fbi->poc);
				insert_ref_pl(inst, 0, cur_poc, b0 + (i << 16));

				pr_debug("%2d 2 B1 POC %2d ", i, fbi->poc);
				insert_ref_pl(inst, 2, cur_poc, b1 + (i << 16));
			}
			if ((fbi->b_ref_type == SREF_PIC) &&
			    !((sps->pic_order_cnt_type == 0) &&
			     (fbi->non_existing))) {
				pr_debug("%2d 1 B0 POC %2d ", i, fbi->poc);
				insert_ref_pl(inst, 1, cur_poc, b0 + (i << 16));

				pr_debug("%2d 3 B1 POC %2d ", i, fbi->poc);
				insert_ref_pl(inst, 3, cur_poc, b1 + (i << 16));
			}
		} else if (chk_ref_info(inst, prm, i, LREF_PIC)) {
			if (fbi->t_ref_type == LREF_PIC) {
				pr_debug("POC %2d ", fbi->poc);
				insert_ref_pl(inst, 4, cur_poc, l + (i << 16));
			}

			if (fbi->b_ref_type == LREF_PIC) {
				pr_debug("POC %2d ", fbi->poc);
				insert_ref_pl(inst, 5, cur_poc, l + (i << 16));
			}
		}
	}

	inst->vpu.fi->mc_b_list = (prm->last_dec_ok_fb == NULL) ?
					inst->cur_fb->base.pa :
					prm->last_dec_ok_fb->base.pa;
	inst->vpu.fi->b_list_num = 0;

	setup_bref_pl(inst, prm, &tmp, (1<<8) + 0);
	setup_bref_pl(inst, prm, &tmp, (5<<8) + 4);

	if (prm->pic_st == FRAME) {
		total_rp_idx = (inst->m_rl[0].ref_pic_cnt <
				inst->m_rl[1].ref_pic_cnt) ?
			       inst->m_rl[1].ref_pic_cnt :
			       inst->m_rl[0].ref_pic_cnt;
		total_rp_idx += (inst->m_rl[4].ref_pic_cnt <
				 inst->m_rl[5].ref_pic_cnt) ?
				inst->m_rl[5].ref_pic_cnt :
				inst->m_rl[4].ref_pic_cnt;
	} else {
		total_rp_idx = inst->m_rl[0].ref_pic_cnt +
			       inst->m_rl[1].ref_pic_cnt +
			       inst->m_rl[4].ref_pic_cnt +
			       inst->m_rl[5].ref_pic_cnt;
	}

	inst->vpu.fi->total_rpidx = total_rp_idx;
	inst->vpu.fi->is_swap_frm = (prm->pic_st == FRAME);

	return 0;
}

static int set_refp_pic_list(struct vdec_h264_inst *inst, struct dec_prm *prm)
{
	struct fbuf_info *cur_fbi;
	struct slice_header *hdr;
	struct sps_data *sps;
	struct fbuf_info *fbi;
	int i;
	unsigned int add_top;
	unsigned int add_bot;
	unsigned int tmp;
	unsigned int cur_pic_num;
	unsigned int s_info;
	unsigned int l_info;
	unsigned int max_pic_num;
	unsigned int fb_y_sa;

	if (!inst || !prm)
		return -EINVAL;

	pr_debug("%s()->\n", __func__);

	if (!prm->cur_fbi)
		return -EINVAL;

	cur_fbi = prm->cur_fbi;
	hdr = prm->hdr;
	sps = prm->sps;

	if (!hdr || !sps)
		return -EINVAL;

	cur_fbi->frame_num = hdr->frame_num;
	cur_pic_num = ((prm->pic_st == FRAME)) ?
		      cur_fbi->frame_num :
		      ((cur_fbi->frame_num << 1) + 1);

	cur_fbi->pic_num = cur_pic_num;

	inst->m_rl[0].ref_pic_cnt = 0;
	inst->m_rl[1].ref_pic_cnt = 0;
	inst->m_rl[4].ref_pic_cnt = 0;
	inst->m_rl[5].ref_pic_cnt = 0;

	if (prm->pic_st == TOP_FIELD) {
		add_top = 1;
		add_bot = 0;
	} else if (prm->pic_st == BOT_FIELD) {
		add_top = 0;
		add_bot = 1;
	} else {
		add_top = 0;
		add_bot = 0;
	}

	s_info = SREF_PIC + (H264_P_SREF_TFLD << 8);
	l_info = LREF_PIC + (H264_P_LREF_BFLD << 8);

	for (i = 0; i < ((prm->max_fb_num <= H264_MAX_FB_NUM) ?
			 prm->max_fb_num :
			 H264_MAX_FB_NUM); i++) {
		fbi = &inst->fbi[i];

		if (chk_ref_info(inst, prm, i, SREF_PIC)) {
			if (fbi->frame_num > cur_fbi->frame_num)
				fbi->frame_num_wrap = fbi->frame_num -
						      sps->max_frame_num;
			else
				fbi->frame_num_wrap = fbi->frame_num;

			if (prm->pic_st == FRAME)
				fbi->pic_num = fbi->frame_num_wrap;
			else
				fbi->pic_num = (fbi->frame_num_wrap<<1) + 1;

			if (fbi->t_ref_type == SREF_PIC) {
				fbi->t_pic_num = (fbi->frame_num_wrap << 1) +
						 add_top;
				pr_debug("POC %2d ", fbi->poc);
				insert_ref_pl(inst, 0 , i, s_info + (i << 16));
			}

			if (fbi->b_ref_type == SREF_PIC) {
				fbi->b_pic_num = (fbi->frame_num_wrap << 1) +
						 add_bot;
				pr_debug("POC %2d ", fbi->poc);
				insert_ref_pl(inst, 1, i, s_info + (i << 16));
			}
		} else if (chk_ref_info(inst, prm, i, LREF_PIC)) {
			fbi->lt_pic_num = fbi->lt_frame_idx;

			if (fbi->t_ref_type == LREF_PIC) {
				fbi->t_lt_pic_num = (fbi->t_lt_frame_idx << 1)
						    + add_top;
				pr_debug("LPOC %2d ", fbi->poc);
				insert_ref_pl(inst, 4, i, l_info + (i << 16));
			}

			if (fbi->b_ref_type == LREF_PIC) {
				fbi->b_lt_pic_num = (fbi->b_lt_frame_idx << 1)
						    + add_bot;
				pr_debug("LPOC %2d ", fbi->poc);
				insert_ref_pl(inst, 5, i, l_info + (i << 16));
			}
		}
	}

	max_pic_num = (prm->pic_st == FRAME) ?
		      sps->max_frame_num : (sps->max_frame_num << 1);

	inst->vpu.fi->avld_max_pic_num = max_pic_num;
	inst->vpu.fi->avld_cur_pic_num = cur_pic_num;

	pr_debug("[Info] Concealment frame %p\n", prm->last_dec_ok_fb);

	if (prm->last_dec_ok_fb == NULL)
		fb_y_sa = inst->cur_fb->base.pa;
	else
		fb_y_sa = prm->last_dec_ok_fb->base.pa;

	inst->vpu.fi->mc_p_list0 = fb_y_sa;
	inst->vpu.fi->amv_b1_ref_addr = prm->cur_fbi->mv_sa >> 4;
	inst->vpu.fi->p_list_num = 0;

	tmp = 0;
	setup_pref_pl(inst, prm, &tmp, 0, 1);
	setup_pref_pl(inst, prm, &tmp, 4, 5);

	return 0;
}

static int set_pic_ref_type(struct dec_prm *prm, unsigned char ref_type)
{
	struct fbuf_info *fbi;

	fbi = prm->cur_fbi;

	if (!fbi)
		return -EINVAL;

	if (prm->pic_st & TOP_FIELD) {
		fbi->t_ref_type = ref_type;
		pr_debug("%s() pic_st %d (TOP_FIELD) set to %d\n",
			 __func__, prm->pic_st, ref_type);
	}

	if (prm->pic_st & BOT_FIELD) {
		fbi->b_ref_type = ref_type;
		pr_debug("%s() pic_st %d (BOT_FIELD) set to %d\n",
			 __func__, prm->pic_st, ref_type);
	}

	fbi->ref_type = ref_type;
	pr_debug("%s() pic_st %d (FRAME) set to %d\n", __func__, prm->pic_st,
		 ref_type);

	return 0;
}

static void do_mmco_case1(struct vdec_h264_inst *inst, unsigned int cnt)
{
	struct slice_header *hdr;
	struct fbuf_info *fbi;
	struct dec_prm *prm;
	struct fbuf_info *cur_fbi;
	unsigned int n;
	bool match = false;
	int i;

	prm = inst->prm;
	cur_fbi = prm->cur_fbi;
	hdr = prm->hdr;

	hdr->diff_of_pic_nums_m1 = hdr->mm_ctrl_op[cnt] >> 8;
	n = cur_fbi->pic_num - hdr->diff_of_pic_nums_m1 - 1;

	for (i = 0; i < prm->max_fb_num; i++) {
		fbi = &inst->fbi[i];
		if (IS_FRM_PIC(prm->pic_st)) {
			if (fbi->pic_num == n && IS_S_REF(fbi->ref_type)) {
				clr_pic_ref(inst, FRAME, i);
				break;
			}
		} else {
			if (fbi->t_pic_num == n && IS_S_REF(fbi->t_ref_type)) {
				clr_pic_ref(inst, TOP_FIELD, i);
				match = true;
			}

			if (fbi->b_pic_num == n && IS_S_REF(fbi->b_ref_type)) {
				clr_pic_ref(inst, BOT_FIELD, i);
				match = true;
			}

			if (match)
				break;
		}
	}
}

static void do_mmco_case2(struct vdec_h264_inst *inst, unsigned int cnt)
{
	struct slice_header *hdr;
	struct fbuf_info *fbi;
	struct dec_prm *prm;
	struct fbuf_info *cur_fbi;
	unsigned int n;
	bool match = false;
	int i;

	prm = inst->prm;
	cur_fbi = prm->cur_fbi;
	hdr = prm->hdr;

	hdr->long_term_pic_num = hdr->mm_ctrl_op[cnt] >> 8;
	n = hdr->long_term_pic_num;

	for (i = 0; i < prm->max_fb_num; i++) {
		fbi = &inst->fbi[i];
		if (IS_FRM_PIC(prm->pic_st)) {
			if (fbi->lt_pic_num == n && IS_L_REF(fbi->ref_type)) {
				clr_pic_ref(inst, FRAME, i);
				break;
			}
		} else {
			if (fbi->t_lt_pic_num == n &&
			    IS_L_REF(fbi->t_ref_type)) {
				clr_pic_ref(inst, TOP_FIELD, i);
				match = true;
			}
			if (fbi->b_lt_pic_num == n  &&
			    IS_L_REF(fbi->b_ref_type)) {
				clr_pic_ref(inst, BOT_FIELD, i);
				match = true;
			}

			if (match)
				break;
		}
	}
}

static void do_mmco_case3(struct vdec_h264_inst *inst, unsigned int cnt)
{
	struct slice_header *hdr;
	struct fbuf_info *fbi;
	struct dec_prm *prm;
	struct fbuf_info *cur_fbi;
	unsigned int n;
	bool match = false;
	int i;

	prm = inst->prm;
	cur_fbi = prm->cur_fbi;
	hdr = prm->hdr;

	hdr->diff_of_pic_nums_m1 = (hdr->mm_ctrl_op[cnt] >> 8) & 0xff;
	hdr->lt_frame_idx = hdr->mm_ctrl_op[cnt] >> 16;
	n = hdr->lt_frame_idx;
	pr_debug("diff_of_pic_nums_m1 %d, lt_frame_idx %d, pic_num %d (%d)\n",
		 hdr->diff_of_pic_nums_m1, hdr->lt_frame_idx, n,
		 prm->dec_fb_idx);

	for (i = 0; i < prm->max_fb_num; i++) {
		fbi = &inst->fbi[i];
		if (i != prm->dec_fb_idx) {
			pr_debug("LBUF[%d](%d) lt_frame_idx %d (%d, %d, %d)\n",
				 i, fbi->poc, fbi->lt_frame_idx, fbi->ref_type,
				 fbi->t_ref_type, fbi->b_ref_type);

			if (fbi->fbuf_status == FRAME) {
				if (fbi->lt_frame_idx == n &&
				    IS_L_REF(fbi->ref_type)) {
					clr_pic_ref(inst, FRAME, i);
					break;
				}
			} else {
				if (fbi->t_lt_frame_idx == n &&
				    IS_L_REF(fbi->t_ref_type)) {
					clr_pic_ref(inst, TOP_FIELD, i);
					match = true;
				}

				if (fbi->b_lt_frame_idx == n  &&
				    IS_L_REF(fbi->b_ref_type)) {
					clr_pic_ref(inst, BOT_FIELD, i);
					match = true;
				}

				if (match)
					break;
			}
		}
	}

	n = cur_fbi->pic_num - hdr->diff_of_pic_nums_m1 - 1;
	pr_debug("pic_num %d\n", n);
	for (i = 0; i < prm->max_fb_num; i++) {
		fbi = &inst->fbi[i];
		pr_debug("buf[%2d] %d %d %d %d (%d)\n", i,
			 prm->pic_st, fbi->pic_num, fbi->ref_type,
				fbi->non_existing, fbi->poc);

		if (fbi->non_existing)
			continue;

		if (IS_FRM_PIC(prm->pic_st)) {
			if (fbi->pic_num == n && IS_S_REF(fbi->ref_type)) {
				fbi->ref_type = LREF_PIC;
				fbi->t_ref_type = LREF_PIC;
				fbi->b_ref_type = LREF_PIC;
				fbi->lt_frame_idx = hdr->lt_frame_idx;
				fbi->t_lt_frame_idx = hdr->lt_frame_idx;
				fbi->b_lt_frame_idx = hdr->lt_frame_idx;
				fbi->lt_pic_num = hdr->lt_frame_idx;
				fbi->t_lt_pic_num = hdr->lt_frame_idx;
				fbi->b_lt_pic_num = hdr->lt_frame_idx;
				break;
			}
		} else {
			if (fbi->t_pic_num == n && IS_S_REF(fbi->t_ref_type)) {
				fbi->t_ref_type = LREF_PIC;
				fbi->t_lt_frame_idx = hdr->lt_frame_idx;
				fbi->t_lt_pic_num = (hdr->lt_frame_idx<<1) +
					((prm->pic_st == TOP_FIELD) ? 1 : 0);
				if (IS_L_REF(fbi->b_ref_type)) {
					fbi->ref_type = LREF_PIC;
					fbi->lt_frame_idx  = hdr->lt_frame_idx;
					fbi->lt_pic_num = fbi->lt_frame_idx;
				}
				match = true;
			}

			if (fbi->b_pic_num == n && IS_S_REF(fbi->b_ref_type)) {
				fbi->b_ref_type = LREF_PIC;
				fbi->b_lt_frame_idx = hdr->lt_frame_idx;
				fbi->b_lt_pic_num = (hdr->lt_frame_idx<<1) +
					((prm->pic_st == BOT_FIELD) ? 1 : 0);
				if (IS_L_REF(fbi->t_ref_type)) {
					fbi->ref_type = LREF_PIC;
					fbi->lt_frame_idx = hdr->lt_frame_idx;
					fbi->lt_pic_num = fbi->lt_frame_idx;
				}
				match = true;
			}
			if (match)
				break;
		}
	}
}

static void do_mmco_case4(struct vdec_h264_inst *inst, unsigned int cnt)
{
	struct slice_header *hdr;
	struct fbuf_info *fbi;
	struct dec_prm *prm;
	struct fbuf_info *cur_fbi;
	unsigned int n;
	int i;

	prm = inst->prm;
	cur_fbi = prm->cur_fbi;
	hdr = prm->hdr;

	hdr->max_lt_frame_idx_p1 = hdr->mm_ctrl_op[cnt] >> 8;
	if (hdr->max_lt_frame_idx_p1 == 0) {
		prm->max_lt_frame_idx = 0xffffffff;
		n = 0;
	} else {
		n = hdr->max_lt_frame_idx_p1;
	}
	pr_debug("pic_num %d\n", n);
	for (i = 0; i < prm->max_fb_num; i++) {
		fbi = &inst->fbi[i];
		if ((fbi->lt_frame_idx	>= n) &&
		    (IS_L_REF(fbi->t_ref_type) || IS_L_REF(fbi->b_ref_type))) {
			pr_debug("idx %d set to NREF_PIC POC %2d\n", i,
				 fbi->poc);
			fbi->t_ref_type = NREF_PIC;
			fbi->b_ref_type = NREF_PIC;
			fbi->ref_type = NREF_PIC;
		}
	}
}

static void do_mmco_case5(struct vdec_h264_inst *inst, unsigned int cnt)
{
	struct dec_prm *prm;
	struct fbuf_info *cur_fbi;

	prm = inst->prm;
	cur_fbi = prm->cur_fbi;

	cur_fbi->frame_num = 0;
	cur_fbi->pic_num = 0;
	cur_fbi->t_pic_num = 0;
	cur_fbi->b_pic_num = 0;
	if (prm->pic_st == TOP_FIELD) {
		cur_fbi->t_poc = 0;
	} else if (prm->pic_st == BOT_FIELD) {
		cur_fbi->b_poc = 0;
	} else if (prm->pic_st == FRAME) {
		cur_fbi->t_poc -= cur_fbi->poc;
		cur_fbi->b_poc -= cur_fbi->poc;
		cur_fbi->poc = (cur_fbi->t_poc < cur_fbi->b_poc) ?
					cur_fbi->t_poc : cur_fbi->b_poc;
	}
	pr_debug("mmco case 5 POC %d\n", cur_fbi->poc);
	flush_buf_ref_info(inst, prm, true);
}

static void do_mmco_case6(struct vdec_h264_inst *inst, unsigned int cnt)
{
	struct slice_header *hdr;
	struct fbuf_info *fbi;
	struct dec_prm *prm;
	struct fbuf_info *cur_fbi;
	unsigned int n;
	bool match = false;
	int i;

	prm = inst->prm;
	cur_fbi = prm->cur_fbi;
	hdr = prm->hdr;

	hdr->lt_frame_idx = hdr->mm_ctrl_op[cnt] >> 8;
	n = hdr->lt_frame_idx;
	for (i = 0; i < prm->max_fb_num; i++) {
		fbi = &inst->fbi[i];
		if (i != prm->dec_fb_idx) {
			if (fbi->fbuf_status == FRAME) {
				if (fbi->lt_frame_idx == n &&
				    IS_L_REF(fbi->ref_type)) {
					clr_pic_ref(inst, FRAME, i);
					break;
				}
			} else {
				if (fbi->t_lt_frame_idx == n &&
				    IS_L_REF(fbi->t_ref_type)) {
					clr_pic_ref(inst, TOP_FIELD, i);
					match = true;
				}
				if (fbi->b_lt_frame_idx == n &&
				    IS_L_REF(fbi->b_ref_type)) {
					clr_pic_ref(inst, BOT_FIELD, i);
					match = true;
				}
				if (match)
					break;
			}
		}
	}

	switch (prm->pic_st) {
	case FRAME:
		cur_fbi->ref_type = LREF_PIC;
		cur_fbi->t_ref_type = LREF_PIC;
		cur_fbi->b_ref_type = LREF_PIC;
		cur_fbi->lt_frame_idx = hdr->lt_frame_idx;
		cur_fbi->t_lt_frame_idx = hdr->lt_frame_idx;
		cur_fbi->b_lt_frame_idx = hdr->lt_frame_idx;
		break;

	case TOP_FIELD:
		cur_fbi->t_ref_type = LREF_PIC;
		cur_fbi->lt_frame_idx = hdr->lt_frame_idx;
		cur_fbi->t_lt_frame_idx = hdr->lt_frame_idx;
		if (cur_fbi->b_ref_type == LREF_PIC)
			cur_fbi->ref_type = LREF_PIC;
		break;

	case BOT_FIELD:
		cur_fbi->b_ref_type = LREF_PIC;
		cur_fbi->lt_frame_idx = hdr->lt_frame_idx;
		cur_fbi->b_lt_frame_idx = hdr->lt_frame_idx;
		if (cur_fbi->t_ref_type == LREF_PIC)
			cur_fbi->ref_type = LREF_PIC;
		break;

	default:
		break;
	}
}

static int handle_adapt_rp_marking(struct vdec_h264_inst *inst,
				   struct dec_prm *prm)
{
	struct fbuf_info *cur_fbi;
	struct slice_header *hdr;
	unsigned int cnt;

	if (!prm || !inst || !prm->cur_fbi || !prm->hdr)
		return -EINVAL;

	pr_debug("%s()->\n", __func__);

	cur_fbi = prm->cur_fbi;
	hdr = prm->hdr;

	cnt = 0;
	while (hdr->mm_ctrl_op[cnt] != 0) {
		pr_debug("mmco case %d (0x%08x)\n",
			 hdr->mm_ctrl_op[cnt] & 0xff,
			 hdr->mm_ctrl_op[cnt]);
		switch (hdr->mm_ctrl_op[cnt] & 0xff) {
		case 0:
			break;
		case 1:
			do_mmco_case1(inst, cnt);
			break;
		case 2:
			do_mmco_case2(inst, cnt);
			break;
		case 3:
			do_mmco_case3(inst, cnt);
			break;
		case 4:
			do_mmco_case4(inst, cnt);
			break;
		case 5:
			do_mmco_case5(inst, cnt);
			break;
		case 6:
			do_mmco_case6(inst, cnt);
			break;
		}
		cnt++;
	}

	return 0;
}

static unsigned char get_pic_ref_type(struct dec_prm *prm)
{
	struct fbuf_info *cur_fbi;

	cur_fbi = prm->cur_fbi;

	switch (prm->pic_st) {
	case FRAME:
		return cur_fbi->ref_type;
	case TOP_FIELD:
		return cur_fbi->t_ref_type;
	case BOT_FIELD:
		return cur_fbi->b_ref_type;
	default:
		return 0;
	}
}

static void handle_sps_scaling_list(struct dec_prm *prm)
{
	int i;
	struct sps_data *sps;

	sps = prm->sps;

	for (i = 0; i < 8; i++) {
		prm->usr_sl_present_flag[i] = true;
		if (i < 6) {
			if (!sps->si.sl_present_flag[i]) {
				if (i != 0 && i != 3)
					prm->usr_sl_present_flag[i] =
						prm->usr_sl_present_flag[i-1];
			} else {
				if (!sps->si.use_sm4x4_flag[i])
					prm->usr_sl_present_flag[i] = true;
			}
		} else {
			if (sps->si.sl_present_flag[i] &&
			    !sps->si.use_sm8x8_flag[i-6])
				prm->usr_sl_present_flag[i] = true;
		}
	}
}

static void handle_pps_scaling_list(struct dec_prm *prm)
{
	int i;
	struct pps_data *pps;

	pps = prm->pps;

	for (i = 0; i < 6; i++) {
		if (!pps->si.sl_present_flag[i]) {
			if (i != 0 && i != 3)
				prm->usr_sl_present_flag[i] =
				prm->usr_sl_present_flag[i-1];
		} else {
			if (!pps->si.use_sm4x4_flag[i])
				prm->usr_sl_present_flag[i] = true;
		}
	}

	for (i = 6; i < 8; i++) {
		if (pps->si.sl_present_flag[i] &&
		    !pps->si.use_sm8x8_flag[i-6])
			prm->usr_sl_present_flag[i] = true;
	}
}

static int assign_quant_param(struct vdec_h264_inst *inst, struct dec_prm *prm)
{
	struct slice_header *hdr = NULL;
	struct sps_data *sps = NULL;
	struct pps_data *pps = NULL;
	int i;

	if (!prm || !inst)
		return -EINVAL;

	pr_debug("%s()->\n", __func__);

	hdr = prm->hdr;
	sps = prm->sps;
	pps = prm->pps;

	if (!hdr || !sps || !pps) {
		pr_err("invalid null parameter\n");
		return -EINVAL;
	}

	for (i = 0; i < 8; i++)
		prm->usr_sl_present_flag[i] = false;

	if ((!pps->si.sm_present_flag) &&
	    (!sps->si.sm_present_flag)) {
		prm->usr_sm_present_flag = false;
		inst->vpu.fi->do_assign_quant = 0;

	} else {
		struct vpu_fi *fi = inst->vpu.fi;

		fi->do_assign_quant = 1;
		prm->usr_sm_present_flag = true;

		if (sps->si.sm_present_flag)
			handle_sps_scaling_list(prm);

		if (pps->si.sm_present_flag)
			handle_pps_scaling_list(prm);
	}

	return 0;
}

static int set_pic_info(struct dec_prm *prm)
{
	struct slice_header *hdr;
	struct sps_data *sps;
	struct pps_data *pps;
	struct vdec_h264_inst *inst;

	if (!prm)
		return -EINVAL;

	inst = (struct vdec_h264_inst *)prm->inst;
	if (!inst)
		return -EINVAL;

	hdr = prm->hdr;
	sps = prm->sps;
	pps = prm->pps;

	if (!hdr || !sps || !pps)
		return -EINVAL;

	if (prepare_fbi(inst, prm) != 0)
		return -EINVAL;

	pr_debug("prepare reference pic list\n");
	set_refp_pic_list(inst, prm);
	set_refb_pic_list(inst, prm);

	assign_quant_param(inst, prm);

	h264_hal_set_sps_avld(inst->vpu.fi, sps);
	h264_hal_set_pps_avld(inst->vpu.fi, prm->usr_sm_present_flag,
			      &prm->usr_sl_present_flag[0], pps);
	h264_hal_set_shdr_avld1(inst->vpu.fi, prm->hdr);

	return 0;
}

static unsigned int get_dpb_size(struct sps_data *sps)
{
	unsigned int pic_sz = (sps->pic_w_in_mbs_m1 + 1) *
			      (sps->pic_h_in_map_units_m1 + 1) *
			      (sps->frame_mbs_only_flag ? 1 : 2) * 384;

	unsigned int dpb_sz = 0;
	bool frext_profile;

	switch (sps->level_idc) {
	case 9:
		dpb_sz = 152064;
		break;
	case 10:
		dpb_sz = 152064;
		break;
	case 11:
		frext_profile = sps->profile_idc >= FREXT_HP_PROFILE ||
				sps->profile_idc == FREXT_CAVLC444_PROFILE;

		if (!frext_profile && sps->constrained_set_flag[3] == 1)
			dpb_sz = 152064;
		else
			dpb_sz = 345600;
		break;
	case 12:
		dpb_sz = 912384;
		break;
	case 13:
		dpb_sz = 912384;
		break;
	case 20:
		dpb_sz = 912384;
		break;
	case 21:
		dpb_sz = 1824768;
		break;
	case 22:
		dpb_sz = 3110400;
		break;
	case 30:
		dpb_sz = 3110400;
		break;
	case 31:
		dpb_sz = 6912000;
		break;
	case 32:
		dpb_sz = 7864320;
		break;
	case 40:
		dpb_sz = 12582912;
		break;
	case 41:
		dpb_sz = 12582912;
		break;
	case 42:
		dpb_sz = 13369344;
		break;
	case 50:
		dpb_sz = 42393600;
		break;
	case 51:
		dpb_sz = 70778880;
		break;
	default:
		dpb_sz = 70778880;
		pr_err("%s() undefined level %d!\n", __func__, sps->level_idc);
		break;
	}

	dpb_sz /= pic_sz;
	if (dpb_sz < sps->num_ref_frames)
		dpb_sz = sps->num_ref_frames;
	dpb_sz = (dpb_sz < 16) ? dpb_sz : 16;
	if (dpb_sz == 0)
		dpb_sz = 16;

	if (sps->vui_parameters_present_flag &&
	    sps->vui.bitstream_restriction_flag) {
		unsigned int vui_sz;

		if (sps->vui.max_dec_frame_buffering > dpb_sz)
			pr_err("%s() max_dec_fb(%d) > dpb_sz(%d)!\n",
			       __func__, sps->vui.max_dec_frame_buffering,
				 dpb_sz);
		vui_sz = (1 > sps->vui.max_dec_frame_buffering) ?
			 1 : sps->vui.max_dec_frame_buffering;
		if (vui_sz < dpb_sz)
			pr_err("%s() max_dec_fb(%d) < dpb_sz(%d)!\n",
			       __func__, vui_sz, dpb_sz);
		dpb_sz = vui_sz;
	}

	return dpb_sz;
}

static bool dec_err(struct dec_prm *prm)
{
	if ((h264_hal_get_err_msg(prm) != 0) &&
	    (!(((h264_hal_get_err_msg(prm) == 8) ||
		(h264_hal_get_err_msg(prm) == 0x40)) &&
	       (h264_hal_dec_pic_complete(prm)))))
		return true;
	else
		return false;
}

static void handle_decoded_frame(struct vdec_h264_inst *inst,
				 struct fbuf_info *cur_fbi)
{
	struct slice_header *hdr;
	struct sps_data *sps;
	struct pps_data *pps;
	struct vdec_fb *fb;
	struct fbuf_info *fbi;
	struct dec_prm *prm;
	int i;
	unsigned int dpb_cnt;
	int min_idx = 0;
	unsigned int cur_idx = 0;
	int min_poc;

	prm = inst->prm;
	hdr = prm->hdr;
	sps = prm->sps;
	pps = prm->pps;

	if (hdr->mmco5 || prm->is_idr_pic) {
		if (inst->dec_mode.mode == MODE_NO_REORDER ||
		    inst->dec_mode.mode == MODE_THUMBNAIL) {
			for (i = 0; i < H264_MAX_FB_NUM; i++) {
				fbi = &inst->fbi[i];
				fb = inst->fb_list[i].fb;
				if (fbi == cur_fbi)
					cur_idx = i;
			}
			fbi = &inst->fbi[cur_idx];
			fb = inst->fb_list[cur_idx].fb;
			put_fb_to_disp(inst, fb, fbi->poc);
			fbi->status = DPB_ST_OUTPUTTED;
		}
	} else {
		dpb_cnt = 0;
		min_poc = 0x7FFFFFFF;
		for (i = 0; i < H264_MAX_FB_NUM; i++) {
			fbi = &inst->fbi[i];
			fb = inst->fb_list[i].fb;
			if (fbi->status == DPB_ST_DECODED) {
				dpb_cnt++;

				if (inst->dec_mode.mode == MODE_NO_REORDER ||
				    inst->dec_mode.mode == MODE_THUMBNAIL) {
					min_idx = i;
					min_poc = fbi->poc;
					break;
				}
				if (min_poc > fbi->poc) {
					pr_debug("min_poc %d, poc %d\n",
						 min_poc, fbi->poc);
					min_poc = fbi->poc;
					min_idx = i;
				}
			}
		}

		if (inst->dec_mode.mode == MODE_NO_REORDER ||
		    inst->dec_mode.mode == MODE_THUMBNAIL) {
			i++;
			for (; i < H264_MAX_FB_NUM; i++) {
				fbi = &inst->fbi[i];
				fb = inst->fb_list[i].fb;
			}
			pr_debug("dpb_sz %d, dpb_cnt %d, min_poc %d\n",
				 inst->dpb_sz, dpb_cnt, min_poc);
			fbi = &inst->fbi[min_idx];
			fb = inst->fb_list[min_idx].fb;
			pr_debug("try to display FB %d, 0x%lx 0x%lx\n",
				 min_idx, inst->fb_list[min_idx].fb->base.va,
				 inst->fb_list[min_idx].fb->base.pa);
			put_fb_to_disp(inst, fb, fbi->poc);
			fbi->status = DPB_ST_OUTPUTTED;
		} else {
			pr_debug("dpb_sz %d, dpb_cnt %d, min_poc %d\n",
				 inst->dpb_sz, dpb_cnt, min_poc);
			if (dpb_cnt >= inst->dpb_sz) {
				fbi = &inst->fbi[min_idx];
				fb = inst->fb_list[min_idx].fb;
				pr_debug("try to display FB %d, 0x%lx 0x%lx\n",
					 min_idx,
					 inst->fb_list[min_idx].fb->base.va,
					 inst->fb_list[min_idx].fb->base.pa);
				put_fb_to_disp(inst, fb, fbi->poc);
				fbi->status = DPB_ST_OUTPUTTED;
			}
		}
	}
}

static int dec_end_proc(struct vdec_h264_inst *inst, struct dec_prm *prm)
{
	struct slice_header *hdr = NULL;
	struct sps_data *sps = NULL;
	struct pps_data *pps = NULL;
	struct fbuf_info *cur_fbi = NULL;
	struct vdec_fb *fb = NULL;
	struct fbuf_info *fbi = NULL;
	enum vdec_dec_mode mode;
	int i;
	unsigned int mb_x;
	unsigned int mb_y;
	int min_idx;
	unsigned int dpb_cnt;
	int min_poc;
	bool not_output = false;
	unsigned int value = 0;
	unsigned int cur_idx = 0;

	pr_debug("%s()->\n", __func__);

	if (!prm->cur_fbi) {
		pr_err("current frame buf info is empty\n");
		return -EINVAL;
	}

	hdr = prm->hdr;
	sps = prm->sps;
	pps = prm->pps;
	cur_fbi = prm->cur_fbi;

	if (!hdr || !sps || !pps) {
		pr_err("current header info is empty\n");
		return -EINVAL;
	}

	h264_hal_get_mbxy(prm, &mb_x, &mb_y);

	/* wait decoder done interrupt */
	mtk_vcodec_wait_for_done_ctx(inst->ctx, MTK_INST_IRQ_RECEIVED, 200,
				     true);
	pr_debug("dec isr back\n");

	h264_hal_post_decode(prm);
	h264_hal_get_mbxy(prm, &mb_x, &mb_y);

	if (dec_err(prm)) {
		unsigned int x, y;

		x = ((cur_fbi->w + 15) >> 4) - 1;
		y = (((cur_fbi->h >> (1-(IS_FRM_PIC(prm->pic_st)))) +
		      15) >> 4) - 1;

		h264_hal_get_mbxy(prm, &mb_x, &mb_y);

		pr_debug("decode err at frame %d at PIC %d\n",
			 hdr->frame_num, prm->dec_frame_cnt);
		pr_debug("err_msg = 0x%.8x at MC (x,y)=(%d/%d, %d/%d)\n",
			 h264_hal_get_err_msg(prm), mb_x, x, mb_y, y);
	} else {
		prm->last_dec_ok_fb = inst->fb_list[cur_fbi->idx].fb;
		h264_hal_get_mbxy(prm, &mb_x, &mb_y);
		pr_debug("dec ok at frm %d at PIC %d (%d, %d)(0x%.8x)\n",
			 hdr->frame_num, prm->dec_frame_cnt,
			 mb_x, mb_y, h264_hal_get_err_msg(prm));
	}
	h264_hal_get_ycbcr_crc(prm);

	vdec_r_misc(&prm->hw_base, 27 << 2, &value);
	if ((value & 0x00000004) > 0)
		pr_debug("PP_EXT may overwrite 0x%08x\n", prm->cur_fbi->y_sa);

	if ((value & 0x00000020) > 0)
		pr_debug("MV_EXT may overwrite (0x%08x, 0x%08x, %d)\n",
			 prm->mv_min_buf_addr, prm->mv_max_buf_addr,
			 prm->mv_buf_sz);

	pr_debug("buf status %d\n", cur_fbi->fbuf_status);

	if (cur_fbi->fbuf_status == FRAME) {
		prm->dec_frame_cnt++;
		prm->dec_flag = DEC_FLAG_CHG_FBUF;
		prm->curr_fld = 0;
	} else if (cur_fbi->fbuf_status == TOP_FIELD ||
		   cur_fbi->fbuf_status == BOT_FIELD) {
		prm->dec_flag = 0;
		prm->curr_fld ^= 1;
	} else {
		prm->dec_flag = 0;
	}
	prm->last.pic_w = cur_fbi->w;
	prm->last.pic_h = cur_fbi->h;
	if (IS_REF_PIC(prm->nal_ref_idc)) {
		if (IS_IDR_PIC(prm->nal_type)) {
			if (hdr->lt_reference_flag) {
				pr_debug("a long term reference flag on\n");
				set_pic_ref_type(prm, LREF_PIC);
				prm->max_lt_frame_idx = 0;
				cur_fbi->lt_frame_idx = 0;
				cur_fbi->t_lt_frame_idx = 0;
				cur_fbi->b_lt_frame_idx = 0;
			} else {
				prm->max_lt_frame_idx = H264_FRM_IDX_UNKNOWN;
				set_pic_ref_type(prm, SREF_PIC);
			}
		} else {
			if (hdr->adapt_ref_pic_mm_flag) {
				pr_debug("adapt marking mode flag on\n");
				handle_adapt_rp_marking(inst, prm);
			} else {
				pr_debug("sliding window procedure\n");
				handle_sliding_window(inst, prm);
			}
			if (get_pic_ref_type(prm) != LREF_PIC)
				set_pic_ref_type(prm, SREF_PIC);
		}
	} else {
		pr_debug("not a referenced frame POC %d\n", cur_fbi->poc);
		if (prm->last.ref_free_poc < cur_fbi->poc)
			prm->last.ref_free_poc = cur_fbi->poc;
	}

	prm->last.mmco5 = hdr->mmco5;
	prm->last.pic_st = prm->pic_st;
	pr_debug("mmco5 %d, is_idr %d\n", hdr->mmco5, prm->is_idr_pic);
	if (prm->last.mmco5) {
		prm->last.frame_num = 0;
		prm->last.frame_num_offset = 0;
	} else {
		prm->last.frame_num = hdr->frame_num;
		prm->last.frame_num_offset = prm->frm_num_offset;
	}
	prm->last.poc = cur_fbi->poc;
	prm->last.ref_poc_lsb = hdr->pic_order_cnt_lsb;
	prm->last.ref_poc_msb = hdr->pic_order_cnt_msb;

	mode = inst->dec_mode.mode;
	pr_debug("dec flag %d\n", prm->dec_flag);
	if (DEC_FLAG_CHG_FBUF == prm->dec_flag) {
		cur_fbi->status = DPB_ST_DECODED;
		handle_decoded_frame(inst, cur_fbi);
	} else {
		cur_fbi->status = DPB_ST_FLD_DECODED;
	}

	if (hdr->mmco5 || prm->is_idr_pic || inst->flush_all_flag) {
		pr_debug("Flush all %d %d %d\n", hdr->mmco5,
			 prm->is_idr_pic, inst->flush_all_flag);
		for (i = 0; i < H264_MAX_FB_NUM; i++) {
			fbi = &inst->fbi[i];

			if (inst->dec_mode.mode == MODE_NO_REORDER ||
			    inst->dec_mode.mode == MODE_THUMBNAIL)
				if (fbi == cur_fbi)
					cur_idx = i;

			if (fbi->status != DPB_ST_EMPTY &&
			    fbi->status != DPB_ST_READY &&
			    (fbi != cur_fbi ||
			     inst->flush_all_flag)) {
				fb = inst->fb_list[i].fb;
				pr_debug("try to free FB %d, 0x%lx 0x%lx\n",
					 i, inst->fb_list[i].fb->base.va,
					 inst->fb_list[i].fb->base.pa);

				inst->fb_list[i].buf_status = FB_STATUS_FREE;
				inst->fb_list[i].fb = NULL;

				if (fbi->status == DPB_ST_DECODED) {
					put_fb_to_disp(inst, fb, fbi->poc);
					fbi->status = DPB_ST_OUTPUTTED;
				}
				put_fb_to_free(inst, fb);
				init_fbinfo(fbi);
			}
			if (fbi->status == DPB_ST_READY &&
			    (fbi != cur_fbi || inst->flush_all_flag))
				init_fbinfo(fbi);
		}
		if (inst->flush_all_flag)
			inst->flush_all_flag = false;

		pr_debug("%s() <-\n", __func__);
		return 0;
	}

	dpb_cnt = 0;
	min_poc = 0x7FFFFFFF;

	for (i = 0; i < H264_MAX_FB_NUM; i++) {
		fbi = &inst->fbi[i];
		if (fbi->status == DPB_ST_OUTPUTTED ||
		    fbi->status == DPB_ST_DECODED) {
			if (min_poc > fbi->poc) {
				if (is_non_ref_fb(fbi)) {
					min_poc = fbi->poc;
					min_idx = i;
				} else {
					if (fbi->status != DPB_ST_OUTPUTTED)
						not_output = true;
				}
			}
			dpb_cnt++;
		}
	}
	if (dpb_cnt > inst->dpb_sz) {
		if (not_output) {
			for (i = 0; i <= inst->dpb_sz; i++) {
				fbi = &inst->fbi[i];
				fb = inst->fb_list[i].fb;
				if (min_poc > fbi->poc &&
				    fbi->status != DPB_ST_OUTPUTTED) {
					put_fb_to_disp(inst, fb, fbi->poc);
					fbi->status = DPB_ST_OUTPUTTED;
				}
			}
		}
		fbi = &inst->fbi[min_idx];
		fb = inst->fb_list[min_idx].fb;
		pr_debug("try to free FB %d, 0x%lx 0x%lx\n",
			 min_idx,
			 inst->fb_list[min_idx].fb->base.va,
			 inst->fb_list[min_idx].fb->base.pa);
		if (fbi->status == DPB_ST_DECODED)
			put_fb_to_disp(inst, fb, fbi->poc);
		put_fb_to_free(inst, fb);
		init_fbinfo(fbi);
	}

	pr_debug("%s() <-\n", __func__);
	return 0;
}

static int handle_sps_nalu(struct vdec_h264_inst *inst, unsigned char *buf,
			   unsigned int buf_sz)
{
	struct dec_prm *prm = NULL;
	struct sps_data *sps = NULL;
	bool	need_realloc_flag = false;
	int i;
	int data_sz = 0;
	unsigned int dram_pic_sz;
	unsigned int dram_pic_area;
	struct mtk_vcodec_mem *mv_buf = NULL;
	struct fbuf_info *fbi = NULL;
	int err;

	pr_debug("%s()\n", __func__);

	if (!inst || !buf || (buf_sz < MIN_NALU_SIZE))
		return -EINVAL;

	prm = inst->prm;

	err = vdec_h264_vpu_parse_sps((void *)inst, buf_sz,
				      inst->cur_bs->base.pa);
	if (err != 0) {
		pr_err("failed to parse SPS data err=%d!\n", err);
		return -EILSEQ;
	}

	sps = inst->cur_sps;
	if (sps->seq_parameter_set_id >= MAX_H264_SPS_COUNT) {
		pr_err("invalid SPS ID %d\n", sps->seq_parameter_set_id);
		return -EILSEQ;
	}

	inst->m_sps[sps->seq_parameter_set_id] = sps;
	pr_debug("SPS ID = %d\n", sps->seq_parameter_set_id);

	inst->dpb_sz = get_dpb_size(sps);
	if (inst->dpb_sz == 0) {
		pr_err("failed to get dpb size!\n");
		return -EILSEQ;
	}

	inst->prm->last.sps_id = sps->seq_parameter_set_id;

	if (inst->pic.w != ((sps->pic_w_in_mbs_m1 + 1) << 4) ||
	    inst->pic.h != (2 - sps->frame_mbs_only_flag) *
	    ((sps->pic_h_in_map_units_m1 + 1) << 4)) {
		if (inst->pic.w < ((sps->pic_w_in_mbs_m1 + 1) << 4) ||
		    inst->pic.h < (2 - sps->frame_mbs_only_flag) *
		    ((sps->pic_h_in_map_units_m1 + 1) << 4))
			need_realloc_flag = true;

		if (prm->fixed_max_buf)
			inst->last_pic_flag = true;
		else
			prm->res_chg_big = true;

		inst->pic.last_pic_w = inst->pic.crop_w;
		inst->pic.last_pic_h = inst->pic.crop_h;
		inst->pic.w = ((sps->pic_w_in_mbs_m1 + 1) << 4);
		inst->pic.alloc_w = ((inst->pic.w) + 15) & 0xFFFFFFF0;
		inst->pic.h = (2 - sps->frame_mbs_only_flag)*
			      ((sps->pic_h_in_map_units_m1 + 1) << 4);
		inst->pic.alloc_h = ((inst->pic.h) + 31) & 0xFFFFFFE0;
		if (sps->frame_cropping_flag) {
			unsigned int r_ofst, l_ofst;

			r_ofst = sps->frame_cropping_rect_right_offset;
			l_ofst = sps->frame_cropping_rect_left_offset;
			inst->pic.crop_w = (inst->pic.w - (r_ofst + 1)) -
					   l_ofst + 1;

			r_ofst = sps->frame_cropping_rect_bottom_offset;
			l_ofst = sps->frame_cropping_rect_top_offset;
			inst->pic.crop_h = (inst->pic.h - (r_ofst + 1)) -
					   l_ofst + 1;
		} else {
			inst->pic.crop_w = inst->pic.w;
			inst->pic.crop_h = inst->pic.h;
		}

		data_sz = (4*16)*(inst->pic.alloc_w/16)*(inst->pic.alloc_h/16);
		prm->mv_buf_sz = data_sz;

		if (need_realloc_flag) {
			err = alloc_mv_buf(inst, prm, true);
			if (err != 0)
				return err;
		}

		if (prm->fixed_max_buf) {
			inst->pic.alloc_w = MAX_H264_WIDTH;
			inst->pic.alloc_h = MAX_H264_HEIGHT;

			/* Real pic size w=16x, h=32x */
			dram_pic_sz = ((((MAX_H264_WIDTH + 15) >> 4) *
					((MAX_H264_HEIGHT + 31) >> 5)) << 9);

			/* pic area = Y + CbCr +MV */
			dram_pic_area = ((((dram_pic_sz * 3) >> 2) + 511)
					 >> 9) << 9;
		} else {
			/* Real pic size w=16x, h=32x */
			dram_pic_sz = ((((inst->pic.w + 15) >> 4) *
					((inst->pic.h + 31) >> 5)) << 9);
			/* pic area = Y + CbCr +MV */
			dram_pic_area = ((((dram_pic_sz * 3) >> 2) + 511)
					 >> 9) << 9;
		}

		prm->mv_min_buf_addr = 0xFFFFFFFF;
		prm->mv_max_buf_addr = 0;

		for (i = 0; i < H264_MAX_FB_NUM; i++) {
			fbi = &inst->fbi[i];
			mv_buf = &inst->m_mvbuf[i];

			fbi->w = inst->pic.w;
			fbi->h = inst->pic.h;
			fbi->dram_pic_sz = dram_pic_sz;
			fbi->dram_pic_area = dram_pic_area;
			fbi->mv_sa = (unsigned int)mv_buf->pa;

			if (mv_buf->pa < prm->mv_min_buf_addr)
				prm->mv_min_buf_addr = mv_buf->pa;

			if (mv_buf->pa > prm->mv_max_buf_addr)
				prm->mv_max_buf_addr = mv_buf->pa;
		}
	}

	return 0;
}

static int handle_pps_nalu(struct vdec_h264_inst *inst, unsigned char *buf,
			   unsigned int buf_sz)
{
	struct pps_data *pps = NULL;
	int err;

	pr_debug("%s()->\n", __func__);

	if (!inst || !buf || buf_sz < MIN_NALU_SIZE)
		return -EINVAL;

	if (buf_sz > HDR_PARSING_BUF_SZ) {
		pr_err("PPS buf size too large %d!\n", buf_sz);
		return -EILSEQ;
	}

	memcpy(inst->vpu.hdr_buf, buf, buf_sz);
	err = vdec_h264_vpu_parse_pps((void *)inst, buf_sz);
	if (err != 0) {
		pr_err("failed to parse PPS data err=%d!\n", err);
		return -EILSEQ;
	}

	pps = inst->cur_pps;

	if (pps->pic_parameter_set_id >= MAX_H264_PPS_COUNT) {
		pr_err("invalid PPS ID %d\n", pps->pic_parameter_set_id);
		return -EILSEQ;
	}

	inst->m_pps[pps->pic_parameter_set_id] = pps;
	pr_debug("PPS ID=%d\n", pps->pic_parameter_set_id);

	return 0;
}

static void memset_vpu8(void *src, int size)
{
	int i;
	unsigned long *s = (unsigned long *)src;

	for (i = 0; i < (size >> 3); i++)
		*s++ = 0;
}

static void clean_slice_hdr(struct slice_header *hdr)
{
	int data_sz = 0;

	data_sz = sizeof(struct slice_header);
	BUG_ON((data_sz % 64) != 0);  /* 64 bytes alignment */

	memset_vpu8((void *)hdr, data_sz);
	hdr->delta_po_cnt[0] = 0;
	hdr->delta_po_cnt[1] = 0;
	hdr->redundant_pic_cnt = 0;
	hdr->disable_deblocking_filter_idc = 0;
	hdr->slice_alpha_c0_offset_div2 = 0;
	hdr->slice_beta_offset_div2 = 0;
	hdr->lt_frame_idx = 0xffffffff;
	hdr->long_term_pic_num = 0;
	hdr->direct_spatial_mv_pred_flag = false;
}

static int handle_slice_nalu(struct vdec_h264_inst *inst,
			     unsigned char *buf, unsigned int buf_sz)
{
	int err;
	struct slice_header *hdr;
	struct dec_prm *prm;
	struct pic_info *pic;
	struct pps_data *pps;
	struct sps_data *sps;
	unsigned int bs_pa, bs_sz, pred_buf_pa;

	pr_debug("%s() buf=0x%lx size=%d->\n", __func__,
		 (unsigned long)buf, buf_sz);

	pic = &inst->pic;
	prm = inst->prm;
	hdr = prm->hdr;

	if (!inst || !buf || !hdr || buf_sz < MIN_NALU_SIZE)
		return -EINVAL;

	clean_slice_hdr(hdr);

	pps = inst->cur_pps;
	sps = inst->cur_sps;
	hdr->num_ref_idx_l0_active_m1 = pps->num_ref_idx_l0_active_m1;
	hdr->num_ref_idx_l1_active_m1 = pps->num_ref_idx_l1_active_m1;
	prm->is_reduce_mvbuf = sps->direct_8x8_inference_flag;

	prm->nal_ref_idc = ((buf[0] & 0x60)>>5);
	prm->nal_type = (buf[0] & 0x1F);

	bs_pa = (unsigned int)inst->cur_bs->base.pa;
	bs_sz = inst->cur_bs->base.size;
	pred_buf_pa = (unsigned int)inst->pred_buf.pa;

	err = vdec_h264_vpu_parse_slice_hdr(inst, prm->nal_type,
					    prm->nal_ref_idc, bs_pa, bs_sz,
					    pred_buf_pa);
	if (err != 0) {
		pr_err("failed to parse Slice header! %d\n", err);
		return -EILSEQ;
	}

	prm->pps = inst->m_pps[hdr->pic_parameter_set_id];
	prm->sps = inst->m_sps[prm->pps->seq_parameter_set_id];

	if (hdr->fld_pic_flag)
		prm->pic_st = hdr->bot_fld_flag ? BOT_FIELD : TOP_FIELD;
	else
		prm->pic_st = FRAME;

	set_pic_info(prm);

	inst->vpu.fi->do_reordering = !IS_I_SLICE(hdr->slice_type);

	inst->vpu.fi->do_predweight = (prm->pps->weighted_pred_flag &&
				      IS_P_SLICE(hdr->slice_type)) ||
				((1 == prm->pps->weighted_bipred_idc) &&
				IS_B_SLICE(hdr->slice_type));

	inst->vpu.fi->nal_ref_idc = prm->nal_ref_idc;
	inst->vpu.fi->nal_type = prm->nal_type;
	inst->vpu.fi->deblocking_flag =
		prm->pps->deblocking_filter_control_present_flag;

	prm->is_frm_pic = IS_FRM_PIC(prm->pic_st);
	prm->is_idr_pic = IS_IDR_PIC(prm->nal_type);
	prm->cur_fbi->y_sa = (unsigned int)inst->cur_fb->base.pa;
	prm->cur_fbi->y_start_va = inst->cur_fb->base.va;

	prm->pic_w = pic->w;
	prm->pic_h = pic->h;
	prm->pic_bw = prm->pic_w;
	prm->pp_wrapper_wrok = (unsigned int)inst->pp_buf.pa;
	prm->ld_wrapper_wrok = (unsigned int)inst->ld_buf.pa;

	pr_debug("Dec[%d] fb_idx=%d, MV_buf 0x%08x, fb 0x%08x (VA:0x%lx)\n",
		 prm->dec_frame_cnt, prm->cur_fbi->idx, prm->cur_fbi->mv_sa,
		 prm->cur_fbi->y_sa, prm->cur_fbi->y_start_va);

	pr_debug("= is_frm_pic = %d", prm->is_frm_pic);

	inst->fb_list[prm->cur_fbi->idx].fb = inst->cur_fb;
	inst->fb_list[prm->cur_fbi->idx].buf_status = FB_STATUS_DECODING;

	h264_hal_dec_start(inst->vpu.fi, prm);
	vdec_h264_vpu_dec_start((void *)inst, prm->sps->seq_parameter_set_id,
				prm->pps->pic_parameter_set_id);

	dec_end_proc(inst, prm);

	return 0;
}

int vdec_h264_destroy(unsigned long h_inst)
{
	struct vdec_h264_inst *inst = NULL;

	pr_info("%s()->\n", __func__);
	if (!h_inst)
		return -EINVAL;

	inst = (struct vdec_h264_inst *)h_inst;

	vdec_h264_vpu_deinit(inst);
	free_all_working_buf(inst);

	kfree(inst->prm);
	kfree(inst);

	return 0;
}

static int vdec_h264_init_inst(struct vdec_h264_inst *inst,
			       struct sps_data *sps)
{
	int err = 0;
	int i;

	if (!inst || !sps)
		return -EINVAL;

	pr_debug("%s()->\n", __func__);

	inst->m_sps[sps->seq_parameter_set_id] = sps;
	inst->num_ref_frames = sps->num_ref_frames;
	inst->dpb_sz = get_dpb_size(sps);
	if (inst->dpb_sz == 0) {
		pr_err("failed to get dpb size!\n");
		err = -EINVAL;
		goto error;
	}

	inst->cur_sps = sps;
	inst->pic.w = ((sps->pic_w_in_mbs_m1 + 1) << 4);
	inst->pic.alloc_w = ((inst->pic.w) + 15) & 0xFFFFFFF0;
	inst->pic.h = (2 - sps->frame_mbs_only_flag) *
		      ((sps->pic_h_in_map_units_m1 + 1) << 4);
	inst->pic.alloc_h = ((inst->pic.h) + 31) & 0xFFFFFFE0;
	if (sps->frame_cropping_flag) {
		unsigned int tmp;

		tmp = sps->frame_cropping_rect_right_offset + 1;
		inst->pic.crop_w = inst->pic.w - tmp -
				   (sps->frame_cropping_rect_left_offset) + 1;
		tmp = sps->frame_cropping_rect_bottom_offset + 1;
		inst->pic.crop_h = inst->pic.h - tmp -
				   (sps->frame_cropping_rect_top_offset) + 1;
	} else {
		inst->pic.crop_w = inst->pic.w;
		inst->pic.crop_h = inst->pic.h;
	}

	pr_debug("bit-stream WxH = (%dx%d), need WxH (%dx%d)\n",
		 inst->pic.w, inst->pic.h,
		 inst->pic.alloc_w, inst->pic.alloc_h);

	if (inst->pic.alloc_w > MAX_H264_WIDTH ||
	    inst->pic.alloc_h > MAX_H264_WIDTH ||
	    inst->pic.alloc_w * inst->pic.alloc_h > MAX_H264_FRM_SZ ||
	    inst->pic.alloc_w < MIN_H264_WIDTH ||
	    inst->pic.alloc_h < MIN_H264_HEIGHT) {
		pr_err("Frame size is over max or under min\n");
		err = -EOVERFLOW;
		goto error;
	}

	for (i = 0; i < H264_MAX_FB_NUM; i++) {
		inst->fb_list[i].buf_status = FB_STATUS_NULL;
		inst->fb_list[i].fb = NULL;
		inst->fb_list_free[i].buf_status = FB_STATUS_NULL;
		inst->fb_list_free[i].fb = NULL;
	}

	inst->num_queued_fb = 0;

	return 0;

error:
	kfree(inst);
	return err;
}

static void vdec_h264_init_prm(void *ctx, struct dec_prm *prm)
{
	pr_debug("%s()->\n", __func__);

	prm->mv_min_buf_addr = 0xFFFFFFFF;
	prm->mv_max_buf_addr = 0;

	prm->hw_base.sys     = mtk_vcodec_get_reg_addr(ctx, VDEC_SYS);
	prm->hw_base.misc    = mtk_vcodec_get_reg_addr(ctx, VDEC_MISC);
	prm->hw_base.ld      = mtk_vcodec_get_reg_addr(ctx, VDEC_LD);
	prm->hw_base.top     = mtk_vcodec_get_reg_addr(ctx, VDEC_TOP);
	prm->hw_base.cm      = mtk_vcodec_get_reg_addr(ctx, VDEC_CM);
	prm->hw_base.ad      = mtk_vcodec_get_reg_addr(ctx, VDEC_AD);
	prm->hw_base.av      = mtk_vcodec_get_reg_addr(ctx, VDEC_AV);
	prm->hw_base.pp      = mtk_vcodec_get_reg_addr(ctx, VDEC_PP);

	pr_debug("sys     = %p\n", prm->hw_base.sys);
	pr_debug("misc    = %p\n", prm->hw_base.misc);
	pr_debug("ld      = %p\n", prm->hw_base.ld);
	pr_debug("top     = %p\n", prm->hw_base.top);
	pr_debug("cm      = %p\n", prm->hw_base.cm);
	pr_debug("ad      = %p\n", prm->hw_base.ad);
	pr_debug("av      = %p\n", prm->hw_base.av);
	pr_debug("pp      = %p\n", prm->hw_base.pp);

	prm->dec_frame_cnt = 0;
	prm->max_fb_num = H264_MAX_FB_NUM;
	prm->prev_nal_type = IDR_SLICE;
	prm->last_pic_num = -1;
	prm->last_dec_ok_fb = NULL;
	prm->cur_fbi = NULL;
}

int vdec_h264_open(struct vdec_h264 *h, unsigned char *bs_buf,
		   unsigned int buf_sz, unsigned int bs_pa,
		   unsigned long *h_inst)
{
	struct vdec_h264_inst *inst = NULL;
	struct dec_prm *prm = NULL;
	struct fbuf_info *fbi = NULL;
	int i;
	int data_sz = 0;
	int err;
	struct mtk_vcodec_mem *mv_buf = NULL;
	unsigned int dram_pic_sz;
	unsigned int dram_pic_area;

	pr_debug("->%s() buf=%p size=0x%x\n", __func__, bs_buf, buf_sz);

	if (!h	|| !bs_buf || (buf_sz <= 0) || !h_inst)
		return -EINVAL;

	data_sz = sizeof(struct vdec_h264_inst);
	inst = kzalloc(data_sz, GFP_KERNEL);
	if (!inst)
		return -ENOMEM;

	inst->ctx = h->ctx;
	inst->dev = mtk_vcodec_get_plat_dev(h->ctx);

	data_sz = sizeof(struct dec_prm);
	prm = kzalloc(data_sz, GFP_KERNEL);
	if (!prm) {
		err = -ENOMEM;
		goto error;
	}

	inst->prm = prm;
	inst->ctx_id = mtk_vcodec_get_ctx_id(h->ctx);
	if (vdec_h264_vpu_init((void *)inst) != 0)
		goto error;

	vdec_h264_init_prm(inst->ctx, prm);
	h264_hal_init_vdec(prm);

	err = vdec_h264_vpu_parse_sps((void *)inst, buf_sz, bs_pa);
	if (err != 0) {
		pr_err("failed to parse SPS data err=%d!\n", err);
		goto error;
	}

	err = vdec_h264_init_inst(inst, inst->cur_sps);
	if (err != 0) {
		pr_err("failed to init h264 inst\n");
		goto error;
	}

	err = allocate_all_working_buf(inst, prm);
	if (err != 0) {
		pr_err("failed to allocate working buf\n");
		err = -ENOMEM;
		goto error;
	}

	/* Real pic size w=16x, h=32x */
	dram_pic_sz = ((((inst->pic.w + 15) >> 4) *
			((inst->pic.h + 31) >> 5)) << 9);

	/* pic area = Y + CbCr +MV */
	dram_pic_area = ((((dram_pic_sz * 3) >> 2) + 511) >> 9) << 9;
	for (i = 0; i < H264_MAX_FB_NUM; i++) {
		fbi = &inst->fbi[i];
		mv_buf = &inst->m_mvbuf[i];

		init_fbinfo(fbi);
		fbi->idx = i;
		fbi->w = inst->pic.w;
		fbi->h = inst->pic.h;
		fbi->dram_pic_sz = dram_pic_sz;
		fbi->dram_pic_area = dram_pic_area;
		fbi->mv_sa = (unsigned int)mv_buf->pa;
		if (mv_buf->pa < prm->mv_min_buf_addr)
			prm->mv_min_buf_addr = mv_buf->pa;
		if (mv_buf->pa > prm->mv_max_buf_addr)
			prm->mv_max_buf_addr = mv_buf->pa;
	}

	inst->prm = prm;
	inst->prm->addr_swap_mode = ((unsigned)(0x2) << 1);
	prm->pp_sps = &inst->m_sps[0];
	prm->pp_pps = &inst->m_pps[0];
	prm->last.pic_w = inst->pic.w;
	prm->last.pic_h = inst->pic.h;
	prm->last.sps_id = inst->cur_sps->seq_parameter_set_id;
	prm->inst = (void *)inst;

	pr_debug("%s() H264 Instance >> %p\n", __func__, prm->inst);

	prm = NULL;
	*h_inst = (unsigned long)inst;

	return 0;
error:

	kfree(prm);
	free_all_working_buf(inst);
	kfree(inst);

	return err;
}

int vdec_h264_get_seq(unsigned long h_inst, struct vdec_seq_info *seq)
{
	struct vdec_h264_inst *inst = NULL;

	pr_info("->%s()\n", __func__);

	if (!h_inst || !seq)
		return -EINVAL;

	inst = (struct vdec_h264_inst *)h_inst;
	seq->pic_w = inst->pic.w;
	seq->pic_h = inst->pic.h;
	seq->width = inst->pic.alloc_w;
	seq->height = inst->pic.alloc_h;
	seq->ref_f_num = inst->num_ref_frames;

	pr_debug("%s() buf wxh=%dx%d, pic wxh=%dx%d\n", __func__,
		 seq->width, seq->height, seq->pic_w, seq->pic_h);

	return 0;
}

void scan_fb_to_free_disp(struct vdec_h264_inst *inst)
{
	int i;
	struct vdec_fb *fb;
	struct fbuf_info *fbi;

	for (i = 0; i < H264_MAX_FB_NUM; i++) {
		fbi = &inst->fbi[i];
		if (fbi->status != DPB_ST_EMPTY &&
		    fbi->status != DPB_ST_READY) {
			fb = inst->fb_list[i].fb;
			pr_debug("try to free fb[%d] @(0x%lx,0x%lx)\n",
				 i, fb->base.va, fb->base.pa);

			inst->fb_list[i].buf_status = FB_STATUS_FREE;
			inst->fb_list[i].fb = NULL;
			if (fbi->status == DPB_ST_DECODED) {
				put_fb_to_disp(inst, fb, fbi->poc);
				fbi->status = DPB_ST_OUTPUTTED;
			}
			put_fb_to_free(inst, fb);
		}
		init_fbinfo(fbi);
	}
}

static int check_start_code(unsigned char *data, unsigned int data_sz,
			    unsigned int *offset)
{
	int idx = 0;

	/* A start code is 2 or 3 0x00 bytes followed with a 0x01 byte */
	if (0 == data[idx]) {
		idx = 0;
		while (data[idx] != 0x01) {
			if (data[idx] != 0x0)
				return -EILSEQ;
			idx++;
			if (idx >= data_sz)
				return -EILSEQ;
		}
		idx++;
	}

	if (idx > 4)
		return -EILSEQ;

	*offset = idx;
	return 0;
}

int vdec_h264_decode(unsigned long h_inst, bool nal_start_code,
		     unsigned char *buf, unsigned int buf_sz,
		     struct vdec_ringbuf *bs, struct vdec_fb *fb)
{
	struct vdec_h264_inst *inst = NULL;
	struct dec_prm *prm = NULL;
	unsigned char *data;
	int idx = 0;
	int err = 0;
	unsigned long addr = 0;
	unsigned int nal_type;

	if (!h_inst)
		goto err_free_fb_out;

	inst = (struct vdec_h264_inst *)h_inst;
	prm = inst->prm;
	inst->cur_fb = fb;

	if (fb)
		addr = fb->base.va;

	pr_debug("\n ### %s() ### [%d] FB VA=0x%lx->\n", __func__,
		 inst->num_nalu, addr);

	if (bs == NULL) {
		inst->flush_all_flag = true;
		scan_fb_to_free_disp(inst);
		put_fb_to_free(inst, inst->cur_fb);
		inst->flush_all_flag = false;
		return 0;
	}

	if (!buf || (buf_sz <= 0))
		goto err_free_fb_out;

	data = buf;

	err = check_start_code(buf, buf_sz, &idx);
	if (err != 0)
		goto err_free_fb_out;

	inst->cur_bs = bs;
	h264_hal_init_vdec(prm);

	nal_type = NAL_TYPE(buf[idx]);
	pr_debug("\n -- NALU type %d --\n", nal_type);

	switch (nal_type) {
	case NON_IDR_SLICE:
	case IDR_SLICE:
		pr_debug("[decode] Slice\n");
		err = handle_slice_nalu(inst, &data[idx], buf_sz-idx);
		if (err != 0) {
			if (prm->cur_fbi != NULL)
				init_fbinfo(&inst->fbi[prm->cur_fbi->idx]);
			goto err_free_fb_out;
		}
		break;

	case H264_SPS:
		pr_debug("[decode] SPS\n");
		err = handle_sps_nalu(inst, &data[idx], buf_sz-idx);
		if (err != 0)
			goto err_free_fb_out;

		put_fb_to_free(inst, fb);
		break;

	case H264_PPS:
		pr_debug("[decode] PPS\n");
		err = handle_pps_nalu(inst, &data[idx], buf_sz-idx);
		if (err != 0)
			goto err_free_fb_out;
		put_fb_to_free(inst, fb);
		break;

	case H264_SEI:
	case H264_AUD:
	default:
		put_fb_to_free(inst, fb);
		break;
	}

	inst->num_queued_fb++;

	pr_debug("\n ### %s() ### [%d] POC=%d Q_FB=%02d <-\n", __func__,
		 inst->num_nalu, prm->last.poc, inst->num_queued_fb);

	inst->num_nalu++;
	return 0;

err_free_fb_out:
	put_fb_to_free(inst, fb);
	return err;
}

int vdec_h264_get_disp_fb(unsigned long h_inst, struct vdec_fb **pp_fb)
{
	struct vdec_h264_inst *inst;
	struct dec_prm *prm;
	struct vdec_fb *fb = NULL;
	int err;

	if (!h_inst || !pp_fb)
		return -EINVAL;

	inst = (struct vdec_h264_inst *)h_inst;
	prm = inst->prm;

	if (!prm)
		return -EINVAL;

	err = get_fb_from_disp(inst, &fb);
	if (inst->last_pic_flag && !fb && prm->is_idr_pic) {
		pr_debug(" change back to frm_sz of new SPS hdr!\n");
		inst->last_pic_flag = false;
	}

	if (err != 0)
		return err;

	pr_debug("%s() OK!\n", __func__);

	*pp_fb = fb;

	return 0;
}

int vdec_h264_get_free_fb(unsigned long h_inst, struct vdec_fb **pp_fb)
{
	struct vdec_h264_inst *inst;
	struct dec_prm *prm;
	struct vdec_fb *fb = NULL;
	int err;

	if (!h_inst || !pp_fb)
		return -EINVAL;

	inst = (struct vdec_h264_inst *)h_inst;
	prm = inst->prm;

	if (!prm)
		return -EINVAL;

	err = get_fb_from_free(inst, &fb);
	if (err != 0)
		return err;

	inst->num_queued_fb--;
	pr_debug("%s() OK! Q_FB=%02d\n", __func__, inst->num_queued_fb);

	*pp_fb = fb;

	return 0;
}

int vdec_h264_get_para(unsigned long h_inst, enum vdec_get_type type,
		       void *in, void *out)
{
	struct vdec_h264_inst *inst;
	struct dec_prm *prm;
	struct vdec_pic_info *pic_i = NULL;
	struct vdec_crop_info *crop_i = NULL;
	struct sps_data *sps = NULL;
	unsigned int *tmp;

	if (!h_inst)
		return -EINVAL;

	inst = (struct vdec_h264_inst *)h_inst;
	prm = inst->prm;

	if (!prm || !out)
		return -EINVAL;

	tmp = (unsigned int *)out;

	switch (type) {
	case GET_TYPE_GET_PICTURE_INFO:
		pic_i = (struct vdec_pic_info *)out;
		if (inst->last_pic_flag) {
			pic_i->pic_w  = inst->pic.last_pic_w;
			pic_i->pic_h = inst->pic.last_pic_h;
		} else {
			pic_i->pic_w  = inst->pic.w;
			pic_i->pic_h = inst->pic.h;
		}

		if (IS_FRM_PIC(prm->pic_st))
			pic_i->pic_st = PIC_STRUCT_CONSECUTIVE_FRAME;
		else
			pic_i->pic_st = PIC_STRUCT_FIELD;

		pic_i->buf_w = inst->pic.alloc_w;
		pic_i->buf_h = inst->pic.alloc_h;
		pr_debug("get pic info %dx%d buf=%dx%d !\n",
			 pic_i->pic_w, pic_i->pic_h,
			 pic_i->buf_w, pic_i->buf_h);
		break;

	case GET_TYPE_QUERY_VIDEO_DPB_SIZE:
		if (inst->m_sps[prm->last.sps_id]->sps_valid_flag) {
			*tmp = (inst->dpb_sz == 0) ?
						(H264_MAX_FB_NUM - 1) :
						inst->dpb_sz;

			pr_debug("get dpb size = %d!\n", *tmp);
		} else {
			pr_debug("no valid sps !\n");
		}
		break;

	case GET_TYPE_GET_FRAME_CROP_INFO:
		crop_i = (struct vdec_crop_info *)out;
		if (inst->m_sps[prm->last.sps_id]->sps_valid_flag) {
			sps = inst->m_sps[prm->last.sps_id];
			crop_i->cropping_flag = sps->frame_cropping_flag;
			crop_i->left = sps->frame_cropping_rect_left_offset;
			crop_i->right = sps->frame_cropping_rect_right_offset;
			crop_i->top = sps->frame_cropping_rect_top_offset;
			crop_i->bot = sps->frame_cropping_rect_bottom_offset;
		} else {
			crop_i->cropping_flag = 0;
			crop_i->left = 0;
			crop_i->right = 0;
			crop_i->top = 0;
			crop_i->bot = 0;
		}
		break;

	default:
		break;
	}

	return 0;
}

int vdec_h264_set_para(unsigned long h_inst, enum vdec_get_type type, void *in)
{
	struct vdec_h264_inst *inst;
	struct dec_prm *prm;
	struct vdec_set_dec_mode *dec_mode;
	struct fbuf_info *fbi;
	int i;
	unsigned int dram_pic_sz;
	unsigned int dram_pic_area;

	if (!h_inst)
		return -EINVAL;

	inst = (struct vdec_h264_inst *)h_inst;
	prm = inst->prm;

	if (!prm)
		return -EINVAL;

	switch (type) {
	case SET_TYPE_SET_DECODE_MODE:
		dec_mode = (struct vdec_set_dec_mode *)in;
		if (inst->dec_mode.mode == MODE_UNKNOWN ||
		    inst->dec_mode.mode == MODE_NORMAL) {
			inst->dec_mode.mode = dec_mode->mode;
			inst->dec_mode.disp_frm_num = dec_mode->disp_frm_num;
			inst->dec_mode.drop_frm_num = dec_mode->drop_frm_num;
			pr_debug("set Decode Mode : %d", inst->dec_mode.mode);
			if (inst->dec_mode.mode == MODE_B_SKIP)
				inst->seek_mode_flag = true;
		} else if (inst->dec_mode.mode == MODE_B_SKIP &&
			   dec_mode->mode == MODE_NORMAL) {
			inst->dec_mode.mode = dec_mode->mode;
			inst->dec_mode.disp_frm_num = dec_mode->disp_frm_num;
			inst->dec_mode.drop_frm_num = dec_mode->drop_frm_num;
			pr_debug("set Decode Mode : %d", inst->dec_mode.mode);
		}
		break;

	case SET_TYPE_SET_FIXEDMAXOUTPUTBUFFER:
		prm->fixed_max_buf = true;
		inst->pic.alloc_w = MAX_H264_WIDTH;
		inst->pic.alloc_h = MAX_H264_HEIGHT;

		dram_pic_sz = ((((MAX_H264_WIDTH + 15) >> 4) *
				((MAX_H264_HEIGHT + 31) >> 5)) << 9);
		dram_pic_area = ((((dram_pic_sz * 3) >> 2) + 511) >> 9) << 9;

		for (i = 0; i < H264_MAX_FB_NUM; i++) {
			fbi = &inst->fbi[i];
			fbi->dram_pic_sz = dram_pic_sz;
			fbi->dram_pic_area = dram_pic_area;
		}
		break;

	default:
		break;
	}

	return 0;
}

int vdec_h264_get_fb_count(unsigned long h_inst)
{
	int i;
	int free_cnt = 0;
	int disp_cnt = 0;
	struct vdec_h264_inst *inst;

	if (!h_inst)
		return -EINVAL;

	inst = (struct vdec_h264_inst *)h_inst;

	for (i = 0; i < H264_MAX_FB_NUM; i++) {
		if (NULL != inst->fb_list_free[i].fb)
			free_cnt++;
	}

	for (i = 0; i < H264_MAX_FB_NUM; i++) {
		if (NULL != inst->fb_list_disp[i].fb)
			disp_cnt++;
	}

	pr_debug("[FB] free_cnt=%d disp_cnt=%d\n", free_cnt, disp_cnt);

	return 0;
}
