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

#ifndef _VDEC_VP9_CORE_H_
#define _VDEC_VP9_CORE_H_

#include "vdec_drv_base.h"
#include "mtk_vcodec_intr.h"
#include "mtk_vcodec_util.h"
#include "vdec_vp9_vpu.h"

#define VP9_COMPLIANCE_TEST 0
#define VP9_RES_CHG_FLOW !VP9_COMPLIANCE_TEST

#define VP9_SUPER_FRAME_SUPPORT 1 /* Fix Me for over 2 sub-frames */
#define VP9_SUPER_FRAME_BS_SZ 64

#define REFS_PER_FRAME 3
#define REF_FRAMES_LOG2 3
#define REF_FRAMES (1 << REF_FRAMES_LOG2)
#define VP9_MAX_FRM_BUFF_NUM (9 + 0)
#define VP9_MAX_FRM_BUFF_NODE_NUM (9 + 9)


/* block transform size */
enum vp9_tx_size {
	TX_4X4 = 0, /* 4x4 transform */
	TX_8X8 = 1, /* 8x8 transform */
	TX_16X16 = 2, /* 16x16 transform */
	TX_32X32 = 3, /* 32x32 transform */
	TX_SIZES
};

/* frame transform mode */
enum vp9_tx_mode {
	ONLY_4X4 = 0, /* only 4x4 transform used */
	ALLOW_8X8 = 1, /* allow block transform size up to 8x8 */
	ALLOW_16X16 = 2, /* allow block transform size up to 16x16 */
	ALLOW_32X32 = 3, /* allow block transform size up to 32x32 */
	TX_MODE_SELECT = 4, /* transform specified for each block */
	TX_MODES = 5,
};

enum vp9_tx_type {
	DCT_DCT = 0, /* DCT  in both horizontal and vertical */
	ADST_DCT = 1, /* ADST in vertical, DCT in horizontal */
	DCT_ADST = 2, /* DCT  in vertical, ADST in horizontal */
	ADST_ADST = 3, /* ADST in both directions */
	TX_TYPES = 4
};

enum vp9_color_space {
	UNKNOWN    = 0,
	BT_601     = 1, /* YUV */
	BT_709     = 2, /* YUV */
	SMPTE_170  = 3, /* YUV */
	SMPTE_240  = 4, /* YUV */
	RESERVED_1 = 5,
	RESERVED_2 = 6,
	SRGB       = 7	/* RGB */
};

enum vp9_frm_type {
	KEY_FRAME = 0,
	INTER_FRAME = 1,
	FRAME_TYPES,
};

enum vp9_pred_mode {
	DC_PRED,         /* Average of above and left pixels */
	V_PRED,          /* Vertical */
	H_PRED,          /* Horizontal */
	D45_PRED,        /* Directional 45  deg = round(arctan(1/1) * 180/pi) */
	D135_PRED,       /* Directional 135 deg = 180 - 45 */
	D117_PRED,       /* Directional 117 deg = 180 - 63 */
	D153_PRED,       /* Directional 153 deg = 180 - 27 */
	D207_PRED,       /* Directional 207 deg = 180 + 27 */
	D63_PRED,        /* Directional 63 deg = round(arctan(2/1) * 180/pi) */
	TM_PRED,         /* True-motion */
	NEARESTMV,
	NEARMV,
	ZEROMV,
	NEWMV,
	MB_MODE_COUNT
};

enum vp9_mv_ref_frm {
	MV_RF_NONE = -1,
	INTRA_FRAME = 0,
	LAST_FRAME = 1,
	GOLDEN_FRAME = 2,
	ALTREF_FRAME = 3,
	MAX_REF_FRAMES = 4
};

enum vp9_plane_type {
	PLANE_TYPE_Y  = 0,
	PLANE_TYPE_UV = 1,
	PLANE_TYPES
};

enum vp9_interp_filter {
	EIGHTTAP = 0,
	EIGHTTAP_SMOOTH = 1,
	EIGHTTAP_SHARP = 2,
	BILINEAR = 3,
	SWITCHABLE = 4 /* should be the last one */
};

