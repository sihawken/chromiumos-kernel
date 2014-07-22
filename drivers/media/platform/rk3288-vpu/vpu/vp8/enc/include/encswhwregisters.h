/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2006 ROCKCHIP PRODUCTS OY                --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 The entire notice above must be reproduced                --
--                  on all copies and should not be removed.                 --
--                                                                           --
------------------------------------------------------------------------------
--
--  Description :  Encoder SW/HW interface register definitions
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------

    Table of contents

    1. Include headers
    2. External compiler flags
    3. Module defines

-----------------------------------------------------------------------------*/
#ifndef ENC_SWHWREGISTERS_H
#define ENC_SWHWREGISTERS_H

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include "basetype.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

#define ASIC_SWREG_AMOUNT               (0x28C/4+1)

#define ASIC_INPUT_YUV420PLANAR         0x00
#define ASIC_INPUT_YUV420SEMIPLANAR     0x01
#define ASIC_INPUT_YUYV422INTERLEAVED   0x02
#define ASIC_INPUT_UYVY422INTERLEAVED   0x03
#define ASIC_INPUT_RGB565               0x04
#define ASIC_INPUT_RGB555               0x05
#define ASIC_INPUT_RGB444               0x06
#define ASIC_INPUT_RGB888               0x07
#define ASIC_INPUT_RGB101010            0x08

/* Bytes of external memory for VP8 counters for probability updates,
 * 252 counters for dct coeff probs, 1 for skipped, 1 for intra type and
 * 2 * 11 for mv probs, each counter 2 bytes */
#define ASIC_VP8_PROB_COUNT_SIZE            (244*2)
#define ASIC_VP8_PROB_COUNT_MODE_OFFSET     220
#define ASIC_VP8_PROB_COUNT_MV_OFFSET       222

/* HW _register field names */
enum reg_name {
	_h_enc_product_id,
	_h_enc_product_major,
	_h_enc_product_minor,
	_h_enc_product_build,

	_h_enc_irq_slice_ready,
	_h_enc_irq_timeout,
	_h_enc_irq_buffer,
	_h_enc_irq_reset,
	_h_enc_irq_bus_error,
	_h_enc_irq_frame_ready,
	_h_enc_irq_disable,
	_h_enc_irq,

	_h_enc_axi_write_id,
	_h_enc_axi_read_id,
	_h_enc_output_swap16,
	_h_enc_input_swap16,
	_h_enc_burst_length,
	_h_enc_burst_disable,
	_h_enc_burst_incr,
	_h_enc_data_discard,
	_h_enc_clock_gating,
	_h_enc_output_swap32,
	_h_enc_input_swap32,
	_h_enc_output_swap8,
	_h_enc_input_swap8,

	_h_enc_test_counter,
	_h_enc_test_length,
	_h_enc_test_mem,
	_h_enc_test_reg,
	_h_enc_test_irq,

	_h_enc_base_stream,
	_h_enc_base_control,
	_h_enc_base_ref_lum,
	_h_enc_base_ref_chr,
	_h_enc_base_rec_lum,
	_h_enc_base_rec_chr,
	_h_enc_base_in_lum,
	_h_enc_base_in_cb,
	_h_enc_base_in_cr,

	_h_enc_int_timeout,
	_h_enc_mv_write,
	_h_enc_nal_size_write,
	_h_enc_int_slice_ready,
	_h_enc_width,
	_h_enc_height,
	_h_enc_rec_write_disable,
	_h_enc_picture_type,
	_h_enc_encoding_mode,
	_h_enc_enable,

	_h_enc_chr_offset,
	_h_enc_lum_offset,
	_h_enc_row_length,
	_h_enc_x_fill,
	_h_enc_y_fill,
	_h_enc_input_format,
	_h_enc_input_rot,

	_h_enc_base_ref_lum2,
	_h_enc_base_ref_chr2,
	_h_enc_pic_init_qp,
	_h_enc_slice_alpha,
	_h_enc_slice_beta,
	_h_enc_chroma_qp,
	_h_enc_idr_pic_id,
	_h_enc_constr_ip,
	_h_enc_pps_id,
	_h_enc_ip_prev_mode_favor,
	_h_enc_frame_num,

	_h_enc_deblocking,
	_h_enc_slice_size,
	_h_enc_disable_qpmv,
	_h_enc_transform8x8,
	_h_enc_cabac_init_idc,
	_h_enc_cabac_enable,
	_h_enc_inter4_restrict,
	_h_enc_stream_mode,
	_h_enc_ip_intra16_favor,

