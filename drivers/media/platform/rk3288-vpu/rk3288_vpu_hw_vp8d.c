/*
 * Rockchip RK3288 VPU codec vp8 decode driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Zhichao Yu <zhichao.yu@rock-chips.com>
 *
 * Copyright (C) 2014 Google, Inc.
 *	Tomasz Figa <tfiga@chromium.org>
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include "rk3288_vpu_hw.h"
#include "rk3288_vpu_hw_vp8d.h"
#include "vpu/rk_vdpu_regs.h"

enum vp8_ref_frame {
	RECONSTRUCT_FRAME  = 0,
	REFERANCE_FRAME    = 1,
	GOLDEN_FRAME       = 2,
	ALTERNATIVE_FRAME  = 3,
};

/*
 * probs table with packed
 */
struct prob_table_private {
	u8 prob_mb_skip_false;
	u8 prob_intra;
	u8 prob_ref_last;
	u8 prob_ref_golden;
	u8 prob_segment[3];
	u8 packed0;

	u8 prob_luma_16x16_pred_mode[4];
	u8 prob_chroma_pred_mode[3];
	u8 packed1;

	/* mv prob */
	u8 prob_mv_context[2][VP8_MV_PROBS_PER_COMPONENT];
	u8 packed2[2];

	/* coeff probs */
	u8 prob_coeffs[4][8][3][11];
	u8 packed3[96];
};

#define DEC_8190_ALIGN_MASK	0x07U
#define CLIP3(l, h, v)		((v) < (l) ? (l) : ((v) > (h) ? (h) : (v)))

#define TAP(i, j)		HWIF_PRED_BC_TAP_ ## i ## _ ## j

static const u32 _tap_reg_id[8][4] = {
	{TAP(0, 0), TAP(0, 1), TAP(0, 2), TAP(0, 3)},
	{TAP(1, 0), TAP(1, 1), TAP(1, 2), TAP(1, 3)},
	{TAP(2, 0), TAP(2, 1), TAP(2, 2), TAP(2, 3)},
	{TAP(3, 0), TAP(3, 1), TAP(3, 2), TAP(3, 3)},
	{TAP(4, 0), TAP(4, 1), TAP(4, 2), TAP(4, 3)},
	{TAP(5, 0), TAP(5, 1), TAP(5, 2), TAP(5, 3)},
	{TAP(6, 0), TAP(6, 1), TAP(6, 2), TAP(6, 3)},
	{TAP(7, 0), TAP(7, 1), TAP(7, 2), TAP(7, 3)}
};

static const u32 mc_filter[8][6] = {
	{0, 0, 128, 0, 0, 0},
	{0, -6, 123, 12, -1, 0},
	{2, -11, 108, 36, -8, 1},
	{0, -9, 93, 50, -6, 0},
	{3, -16, 77, 77, -16, 3},
	{0, -6, 50, 93, -9, 0},
	{1, -8, 36, 108, -11, 2},
	{0, -1, 12, 123, -6, 0}
};

#define BASE(i)			HWIF_DCT_STRM ## i ## _BASE
static const u32 _dct_base_id[] = {
	HWIF_VP6HWPART2_BASE,
	BASE(1), BASE(2), BASE(3), BASE(4), BASE(5), BASE(6), BASE(7)
};

#define OFFSET(i)		HWIF_DCT ## i ## _START_BIT
static const u32 _dct_start_bit[] = {
	HWIF_STRM_START_BIT,
	OFFSET(1), OFFSET(2), OFFSET(3), OFFSET(4),
	OFFSET(5), OFFSET(6), OFFSET(7)
};

extern void rk3288_vpu_decode(struct rk3288_vpu_dev *vpu, const u32 *regs);

/* init vpu hw register */
static void rk3288_vp8_reg_init(struct rk_vdpu_regs *regs,
			struct rk3288_vpu_ctx *ctx)
{
	memset(regs->regs_base, 0, regs->regs_size * 4);

	rk_vdpu_regs_write(regs, HWIF_DEC_AXI_RD_ID, 0);
	rk_vdpu_regs_write(regs, HWIF_DEC_TIMEOUT_E, 1);
	rk_vdpu_regs_write(regs, HWIF_DEC_STRSWAP32_E, 1);
	rk_vdpu_regs_write(regs, HWIF_DEC_STRENDIAN_E, 1);
	rk_vdpu_regs_write(regs, HWIF_DEC_INSWAP32_E, 1);
	rk_vdpu_regs_write(regs, HWIF_DEC_OUTSWAP32_E, 1);