enum vp9_partition_type {
	PARTITION_NONE,
	PARTITION_HORZ,
	PARTITION_VERT,
	PARTITION_SPLIT,
	PARTITION_TYPES,
	PARTITION_INVALID = PARTITION_TYPES
};

/* Symbols for coding which components are zero jointly */
#define MV_JOINTS 4
enum vp9_mv_joint_type {
	MV_JOINT_ZERO = 0,             /* Zero vector */
	MV_JOINT_HNZVZ = 1,            /* Vert zero, hor nonzero */
	MV_JOINT_HZVNZ = 2,            /* Hor zero, vert nonzero */
	MV_JOINT_HNZVNZ = 3,           /* Both components nonzero */
};

/* Symbols for coding magnitude class of nonzero components */
#define MV_CLASSES 11
enum vp9_mv_class_type {
	MV_CLASS_0 = 0,      /* (0, 2]     integer pel */
	MV_CLASS_1 = 1,      /* (2, 4]     integer pel */
	MV_CLASS_2 = 2,      /* (4, 8]     integer pel */
	MV_CLASS_3 = 3,      /* (8, 16]    integer pel */
	MV_CLASS_4 = 4,      /* (16, 32]   integer pel */
	MV_CLASS_5 = 5,      /* (32, 64]   integer pel */
	MV_CLASS_6 = 6,      /* (64, 128]  integer pel */
	MV_CLASS_7 = 7,      /* (128, 256] integer pel */
	MV_CLASS_8 = 8,      /* (256, 512] integer pel */
	MV_CLASS_9 = 9,      /* (512, 1024] integer pel */
	MV_CLASS_10 = 10,    /* (1024,2048] integer pel */
};

/* Coefficient token alphabet */
#define ZERO_TOKEN      0   /* 0     Extra Bits 0+0 */
#define ONE_TOKEN       1   /* 1     Extra Bits 0+1 */
#define TWO_TOKEN       2   /* 2     Extra Bits 0+1 */
#define THREE_TOKEN     3   /* 3     Extra Bits 0+1 */
#define FOUR_TOKEN      4   /* 4     Extra Bits 0+1 */
#define CATEGORY1_TOKEN 5   /* 5-6   Extra Bits 1+1 */
#define CATEGORY2_TOKEN 6   /* 7-10  Extra Bits 2+1 */
#define CATEGORY3_TOKEN 7   /* 11-18 Extra Bits 3+1 */
#define CATEGORY4_TOKEN 8   /* 19-34 Extra Bits 4+1 */
#define CATEGORY5_TOKEN 9   /* 35-66 Extra Bits 5+1 */
#define CATEGORY6_TOKEN 10  /* 67+   Extra Bits 14+1 */
#define EOB_TOKEN       11  /* EOB   Extra Bits 0+0 */

#define ENTROPY_TOKENS 12

#define ENTROPY_NODES 11

#define CLASS0_BITS 1  /* bits at integer precision for class 0 */
#define CLASS0_SIZE (1 << CLASS0_BITS)
#define MV_OFFSET_BITS (MV_CLASSES + CLASS0_BITS - 2)
#define MV_FP_SIZE 4

#define MV_MAX_BITS (MV_CLASSES + CLASS0_BITS + 2)
#define MV_MAX ((1 << MV_MAX_BITS) - 1)
#define MV_VALS ((MV_MAX << 1) + 1)

#define MV_IN_USE_BITS 14
#define MV_UPP ((1 << MV_IN_USE_BITS) - 1)
#define MV_LOW (-(1 << MV_IN_USE_BITS))

/* Coefficients are predicted via a 3-dimensional probability table. */

#define REF_TYPES 2 /* intra=0, inter=1 */

/* Middle dimension reflects the coefficient position within the transform. */
#define COEF_BANDS 6

