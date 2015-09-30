/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: Daniel Hsiao <daniel.hsiao@mediatek.com>
 *             Kai-Sean Yang <kai-sean.yang@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or
 * modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/fs.h>
#include <linux/slab.h>
#include <linux/syscalls.h>
#include <linux/delay.h>
#include <linux/file.h>

#include "mtk_vcodec_drv.h"
#include "mtk_vpu_core.h"
#include "vdec_vp9_if.h"
#include "vdec_vp9_core.h"
#include "vdec_vp9_debug.h"


/* Array indices are identical to previously-existing INTRAMODECONTEXTNODES. */
const signed char vp9_intra_mode_tree[TREE_SIZE(INTRA_MODES)] = {
	-DC_PRED, 2,                      /* 0 = DC_NODE */
	-TM_PRED, 4,                      /* 1 = TM_NODE */
	-V_PRED, 6,                       /* 2 = V_NODE */
	8, 12,                            /* 3 = COM_NODE */
	-H_PRED, 10,                      /* 4 = H_NODE */
	-D135_PRED, -D117_PRED,           /* 5 = D135_NODE */
	-D45_PRED, 14,                    /* 6 = D45_NODE */
	-D63_PRED, 16,                    /* 7 = D63_NODE */
	-D153_PRED, -D207_PRED            /* 8 = D153_NODE */
};

const signed char vp9_inter_mode_tree[TREE_SIZE(INTER_MODES)] = {
	-INTER_OFFSET(ZEROMV), 2,
	-INTER_OFFSET(NEARESTMV), 4,
	-INTER_OFFSET(NEARMV), -INTER_OFFSET(NEWMV)
};

const signed char vp9_partition_tree[TREE_SIZE(PARTITION_TYPES)] = {
	-PARTITION_NONE, 2,
	-PARTITION_HORZ, 4,
	-PARTITION_VERT, -PARTITION_SPLIT
};

const signed char vp9_switchable_interp_tree
[TREE_SIZE(SWITCHABLE_FILTERS)] = {
	-EIGHTTAP, 2,
	-EIGHTTAP_SMOOTH, -EIGHTTAP_SHARP
};

const signed char vp9_mv_class_tree[TREE_SIZE(MV_CLASSES)] = {
	-MV_CLASS_0, 2,
	-MV_CLASS_1, 4,
	6, 8,
	-MV_CLASS_2, -MV_CLASS_3,
	10, 12,
	-MV_CLASS_4, -MV_CLASS_5,
	-MV_CLASS_6, 14,
	16, 18,
	-MV_CLASS_7, -MV_CLASS_8,
	-MV_CLASS_9, -MV_CLASS_10,
};

const signed char vp9_mv_class0_tree[TREE_SIZE(CLASS0_SIZE)] = {
	-0, -1,
};

const signed char vp9_mv_fp_tree[TREE_SIZE(MV_FP_SIZE)] = {
	-0, 2,
	-1, 4,
	-2, -3
};

const signed char vp9_mv_joint_tree[TREE_SIZE(MV_JOINTS)] = {
	-MV_JOINT_ZERO, 2,
	-MV_JOINT_HNZVZ, 4,
	-MV_JOINT_HZVNZ, -MV_JOINT_HNZVNZ
};


static bool vp9_is_intra_only(struct vdec_vp9_vpu_drv *drv)
{
	if ((drv->uncompressed_hdr.frm_type == KEY_FRAME ||
	     drv->uncompressed_hdr.intra_only))
		return true;

	return false;
}

static unsigned char weighted_prob(int prob1, int prob2, int factor)
{
	return ROUND_POWER_OF_TWO(prob1 * (256 - factor) + prob2 * factor, 8);
}


static unsigned char clip_prob(int p)
{
	return (p > 255) ? 255u : (p < 1) ? 1u : p;
}

static unsigned char get_prob(int num, int den)
{
	return (den == 0) ? 128u : clip_prob((num * 256 + (den >> 1)) / den);
}

static unsigned char get_binary_prob(int n0, int n1)
{
	return get_prob(n0, n0 + n1);
}

static unsigned char merge_probs(unsigned char pre_prob,
				 const unsigned int ct[2],
				 unsigned int count_sat,
				 unsigned int max_update_factor)
{
	const unsigned char prob = get_binary_prob(ct[0], ct[1]);
	const unsigned int count = MIN(ct[0] + ct[1], count_sat);
	const unsigned int factor = max_update_factor * count / count_sat;

	return weighted_prob(pre_prob, prob, factor);
}

static void adapt_coef_probs(struct vdec_vp9_vpu_drv *drv,
			     enum vp9_tx_size tx_size,
			     unsigned int count_sat,
			     unsigned int update_factor)
{
	const struct frame_context *pre_fc =
		&drv->frame_contexts[drv->uncompressed_hdr.frm_context_idx];
	unsigned int (*eob_counts)[REF_TYPES][COEF_BANDS][COEFF_CONTEXTS] =
		drv->counts.eob_branch[tx_size];
	int i, j, k, l, m;
	unsigned int *coef_ptr;
	unsigned char *src_ptr, *dst_ptr;

	for (i = 0; i < PLANE_TYPES; ++i)
		for (j = 0; j < REF_TYPES; ++j)
			for (k = 0; k < COEF_BANDS; ++k)
				for (l = 0; l < BAND_COEFF_CONTEXTS(k); ++l) {
					coef_ptr = &(drv->counts.coef[tx_size][i][j][k][l]);
					int n0 = coef_ptr[ZERO_TOKEN];
					int n1 = coef_ptr[ONE_TOKEN];
					int n2 = coef_ptr[TWO_TOKEN];
					int neob = coef_ptr[EOB_MODEL_TOKEN];
					unsigned int branch_ct[UNCONSTRAINED_NODES][2] = {
						{ neob,
						  eob_counts[i][j][k][l] -
						  neob },
						{ n0, n1 + n2 },
						{ n1, n2 }
					};
					for (m = 0; m < UNCONSTRAINED_NODES; ++m)
						src_ptr = &(pre_fc->coef_probs[tx_size][i][j][k][l]);
						dst_ptr = &(drv->fc.coef_probs[tx_size][i][j][k][l]);
						dst_ptr[m] = merge_probs(
								src_ptr[m],
								branch_ct[m],
								count_sat,
								update_factor);
				}
}

static void vp9_adapt_coef_probs(struct vdec_vp9_vpu_drv *drv)
{
	unsigned int t;
	unsigned int count_sat, update_factor;

	if (vp9_is_intra_only(drv)) {
		update_factor = COEF_MAX_UPDATE_FACTOR_KEY;
		count_sat = COEF_COUNT_SAT_KEY;
	} else if (drv->last_frm_type == KEY_FRAME) {
		/* adapt quickly */
		update_factor = COEF_MAX_UPDATE_FACTOR_AFTER_KEY;
		count_sat = COEF_COUNT_SAT_AFTER_KEY;
	} else {
		update_factor = COEF_MAX_UPDATE_FACTOR;
		count_sat = COEF_COUNT_SAT;
	}

	for (t = TX_4X4; t <= TX_32X32; t++)
		adapt_coef_probs(drv, (enum vp9_tx_size)t, count_sat,
				 update_factor);
}

static int adapt_prob(unsigned char pre_prob, const unsigned int ct[2])
{
	return merge_probs(pre_prob, ct, COUNT_SAT, MAX_UPDATE_FACTOR);
}

static unsigned int tree_merge_probs_impl(unsigned int i,
					  const signed char *tree,
					  const unsigned char *pre_probs,
					  const unsigned int *counts,
					  unsigned int count_sat,
					  unsigned int max_update,
					  unsigned char *probs)
{
	const int l = tree[i];
	const unsigned int left_count = (l <= 0)
					? counts[-l]
					: tree_merge_probs_impl(l,
								tree,
								pre_probs,
								counts,
								count_sat,
								max_update,
								probs);
	const int r = tree[i + 1];
	const unsigned int right_count = (r <= 0)
					 ? counts[-r]
					 : tree_merge_probs_impl(r,
								 tree,
								 pre_probs,
								 counts,
								 count_sat,
								 max_update,
								 probs);
	const unsigned int ct[2] = { left_count, right_count };

	probs[i >> 1] = merge_probs(pre_probs[i >> 1], ct,
				    count_sat, max_update);

	return left_count + right_count;
}