	rk_vdpu_regs_write(regs, HWIF_DEC_CLK_GATE_E, 1);
	rk_vdpu_regs_write(regs, HWIF_DEC_IN_ENDIAN, 1);
	rk_vdpu_regs_write(regs, HWIF_DEC_OUT_ENDIAN, 1);

	rk_vdpu_regs_write(regs, HWIF_DEC_OUT_TILED_E, 0);
	rk_vdpu_regs_write(regs, HWIF_DEC_MAX_BURST, 16);
	rk_vdpu_regs_write(regs, HWIF_DEC_SCMD_DIS, 0);
	rk_vdpu_regs_write(regs, HWIF_DEC_ADV_PRE_DIS, 0);
	rk_vdpu_regs_write(regs, HWIF_DEC_LATENCY, 0);
	rk_vdpu_regs_write(regs, HWIF_DEC_DATA_DISC_E, 0);

	rk_vdpu_regs_write(regs, HWIF_DEC_IRQ, 0);
	rk_vdpu_regs_write(regs, HWIF_DEC_AXI_WR_ID, 0);

	/* fix decode mode for vp8 */
	rk_vdpu_regs_write(regs, HWIF_DEC_MODE, 10);
}

int rk3288_vpu_vp8d_init(struct rk3288_vpu_ctx *ctx)
{
	int ret = 0;
	struct rk3288_vpu_dev *vpu = ctx->dev;
	struct rk_vdpu_regs  regs_st;
	struct rk_vdpu_regs *regs = &regs_st;
	size_t width = ctx->dst_fmt.width;
	size_t height = ctx->dst_fmt.height;
	u32 mb_width, mb_height;

	/* init register file */
	regs->regs_base = ctx->reg_params;
	regs->regs_size = (RK3288_REG_PARAMS_SIZE / 4);
	regs->regs_log  = 0;

	/*
	 * segment map table size calculation:
	 * segment_map_size = round_up((round_up(mb_width * mb_height, 4) >> 2), 64)
	 */
	mb_width = (width + 15) >> 4;
	mb_height = (height + 15) >> 4;
	ctx->hw.vp8d.segment_map_size =
			((((mb_width * mb_height + 3) >> 2) + 63) >> 6) * 64;

	/*
	 * In context init the dma buffer for segment map must be allocated.
	 * And the data in segment map buffer must be set to all zero.
	 */
	ctx->hw.vp8d.segment_map_vir = dma_alloc_coherent(vpu->dev,
			ctx->hw.vp8d.segment_map_size,
			&ctx->hw.vp8d.segment_map_dma, GFP_KERNEL);
	if (!ctx->hw.vp8d.segment_map_vir) {
		vpu_err("allocate segment map mem failed\n");
		ret = -ENOMEM;
		goto segment_map_failed;
	}
	memset(ctx->hw.vp8d.segment_map_vir, 0, ctx->hw.vp8d.segment_map_size);

	/*
	 * Allocate probability table buffer,
	 * total 1208 bytes, 4K page is far enough.
	 */
	ctx->hw.vp8d.prob_private_vir = dma_alloc_coherent(vpu->dev,
			sizeof(struct prob_table_private), &ctx->hw.vp8d.prob_private_dma, GFP_KERNEL);
	if (!ctx->hw.vp8d.prob_private_vir) {
		vpu_err("allocate prob table mem failed\n");
		ret = -ENOMEM;
		goto prob_table_failed;
	}

	/* init vpu register */
	rk3288_vp8_reg_init(regs, ctx);

	/* set probability table buffer address */
	rk_vdpu_regs_write(regs, HWIF_VP6HWPROBTBL_BASE, ctx->hw.vp8d.prob_private_dma);
	return ret;

prob_table_failed:
	dma_free_coherent(vpu->dev, ctx->hw.vp8d.segment_map_size,
			ctx->hw.vp8d.segment_map_vir, ctx->hw.vp8d.segment_map_dma);
segment_map_failed:
	return ret;
}