/*
 * Inside dimension is measure of nearby complexity, that reflects the energy
 * of nearby coefficients are nonzero.  For the first coefficient (DC, unless
 * block type is 0), we look at the (already encoded) blocks above and to the
 * left of the current block.  The context index is then the number (0,1,or 2)
 * of these blocks having nonzero coefficients.
 * After decoding a coefficient, the measure is determined by the size of the
 * most recently decoded coefficient.
 * Note that the intuitive meaning of this measure changes as coefficients
 * are decoded, e.g., prior to the first token, a zero means that my neighbors
 * are empty while, after the first token, because of the use of end-of-block,
 * a zero means we just decoded a zero and hence guarantees that a non-zero
 * coefficient will appear later in this block.  However, this shift
 * in meaning is perfectly OK because our context depends also on the
 * coefficient band (and since zigzag positions 0, 1, and 2 are in
 * distinct bands).
 */
#define COEFF_CONTEXTS 6
#define UNCONSTRAINED_NODES 3

#define BLOCK_SIZE_GROUPS 4
#define SKIP_CONTEXTS 3
#define INTER_MODE_CONTEXTS 7

/* Segment Feature Masks */
#define MAX_MV_REF_CANDIDATES 2

#define MINQ 0
#define MAXQ 255
#define QINDEX_RANGE (MAXQ - MINQ + 1)
#define QINDEX_BITS 8

#define MAX_LOOP_FILTER 63
#define MAX_SHARPNESS 7
#define RRF_NEW_FORMULA 1

#define SIMD_WIDTH 16

#define MAX_REF_LF_DELTAS_VP9 4
#define MAX_MODE_LF_DELTAS_VP9 2

#define INTRA_INTER_CONTEXTS 4
#define COMP_INTER_CONTEXTS 5
#define REF_CONTEXTS 5
#define INTRA_MODES (TM_PRED + 1)

#define INTER_MODES (1 + NEWMV - NEARESTMV)

#define TX_SIZE_CONTEXTS 2
#define SWITCHABLE_FILTERS 3 /* number of switchable filters */
#define SWITCHABLE_FILTER_CONTEXTS (SWITCHABLE_FILTERS + 1)

#define TREE_SIZE(leaf_count) (2 * (leaf_count) - 2)
#define INTER_OFFSET(mode) ((mode) - NEARESTMV)


struct nmv_component {
	unsigned char sign;
	unsigned char classes[MV_CLASSES - 1];
	unsigned char class0[CLASS0_SIZE - 1];
	unsigned char bits[MV_OFFSET_BITS];
	unsigned char class0_fp[CLASS0_SIZE][MV_FP_SIZE - 1];
	unsigned char fp[MV_FP_SIZE - 1];
	unsigned char class0_hp;
	unsigned char hp;
};

struct nmv_context {
	unsigned char joints[MV_JOINTS - 1];
	struct nmv_component comps[2];
};

struct nmv_component_counts {
	unsigned int sign[2];
	unsigned int classes[MV_CLASSES];
	unsigned int class0[CLASS0_SIZE];
	unsigned int bits[MV_OFFSET_BITS][2];
	unsigned int class0_fp[CLASS0_SIZE][MV_FP_SIZE];
	unsigned int fp[MV_FP_SIZE];
	unsigned int class0_hp[2];
	unsigned int hp[2];
};

struct nmv_context_counts {
	unsigned int joints[MV_JOINTS];
	struct nmv_component_counts comps[2];
};

struct tx_probs {
	unsigned char p32x32[TX_SIZE_CONTEXTS][TX_SIZES - 1];
	unsigned char p16x16[TX_SIZE_CONTEXTS][TX_SIZES - 2];
	unsigned char p8x8[TX_SIZE_CONTEXTS][TX_SIZES - 3];
};

struct tx_counts {
	unsigned int p32x32[TX_SIZE_CONTEXTS][TX_SIZES];
	unsigned int p16x16[TX_SIZE_CONTEXTS][TX_SIZES - 1];
	unsigned int p8x8[TX_SIZE_CONTEXTS][TX_SIZES - 2];
};

#define PARTITION_PLOFFSET 4 /* number of probability models per block size */
#define PARTITION_CONTEXTS (4 * PARTITION_PLOFFSET)