	_h_enc_split_mv,
	_h_enc_dmv_penalty1p,
	_h_enc_dmv_penalty4p,
	_h_enc_dmv_penalty_qp,

	_h_enc_jpeg_mode,
	_h_enc_jpeg_slice,
	_h_enc_jpeg_rst_int,
	_h_enc_jpeg_rst,
	_h_enc_split_penalty16x8,
	_h_enc_split_penalty8x8,
	_h_enc_split_penalty8x4,

	_h_enc_skip_penalty,
	_h_enc_num_slices_ready,
	_h_enc_inter_favor,

	_h_enc_strm_hdr_rem1,
	_h_enc_strm_hdr_rem2,

	_h_enc_strm_buf_limit,

	_h_enc_mad_qp_delta,
	_h_enc_mad_threshold,
	_h_enc_qp_sum,

	_h_enc_qp,
	_h_enc_max_qp,
	_h_enc_min_qp,
	_h_enc_cp_dist,

	_h_enc_cp1_word_target,
	_h_enc_cp2_word_target,
	_h_enc_cp3_word_target,
	_h_enc_cp4_word_target,
	_h_enc_cp5_word_target,
	_h_enc_cp6_word_target,
	_h_enc_cp7_word_target,
	_h_enc_cp8_word_target,
	_h_enc_cp9_word_target,
	_h_enc_cp10_word_target,

	_h_enc_cp_word_error1,
	_h_enc_cp_word_error2,
	_h_enc_cp_word_error3,
	_h_enc_cp_word_error4,
	_h_enc_cp_word_error5,
	_h_enc_cp_word_error6,

	_h_enc_cp_delta_qp1,
	_h_enc_cp_delta_qp2,
	_h_enc_cp_delta_qp3,
	_h_enc_cp_delta_qp4,
	_h_enc_cp_delta_qp5,
	_h_enc_cp_delta_qp6,
	_h_enc_cp_delta_qp7,

	_h_enc_vp8_y1_quant_dc,
	_h_enc_vp8_y1_zbin_dc,
	_h_enc_vp8_y1_round_dc,
	_h_enc_vp8_y1_quant_ac,
	_h_enc_vp8_y1_zbin_ac,
	_h_enc_vp8_y1_round_ac,
	_h_enc_vp8_y2_quant_dc,
	_h_enc_vp8_y2_zbin_dc,
	_h_enc_vp8_y2_round_dc,
	_h_enc_vp8_y2_quant_ac,
	_h_enc_vp8_y2_zbin_ac,
	_h_enc_vp8_y2_round_ac,
	_h_enc_vp8_ch_quant_dc,
	_h_enc_vp8_ch_zbin_dc,
	_h_enc_vp8_ch_round_dc,
	_h_enc_vp8_ch_quant_ac,
	_h_enc_vp8_ch_zbin_ac,
	_h_enc_vp8_ch_round_ac,

	_h_enc_vp8_y1_dequant_dc,
	_h_enc_vp8_y1_dequant_ac,
	_h_enc_vp8_y2_dequant_dc,
	_h_enc_vp8_mv_ref_idx,
	_h_enc_vp8_y2_dequant_ac,
	_h_enc_vp8_ch_dequant_dc,
	_h_enc_vp8_ch_dequant_ac,
	_h_enc_vp8_mv_ref_idx2,
	_h_enc_vp8_ref2_enable,
	_h_enc_vp8_segment_enable,
	_h_enc_vp8_segment_map_update,

	_h_enc_vp8_bool_enc_value,
	_h_enc_vp8_golden_penalty,
	_h_enc_vp8_filter_sharpness,
	_h_enc_vp8_filter_level,
	_h_enc_vp8_dct_partition_count,
	_h_enc_vp8_bool_enc_value_bits,
	_h_enc_vp8_bool_enc_range,

	_h_enc_start_offset,
	_h_enc_rlc_sum,
	_h_enc_mad_count,
	_h_enc_mb_count,

	_h_enc_base_next_lum,

	_h_enc_stab_mode,
	_h_enc_stab_minimum,
	_h_enc_stab_motion_sum,
	_h_enc_stab_gmv_x,
	_h_enc_stab_matrix1,
	_h_enc_stab_gmv_y,
	_h_enc_stab_matrix2,
	_h_enc_stab_matrix3,
	_h_enc_stab_matrix4,
	_h_enc_stab_matrix5,
	_h_enc_stab_matrix6,
	_h_enc_stab_matrix7,
	_h_enc_stab_matrix8,
	_h_enc_stab_matrix9,