void rk3288_vpu_vp8d_exit(struct rk3288_vpu_ctx *ctx)
{
	struct rk3288_vpu_dev *vpu = ctx->dev;

	dma_free_coherent(vpu->dev, ctx->hw.vp8d.segment_map_size,
			ctx->hw.vp8d.segment_map_vir, ctx->hw.vp8d.segment_map_dma);

	dma_free_coherent(vpu->dev, sizeof(struct vp8d_prob_table),
			ctx->hw.vp8d.prob_private_vir, ctx->hw.vp8d.prob_private_dma);
}

static void rk3288_vp8d_prob_update(struct rk3288_vpu_ctx *ctx)
{
	u8 *dst;
	u32 i, j, k;
	struct vp8d_prob_table *probs = &ctx->hw.vp8d.prob_tbl;

	/* first probs */
	dst = (u8 *)ctx->hw.vp8d.prob_private_vir;

	dst[0] = probs->prob_mb_skip_false;
	dst[1] = probs->prob_intra;
	dst[2] = probs->prob_ref_last;
	dst[3] = probs->prob_ref_golden;
	dst[4] = probs->prob_segment[0];
	dst[5] = probs->prob_segment[1];
	dst[6] = probs->prob_segment[2];
	dst[7] = 0;

	dst += 8;
	dst[0] = probs->entropy.prob_luma_16x16_pred_mode[0];
	dst[1] = probs->entropy.prob_luma_16x16_pred_mode[1];
	dst[2] = probs->entropy.prob_luma_16x16_pred_mode[2];
	dst[3] = probs->entropy.prob_luma_16x16_pred_mode[3];
	dst[4] = probs->entropy.prob_chroma_pred_mode[0];
	dst[5] = probs->entropy.prob_chroma_pred_mode[1];
	dst[6] = probs->entropy.prob_chroma_pred_mode[2];
	dst[7] = 0;		/*unused */

	/* mv probs */
	dst += 8;
	dst[0] = probs->entropy.prob_mv_context[0][0];	/* is short */
	dst[1] = probs->entropy.prob_mv_context[1][0];
	dst[2] = probs->entropy.prob_mv_context[0][1];	/* sign */
	dst[3] = probs->entropy.prob_mv_context[1][1];
	dst[4] = probs->entropy.prob_mv_context[0][8 + 9];
	dst[5] = probs->entropy.prob_mv_context[0][9 + 9];
	dst[6] = probs->entropy.prob_mv_context[1][8 + 9];
	dst[7] = probs->entropy.prob_mv_context[1][9 + 9];
	dst += 8;
	for (i = 0; i < 2; ++i) {
		for (j = 0; j < 8; j += 4) {
			dst[0] = probs->entropy.prob_mv_context[i][j + 9 + 0];
			dst[1] = probs->entropy.prob_mv_context[i][j + 9 + 1];
			dst[2] = probs->entropy.prob_mv_context[i][j + 9 + 2];
			dst[3] = probs->entropy.prob_mv_context[i][j + 9 + 3];
			dst += 4;
		}
	}
	for (i = 0; i < 2; ++i) {
		dst[0] = probs->entropy.prob_mv_context[i][0 + 2];
		dst[1] = probs->entropy.prob_mv_context[i][1 + 2];
		dst[2] = probs->entropy.prob_mv_context[i][2 + 2];
		dst[3] = probs->entropy.prob_mv_context[i][3 + 2];
		dst[4] = probs->entropy.prob_mv_context[i][4 + 2];
		dst[5] = probs->entropy.prob_mv_context[i][5 + 2];
		dst[6] = probs->entropy.prob_mv_context[i][6 + 2];
		dst[7] = 0;	/*unused */
		dst += 8;
	}

	/* coeff probs (header part) */
	dst = (u8 *)ctx->hw.vp8d.prob_private_vir;
	dst += (8 * 7);
	for (i = 0; i < 4; ++i) {
		for (j = 0; j < 8; ++j) {
			for (k = 0; k < 3; ++k) {
				dst[0] = probs->entropy.prob_coeffs[i][j][k][0];
				dst[1] = probs->entropy.prob_coeffs[i][j][k][1];
				dst[2] = probs->entropy.prob_coeffs[i][j][k][2];
				dst[3] = probs->entropy.prob_coeffs[i][j][k][3];
				dst += 4;
			}
		}
	}

	/* coeff probs (footer part) */
	dst = (u8 *)ctx->hw.vp8d.prob_private_vir;
	dst += (8 * 55);
	for (i = 0; i < 4; ++i) {
		for (j = 0; j < 8; ++j) {
			for (k = 0; k < 3; ++k) {
				dst[0] = probs->entropy.prob_coeffs[i][j][k][4];
				dst[1] = probs->entropy.prob_coeffs[i][j][k][5];
				dst[2] = probs->entropy.prob_coeffs[i][j][k][6];
				dst[3] = probs->entropy.prob_coeffs[i][j][k][7];
				dst[4] = probs->entropy.prob_coeffs[i][j][k][8];
				dst[5] = probs->entropy.prob_coeffs[i][j][k][9];
				dst[6] = probs->entropy.prob_coeffs[i][j][k][10];
				dst[7] = 0;	/*unused */
				dst += 8;
			}
		}
	}
}

