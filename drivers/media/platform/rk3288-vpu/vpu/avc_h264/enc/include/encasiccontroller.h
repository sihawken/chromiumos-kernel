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
--  Description : ASIC low level controller
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/
#ifndef __ENC_ASIC_CONTROLLER_H__
#define __ENC_ASIC_CONTROLLER_H__

#include "../../dec/include/basetype.h"
#include "enccfg.h"
#include "ewl.h"

/* HW status register bits */
#define ASIC_STATUS_ALL			0x1FD

#define ASIC_STATUS_IRQ_INTERVAL	0x100
#define ASIC_STATUS_TEST_IRQ2		0x080
#define ASIC_STATUS_TEST_IRQ1		0x040
#define ASIC_STATUS_BUFF_FULL		0x020
#define ASIC_STATUS_HW_RESET		0x010
#define ASIC_STATUS_ERROR		0x008
#define ASIC_STATUS_FRAME_READY		0x004

#define ASIC_IRQ_LINE			0x001

#define ASIC_STATUS_ENABLE		0x001

#define ASIC_H264_BYTE_STREAM		0x00
#define ASIC_H264_NAL_UNIT		0x01

#define ASIC_INPUT_YUV420PLANAR		0x00
#define ASIC_INPUT_YUV420SEMIPLANAR	0x01
#define ASIC_INPUT_YUYV422INTERLEAVED	0x02
#define ASIC_INPUT_UYVY422INTERLEAVED	0x03
#define ASIC_INPUT_RGB565		0x04
#define ASIC_INPUT_RGB555		0x05
#define ASIC_INPUT_RGB444		0x06
#define ASIC_INPUT_RGB888		0x07
#define ASIC_INPUT_RGB101010		0x08

enum buffer_state_e {
	IDLE = 0,		/* _initial state, both HW and SW disabled */
	HWON_SWOFF,		/* HW processing, SW waiting for HW */
	HWON_SWON,		/* _both HW and SW processing */
	HWOFF_SWON,		/* HW is paused or disabled, SW is processing*/
	DONE
};

enum asic_coding_type_e {
	ASIC_MPEG4 = 0,
	ASIC_H263 = 1,
	ASIC_JPEG = 2,
	ASIC_H264 = 3
};

enum asic_mb_type_e {
	ASIC_P_16x16 = 0,
	ASIC_P_16x8 = 1,
	ASIC_P_8x16 = 2,
	ASIC_P_8x8 = 3,
	ASIC_I_4x4 = 4,
	ASIC_I_16x16 = 5
};

enum asic_frame_coding_type_e {
	ASIC_INTER = 0,
	ASIC_INTRA = 1
};

#define ASIC_PENALTY_TABLE_SIZE			128
#define ASIC_PENALTY_UNDEFINED			0

struct reg_values_s {
	u32 irq_disable;
	u32 irq_interval;
	u32 mbs_in_col;
	u32 mbs_in_row;
	u32 qp;
	u32 qp_min;
	u32 qp_max;
	u32 constrained_intra_prediction;
	u32 rounding_ctrl;
	u32 frame_coding_type;
	u32 coding_type;
	u32 pixels_on_row;
	u32 x_fill;
	u32 y_fill;
	u32 pps_id;
	u32 idr_pic_id;
	u32 frame_num;
	u32 pic_init_qp;
	s32 slice_alpha_offset;
	s32 slice_beta_offset;
	u32 filter_disable;
	u32 transform8x8_mode;
	u32 enable_cabac;
	u32 cabac_init_idc;
	s32 chroma_qp_index_offset;
	u32 slice_size_mb_rows;
	u32 input_image_format;
	u32 input_image_rotation;
	u32 output_strm_base;
	u32 output_strm_size;
	u32 first_free_bit;
	u32 strm_start_msb;
	u32 strm_start_lsb;
	u32 rlc_base;
	u32 rlc_limit_space;
	u32 socket;
	u32 vpuid;