struct frame_context {
	unsigned char y_mode_prob[BLOCK_SIZE_GROUPS][INTRA_MODES - 1];
	unsigned char uv_mode_prob[INTRA_MODES][INTRA_MODES - 1];
	unsigned char partition_prob[PARTITION_CONTEXTS][PARTITION_TYPES - 1];
	unsigned char coef_probs[TX_SIZES][PLANE_TYPES][REF_TYPES][COEF_BANDS][COEFF_CONTEXTS][UNCONSTRAINED_NODES];
	unsigned char switchable_interp_prob[SWITCHABLE_FILTER_CONTEXTS][SWITCHABLE_FILTERS - 1];
	unsigned char inter_mode_probs[INTER_MODE_CONTEXTS][INTER_MODES - 1];
	unsigned char intra_inter_prob[INTRA_INTER_CONTEXTS];
	unsigned char comp_inter_prob[COMP_INTER_CONTEXTS];
	unsigned char single_ref_prob[REF_CONTEXTS][2];
	unsigned char comp_ref_prob[REF_CONTEXTS];
	struct tx_probs tx_probs;
	unsigned char skip_probs[SKIP_CONTEXTS];
	struct nmv_context nmvc;
};

struct frame_count {
	unsigned int y_mode[BLOCK_SIZE_GROUPS][INTRA_MODES];
	unsigned int uv_mode[INTRA_MODES][INTRA_MODES];
	unsigned int partition[PARTITION_CONTEXTS][PARTITION_TYPES];
	unsigned int coef[TX_SIZES][PLANE_TYPES][REF_TYPES][COEF_BANDS][COEFF_CONTEXTS][UNCONSTRAINED_NODES + 1];
	unsigned int eob_branch[TX_SIZES][PLANE_TYPES][REF_TYPES][COEF_BANDS][COEFF_CONTEXTS];
	unsigned int switchable_interp[SWITCHABLE_FILTER_CONTEXTS][SWITCHABLE_FILTERS];
	unsigned int inter_mode[INTER_MODE_CONTEXTS][INTER_MODES];
	unsigned int intra_inter[INTRA_INTER_CONTEXTS][2];
	unsigned int comp_inter[COMP_INTER_CONTEXTS][2];
	unsigned int single_ref[REF_CONTEXTS][2][2];
	unsigned int comp_ref[REF_CONTEXTS][2];
	struct tx_counts tx;
	unsigned int skip[SKIP_CONTEXTS][2];
	struct nmv_context_counts mv;
};


#define MI_SIZE_LOG2 3
#define MI_BLOCK_SIZE_LOG2 (6 - MI_SIZE_LOG2) /* 64 = 2^6 */

#define MI_SIZE (1 << MI_SIZE_LOG2) /* pixels per mi-unit */
#define MI_BLOCK_SIZE (1 << MI_BLOCK_SIZE_LOG2) /* mi-units per max block */

#define MI_MASK (MI_BLOCK_SIZE - 1)

#define SEGMENT_DELTADATA 0
#define SEGMENT_ABSDATA 1

#define MAX_SEGMENTS 8
#define SEG_TREE_PROBS (MAX_SEGMENTS-1)

#define PREDICTION_PROBS 3

#define REF_SCALE_SHIFT 14
#define REF_NO_SCALE (1 << REF_SCALE_SHIFT)
#define REF_INVALID_SCALE -1
#define REF_INVALID_STEP -1

#define MIN_TILE_WIDTH_B64 4
#define MAX_TILE_WIDTH_B64 64

#define COEF_COUNT_SAT 24
#define COEF_MAX_UPDATE_FACTOR 112
#define COEF_COUNT_SAT_KEY 24
#define COEF_MAX_UPDATE_FACTOR_KEY 112
#define COEF_COUNT_SAT_AFTER_KEY 24
#define COEF_MAX_UPDATE_FACTOR_AFTER_KEY 128

#define MIN(x, y) (((x) < (y)) ? (x) : (y))
#define MAX(x, y) (((x) > (y)) ? (x) : (y))

#define ROUND_POWER_OF_TWO(value, n)(((value) + (1 << ((n) - 1))) >> (n))

#define ALIGN_POWER_OF_TWO(value, n)(((value) + ((1 << (n)) - 1)) & ~((1 << (n)) - 1))

#define COEFF_CONTEXTS 6
#define BAND_COEFF_CONTEXTS(band) ((band) == 0 ? 3 : COEFF_CONTEXTS)
#define EOB_MODEL_TOKEN 3