/*
 * Config loop filters
 */
static void rk3288_vp8d_cfg_lf(struct rk_vdpu_regs *regs,
			struct rk3288_vpu_ctx *ctx)
{
	struct vp8d_hw_params *hw_params = &ctx->hw.vp8d.hw_params;

	/* set loop filter */
	rk_vdpu_regs_write(regs, HWIF_FILT_TYPE, hw_params->loop_filter_type);
	rk_vdpu_regs_write(regs, HWIF_FILT_SHARPNESS, hw_params->loop_filter_sharpness);
	if (!hw_params->segmentation_enabled) {
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_0, hw_params->loop_filter_level);
	} else if (hw_params->segment_filter_mode) {
		/* absolute mode */
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_0, hw_params->segment_filter[0]);
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_1, hw_params->segment_filter[1]);
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_2, hw_params->segment_filter[2]);
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_3, hw_params->segment_filter[3]);
	} else {
		/* delta mode */
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_0, CLIP3(0, 63,
				hw_params->loop_filter_level + hw_params->segment_filter[0]));
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_1, CLIP3(0, 63,
				hw_params->loop_filter_level + hw_params->segment_filter[1]));
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_2, CLIP3(0, 63,
				hw_params->loop_filter_level + hw_params->segment_filter[2]));
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_3, CLIP3(0, 63,
				hw_params->loop_filter_level + hw_params->segment_filter[3]));
	}

	if (hw_params->mode_ref_lf_enabled) {
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_0, hw_params->mb_ref_lf_delta[0]);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_1, hw_params->mb_ref_lf_delta[1]);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_2, hw_params->mb_ref_lf_delta[2]);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_3, hw_params->mb_ref_lf_delta[3]);

		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_0, hw_params->mb_mode_lf_delta[0]);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_1, hw_params->mb_mode_lf_delta[1]);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_2, hw_params->mb_mode_lf_delta[2]);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_3, hw_params->mb_mode_lf_delta[3]);
	} else {
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_0, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_1, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_2, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_3, 0);

		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_0, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_1, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_2, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_3, 0);
	}
}

/*
 * set quantization parameters
 */
static void rk3288_vp8d_cfg_qp(struct rk_vdpu_regs *regs,
			struct rk3288_vpu_ctx *ctx)
{
	struct vp8d_hw_params *hw_params = &ctx->hw.vp8d.hw_params;

	if (!hw_params->segmentation_enabled) {
		rk_vdpu_regs_write(regs, HWIF_QUANT_0, hw_params->qp_y_ac);
	} else if (hw_params->segment_filter_mode){
		/* absolute mode */
		rk_vdpu_regs_write(regs, HWIF_QUANT_0, hw_params->segment_qp[0]);
		rk_vdpu_regs_write(regs, HWIF_QUANT_1, hw_params->segment_qp[1]);
		rk_vdpu_regs_write(regs, HWIF_QUANT_2, hw_params->segment_qp[2]);
		rk_vdpu_regs_write(regs, HWIF_QUANT_3, hw_params->segment_qp[3]);
	} else {
		/* delta mode */
		rk_vdpu_regs_write(regs, HWIF_QUANT_0, CLIP3(0, 127,
				hw_params->qp_y_ac + hw_params->segment_qp[0]));
		rk_vdpu_regs_write(regs, HWIF_QUANT_1, CLIP3(0, 127,
				hw_params->qp_y_ac + hw_params->segment_qp[1]));
		rk_vdpu_regs_write(regs, HWIF_QUANT_2, CLIP3(0, 127,
				hw_params->qp_y_ac + hw_params->segment_qp[2]));
		rk_vdpu_regs_write(regs, HWIF_QUANT_3, CLIP3(0, 127,
				hw_params->qp_y_ac + hw_params->segment_qp[3]));
	}
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_0, hw_params->qp_y_dc);
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_1, hw_params->qp_y2_dc);
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_2, hw_params->qp_y2_ac);
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_3, hw_params->qp_ch_dc);
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_4, hw_params->qp_ch_ac);
}