static void vp9_tree_merge_probs(const signed char *tree,
			  const unsigned char *pre_probs,
			  const unsigned int *counts, unsigned int count_sat,
			  unsigned int max_update_factor, unsigned char *probs)
{
	tree_merge_probs_impl(0, tree, pre_probs, counts, count_sat,
			      max_update_factor, probs);
}

static void adapt_probs(const signed char *tree,
			const unsigned char *pre_probs,
			const unsigned int *counts,
			unsigned char *probs)
{
	vp9_tree_merge_probs(tree, pre_probs, counts,
			     COUNT_SAT, MAX_UPDATE_FACTOR,
			     probs);
}

static void tx_counts_to_branch_counts_32x32(const unsigned int
		*tx_count_32x32p,
		unsigned int (*ct_32x32p)[2])
{
	ct_32x32p[0][0] = tx_count_32x32p[TX_4X4];
	ct_32x32p[0][1] = tx_count_32x32p[TX_8X8] +
			  tx_count_32x32p[TX_16X16] +
			  tx_count_32x32p[TX_32X32];
	ct_32x32p[1][0] = tx_count_32x32p[TX_8X8];
	ct_32x32p[1][1] = tx_count_32x32p[TX_16X16] +
			  tx_count_32x32p[TX_32X32];
	ct_32x32p[2][0] = tx_count_32x32p[TX_16X16];
	ct_32x32p[2][1] = tx_count_32x32p[TX_32X32];
}

static void tx_counts_to_branch_counts_16x16(const unsigned int
		*tx_count_16x16p,
		unsigned int (*ct_16x16p)[2])
{
	ct_16x16p[0][0] = tx_count_16x16p[TX_4X4];
	ct_16x16p[0][1] = tx_count_16x16p[TX_8X8] + tx_count_16x16p[TX_16X16];
	ct_16x16p[1][0] = tx_count_16x16p[TX_8X8];
	ct_16x16p[1][1] = tx_count_16x16p[TX_16X16];
}

static void tx_counts_to_branch_counts_8x8(const unsigned int *tx_count_8x8p,
					   unsigned int (*ct_8x8p)[2])
{
	ct_8x8p[0][0] = tx_count_8x8p[TX_4X4];
	ct_8x8p[0][1] = tx_count_8x8p[TX_8X8];
}

static void vp9_adapt_mode_probs(struct vdec_vp9_vpu_drv *drv)
{
	int i, j;
	struct frame_context *fc = &drv->fc;
	const struct frame_context *pre_fc =
		&drv->frame_contexts[drv->uncompressed_hdr.frm_context_idx];
	const struct frame_count *counts = &drv->counts;

	for (i = 0; i < INTRA_INTER_CONTEXTS; i++)
		fc->intra_inter_prob[i] =
			adapt_prob(pre_fc->intra_inter_prob[i],
				   counts->intra_inter[i]);
	for (i = 0; i < COMP_INTER_CONTEXTS; i++)
		fc->comp_inter_prob[i] =
			adapt_prob(pre_fc->comp_inter_prob[i],
				   counts->comp_inter[i]);
	for (i = 0; i < REF_CONTEXTS; i++)
		fc->comp_ref_prob[i] =
			adapt_prob(pre_fc->comp_ref_prob[i],
				   counts->comp_ref[i]);
	for (i = 0; i < REF_CONTEXTS; i++)
		for (j = 0; j < 2; j++)
			fc->single_ref_prob[i][j] =
				adapt_prob(pre_fc->single_ref_prob[i][j],
					   counts->single_ref[i][j]);

	for (i = 0; i < INTER_MODE_CONTEXTS; i++)
		adapt_probs(vp9_inter_mode_tree, pre_fc->inter_mode_probs[i],
			    counts->inter_mode[i], fc->inter_mode_probs[i]);

	for (i = 0; i < BLOCK_SIZE_GROUPS; i++)
		adapt_probs(vp9_intra_mode_tree, pre_fc->y_mode_prob[i],
			    counts->y_mode[i], fc->y_mode_prob[i]);

	for (i = 0; i < INTRA_MODES; ++i)
		adapt_probs(vp9_intra_mode_tree, pre_fc->uv_mode_prob[i],
			    counts->uv_mode[i], fc->uv_mode_prob[i]);

	for (i = 0; i < PARTITION_CONTEXTS; i++)
		adapt_probs(vp9_partition_tree, pre_fc->partition_prob[i],
			    counts->partition[i], fc->partition_prob[i]);

	if (drv->uncompressed_hdr.interp_filter_type == SWITCHABLE) {
		for (i = 0; i < SWITCHABLE_FILTER_CONTEXTS; i++)
			adapt_probs(vp9_switchable_interp_tree,
				    pre_fc->switchable_interp_prob[i],
				    counts->switchable_interp[i],
				    fc->switchable_interp_prob[i]);
	}

	if (drv->tx_mode == TX_MODE_SELECT) {
		unsigned int branch_ct_8x8p[TX_SIZES - 3][2];
		unsigned int branch_ct_16x16p[TX_SIZES - 2][2];
		unsigned int branch_ct_32x32p[TX_SIZES - 1][2];

		for (i = 0; i < TX_SIZE_CONTEXTS; ++i) {
			tx_counts_to_branch_counts_8x8(counts->tx.p8x8[i],
							branch_ct_8x8p);
			for (j = 0; j < TX_SIZES - 3; ++j)
				fc->tx_probs.p8x8[i][j] =
					adapt_prob(pre_fc->tx_probs.p8x8[i][j],
						   branch_ct_8x8p[j]);

			tx_counts_to_branch_counts_16x16(counts->tx.p16x16[i],
							 branch_ct_16x16p);
			for (j = 0; j < TX_SIZES - 2; ++j)
				fc->tx_probs.p16x16[i][j] =
					adapt_prob(
						pre_fc->tx_probs.p16x16[i][j],
						branch_ct_16x16p[j]);

			tx_counts_to_branch_counts_32x32(counts->tx.p32x32[i],
							 branch_ct_32x32p);
			for (j = 0; j < TX_SIZES - 1; ++j)
				fc->tx_probs.p32x32[i][j] =
					adapt_prob(
						pre_fc->tx_probs.p32x32[i][j],
						branch_ct_32x32p[j]);
		}
	}

	for (i = 0; i < SKIP_CONTEXTS; ++i)
		fc->skip_probs[i] = adapt_prob(pre_fc->skip_probs[i],
					       counts->skip[i]);
}

static void vp9_adapt_mv_probs(struct vdec_vp9_vpu_drv *drv , int allow_hp)
{
	int i, j;
	struct nmv_context *fc = &drv->fc.nmvc;
	const struct nmv_context *pre_fc =
		&drv->frame_contexts[drv->uncompressed_hdr.frm_context_idx].nmvc;
	const struct nmv_context_counts *counts = &drv->counts.mv;

	adapt_probs(vp9_mv_joint_tree, pre_fc->joints, counts->joints,
		    fc->joints);

	for (i = 0; i < 2; ++i) {
		struct nmv_component *comp = &fc->comps[i];
		const struct nmv_component *pre_comp = &pre_fc->comps[i];
		const struct nmv_component_counts *c = &counts->comps[i];

		comp->sign = adapt_prob(pre_comp->sign, c->sign);
		adapt_probs(vp9_mv_class_tree, pre_comp->classes, c->classes,
			    comp->classes);
		adapt_probs(vp9_mv_class0_tree, pre_comp->class0,
			    c->class0, comp->class0);

		for (j = 0; j < MV_OFFSET_BITS; ++j)
			comp->bits[j] = adapt_prob(pre_comp->bits[j],
						   c->bits[j]);

		for (j = 0; j < CLASS0_SIZE; ++j)
			adapt_probs(vp9_mv_fp_tree, pre_comp->class0_fp[j],
				    c->class0_fp[j],
				    comp->class0_fp[j]);

		adapt_probs(vp9_mv_fp_tree, pre_comp->fp, c->fp, comp->fp);

		if (allow_hp) {
			comp->class0_hp = adapt_prob(pre_comp->class0_hp,
						     c->class0_hp);
			comp->hp = adapt_prob(pre_comp->hp, c->hp);
		}
	}
}

