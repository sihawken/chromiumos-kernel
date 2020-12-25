// SPDX-License-Identifier: GPL-2.0

#include <linux/module.h>
#include <linux/slab.h>
#include <linux/iommu.h>
#include <media/videobuf2-dma-contig.h>

#include "../vdec_drv_if.h"
#include "../mtk_vcodec_util.h"
#include "../mtk_vcodec_dec.h"
#include "../mtk_vcodec_intr.h"
#include "../vdec_vpu_if.h"
#include "../vdec_drv_base.h"
#include "../mtk_vcodec_msg_queue.h"

#define for_each_coef_probs_band(t, i, j, k) \
	for (t = 0; t < 4; t++) \
		for (i = 0; i < 2; i++) \
			for (j = 0; j < 2; j++) \
				for (k = 0; k < 6; k++)

#define HDR_FLAG(x) (!!((hdr)->flags & V4L2_VP9_FRAME_FLAG_##x))
#define LF_FLAG(x) (!!((lf)->flags & V4L2_VP9_LOOP_FILTER_FLAG_##x))
#define SEG_FLAG(x) (!!((seg)->flags & V4L2_VP9_SEGMENTATION_FLAG_##x))

/* vp9 prob tables footprint */
struct vp9_frame_ctx {
	struct {
		__u8 probs[6][3];
		__u8 padding[2];
	} coef_probs[4][2][2][6];

	__u8 y_mode_prob[4][16];
	__u8 switch_interp_prob[4][16];
	__u8 seg[32];  /* ignore */
	__u8 comp_inter_prob[16];
	__u8 comp_ref_prob[16];
	__u8 single_ref_prob[5][2];
	__u8 single_ref_prob_padding[6];

	__u8 joint[3];
	__u8 joint_padding[13];
	struct {
		__u8 sign;
		__u8 classes[10];
		__u8 padding[5];
	} sign_classes[2];
	struct {
		__u8 class0[1];
		__u8 bits[10];
		__u8 padding[5];
	} class0_bits[2];
	struct {
		__u8 class0_fp[2][3];
		__u8 fp[3];
		__u8 class0_hp;
		__u8 hp;
		__u8 padding[5];
	} class0_fp_hp[2];

	__u8 uv_mode_prob[10][16];
	__u8 uv_mode_prob_padding[2][16];

	__u8 partition_prob[16][4];

	__u8 inter_mode_probs[7][4];
	__u8 skip_probs[4];

	__u8 tx_p8x8[2][4];
	__u8 tx_p16x16[2][4];
	__u8 tx_p32x32[2][4];
	__u8 intra_inter_prob[8];
};

/* vp9 counts tables footprint */
struct vp9_frame_counts {
	union {
		struct {
			__u32 band_0[3];
			__u32 padding0[1];
			__u32 band_1_5[5][6];
			__u32 padding1[2];
		} eob_branch[4][2][2];
		__u32 eob_branch_space[256 * 4];
	};

	struct {
		__u32 band_0[3][4];
		__u32 band_1_5[5][6][4];
	} coef_probs[4][2][2];

	__u32 intra_inter[4][2];
	__u32 comp_inter[5][2];
	__u32 comp_inter_padding[2];
	__u32 comp_ref[5][2];
	__u32 comp_ref_padding[2];
	__u32 single_ref[5][2][2];
	__u32 inter_mode[7][4];
	__u32 y_mode[4][12];
	__u32 uv_mode[10][10];
	__u32 partition[16][4];
	__u32 switchable_interp[4][4];

	__u32 tx_p8x8[2][2];
	__u32 tx_p16x16[2][4];
	__u32 tx_p32x32[2][4];

	__u32 skip[3][4];

	__u32 joint[4];

	struct {
		__u32 sign[2];
		__u32 class0[2];
		__u32 classes[12];
		__u32 bits[10][2];
		__u32 padding[4];
		__u32 class0_fp[2][4];
		__u32 fp[4];
		__u32 class0_hp[2];
		__u32 hp[2];
	} mvcomp[2];

	__u32 reserved[126][4];
};

struct uncompressed_header {
	__u8 profile;
	__u8 last_frame_type;
	__u8 frame_type;

	__u8 last_show_frame;
	__u8 show_frame;
	__u8 error_resilient_mode;

	__u8 bit_depth;
	__u8 padding0[1];
	__u16 last_frame_width;
	__u16 last_frame_height;
	__u16 frame_width;
	__u16 frame_height;

	__u8 intra_only;
	__u8 reset_frame_context;
	__u8 ref_frame_sign_bias[4];
	__u8 allow_high_precision_mv;
	__u8 interpolation_filter;

	__u8 refresh_frame_context;
	__u8 frame_parallel_decoding_mode;
	__u8 frame_context_idx;

	/* loop_filter_params */
	__u8 loop_filter_level;
	__u8 loop_filter_sharpness;
	__u8 loop_filter_delta_enabled;
	__s8 loop_filter_ref_deltas[4];
	__s8 loop_filter_mode_deltas[2];

	/* quantization_params */
	__u8 base_q_idx;
	__s8 delta_q_y_dc;
	__s8 delta_q_uv_dc;
	__s8 delta_q_uv_ac;

	/* segmentation_params */
	__u8 segmentation_enabled;
	__u8 segmentation_update_map;
	__u8 segmentation_tree_probs[7];
	__u8 padding1[1];
	__u8 segmentation_temporal_udpate;
	__u8 segmentation_pred_prob[3];
	__u8 segmentation_update_data;
	__u8 segmentation_abs_or_delta_update;
	__u8 feature_enabled[8];
	__s16 feature_value[8][4];

	/* tile_info */
	__u8 tile_cols_log2;
	__u8 tile_rows_log2;
	__u8 padding2[2];

	__u16 uncompressed_header_size;
	__u16 header_size_in_bytes;

	/* LAT OUT, CORE IN */
	__u32 dequant[8][4];
};

/* LAT PARSE/USE/OUT, CORE IN/USE */
struct compressed_header {
	__u8 tx_mode;
	__u8 ref_mode;
	__u8 comp_fixed_ref;
	__u8 comp_var_ref[2];
	__u8 padding[3];
};

/*
 * max row: 4
 * max column: max-width / sb-width => 4096 / 64
 */
struct tiles {
	__u32 size[4][64];
	__u32 mi_rows[4];
	__u32 mi_cols[64];
	__u8 actual_rows;
	__u8 padding[7];
};

struct reference {
	__u16 frame_width;
	__u16 frame_height;
	/* unused? */
#if 1
	__u8 bit_depth;
	__u8 subsampling_x;
	__u8 subsampling_y;
	__u8 padding;
#endif
};

struct frame {
	struct uncompressed_header uh;
	struct compressed_header ch;
	struct tiles tiles;
	struct reference ref[3];
};

struct vp9_init_vsi {
	unsigned int architecture;
	unsigned int reserved;
	uint64_t core_vsi;
	/* default frame context's position in MicroP */
	uint64_t default_frame_ctx;
};

struct vp9_mem {
	union {
		uint64_t buf;
		dma_addr_t dma_addr;
	};
	union {
		size_t size;
		dma_addr_t dma_addr_end;
		uint64_t padding;
	};
};

struct vp9_bs {
	struct vp9_mem buf;
	struct vp9_mem frame;
};

struct vp9_fb {
	struct vp9_mem y;
	struct vp9_mem c;
};

struct vp9_state {
	int err;
	unsigned int full;
	unsigned int timeout;
	unsigned int perf;

	unsigned int crc[12];
};

/* exchange frame information between Main CPU and MicroP */
struct vp9_vsi {
	/* input buffer, used in LAT stage */
	struct vp9_bs bs;
	/* output/reference buffers, used in Core stage */
	struct vp9_fb fb;
	struct vp9_fb ref[3];

	struct vp9_mem mv[2];
	struct vp9_mem seg[2];
	struct vp9_mem tile;
	struct vp9_mem prob;
	struct vp9_mem counts;

	/* LAT stage's output, Core stage's input */
	struct vp9_mem ube;
	/* current frame's buffer position in UBE */
	struct vp9_mem trans;
	struct vp9_mem err_map;
	struct vp9_mem row_info;

	/* decoding parameters */
	struct frame frame;

	struct vp9_state state;

	unsigned char data[1024];
};

/*
 * per-frame context
 * contains vsi, pass it from lat to core
 */
struct vp9_per_frame_ctx {
	/* local vsi */
	struct vp9_vsi vsi;

	/* reference buffer index, pass to Core */
	u64 ref_idx[3];

	int seq;
	void *va;

	//unsigned char va[16];

	/* LAT/Core CRC ... */
	struct vp9_state state[2];
};

enum vp9_resolution_level {
	VP9_RES_NONE,
	VP9_RES_FHD,
	VP9_RES_4K,
	VP9_RES_8K,
};

struct vp9_ref {
	unsigned int width;
	unsigned int height;
};

struct vp9_instance {
	struct mtk_vcodec_ctx *ctx;
	struct vdec_vpu_inst vpu;

	int seq;
	unsigned char va[16];

	enum vp9_resolution_level level;

	/* for resolution change and get_pic_info */
	unsigned int width;
	unsigned int height;

	/* for last_frame_type */
	unsigned int frame_type;
	unsigned int irq;

	unsigned int show_frame;

	/* maintain vp9 reference frame state */
	struct vp9_ref dpb[VB2_MAX_FRAME];

	struct mtk_vcodec_mem bs;

	/*
	 * normal working buffers
	 * mv[0]/seg[0]/tile/prob/counts is used for LAT
	 * mv[1]/seg[1] is used for CORE
	 */
	struct mtk_vcodec_mem mv[2];
	struct mtk_vcodec_mem seg[2];
	struct mtk_vcodec_mem tile;
	struct mtk_vcodec_mem prob;
	struct mtk_vcodec_mem counts;

	/* 4 prob tables */
	struct vp9_frame_ctx frame_ctx[4];
	unsigned char dirty[4];

	/* MicroP vsi */
	union {
		struct vp9_init_vsi *init_vsi;
		struct vp9_vsi *vsi;
	};
	struct vp9_vsi *core_vsi;

	unsigned int crc[256][8];
};

/*
 * (2, (0, (1, 3)))
 * max level = 2
 */
static const signed char inter_mode_tree[6] = {
	-2, 2, 0, 4, -1, -3
};

/* max level = 6 */
static const signed char intra_mode_tree[18] = {
	0, 2, -9, 4, -1, 6, 8, 12, -2, 10, -4, -5, -3, 14, -8, 16, -6, -7
};

/* max level = 2 */
static const signed char partition_tree[6] = {
	0, 2, -1, 4, -2, -3
};

/* max level = 1 */
static const signed char switchable_interp_tree[4] = {
	0, 2, -1, -2
};

/* max level = 2 */
static const signed char mv_joint_tree[6] = {
	0, 2, -1, 4, -2, -3
};

/* max level = 6 */
static const signed char mv_class_tree[20] = {
	0, 2, -1, 4, 6, 8, -2, -3, 10, 12,
	-4, -5, -6, 14, 16, 18, -7, -8, -9, -10
};