	_h_enc_base_cabac_ctx,
	_h_enc_base_mv_write,

	_h_enc_rgb_coeff_a,
	_h_enc_rgb_coeff_b,
	_h_enc_rgb_coeff_c,
	_h_enc_rgb_coeff_e,
	_h_enc_rgb_coeff_f,

	_h_enc_r_mask_msb,
	_h_enc_g_mask_msb,
	_h_enc_b_mask_msb,

	_h_enc_intra_area_left,
	_h_enc_intra_area_right,
	_h_enc_intra_area_top,
	_h_enc_intra_area_bottom,

	_h_enc_cir_start,
	_h_enc_cir_interval,

	_h_enc_intra_slice_map1,
	_h_enc_intra_slice_map2,
	_h_enc_intra_slice_map3,
	_h_enc_base_partition1,
	_h_enc_base_partitirk,
	_h_enc_base_vp8_prob_count,

	_h_enc_roi1_left,
	_h_enc_roi1_right,
	_h_enc_roi1_top,
	_h_enc_roi1_bottom,

	_h_enc_roi2_left,
	_h_enc_roi2_right,
	_h_enc_roi2_top,
	_h_enc_roi2_bottom,

	_h_enc_roi1_delta_qp,
	_h_enc_roi2_delta_qp,
	_h_enc_zero_mv_favor,
	_h_enc_split_penalty4x4,

	_h_enc_mvc_priority_id,
	_h_enc_mvc_view_id,
	_h_enc_mvc_temporal_id,
	_h_enc_mvc_anchor_pic_flag,
	_h_enc_mvc_inter_view_flag,

	_h_enc_hw_tiled_support,
	_h_enc_hw_search_area,
	_h_enc_hw_rgb_support,
	_h_enc_hw_h264_support,
	_h_enc_hw_vp8_support,
	_h_enc_hw_jpeg_support,
	_h_enc_hw_stab_support,
	_h_enc_hw_bus,
	_h_enc_hw_synthesis_lan,
	_h_enc_hw_bus_width,
	_h_enc_hw_max_video_width,

	_h_enc_jpeg_quant_luma1,
	_h_enc_jpeg_quant_luma2,
	_h_enc_jpeg_quant_luma3,
	_h_enc_jpeg_quant_luma4,
	_h_enc_jpeg_quant_luma5,
	_h_enc_jpeg_quant_luma6,
	_h_enc_jpeg_quant_luma7,
	_h_enc_jpeg_quant_luma8,
	_h_enc_jpeg_quant_luma9,
	_h_enc_jpeg_quant_luma10,
	_h_enc_jpeg_quant_luma11,
	_h_enc_jpeg_quant_luma12,
	_h_enc_jpeg_quant_luma13,
	_h_enc_jpeg_quant_luma14,
	_h_enc_jpeg_quant_luma15,
	_h_enc_jpeg_quant_luma16,

	_h_enc_jpeg_quant_chroma1,
	_h_enc_jpeg_quant_chroma2,
	_h_enc_jpeg_quant_chroma3,
	_h_enc_jpeg_quant_chroma4,
	_h_enc_jpeg_quant_chroma5,
	_h_enc_jpeg_quant_chroma6,
	_h_enc_jpeg_quant_chroma7,
	_h_enc_jpeg_quant_chroma8,
	_h_enc_jpeg_quant_chroma9,
	_h_enc_jpeg_quant_chroma10,
	_h_enc_jpeg_quant_chroma11,
	_h_enc_jpeg_quant_chroma12,
	_h_enc_jpeg_quant_chroma13,
	_h_enc_jpeg_quant_chroma14,
	_h_enc_jpeg_quant_chroma15,
	_h_enc_jpeg_quant_chroma16,