static void vp9_setup_buf(struct vdec_vp9_inst *inst)
{
	struct vdec_vp9_vpu_drv *drv = inst->vpu.drv;

	drv->seg_id_buf.va = (unsigned long)vpu_mapping_dm_addr(inst->dev,
		(void *)(unsigned long)drv->seg_id_buf.vpua);
	drv->seg_id_buf.pa = (unsigned long)vpu_mapping_iommu_dm_addr(
		inst->dev, (void *)(unsigned long)drv->seg_id_buf.vpua);

	drv->tile_buf.va = (unsigned long)vpu_mapping_dm_addr(inst->dev,
		(void *)(unsigned long)drv->tile_buf.vpua);
	drv->tile_buf.pa = (unsigned long)vpu_mapping_iommu_dm_addr(
		inst->dev, (void *)(unsigned long)drv->tile_buf.vpua);

	drv->count_tbl_buf.va = (unsigned long)vpu_mapping_dm_addr(inst->dev,
		(void *)(unsigned long)drv->count_tbl_buf.vpua);
	drv->count_tbl_buf.pa = (unsigned long)vpu_mapping_iommu_dm_addr(
		inst->dev, (void *)(unsigned long)drv->count_tbl_buf.vpua);

	drv->prob_tbl_buf.va = (unsigned long)vpu_mapping_dm_addr(inst->dev,
		(void *)(unsigned long)drv->prob_tbl_buf.vpua);
	drv->prob_tbl_buf.pa = (unsigned long)vpu_mapping_iommu_dm_addr(
		inst->dev, (void *)(unsigned long)drv->prob_tbl_buf.vpua);

	drv->mv_buf.va = (unsigned long)inst->work_buf.mv_buf.va;
	drv->mv_buf.pa = (unsigned long)inst->work_buf.mv_buf.dma_addr;
	drv->mv_buf.sz = (unsigned long)inst->work_buf.mv_buf.size;

	mtk_vcodec_debug(inst, "VP9_SEG_ID_Addr: 0x%x -> 0x%lX (0x%lX)",
		     drv->seg_id_buf.vpua, drv->seg_id_buf.va,
		     drv->seg_id_buf.pa);
	mtk_vcodec_debug(inst, "VP9_TILE_Addr: 0x%x -> 0x%lX (0x%lX)",
		     drv->tile_buf.vpua, drv->tile_buf.va,
		     drv->tile_buf.pa);
	mtk_vcodec_debug(inst, "VP9_COUNT_TBL_Addr: 0x%x -> 0x%lX (0x%lX)",
		     drv->count_tbl_buf.vpua, drv->count_tbl_buf.va,
		     drv->count_tbl_buf.pa);
	mtk_vcodec_debug(inst, "VP9_PROB_TBL_Addr: 0x%x -> 0x%lX (0x%lX)",
		     drv->prob_tbl_buf.vpua, drv->prob_tbl_buf.va,
		     drv->prob_tbl_buf.pa);
	mtk_vcodec_debug(inst, "VP9_MV_BUF_Addr: 0x%lX (0x%lX)",
		     drv->mv_buf.va, drv->mv_buf.pa);
}

static void vp9_ref_cnt_fb(struct vdec_vp9_inst *inst, int *idx,
			   int new_idx)
{
	struct vdec_vp9_vpu_drv *drv = inst->vpu.drv;
	int ref_idx = *idx;

	if (ref_idx >= 0 && drv->frm_bufs[ref_idx].ref_cnt > 0) {
		drv->frm_bufs[ref_idx].ref_cnt--;

		if (drv->frm_bufs[ref_idx].ref_cnt == 0) {
			if (!vp9_is_sf_ref_fb(inst,
					      drv->frm_bufs[ref_idx].buf.fb)) {
				struct vdec_fb *fb;

				fb = vp9_rm_from_fb_use_list(inst,
				     (unsigned long)
				     drv->frm_bufs[ref_idx].buf.fb->base_y.va);
				vp9_add_to_fb_free_list(inst, fb);
			} else
				vp9_free_sf_ref_fb(
					inst, drv->frm_bufs[ref_idx].buf.fb);
		}
	}

	*idx = new_idx;
	drv->frm_bufs[new_idx].ref_cnt++;
}

#if VP9_RES_CHG_FLOW
static bool vp9_realloc_work_buf(struct vdec_vp9_inst *inst)
{
	struct vdec_vp9_vpu_drv *drv = inst->vpu.drv;
	int result;
	struct mtk_vcodec_mem *mem = NULL;

	inst->frm_hdr.width = inst->vpu.drv->pic_w;
	inst->frm_hdr.height = inst->vpu.drv->pic_h;
	inst->work_buf.frmbuf_width = inst->vpu.drv->buf_w;
	inst->work_buf.frmbuf_height = inst->vpu.drv->buf_h;

	mem = &inst->work_buf.mv_buf;
	/* Free First */
	if (mem->va)
		mtk_vcodec_mem_free(inst->ctx, mem);
	/* Alloc Later */
	mem->size = (inst->work_buf.frmbuf_width / 64) *
		    (inst->work_buf.frmbuf_height / 64) * 36 * 16;
	result = mtk_vcodec_mem_alloc(inst->ctx, mem);
	if (result) {
		mtk_vcodec_err(inst, "Cannot allocate mv_buf");
		return false;
	}
	/* Set the va again */
	drv->mv_buf.va = (unsigned long)inst->work_buf.mv_buf.va;
	drv->mv_buf.pa = (unsigned long)inst->work_buf.mv_buf.dma_addr;
	drv->mv_buf.sz = (unsigned long)inst->work_buf.mv_buf.size;

	vp9_free_all_sf_ref_fb(inst);
	drv->sf_next_ref_fb_idx = vp9_get_sf_ref_fb(inst);

	inst->frm_hdr.resolution_changed = true;

	mtk_vcodec_debug(inst, "BUF CHG(%d): w/h/sb_w/sb_h=%d/%d/%d/%d",
		     inst->frm_hdr.resolution_changed,
		     inst->frm_hdr.width,
		     inst->frm_hdr.height,
		     inst->work_buf.frmbuf_width,
		     inst->work_buf.frmbuf_height);

	return true;
}
#endif

static void vp9_swap_frm_bufs(struct vdec_vp9_inst *inst)
{
	struct vdec_vp9_vpu_drv *drv = inst->vpu.drv;
	struct vp9_fb_info *frm_to_show;
	int ref_index = 0, mask;

	for (mask = inst->vpu.drv->refresh_frm_flags; mask; mask >>= 1) {
		if (mask & 1)
			vp9_ref_cnt_fb(inst, &drv->ref_frm_map[ref_index],
				       drv->new_fb_idx);
		++ref_index;
	}

	frm_to_show = &drv->frm_bufs[drv->new_fb_idx].buf;
	--drv->frm_bufs[drv->new_fb_idx].ref_cnt;

	/*
	 * Fix Me - For show_exist test case,
	 * not sure if it's correct to do the memcpy, wait Tiffany response
	 */
	if (frm_to_show->fb != inst->cur_fb) {
#if !VP9_RES_CHG_FLOW /* Fix Me */

		memcpy((void *)inst->cur_fb->base_y.va,
		       (void *)frm_to_show->fb->base_y.va,
		       inst->work_buf.frmbuf_width *
		       inst->work_buf.frmbuf_height);
		memcpy((void *)inst->cur_fb->base_c.va,
		       (void *)frm_to_show->fb->base_c.va,
		       inst->work_buf.frmbuf_width *
		       inst->work_buf.frmbuf_height / 2);
#endif

		if (!vp9_is_sf_ref_fb(inst, inst->cur_fb)) {
#if !VP9_COMPLIANCE_TEST
			if (inst->frm_hdr.show_frame)
#endif
				vp9_add_to_fb_disp_list(inst, inst->cur_fb);
		}
	} else {
		if (!vp9_is_sf_ref_fb(inst, inst->cur_fb)) {
#if !VP9_COMPLIANCE_TEST
			if (inst->frm_hdr.show_frame)
#endif
				vp9_add_to_fb_disp_list(inst, frm_to_show->fb);
		}
	}

	if (drv->frm_bufs[drv->new_fb_idx].ref_cnt == 0) {
		if (!vp9_is_sf_ref_fb(
			inst, drv->frm_bufs[drv->new_fb_idx].buf.fb)) {
			struct vdec_fb *fb;

			fb = vp9_rm_from_fb_use_list(inst,
			     (unsigned long)
			     drv->frm_bufs[drv->new_fb_idx].buf.fb->base_y.va);

			vp9_add_to_fb_free_list(inst, fb);
		} else
			vp9_free_sf_ref_fb(
				inst, drv->frm_bufs[drv->new_fb_idx].buf.fb);
	}

	if (drv->sf_frm_cnt > 0 && drv->sf_frm_idx != drv->sf_frm_cnt - 1)
		drv->sf_next_ref_fb_idx = vp9_get_sf_ref_fb(inst);

}