/*
 * Config mb control and dct partition regs
 */
static void rk3288_vp8d_cfg_partitions(struct rk_vdpu_regs *regs,
			struct rk3288_vpu_ctx *ctx)
{
	u32 i;
	u32 extra_bytes_packed = 0;
	u32 stream_buf_addr = ctx->src_buf[0];
	struct vp8d_hw_params *hw_params = &ctx->hw.vp8d.hw_params;

	/* key frame has extra 7 bytes after frame tag */
	if (hw_params->keyframe)
		extra_bytes_packed += 7;

	/* set control partition info */
	rk_vdpu_regs_write(regs, HWIF_VP6HWPART1_BASE,
				hw_params->control_partition_offset + stream_buf_addr);
	rk_vdpu_regs_write(regs, HWIF_STRM1_START_BIT,
				hw_params->control_partition_start_bits);
	rk_vdpu_regs_write(regs, HWIF_STREAM1_LEN,
				hw_params->control_partition_len);

	/* set dtc partition info */
	/* dct partition length */
	rk_vdpu_regs_write(regs, HWIF_STREAM_LEN, hw_params->dct_parts_len);
	vpu_debug(2, "dct_parts_len=%d\n", hw_params->dct_parts_len);
	/* number of dct partitions */
	rk_vdpu_regs_write(regs, HWIF_COEFFS_PART_AM,
				(hw_params->nbr_dct_partitions - 1));

	/* base addresses and bit offsets of dct partitions */
	for (i = 0; i < hw_params->nbr_dct_partitions; i++) {
		u32 tmp;
		u32 byte_offset;

		tmp = stream_buf_addr + extra_bytes_packed +
					hw_params->dct_partition_offsets[i];
		byte_offset = tmp & 0x7;
		rk_vdpu_regs_write(regs, _dct_base_id[i], tmp & 0xFFFFFFF8);
		rk_vdpu_regs_write(regs, _dct_start_bit[i], byte_offset * 8);
	}
}