/* max level = 0 */
static const signed char mv_class0_tree[2] = {
	0, -1
};

/* max level = 2 */
static const signed char mv_fp_tree[6] = {
	0, 2, -1, 4, -2, -3
};

static DEFINE_MUTEX(frame_ctx_lock);
static struct vp9_frame_ctx *default_frame_ctx;

static int vdec_vp9_slice_core_decode(struct mtk_vdec_lat_buf *lat_buf);

static struct device *vp9_instance_to_dev(struct vp9_instance *instance)
{
	return &instance->ctx->dev->plat_dev->dev;
}

static int vp9_init_default_frame_ctx(struct vp9_instance *instance)
{
	struct vp9_frame_ctx *remote_frame_ctx;
	struct vp9_frame_ctx *frame_ctx;
	struct mtk_vcodec_ctx *ctx;
	struct vdec_vpu_inst *vpu;
	struct vp9_init_vsi *vsi;

	ctx = instance->ctx;
	vpu = &instance->vpu;
	vsi = vpu->vsi;
	if (!ctx || !vsi) {
		mtk_vcodec_err(instance, "invalid ctx or vsi 0x%px 0x%px\n",
			ctx, vsi);
		return -EINVAL;
	}

	remote_frame_ctx = mtk_vcodec_fw_map_dm_addr(ctx->dev->fw_handler,
		(u32)vsi->default_frame_ctx);
	if (!remote_frame_ctx) {
		mtk_vcodec_err(instance, "failed to map default frame ctx\n");
		return -EINVAL;
	}

	mtk_vcodec_debug(instance, "map default frame ctx to 0x%px\n",
		remote_frame_ctx);

	mutex_lock(&frame_ctx_lock);

	/* already done */
	frame_ctx = default_frame_ctx;
	if (frame_ctx)
		goto out;

	frame_ctx = kmalloc(sizeof(*frame_ctx), GFP_KERNEL);
	if (!frame_ctx) {
		/* use this non-cached frame_ctx */
		default_frame_ctx = remote_frame_ctx;
		goto out;
	}
	memcpy_fromio(frame_ctx, remote_frame_ctx, sizeof(*frame_ctx));
	/* wmb */
	default_frame_ctx = frame_ctx;

out:
	mutex_unlock(&frame_ctx_lock);

	return 0;
}

static int vp9_alloc_working_buffer(struct vp9_instance *instance,
	struct vp9_vsi *vsi)
{
	struct mtk_vcodec_ctx *ctx = instance->ctx;
	enum vp9_resolution_level level;
	unsigned int max_w;
	unsigned int max_h;
	unsigned int w;
	unsigned int h;
	size_t size;
	int ret;
	int i;

	w = vsi->frame.uh.frame_width;
	h = vsi->frame.uh.frame_height;

	if (w > VCODEC_DEC_4K_CODED_WIDTH ||
		h > VCODEC_DEC_4K_CODED_HEIGHT) {
		/* 8K? */
		return -EINVAL;
	} else if (w > MTK_VDEC_MAX_W || h > MTK_VDEC_MAX_H) {
		/* 4K */
		level = VP9_RES_4K;
		max_w = VCODEC_DEC_4K_CODED_WIDTH;
		max_h = VCODEC_DEC_4K_CODED_HEIGHT;
	} else {
		/* FHD */
		level = VP9_RES_FHD;
		max_w = MTK_VDEC_MAX_W;
		max_h = MTK_VDEC_MAX_H;
	}

	if (level == instance->level)
		return 0;

	mtk_vcodec_debug(instance,
		"resolution level changed, from %u to %u, %ux%u",
		instance->level, level, w, h);

	ret = -ENOMEM;

	/*
	 * Lat-flush must wait core idle, otherwise core will
	 * use released buffers
	 */

	size = (((max_w + 63) / 64) * ((max_h + 63) / 64) + 2) * 576;
	for (i = 0; i < 2; i++) {
		if (instance->mv[i].va)
			mtk_vcodec_mem_free(ctx, &instance->mv[i]);
		instance->mv[i].size = size;
		if (mtk_vcodec_mem_alloc(ctx, &instance->mv[i]))
			goto err;
		pr_info("mv %u 0x%lx ~ 0x%lx size 0x%x\n",
			i, (unsigned long)instance->mv[i].dma_addr, (unsigned long)instance->mv[i].dma_addr + size, (unsigned int)size);
	}

	size = (((max_w + 63) / 64) * ((max_h + 63) / 64) * 32) + 256;
	for (i = 0; i < 2; i++) {
		if (instance->seg[i].va)
			mtk_vcodec_mem_free(ctx, &instance->seg[i]);
		instance->seg[i].size = size;
		if (mtk_vcodec_mem_alloc(ctx, &instance->seg[i]))
			goto err;
	}

	if (!instance->tile.va) {
		instance->tile.size = 256 * 16;
		if (mtk_vcodec_mem_alloc(ctx, &instance->tile))
			goto err;
	}

	if (!instance->prob.va) {
		instance->prob.size = 2560;
		if (mtk_vcodec_mem_alloc(ctx, &instance->prob))
			goto err;
	}

	if (!instance->counts.va) {
		instance->counts.size = 16384;
		if (mtk_vcodec_mem_alloc(ctx, &instance->counts))
			goto err;
	}

	instance->level = level;
	return 0;

err:
	instance->level = VP9_RES_NONE;
	return ret;
}

static void vp9_free_working_buffer(struct vp9_instance *instance)
{
	struct mtk_vcodec_ctx *ctx = instance->ctx;

	if (instance->mv[0].va)
		mtk_vcodec_mem_free(ctx, &instance->mv[0]);
	if (instance->mv[1].va)
		mtk_vcodec_mem_free(ctx, &instance->mv[1]);
	if (instance->seg[0].va)
		mtk_vcodec_mem_free(ctx, &instance->seg[0]);
	if (instance->seg[1].va)
		mtk_vcodec_mem_free(ctx, &instance->seg[1]);
	if (instance->tile.va)
		mtk_vcodec_mem_free(ctx, &instance->tile);
	if (instance->prob.va)
		mtk_vcodec_mem_free(ctx, &instance->prob);
	if (instance->counts.va)
		mtk_vcodec_mem_free(ctx, &instance->counts);

	instance->level = VP9_RES_NONE;
}

static void vp9_vsi_from_remote(struct vp9_vsi *vsi,
	struct vp9_vsi *remote_vsi,
	int skip)
{
	struct frame *rf;
	struct frame *f;

	rmb();

	/*
	 * compressed header
	 * dequant
	 * buffer position
	 * decode state
	 */
	if (!skip) {
		rf = &remote_vsi->frame;
		f = &vsi->frame;
		memcpy_fromio(&f->ch, &rf->ch, sizeof(f->ch));
		memcpy_fromio(&f->uh.dequant, &rf->uh.dequant, sizeof(f->uh.dequant));
		memcpy_fromio(&vsi->trans, &remote_vsi->trans, sizeof(vsi->trans));
	}

	memcpy_fromio(&vsi->state, &remote_vsi->state, sizeof(vsi->state));
}

static void vp9_vsi_to_remote(struct vp9_vsi *vsi,
	struct vp9_vsi *remote_vsi)
{
	memcpy_toio(remote_vsi, vsi, sizeof(*vsi));
	wmb();
}

static int vp9_tile_offset(int idx, int mi_num, int tile_log2)
{
	int sbs = (mi_num + 7) >> 3;
	int offset = ((idx * sbs) >> tile_log2) << 3;
	return offset < mi_num ? offset : mi_num;
}

static int vp9_setup_lat_from_src_buf(struct vp9_instance *instance,
	struct mtk_vdec_lat_buf *lat_buf)
{
	struct vb2_v4l2_buffer *src;
	struct vb2_v4l2_buffer *dst;

	src = v4l2_m2m_next_src_buf(instance->ctx->m2m_ctx);
	if (!src)
		return -EINVAL;

	dst = &lat_buf->ts_info;
	v4l2_m2m_buf_copy_metadata(src, dst, true);
	return 0;
}

static void vp9_setup_hdr(struct vp9_instance *instance,
	struct uncompressed_header *uh,
	struct v4l2_ctrl_vp9_frame_decode_params *hdr)
{
	int i;

	uh->profile = hdr->profile;
	uh->last_frame_type = instance->frame_type;
	uh->frame_type = !HDR_FLAG(KEY_FRAME);
	uh->last_show_frame = instance->show_frame;
	uh->show_frame = HDR_FLAG(SHOW_FRAME);
	uh->error_resilient_mode = HDR_FLAG(ERROR_RESILIENT);
	uh->bit_depth = hdr->bit_depth;
	uh->last_frame_width = instance->width;
	uh->last_frame_height = instance->height;
	uh->frame_width = hdr->frame_width_minus_1 + 1;
	uh->frame_height = hdr->frame_height_minus_1 + 1;
	uh->intra_only = HDR_FLAG(INTRA_ONLY);
	uh->reset_frame_context = hdr->reset_frame_context;
	uh->ref_frame_sign_bias[0] = 0;
	for (i = 0; i < 3; i++)
		uh->ref_frame_sign_bias[i + 1] =
			!!(hdr->ref_frame_sign_biases & (1 << i));
	uh->allow_high_precision_mv = HDR_FLAG(ALLOW_HIGH_PREC_MV);
	uh->interpolation_filter = hdr->interpolation_filter;
	uh->refresh_frame_context = HDR_FLAG(REFRESH_FRAME_CTX);
	uh->frame_parallel_decoding_mode = HDR_FLAG(PARALLEL_DEC_MODE);

	/* tile info */
	uh->tile_cols_log2 = hdr->tile_cols_log2;
	uh->tile_rows_log2 = hdr->tile_rows_log2;

	uh->uncompressed_header_size = hdr->uncompressed_header_size;
	uh->header_size_in_bytes = hdr->compressed_header_size;
}

static void vp9_setup_frame_ctx(struct vp9_instance *instance,
	struct uncompressed_header *uh,
	struct v4l2_ctrl_vp9_frame_decode_params *hdr)
{
	int error_resilient_mode;
	int reset_frame_context;
	int frame_type;
	int intra_only;
	int i;

	frame_type = !HDR_FLAG(KEY_FRAME);
	intra_only = HDR_FLAG(INTRA_ONLY);
	error_resilient_mode = HDR_FLAG(ERROR_RESILIENT);
	reset_frame_context = hdr->reset_frame_context;

	/* TODO this frame context idx was updated by VDA */
	uh->frame_context_idx = hdr->frame_context_idx;
	/* setup past independence */
	if (!frame_type || intra_only || error_resilient_mode) {
		if (!frame_type || error_resilient_mode ||
			reset_frame_context == 3) {
			for (i = 0; i < 4; i++)
				instance->dirty[i] = 0;
		} else if (uh->reset_frame_context == 2)
			instance->dirty[uh->frame_context_idx] = 0;
		else
			;
		uh->frame_context_idx = 0;
	}
}