static bool vp9_wait_dec_end(struct vdec_vp9_inst *inst)
{
	struct mtk_vcodec_ctx *ctx = inst->ctx;
	unsigned int irq_status;

	mtk_vcodec_wait_for_done_ctx(inst->ctx, MTK_INST_IRQ_RECEIVED, 2000,
				     true);
	irq_status = ctx->irq_status;
	mtk_vcodec_debug(inst, "isr return %x", irq_status);

	if (irq_status & 0x10000)
		return true;
	else
		return false;
}

/* End */

bool vp9_get_hw_reg_base(struct vdec_vp9_inst *inst)
{
	mtk_vcodec_debug_enter(inst);

	inst->hw_reg_base.sys = mtk_vcodec_get_reg_addr(inst->ctx,
							  VDEC_SYS);
	inst->hw_reg_base.misc = mtk_vcodec_get_reg_addr(inst->ctx,
							   VDEC_MISC);
	inst->hw_reg_base.ld = mtk_vcodec_get_reg_addr(inst->ctx, VDEC_LD);
	inst->hw_reg_base.top = mtk_vcodec_get_reg_addr(inst->ctx,
							  VDEC_TOP);
	inst->hw_reg_base.cm = mtk_vcodec_get_reg_addr(inst->ctx, VDEC_CM);
	inst->hw_reg_base.av = mtk_vcodec_get_reg_addr(inst->ctx, VDEC_AV);
	inst->hw_reg_base.hwp = mtk_vcodec_get_reg_addr(inst->ctx, VDEC_PP);
	inst->hw_reg_base.hwb = mtk_vcodec_get_reg_addr(inst->ctx,
							  VDEC_HWB);
	inst->hw_reg_base.hwg = mtk_vcodec_get_reg_addr(inst->ctx,
							  VDEC_HWG);

	return true;
}

bool vp9_alloc_work_buf(struct vdec_vp9_inst *inst)
{
	int result;
	struct mtk_vcodec_mem *mem = NULL;
	struct vdec_vp9_vpu_drv *drv = inst->vpu.drv;

	/* mv_buf */
	mem = &inst->work_buf.mv_buf;
	mem->size = (inst->work_buf.frmbuf_width / 64) *
		    (inst->work_buf.frmbuf_height / 64) * 36 * 16;
	result = mtk_vcodec_mem_alloc(inst->ctx, mem);
	if (result) {
		mtk_vcodec_err(inst, "Cannot allocate mv_buf");
		return false;
	}

	drv->sf_next_ref_fb_idx = vp9_get_sf_ref_fb(inst);
	vp9_setup_buf(inst);
	return true;
}

bool vp9_free_work_buf(struct vdec_vp9_inst *inst)
{
	struct mtk_vcodec_mem *mem = NULL;

	mtk_vcodec_debug_enter(inst);

	mem = &inst->work_buf.mv_buf;
	if (mem->va)
		mtk_vcodec_mem_free(inst->ctx, mem);

	vp9_free_all_sf_ref_fb(inst);
	return true;
}

struct vdec_vp9_inst *vp9_alloc_inst(void *ctx)
{
	int result;
	struct mtk_vcodec_mem mem;
	struct vdec_vp9_inst *inst;

#if VP9_RES_CHG_FLOW
	mem.size = sizeof(struct vdec_vp9_inst) * 2;
#else
	mem.size = sizeof(struct vdec_vp9_inst);
#endif
	result = mtk_vcodec_mem_alloc(ctx, &mem);
	if (result)
		return NULL;

	inst = mem.va;
	inst->mem = mem;

	return inst;
}

void vp9_free_handle(struct vdec_vp9_inst *inst)
{
	struct mtk_vcodec_mem mem;

	mem = inst->mem;
	if (mem.va)
		mtk_vcodec_mem_free(inst->ctx, &mem);
}

bool vp9_init_proc(struct vdec_vp9_inst *inst,
		   struct vdec_pic_info *pic_info)
{
	struct vdec_vp9_vpu_drv *drv = inst->vpu.drv;

	pic_info->pic_w = drv->pic_w;
	pic_info->pic_h = drv->pic_h;
	pic_info->buf_w = drv->buf_w;
	pic_info->buf_h = drv->buf_h;

#if VP9_COMPLIANCE_TEST
	pic_info->pic_w = 4096;
	pic_info->buf_w = 4096;
	pic_info->pic_h = 2304;
	pic_info->buf_h = 2304;
#endif

	mtk_vcodec_debug(inst,
			"(PicW,PicH,BufW,BufH) = (%d,%d,%d,%d) profile=%d",
			pic_info->pic_w, pic_info->pic_h,
			pic_info->buf_w, pic_info->buf_h, drv->profile);

	inst->frm_hdr.width = pic_info->pic_w;
	inst->frm_hdr.height = pic_info->pic_h;
	inst->work_buf.frmbuf_width = pic_info->buf_w;
	inst->work_buf.frmbuf_height = pic_info->buf_h;

	/* end */

	/* ----> HW limitation */
	if (drv->profile > 0) {
		mtk_vcodec_err(inst, "vp9_dec DO NOT support profile(%d) > 0",
			     drv->profile);
		return false;
	}
	if ((inst->work_buf.frmbuf_width > 4096) ||
	    (inst->work_buf.frmbuf_height > 2304)) {
		mtk_vcodec_err(inst, "vp9_dec DO NOT support (W,H) = (%d,%d)",
			     inst->work_buf.frmbuf_width,
			     inst->work_buf.frmbuf_height);
		return false;
	}
	/* <---- HW limitation */

	return true;
}

bool vp9_dec_proc(struct vdec_vp9_inst *inst, struct mtk_vcodec_mem *bs,
		  struct vdec_fb *fb)
{
	struct vdec_vp9_vpu_drv *drv = inst->vpu.drv;
	unsigned int i;

	mtk_vcodec_debug_enter(inst);

	drv->bs = *bs;
	drv->fb = *fb;
	/* TBD: use barrel shifter if fast enough */
	if (!drv->sf_init) {
		unsigned int sf_bs_sz;
		unsigned int sf_bs_off;
		unsigned char *sf_bs_src;
		unsigned char *sf_bs_dst;

		sf_bs_sz = bs->size > VP9_SUPER_FRAME_BS_SZ ?
			VP9_SUPER_FRAME_BS_SZ :	bs->size;
		sf_bs_off = VP9_SUPER_FRAME_BS_SZ - sf_bs_sz;
		sf_bs_src = bs->va + bs->size - sf_bs_sz;
		sf_bs_dst = drv->sf_bs_buf + sf_bs_off;
		memcpy(sf_bs_dst, sf_bs_src, sf_bs_sz);
	} else {
		if ((drv->sf_frm_cnt > 0) &&
		    (drv->sf_frm_idx < drv->sf_frm_cnt)) {
			unsigned int idx = drv->sf_frm_idx;

			/* TBD: use barrel shifter to reposition bit stream */
			memcpy((void *)drv->input_ctx.v_frm_sa,
			       (void *)(drv->input_ctx.v_frm_sa +
			       drv->sf_frm_offset[idx]),
			       drv->sf_frm_sz[idx]);
		}
	}

	if (0 != vp9_dec_vpu_start(inst)) {
		mtk_vcodec_err(inst, "vp9_dec_vpu_start failed");
		return false;
	}

	if (drv->sf_frm_cnt > 0) {
		if (drv->sf_frm_idx < drv->sf_frm_cnt)
			inst->cur_fb =
				&drv->sf_ref_fb[drv->sf_next_ref_fb_idx].fb;
		else
			inst->cur_fb = fb;
	} else {
		inst->cur_fb = fb;
	}
	drv->frm_bufs[drv->new_fb_idx].buf.fb = inst->cur_fb;
	if (!vp9_is_sf_ref_fb(inst, inst->cur_fb))
		vp9_add_to_fb_use_list(inst, inst->cur_fb);

#if VP9_RES_CHG_FLOW
	if (drv->resolution_changed) {
		if (!vp9_realloc_work_buf(inst))
			return false;
		return true;
	}
#endif /* VP9_RES_CHG_FLOW */