	/* VP8 penalty registers */
	_h_enc_vp8_mode0_penalty,
	_h_enc_vp8_mode1_penalty,
	_h_enc_vp8_mode2_penalty,
	_h_enc_vp8_mode3_penalty,
	_h_enc_vp8_bmode0_penalty,
	_h_enc_vp8_bmode1_penalty,
	_h_enc_vp8_bmode2_penalty,
	_h_enc_vp8_bmode3_penalty,
	_h_enc_vp8_bmode4_penalty,
	_h_enc_vp8_bmode5_penalty,
	_h_enc_vp8_bmode6_penalty,
	_h_enc_vp8_bmode7_penalty,
	_h_enc_vp8_bmode8_penalty,
	_h_enc_vp8_bmode9_penalty,
	_h_enc_base_vp8_segment_map,
	_h_enc_vp8_seg1_y1_quant_dc,
	_h_enc_vp8_seg1Y1_zbin_dc,
	_h_enc_vp8_seg1Y1_round_dc,
	_h_enc_vp8_seg1_y1_quant_ac,
	_h_enc_vp8_seg1Y1_zbin_ac,
	_h_enc_vp8_seg1Y1_round_ac,
	_h_enc_vp8_seg1Y2_quant_dc,
	_h_enc_vp8_seg1Y2_zbin_dc,
	_h_enc_vp8_seg1Y2_round_dc,
	_h_enc_vp8_seg1Y2_quant_ac,
	_h_enc_vp8_seg1Y2_zbin_ac,
	_h_enc_vp8_seg1Y2_round_ac,
	_h_enc_vp8_seg1_ch_quant_dc,
	_h_enc_vp8_seg1_ch_zbin_dc,
	_h_enc_vp8_seg1_ch_round_dc,
	_h_enc_vp8_seg1_ch_quant_ac,
	_h_enc_vp8_seg1_ch_zbin_ac,
	_h_enc_vp8_seg1_ch_round_ac,
	_h_enc_vp8_seg1Y1_dequant_dc,
	_h_enc_vp8_seg1Y1_dequant_ac,
	_h_enc_vp8_seg1Y2_dequant_dc,
	_h_enc_vp8_seg1Y2_dequant_ac,
	_h_enc_vp8_seg1_ch_dequant_dc,
	_h_enc_vp8_seg1_ch_dequant_ac,
	_h_enc_vp8_seg1_filter_level,
	_h_enc_vp8_seg2_y1_quant_dc,
	_h_enc_vp8_seg2Y1_zbin_dc,
	_h_enc_vp8_seg2Y1_round_dc,
	_h_enc_vp8_seg2Y1_quant_ac,
	_h_enc_vp8_seg2Y1_zbin_ac,
	_h_enc_vp8_seg2Y1_round_ac,
	_h_enc_vp8_seg2Y2_quant_dc,
	_h_enc_vp8_seg2Y2_zbin_dc,
	_h_enc_vp8_seg2Y2_round_dc,
	_h_enc_vp8_seg2Y2_quant_ac,
	_h_enc_vp8_seg2Y2_zbin_ac,
	_h_enc_vp8_seg2Y2_round_ac,
	_h_enc_vp8_seg2_ch_quant_dc,
	_h_enc_vp8_seg2_ch_zbin_dc,
	_h_enc_vp8_seg2_ch_round_dc,
	_h_enc_vp8_seg2_ch_quant_ac,
	_h_enc_vp8_seg2_ch_zbin_ac,
	_h_enc_vp8_seg2_ch_round_ac,
	_h_enc_vp8_seg2Y1_dequant_dc,
	_h_enc_vp8_seg2Y1_dequant_ac,
	_h_enc_vp8_seg2Y2_dequant_dc,
	_h_enc_vp8_seg2Y2_dequant_ac,
	_h_enc_vp8_seg2_ch_dequant_dc,
	_h_enc_vp8_seg2_ch_dequant_ac,
	_h_enc_vp8_seg2_filter_level,
	_h_enc_vp8_seg3Y1_quant_dc,
	_h_enc_vp8_seg3Y1_zbin_dc,
	_h_enc_vp8_seg3Y1_round_dc,
	_h_enc_vp8_seg3Y1_quant_ac,
	_h_enc_vp8_seg3Y1_zbin_ac,
	_h_enc_vp8_seg3Y1_round_ac,
	_h_enc_vp8_seg3Y2_quant_dc,
	_h_enc_vp8_seg3Y2_zbin_dc,
	_h_enc_vp8_seg3Y2_round_dc,
	_h_enc_vp8_seg3Y2_quant_ac,
	_h_enc_vp8_seg3Y2_zbin_ac,
	_h_enc_vp8_seg3Y2_round_ac,
	_h_enc_vp8_seg3_ch_quant_dc,
	_h_enc_vp8_seg3_ch_zbin_dc,
	_h_enc_vp8_seg3_ch_round_dc,
	_h_enc_vp8_seg3_ch_quant_ac,
	_h_enc_vp8_seg3_ch_zbin_ac,
	_h_enc_vp8_seg3_ch_round_ac,
	_h_enc_vp8_seg3Y1_dequant_dc,
	_h_enc_vp8_seg3Y1_dequant_ac,
	_h_enc_vp8_seg3Y2_dequant_dc,
	_h_enc_vp8_seg3Y2_dequant_ac,
	_h_enc_vp8_seg3_ch_dequant_dc,
	_h_enc_vp8_seg3_ch_dequant_ac,
	_h_enc_vp8_seg3_filter_level,