static void vp9_setup_loop_filter(struct uncompressed_header *uh,
	struct v4l2_vp9_loop_filter *lf)
{
	int i;

	uh->loop_filter_level = lf->level;
	uh->loop_filter_sharpness = lf->sharpness;
	uh->loop_filter_delta_enabled = LF_FLAG(DELTA_ENABLED);
	for (i = 0; i < 4; i++)
		uh->loop_filter_ref_deltas[i] = lf->ref_deltas[i];
	for (i = 0; i < 2; i++)
		uh->loop_filter_mode_deltas[i] = lf->mode_deltas[i];
}

static void vp9_setup_quantization(struct uncompressed_header *uh,
	struct v4l2_vp9_quantization *quant)
{
	uh->base_q_idx = quant->base_q_idx;
	uh->delta_q_y_dc = quant->delta_q_y_dc;
	uh->delta_q_uv_dc = quant->delta_q_uv_dc;
	uh->delta_q_uv_ac = quant->delta_q_uv_ac;
}

static void vp9_setup_segmentation(struct uncompressed_header *uh,
	struct v4l2_vp9_segmentation *seg)
{
	int i;
	int j;

	uh->segmentation_enabled = SEG_FLAG(ENABLED);
	uh->segmentation_update_map = SEG_FLAG(UPDATE_MAP);
	for (i = 0; i < 7; i++)
		uh->segmentation_tree_probs[i] = seg->tree_probs[i];
	uh->segmentation_temporal_udpate = SEG_FLAG(TEMPORAL_UPDATE);
	for (i = 0; i < 3; i++)
		uh->segmentation_pred_prob[i] = seg->pred_probs[i];
	uh->segmentation_update_data = SEG_FLAG(UPDATE_DATA);
	uh->segmentation_abs_or_delta_update = SEG_FLAG(ABS_OR_DELTA_UPDATE);
	for (i = 0; i < 8; i++) {
		/* TODO */
		uh->feature_enabled[i] = seg->feature_enabled[i];
		for (j = 0; j < 4; j++)
			uh->feature_value[i][j] = seg->feature_data[i][j];
	}
}

static int vp9_setup_tile(struct vp9_vsi *vsi,
	struct v4l2_ctrl_vp9_frame_decode_params *hdr)
{
	unsigned int tile_rows_log2;
	unsigned int tile_cols_log2;
	unsigned int tile_rows;
	unsigned int tile_cols;
	unsigned int mi_rows;
	unsigned int mi_cols;
	struct tiles *tiles;
	int offset;
	int i;

	tile_rows_log2 = hdr->tile_rows_log2;
	tile_cols_log2 = hdr->tile_cols_log2;
	tile_rows = 1 << tile_rows_log2;
	tile_cols = 1 << tile_cols_log2;
	tiles = &vsi->frame.tiles;
	tiles->actual_rows = 0;

	if (tile_rows > 4 || tile_cols > 64)
		return -EINVAL;

	/* setup mi rows/cols information */
	mi_rows = (hdr->frame_height_minus_1 + 1 + 7) >> 3;
	mi_cols = (hdr->frame_width_minus_1 + 1 + 7) >> 3;

	for (i = 0; i < tile_rows; i++) {
		offset = vp9_tile_offset(i + 1, mi_rows, tile_rows_log2)
			- vp9_tile_offset(i, mi_rows, tile_rows_log2);
		tiles->mi_rows[i] = (offset + 7) >> 3;
		if (tiles->mi_rows[i])
			tiles->actual_rows++;
	}

	for (i = 0; i < tile_cols; i++) {
		offset = vp9_tile_offset(i + 1, mi_cols, tile_cols_log2) -
			vp9_tile_offset(i, mi_cols, tile_cols_log2);
		tiles->mi_cols[i] = (offset + 7) >> 3;
	}

	return 0;
}

static void vp9_setup_state(struct vp9_vsi *vsi)
{
	memset(&vsi->state, 0, sizeof(vsi->state));
}

static void vp9_setup_ref_idx(struct vp9_per_frame_ctx *pfc,
	struct v4l2_ctrl_vp9_frame_decode_params  *hdr)
{
	int i;

	for (i = 0; i < 3; i++)
		pfc->ref_idx[i] = hdr->refs[i];
}

static int vp9_setup_pfc(struct vp9_instance *instance,
	struct vp9_per_frame_ctx *pfc)
{
	struct v4l2_ctrl_vp9_frame_decode_params *hdr;
	struct uncompressed_header *uh;
	struct v4l2_ctrl *hdr_ctrl;
	struct vp9_vsi *vsi;
	int ret;

	/* frame header */
	hdr_ctrl = v4l2_ctrl_find(&instance->ctx->ctrl_hdl,
		V4L2_CID_MPEG_VIDEO_VP9_FRAME_DECODE_PARAMS);
	if (!hdr_ctrl || !hdr_ctrl->p_cur.p)
		return -EINVAL;
	hdr = hdr_ctrl->p_cur.p;

	vsi = &pfc->vsi;
	uh = &vsi->frame.uh;

	/* setup vsi information */
	vp9_setup_hdr(instance, uh, hdr);
	vp9_setup_frame_ctx(instance, uh, hdr);
	vp9_setup_loop_filter(uh, &hdr->lf);
	vp9_setup_quantization(uh, &hdr->quant);
	vp9_setup_segmentation(uh, &hdr->seg);
	ret = vp9_setup_tile(vsi, hdr);
	if (ret)
		return ret;
	vp9_setup_state(vsi);

	/* core stage needs buffer index to get ref y/c ... */
	vp9_setup_ref_idx(pfc, hdr);

	pfc->seq = instance->seq;
	instance->seq++;

	mtk_vcodec_debug(instance, "profile %d\n", uh->profile);
	mtk_vcodec_debug(instance, "last_frame_type %d\n", uh->last_frame_type);
	mtk_vcodec_debug(instance, "frame_type %d\n", uh->frame_type);
	mtk_vcodec_debug(instance, "show_frame %d\n", uh->show_frame);
	mtk_vcodec_debug(instance, "error_resilient_mode %d\n", uh->error_resilient_mode);
	mtk_vcodec_debug(instance, "bit_depth %d\n", uh->bit_depth);
	mtk_vcodec_debug(instance, "frame_width %d\n", uh->frame_width);
	mtk_vcodec_debug(instance, "frame_height %d\n", uh->frame_height);
	mtk_vcodec_debug(instance, "intra_only %d\n", uh->intra_only);
	mtk_vcodec_debug(instance, "reset_frame_context %d\n", uh->reset_frame_context);
	mtk_vcodec_debug(instance, "refresh_frame_context %d\n", uh->refresh_frame_context);
	mtk_vcodec_debug(instance, "frame_parallel_decoding_mode %d\n", uh->frame_parallel_decoding_mode);
	mtk_vcodec_debug(instance, "frame_context_idx %d\n", uh->frame_context_idx);
	mtk_vcodec_debug(instance, "base_q_idx %d\n", uh->base_q_idx);
	mtk_vcodec_debug(instance, "segmentation_enabled %d\n", uh->segmentation_enabled);
	mtk_vcodec_debug(instance, "tile_cols_log2 %d\n", uh->tile_cols_log2);
	mtk_vcodec_debug(instance, "tile_rows_log2 %d\n", uh->tile_rows_log2);
	mtk_vcodec_debug(instance, "uncompressed_header_size %d\n", uh->uncompressed_header_size);
	mtk_vcodec_debug(instance, "header_size_in_bytes %d\n", uh->header_size_in_bytes);
	mtk_vcodec_debug(instance, "ref %d %d %d\n", pfc->ref_idx[0], pfc->ref_idx[1], pfc->ref_idx[2]);

	return 0;
}

static int vp9_setup_lat_buffer(struct vp9_instance *instance,
	struct vp9_vsi *vsi,
	struct mtk_vcodec_mem *bs,
	struct mtk_vdec_lat_buf *lat_buf)
{
	int i;

	vsi->bs.buf.dma_addr = bs->dma_addr;
	vsi->bs.buf.size = bs->size;
	/* how to? */
	vsi->bs.frame.dma_addr = bs->dma_addr;
	vsi->bs.frame.size = bs->size;

	memcpy(vsi->data, bs->va, bs->size > 1024 ? 1024 : bs->size);
	memcpy(instance->va, bs->va, 16);
	if (0)
	pr_info("bitstream %u: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n",
		instance->seq,
		((unsigned char *)bs->va)[0],
		((unsigned char *)bs->va)[1],
		((unsigned char *)bs->va)[2],
		((unsigned char *)bs->va)[3],
		((unsigned char *)bs->va)[4],
		((unsigned char *)bs->va)[5],
		((unsigned char *)bs->va)[6],
		((unsigned char *)bs->va)[7],
		((unsigned char *)bs->va)[8],
		((unsigned char *)bs->va)[9],
		((unsigned char *)bs->va)[10],
		((unsigned char *)bs->va)[11],
		((unsigned char *)bs->va)[12],
		((unsigned char *)bs->va)[13],
		((unsigned char *)bs->va)[14],
		((unsigned char *)bs->va)[15]);

	for (i = 0; i < 2; i++) {
		vsi->mv[i].dma_addr = instance->mv[i].dma_addr;
		vsi->mv[i].size = instance->mv[i].size;
	}
	for (i = 0; i < 2; i++) {
		vsi->seg[i].dma_addr = instance->seg[i].dma_addr;
		vsi->seg[i].size = instance->seg[i].size;
	}
	vsi->tile.dma_addr = instance->tile.dma_addr;
	vsi->tile.size = instance->tile.size;
	vsi->prob.dma_addr = instance->prob.dma_addr;
	vsi->prob.size = instance->prob.size;
	vsi->counts.dma_addr = instance->counts.dma_addr;
	vsi->counts.size = instance->counts.size;

	vsi->ube.dma_addr = lat_buf->ctx->msg_queue.wdma_addr.dma_addr;
	vsi->ube.size = lat_buf->ctx->msg_queue.wdma_addr.size;
	vsi->trans.dma_addr = lat_buf->ctx->msg_queue.wdma_wptr_addr;
	/* used to store trans end */
	vsi->trans.dma_addr_end = lat_buf->ctx->msg_queue.wdma_rptr_addr;
	vsi->err_map.dma_addr = lat_buf->wdma_err_addr.dma_addr;
	vsi->err_map.size = lat_buf->wdma_err_addr.size;
	mtk_vcodec_debug(instance, "lat dma 0 0x%lx 0x%x 0x%lx 0x%lx\n",
		vsi->ube.dma_addr, vsi->ube.size, vsi->trans.dma_addr, vsi->trans.dma_addr_end);

	vsi->row_info.buf = 0;
	vsi->row_info.size = 0;

	return 0;
}

static int vp9_setup_prob_buffer(struct vp9_instance *instance,
	struct vp9_vsi *vsi)
{
	struct vp9_frame_ctx *frame_ctx;
	struct uncompressed_header *uh;

	uh = &vsi->frame.uh;