	mtk_vcodec_debug(inst, "[#pic %d]", drv->frm_num);

	/* the same as VP9_SKIP_FRAME */
	inst->frm_hdr.show_frame = drv->show_frm;
	if (drv->show_exist) {
		mtk_vcodec_debug(inst, "Skip Decode");
		vp9_ref_cnt_fb(inst, &drv->new_fb_idx, drv->frm_to_show);
		return true;
	}

	/* VPU assign the buffer pointer in its address space, reassign here */
	for (i = 0; i < REFS_PER_FRAME; i++) {
		unsigned int idx = drv->frm_refs[i].idx;

		drv->frm_refs[i].buf = &drv->frm_bufs[idx].buf;
	}

	mtk_vcodec_debug_leave(inst);

	return true;
}

void vp9_get_probs_tbl(unsigned long working_buf, struct frame_context *frm_ctx)
{
	unsigned int idx;
	unsigned int tx_size;
	unsigned char data[20*24];
	unsigned int *sram_data;
	int a, b, c, d, e;

	sram_data = (unsigned int *)working_buf;

	/* get coef from sram */
	for (tx_size = TX_4X4; tx_size < TX_SIZES; tx_size++) {
		memcpy(data, sram_data, 20*24);
		sram_data += (20 * 24 / 4);


		idx = 0;
		a = 0;
		b = 0;
		c = 0;
		d = 0;
		e = 0;
		while (1) {
			frm_ctx->coef_probs[tx_size][a][b][c][d][e] = data[idx];
			if (c == 0 && d == 2 && e == 2)
				idx += 12;
			else if (c != 0 && d == 5 && e == 2)
				idx += 3;
			else
				idx++;

			e++;
			if (e == 3) {
				e = 0;
				d++;
			}
			if (d == (c == 0 ? 3 : 6)) {
				d = 0;
				c++;
			}
			if (c == 6) {
				c = 0;
				b++;
			}
			if (b == 2) {
				b = 0;
				a++;
			}
			if (a == 2)
				break;
		}
	}

	/* initialize y_mod_prob */
	memcpy(data, sram_data, 16 * 4);
	sram_data += (16 * 4 / 4);

	idx = 0;
	for (a = 0; a < 4; a++) {
		for (b = 0; b < 9; b++) {
			frm_ctx->y_mode_prob[a][b] = data[idx];
			if (b == 8)
				idx += 8;
			else
				idx++;
		}
	}

	/* initialize switchable_interp_prob */
	memcpy(data, sram_data, 16 * 4);
	sram_data += (16 * 4 / 4);

	idx = 0;
	for (a = 0; a < 4; a++) {
		for (b = 0; b < 2; b++) {
			frm_ctx->switchable_interp_prob[a][b] = data[idx];
			if (b == 1)
				idx += 15;
			else
				idx++;
		}
	}

	/* ignore seg */
	sram_data += 8;

	/* initialize comp_inter prob */
	frm_ctx->comp_inter_prob[0] = *sram_data & 0xFF;
	frm_ctx->comp_inter_prob[1] = (*sram_data >> 8) & 0xFF;
	frm_ctx->comp_inter_prob[2] = (*sram_data >> 16) & 0xFF;
	frm_ctx->comp_inter_prob[3] = (*sram_data >> 24) & 0xFF;
	sram_data++;
	frm_ctx->comp_inter_prob[4] = *sram_data & 0xFF;
	sram_data += 3;

	/* initialize comp_ref prob */
	frm_ctx->comp_ref_prob[0] = *sram_data & 0xFF;
	frm_ctx->comp_ref_prob[1] = (*sram_data >> 8) & 0xFF;
	frm_ctx->comp_ref_prob[2] = (*sram_data >> 16) & 0xFF;
	frm_ctx->comp_ref_prob[3] = (*sram_data >> 24) & 0xFF;
	sram_data++;
	frm_ctx->comp_ref_prob[4] = *sram_data & 0xFF;
	sram_data += 3;

	/* initialize single_ref prob */
	frm_ctx->single_ref_prob[0][0] = *sram_data & 0xFF;
	frm_ctx->single_ref_prob[0][1] = (*sram_data >> 8) & 0xFF;
	frm_ctx->single_ref_prob[1][0] = (*sram_data >> 16) & 0xFF;
	frm_ctx->single_ref_prob[1][1] = (*sram_data >> 24) & 0xFF;

	sram_data++;
	frm_ctx->single_ref_prob[2][0] = *sram_data & 0xFF;
	frm_ctx->single_ref_prob[2][1] = (*sram_data >> 8) & 0xFF;
	frm_ctx->single_ref_prob[3][0] = (*sram_data >> 16) & 0xFF;
	frm_ctx->single_ref_prob[3][1] = (*sram_data >> 24) & 0xFF;
	sram_data++;

	frm_ctx->single_ref_prob[4][0] = (*sram_data) & 0xFF;
	frm_ctx->single_ref_prob[4][1] = (*sram_data >> 8) & 0xFF;
	sram_data += 2;

	/* initialize joINT32 prob */
	frm_ctx->nmvc.joints[0] = (*sram_data) & 0xFF;
	frm_ctx->nmvc.joints[1] = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.joints[2] = (*sram_data >> 16) & 0xFF;
	sram_data += 4;

	/* initialize mvd prob */
	/* 110 */
	frm_ctx->nmvc.comps[0].sign = (*sram_data) & 0xFF;
	frm_ctx->nmvc.comps[0].classes[0] = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[0].classes[1] = (*sram_data >> 16) & 0xFF;
	frm_ctx->nmvc.comps[0].classes[2] = (*sram_data >> 24) & 0xFF;
	sram_data++;

	frm_ctx->nmvc.comps[0].classes[3] = (*sram_data) & 0xFF;
	frm_ctx->nmvc.comps[0].classes[4] = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[0].classes[5] = (*sram_data >> 16) & 0xFF;
	frm_ctx->nmvc.comps[0].classes[6] = (*sram_data >> 24) & 0xFF;
	sram_data++;

	frm_ctx->nmvc.comps[0].classes[7] = (*sram_data) & 0xFF;
	frm_ctx->nmvc.comps[0].classes[8] = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[0].classes[9] = (*sram_data >> 16) & 0xFF;
	sram_data += 2;

	/* 111 */
	frm_ctx->nmvc.comps[1].sign = (*sram_data) & 0xFF;
	frm_ctx->nmvc.comps[1].classes[0] = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[1].classes[1] = (*sram_data >> 16) & 0xFF;
	frm_ctx->nmvc.comps[1].classes[2] = (*sram_data >> 24) & 0xFF;
	sram_data++;

	frm_ctx->nmvc.comps[1].classes[3] = (*sram_data) & 0xFF;
	frm_ctx->nmvc.comps[1].classes[4] = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[1].classes[5] = (*sram_data >> 16) & 0xFF;
	frm_ctx->nmvc.comps[1].classes[6] = (*sram_data >> 24) & 0xFF;
	sram_data++;

	frm_ctx->nmvc.comps[1].classes[7] = (*sram_data) & 0xFF;
	frm_ctx->nmvc.comps[1].classes[8] = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[1].classes[9] = (*sram_data >> 16) & 0xFF;
	sram_data += 2;

	/* 112 */
	frm_ctx->nmvc.comps[0].class0[0] = (*sram_data) & 0xFF;
	frm_ctx->nmvc.comps[0].bits[0] = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[0].bits[1] = (*sram_data >> 16) & 0xFF;
	frm_ctx->nmvc.comps[0].bits[2] = (*sram_data >> 24) & 0xFF;
	sram_data++;

	frm_ctx->nmvc.comps[0].bits[3] = (*sram_data) & 0xFF;
	frm_ctx->nmvc.comps[0].bits[4] = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[0].bits[5] = (*sram_data >> 16) & 0xFF;
	frm_ctx->nmvc.comps[0].bits[6] = (*sram_data >> 24) & 0xFF;
	sram_data++;

	frm_ctx->nmvc.comps[0].bits[7] = (*sram_data >> 0) & 0xFF;
	frm_ctx->nmvc.comps[0].bits[8] = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[0].bits[9] = (*sram_data >> 16) & 0xFF;
	sram_data += 2;

	/* 113 */
	frm_ctx->nmvc.comps[1].class0[0] = (*sram_data) & 0xFF;
	frm_ctx->nmvc.comps[1].bits[0] = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[1].bits[1] = (*sram_data >> 16) & 0xFF;
	frm_ctx->nmvc.comps[1].bits[2] = (*sram_data >> 24) & 0xFF;
	sram_data++;

	frm_ctx->nmvc.comps[1].bits[3] = (*sram_data) & 0xFF;
	frm_ctx->nmvc.comps[1].bits[4] = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[1].bits[5] = (*sram_data >> 16) & 0xFF;
	frm_ctx->nmvc.comps[1].bits[6] = (*sram_data >> 24) & 0xFF;
	sram_data++;

	frm_ctx->nmvc.comps[1].bits[7] = (*sram_data >> 0) & 0xFF;
	frm_ctx->nmvc.comps[1].bits[8] = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[1].bits[9] = (*sram_data >> 16) & 0xFF;
	sram_data += 2;

	/* 114 */
	frm_ctx->nmvc.comps[0].class0_fp[0][0] = (*sram_data) & 0xFF;
	frm_ctx->nmvc.comps[0].class0_fp[0][1] = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[0].class0_fp[0][2] = (*sram_data >> 16) & 0xFF;
	frm_ctx->nmvc.comps[0].class0_fp[1][0] = (*sram_data >> 24) & 0xFF;
	sram_data++;

	frm_ctx->nmvc.comps[0].class0_fp[1][1] = (*sram_data) & 0xFF;
	frm_ctx->nmvc.comps[0].class0_fp[1][2] = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[0].fp[0] = (*sram_data >> 16) & 0xFF;
	frm_ctx->nmvc.comps[0].fp[1] = (*sram_data >> 24) & 0xFF;
	sram_data++;

	frm_ctx->nmvc.comps[0].fp[2] = (*sram_data) & 0xFF;
	frm_ctx->nmvc.comps[0].class0_hp = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[0].hp = (*sram_data >> 16) & 0xFF;
	sram_data += 2;

	/* 115 */
	frm_ctx->nmvc.comps[1].class0_fp[0][0] = (*sram_data) & 0xFF;
	frm_ctx->nmvc.comps[1].class0_fp[0][1] = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[1].class0_fp[0][2] = (*sram_data >> 16) & 0xFF;
	frm_ctx->nmvc.comps[1].class0_fp[1][0] = (*sram_data >> 24) & 0xFF;
	sram_data++;

	frm_ctx->nmvc.comps[1].class0_fp[1][1] = (*sram_data) & 0xFF;
	frm_ctx->nmvc.comps[1].class0_fp[1][2] = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[1].fp[0] = (*sram_data >> 16) & 0xFF;
	frm_ctx->nmvc.comps[1].fp[1] = (*sram_data >> 24) & 0xFF;
	sram_data++;

	frm_ctx->nmvc.comps[1].fp[2] = (*sram_data) & 0xFF;
	frm_ctx->nmvc.comps[1].class0_hp = (*sram_data >> 8) & 0xFF;
	frm_ctx->nmvc.comps[1].hp = (*sram_data >> 16) & 0xFF;
	sram_data += 2;

	/* initialize uv_mod_prob */
	for (idx = 0; idx < 10; idx++) {
		frm_ctx->uv_mode_prob[idx][0] = (*sram_data) & 0xFF;
		frm_ctx->uv_mode_prob[idx][1] = (*sram_data >> 8) & 0xFF;
		frm_ctx->uv_mode_prob[idx][2] = (*sram_data >> 16) & 0xFF;
		frm_ctx->uv_mode_prob[idx][3] = (*sram_data >> 24) & 0xFF;
		sram_data++;

		frm_ctx->uv_mode_prob[idx][4] = (*sram_data) & 0xFF;
		frm_ctx->uv_mode_prob[idx][5] = (*sram_data >> 8) & 0xFF;
		frm_ctx->uv_mode_prob[idx][6] = (*sram_data >> 16) & 0xFF;
		frm_ctx->uv_mode_prob[idx][7] = (*sram_data >> 24) & 0xFF;
		sram_data++;

		frm_ctx->uv_mode_prob[idx][8] = (*sram_data) & 0xFF;
		sram_data += 2;
	}
	sram_data += 8;

	/* initialize partition prob */
	for (a = 0; a < 16; a++) {
		frm_ctx->partition_prob[a][0] = (*sram_data) & 0xFF;
		frm_ctx->partition_prob[a][1] = (*sram_data >> 8) & 0xFF;
		frm_ctx->partition_prob[a][2] = (*sram_data >> 16) & 0xFF;
		sram_data++;
	}

	/* initialize inter_mode prob */
	for (a = 0; a < 7; a++) {
		frm_ctx->inter_mode_probs[a][0] = (*sram_data) & 0xFF;
		frm_ctx->inter_mode_probs[a][1] = (*sram_data >> 8) & 0xFF;
		frm_ctx->inter_mode_probs[a][2] = (*sram_data >> 16) & 0xFF;
		sram_data++;
	}

	/* initialize skip prob */
	frm_ctx->skip_probs[0] = (*sram_data) & 0xFF;
	frm_ctx->skip_probs[1] = (*sram_data >> 8) & 0xFF;
	frm_ctx->skip_probs[2] = (*sram_data >> 16) & 0xFF;
	sram_data++;

	/* initialize tx prob */
	frm_ctx->tx_probs.p8x8[0][0] = *sram_data & 0xFF;
	sram_data++;
	frm_ctx->tx_probs.p8x8[1][0] = *sram_data & 0xFF;
	sram_data++;

	frm_ctx->tx_probs.p16x16[0][0] = *sram_data & 0xFF;
	frm_ctx->tx_probs.p16x16[0][1] = (*sram_data >> 8) & 0xFF;
	sram_data++;

	frm_ctx->tx_probs.p16x16[1][0] = *sram_data & 0xFF;
	frm_ctx->tx_probs.p16x16[1][1] = (*sram_data >> 8) & 0xFF;
	sram_data++;

	frm_ctx->tx_probs.p32x32[0][0] = *sram_data & 0xFF;
	frm_ctx->tx_probs.p32x32[0][1] = (*sram_data >> 8) & 0xFF;
	frm_ctx->tx_probs.p32x32[0][2] = (*sram_data >> 16) & 0xFF;
	sram_data++;

	frm_ctx->tx_probs.p32x32[1][0] = *sram_data & 0xFF;
	frm_ctx->tx_probs.p32x32[1][1] = (*sram_data >> 8) & 0xFF;
	frm_ctx->tx_probs.p32x32[1][2] = (*sram_data >> 16) & 0xFF;
	sram_data++;

	/* initialize intra_inter prob */
	frm_ctx->intra_inter_prob[0] = *sram_data & 0xFF;
	frm_ctx->intra_inter_prob[1] = (*sram_data >> 8) & 0xFF;
	frm_ctx->intra_inter_prob[2] = (*sram_data >> 16) & 0xFF;
	frm_ctx->intra_inter_prob[3] = (*sram_data >> 24) & 0xFF;

	sram_data += 2;
}

