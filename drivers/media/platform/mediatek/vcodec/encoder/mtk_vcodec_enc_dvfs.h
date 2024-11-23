/* SPDX-License-Identifier: GPL-2.0*/
/*
 * Copyright (c) 2024 MediaTek Inc.
 */

#ifndef _MTK_VCODEC_ENC_DVFS_H_
#define _MTK_VCODEC_ENC_DVFS_H_

#include <linux/types.h>
#include <linux/list.h>

#include "../common/mtk_vcodec_cmn_drv.h"

struct mtk_vcodec_enc_ctx;
struct mtk_vcodec_enc_dev;

#define VENC_BW_DEBUG		0
#define MAX_CODEC_FREQ_STEP	10
#define MTK_VENC_PORT_NUM	128
#define MTK_VENC_LARB_NUM	10
#define BW_FACTOR_8_BIT 100
#define BW_FACTOR_DENOMINATOR 1000000
#define BW_FACTOR_NONAFBC 114

/* performance point per config */
struct venc_dvfs_perf {
	unsigned int codec_type;
	unsigned int codec_fmt;
	unsigned int config;
	unsigned int cy_per_mb;
	unsigned int mb_thresh;
	unsigned int base_freq;
	unsigned int bw_factor;
};

struct venc_dvfs_larb_bw {
	unsigned int larb_id;
	unsigned int larb_base_bw_r;
	unsigned int larb_base_bw_w;
	unsigned int target_bw;
};

struct venc_dvfs_pc_bw {
	unsigned int hw_id;
	unsigned int target_bw_r;
	unsigned int target_bw_w;
	unsigned int reg_offset;
};

/* dvfs policies  */
struct venc_dvfs_params {
	u8 codec_type;
	u32 freq_sum;
	u32 target_freq;
	u32 target_bw_factor;
};

/* instance info for dvfs */
struct venc_dvfs_inst {
	int id;
	u8 codec_type;
	u32 codec_fmt;
	u32 yuv_fmt;
	s32 fps;
	u32 width;
	u32 height;
	s32 config;
	struct list_head list;
	struct mtk_vcodec_enc_ctx *ctx;
};

struct mtk_vcodec_enc_dvfs {
	bool dvfs_data_filled;
	int venc_freq_cnt;
	int venc_larb_cnt;
	int venc_larb_hw_cnt;
	int venc_tput_cnt;
	unsigned long venc_freqs[MAX_CODEC_FREQ_STEP];

	struct clk *venc_mmdvfs_clk;
	struct venc_dvfs_params venc_dvfs_params;
	struct list_head venc_dvfs_inst_list;
	struct venc_dvfs_larb_bw *venc_larb_bw;
	struct venc_dvfs_pc_bw *venc_pc_bw;
	struct venc_dvfs_perf *venc_tput;
	struct icc_path *venc_qos_req[MTK_VENC_PORT_NUM];
};

#define mtk_venc_dvfs_debug(venc, level, fmt, args...)	\
do {	\
	if ((level) == 0)	\
		dev_err(&((venc)->plat_dev->dev),	\
			"[mtk_venc_dvfs] %s, %d: " fmt "\n",	\
			__func__, __LINE__, ##args);	\
} while (0)

#define mtk_venc_dvfs_err(venc, fmt, args...)	\
	dev_err(&((venc)->plat_dev->dev),	\
		"[mtk_venc_dvfs] %s, %d: " fmt "\n",	\
		__func__, __LINE__, ##args)

void mtk_venc_dvfs_tbl_init(struct mtk_vcodec_enc_dev *dev);
void mtk_venc_dvfs_tbl_deinit(struct mtk_vcodec_enc_dev *dev);

void mtk_venc_prepare_dvfs(struct mtk_vcodec_enc_dev *dev);
void mtk_venc_unprepare_dvfs(struct mtk_vcodec_enc_dev *dev);
void mtk_venc_prepare_emi_bw(struct mtk_vcodec_enc_dev *dev);

void mtk_venc_dvfs_begin_inst(struct mtk_vcodec_enc_ctx *ctx);
void mtk_venc_dvfs_end_inst(struct mtk_vcodec_enc_ctx *ctx);

void mtk_venc_pmqos_begin_inst(struct mtk_vcodec_enc_ctx *ctx);
void mtk_venc_pmqos_end_inst(struct mtk_vcodec_enc_ctx *ctx);
void mtk_venc_pmqos_begin_frame(struct mtk_vcodec_enc_ctx *ctx);

bool mtk_venc_need_update(struct mtk_vcodec_enc_ctx *ctx);
void mtk_venc_update_freq(struct mtk_vcodec_enc_dev *dev);
bool mtk_venc_remove_update(struct mtk_vcodec_enc_ctx *ctx);

void mtk_venc_fill_dvfs_param(struct mtk_vcodec_enc_dev *dev,
			      unsigned int *data);
#endif