	mtk_vcodec_debug(instance, "ctx dirty %u idx %d\n",
		instance->dirty[uh->frame_context_idx], uh->frame_context_idx);

	if (instance->dirty[uh->frame_context_idx])
		frame_ctx = &instance->frame_ctx[uh->frame_context_idx];
	else
		frame_ctx = default_frame_ctx;
	memcpy(instance->prob.va, frame_ctx, sizeof(*frame_ctx));

	return 0;
}

static void vp9_setup_seg_buffer(struct vp9_instance *instance,
	struct vp9_vsi *vsi,
	struct mtk_vcodec_mem *buf)
{
	struct uncompressed_header *uh;

	/* reset segment buffer */
	uh = &vsi->frame.uh;
	if (uh->frame_type == 0 ||
		uh->intra_only ||
		uh->error_resilient_mode ||
		uh->frame_width != instance->width ||
		uh->frame_height != instance->height) {
		mtk_vcodec_debug(instance, "reset seg\n");
		memset(buf->va, 0, buf->size);
	}
}

static int vp9_setup_tile_buffer(struct vp9_instance *instance,
	struct vp9_vsi * vsi,
	struct mtk_vcodec_mem *bs)
{
	struct uncompressed_header *uh;
	unsigned int tile_rows_log2;
	unsigned int tile_cols_log2;
	unsigned int tile_rows;
	unsigned int tile_cols;
	unsigned int mi_row;
	unsigned int mi_col;
	unsigned int offset;
	unsigned int pa;
	unsigned int size;
	struct tiles *tiles;
	unsigned char *pos;
	unsigned char *end;
	unsigned char *va;
	unsigned int *tb;
	int i;
	int j;

	uh = &vsi->frame.uh;
	tile_rows_log2 = uh->tile_rows_log2;
	tile_cols_log2 = uh->tile_cols_log2;
	tile_rows = 1 << tile_rows_log2;
	tile_cols = 1 << tile_cols_log2;

	if (tile_rows > 4 || tile_cols > 64) {
		mtk_vcodec_err(instance, "tile_rows %u tile_cols %u\n",
			tile_rows, tile_cols);
		return -EINVAL;
	}
	offset = uh->uncompressed_header_size +
		uh->header_size_in_bytes;
	if (bs->size <= offset) {
		mtk_vcodec_err(instance, "bs size %lu tile offset %u\n",
			bs->size, offset);
		return -EINVAL;
	}

	tiles = &vsi->frame.tiles;
	/* setup tile buffer */

	va = (unsigned char *)bs->va;
	pos = va + offset;
	end = va + bs->size;
	/* truncated */
	pa = (unsigned int)bs->dma_addr + offset;
	tb = instance->tile.va;
	for (i = 0; i < tile_rows; i++) {
		for (j = 0; j < tile_cols; j++) {
			if (i == tile_rows - 1 &&
				j == tile_cols - 1)
				size = (unsigned int)(end - pos);
			else {
				if (end - pos < 4) {
					mtk_vcodec_err(instance,
						"tile %px %px\n", end, pos);
					return -EINVAL;
				}
				size = (pos[0] << 24) | (pos[1] << 16) |
					(pos[2] << 8) | pos[3];
				pos += 4;
				pa += 4;
				offset += 4;
				if (end - pos < size) {
					mtk_vcodec_err(instance,
						"tile %px %px %u\n",
						end, pos, size);
					return -EINVAL;
				}
			}
			tiles->size[i][j] = size;
			if (tiles->mi_rows[i]) {
				*tb++ = (size << 3) + ((offset << 3) & 0x7f);
				*tb++ = pa &~0xf;
				*tb++ = (pa << 3) & 0x7f;
				mi_row = (tiles->mi_rows[i] - 1) & 0x1ff;
				mi_col = (tiles->mi_cols[j] - 1) & 0x3f;
				*tb++ = (mi_row << 6) + mi_col;
			}
			pos += size;
			pa += size;
			offset += size;
		}
	}

	return 0;
}

static int vp9_setup_lat(struct vp9_instance *instance,
	struct mtk_vcodec_mem *bs,
	struct mtk_vdec_lat_buf *lat_buf,
	struct vp9_per_frame_ctx *pfc)
{
	struct vp9_vsi *vsi = &pfc->vsi;
	int ret;

	ret = vp9_setup_lat_from_src_buf(instance, lat_buf);
	if (ret)
		goto err;

	ret = vp9_setup_pfc(instance, pfc);
	if (ret)
		goto err;

	ret = vp9_alloc_working_buffer(instance, vsi);
	if (ret)
		goto err;

	pfc->va = bs->va;
	ret = vp9_setup_lat_buffer(instance, vsi, bs, lat_buf);
	if (ret)
		goto err;

	vp9_setup_seg_buffer(instance, vsi, &instance->seg[0]);

	/* setup prob/tile buffers for LAT */

	ret = vp9_setup_prob_buffer(instance, vsi);
	if (ret)
		goto err;

	ret = vp9_setup_tile_buffer(instance, vsi, bs);
	if (ret)
		goto err;

	return 0;

err:
	return ret;
}

static unsigned char vp9_merge_prob(unsigned char pre,
	unsigned int ct0,
	unsigned int ct1,
	unsigned int cs,
	unsigned int uf)
{
	unsigned int den;
	unsigned int prob;
	unsigned int count;
	unsigned int factor;

	den = ct0 + ct1;
	if (!den)
		return pre;  /* => count = 0 => factor = 0 */
	prob = ((ct0 << 8) + (den >> 1)) / den;
	prob = prob < 1 ? 1 : (prob > 255 ? 255 : prob);
	count = den < cs ? den : cs;
	factor = uf * count / cs;
	return pre + (((prob - pre) * factor + 128) >> 8);
}

static inline unsigned char vp9_adapt_prob(unsigned char pre,
	unsigned int ct0,
	unsigned int ct1)
{
	return vp9_merge_prob(pre, ct0, ct1, 20, 128);
}

static unsigned int vp9_merge_probs(const signed char *tree,
	int i,
	unsigned char *pre_probs,
	unsigned int *counts,
	unsigned char *probs,
	unsigned int cs,
	unsigned int uf)
{
	int left = tree[i];
	int right = tree[i + 1];
	unsigned int left_count = left <= 0 ? counts[-left] :
		vp9_merge_probs(tree, left,
			pre_probs, counts, probs, cs, uf);
	unsigned int right_count = right <= 0 ? counts[-right] :
		vp9_merge_probs(tree, right,
			pre_probs, counts, probs, cs, uf);

	/* merge left and right */
	probs[i >> 1] = vp9_merge_prob(pre_probs[i >> 1],
		left_count, right_count, cs, uf);
	return left_count + right_count;
}

static inline void vp9_adapt_probs(const signed char *tree,
	unsigned char *pre_probs,
	unsigned int *counts,
	unsigned char *probs)
{
	vp9_merge_probs(tree, 0, pre_probs, counts, probs, 20, 128);
}

static void vp9_adapt_table(struct vp9_vsi *vsi,
	struct vp9_frame_ctx *frame_ctx,
	struct vp9_frame_ctx *pre_frame_ctx,
	struct vp9_frame_counts *counts)
{
	unsigned char *pp;
	unsigned char *p;
	unsigned int *c;
	unsigned int *e;
	unsigned int uf;
	int t, i, j, k, l;

	uf = 128;
	if (!vsi->frame.uh.frame_type || vsi->frame.uh.intra_only ||
		vsi->frame.uh.last_frame_type)
		uf = 112;

	p = (unsigned char *)&frame_ctx->coef_probs;
	pp = (unsigned char *)&pre_frame_ctx->coef_probs;
	c = (unsigned int *)&counts->coef_probs;
	e = (unsigned int *)&counts->eob_branch;

	for_each_coef_probs_band(t, i, j, k) {
		for (l = 0; l < (k == 0 ? 3 : 6); l++) {
			p[0] = vp9_merge_prob(pp[0],
				c[3], e[0] - c[3], 24, uf);
			p[1] = vp9_merge_prob(pp[1],
				c[0], c[1] + c[2], 24, uf);
			p[2] = vp9_merge_prob(pp[2],
				c[1], c[2], 24, uf);
			p += 3;
			pp += 3;
			c += 4;
			e++;
		}
		if (k == 0) {
			/* 3*3 unused values and 2 bytes padding */
			p += 11;
			pp += 11;
			e++;
		} else {
			/* extra 2 bytes could make 4 bytes align (3*6+2) */
			p += 2;
			pp += 2;
			/* 5*6=30, extra 2 int */
			if (k == 5)
				e += 2;
		}
	}

	if (!vsi->frame.uh.frame_type || vsi->frame.uh.intra_only)
		return;

	for (i = 0; i < 4; i++)
		frame_ctx->intra_inter_prob[i] = vp9_adapt_prob(
			pre_frame_ctx->intra_inter_prob[i],
			counts->intra_inter[i][0],
			counts->intra_inter[i][1]);

	for (i = 0; i < 5; i++)
		frame_ctx->comp_inter_prob[i] = vp9_adapt_prob(
			pre_frame_ctx->comp_inter_prob[i],
			counts->comp_inter[i][0],
			counts->comp_inter[i][1]);

	for (i = 0; i < 5; i++)
		frame_ctx->comp_ref_prob[i] = vp9_adapt_prob(
			pre_frame_ctx->comp_ref_prob[i],
			counts->comp_ref[i][0],
			counts->comp_ref[i][1]);

	for (i = 0; i < 5; i++)
		for (j = 0; j < 2; j++)
			frame_ctx->single_ref_prob[i][j] = vp9_adapt_prob(
				pre_frame_ctx->single_ref_prob[i][j],
				counts->single_ref[i][j][0],
				counts->single_ref[i][j][1]);

	for (i = 0; i < 7; i++)
		vp9_adapt_probs(inter_mode_tree,
			&pre_frame_ctx->inter_mode_probs[i][0],
			&counts->inter_mode[i][0],
			&frame_ctx->inter_mode_probs[i][0]);

	for (i = 0; i < 4; i++)
		vp9_adapt_probs(intra_mode_tree,
			&pre_frame_ctx->y_mode_prob[i][0],
			&counts->y_mode[i][0],
			&frame_ctx->y_mode_prob[i][0]);

	for (i = 0; i < 10; i++)
		vp9_adapt_probs(intra_mode_tree,
			&pre_frame_ctx->uv_mode_prob[i][0],
			&counts->uv_mode[i][0],
			&frame_ctx->uv_mode_prob[i][0]);

	for (i = 0; i < 16; i++)
		vp9_adapt_probs(partition_tree,
			&pre_frame_ctx->partition_prob[i][0],
			&counts->partition[i][0],
			&frame_ctx->partition_prob[i][0]);

	if (vsi->frame.uh.interpolation_filter == 4)
		for (i = 0; i < 4; i++)
			vp9_adapt_probs(switchable_interp_tree,
				&pre_frame_ctx->switch_interp_prob[i][0],
				&counts->switchable_interp[i][0],
				&frame_ctx->switch_interp_prob[i][0]);