void vp9_get_counts_tbl(unsigned long working_buf, struct frame_count *counts)
{
	int a, b, c, d, e;
	int ii, tx;
	unsigned int *sram_data = (unsigned int *)(working_buf);

	/* eob_branch */
	ii = 0;
	tx = 0;
	a = 0;
	b = 0;
	c = 0;
	d = 0;
	while (1) {
		counts->eob_branch[tx][a][b][c][d] = sram_data[ii];
		if (c == 0 && d == 2)
			ii += 2;
		else if (c == 5 && d == 5 && c == 5)
			ii += 3;
		else
			ii++;

		d++;
		if (d == (c == 0 ? 3 : 6)) {
			d = 0;
			c++;
		}
		if (c == 6) {
			c = 0;
			b++;
		}
		if (b == 2) {
			b = 0;
			a++;
		}
		if (a == 2) {
			a = 0;
			tx++;
		}
		if (tx == 4)
			break;
	}

	sram_data += 256*4;

	/* coef */
	ii = 0;
	tx = 0;
	a = 0;
	b = 0;
	c = 0;
	d = 0;
	e = 0;
	while (1) {
		counts->coef[tx][a][b][c][d][e] = sram_data[ii];
		ii++;

		e++;
		if (e == 4) {
			e = 0;
			d++;
		}
		if (d == (c == 0 ? 3 : 6)) {
			d = 0;
			c++;
		}
		if (c == 6) {
			c = 0;
			b++;
		}
		if (b == 2) {
			b = 0;
			a++;
		}
		if (a == 2) {
			a = 0;
			tx++;
		}
		if (tx == 4)
			break;
	}

	sram_data += 4 * (512 + 16);

	/* intra_inter[4][2] */
	memcpy(counts->intra_inter, sram_data, 4*2*4);
	sram_data += 2*4;

	/* comp_inter[5][2] */
	memcpy(counts->comp_inter, sram_data, 10*4);
	sram_data += 10 + 2;

	/* comp_ref[5][2] */
	memcpy(counts->comp_ref, sram_data, 10*4);
	sram_data += 10 + 2;

	/* single_ref[5][2][2] */
	memcpy(counts->single_ref, sram_data, 20*4);
	sram_data += 20;

	/* inter_mode[7][4] */
	memcpy(counts->inter_mode, sram_data, 7*4*4);
	sram_data += 7*4;

	/* y_mode[10][4] */
	for (a = 0; a < 4; a++) {
		memcpy(counts->y_mode[a], sram_data, 10*4);
		sram_data += 10 + 2;
	}

	/* uv_mode[10][10] */
	memcpy(counts->uv_mode, sram_data, 10*10*4);
	sram_data += 10*10;

	/* partition[16][4] */
	memcpy(counts->partition, sram_data, 16*4*4);
	sram_data += 16*4;

	/* switchable_interp[4][3] */
	for (a = 0; a < 4; a++) {
		memcpy(counts->switchable_interp[a], sram_data, 3*4);
		sram_data += 4;
	}

	/* tx.p8x8[2][2] */
	memcpy(counts->tx.p8x8, sram_data, 4*4);
	sram_data += 4;

	/* tx.p16x16[2][3] */
	for (a = 0; a < 2; a++) {
		memcpy(counts->tx.p16x16[a], sram_data, 3*4);
		sram_data += 4;
	}

	/* tx.p32x32[2][4] */
	memcpy(counts->tx.p32x32, sram_data, 8*4);
	sram_data += 8;

	/* skip[3][2] */
	for (a = 0; a < 3; a++) {
		memcpy(counts->skip[a], sram_data, 2*4);
		sram_data += 4;
	}

	/* mv.joint[4] */
	memcpy(counts->mv.joints, sram_data, 4*4);
	sram_data += 4;

	/* mv.comps[0].sign[2] */
	memcpy(counts->mv.comps[0].sign, sram_data, 2*4);
	sram_data += 2;

	/* mv.comps[0].class0[2] */
	memcpy(counts->mv.comps[0].class0, sram_data, 2*4);
	sram_data += 2;

	/* mv.comps[0].classes[11] */
	memcpy(counts->mv.comps[0].classes, sram_data, 11*4);
	sram_data += 12;

	/* mv.comps[0].bits[10][2] */
	memcpy(counts->mv.comps[0].bits, sram_data, 10*2*4);
	sram_data += 10*2 + 4;

	/* mv.comps[0].class0_fp[2][4] */
	memcpy(counts->mv.comps[0].class0_fp, sram_data, 2*4*4);
	sram_data += 2*4;

	/* mv.comps[0].fp[4] */
	memcpy(counts->mv.comps[0].fp, sram_data, 4*4);
	sram_data += 4;

	/* mv.comps[0].class0_hp[2] */
	memcpy(counts->mv.comps[0].class0_hp, sram_data, 2*4);
	sram_data += 2;

	/* mv.comps[0].hp[2] */
	memcpy(counts->mv.comps[0].hp, sram_data, 2*4);
	sram_data += 2;

	/* mv.comps[1].sign[2] */
	memcpy(counts->mv.comps[1].sign, sram_data, 2*4);
	sram_data += 2;

	/* mv.comps[1].class0[2] */
	memcpy(counts->mv.comps[1].class0, sram_data, 2*4);
	sram_data += 2;

	/* mv.comps[1].classes[11] */
	memcpy(counts->mv.comps[1].classes, sram_data, 11*4);
	sram_data += 12;

	/* mv.comps[1].bits[10][2] */
	memcpy(counts->mv.comps[1].bits, sram_data, 10*2*4);
	sram_data += 10*2 + 4;

	/* mv.comps[1].class0_fp[2][4] */
	memcpy(counts->mv.comps[1].class0_fp, sram_data, 2*4*4);
	sram_data += 2*4;

	/* mv.comps[1].fp[4] */
	memcpy(counts->mv.comps[1].fp, sram_data, 4*4);
	sram_data += 4;

	/* mv.comps[1].class0_hp[2] */
	memcpy(counts->mv.comps[1].class0_hp, sram_data, 2*4);
	sram_data += 2;

	/* mv.comps[1].hp[2] */
	memcpy(counts->mv.comps[1].hp, sram_data, 2*4);
	sram_data += 2;
}


