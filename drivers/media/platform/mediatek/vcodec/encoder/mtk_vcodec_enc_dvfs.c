// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2024 MediaTek Inc.
 */

#include <linux/list.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/types.h>
#include <linux/vmalloc.h>

#include "mtk_vcodec_enc_drv.h"
#include "mtk_vcodec_enc_dvfs.h"

#define MT8196_VENC_TPUT_CNT 6
#define MT8196_VENC_LARB_CNT 1
#define MT8196_VENC_LARB_HW_CNT (MT8196_VENC_LARB_CNT + 1)

void mtk_venc_dvfs_tbl_init(struct mtk_vcodec_enc_dev *dev)
{
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;
	unsigned int tput_cnt;
	unsigned int larb_cnt;
	unsigned int larb_hw_cnt;

	if (of_device_is_compatible(dev->plat_dev->dev.of_node,
				    "mediatek,mt8196-vcodec-enc")) {
		tput_cnt = MT8196_VENC_TPUT_CNT;
		larb_cnt = MT8196_VENC_LARB_CNT;
		larb_hw_cnt = MT8196_VENC_LARB_HW_CNT;
	} else {
		return;
	}

	venc_dvfs->venc_tput = vzalloc(tput_cnt *
				       sizeof(struct venc_dvfs_perf));
	if (!venc_dvfs->venc_tput)
		return;
	venc_dvfs->venc_tput_cnt = tput_cnt;

	venc_dvfs->venc_larb_bw = vzalloc(larb_cnt *
					  sizeof(struct venc_dvfs_larb_bw));
	if (!venc_dvfs->venc_larb_bw) {
		goto init_failed;
		return;
	}
	venc_dvfs->venc_larb_cnt = larb_cnt;

	venc_dvfs->venc_pc_bw = vzalloc(larb_hw_cnt *
					sizeof(struct venc_dvfs_pc_bw));
	if (!venc_dvfs->venc_pc_bw) {
		goto init_failed;
		return;
	}
	venc_dvfs->venc_larb_hw_cnt = larb_hw_cnt;

	venc_dvfs->dvfs_data_filled = false;
	return;

init_failed:
	mtk_venc_dvfs_tbl_deinit(dev);
	return;
}

void mtk_venc_dvfs_tbl_deinit(struct mtk_vcodec_enc_dev *dev)
{
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;

	if (venc_dvfs->venc_tput) {
		vfree(venc_dvfs->venc_tput);
		venc_dvfs->venc_tput = NULL;
	}

	if (venc_dvfs->venc_larb_bw) {
		vfree(venc_dvfs->venc_larb_bw);
		venc_dvfs->venc_larb_bw = NULL;
	}

	if (venc_dvfs->venc_pc_bw) {
		vfree(venc_dvfs->venc_pc_bw);
		venc_dvfs->venc_pc_bw = NULL;
	}
}

void mtk_venc_fill_dvfs_param(struct mtk_vcodec_enc_dev *dev,
			      unsigned int *data)
{
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;
	unsigned int *dvfs_data = data;
	unsigned int i;
	unsigned int offset = 0;

	if (!dvfs_data || venc_dvfs->dvfs_data_filled)
		return;

	for (i = 0; i < venc_dvfs->venc_tput_cnt; i++) {
		venc_dvfs->venc_tput[i].codec_fmt = dvfs_data[offset];
		venc_dvfs->venc_tput[i].config = dvfs_data[offset + 1];
		venc_dvfs->venc_tput[i].cy_per_mb = dvfs_data[offset + 2];
		venc_dvfs->venc_tput[i].mb_thresh = dvfs_data[offset + 3];
		venc_dvfs->venc_tput[i].base_freq = dvfs_data[offset + 4];
		venc_dvfs->venc_tput[i].bw_factor = dvfs_data[offset + 5];
		offset += 6;
	}

	for (i = 0; i < venc_dvfs->venc_larb_cnt; i++) {
		venc_dvfs->venc_larb_bw[i].larb_id = dvfs_data[offset];
		venc_dvfs->venc_larb_bw[i].larb_base_bw_r =
						dvfs_data[offset + 1];
		venc_dvfs->venc_larb_bw[i].larb_base_bw_w =
						dvfs_data[offset + 2];
		offset += 3;
	}

	for (i = 0; i < venc_dvfs->venc_larb_hw_cnt; i++) {
		venc_dvfs->venc_pc_bw[i].hw_id = dvfs_data[offset];
		venc_dvfs->venc_pc_bw[i].target_bw_r = dvfs_data[offset + 1];
		venc_dvfs->venc_pc_bw[i].target_bw_w = dvfs_data[offset + 2];
		venc_dvfs->venc_pc_bw[i].reg_offset = dvfs_data[offset + 3];
		offset += 4;
	}

	venc_dvfs->dvfs_data_filled = true;
}

