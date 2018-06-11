#ifndef _DPU_DRM_H_
#define _DPU_DRM_H_

#include "drm.h"

/* Total number of supported color planes */
#define DPU_MAX_PLANES  4

/* Total number of parameterized detail enhancer mapping curves */
#define DPU_MAX_DE_CURVES 3

 /* Y/RGB and UV filter configuration */
#define FILTER_EDGE_DIRECTED_2D		0x0
#define FILTER_CIRCULAR_2D		0x1
#define FILTER_SEPARABLE_1D		0x2
#define FILTER_BILINEAR			0x3

/* Alpha filters */
#define FILTER_ALPHA_DROP_REPEAT	0x0
#define FILTER_ALPHA_BILINEAR		0x1
#define FILTER_ALPHA_2D			0x3

/* Blend filters */
#define FILTER_BLEND_CIRCULAR_2D	0x0
#define FILTER_BLEND_SEPARABLE_1D	0x1

/* LUT configuration flags */
#define SCALER_LUT_SWAP			0x1
#define SCALER_LUT_DIR_WR		0x2
#define SCALER_LUT_Y_CIR_WR		0x4
#define SCALER_LUT_UV_CIR_WR		0x8
#define SCALER_LUT_Y_SEP_WR		0x10
#define SCALER_LUT_UV_SEP_WR		0x20

/**
 * Blend operations for "blend_op" property
 *
 * @DPU_DRM_BLEND_OP_NOT_DEFINED:   No blend operation defined for the layer.
 * @DPU_DRM_BLEND_OP_OPAQUE:        Apply a constant blend operation. The layer
 *                                  would appear opaque in case fg plane alpha
 *                                  is 0xff.
 * @DPU_DRM_BLEND_OP_PREMULTIPLIED: Apply source over blend rule. Layer already
 *                                  has alpha pre-multiplication done. If the fg
 *                                  plane alpha is less than 0xff, apply
 *                                  modulation as well. This operation is
 *                                  intended on layers having alpha channel.
 * @DPU_DRM_BLEND_OP_COVERAGE:      Apply source over blend rule. Layer is not
 *                                  alpha pre-multiplied. Apply
 *                                  pre-multiplication. If fg plane alpha is
 *                                  less than 0xff, apply modulation as well.
 * @DPU_DRM_BLEND_OP_MAX:           Used to track maximum blend operation
 *                                  possible by mdp.
 */
#define DPU_DRM_BLEND_OP_NOT_DEFINED    0
#define DPU_DRM_BLEND_OP_OPAQUE         1
#define DPU_DRM_BLEND_OP_PREMULTIPLIED  2
#define DPU_DRM_BLEND_OP_COVERAGE       3
#define DPU_DRM_BLEND_OP_MAX            4

/**
 * Bit masks for "src_config" property
 * construct bitmask via (1UL << DPU_DRM_<flag>)
 */
#define DPU_DRM_DEINTERLACE         0   /* Specifies interlaced input */

/* DRM bitmasks are restricted to 0..63 */
#define DPU_DRM_BITMASK_COUNT       64

/* Number of dest scalers supported */
#define DPU_MAX_DS_COUNT 2

/*
 * Destination scaler flag config
 */
#define DPU_DRM_DESTSCALER_ENABLE           0x1
#define DPU_DRM_DESTSCALER_SCALE_UPDATE     0x2
#define DPU_DRM_DESTSCALER_ENHANCER_UPDATE  0x4
#define DPU_DRM_DESTSCALER_PU_ENABLE        0x8

/**
 * struct dpu_drm_dest_scaler_cfg - destination scaler config structure
 * @flags:      Flag to switch between mode for destination scaler
 *              refer to destination scaler flag config
 * @index:      Destination scaler selection index
 * @lm_width:   Layer mixer width configuration
 * @lm_height:  Layer mixer height configuration
 * @scaler_cfg: The scaling parameters for all the mode except disable
 *              Userspace pointer to struct dpu_drm_scaler_v2
 */
struct dpu_drm_dest_scaler_cfg {
	uint32_t flags;
	uint32_t index;
	uint32_t lm_width;
	uint32_t lm_height;
	uint64_t scaler_cfg;
};

/**
 * struct dpu_drm_dest_scaler_data - destination scaler data struct
 * @num_dest_scaler: Number of dest scalers to be configured
 * @ds_cfg:          Destination scaler block configuration
 */
struct dpu_drm_dest_scaler_data {
	uint32_t num_dest_scaler;
	struct dpu_drm_dest_scaler_cfg ds_cfg[DPU_MAX_DS_COUNT];
};