	if (vsi->frame.ch.tx_mode == 4)
		for (i = 0; i < 2; i++) {
			frame_ctx->tx_p8x8[i][0] = vp9_adapt_prob(
				pre_frame_ctx->tx_p8x8[i][0],
				counts->tx_p8x8[i][0],
				counts->tx_p8x8[i][1]);
			frame_ctx->tx_p16x16[i][0] = vp9_adapt_prob(
				pre_frame_ctx->tx_p16x16[i][0],
				counts->tx_p16x16[i][0],
				counts->tx_p16x16[i][1] +
				counts->tx_p16x16[i][2]);
			frame_ctx->tx_p16x16[i][1] = vp9_adapt_prob(
				pre_frame_ctx->tx_p16x16[i][1],
				counts->tx_p16x16[i][1],
				counts->tx_p16x16[i][2]);
			frame_ctx->tx_p32x32[i][0] = vp9_adapt_prob(
				pre_frame_ctx->tx_p32x32[i][0],
				counts->tx_p32x32[i][0],
				counts->tx_p32x32[i][1] +
				counts->tx_p32x32[i][2] +
				counts->tx_p32x32[i][3]);
			frame_ctx->tx_p32x32[i][1] = vp9_adapt_prob(
				pre_frame_ctx->tx_p32x32[i][1],
				counts->tx_p32x32[i][1],
				counts->tx_p32x32[i][2] +
				counts->tx_p32x32[i][3]);
			frame_ctx->tx_p32x32[i][2] = vp9_adapt_prob(
				pre_frame_ctx->tx_p32x32[i][2],
				counts->tx_p32x32[i][2],
				counts->tx_p32x32[i][3]);
		}

	for (i = 0; i < 3; i++)
		frame_ctx->skip_probs[i] = vp9_adapt_prob(
			pre_frame_ctx->skip_probs[i],
			counts->skip[i][0],
			counts->skip[i][1]);

	vp9_adapt_probs(mv_joint_tree,
		&pre_frame_ctx->joint[0],
		&counts->joint[0],
		&frame_ctx->joint[0]);

	for (i = 0; i < 2; i++) {
		frame_ctx->sign_classes[i].sign = vp9_adapt_prob(
			pre_frame_ctx->sign_classes[i].sign,
			counts->mvcomp[i].sign[0],
			counts->mvcomp[i].sign[1]);
		vp9_adapt_probs(mv_class_tree,
			&pre_frame_ctx->sign_classes[i].classes[0],
			&counts->mvcomp[i].classes[0],
			&frame_ctx->sign_classes[i].classes[0]);

		vp9_adapt_probs(mv_class0_tree,
			pre_frame_ctx->class0_bits[i].class0,
			counts->mvcomp[i].class0,
			frame_ctx->class0_bits[i].class0);
		for (j = 0; j < 10; j++)
			frame_ctx->class0_bits[i].bits[j] = vp9_adapt_prob(
				pre_frame_ctx->class0_bits[i].bits[j],
				counts->mvcomp[i].bits[j][0],
				counts->mvcomp[i].bits[j][1]);

		for (j = 0; j < 2; ++j)
			vp9_adapt_probs(mv_fp_tree,
				pre_frame_ctx->class0_fp_hp[i].class0_fp[j],
				counts->mvcomp[i].class0_fp[j],
				frame_ctx->class0_fp_hp[i].class0_fp[j]);
		vp9_adapt_probs(mv_fp_tree,
			pre_frame_ctx->class0_fp_hp[i].fp,
			counts->mvcomp[i].fp,
			frame_ctx->class0_fp_hp[i].fp);
		if (vsi->frame.uh.allow_high_precision_mv) {
			frame_ctx->class0_fp_hp[i].class0_hp = vp9_adapt_prob(
				pre_frame_ctx->class0_fp_hp[i].class0_hp,
				counts->mvcomp[i].class0_hp[0],
				counts->mvcomp[i].class0_hp[1]);
			frame_ctx->class0_fp_hp[i].hp = vp9_adapt_prob(
				pre_frame_ctx->class0_fp_hp[i].hp,
				counts->mvcomp[i].hp[0],
				counts->mvcomp[i].hp[1]);
		}
	}
}

static int vp9_update_prob(struct vp9_instance *instance,
	struct vp9_vsi *vsi)
{
	struct vp9_frame_ctx *pre_frame_ctx;
	struct vp9_frame_ctx *frame_ctx;
	struct vp9_frame_counts *counts;
	struct uncompressed_header *uh;

	uh = &vsi->frame.uh;
	pre_frame_ctx = &instance->frame_ctx[uh->frame_context_idx];
	frame_ctx = (struct vp9_frame_ctx *)instance->prob.va;
	counts = (struct vp9_frame_counts *)instance->counts.va;

	if (!uh->refresh_frame_context)
		return 0;

	if (!uh->frame_parallel_decoding_mode) {
		/* uh->error_resilient_mode must be 0 */
		vp9_adapt_table(vsi,
			frame_ctx,
			/* use default frame ctx? */
			instance->dirty[uh->frame_context_idx] ?
				pre_frame_ctx : default_frame_ctx,
			counts);
	}

	memcpy(pre_frame_ctx, frame_ctx, sizeof(*frame_ctx));
	instance->dirty[uh->frame_context_idx] = 1;

	return 0;
}

unsigned int lat_crc[] = {
	0x6c572fa9
	,0x332e00bf
	,0x2e8adceb
	,0xd67de995
	,0xd67de995
	,0x7e9c3715
	,0x4e9663c0
	,0xd67de995
	,0x7e9c3715
	,0x7e9c3715
	,0xd67de995
	,0x7e9c3715
	,0x7e9c3715
	,0xd67de995
	,0x7e9c3715
	,0xd67de995
	,0xd67de995
	,0x7e9c3715
	,0x7e9c3715
	,0xd67de995
	,0x7e9c3715
	,0x7e9c3715
	,0xd67de995
	,0x7e9c3715
	,0x7e9c3715
	,0xd67de995
	,0x7e9c3715
	,0xd075cf45
	,0x08eb7c9e
	,0x2ffccd62
	,0x55df97bd
	,0xeec9d963
	,0x626b13b7
	,0x6152e472
	,0x20161a31
	,0xb7f3b100
	,0xd0521d13
	,0x9ff99d60
	,0x3be2a705
	,0x12570473
	,0x1bc1da7b
	,0x98e119fe
	,0x88147b36
	,0xa9272523
	,0x6f00f571
	,0xeb694037
	,0x1353a4c3
	,0x9c5a9654
	,0xeedcb332
	,0x22ce411e
	,0xcc511d1a
	,0xc4a71fc4
	,0xc6a034c4
	,0x9af44e33
	,0x550bf7fa
	,0x749db473
	,0xf0f8fc5c
	,0x554e51be
	,0x7e821cf1
	,0x4e743ad3
	,0xe5d1033b
	,0x6504e116
	,0x7ee990e7
	,0x43f97a7f
	,0x202462a5
	,0xa76ae241
	,0xa5d197bf
	,0x4453d252
	,0x56b52662
	,0xeb2c597d
	,0x3d1fed7a
	,0x51a6a4f8
	,0x50c075e2
	,0xa96b3993
	,0x658ecb1b
	,0x89f8377d
	,0xb8b0d263
	,0xfc2c622c
	,0xe90d1712
	,0x47f10b6c
	,0x983cd7d4
	,0xedf0ba90
	,0xbfcbb1e7
	,0xe2f6f022
	,0x9ad55b25
	,0x56b63554
	,0x9366b282
	,0x93197233
	,0x2853abb8
	,0x823d8a93
	,0x6a6d522b
	,0x0ee6b522
	,0x440d1b37
	,0xa06a7eb8
	,0x44519829
	,0xa6c6b895
	,0xf07eb0a8
	,0x626a7f85
	,0xb2bb7d33
	,0x343275e4
	,0x3e7ac2d7
	,0x92204aaa
	,0xabefde73
	,0x310e1706
	,0x81f6b5f7
	,0x29ee588a
	,0x29939c2d
	,0x8b69caa4
	,0x45f62900
	,0x972a4e04
	,0x7e4efb52
	,0x8da765c8
	,0x8cc2125a
	,0x47628287
	,0x1c89a0af
	,0x07941f2f
	,0x526f7d1f
	,0x0ef35ffb
	,0x4614ebe9
	,0x0a47fc94
	,0x017f93be
	,0xf42bd030
	,0x35b6572a
	,0xe1b07b44
	,0x49cb5ab5
	,0x977ee872
	,0x747c9670
	,0xe4dd59ac
	,0x2cfccc2a
	,0xc466b7c3
	,0xfd0022d3
	,0x1f1b75f1
	,0xc82a297f
	,0xa1e30e37
	,0xfdebb8bb
	,0xc0046e08
	,0x8272ceda
	,0x0b8216f9
	,0x61aa033f
	,0x10a56dcf
	,0xb0a9cace
	,0x31e95804
	,0xe09aca2b
	,0x804f993e
	,0x2e3b299b
	,0x468d2b04
	,0x30bdd51f
	,0x72ed68c7
	,0xeafd5f79
	,0x9e088636
	,0xba52a3c6
	,0x191d72f0
	,0x5709067b
	,0x89c756d5
	,0x6a469d86
	,0x55ea7515
	,0x597ab497
	,0xa6d74dbd
	,0x39df1985
	,0xb8ccb98a
	,0x1d3c02cd
	,0xdc098dbe
	,0x6d4f38a7
	,0xaf8b251b
	,0xcb3a760f
	,0x09f50cbe
	,0x3154bed0
	,0xc89e897d
	,0xd5ff8b55
	,0x108fa264
	,0xa5e3560f
	,0x3993c5c5
	,0xe9783f04
	,0x3d42ce94
	,0x0154fd9a
	,0x7b4907e3
	,0x4f2c24cb
	,0x5d4cb55b
	,0x008e7c12
	,0x27e19af1
	,0xe092f8bb
	,0xe98bda5f
	,0x29926af6
	,0x017e0404
	,0x30dad27a
	,0x8c38f43d
	,0x6039f6ce
	,0x63faa5c0
	,0x88724524
	,0x1359126f
	,0x240106ee
	,0xb85ffd9c
	,0x050059f9
	,0xb03d16f6
	,0xfc7b7c8c
	,0xb61031fe
	,0x2edeb25c
	,0x6e04bb5e
	,0x314a0726
	,0x81660c8d
	,0x9da6e87b
	,0x4380bc16
	,0x90e04185
	,0xeeeb9878
	,0xd8a0d490
	,0x1ef31c6a
	,0xdef505f1
	,0x06c7ca11
	,0xf1823ec3
	,0x036cf317
	,0xd103446a
	,0x67949bf9
	,0x1f33e34f
};

static int vp9_update_lat(struct vp9_instance *instance,
	struct mtk_vdec_lat_buf *lat_buf,
	struct vp9_per_frame_ctx *pfc)
{
	struct vp9_vsi *vsi;

	vsi = &pfc->vsi;
	memcpy(&pfc->state[0], &vsi->state, sizeof(vsi->state));