static struct venc_dvfs_inst *mtk_venc_get_inst(struct mtk_vcodec_enc_ctx *ctx)
{
	struct list_head *item;
	struct venc_dvfs_inst *inst;
	struct mtk_vcodec_enc_dev *dev = ctx->dev;
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;

	list_for_each(item, &venc_dvfs->venc_dvfs_inst_list) {
		if (!item) {
			mtk_venc_dvfs_err(dev, "find null in item in list!");
			INIT_LIST_HEAD(&venc_dvfs->venc_dvfs_inst_list);
			return NULL;
		}
		inst = list_entry(item, struct venc_dvfs_inst, list);
		if (inst->id == ctx->id)
			return inst;
	}

	return NULL;
}

static void mtk_venc_get_cfg(struct venc_dvfs_inst *inst,
			     struct mtk_vcodec_enc_ctx *ctx)
{
	int i;
	struct mtk_vcodec_enc_dev *dev = ctx->dev;
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;
	u32 mb_per_sec = inst->width * inst->height / 256 * 30;
	unsigned int codec_fmt, mb_thresh;

	for (i = 0; i < venc_dvfs->venc_tput_cnt; i++) {
		codec_fmt = venc_dvfs->venc_tput[i].codec_fmt;
		mb_thresh = venc_dvfs->venc_tput[i].mb_thresh;
		mtk_venc_dvfs_debug(dev, 1, "cfg %d, fmt %x, mb %u",
				    i, codec_fmt, mb_thresh);
		mtk_venc_dvfs_debug(dev, 1, "t_fmt %u, t_mb %u",
				    inst->codec_fmt, mb_per_sec);
		if (codec_fmt == inst->codec_fmt &&
		    mb_per_sec <= mb_thresh) {
			inst->config = venc_dvfs->venc_tput[i].config;
			mtk_venc_dvfs_debug(dev, 1, "found cfg[%d] = %d",
					    i, venc_dvfs->venc_tput[i].config);
			return;
		}
	}

	if (i == venc_dvfs->venc_tput_cnt)
		inst->config = venc_dvfs->venc_tput[i - 1].config;
}

static int mtk_venc_add_inst(struct mtk_vcodec_enc_ctx *ctx)
{
	struct venc_dvfs_inst *new_inst;
	struct mtk_vcodec_enc_dev *dev = ctx->dev;
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;
	unsigned int fps;

	new_inst = vzalloc(sizeof(struct venc_dvfs_inst));
	if (!new_inst) {
		mtk_venc_dvfs_err(dev, "allocate inst mem failed!");
		return -1;
	}

	new_inst->id = ctx->id;
	new_inst->codec_fmt = ctx->q_data[MTK_Q_DATA_DST].fmt->fourcc;
	new_inst->yuv_fmt = ctx->q_data[MTK_Q_DATA_SRC].fmt->fourcc;
	fps = ctx->enc_params.framerate_num / ctx->enc_params.framerate_denom;
	new_inst->fps = ctx->enc_params.framerate_denom == 0 ? 0 : fps;
	new_inst->width = ctx->q_data[MTK_Q_DATA_SRC].visible_width;
	new_inst->height = ctx->q_data[MTK_Q_DATA_SRC].visible_height;
	new_inst->ctx = ctx;

	/* Calculate config */
	mtk_venc_get_cfg(new_inst, ctx);

	mtk_venc_dvfs_debug(dev, 1, "width %u, height %u, fps %d",
			    new_inst->width, new_inst->height, new_inst->fps);

	list_add_tail(&new_inst->list, &venc_dvfs->venc_dvfs_inst_list);
	return 0;
}