#define COUNT_SAT 20
#define MAX_UPDATE_FACTOR 128

/* Segment level features. */
enum vp9_seg_lvl {
	SEG_LVL_ALT_Q = 0, /* Use alternate Quantizer */
	SEG_LVL_ALT_LF = 1, /* Use alternate loop filter value */
	SEG_LVL_REF_FRAME = 2, /* Optional Segment reference frame */
	SEG_LVL_SKIP = 3, /* Optional Segment (0,0) + skip mode */
	SEG_LVL_MAX = 4 /* Number of features supported */
};

struct vp9_segment {
	unsigned char enabled;
	unsigned char update_map;
	unsigned char update_data;
	unsigned char abs_delta;
	unsigned char temporal_update;
	/*
	  * VP9 segment abs_delta (seg->abs_delta),
	  * VP9_segment enable 0 ~ 7 (feature_enabled)
	  */
	unsigned int seg_ctr;
	/* VP9 segment loopfilter feature data 0 (seg 0) ~ data 3,(seg 3) */
	unsigned int seg_feature_0_3;
	/* VP9 segment loopfilter feature data 4 (seg 4) ~ data 7,(seg 7) */
	unsigned int seg_feature_4_7;

	unsigned char tree_probs[SEG_TREE_PROBS];
	unsigned char pred_probs[PREDICTION_PROBS];

	short feature_data[MAX_SEGMENTS][SEG_LVL_MAX];
	unsigned int feature_mask[MAX_SEGMENTS];
};


struct vdec_vp9_hw_reg_base {
	void __iomem *sys;
	void __iomem *misc;
	void __iomem *ld;
	void __iomem *top;
	void __iomem *cm;
	void __iomem *av;
	void __iomem *hwp;
	void __iomem *hwb;
	void __iomem *hwg;
};

struct vdec_vp9_frm_hdr {
	unsigned int width;
	unsigned int height;
	unsigned char show_frame; /* for fb_status |= FB_ST_NOT_DISPLAY */
#if VP9_RES_CHG_FLOW
	unsigned char resolution_changed;
#endif
};

struct vdec_vp9_work_buf {
	unsigned int frmbuf_width;
	unsigned int frmbuf_height;
	struct mtk_vcodec_mem seg_id_buf;
	struct mtk_vcodec_mem tile_buf;
	struct mtk_vcodec_mem count_tbl_buf;
	struct mtk_vcodec_mem prob_tbl_buf;
	struct mtk_vcodec_mem mv_buf;
	struct vdec_fb sf_ref_buf[VP9_MAX_FRM_BUFF_NUM-1];

};

struct vp9_input_ctx {
	unsigned long v_fifo_sa;
	unsigned long v_fifo_ea;
	unsigned long p_fifo_sa;
	unsigned long p_fifo_ea;
	unsigned long v_frm_sa;
	unsigned long v_frm_ea;
	unsigned long p_frm_sa;
	unsigned long p_frm_end;
	unsigned int frm_sz;
	unsigned int uncompress_sz;
};

struct vp9_dram_buf {
	unsigned long va;
	unsigned long pa;
	unsigned int sz;
	unsigned int vpua;
};

struct vp9_fb_info {
	struct vdec_fb *fb;
	struct vp9_dram_buf y_buf;
	struct vp9_dram_buf c_buf;
	unsigned int y_width;
	unsigned int y_height;
	unsigned int y_crop_width;
	unsigned int y_crop_height;

	unsigned int c_width;
	unsigned int c_height;
	unsigned int c_crop_width;
	unsigned int c_crop_height;

	unsigned int frm_num;
};

struct vp9_ref_cnt_buf {
	struct vp9_fb_info buf;
	unsigned int ref_cnt;
};

struct vp9_scale_factors {
	int x_scale_fp; /* horizontal fixed point scale factor */
	int y_scale_fp; /* vertical fixed point scale factor */
	int x_step_q4;
	int y_step_q4;
	unsigned int ref_scaling_en;
};

struct vp9_ref_buf {
	struct vp9_fb_info *buf;
	struct vp9_scale_factors scale_factors;
	unsigned int idx; /* index of frm_bufs[VP9_MAX_FRM_BUFF_NUM] */
};