	pr_info("Frame %u LAT CRC 0x%08x 0x%lx 0x%x 0x%px 0x%llx\n", pfc->seq, vsi->state.crc[0], (unsigned long)vsi->bs.buf.dma_addr, (unsigned int)vsi->bs.buf.size,
		pfc->va, (unsigned long long)iommu_iova_to_phys(iommu_get_dma_domain(&instance->ctx->dev->plat_dev->dev), vsi->bs.buf.dma_addr));

	if (1)
	if (pfc->seq < sizeof(lat_crc) / sizeof(lat_crc[0])) {
		if (vsi->state.crc[0] != lat_crc[pfc->seq]) {
			int i;
			int j;
			pr_info("frame %u lat crc mismatch 0x%x 0x%x\n",
				pfc->seq, vsi->state.crc[0], lat_crc[pfc->seq]);

	pr_info("bitstream %u: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n",
		pfc->seq,
		((unsigned char *)instance->va)[0],
		((unsigned char *)instance->va)[1],
		((unsigned char *)instance->va)[2],
		((unsigned char *)instance->va)[3],
		((unsigned char *)instance->va)[4],
		((unsigned char *)instance->va)[5],
		((unsigned char *)instance->va)[6],
		((unsigned char *)instance->va)[7],
		((unsigned char *)instance->va)[8],
		((unsigned char *)instance->va)[9],
		((unsigned char *)instance->va)[10],
		((unsigned char *)instance->va)[11],
		((unsigned char *)instance->va)[12],
		((unsigned char *)instance->va)[13],
		((unsigned char *)instance->va)[14],
		((unsigned char *)instance->va)[15]);

			j = 0;
			for (i = 0; i < 1024 && i < vsi->bs.frame.size; i++) {
				if (((unsigned char *)instance->bs.va)[i] != vsi->data[i]) {
					pr_info("mismatch position %u cnt %u 0x%x 0x%x\n", i, j, ((unsigned char *)instance->bs.va)[i], vsi->data[i]);
					j++;
					//if (j % 5 == 0)
						//msleep(100);
				}
			}
			pr_info("compare %u byte(s) mismatch %u byte(s)\n", i, j);

		}
	}

	/* buffer full, need to re-decode */
	if (vsi->state.full) {
		/* buffer not enough */
		if (vsi->trans.dma_addr_end - vsi->trans.dma_addr ==
			vsi->ube.size)
			return -ENOMEM;
		return -EAGAIN;
	}

	vp9_update_prob(instance, vsi);

	instance->width = vsi->frame.uh.frame_width;
	instance->height = vsi->frame.uh.frame_height;
	instance->frame_type = vsi->frame.uh.frame_type;
	instance->show_frame = vsi->frame.uh.show_frame;

	return 0;
}

static int vp9_setup_core_to_dst_buf(struct vp9_instance *instance,
	struct mtk_vdec_lat_buf *lat_buf)
{
	struct vb2_v4l2_buffer *src;
	struct vb2_v4l2_buffer *dst;

	dst = v4l2_m2m_next_dst_buf(instance->ctx->m2m_ctx);
	if (!dst)
		return -EINVAL;

	src = &lat_buf->ts_info;
	dst->vb2_buf.timestamp = src->vb2_buf.timestamp;
	dst->timecode = src->timecode;
	dst->field = src->field;
	dst->flags = src->flags;
	dst->vb2_buf.copied_timestamp = src->vb2_buf.copied_timestamp;
	return 0;
}

static void vp9_setup_core_buffer(struct vp9_instance *instance,
	struct vp9_per_frame_ctx *pfc,
	struct vp9_vsi *vsi,
	struct vdec_fb *fb,
	struct mtk_vdec_lat_buf *lat_buf)
{
	struct vb2_buffer *vb;
	struct vb2_queue *vq;
	struct reference *ref;
	int plane;
	int size;
	int idx;
	int w;
	int h;
	int i;

	plane = instance->ctx->q_data[MTK_Q_DATA_DST].fmt->num_planes;
	w = vsi->frame.uh.frame_width;
	h = vsi->frame.uh.frame_height;
	size = ((w + 63) & ~63) * ((h + 63) & ~63);

	/* frame buffer */
	vsi->fb.y.dma_addr = fb->base_y.dma_addr;
	if (plane == 1)
		vsi->fb.c.dma_addr = fb->base_y.dma_addr + size;
	else
		vsi->fb.c.dma_addr = fb->base_c.dma_addr;

	/* reference buffers */
	vq = v4l2_m2m_get_vq(instance->ctx->m2m_ctx,
		V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE);

	/* track frame buffer's width/height */
	vb = &v4l2_m2m_next_dst_buf(instance->ctx->m2m_ctx)->vb2_buf;
	for (i = 0; i < vq->num_buffers; i++) {
		if (vb == vq->bufs[i]) {
			instance->dpb[i].width = w;
			instance->dpb[i].height = h;
			break;
		}
	}

	/*
	 * get buffer's width/height from instance
	 * get buffer address from vb2buf
	 */
	for (i = 0; i < 3; i++) {
		ref = &vsi->frame.ref[i];
		idx = vb2_find_timestamp(vq, pfc->ref_idx[i], 0);
		if (idx < 0) {
			ref->frame_width = w;
			ref->frame_height = h;
			memset(&vsi->ref[i], 0, sizeof(vsi->ref[i]));
		} else {
			ref->frame_width = instance->dpb[idx].width;
			ref->frame_height = instance->dpb[idx].height;
			vb = vq->bufs[idx];
			vsi->ref[i].y.dma_addr =
				vb2_dma_contig_plane_dma_addr(vb, 0);
			if (plane == 1)
				vsi->ref[i].c.dma_addr =
					vsi->ref[i].y.dma_addr + size;
			else
				vsi->ref[i].c.dma_addr =
					vb2_dma_contig_plane_dma_addr(vb, 1);
		}
	}
}

static int vp9_setup_core(struct vp9_instance *instance,
	struct vdec_fb *fb,
	struct mtk_vdec_lat_buf *lat_buf,
	struct vp9_per_frame_ctx *pfc)
{
	struct vp9_vsi *vsi = &pfc->vsi;
	int ret;

	vp9_setup_state(vsi);

	ret = vp9_setup_core_to_dst_buf(instance, lat_buf);
	if (ret)
		goto err;

	vp9_setup_core_buffer(instance, pfc, vsi, fb, lat_buf);
	vp9_setup_seg_buffer(instance, vsi, &instance->seg[1]);

	return 0;

err:
	return ret;
}

static int vp9_update_core(struct vp9_instance *instance,
	struct mtk_vdec_lat_buf *lat_buf,
	struct vp9_per_frame_ctx *pfc)
{
	struct vp9_vsi *vsi;

	vsi = &pfc->vsi;
	memcpy(&pfc->state[1], &vsi->state, sizeof(vsi->state));

#if 0
	pr_info("Frame %u Y_CRC %08x %08x %08x %08x\n",
		pfc->seq,
		vsi->state.crc[0], vsi->state.crc[1],
		vsi->state.crc[2], vsi->state.crc[3]);
	pr_info("Frame %u C_CRC %08x %08x %08x %08x\n",
		pfc->seq,
		vsi->state.crc[4], vsi->state.crc[5],
		vsi->state.crc[6], vsi->state.crc[7]);
#endif

	if (pfc->seq < 256)
		memcpy(&instance->crc[pfc->seq][0], &vsi->state.crc[0], 32);

	return 0;
}

static int vdec_vp9_slice_init(struct mtk_vcodec_ctx *ctx)
{
	struct vp9_instance *instance;
	struct vp9_init_vsi *vsi;
	int i;
	int err;

	instance = kzalloc(sizeof(*instance), GFP_KERNEL);
	if (!instance)
		return -ENOMEM;

	instance->bs.size = 4 * 1024 * 1024;
	if (mtk_vcodec_mem_alloc(ctx, &instance->bs)) {
		err = -ENOMEM;
		goto error_vpu_init;
	}

	instance->ctx = ctx;
	instance->vpu.id = SCP_IPI_VDEC_LAT;
	instance->vpu.core_id = SCP_IPI_VDEC_CORE;
	instance->vpu.ctx = ctx;
	instance->vpu.codec_type = ctx->current_codec;

	err = vpu_dec_init(&instance->vpu);
	if (err) {
		mtk_vcodec_err(instance, "failed to init vpu dec, err %d\n", err);
		goto error_vpu_init;
	}

	/* init vsi and global flags */

	vsi = instance->vpu.vsi;
	if (!vsi) {
		mtk_vcodec_err(instance, "failed to get VP9 vsi\n");
		goto error_vsi;
	}
	instance->init_vsi = vsi;
	instance->core_vsi = mtk_vcodec_fw_map_dm_addr(ctx->dev->fw_handler,
		(u32)vsi->core_vsi);
	if (!instance->core_vsi) {
		mtk_vcodec_err(instance, "failed to get VP9 core vsi\n");
		goto error_vsi;
	}

	instance->irq = 1;

	mtk_vcodec_debug(instance, "vsi 0x%px core_vsi 0x%llx 0x%px\n",
		vsi, vsi->core_vsi, instance->core_vsi);

	err = vp9_init_default_frame_ctx(instance);
	if (err)
		goto error_default_frame_ctx;

	/* invalid all frame context */
	for (i = 0; i < 4; i++)
		instance->dirty[i] = 0;

	ctx->drv_handle = instance;

	return 0;

error_default_frame_ctx:
error_vsi:
	vpu_dec_deinit(&instance->vpu);
error_vpu_init:
	kfree(instance);
	return err;
}

static void vdec_vp9_slice_deinit(void *h_vdec)
{
	struct vp9_instance *instance;
	struct device *dev;

	instance = h_vdec;
	if (!instance)
		return;

	if (instance->bs.va) {
		instance->bs.size = 4 * 1024 * 1024;
		mtk_vcodec_mem_free(instance->ctx, &instance->bs);
	}

	if (0)
	{
		int i;
		for (i = 0; i < 256; i++) {
			if (instance->crc[i][0] == 0)
				break;
			pr_info("Frame %u Y_CRC %08x %08x %08x %08x\n",
				i,
				instance->crc[i][0], instance->crc[i][1],
				instance->crc[i][2], instance->crc[i][3]);
			pr_info("Frame %u C_CRC %08x %08x %08x %08x\n",
				i,
				instance->crc[i][4], instance->crc[i][5],
				instance->crc[i][6], instance->crc[i][7]);
		}
	}

	dev = vp9_instance_to_dev(instance);
	dev_info(dev, "%s enter h_vdec 0x%px\n", __func__, h_vdec);

	vpu_dec_deinit(&instance->vpu);
	vp9_free_working_buffer(instance);
	mtk_deinit_msg_queue(instance->ctx, &instance->ctx->msg_queue);
	kfree(instance);

	dev_info(dev, "%s leave h_vdec 0x%px\n", __func__, h_vdec);
}