static bool mtk_venc_setting_changed(struct venc_dvfs_inst *inst,
				     struct mtk_vcodec_enc_ctx *ctx)
{
	if (inst->width != ctx->q_data[MTK_Q_DATA_SRC].visible_width ||
	    inst->height != ctx->q_data[MTK_Q_DATA_SRC].visible_height) {
		inst->width = ctx->q_data[MTK_Q_DATA_SRC].visible_width;
		inst->height = ctx->q_data[MTK_Q_DATA_SRC].visible_height;
		mtk_venc_get_cfg(inst, ctx);
		return true;
	}
	return false;
}

bool mtk_venc_need_update(struct mtk_vcodec_enc_ctx *ctx)
{
	struct venc_dvfs_inst *inst = 0;

	if (!ctx)
		return false;

	inst = mtk_venc_get_inst(ctx);
	if (!inst) {
		mtk_venc_add_inst(ctx);
		return true;
	}

	if (mtk_venc_setting_changed(inst, ctx))
		return true;

	return false;
}

bool mtk_venc_remove_update(struct mtk_vcodec_enc_ctx *ctx)
{
	struct venc_dvfs_inst *inst = 0;

	if (!ctx)
		return false;

	inst = mtk_venc_get_inst(ctx);
	if (!inst)
		return false;

	list_del(&inst->list);
	vfree(inst);

	return true;
}

static struct venc_dvfs_perf *mtk_venc_find_perf(struct venc_dvfs_inst *inst,
						 struct mtk_vcodec_enc_dev *dev)
{
	int i;
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;
	unsigned int codec_fmt, config;

	for (i = 0 ; i < venc_dvfs->venc_tput_cnt; i++) {
		codec_fmt = venc_dvfs->venc_tput[i].codec_fmt;
		config = venc_dvfs->venc_tput[i].config;
		mtk_venc_dvfs_debug(dev, 1, "%d ,fmt %u, perf fmt %u",
				    i, inst->codec_fmt, codec_fmt);

		if (inst->codec_fmt == codec_fmt &&
		    inst->config == config)
			return &venc_dvfs->venc_tput[i];
	}
	mtk_venc_dvfs_err(dev, "fmt %u cfg %d found no tput",
			  inst->codec_fmt, inst->config);

	return NULL;
}

/**
 * Calculate single instance freqency.
 * inst: target instance
 * dev: device
 * Return: hz
 */
#define DEFAULT_FREQ 100000000ULL
static u64 mtk_venc_calc_freq(struct venc_dvfs_inst *inst,
			      struct mtk_vcodec_enc_dev *dev)
{
	u64 freq;
	u32 mb_cnt;
	struct venc_dvfs_perf *perf = NULL;

	perf = mtk_venc_find_perf(inst, dev);

	if (perf) {
		mb_cnt = inst->width * inst->height / 256;
		freq = (u64)(mb_cnt * inst->fps * perf->cy_per_mb);
		mtk_venc_dvfs_debug(dev, 1, "w:%u, h:%u, fps: %d, mb %u",
				    inst->width, inst->height,
				    inst->fps, perf->cy_per_mb);
	} else {
		freq = DEFAULT_FREQ;
	}

	mtk_venc_dvfs_debug(dev, 1, "freq = %llu", freq);
	return freq;
}

static u64 mtk_venc_match_avail_freq(struct mtk_vcodec_enc_dev *dev, u64 freq)
{
	int i;
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;
	unsigned long match_freq = 0;

	match_freq = venc_dvfs->venc_freqs[0];

	for (i = 0; i < MAX_CODEC_FREQ_STEP - 1; i++) {
		mtk_venc_dvfs_debug(dev, 1, "i %d, freq %lu, in_freq %llu",
				    i, venc_dvfs->venc_freqs[i], freq);

		if (venc_dvfs->venc_freqs[i] < freq) {
			match_freq = venc_dvfs->venc_freqs[i];
		} else if (venc_dvfs->venc_freqs[i] >= freq) {
			match_freq = venc_dvfs->venc_freqs[i];
			break;
		}

		if (venc_dvfs->venc_freqs[i + 1] == 0)
			break;
	}

	mtk_venc_dvfs_debug(dev, 1, "match_freq %lu", match_freq);

	return match_freq;
}