struct vp9_sf_ref_fb {
	struct vdec_fb fb;
	int used;
	int idx;
};

struct vp9_loop_filter_info {
	int filter_level;

	int sharpness_level;
	int last_sharpness_level;

	unsigned char mode_ref_delta_enabled;
	unsigned char mode_ref_delta_update;

	/* 0 = Intra, Last, GF, ARF */
	signed char ref_deltas[MAX_REF_LF_DELTAS_VP9];
	signed char last_ref_deltas[MAX_REF_LF_DELTAS_VP9];

	/* 0 = ZERO_MV, MV */
	signed char mode_deltas[MAX_MODE_LF_DELTAS_VP9];
	signed char last_mode_deltas[MAX_MODE_LF_DELTAS_VP9];
};

struct vp9_uncompressed_hdr {
	/* uncompressed header */
	unsigned int profile;
	enum vp9_frm_type frm_type;
	unsigned int show_frm;
	unsigned int show_exist;
	unsigned int frm_to_show;
	unsigned int resolution_changed;
	unsigned int width;
	unsigned int height;
	unsigned int color_space;
	unsigned int bit_depth;
	unsigned int sub_sampling_x;
	unsigned int sub_sampling_y;
	unsigned int err_res_mode;
	unsigned int refresh_frm_flags;
	/* Flag signaling that the frame is encoded using only INTRA modes. */
	unsigned int intra_only;
	/*
	 * Flag signaling that the frame context should be reset to default
	 * values.
	 * 0 or 1 implies don't reset, 2 reset just the context specified in the
	 * frame header, 3 reset all contexts.
	 */
	unsigned int reset_frm_context;
	unsigned int frm_parallel_dec_mode;
	unsigned int refresh_frm_context;
	unsigned int frm_context_idx;
	unsigned int allow_high_prec_mv;
	enum vp9_interp_filter interp_filter_type;
	unsigned int base_q_idx;
	int y_dc_delta_q;
	int c_dc_delta_q;
	int c_ac_delta_q;
	unsigned int first_partition_size;
	struct vp9_segment seg;
	unsigned int mi_cols;
	int log2_tile_cols;
	int log2_tile_rows;
	unsigned int lossless;
	bool use_prev_mi;
	struct vp9_loop_filter_info loop_filter;
};


#define FRAME_BUFFERS (REF_FRAMES + 4)
#define FRAME_CONTEXTS_LOG2 2
#define FRAME_CONTEXTS (1 << FRAME_CONTEXTS_LOG2)

enum vp9_ref_mode {
	SINGLE_REFERENCE      = 0,
	COMPOUND_REFERENCE    = 1,
	REFERENCE_MODE_SELECT = 2,
	REFERENCE_MODES       = 3,
};

/*
 * struct vdec_vp9_vpu_drv - shared buffer between host and VPU driver
 */
struct vdec_vp9_vpu_drv {
	unsigned char sf_bs_buf[VP9_SUPER_FRAME_BS_SZ];
	struct vp9_sf_ref_fb sf_ref_fb[VP9_MAX_FRM_BUFF_NUM-1];
	int sf_next_ref_fb_idx;
	unsigned int sf_frm_cnt;
	unsigned int sf_frm_offset[VP9_MAX_FRM_BUFF_NUM-1];
	unsigned int sf_frm_sz[VP9_MAX_FRM_BUFF_NUM-1];
	unsigned int sf_frm_idx;
	unsigned int sf_init;
	struct vdec_fb fb;
	struct mtk_vcodec_mem bs;
	struct vdec_fb cur_fb;
	unsigned int pic_w;
	unsigned int pic_h;
	unsigned int buf_w;
	unsigned int buf_h;
	unsigned int profile;
	unsigned int show_frm;
	unsigned int show_exist;
	unsigned int frm_to_show;
	unsigned int refresh_frm_flags;
	unsigned int resolution_changed;