static int vdec_vp9_slice_flush(void *h_vdec, struct mtk_vcodec_mem *bs,
	struct vdec_fb *fb, bool *res_chg)
{
	struct vp9_instance *instance = (struct vp9_instance *)h_vdec;

	mtk_vcodec_debug(instance, "flush ...\n");

	mtk_lat_buf_is_full(&instance->ctx->msg_queue);
	return vpu_dec_reset(&instance->vpu);
}

static void vp9_get_pic_info(struct vp9_instance *instance,
			 struct vdec_pic_info *pic)
{
	struct mtk_vcodec_ctx *ctx = instance->ctx;

	mtk_vcodec_debug(instance, "w %u h %u\n",
		ctx->picinfo.pic_w, ctx->picinfo.pic_h);

	ctx->picinfo.buf_w = (ctx->picinfo.pic_w + 63) & ~63;
	ctx->picinfo.buf_h = (ctx->picinfo.pic_h + 63) & ~63;
	ctx->picinfo.fb_sz[0] = ctx->picinfo.buf_w * ctx->picinfo.buf_h;
	ctx->picinfo.fb_sz[1] = ctx->picinfo.fb_sz[0] >> 1;
}

static void vp9_get_dpb_size(struct vp9_instance *instance,
	unsigned int *dpb_sz)
{
	*dpb_sz = 9;
}

static void vp9_get_crop_info(struct vp9_instance *instance,
	struct v4l2_rect *cr)
{
	struct mtk_vcodec_ctx *ctx = instance->ctx;

	cr->left = 0;
	cr->top = 0;
	cr->width = ctx->picinfo.pic_w;
	cr->height = ctx->picinfo.pic_h;

	mtk_vcodec_debug(instance, "l=%d, t=%d, w=%d, h=%d",
			 cr->left, cr->top, cr->width, cr->height);
}

static int vdec_vp9_slice_get_param(void *h_vdec,
			       enum vdec_get_param_type type, void *out)
{
	struct vp9_instance *instance = (struct vp9_instance *)h_vdec;

	switch (type) {
	case GET_PARAM_PIC_INFO:
		vp9_get_pic_info(instance, out);
		break;

	case GET_PARAM_DPB_SIZE:
		vp9_get_dpb_size(instance, out);
		break;

	case GET_PARAM_CROP_INFO:
		vp9_get_crop_info(instance, out);
		break;

	default:
		mtk_vcodec_err(instance, "invalid get parameter type=%d", type);
		return -EINVAL;
	}

	return 0;
}

extern void __iomem *vdec_reg_base[64];

//#define LOG_PAT

void RISCWrite_SOC_GLOBAL_CON(struct vp9_instance *instance,
	int reg, int val)
{
	unsigned int __iomem *p = vdec_reg_base[1];
#ifdef LOG_PAT
	pr_info("RISCWrite_SOC_GLOBAL_CON(%u,32'h%x);    /* base 0x%px, 0x%x */\n", reg, val, p + reg, reg << 2);
#endif
	writel(val, p + reg);
}

void RISCWrite_MISC(struct vp9_instance *instance,
	int reg, int val, int core)
{
	unsigned int __iomem *p = vdec_reg_base[2];
#ifdef LOG_PAT
	pr_info("RISCWrite_MISC(%u,32'h%x,%u);    /* base 0x%px, 0x%x */\n", reg, val, core, p + reg, reg << 2);
#endif
	writel(val, p + reg);
}

void RISCWrite_VLD(struct vp9_instance *instance,
	int reg, int val, int core)
{
	unsigned int __iomem *p = vdec_reg_base[3];
#ifdef LOG_PAT
	pr_info("RISCWrite_VLD(%u,32'h%x,%u);    /* base 0x%px, 0x%x */\n", reg, val, core, p + reg, reg << 2);
#endif
	writel(val, p + reg);
}

void RISCWrite_VLD_TOP(struct vp9_instance *instance,
	int reg, int val, int core)
{
	unsigned int __iomem *p = vdec_reg_base[4];
#ifdef LOG_PAT
	pr_info("RISCWrite_VLD_TOP(%u,32'h%x,%u);    /* base 0x%px, 0x%x */\n", reg, val, core, p + reg, reg << 2);
#endif
	writel(val, p + reg);
}

void RISCWrite_BS2(struct vp9_instance *instance,
	int reg, int val, int core)
{
	unsigned int __iomem *p = vdec_reg_base[5];
#ifdef LOG_PAT
	pr_info("RISCWrite_BS2(%u,32'h%x,%u);    /* base 0x%px, 0x%x */\n", reg, val, core, p + reg, reg << 2);
#endif
	writel(val, p + reg);
}

void RISCWrite_VP9_VLD(struct vp9_instance *instance,
	int reg, int val, int core)
{
	unsigned int __iomem *p = vdec_reg_base[6];
#ifdef LOG_PAT
	pr_info("RISCWrite_VP9_VLD(%u,32'h%x,%u);    /* base 0x%px, 0x%x */\n", reg, val, core, p + reg, reg << 2);
#endif
	writel(val, p + reg);
}

unsigned int RISCRead_SOC_GLOBAL_CON(struct vp9_instance *instance,
	int reg)
{
	unsigned int __iomem *p = vdec_reg_base[1];
	unsigned int val;
	val = readl(p + reg);
#ifdef LOG_PAT
	pr_info("RISCRead_SOC_GLOBAL_CON(%u);    /* base 0x%px, return 0x%x, 0x%x */\n", reg, p + reg, val, reg << 2);
#endif
	return val;
}

unsigned int RISCRead_MISC(struct vp9_instance *instance,
	int reg, int core)
{
	unsigned int __iomem *p = vdec_reg_base[2];
	unsigned int val;
	val = readl(p + reg);
#ifdef LOG_PAT
	pr_info("RISCRead_MISC(%u,%u);    /* base 0x%px, return 0x%x, 0x%x */\n", reg, core, p + reg, val, reg << 2);
#endif
	return val;
}

unsigned int RISCRead_VLD(struct vp9_instance *instance,
	int reg, int core)
{
	unsigned int __iomem *p = vdec_reg_base[3];
	unsigned int val;
	val = readl(p + reg);
#ifdef LOG_PAT
	pr_info("RISCRead_VLD(%u,%u);    /* base 0x%px, return 0x%x, 0x%x */\n", reg, core, p + reg, val, reg << 2);
#endif
	return val;
}

unsigned int RISCRead_VLD_TOP(struct vp9_instance *instance,
	int reg, int core)
{
	unsigned int __iomem *p = vdec_reg_base[4];
	unsigned int val;
	val = readl(p + reg);
#ifdef LOG_PAT
	pr_info("RISCRead_VLD_TOP(%u,%u);    /* base 0x%px, return 0x%x, 0x%x */\n", reg, core, p + reg, val, reg << 2);
#endif
	return val;
}

unsigned int RISCRead_BS2(struct vp9_instance *instance,
	int reg, int core)
{
	unsigned int __iomem *p = vdec_reg_base[5];
	unsigned int val;
	val = readl(p + reg);
#ifdef LOG_PAT
	pr_info("RISCRead_BS2(%u,%u);    /* base 0x%px, return 0x%x, 0x%x */\n", reg, core, p + reg, val, reg << 2);
#endif
	return val;
}

unsigned int RISCRead_VP9_VLD(struct vp9_instance *instance,
	int reg, int core)
{
	unsigned int __iomem *p = vdec_reg_base[6];
	unsigned int val;
	val = readl(p + reg);
#ifdef LOG_PAT
	pr_info("RISCRead_VP9_VLD(%u,%u);    /* base 0x%px, return 0x%x, 0x%x */\n", reg, core, p + reg, val, reg << 2);
#endif
	return val;
}

void wait_sram_stable_impl(struct vp9_instance *instance)
{
	int cnt = 60000;

	if (RISCRead_VLD(instance, 61, 8) & (1 << 15)) {
		while (cnt && (!(RISCRead_VLD(instance, 61, 8) & 0x1)))
			cnt--;
		if (cnt == 0) {
			pr_err("failed to wait sram stable 0x%x\n", RISCRead_VLD(instance, 61, 8));
		}
	}
}

void wait_dram_idle_impl(struct vp9_instance *instance)
{
	int cnt;
	int i;

	for (i = 68; i <= 79; i++) {
		cnt = 60000;
		while (0 != RISCRead_MISC(instance, i, 8)) {
			if (0 == cnt) {
				pr_err("failed to wait dram stable %u 0x%x\n", i, RISCRead_MISC(instance, i, 8));
				break;
			}
			cnt --;
		}
	}
}

void wait_sram_stable(struct vp9_instance *instance)
{
	wait_sram_stable_impl(instance);
	wait_dram_idle_impl(instance);
}

void wait_init_fetch_rdy(struct vp9_instance *instance)
{
	unsigned int cnt = 0x100000;

	while (cnt && (RISCRead_VLD(instance, 58, 8) & 1) == 0) {
		cnt--;
		if (cnt == 0) {
			pr_err("failed to wait init fetch rdy 0x%x\n", RISCRead_VLD(instance, 58, 8));
			break;
		}
	}
}

void init_hw(struct vp9_instance *instance, struct mtk_vcodec_mem *bs)
{
	int cnt;

	// disable DCM
	RISCWrite_SOC_GLOBAL_CON(instance, 6, 0x111);
	RISCWrite_SOC_GLOBAL_CON(instance, 134, 0x111);
	RISCRead_SOC_GLOBAL_CON(instance, 6);
	RISCRead_SOC_GLOBAL_CON(instance, 134);

	RISCWrite_SOC_GLOBAL_CON(instance, 62, 0);
	RISCWrite_MISC(instance, 61, 0, 8);
	RISCWrite_SOC_GLOBAL_CON(instance, 134, 1);
	RISCWrite_MISC(instance, 59, 1, 8);

	wait_sram_stable(instance);

	RISCWrite_VLD(instance, 66, 0x101, 8);
	RISCWrite_MISC(instance, 50, 0xfdff, 8);
	RISCWrite_MISC(instance, 51, 0x71e31182, 8);
	RISCWrite_MISC(instance, 94, 0xffdff041, 8);
	RISCWrite_MISC(instance, 33, 2, 8);
	RISCWrite_VLD(instance, 66, 0, 8);

	RISCWrite_MISC(instance, 1, 3, 8);
	RISCWrite_VP9_VLD(instance, 41, 1, 8);

	cnt = 60000;
	RISCWrite_VP9_VLD(instance, 106, 1, 8);
	while (RISCRead_VP9_VLD(instance, 106, 8) & 0x1) {
		cnt--;
		if (cnt <= 0) {
			pr_err("failed to clear counts table 0x%x\n", RISCRead_VP9_VLD(instance, 106, 8));
		}
	}
}