	_h_enc_dmv_penalty1,
	_h_enc_dmv_penalty2,
	_h_enc_dmv_penalty3,
	_h_enc_dmv_penalty4,
	_h_enc_dmv_penalty5,
	_h_enc_dmv_penalty6,
	_h_enc_dmv_penalty7,
	_h_enc_dmv_penalty8,
	_h_enc_dmv_penalty9,
	_h_enc_dmv_penalty10,
	_h_enc_dmv_penalty11,
	_h_enc_dmv_penalty12,
	_h_enc_dmv_penalty13,
	_h_enc_dmv_penalty14,
	_h_enc_dmv_penalty15,
	_h_enc_dmv_penalty16,
	_h_enc_dmv_penalty17,
	_h_enc_dmv_penalty18,
	_h_enc_dmv_penalty19,
	_h_enc_dmv_penalty20,
	_h_enc_dmv_penalty21,
	_h_enc_dmv_penalty22,
	_h_enc_dmv_penalty23,
	_h_enc_dmv_penalty24,
	_h_enc_dmv_penalty25,
	_h_enc_dmv_penalty26,
	_h_enc_dmv_penalty27,
	_h_enc_dmv_penalty28,
	_h_enc_dmv_penalty29,
	_h_enc_dmv_penalty30,
	_h_enc_dmv_penalty31,
	_h_enc_dmv_penalty32,

	_h_enc_dmv_qpel_penalty1,
	_h_enc_dmv_qpel_penalty2,
	_h_enc_dmv_qpel_penalty3,
	_h_enc_dmv_qpel_penalty4,
	_h_enc_dmv_qpel_penalty5,
	_h_enc_dmv_qpel_penalty6,
	_h_enc_dmv_qpel_penalty7,
	_h_enc_dmv_qpel_penalty8,
	_h_enc_dmv_qpel_penalty9,
	_h_enc_dmv_qpel_penalty10,
	_h_enc_dmv_qpel_penalty11,
	_h_enc_dmv_qpel_penalty12,
	_h_enc_dmv_qpel_penalty13,
	_h_enc_dmv_qpel_penalty14,
	_h_enc_dmv_qpel_penalty15,
	_h_enc_dmv_qpel_penalty16,
	_h_enc_dmv_qpel_penalty17,
	_h_enc_dmv_qpel_penalty18,
	_h_enc_dmv_qpel_penalty19,
	_h_enc_dmv_qpel_penalty20,
	_h_enc_dmv_qpel_penalty21,
	_h_enc_dmv_qpel_penalty22,
	_h_enc_dmv_qpel_penalty23,
	_h_enc_dmv_qpel_penalty24,
	_h_enc_dmv_qpel_penalty25,
	_h_enc_dmv_qpel_penalty26,
	_h_enc_dmv_qpel_penalty27,
	_h_enc_dmv_qpel_penalty28,
	_h_enc_dmv_qpel_penalty29,
	_h_enc_dmv_qpel_penalty30,
	_h_enc_dmv_qpel_penalty31,
	_h_enc_dmv_qpel_penalty32,

	_h_enc_vp8_cost_inter,
	_h_enc_vp8_dmv_cost_const,
	_h_enc_vp8_cost_golden_ref,

	/* VP8 loop filter deltas */
	_h_enc_vp8_lf_ref_delta0,
	_h_enc_vp8_lf_ref_delta1,
	_h_enc_vp8_lf_ref_delta2,
	_h_enc_vp8_lf_ref_delta3,
	_h_enc_vp8_lf_mode_delta0,
	_h_enc_vp8_lf_mode_delta1,
	_h_enc_vp8_lf_mode_delta2,
	_h_enc_vp8_lf_mode_delta3,

	_h_enc_register_amount
};

/* HW _register field descriptions */
struct reg_field_s {
	s32 name;	/* register name and index  */
	s32 base;	/* register base address  */
	u32 mask;	/* bitmask for this field */
	s32 lsb;	/* LSB for this field [31..0] */
	s32 trace;	/* enable/disable writing in swreg_params.trc */
	char *description;/* field description */
};

#endif