void rk3288_vpu_vp8d_run(struct rk3288_vpu_ctx *ctx)
{
	struct rk_vdpu_regs  regs_st;
	struct rk_vdpu_regs *regs = &regs_st;
	struct rk3288_vpu_dev *vpu = ctx->dev;
	struct vp8d_hw_params *hw_params = &ctx->hw.vp8d.hw_params;
	size_t width = ctx->dst_fmt.width;
	size_t height = ctx->dst_fmt.height;
	u32 mb_width, mb_height;

	vpu_debug(1, "******width=%d, height=%d\n", width, height);

	/* init register file */
	regs->regs_base = ctx->reg_params;
	regs->regs_size = (RK3288_REG_PARAMS_SIZE / 4);
	regs->regs_log  = 0;

	/* reset segment_map buffer */
	if (hw_params->keyframe && ctx->hw.vp8d.segment_map_vir)
		memset(ctx->hw.vp8d.segment_map_vir, 0, ctx->hw.vp8d.segment_map_size);

	rk3288_vp8d_prob_update(ctx);

	/* set segment map address */
	rk_vdpu_regs_write(regs, HWIF_SEGMENT_BASE, ctx->hw.vp8d.segment_map_dma);

	/* set frame dimensions */
	mb_width = (width + 15) >> 4;
	mb_height = (height + 15) >> 4;
	vpu_debug(2, "width=%d, height=%d, mb_w=%d, mb_h=%d\n", width, height,
					mb_width, mb_height);
	rk_vdpu_regs_write(regs, HWIF_PIC_MB_WIDTH, mb_width & 0x1FF);
	rk_vdpu_regs_write(regs, HWIF_PIC_MB_HEIGHT_P, mb_height & 0xFF);
	rk_vdpu_regs_write(regs, HWIF_PIC_MB_W_EXT, mb_width >> 9);
	rk_vdpu_regs_write(regs, HWIF_PIC_MB_H_EXT, mb_height >> 8);
	rk_vdpu_regs_write(regs, HWIF_DEC_OUT_DIS, 0);

	/* set output frame buffer address */
	rk_vdpu_regs_write(regs, HWIF_DEC_OUT_BASE, ctx->dst_buf);

	vpu_debug(2, "dst=0x%x, ref=0x%x, golden=0x%x, alt=0x%x\n",
		ctx->dst_buf, ctx->ref_bufs[REFERANCE_FRAME],
		ctx->ref_bufs[GOLDEN_FRAME], ctx->ref_bufs[ALTERNATIVE_FRAME]);

	/* set reference frame address */
	if (hw_params->keyframe) {
		u32 uv_base = ctx->dst_buf + ((mb_width * mb_height) << 8);
		rk_vdpu_regs_write(regs, HWIF_REFER0_BASE, uv_base);
	} else {
		rk_vdpu_regs_write(regs, HWIF_REFER0_BASE, ctx->ref_bufs[REFERANCE_FRAME]);
	}

	/* set golden reference frame buffer address */
	rk_vdpu_regs_write(regs, HWIF_REFER4_BASE, ctx->ref_bufs[GOLDEN_FRAME]);
	rk_vdpu_regs_write(regs, HWIF_GREF_SIGN_BIAS, hw_params->ref_sign_bias[0]);

	/* set alternate reference frame buffer address */
	rk_vdpu_regs_write(regs, HWIF_REFER5_BASE, ctx->ref_bufs[ALTERNATIVE_FRAME]);
	rk_vdpu_regs_write(regs, HWIF_AREF_SIGN_BIAS, hw_params->ref_sign_bias[1]);

	rk_vdpu_regs_write(regs, HWIF_PIC_INTER_E, !hw_params->keyframe);
	rk_vdpu_regs_write(regs, HWIF_SKIP_MODE, !hw_params->coeff_skip_mode);
	vpu_debug(2, "keyframe=%d, coeff_skip_mode=%d\n", !hw_params->keyframe,
		!hw_params->coeff_skip_mode);

	/* config loop filters */
	rk3288_vp8d_cfg_lf(regs, ctx);

	rk_vdpu_regs_write(regs, HWIF_SEGMENT_E, hw_params->segmentation_enabled);
	rk_vdpu_regs_write(regs, HWIF_SEGMENT_UPD_E, hw_params->segmentation_map_update);
	rk_vdpu_regs_write(regs, HWIF_FILTERING_DIS, (hw_params->loop_filter_level == 0));

	/* full pell chroma mvs for VP8 version 3 */
	rk_vdpu_regs_write(regs, HWIF_CH_MV_RES, (hw_params->vp_version != 3));
	rk_vdpu_regs_write(regs, HWIF_BILIN_MC_E, (hw_params->vp_version & 0x3));

	/* first bool decoder status */
	rk_vdpu_regs_write(regs, HWIF_BOOLEAN_VALUE,
				(hw_params->bool_value >> 24) & (0xFFU));
	rk_vdpu_regs_write(regs, HWIF_BOOLEAN_RANGE,
				(hw_params->bool_range & (0xFFU)));

	/* set quantization parameters */
	rk3288_vp8d_cfg_qp(regs, ctx);

	/*
	 * prediction filter taps
	 * normal 6-tap filters
	 */
	if ((hw_params->vp_version & 0x03) == 0) {
		int i, j;

		for (i = 0; i < 8; i++) {
			for (j = 0; j < 4; j++)
				rk_vdpu_regs_write(regs, _tap_reg_id[i][j], mc_filter[i][j + 1]);
			if (i == 2) {
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_2_M1, mc_filter[i][0]);
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_2_4, mc_filter[i][5]);
			} else if (i == 4) {
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_4_M1, mc_filter[i][0]);
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_4_4, mc_filter[i][5]);
			} else if (i == 6) {
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_6_M1, mc_filter[i][0]);
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_6_4, mc_filter[i][5]);
			}
		}
	}

	/* config mb control and dct partition regs */
	rk3288_vp8d_cfg_partitions(regs, ctx);

	/* start the hardware */
	rk3288_vpu_decode(vpu, ctx->reg_params);
}