bool vp9_check_proc(struct vdec_vp9_inst *inst)
{
	struct vdec_vp9_vpu_drv *drv = inst->vpu.drv;
	bool ret = false;
	struct vp9_uncompressed_hdr *hdr = &drv->uncompressed_hdr;

	mtk_vcodec_debug_enter(inst);

	if (drv->show_exist) {
		vp9_swap_frm_bufs(inst);
		mtk_vcodec_debug(inst, "Decode Ok @%d (show_exist)",
				 drv->frm_num);
		drv->frm_num++;
		return true;
	}

	ret = vp9_wait_dec_end(inst);
	if (!ret) {
		mtk_vcodec_err(inst, "Decode NG, Decode Timeout @[%d]",
			       drv->frm_num);
		return false;
	}

	if (0 != vp9_dec_vpu_end(inst)) {
		mtk_vcodec_err(inst, "vp9_dec_vpu_end failed");
		return false;
	}

	/* Compare Prob & Count */
	if (hdr->refresh_frm_context)
		vp9_get_probs_tbl(drv->prob_tbl_buf.va, &drv->fc);

	if (!hdr->err_res_mode && !hdr->frm_parallel_dec_mode)
		vp9_get_counts_tbl(drv->count_tbl_buf.va, &drv->counts);

	mtk_vcodec_debug(inst, "%d %d %d sizeof(hdr)=%d", hdr->profile,
			 hdr->err_res_mode, hdr->frm_parallel_dec_mode,
			 sizeof(struct vp9_uncompressed_hdr));

	if (!hdr->err_res_mode && !hdr->frm_parallel_dec_mode) {
		vp9_adapt_coef_probs(drv);
		if (!vp9_is_intra_only(drv)) {
			vp9_adapt_mode_probs(drv);
			vp9_adapt_mv_probs(drv, hdr->allow_high_prec_mv);
		}
	}

	if (hdr->refresh_frm_context)
		drv->frame_contexts[hdr->frm_context_idx] = drv->fc;

	drv->last_width = hdr->width;
	drv->last_height = hdr->height;

	if (!hdr->show_exist)
		drv->last_show_frm = hdr->show_frm;

	drv->frm_bufs[drv->new_fb_idx].buf.frm_num = drv->frm_num;


	vp9_swap_frm_bufs(inst);
	mtk_vcodec_debug(inst, "Decode Ok @%d (%d/%d)", drv->frm_num,
		     inst->frm_hdr.width, inst->frm_hdr.height);

	drv->frm_num++;

	mtk_vcodec_debug_leave(inst);

	return true;
}