	struct vp9_input_ctx input_ctx;
	/* should not be changed except reallocate */
	struct vp9_ref_cnt_buf frm_bufs[VP9_MAX_FRM_BUFF_NUM];
	int ref_frm_map[REF_FRAMES]; /* maps fb_idx to reference slot */
	unsigned int new_fb_idx;
	unsigned int frm_num;
	/* Dram Buffer */
	struct vp9_dram_buf seg_id_buf;
	struct vp9_dram_buf tile_buf;
	struct vp9_dram_buf count_tbl_buf;
	struct vp9_dram_buf prob_tbl_buf;
	struct vp9_dram_buf mv_buf;
	/* Each frame can reference REFS_PER_FRAME buffers */
	struct vp9_ref_buf frm_refs[REFS_PER_FRAME];

	struct vp9_uncompressed_hdr uncompressed_hdr;
	struct frame_context fc;  /* this frame entropy */
	struct frame_context frame_contexts[FRAME_CONTEXTS];
	struct frame_count counts;
	enum vp9_tx_mode tx_mode;
	enum vp9_frm_type last_frm_type;
	enum vp9_ref_mode ref_mode;
	unsigned int last_width;
	unsigned int last_height;
	unsigned int last_show_frm;

};

struct vdec_vp9_vpu_inst {
	wait_queue_head_t wq_hd;
	int signaled;
	int failure;
	unsigned int h_drv;
	struct vdec_vp9_vpu_drv *drv;
};

/* VP9 VDEC handle */
struct vdec_vp9_inst {
	struct vdec_vp9_hw_reg_base hw_reg_base;
	struct vdec_vp9_work_buf work_buf;
	struct vdec_vp9_frm_hdr frm_hdr;
	struct vdec_fb_node dec_fb[VP9_MAX_FRM_BUFF_NODE_NUM];
	struct list_head available_fb_node_list;
	struct list_head fb_use_list;
	struct list_head fb_free_list;
	struct list_head fb_disp_list;
	struct vdec_fb *cur_fb;
	unsigned int frm_cnt;
	unsigned int total_frm_cnt;
	void *ctx;
	struct platform_device *dev;
	struct vdec_vp9_vpu_inst vpu;
	unsigned int show_reg;
	struct file *log;
	struct mtk_vcodec_mem mem;
};

bool vp9_get_hw_reg_base(struct vdec_vp9_inst *handle);
bool vp9_alloc_work_buf(struct vdec_vp9_inst *handle);
bool vp9_free_work_buf(struct vdec_vp9_inst *handle);
struct vdec_vp9_inst *vp9_alloc_inst(void *ctx);
void vp9_free_handle(struct vdec_vp9_inst *handle);
bool vp9_init_proc(struct vdec_vp9_inst *handle,
		   struct vdec_pic_info *pic_info);
bool vp9_dec_proc(struct vdec_vp9_inst *handle, struct mtk_vcodec_mem *bs,
		  struct vdec_fb *fb);
bool vp9_check_proc(struct vdec_vp9_inst *handle);
int vp9_get_sf_ref_fb(struct vdec_vp9_inst *handle);
bool vp9_free_sf_ref_fb(struct vdec_vp9_inst *handle, struct vdec_fb *fb);
void vp9_free_all_sf_ref_fb(struct vdec_vp9_inst *handle);
bool vp9_is_sf_ref_fb(struct vdec_vp9_inst *handle, struct vdec_fb *fb);
bool vp9_is_last_sub_frm(struct vdec_vp9_inst *handle);

bool vp9_add_to_fb_disp_list(struct vdec_vp9_inst *handle,
			     struct vdec_fb *fb);
struct vdec_fb *vp9_rm_from_fb_disp_list(struct vdec_vp9_inst
		*handle);
bool vp9_add_to_fb_use_list(struct vdec_vp9_inst *handle,
			    struct vdec_fb *fb);
struct vdec_fb *vp9_rm_from_fb_use_list(struct vdec_vp9_inst
					*handle, unsigned long addr);
bool vp9_add_to_fb_free_list(struct vdec_vp9_inst *handle,
			     struct vdec_fb *fb);
struct vdec_fb *vp9_rm_from_fb_free_list(struct vdec_vp9_inst
		*handle);
bool vp9_fb_use_list_to_fb_free_list(struct vdec_vp9_inst
				     *handle);
void vp9_reset(struct vdec_vp9_inst *handle);

#endif