	union {
		u32 nal;
		u32 vp;
		u32 gob;
	} size_tbl_base;
	u32 internal_image_lum_base_w;
	u32 internal_image_chr_base_w;
	u32 internal_image_lum_base_r;
	u32 internal_image_chr_base_r;
	u32 input_lum_base;
	u32 input_cb_base;
	u32 input_cr_base;
	u32 cp_distance_mbs;
	u32 *cp_target_results;
	const u32 *cp_target;
	const s32 *target_error;
	const s32 *delta_qp;
	u32 rlc_count;
	u32 qp_sum;
	u32 h264_strm_mode;	/* 0 - byte stream, 1 - NAL units */
	u32 size_tbl_present;
	u32 gob_header_mask;
	u32 gob_frame_id;
	u8 quant_table[8 * 8 * 2];
	u32 jpeg_mode;
	u32 jpeg_slice_enable;
	u32 jpeg_restart_interval;
	u32 jpeg_restart_marker;
	u32 reg_mirror[164];
	u32 input_luma_base_offset;
	u32 input_chroma_base_offset;
	u32 h264_inter4x4_disabled;
	u32 disable_quarter_pixel_mv;
	u32 vs_next_luma_base;
	u32 vs_mode;
	u32 vp_size;
	u32 vp_mb_bits;
	u32 hec;
	u32 modulo_time_base;
	u32 intra_dc_vlc_thr;
	u32 vop_fcode;
	u32 time_inc;
	u32 time_inc_bits;
	u32 asic_cfg_reg;
	u32 asic_hw_id;
	u32 intra16_favor;
	u32 inter_favor;
	u32 skip_penalty;
	s32 mad_qp_delta;
	u32 mad_threshold;
	u32 mad_count;
	u32 rice_enable;
	u32 rice_read_base;
	u32 rice_write_base;
	u32 cabac_ctx_base;
	u32 color_conversion_coeff_a;
	u32 color_conversion_coeff_b;
	u32 color_conversion_coeff_c;
	u32 color_conversion_coeff_e;
	u32 color_conversion_coeff_f;
	u32 r_mask_msb;
	u32 g_mask_msb;
	u32 b_mask_msb;

	u8 dmv_penalty[ASIC_PENALTY_TABLE_SIZE];
	u8 dmv_qpel_penalty[ASIC_PENALTY_TABLE_SIZE];
	u32 split_mv_mode;
	u32 diff_mv_penalty[3];
	u32 split_penalty[4];
	u32 zero_mv_favor_div2;

	u32 intra_area_top;
	u32 intra_area_left;
	u32 intra_area_bottom;
	u32 intra_area_right;
	u32 roi1_top;
	u32 roi1_left;
	u32 roi1_bottom;
	u32 roi1_right;
	u32 roi2_top;
	u32 roi2_left;
	u32 roi2_bottom;
	u32 roi2_right;
#ifdef ASIC_WAVE_TRACE_TRIGGER
	u32 vop_count;
#endif
};

struct asic_data_s {
	const void *ewl;
	struct reg_values_s regs;
	struct vpumem_linear internal_image_luma[2];
	struct vpumem_linear internal_image_chroma[2];
	struct vpumem_linear cabac_ctx;
	struct vpumem_linear rice_read;
	struct vpumem_linear rice_write;
	u32 size_tbl_size;
	union {
		struct vpumem_linear nal;
		struct vpumem_linear vp;
		struct vpumem_linear gob;
	} size_tbl;
};

/*----------------------------------------------------------------------------
    4. _function prototypes
-----------------------------------------------------------------------------*/
s32 _enc_asic_controller_init(struct asic_data_s *asic);

s32 _enc_asic_mem_alloc_V2(struct asic_data_s *asic, u32 width, u32 height,
			   u32 encoding_type);
void _enc_asic_mem_free_V2(struct asic_data_s *asic);

/* _functions for controlling ASIC */
void _enc_asic_set_quant_table(struct asic_data_s *asic,
			       const u8 *lum_table, const u8 *ch_table);

void _enc_asic_get_registers(const void *ewl, struct reg_values_s *val);
void _enc_asic_get_registers_new(const void *ewl, struct reg_values_s *val);

u32 _enc_asic_get_status(struct reg_values_s *val);

u32 _enc_asic_get_id(const void *ewl);

void _enc_asic_frame_start(const void *ewl, struct reg_values_s *val);

void _enc_asic_stop(const void *ewl);

void _enc_asic_recycle_internal_image(struct reg_values_s *val);

s32 _enc_asic_check_status_V2(struct asic_data_s *asic);

void _h264enc_flush_regs(struct reg_values_s *val);

#ifdef MPEG4_HW_RLC_MODE_ENABLED

s32 _enc_asic_mem_alloc(struct asic_data_s *asic, u32 width, u32 height,
			u32 rlc_buf_size);
void _enc_asic_mem_free(struct asic_data_s *asic);

/* _functions for parsing data from ASIC output tables */
enum asic_mb_type_e _enc_asic_mb_type(const u32 *control);
s32 _enc_asic_qp(const u32 *control);
void _enc_asic_mv(const u32 *control, i8 mv[4], s32 xy);
void _enc_asic_dc(s32 *mb_dc, const u32 *control);
s32 _enc_asic_rlc_count(const u32 *mb_rlc[6], s32 mb_rlc_count[6],
			const u32 *rlc_data, const u32 *control);

void _enc_asic_frame_continue(const void *ewl, struct reg_values_s *val);

s32 _enc_asic_check_status(struct asic_data_s *asic);
s32 _exp_golomb_signed(s32 val);

#endif				/* MPEG4_HW_RLC_MODE_ENABLED */

#endif