int vp9_get_sf_ref_fb(struct vdec_vp9_inst *inst)
{
	int i;
	struct mtk_vcodec_mem *mem = NULL;
	struct vdec_vp9_vpu_drv *drv = inst->vpu.drv;

	for (i = 0; i < VP9_MAX_FRM_BUFF_NUM - 1; i++) {
		if (inst->work_buf.sf_ref_buf[i].base_y.va &&
		    drv->sf_ref_fb[i].used == 0) {
			return i;
		}
	}

	for (i = 0; i < VP9_MAX_FRM_BUFF_NUM - 1; i++) {
		if (inst->work_buf.sf_ref_buf[i].base_y.va == NULL)
			break;
	}

	if (i == VP9_MAX_FRM_BUFF_NUM - 1) {
		mtk_vcodec_err(inst, "List Full");
		return -1;
	}

	mem = &inst->work_buf.sf_ref_buf[i].base_y;
	mem->size = inst->work_buf.frmbuf_width *
		    inst->work_buf.frmbuf_height;

	if (mtk_vcodec_mem_alloc(inst->ctx, mem)) {
		mtk_vcodec_err(inst, "Cannot allocate sf_ref_buf y_buf");
		return -1;
	}
	drv->sf_ref_fb[i].fb.base_y.va =
				inst->work_buf.sf_ref_buf[i].base_y.va;
	drv->sf_ref_fb[i].fb.base_y.dma_addr =
				inst->work_buf.sf_ref_buf[i].base_y.dma_addr;
	drv->sf_ref_fb[i].fb.base_y.size =
				inst->work_buf.sf_ref_buf[i].base_y.size;

	mem = &inst->work_buf.sf_ref_buf[i].base_c;

	mem->size = inst->work_buf.frmbuf_width *
		    inst->work_buf.frmbuf_height / 2;

	if (mtk_vcodec_mem_alloc(inst->ctx, mem)) {
		mtk_vcodec_err(inst, "Cannot allocate sf_ref_buf c_buf");
		return -1;
	}
	drv->sf_ref_fb[i].fb.base_c.va =
				inst->work_buf.sf_ref_buf[i].base_c.va;
	drv->sf_ref_fb[i].fb.base_c.dma_addr =
				inst->work_buf.sf_ref_buf[i].base_c.dma_addr;
	drv->sf_ref_fb[i].fb.base_c.size =
				inst->work_buf.sf_ref_buf[i].base_c.size;

	drv->sf_ref_fb[i].used = 0;
	drv->sf_ref_fb[i].idx = i;

	return i;
}

bool vp9_free_sf_ref_fb(struct vdec_vp9_inst *inst, struct vdec_fb *fb)
{
	struct vp9_sf_ref_fb *sf_ref_fb =
		container_of(fb, struct vp9_sf_ref_fb, fb);

	sf_ref_fb->used = 0;

	return true;
}

void vp9_free_all_sf_ref_fb(struct vdec_vp9_inst *inst)
{
	int i;
	struct vdec_vp9_vpu_drv *drv = inst->vpu.drv;

	for (i = 0; i < VP9_MAX_FRM_BUFF_NUM - 1; i++) {
		if (inst->work_buf.sf_ref_buf[i].base_y.va) {
			mtk_vcodec_mem_free(inst->ctx,
				    &inst->work_buf.sf_ref_buf[i].base_y);
			mtk_vcodec_mem_free(inst->ctx,
				    &inst->work_buf.sf_ref_buf[i].base_c);
			drv->sf_ref_fb[i].used = 0;
		}
	}
}

bool vp9_is_sf_ref_fb(struct vdec_vp9_inst *inst, struct vdec_fb *fb)
{
	int i;
	struct vdec_vp9_vpu_drv *drv = inst->vpu.drv;

	for (i = 0; i < VP9_MAX_FRM_BUFF_NUM - 1; i++) {
		if (fb == &drv->sf_ref_fb[i].fb)
			break;
	}

	if (i == VP9_MAX_FRM_BUFF_NUM - 1)
		return false;

	return true;
}

bool vp9_is_last_sub_frm(struct vdec_vp9_inst *inst)
{
	struct vdec_vp9_vpu_drv *drv = inst->vpu.drv;

	if (drv->sf_frm_cnt <= 0 || drv->sf_frm_idx == drv->sf_frm_cnt)
		return true;

	return false;
}

bool vp9_add_to_fb_disp_list(struct vdec_vp9_inst *inst,
			     struct vdec_fb *fb)
{
	struct vdec_fb_node *node;

	if (!fb)
		return false;

	node = list_first_entry_or_null(&inst->available_fb_node_list,
					struct vdec_fb_node, list);
	if (node) {
		node->fb = fb;
		list_move_tail(&node->list, &inst->fb_disp_list);
	} else {
		mtk_vcodec_debug(inst, "List Full");
		return false;
	}

	mtk_vcodec_debug_leave(inst);

	return true;
}

struct vdec_fb *vp9_rm_from_fb_disp_list(struct vdec_vp9_inst
		*inst)
{
	struct vdec_fb_node *node;
	struct vdec_fb *fb = NULL;

	node = list_first_entry_or_null(&inst->fb_disp_list,
					struct vdec_fb_node, list);
	if (node) {
		fb = (struct vdec_fb *)node->fb;
		fb->status |= FB_ST_DISPLAY;
		list_move_tail(&node->list, &inst->available_fb_node_list);
		mtk_vcodec_debug(inst, "[FB] get disp fb %p st=%d",
				 node->fb, fb->status);
	} else
		mtk_vcodec_debug(inst, "[FB] there is no free fb");

	mtk_vcodec_debug_leave(inst);

	return fb;
}

bool vp9_add_to_fb_use_list(struct vdec_vp9_inst *inst,
			    struct vdec_fb *fb)
{
	struct vdec_fb_node *node;

	if (!fb)
		return false;

	node = list_first_entry_or_null(&inst->available_fb_node_list,
					struct vdec_fb_node, list);
	if (node) {
		node->fb = fb;
		list_move_tail(&node->list, &inst->fb_use_list);
	} else {
		mtk_vcodec_debug(inst, "No free fb node");
		return false;
	}

	mtk_vcodec_debug_leave(inst);

	return true;
}

struct vdec_fb *vp9_rm_from_fb_use_list(struct vdec_vp9_inst
					*inst, unsigned long addr)
{
	struct vdec_fb *fb = NULL;
	struct vdec_fb_node *node;

	list_for_each_entry(node, &inst->fb_use_list, list) {
		fb = (struct vdec_fb *)node->fb;
		if (fb->base_y.va == addr) {
			list_move_tail(&node->list,
				       &inst->available_fb_node_list);
			break;
		}
	}

	mtk_vcodec_debug_leave(inst);
	return fb;
}


bool vp9_add_to_fb_free_list(struct vdec_vp9_inst *inst,
			     struct vdec_fb *fb)
{
	struct vdec_fb_node *node;

	node = list_first_entry_or_null(&inst->available_fb_node_list,
					struct vdec_fb_node, list);
	if (node) {
		node->fb = fb;
		list_move_tail(&node->list, &inst->fb_free_list);
	} else
		mtk_vcodec_debug(inst, "No free fb node");

	mtk_vcodec_debug_leave(inst);

	return true;
}


struct vdec_fb *vp9_rm_from_fb_free_list(struct vdec_vp9_inst
		*inst)
{
	struct vdec_fb_node *node;
	struct vdec_fb *fb = NULL;

	node = list_first_entry_or_null(&inst->fb_free_list,
					struct vdec_fb_node, list);
	if (node) {
		fb = (struct vdec_fb *)node->fb;
		fb->status |= FB_ST_FREE;
		list_move_tail(&node->list, &inst->available_fb_node_list);
		mtk_vcodec_debug(inst, "[FB] get free fb %p st=%d",
				 node->fb, fb->status);
	} else
		mtk_vcodec_debug(inst, "[FB] there is no free fb");

	mtk_vcodec_debug_leave(inst);

	return fb;
}

bool vp9_fb_use_list_to_fb_free_list(struct vdec_vp9_inst *inst)
{

	struct vdec_fb_node *node, *tmp;

	list_for_each_entry_safe(node, tmp, &inst->fb_use_list, list)
		list_move_tail(&node->list, &inst->fb_free_list);

	mtk_vcodec_debug_leave(inst);
	return true;
}

void vp9_reset(struct vdec_vp9_inst *inst)
{
	vp9_fb_use_list_to_fb_free_list(inst);

	vp9_free_all_sf_ref_fb(inst);
	inst->vpu.drv->sf_next_ref_fb_idx = vp9_get_sf_ref_fb(inst);

	if (0 != vp9_dec_vpu_reset(inst))
		mtk_vcodec_debug(inst, "vp9_dec_vpu_reset failed");

	vp9_setup_buf(inst);
}