static u32 mtk_venc_get_bw_factor(struct mtk_vcodec_enc_dev *dev)
{
	int i;
	struct list_head *item;
	struct venc_dvfs_inst *inst;
	u32 inst_bw_factor, target_bw_factor = 0;
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;
	u32 freq_sum = venc_dvfs->venc_dvfs_params.target_freq;
	u32 freq_scale = 1;
	unsigned int config, codec_fmt, base_freq, bw_factor;

	/*get encoder bw factor*/
	list_for_each(item, &venc_dvfs->venc_dvfs_inst_list) {
		if (!item) {
			mtk_venc_dvfs_err(dev, "find null in item in list!");
			INIT_LIST_HEAD(&venc_dvfs->venc_dvfs_inst_list);
			return 0;
		}
		inst = list_entry(item, struct venc_dvfs_inst, list);
		for (i = 0 ; i < venc_dvfs->venc_tput_cnt; i++) {
			config = venc_dvfs->venc_tput[i].config;
			codec_fmt = venc_dvfs->venc_tput[i].codec_fmt;
			if (inst->config == config &&
			    inst->codec_fmt == codec_fmt) {
				base_freq = venc_dvfs->venc_tput[i].base_freq;
				bw_factor = venc_dvfs->venc_tput[i].bw_factor;
				freq_scale = freq_sum * 100 / base_freq;
				inst_bw_factor = bw_factor * BW_FACTOR_8_BIT
					* BW_FACTOR_NONAFBC * freq_scale / 100;
				mtk_venc_dvfs_debug(dev, 1, "%d, %d, %d",
						    bw_factor,
						    base_freq,
						    freq_sum);
				mtk_venc_dvfs_debug(dev, 1, "%d, %d",
						    inst_bw_factor,
						    target_bw_factor);
				if (inst_bw_factor > target_bw_factor)
					target_bw_factor = inst_bw_factor;
			}
		}
	}

	return target_bw_factor;
}

void mtk_venc_update_freq(struct mtk_vcodec_enc_dev *dev)
{
	struct list_head *item;
	struct venc_dvfs_inst *inst;
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;
	u64 freq = 0;
	u64 freq_sum = 0;
	u32 target_bw_factor;

	if (list_empty(&venc_dvfs->venc_dvfs_inst_list)) {
		freq_sum = mtk_venc_match_avail_freq(dev, 0);
		venc_dvfs->venc_dvfs_params.freq_sum = (u32)freq_sum;
		venc_dvfs->venc_dvfs_params.target_freq = (u32)freq_sum;
		return;
	}

	list_for_each(item, &venc_dvfs->venc_dvfs_inst_list) {
		if (!item) {
			mtk_venc_dvfs_err(dev, "find null in item in list!");
			INIT_LIST_HEAD(&venc_dvfs->venc_dvfs_inst_list);
			return;
		}
		inst = list_entry(item, struct venc_dvfs_inst, list);
		freq = mtk_venc_calc_freq(inst, dev);

		freq_sum += freq;
	}
	mtk_venc_dvfs_debug(dev, 1, "freq_sum = %llu", freq_sum);

	venc_dvfs->venc_dvfs_params.freq_sum = freq_sum;
	freq_sum = mtk_venc_match_avail_freq(dev, freq_sum);

	venc_dvfs->venc_dvfs_params.target_freq = freq_sum;
	mtk_venc_dvfs_debug(dev, 1, "freq = %u",
			    venc_dvfs->venc_dvfs_params.target_freq);

	target_bw_factor = mtk_venc_get_bw_factor(dev);
	venc_dvfs->venc_dvfs_params.target_bw_factor = target_bw_factor;
	mtk_venc_dvfs_debug(dev, 1, "bw_factor = %u",
			    venc_dvfs->venc_dvfs_params.target_bw_factor);
}