void init_bs(struct vp9_instance *instance, struct mtk_vcodec_mem *bs)
{
	unsigned int start = (unsigned int)bs->dma_addr;
	unsigned int end = start + 4096;
	unsigned int rdptr = start;

	RISCWrite_BS2(instance, 45, start >> 6, 8);
	RISCWrite_BS2(instance, 46, end >> 6, 8);
	RISCWrite_BS2(instance, 59, RISCRead_BS2(instance, 59, 8) | (1 << 28), 8);
	RISCWrite_VLD(instance, 59, RISCRead_VLD(instance, 59, 8) | (1 << 28), 8);
	RISCWrite_VLD(instance, 45, start >> 6, 8);
	RISCWrite_VLD(instance, 46, end >> 6, 8);
	RISCWrite_VLD(instance, 44, rdptr, 8);
	RISCWrite_VLD(instance, 66, 0x100, 8);
	RISCWrite_VLD(instance, 66, 0, 8);
	RISCWrite_VLD(instance, 35, 1 << 20, 8);
	wait_sram_stable(instance);
	wait_init_fetch_rdy(instance);
	RISCWrite_VLD(instance, 35, 1 << 23, 8);
}

unsigned int get_bs(struct vp9_instance *instance, struct mtk_vcodec_mem *bs)
{
	unsigned int val;

	val = RISCRead_VP9_VLD(instance, 0, 8);
	RISCRead_VP9_VLD(instance, 8, 8);

	return val >> 24;
}

static int local_check(struct vp9_instance *instance, struct mtk_vcodec_mem *bs, int round)
{
	unsigned int val;
	int i;
	int j;

	init_hw(instance, bs);
	init_bs(instance, bs);

	j = 0;
	for (i = 0; i < 1024; i++) {
		val = get_bs(instance, bs);
		if (val != ((unsigned char *)bs->va)[i]) {
			pr_err("mismatch position %u 0x%x 0x%x j %u round %d\n", i, val, ((unsigned char *)bs->va)[i], j, round);
			j++;
			if (j > 8)
				break;
		}
	}
	wait_sram_stable(instance);
	init_hw(instance, bs);
	return 0;
}

static int vdec_vp9_slice_lat_decode(void *h_vdec, struct mtk_vcodec_mem *bs,
				  struct vdec_fb *fb, bool *res_chg)
{
	struct mtk_vdec_lat_buf *lat_buf = NULL;
	struct vp9_per_frame_ctx *pfc;
	struct vp9_instance *instance;
	struct vp9_vsi *vsi;
	struct mtk_vcodec_ctx *ctx;
	int ret;

	instance = h_vdec;
	if (!instance || !instance->ctx)
		return -EINVAL;
	ctx  = instance->ctx;

	/* init msgQ for the first time */
	if (!ctx->msg_queue.init_ok &&
		mtk_vdec_init_msg_queue(ctx, &ctx->msg_queue,
		vdec_vp9_slice_core_decode, sizeof(struct vp9_per_frame_ctx))) {
		mtk_vcodec_err(instance, "Failed to init VP9 msg queue\n");
		return -ENOMEM;
	}

	if (!bs)
		return vdec_vp9_slice_flush(h_vdec, bs, fb, res_chg);
	{
		int i;
		int j;

		pr_info("check buffer\n");
		pr_info("gcon 0x%px misc 0x%px vld 0x%px vld_top 0x%px bs2 0x%px vp9 0x%px\n",
			vdec_reg_base[1],
			vdec_reg_base[2],
			vdec_reg_base[3],
			vdec_reg_base[4],
			vdec_reg_base[5],
			vdec_reg_base[6]);
		instance->vsi->row_info.buf = (unsigned long long)iommu_iova_to_phys(iommu_get_dma_domain(&instance->ctx->dev->plat_dev->dev), instance->bs.dma_addr);
		writel(1, &instance->vsi->state.err);
		instance->bs.size = 1024;
		instance->vsi->bs.buf.dma_addr = instance->bs.dma_addr;
		instance->vsi->bs.buf.size = instance->bs.size;
		instance->vsi->bs.frame.dma_addr = instance->bs.dma_addr;
		instance->vsi->bs.frame.size = instance->bs.size;
		for (i = 0; i < 4096; i++) {
			for (j = 0; j < 4096; j++)
				((unsigned char *)instance->bs.va)[j] = (i + j) & 0xff;
			memcpy_toio(instance->vsi->data, instance->bs.va, 1024);
			writel(i + 1, &instance->vsi->state.err);
			//pr_info("before local check round %u\n", i);
			local_check(instance, &instance->bs, i);
			//pr_info("after local check round %u\n", i);
			//pr_info("before remote check round %u\n", i);
			vpu_dec_reset(&instance->vpu);
			//pr_info("after remote check round %u\n", i);
		}
		writel(0, &instance->vsi->state.err);
		pr_info("check buffer end\n");

		if (bs->size > 4 * 1024 * 1024) {
			mtk_vcodec_err(instance, "large input 0x%lx\n", bs->size);
			memcpy(instance->bs.va, bs->va, 4 * 1024 * 1024);
			instance->bs.size = 4 * 1024 * 1024;
		} else {
			memcpy(instance->bs.va, bs->va, bs->size);
			instance->bs.size = bs->size;
		}
		bs = &instance->bs;

	if (0)
		{
			struct sg_table *sgt;

			sgt = kmalloc(sizeof(*sgt), GFP_KERNEL);
			if (!sgt) {
				//dev_err(buf->dev, "failed to alloc sg table\n");
				//return NULL;
			}

			ret = dma_get_sgtable_attrs(&instance->ctx->dev->plat_dev->dev, sgt, bs->va, bs->dma_addr,
				bs->size, 0);
			dma_sync_sg_for_device(&instance->ctx->dev->plat_dev->dev, sgt->sgl, sgt->orig_nents, DMA_TO_DEVICE);
			sg_free_table(sgt);
			kfree(sgt);
		}
	}

	lat_buf = mtk_vdec_get_lat_buf(&ctx->msg_queue);
	if (!lat_buf) {
		mtk_vcodec_err(instance, "Failed to get VP9 lat buf\n");
		return -EBUSY;
	}
	pfc = (struct vp9_per_frame_ctx *)lat_buf->private_data;
	if (!pfc)
		return -EINVAL;
	vsi = &pfc->vsi;

	ret = vp9_setup_lat(instance, bs, lat_buf, pfc);
	if (ret) {
		mtk_vcodec_err(instance,
			"Failed to setup VP9 lat ret %d\n", ret);
		return ret;
	}
	vp9_vsi_to_remote(vsi, instance->vsi);

	ret = vpu_dec_start(&instance->vpu, 0, 0);
	if (ret) {
		mtk_vcodec_err(instance,
			"Failed to dec VP9 ret %d\n", ret);
		return ret;
	}

	if (instance->irq) {
		ret = mtk_vcodec_wait_for_done_ctx(ctx,
			MTK_INST_IRQ_RECEIVED,
			WAIT_INTR_TIMEOUT_MS * 3);
		/* update remote vsi if decode timeout */
		if (ret) {
			mtk_vcodec_err(instance,
				"VP9 decode timeout %d\n", ret);
			writel(1, &instance->vsi->state.timeout);
		}
		ret = vpu_dec_end(&instance->vpu);
	}

	vp9_vsi_from_remote(vsi, instance->vsi, 0);
	ret = vp9_update_lat(instance, lat_buf, pfc);

	/* LAT trans full, re-decode */
	if (ret == -EAGAIN) {
		mtk_vcodec_err(instance, "VP9 trans full\n");
		mtk_queue_buf_to_lat(lat_buf);
		return 0;
	}

	/*
	 * LAT trans full, no more UBE
	 * decode timeout
	 */
	if (ret == -ENOMEM || vsi->state.timeout) {
		mtk_vcodec_err(instance,
			"VP9 insufficient buffer or timeout\n");
		mtk_queue_buf_to_lat(lat_buf);
		return -EBUSY;
	}

	mtk_vcodec_debug(instance, "lat dma 1 0x%lx 0x%lx\n", pfc->vsi.trans.dma_addr, pfc->vsi.trans.dma_addr_end);

	mtk_update_ube_wptr(&ctx->msg_queue, vsi->trans.dma_addr_end);
	mtk_queue_buf_to_core(ctx->dev, lat_buf);

	return 0;
}

static int vdec_vp9_slice_core_decode(struct mtk_vdec_lat_buf *lat_buf)
{
	struct vp9_per_frame_ctx *pfc;
	struct vp9_instance *instance;
	struct mtk_vcodec_ctx *ctx;
	struct vdec_fb *fb;
	int ret;

	if (!lat_buf) {
		pr_err("%s %d\n", __func__, __LINE__);
		return -EBUSY;
	}
	if (!lat_buf->private_data || !lat_buf->ctx) {
		pr_err("%s %d\n", __func__, __LINE__);
		return -EINVAL;
	}

	pfc = (struct vp9_per_frame_ctx *)lat_buf->private_data;
	ctx = lat_buf->ctx;
	if (!ctx) {
		pr_err("%s %d\n", __func__, __LINE__);
		return -EINVAL;
	}

	instance = ctx->drv_handle;
	if (!instance) {
		pr_err("%s %d\n", __func__, __LINE__);
		return -EINVAL;
	}

	fb = ctx->dev->vdec_pdata->get_cap_buffer(ctx);
	if (!fb) {
		pr_err("%s %d\n", __func__, __LINE__);
		return -EBUSY;
	}

	ret = vp9_setup_core(instance, fb, lat_buf, pfc);
	if (ret) {
		pr_err("%s %d\n", __func__, __LINE__);
		return ret;
	}
	vp9_vsi_to_remote(&pfc->vsi, instance->core_vsi);

	ret = vpu_dec_core(&instance->vpu);
	if (ret) {
		pr_err("%s %d\n", __func__, __LINE__);
		return ret;
	}

	if (instance->irq) {
		ret = mtk_vcodec_wait_for_core_done_ctx(ctx,
			MTK_INST_IRQ_RECEIVED,
			WAIT_INTR_TIMEOUT_MS * 3);
		/* update remote vsi if decode timeout */
		if (ret) {
			pr_err("%s %d\n", __func__, __LINE__);
			writel(1, &instance->core_vsi->state.timeout);
		}
		ret = vpu_dec_core_end(&instance->vpu);
	}

	vp9_vsi_from_remote(&pfc->vsi, instance->core_vsi, 1);
	ret = vp9_update_core(instance, lat_buf, pfc);
	if (ret) {
		pr_err("%s %d\n", __func__, __LINE__);
		return ret;
	}

	pfc->vsi.trans.dma_addr_end += instance->ctx->msg_queue.wdma_addr.dma_addr;
	mtk_vcodec_debug(instance, "core dma_addr_end 0x%lx\n", pfc->vsi.trans.dma_addr_end);
	mtk_update_ube_rptr(&ctx->msg_queue, pfc->vsi.trans.dma_addr_end);
	ctx->dev->vdec_pdata->cap_to_disp(ctx, fb, 0);

	return 0;
}

const struct vdec_common_if vdec_vp9_slice_lat_if = {
	.init		= vdec_vp9_slice_init,
	.decode		= vdec_vp9_slice_lat_decode,
	.get_param	= vdec_vp9_slice_get_param,
	.deinit		= vdec_vp9_slice_deinit,
};