/*
 * Define constants for struct dpu_drm_csc
 */
#define DPU_CSC_MATRIX_COEFF_SIZE   9
#define DPU_CSC_CLAMP_SIZE          6
#define DPU_CSC_BIAS_SIZE           3

/**
 * struct dpu_drm_csc_v1 - version 1 of struct dpu_drm_csc
 * @ctm_coeff:          Matrix coefficients, in S31.32 format
 * @pre_bias:           Pre-bias array values
 * @post_bias:          Post-bias array values
 * @pre_clamp:          Pre-clamp array values
 * @post_clamp:         Post-clamp array values
 */
struct dpu_drm_csc_v1 {
	int64_t ctm_coeff[DPU_CSC_MATRIX_COEFF_SIZE];
	uint32_t pre_bias[DPU_CSC_BIAS_SIZE];
	uint32_t post_bias[DPU_CSC_BIAS_SIZE];
	uint32_t pre_clamp[DPU_CSC_CLAMP_SIZE];
	uint32_t post_clamp[DPU_CSC_CLAMP_SIZE];
};

/**
 * struct dpu_drm_color - struct to store the color and alpha values
 * @color_0: Color 0 value
 * @color_1: Color 1 value
 * @color_2: Color 2 value
 * @color_3: Color 3 value
 */
struct dpu_drm_color {
	uint32_t color_0;
	uint32_t color_1;
	uint32_t color_2;
	uint32_t color_3;
};

/* Total number of supported dim layers */
#define DPU_MAX_DIM_LAYERS 7

/* DPU_DRM_DIM_LAYER_CONFIG_FLAG - flags for Dim Layer */
/* Color fill inside of the rect, including border */
#define DPU_DRM_DIM_LAYER_INCLUSIVE     0x1
/* Color fill outside of the rect, excluding border */
#define DPU_DRM_DIM_LAYER_EXCLUSIVE     0x2

/**
 * struct dpu_drm_dim_layer - dim layer cfg struct
 * @flags:         Refer DPU_DRM_DIM_LAYER_CONFIG_FLAG for possible values
 * @stage:         Blending stage of the dim layer
 * @color_fill:    Color fill for dim layer
 * @rect:          Dim layer coordinates
 */
struct dpu_drm_dim_layer_cfg {
	uint32_t flags;
	uint32_t stage;
	struct dpu_drm_color color_fill;
	struct drm_clip_rect rect;
};

/**
 * struct dpu_drm_dim_layer_v1 - version 1 of dim layer struct
 * @num_layers:    Numer of Dim Layers
 * @layer:         Dim layer user cfgs ptr for the num_layers
 */
struct dpu_drm_dim_layer_v1 {
	uint32_t num_layers;
	struct dpu_drm_dim_layer_cfg layer_cfg[DPU_MAX_DIM_LAYERS];
};

/* Writeback Config version definition */
#define DPU_DRM_WB_CFG		0x1

/* DPU_DRM_WB_CONFIG_FLAGS - Writeback configuration flags */
#define DPU_DRM_WB_CFG_FLAGS_CONNECTED	(1<<0)

/**
 * struct dpu_drm_wb_cfg - Writeback configuration structure
 * @flags:		see DRM_MSM_WB_CONFIG_FLAGS
 * @connector_id:	writeback connector identifier
 * @count_modes:	Count of modes in modes_ptr
 * @modes:		Pointer to struct drm_mode_modeinfo
 */
struct dpu_drm_wb_cfg {
	uint32_t flags;
	uint32_t connector_id;
	uint32_t count_modes;
	uint64_t modes;
};

#define DPU_MAX_ROI_V1	4

/**
 * struct dpu_drm_roi_v1 - list of regions of interest for a drm object
 * @num_rects: number of valid rectangles in the roi array
 * @roi: list of roi rectangles
 */
struct dpu_drm_roi_v1 {
	uint32_t num_rects;
	struct drm_clip_rect roi[DPU_MAX_ROI_V1];
};

/**
 * Define extended power modes supported by the DPU connectors.
 */
#define DPU_MODE_DPMS_ON	0
#define DPU_MODE_DPMS_LP1	1
#define DPU_MODE_DPMS_LP2	2
#define DPU_MODE_DPMS_STANDBY	3
#define DPU_MODE_DPMS_SUSPEND	4
#define DPU_MODE_DPMS_OFF	5

#endif /* _DPU_DRM_H_ */
