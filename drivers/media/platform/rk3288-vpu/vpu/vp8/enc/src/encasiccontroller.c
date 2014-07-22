/*-----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2013 ROCKCHIP PRODUCTS OY                 --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 The entire notice above must be reproduced                --
--                  on all copies and should not be removed.                 --
--                                                                           --
------------------------------------------------------------------------------
--
--  Description : ASIC low level controller
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    Include headers
-----------------------------------------------------------------------------*/

#include "../include/enccommon.h"
#include "../include/encasiccontroller.h"
#include "../include/encpreprocess.h"
#include "../include/ewl.h"
#include "../include/encswhwregisters.h"

/*----------------------------------------------------------------------------
    External compiler flags
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    Module defines
-----------------------------------------------------------------------------*/

/* _mask fields */
#define mask_2b		((u32)0x00000003)
#define mask_3b		((u32)0x00000007)
#define mask_4b		((u32)0x0000000F)
#define mask_5b		((u32)0x0000001F)
#define mask_6b		((u32)0x0000003F)
#define mask_7b		((u32)0x0000007F)
#define mask_11b	((u32)0x000007FF)
#define mask_14b	((u32)0x00003FFF)
#define mask_16b	((u32)0x0000FFFF)

#define HSWREG(n)	((n)*4)

#define SET_REG_VALUE	vp8_enc_asic_set_reg_value

/* JPEG QUANT table order */
static const u32 qp_reorder_table[64] = {
	0, 8, 16, 24, 1, 9, 17, 25, 32, 40, 48, 56, 33, 41, 49, 57,
	2, 10, 18, 26, 3, 11, 19, 27, 34, 42, 50, 58, 35, 43, 51, 59,
	4, 12, 20, 28, 5, 13, 21, 29, 36, 44, 52, 60, 37, 45, 53, 61,
	6, 14, 22, 30, 7, 15, 23, 31, 38, 46, 54, 62, 39, 47, 55, 63
};

/* NOTE: don't use ',' in descriptions, because it is used as
   separator in csv parsing. */
static const struct reg_field_s asic_register_desc[] = {
/* HW ID register, read-only */
	{_h_enc_product_id, 0x000, 0xffff0000, 16, 0, "_product ID"},
	{_h_enc_product_major, 0x000, 0x0000f000, 12, 0, "major number"},
	{_h_enc_product_minor, 0x000, 0x00000ff0, 4, 0, "minor number"},
	{_h_enc_product_build, 0x000, 0x0000000f, 0, 0,
	 "_build number defined in synthesis."},
/* encoder interrupt register */
	{_h_enc_irq_slice_ready, 0x004, 0x00000100, 8, 0,
	 "IRQ slice ready status bit."},
	{_h_enc_irq_timeout, 0x004, 0x00000040, 6, 0,
	 "IRQ HW timeout status bit."},
	{_h_enc_irq_buffer, 0x004, 0x00000020, 5, 1,
	 "IRQ buffer full status bit. buffer_full_interrupt"},
	{_h_enc_irq_reset, 0x004, 0x00000010, 4, 0,
		"IRQ SW reset status bit."},
	{_h_enc_irq_bus_error, 0x004, 0x00000008, 3, 0,
	 "IRQ bus error status bit."},
	{_h_enc_irq_frame_ready, 0x004, 0x00000004, 2, 0,
	 "IRQ frame ready status bit. encoder has finished a frame."},
	{_h_enc_irq_disable, 0x004, 0x00000002, 1, 0,
	 "IRQ disable. _no interrupts from HW. SW must use polling."},
	{_h_enc_irq, 0x004, 0x00000001, 0, 0,
	 "HIN_tenc _interrupt from HW. SW resets at IRQ handler."},
/* encoder configuration register */
	{_h_enc_axi_write_id, 0x008, 0xff000000, 24, 0, "AXI write ID"},
	{_h_enc_axi_read_id, 0x008, 0x00ff0000, 16, 0, "AXI read ID"},
	{_h_enc_output_swap16, 0x008, 0x00008000, 15, 0,
	 "enable output swap 16-bits"},
	{_h_enc_input_swap16, 0x008, 0x00004000, 14, 0,
	 "enable input swap 16-bits"},
	{_h_enc_burst_length, 0x008, 0x00003f00, 8, 0,
	 "burst length.0=incremental. 4=maxBURST4.8=maxBURST8. 16=maxBURST16"},
	{_h_enc_burst_disable, 0x008, 0x00000080, 7, 0,
	 "disable burst mode for AXI"},
	{_h_enc_burst_incr, 0x008, 0x00000040, 6, 0,
	 "burst incremental. 1=INCR burst allowed. 0=use SINGLE burst"},
	{_h_enc_data_discard, 0x008, 0x00000020, 5, 0,
	 "enable burst data discard. 2 or 3 long reads are using BURST4"},
	{_h_enc_clock_gating, 0x008, 0x00000010, 4, 0, "_enable clock gating"},
	{_h_enc_output_swap32, 0x008, 0x00000008, 3, 0,
	 "enable output swap 32-bits"},
	{_h_enc_input_swap32, 0x008, 0x00000004, 2, 0,
	 "enable input swap 32-bits"},
	{_h_enc_output_swap8, 0x008, 0x00000002, 1, 0,
	 "enable output swap 8-bits"},
	{_h_enc_input_swap8, 0x008, 0x00000001, 0, 0,
	 "enable input swap 8-bits"},
	{_h_enc_test_counter, 0x00c, 0xf0000000, 28, 0, "_test counter"},
	{_h_enc_test_length, 0x00c, 0x001ffff8, 3, 0,
	 "test data length for memory test"},
	{_h_enc_test_mem, 0x00c, 0x00000004, 2, 0,
	 "enable memory coherency test. reads BaseStream. writes BaseControl"},
	{_h_enc_test_reg, 0x00c, 0x00000002, 1, 0,
	 "enable register coherency test. _increments test counter"},
	{_h_enc_test_irq, 0x00c, 0x00000001, 0, 0,
	 "enable IRQ test. HW gives interrupt"},
/* _external memory base addresses for encoder input/output */
	{_h_enc_base_stream, 0x014, 0xffffffff, 0, 0,
	 "base address for output stream data"},
	{_h_enc_base_control, 0x018, 0xffffffff, 0, 0,
	 "base address for output control data"},
	{_h_enc_base_ref_lum, 0x01c, 0xffffffff, 0, 0,
	 "base address for reference luma"},
	{_h_enc_base_ref_chr, 0x020, 0xffffffff, 0, 0,
	 "base address for reference chroma"},
	{_h_enc_base_rec_lum, 0x024, 0xffffffff, 0, 0,
	 "base address for reconstructed luma"},
	{_h_enc_base_rec_chr, 0x028, 0xffffffff, 0, 0,
	 "base address for reconstructed chroma"},
	{_h_enc_base_in_lum, 0x02c, 0xffffffff, 0, 0,
	 "base address for input picture luma"},
	{_h_enc_base_in_cb, 0x030, 0xffffffff, 0, 0,
	 "base address for input picture cb"},
	{_h_enc_base_in_cr, 0x034, 0xffffffff, 0, 0,
	 "base address for input picture cr"},
	{_h_enc_int_timeout, 0x038, 0x80000000, 31, 0,
	 "enable interrupt for timeout"},
	{_h_enc_mv_write, 0x038, 0x40000000, 30, 1,
	 "enable writing MV and SAD of each MB to _base_mv_write"},
	{_h_enc_nal_size_write, 0x038, 0x20000000, 29, 1,
	 "enable writing size of each NAL unit to baseCtrl, NALSizeWriteOut"},
	{_h_enc_int_slice_ready, 0x038, 0x10000000, 28, 0,
	 "enable interrupt for slice ready"},
	{_h_enc_width, 0x038, 0x0ff80000, 19, 1,
	 "encoded width. lum_width (mb) H264:[9..255] JPEG:[6..511]"},
	{_h_enc_height, 0x038, 0x0007fc00, 10, 1,
	 "encoded height.lum_height (mb) H264:[6..255] JPEG:[2..511]"},
	{_h_enc_rec_write_disable, 0x038, 0x00000040, 6, 1,
	 "disable writing of reconstructed image. rec_write_disable"},
	{_h_enc_picture_type, 0x038, 0x00000018, 3, 1,
	 "encoded pictype.frmtype.0=INTER.1=INTRA."
	 "2=MVC-INTER.3=MVC-INTER(ref mod)"},
	{_h_enc_encoding_mode, 0x038, 0x00000006, 1, 1,
	 "encoding mode. stream_type. 1=VP8. 2=JPEG. 3=H264"},
	{_h_enc_enable, 0x038, 0x00000001, 0, 0, "_encoder enable"},
	{_h_enc_chr_offset, 0x03c, 0xe0000000, 29, 0,
	 "input chrominance offset (bytes) [0..7]"},
	{_h_enc_lum_offset, 0x03c, 0x1c000000, 26, 0,
	 "input luminance offset (bytes) [0..7]"},
	{_h_enc_row_length, 0x03c, 0x03fff000, 12, 1,
	 "input luminance row length. lum_width_src (bytes) [96..8192]"},
	{_h_enc_x_fill, 0x03c, 0x00000c00, 10, 0,
	 "overfill pixels on right edge of image div4 [0..3]"},
	{_h_enc_y_fill, 0x03c, 0x000003c0, 6, 1,
	 "overfill pixels on bottom edge of image. Y_fill. [0..15]"},
	{_h_enc_input_format, 0x03c, 0x0000003c, 2, 1,
	 "input image format. input_format.YUV420P/YUV420SP/YUYV422"
	 "/UYVY422/RGB565/RGB555/RGB444/RGB888/RGB101010"},
	{_h_enc_input_rot, 0x03c, 0x00000003, 0, 1,
	 "input image rotation. 0=disabled."
	 "1=90 degrees right. 2=90 degrees left"},

/* VP8 / H.264 mixed definitions */
	{_h_enc_base_ref_lum2, 0x040, 0xffffffff, 0, 0,
	 "_base address for second reference luma"},
	{_h_enc_base_ref_chr2, 0x044, 0xffffffff, 0, 0,
	 "_base address for second reference chroma"},
	{_h_enc_pic_init_qp, 0x040, 0xfc000000, 26, 0,
	 "H.264 _pic init qp in PPS [0..51]"},
	{_h_enc_slice_alpha, 0x040, 0x03c00000, 22, 0,
	 "H.264 _slice filter alpha c0 offset div2 [-6..6]"},
	{_h_enc_slice_beta, 0x040, 0x003c0000, 18, 0,
	 "H.264 _slice filter beta offset div2 [-6..6]"},
	{_h_enc_chroma_qp, 0x040, 0x0003e000, 13, 0,
	 "H.264 _chroma qp index offset [-12..12]"},
	{_h_enc_idr_pic_id, 0x040, 0x0000001e, 1, 0,
	 "H.264 IDR picture ID"},
	{_h_enc_constr_ip, 0x040, 0x00000001, 0, 1,
	 "H.264 _constrained intra prediction enable. const_intra_pred"},
	{_h_enc_pps_id, 0x044, 0xff000000, 24, 0,
	 "H.264 pic_parameter_set_id"},
	{_h_enc_ip_prev_mode_favor, 0x044, 0x00ff0000, 16, 0,
	 "H.264 _intra prediction previous 4x4 mode favor"},
	{_h_enc_frame_num, 0x044, 0x0000ffff, 0, 0, "H.264 _frame num"},

	{_h_enc_deblocking, 0x048, 0xc0000000, 30, 0,
	 "_deblocking filter mode. 0=enabled. 1=disabled (vp8=simple)."
	 " 2=disabled on slice borders"},
	{_h_enc_slice_size, 0x048, 0x3f800000, 23, 1,
	 "H.264 _slice size. mb_row_per_slice (mb rows) [0..127]"
	 " 0=one slice per picture"},
	{_h_enc_disable_qpmv, 0x048, 0x00400000, 22, 1,
	 "H.264 _disable quarter pixel M_vs. disable_quarter_pixel_mv"},
	{_h_enc_transform8x8, 0x048, 0x00200000, 21, 1,
	 "H.264 _transform 8x8 enable. high profile H.264.transform8x8_mode"},
	{_h_enc_cabac_init_idc, 0x048, 0x00180000, 19, 0,
	 "H.264 CABAC initial IDC. [0..2]"},
	{_h_enc_cabac_enable, 0x048, 0x00040000, 18, 1,
	 "H.264 CABAC / VP8 boolenc enable. entropy_coding_mode."
	 " 0=CAVLC (_baseline _profile H.264). 1=CABAC (main profile H.264)"},
	{_h_enc_inter4_restrict, 0x048, 0x00020000, 17, 1,
	 "H.264 _inter 4x4 mode restriction. restricted4x4_mode"},
	{_h_enc_stream_mode, 0x048, 0x00010000, 16, 1,
	 "H.264 _stream mode. byte_stream. 0=NAL unit stream. 1=_byte stream"},
	{_h_enc_ip_intra16_favor, 0x048, 0x0000ffff, 0, 0,
	 "_intra prediction intra 16x16 mode favor"},
	{_h_enc_split_mv, 0x04c, 0x40000000, 30, 1,
	 "_enable using more than 1 MV per macroblock."},
	{_h_enc_dmv_penalty1p, 0x04c, 0x000003ff, 0, 1,
	 "_differential MV penalty for 1p ME. DMV_penalty1p"},
	{_h_enc_dmv_penalty4p, 0x04c, 0x000ffc00, 10, 1,
	 "_differential MV penalty for 4p ME. DMV_penalty4p"},
	{_h_enc_dmv_penalty_qp, 0x04c, 0x3ff00000, 20, 1,
	 "_differential MV penalty for 1/4p ME. DMV_penalty_qp"},

/* _mixed definitions JPEG / video */
	{_h_enc_jpeg_mode, 0x050, 0x02000000, 25, 0,
	 "JPEG mode. 0=4:2:0 (4lum+2chr blocks/MCU)."
	 " 1=4:2:2 (2lum+2chr blocks/MCU)"},
	{_h_enc_jpeg_slice, 0x050, 0x01000000, 24, 0,
	 "JPEG slice enable. 0=picture ends with EOI."
	 " 1=slice ends with RST"},
	{_h_enc_jpeg_rst_int, 0x050, 0x00ff0000, 16, 0,
	 "JPEG restart marker interval when slices are"
	 " disabled (mb rows) [0..255]"},
	{_h_enc_jpeg_rst, 0x050, 0x0000ffff, 0, 0,
	 "JPEG restart marker for first RST. incremented by HW for next RST"},
	{_h_enc_split_penalty16x8, 0x050, 0x3ff00000, 20, 0,
	 "_penalty for using 16x8 or 8x16 MV."},
	{_h_enc_split_penalty8x8, 0x050, 0x000ffc00, 10, 0,
	 "_penalty for using 8x8 MV."},
	{_h_enc_split_penalty8x4, 0x050, 0x000003ff, 0, 0,
	 "_penalty for using 8x4 or 4x8 MV."},

	{_h_enc_skip_penalty, 0x054, 0xff000000, 24, 0,
	 "H.264 SKIP macroblock mode / VP8 zero/nearest/near mode penalty"},
	{_h_enc_num_slices_ready, 0x054, 0x00ff0000, 16, 0,
	 "H.264 amount of completed slices."},
	{_h_enc_inter_favor, 0x054, 0x0000ffff, 0, 0,
	 "_inter MB mode favor in intra/inter selection"},
	{_h_enc_strm_hdr_rem1, 0x058, 0xffffffff, 0, 0,
	 "_stream header remainder bits MSB (MSB aligned)"},
	{_h_enc_strm_hdr_rem2, 0x05c, 0xffffffff, 0, 0,
	 "_stream header remainder bits LSB (MSB aligned)"},
	{_h_enc_strm_buf_limit, 0x060, 0xffffffff, 0, 1,
	 "stream buffer limit (64bit addresses) / output stream size (bits)."
	 "HW_stream_data_count. if limit is reached buffer full IRQ is given"},
	{_h_enc_mad_qp_delta, 0x064, 0xf0000000, 28, 1,
	 "MAD based QP adjustment. mad_qp_change [-8..7]"},
	{_h_enc_mad_threshold, 0x064, 0x0fc00000, 22, 0,
	 "MAD threshold div256"},
	{_h_enc_qp_sum, 0x064, 0x001fffff, 0, 0, "QP _sum div2 output"},

/* H.264 _rate control registers */
	{_h_enc_qp, 0x06c, 0xfc000000, 26, 1,
	 "H.264 _initial QP. qp_lum [0..51]"},
	{_h_enc_max_qp, 0x06c, 0x03f00000, 20, 1,
	 "H.264 _maximum QP. qp_max [0..51]"},
	{_h_enc_min_qp, 0x06c, 0x000fc000, 14, 1,
	 "H.264 _minimum QP. qp_min [0..51]"},
	{_h_enc_cp_dist, 0x06c, 0x00001fff, 0, 0,
	 "H.264 _checkpoint distance (mb) 0=disabled [0..8191]"},
	{_h_enc_cp1_word_target, 0x070, 0xffff0000, 16, 0,
	 "H.264 _checkpoint 1 word target/usage div32 [0..65535]"},
	{_h_enc_cp2_word_target, 0x070, 0x0000ffff, 0, 0,
	 "H.264 _checkpoint 2 word target/usage div32 [0..65535]"},
	{_h_enc_cp3_word_target, 0x074, 0xffff0000, 16, 0,
	 "H.264 _checkpoint 3 word target/usage div32 [0..65535]"},
	{_h_enc_cp4_word_target, 0x074, 0x0000ffff, 0, 0,
	 "H.264 _checkpoint 4 word target/usage div32 [0..65535]"},
	{_h_enc_cp5_word_target, 0x078, 0xffff0000, 16, 0,
	 "H.264 _checkpoint 5 word target/usage div32 [0..65535]"},
	{_h_enc_cp6_word_target, 0x078, 0x0000ffff, 0, 0,
	 "H.264 _checkpoint 6 word target/usage div32 [0..65535]"},
	{_h_enc_cp7_word_target, 0x07c, 0xffff0000, 16, 0,
	 "H.264 _checkpoint 7 word target/usage div32 [0..65535]"},
	{_h_enc_cp8_word_target, 0x07c, 0x0000ffff, 0, 0,
	 "H.264 _checkpoint 8 word target/usage div32 [0..65535]"},
	{_h_enc_cp9_word_target, 0x080, 0xffff0000, 16, 0,
	 "H.264 _checkpoint 9 word target/usage div32 [0..65535]"},
	{_h_enc_cp10_word_target, 0x080, 0x0000ffff, 0, 0,
	 "H.264 _checkpoint 10 word target/usage div32 [0..65535]"},
	{_h_enc_cp_word_error1, 0x084, 0xffff0000, 16, 0,
	 "H.264 _checkpoint word error 1 div4 [-32768..32767]"},
	{_h_enc_cp_word_error2, 0x084, 0x0000ffff, 0, 0,
	 "H.264 _checkpoint word error 2 div4 [-32768..32767]"},
	{_h_enc_cp_word_error3, 0x088, 0xffff0000, 16, 0,
	 "H.264 _checkpoint word error 3 div4 [-32768..32767]"},
	{_h_enc_cp_word_error4, 0x088, 0x0000ffff, 0, 0,
	 "H.264 _checkpoint word error 4 div4 [-32768..32767]"},
	{_h_enc_cp_word_error5, 0x08c, 0xffff0000, 16, 0,
	 "H.264 _checkpoint word error 5 div4 [-32768..32767]"},
	{_h_enc_cp_word_error6, 0x08c, 0x0000ffff, 0, 0,
	 "H.264 _checkpoint word error 6 div4 [-32768..32767]"},
	{_h_enc_cp_delta_qp1, 0x090, 0x0f000000, 24, 0,
	 "H.264 _checkpoint delta QP 1 [-8..7]"},
	{_h_enc_cp_delta_qp2, 0x090, 0x00f00000, 20, 0,
	 "H.264 _checkpoint delta QP 2 [-8..7]"},
	{_h_enc_cp_delta_qp3, 0x090, 0x000f0000, 16, 0,
	 "H.264 _checkpoint delta QP 3 [-8..7]"},
	{_h_enc_cp_delta_qp4, 0x090, 0x0000f000, 12, 0,
	 "H.264 _checkpoint delta QP 4 [-8..7]"},
	{_h_enc_cp_delta_qp5, 0x090, 0x00000f00, 8, 0,
	 "H.264 _checkpoint delta QP 5 [-8..7]"},
	{_h_enc_cp_delta_qp6, 0x090, 0x000000f0, 4, 0,
	 "H.264 _checkpoint delta QP 6 [-8..7]"},
	{_h_enc_cp_delta_qp7, 0x090, 0x0000000f, 0, 0,
	 "H.264 _checkpoint delta QP 7 [-8..7]"},
/* VP8 _rate control registers, regs 0x6C - 0x90 redefined for VP8 */
	{_h_enc_vp8_y1_quant_dc, 0x06C, 0x00003fff, 0, 1,
	 "VP8 qpY1_quant_dc 14b"},
	{_h_enc_vp8_y1_zbin_dc, 0x06C, 0x007fc000, 14, 1,
	 "VP8 qpY1_zbin_dc 9b"},
	{_h_enc_vp8_y1_round_dc, 0x06C, 0x7f800000, 23, 1,
	 "VP8 qpY1_round_dc 8b"},
	{_h_enc_vp8_y1_quant_ac, 0x070, 0x00003fff, 0, 1,
	 "VP8 qpY1_quant_ac 14b"},
	{_h_enc_vp8_y1_zbin_ac, 0x070, 0x007fc000, 14, 1,
	 "VP8 qpY1_zbin_ac 9b"},
	{_h_enc_vp8_y1_round_ac, 0x070, 0x7f800000, 23, 1,
	 "VP8 qpY1_round_ac 8b"},
	{_h_enc_vp8_y2_quant_dc, 0x074, 0x00003fff, 0, 1,
	 "VP8 qpY2_quant_dc 14b"},
	{_h_enc_vp8_y2_zbin_dc, 0x074, 0x007fc000, 14, 1,
	 "VP8 qpY2_zbin_dc 9b"},
	{_h_enc_vp8_y2_round_dc, 0x074, 0x7f800000, 23, 1,
	 "VP8 qpY2_round_dc 8b"},
	{_h_enc_vp8_y2_quant_ac, 0x078, 0x00003fff, 0, 1,
	 "VP8 qpY2_quant_ac 14b"},
	{_h_enc_vp8_y2_zbin_ac, 0x078, 0x007fc000, 14, 1,
	 "VP8 qpY2_zbin_ac 9b"},
	{_h_enc_vp8_y2_round_ac, 0x078, 0x7f800000, 23, 1,
	 "VP8 qpY2_round_ac 8b"},
	{_h_enc_vp8_ch_quant_dc, 0x07C, 0x00003fff, 0, 1,
	 "VP8 qp_ch_quant_dc 14b"},
	{_h_enc_vp8_ch_zbin_dc, 0x07C, 0x007fc000, 14, 1,
	 "VP8 qp_ch_zbin_dc 9b"},
	{_h_enc_vp8_ch_round_dc, 0x07C, 0x7f800000, 23, 1,
	 "VP8 qp_ch_round_dc 8b"},
	{_h_enc_vp8_ch_quant_ac, 0x080, 0x00003fff, 0, 1,
	 "VP8 qp_ch_quant_ac 14b"},
	{_h_enc_vp8_ch_zbin_ac, 0x080, 0x007fc000, 14, 1,
	 "VP8 qp_ch_zbin_ac 9b"},
	{_h_enc_vp8_ch_round_ac, 0x080, 0x7f800000, 23, 1,
	 "VP8 qp_ch_round_ac 8b"},
	{_h_enc_vp8_y1_dequant_dc, 0x084, 0x000000ff, 0, 1,
	 "VP8 qpY1_dequant_dc 8b"},
	{_h_enc_vp8_y1_dequant_ac, 0x084, 0x0001ff00, 8, 1,
	 "VP8 qpY1_dequant_ac 9b"},
	{_h_enc_vp8_y2_dequant_dc, 0x084, 0x03fe0000, 17, 1,
	 "VP8 qpY2_dequant_dc 9b"},
	{_h_enc_vp8_mv_ref_idx, 0x084, 0x0c000000, 26, 0,
	 "VP8 mv_ref_idx for first reference frame. 0=ipf. 1=grf. 2=arf."},
	{_h_enc_vp8_y2_dequant_ac, 0x088, 0x000001ff, 0, 1,
	 "VP8 qpY2_dequant_ac 9b"},
	{_h_enc_vp8_ch_dequant_dc, 0x088, 0x0001fe00, 9, 1,
	 "VP8 qp_ch_dequant_dc 8b"},
	{_h_enc_vp8_ch_dequant_ac, 0x088, 0x03fe0000, 17, 1,
	 "VP8 qp_ch_dequant_ac 9b"},
	{_h_enc_vp8_mv_ref_idx2, 0x088, 0x0c000000, 26, 0,
	 "VP8 mv_ref_idx for second reference frame. 0=ipf. 1=grf. 2=arf."},
	{_h_enc_vp8_ref2_enable, 0x088, 0x10000000, 28, 0,
	 "VP8 enable for second reference frame."},
	{_h_enc_vp8_segment_enable, 0x088, 0x20000000, 29, 1,
	 "VP8 enable for segmentation. _segmentation map is stored in "
	 "base_vp8_segment_map."},
	{_h_enc_vp8_segment_map_update, 0x088, 0x40000000, 30, 0,
	 "VP8 enable for segmentation map update. _map is different from"
	 "previous frame and is written in stream. "},
	{_h_enc_vp8_bool_enc_value, 0x08C, 0xffffffff, 0, 1,
	 "VP8 bool_enc_value"},
	{_h_enc_vp8_golden_penalty, 0x090, 0xff000000, 24, 0,
	 "VP8 _penalty value for second reference frame zero-mv [0..255]"},
	{_h_enc_vp8_filter_sharpness, 0x090, 0x00e00000, 21, 0,
	 "VP8 _deblocking filter sharpness [0..7]"},
	{_h_enc_vp8_filter_level, 0x090, 0x001f8000, 15, 0,
	 "VP8 _deblocking filter level [0..63]"},
	{_h_enc_vp8_dct_partition_count, 0x090, 0x00006000, 13, 0,
	 "VP8 DCT partition count. 0=1. 1=2 [0..1]"},
	{_h_enc_vp8_bool_enc_value_bits, 0x090, 0x00001f00, 8, 1,
	 "VP8 bool_enc_value_bits_minus8 [0..23]"},
	{_h_enc_vp8_bool_enc_range, 0x090, 0x000000ff, 0, 1,
	 "VP8 bool_enc_range [0..255]"},

	{_h_enc_start_offset, 0x094, 0x1f800000, 23, 0,
	 "_stream start offset = amount of _strm_hdr_rem (bits) [0..63]"},
	{_h_enc_rlc_sum, 0x094, 0x007fffff, 0, 0,
	 "RLC codeword count div4 output. max 255*255*384/4"},
	{_h_enc_mad_count, 0x098, 0xffff0000, 16, 0,
	 "_macroblock count with MAD value under threshold output"},
	{_h_enc_mb_count, 0x098, 0x0000ffff, 0, 0,
	 "MB count output. max 255*255"},
/* _stabilization parameters and outputs */
	{_h_enc_base_next_lum, 0x09c, 0xffffffff, 0, 0,
	 "_base address for next pic luminance"},
	{_h_enc_stab_mode, 0x0a0, 0xc0000000, 30, 1,
	 "_stabilization mode. 0=disabled. 1=stab only. 2=stab+encode"},
	{_h_enc_stab_minimum, 0x0a0, 0x00ffffff, 0, 0,
	 "_stabilization minimum value output. max 253*253*255"},
	{_h_enc_stab_motion_sum, 0x0a4, 0xffffffff, 0, 0,
	 "_stabilization motion sum div8 output. max 253*253*255*1089/8"},
	{_h_enc_stab_gmv_x, 0x0a8, 0xfc000000, 26, 0,
	 "_stabilization GMV horizontal output [-16..16]"},
	{_h_enc_stab_matrix1, 0x0a8, 0x00ffffff, 0, 0,
	 "_stabilization matrix 1 (up-left position) output"},
	{_h_enc_stab_gmv_y, 0x0ac, 0xfc000000, 26, 0,
	 "_stabilization GMV vertical output [-16..16]"},
	{_h_enc_stab_matrix2, 0x0ac, 0x00ffffff, 0, 0,
	 "_stabilization matrix 2 (up position) output"},
	{_h_enc_stab_matrix3, 0x0b0, 0x00ffffff, 0, 0,
	 "_stabilization matrix 3 (up-right position) output"},
	{_h_enc_stab_matrix4, 0x0b4, 0x00ffffff, 0, 0,
	 "_stabilization matrix 4 (left position) output"},
	{_h_enc_stab_matrix5, 0x0b8, 0x00ffffff, 0, 0,
	 "_stabilization matrix 5 (GMV position) output"},
	{_h_enc_stab_matrix6, 0x0bc, 0x00ffffff, 0, 0,
	 "_stabilization matrix 6 (right position) output"},
	{_h_enc_stab_matrix7, 0x0c0, 0x00ffffff, 0, 0,
	 "_stabilization matrix 7 (down-left position) output"},
	{_h_enc_stab_matrix8, 0x0c4, 0x00ffffff, 0, 0,
	 "_stabilization matrix 8 (down position) output"},
	{_h_enc_stab_matrix9, 0x0c8, 0x00ffffff, 0, 0,
	 "_stabilization matrix 9 (down-right position) output"},
	{_h_enc_base_cabac_ctx, 0x0cc, 0xffffffff, 0, 0,
	 "_base address for cabac context tables (H264) or"
	 "probability tables (VP8)"},
	{_h_enc_base_mv_write, 0x0d0, 0xffffffff, 0, 0,
	 "_base address for MV output writing"},
/* _pre-processor color conversion parameters */
	{_h_enc_rgb_coeff_a, 0x0d4, 0x0000ffff, 0, 0,
	 "RGB to YUV conversion coefficient A"},
	{_h_enc_rgb_coeff_b, 0x0d4, 0xffff0000, 16, 0,
	 "RGB to YUV conversion coefficient B"},
	{_h_enc_rgb_coeff_c, 0x0d8, 0x0000ffff, 0, 0,
	 "RGB to YUV conversion coefficient C"},
	{_h_enc_rgb_coeff_e, 0x0d8, 0xffff0000, 16, 0,
	 "RGB to YUV conversion coefficient E"},
	{_h_enc_rgb_coeff_f, 0x0dc, 0x0000ffff, 0, 0,
	 "RGB to YUV conversion coefficient F"},
	{_h_enc_r_mask_msb, 0x0dc, 0x001f0000, 16, 0,
	 "RGB R-component mask MSB bit position [0..31]"},
	{_h_enc_g_mask_msb, 0x0dc, 0x03e00000, 21, 0,
	 "RGB G-component mask MSB bit position [0..31]"},
	{_h_enc_b_mask_msb, 0x0dc, 0x7c000000, 26, 0,
	 "RGB B-component mask MSB bit position [0..31]"},
	{_h_enc_intra_area_left, 0x0e0, 0xff000000, 24, 0,
	 "_intra area left mb column (inside area) [0..255]"},
	{_h_enc_intra_area_right, 0x0e0, 0x00ff0000, 16, 0,
	 "_intra area right mb column (outside area) [0..255]"},
	{_h_enc_intra_area_top, 0x0e0, 0x0000ff00, 8, 0,
	 "_intra area top mb row (inside area) [0..255]"},
	{_h_enc_intra_area_bottom, 0x0e0, 0x000000ff, 0, 0,
	 "_intra area bottom mb row (outside area) [0..255]"},
	{_h_enc_cir_start, 0x0e4, 0xffff0000, 16, 0,
	 "CIR first intra mb. 0=disabled [0..65535]"},
	{_h_enc_cir_interval, 0x0e4, 0x0000ffff, 0, 0,
	 "CIR intra mb interval. 0=disabled [0..65535]"},

/* H264 / VP8 mixed definitions */
	{_h_enc_intra_slice_map1, 0x0e8, 0xffffffff, 0, 0,
	 "_intra slice bitmap for slices 0..31. LSB=slice0."
	 " MSB=slice31. 1=intra."},
	{_h_enc_intra_slice_map2, 0x0ec, 0xffffffff, 0, 0,
	 "_intra slice bitmap for slices 32..63. LSB=slice32."
	 " MSB=slice63. 1=intra."},
	{_h_enc_intra_slice_map3, 0x068, 0xffffffff, 0, 0,
	 "_intra slice bitmap for slices 64..95. LSB=slice64."
	 " MSB=slice95. 1=intra."},
	{_h_enc_base_partition1, 0x0e8, 0xffffffff, 0, 0,
	 "_base address for VP8 1st DCT partition"},
	{_h_enc_base_partitirk, 0x0ec, 0xffffffff, 0, 0,
	 "_base address for VP8 2nd DCT partition"},
	{_h_enc_base_vp8_prob_count, 0x068, 0xffffffff, 0, 0,
	 "_base address for VP8 counters for probability updates"},

	{_h_enc_roi1_left, 0x0f0, 0xff000000, 24, 0,
	 "1st ROI area left mb column (inside area) qp+=_roi1_delta_qp"},
	{_h_enc_roi1_right, 0x0f0, 0x00ff0000, 16, 0,
	 "1st ROI area right mb column (outside area) qp-=_roi1_delta_qp"},
	{_h_enc_roi1_top, 0x0f0, 0x0000ff00, 8, 0,
	 "1st ROI area top mb row (inside area)"},
	{_h_enc_roi1_bottom, 0x0f0, 0x000000ff, 0, 0,
	 "1st ROI area bottom mb row (outside area)"},
	{_h_enc_roi2_left, 0x0f4, 0xff000000, 24, 0,
	 "2nd ROI area left mb column (inside area) qp+=_roi2_delta_qp"},
	{_h_enc_roi2_right, 0x0f4, 0x00ff0000, 16, 0,
	 "2nd ROI area right mb column (outside area) qp-=_roi2_delta_qp"},
	{_h_enc_roi2_top, 0x0f4, 0x0000ff00, 8, 0,
	 "2nd ROI area top mb row (inside area)"},
	{_h_enc_roi2_bottom, 0x0f4, 0x000000ff, 0, 0,
	 "2nd ROI area bottom mb row (outside area)"},
	{_h_enc_roi1_delta_qp, 0x0f8, 0x000000f0, 4, 0,
	 "1st ROI area delta QP. qp = _qp - _roi1_delta_qp [0..15]"},
	{_h_enc_roi2_delta_qp, 0x0f8, 0x0000000f, 0, 0,
	 "2nd ROI area delta QP. qp = _qp - _roi2_delta_qp [0..15]"},
	{_h_enc_zero_mv_favor, 0x0f8, 0xf0000000, 28, 0,
	 "_zero 16x16 MV favor div2."},
	{_h_enc_split_penalty4x4, 0x0f8, 0x0ff80000, 19, 0,
	 "_penalty for using 4x4 MV."},
	{_h_enc_mvc_priority_id, 0x0f8, 0x00070000, 16, 0,
	 "MVC priority_id [0..7]"},
	{_h_enc_mvc_view_id, 0x0f8, 0x0000e000, 13, 0, "MVC view_id [0..7]"},
	{_h_enc_mvc_temporal_id, 0x0f8, 0x00001c00, 10, 0,
	 "MVC temporal_id [0..7]"},
	{_h_enc_mvc_anchor_pic_flag, 0x0f8, 0x00000200, 9, 0,
	 "MVC anchor_pic_flag. _specifies that the picture is"
	 " part of an anchor access unit."},
	{_h_enc_mvc_inter_view_flag, 0x0f8, 0x00000100, 8, 0,
	 "MVC inter_view_flag. specifies that the pic is"
	 " used for inter-view prediction."},

/* HW synthesis config register, read-only */
	{_h_enc_hw_tiled_support, 0x0fc, 0x40000000, 30, 0,
	 "_tiled 4x4 input mode supported by HW.0=not supported.1=supported"},
	{_h_enc_hw_search_area, 0x0fc, 0x20000000, 29, 0,
	 "HW search area height. 0=5 MB rows. 1=3 MB rows"},
	{_h_enc_hw_rgb_support, 0x0fc, 0x10000000, 28, 0,
	 "RGB to YUV conversion supported by HW.0=not supported.1=supported"},
	{_h_enc_hw_h264_support, 0x0fc, 0x08000000, 27, 0,
	 "H.264 encoding supported by HW. 0=not supported. 1=supported"},
	{_h_enc_hw_vp8_support, 0x0fc, 0x04000000, 26, 0,
	 "VP8 encoding supported by HW. 0=not supported. 1=supported"},
	{_h_enc_hw_jpeg_support, 0x0fc, 0x02000000, 25, 0,
	 "JPEG encoding supported by HW. 0=not supported. 1=supported"},
	{_h_enc_hw_stab_support, 0x0fc, 0x01000000, 24, 0,
	 "_stabilization supported by HW. 0=not supported. 1=supported"},
	{_h_enc_hw_bus, 0x0fc, 0x00f00000, 20, 0,
	 "_bus connection of HW.1=AHB.2=OCP.3=AXI.4=PCI.5=AXIAHB.6=AXIAPB."},
	{_h_enc_hw_synthesis_lan, 0x0fc, 0x000f0000, 16, 0,
	 "_synthesis language. 1=vhdl. 2=verilog"},
	{_h_enc_hw_bus_width, 0x0fc, 0x0000f000, 12, 0,
	 "_bus width of HW. 0=32b. 1=64b. 2=128b"},
	{_h_enc_hw_max_video_width, 0x0fc, 0x00000fff, 0, 0,
	 "_maximum video width supported by HW (pixels)"},

/* JPEG / VP8 mixed definitions regs 0x100-0x17C */
	{_h_enc_jpeg_quant_luma1, 0x100, 0xffffffff, 0, 0,
	 "JPEG luma quantization 1"},
	{_h_enc_jpeg_quant_luma2, 0x104, 0xffffffff, 0, 0,
	 "JPEG luma quantization 2"},
	{_h_enc_jpeg_quant_luma3, 0x108, 0xffffffff, 0, 0,
	 "JPEG luma quantization 3"},
	{_h_enc_jpeg_quant_luma4, 0x10c, 0xffffffff, 0, 0,
	 "JPEG luma quantization 4"},
	{_h_enc_jpeg_quant_luma5, 0x110, 0xffffffff, 0, 0,
	 "JPEG luma quantization 5"},
	{_h_enc_jpeg_quant_luma6, 0x114, 0xffffffff, 0, 0,
	 "JPEG luma quantization 6"},
	{_h_enc_jpeg_quant_luma7, 0x118, 0xffffffff, 0, 0,
	 "JPEG luma quantization 7"},
	{_h_enc_jpeg_quant_luma8, 0x11c, 0xffffffff, 0, 0,
	 "JPEG luma quantization 8"},
	{_h_enc_jpeg_quant_luma9, 0x120, 0xffffffff, 0, 0,
	 "JPEG luma quantization 9"},
	{_h_enc_jpeg_quant_luma10, 0x124, 0xffffffff, 0, 0,
	 "JPEG luma quantization 10"},
	{_h_enc_jpeg_quant_luma11, 0x128, 0xffffffff, 0, 0,
	 "JPEG luma quantization 11"},
	{_h_enc_jpeg_quant_luma12, 0x12c, 0xffffffff, 0, 0,
	 "JPEG luma quantization 12"},
	{_h_enc_jpeg_quant_luma13, 0x130, 0xffffffff, 0, 0,
	 "JPEG luma quantization 13"},
	{_h_enc_jpeg_quant_luma14, 0x134, 0xffffffff, 0, 0,
	 "JPEG luma quantization 14"},
	{_h_enc_jpeg_quant_luma15, 0x138, 0xffffffff, 0, 0,
	 "JPEG luma quantization 15"},
	{_h_enc_jpeg_quant_luma16, 0x13c, 0xffffffff, 0, 0,
	 "JPEG luma quantization 16"},
	{_h_enc_jpeg_quant_chroma1, 0x140, 0xffffffff, 0, 0,
	 "JPEG chroma quantization 1"},
	{_h_enc_jpeg_quant_chroma2, 0x144, 0xffffffff, 0, 0,
	 "JPEG chroma quantization 2"},
	{_h_enc_jpeg_quant_chroma3, 0x148, 0xffffffff, 0, 0,
	 "JPEG chroma quantization 3"},
	{_h_enc_jpeg_quant_chroma4, 0x14c, 0xffffffff, 0, 0,
	 "JPEG chroma quantization 4"},
	{_h_enc_jpeg_quant_chroma5, 0x150, 0xffffffff, 0, 0,
	 "JPEG chroma quantization 5"},
	{_h_enc_jpeg_quant_chroma6, 0x154, 0xffffffff, 0, 0,
	 "JPEG chroma quantization 6"},
	{_h_enc_jpeg_quant_chroma7, 0x158, 0xffffffff, 0, 0,
	 "JPEG chroma quantization 7"},
	{_h_enc_jpeg_quant_chroma8, 0x15c, 0xffffffff, 0, 0,
	 "JPEG chroma quantization 8"},
	{_h_enc_jpeg_quant_chroma9, 0x160, 0xffffffff, 0, 0,
	 "JPEG chroma quantization 9"},
	{_h_enc_jpeg_quant_chroma10, 0x164, 0xffffffff, 0, 0,
	 "JPEG chroma quantization 10"},
	{_h_enc_jpeg_quant_chroma11, 0x168, 0xffffffff, 0, 0,
	 "JPEG chroma quantization 11"},
	{_h_enc_jpeg_quant_chroma12, 0x16c, 0xffffffff, 0, 0,
	 "JPEG chroma quantization 12"},
	{_h_enc_jpeg_quant_chroma13, 0x170, 0xffffffff, 0, 0,
	 "JPEG chroma quantization 13"},
	{_h_enc_jpeg_quant_chroma14, 0x174, 0xffffffff, 0, 0,
	 "JPEG chroma quantization 14"},
	{_h_enc_jpeg_quant_chroma15, 0x178, 0xffffffff, 0, 0,
	 "JPEG chroma quantization 15"},
	{_h_enc_jpeg_quant_chroma16, 0x17C, 0xffffffff, 0, 0,
	 "JPEG chroma quantization 16"},
	{_h_enc_vp8_mode0_penalty, 0x100, 0x00000fff, 0, 0,
	 "VP8 intra 16x16 mode 0 penalty"},
	{_h_enc_vp8_mode1_penalty, 0x100, 0x00fff000, 12, 0,
	 "VP8 intra 16x16 mode 1 penalty"},
	{_h_enc_vp8_mode2_penalty, 0x104, 0x00000fff, 0, 0,
	 "VP8 intra 16x16 mode 2 penalty"},
	{_h_enc_vp8_mode3_penalty, 0x104, 0x00fff000, 12, 0,
	 "VP8 intra 16x16 mode 3 penalty"},
	{_h_enc_vp8_bmode0_penalty, 0x108, 0x00000fff, 0, 0,
	 "VP8 intra 4x4 mode 0 penalty"},
	{_h_enc_vp8_bmode1_penalty, 0x108, 0x00fff000, 12, 0,
	 "VP8 intra 4x4 mode 1 penalty"},
	{_h_enc_vp8_bmode2_penalty, 0x10C, 0x00000fff, 0, 0,
	 "VP8 intra 4x4 mode 2 penalty"},
	{_h_enc_vp8_bmode3_penalty, 0x10C, 0x00fff000, 12, 0,
	 "VP8 intra 4x4 mode 3 penalty"},
	{_h_enc_vp8_bmode4_penalty, 0x110, 0x00000fff, 0, 0,
	 "VP8 intra 4x4 mode 4 penalty"},
	{_h_enc_vp8_bmode5_penalty, 0x110, 0x00fff000, 12, 0,
	 "VP8 intra 4x4 mode 5 penalty"},
	{_h_enc_vp8_bmode6_penalty, 0x114, 0x00000fff, 0, 0,
	 "VP8 intra 4x4 mode 6 penalty"},
	{_h_enc_vp8_bmode7_penalty, 0x114, 0x00fff000, 12, 0,
	 "VP8 intra 4x4 mode 7 penalty"},
	{_h_enc_vp8_bmode8_penalty, 0x118, 0x00000fff, 0, 0,
	 "VP8 intra 4x4 mode 8 penalty"},
	{_h_enc_vp8_bmode9_penalty, 0x118, 0x00fff000, 12, 0,
	 "VP8 intra 4x4 mode 9 penalty"},
	{_h_enc_base_vp8_segment_map, 0x11C, 0xffffffff, 0, 0,
	 "base address for VP8 segment map, segment_id 2-bits/macroblock"},
	{_h_enc_vp8_seg1_y1_quant_dc, 0x120, 0x00003fff, 0, 1,
	 "VP8 segment1 qpY1_quant_dc 14b"},
	{_h_enc_vp8_seg1Y1_zbin_dc, 0x120, 0x007fc000, 14, 1,
	 "VP8 segment1 qpY1_zbin_dc 9b"},
	{_h_enc_vp8_seg1Y1_round_dc, 0x120, 0x7f800000, 23, 1,
	 "VP8 segment1 qpY1_round_dc 8b"},
	{_h_enc_vp8_seg1_y1_quant_ac, 0x124, 0x00003fff, 0, 1,
	 "VP8 segment1 qpY1_quant_ac 14b"},
	{_h_enc_vp8_seg1Y1_zbin_ac, 0x124, 0x007fc000, 14, 1,
	 "VP8 segment1 qpY1_zbin_ac 9b"},
	{_h_enc_vp8_seg1Y1_round_ac, 0x124, 0x7f800000, 23, 1,
	 "VP8 segment1 qpY1_round_ac 8b"},
	{_h_enc_vp8_seg1Y2_quant_dc, 0x128, 0x00003fff, 0, 1,
	 "VP8 segment1 qpY2_quant_dc 14b"},
	{_h_enc_vp8_seg1Y2_zbin_dc, 0x128, 0x007fc000, 14, 1,
	 "VP8 segment1 qpY2_zbin_dc 9b"},
	{_h_enc_vp8_seg1Y2_round_dc, 0x128, 0x7f800000, 23, 1,
	 "VP8 segment1 qpY2_round_dc 8b"},
	{_h_enc_vp8_seg1Y2_quant_ac, 0x12C, 0x00003fff, 0, 1,
	 "VP8 segment1 qpY2_quant_ac 14b"},
	{_h_enc_vp8_seg1Y2_zbin_ac, 0x12C, 0x007fc000, 14, 1,
	 "VP8 segment1 qpY2_zbin_ac 9b"},
	{_h_enc_vp8_seg1Y2_round_ac, 0x12C, 0x7f800000, 23, 1,
	 "VP8 segment1 qpY2_round_ac 8b"},
	{_h_enc_vp8_seg1_ch_quant_dc, 0x130, 0x00003fff, 0, 1,
	 "VP8 segment1 qp_ch_quant_dc 14b"},
	{_h_enc_vp8_seg1_ch_zbin_dc, 0x130, 0x007fc000, 14, 1,
	 "VP8 segment1 qp_ch_zbin_dc 9b"},
	{_h_enc_vp8_seg1_ch_round_dc, 0x130, 0x7f800000, 23, 1,
	 "VP8 segment1 qp_ch_round_dc 8b"},
	{_h_enc_vp8_seg1_ch_quant_ac, 0x134, 0x00003fff, 0, 1,
	 "VP8 segment1 qp_ch_quant_ac 14b"},
	{_h_enc_vp8_seg1_ch_zbin_ac, 0x134, 0x007fc000, 14, 1,
	 "VP8 segment1 qp_ch_zbin_ac 9b"},
	{_h_enc_vp8_seg1_ch_round_ac, 0x134, 0x7f800000, 23, 1,
	 "VP8 segment1 qp_ch_round_ac 8b"},
	{_h_enc_vp8_seg1Y1_dequant_dc, 0x138, 0x000000ff, 0, 1,
	 "VP8 segment1 qpY1_dequant_dc 8b"},
	{_h_enc_vp8_seg1Y1_dequant_ac, 0x138, 0x0001ff00, 8, 1,
	 "VP8 segment1 qpY1_dequant_ac 9b"},
	{_h_enc_vp8_seg1Y2_dequant_dc, 0x138, 0x03fe0000, 17, 1,
	 "VP8 segment1 qpY2_dequant_dc 9b"},
	{_h_enc_vp8_seg1Y2_dequant_ac, 0x13C, 0x000001ff, 0, 1,
	 "VP8 segment1 qpY2_dequant_ac 9b"},
	{_h_enc_vp8_seg1_ch_dequant_dc, 0x13C, 0x0001fe00, 9, 1,
	 "VP8 segment1 qp_ch_dequant_dc 8b"},
	{_h_enc_vp8_seg1_ch_dequant_ac, 0x13C, 0x03fe0000, 17, 1,
	 "VP8 segment1 qp_ch_dequant_ac 9b"},
	{_h_enc_vp8_seg1_filter_level, 0x13C, 0xfc000000, 26, 1,
	 "VP8 segment1 filter level 6b"},
	{_h_enc_vp8_seg2_y1_quant_dc, 0x140, 0x00003fff, 0, 1,
	 "VP8 segment2 qpY1_quant_dc 14b"},
	{_h_enc_vp8_seg2Y1_zbin_dc, 0x140, 0x007fc000, 14, 1,
	 "VP8 segment2 qpY1_zbin_dc 9b"},
	{_h_enc_vp8_seg2Y1_round_dc, 0x140, 0x7f800000, 23, 1,
	 "VP8 segment2 qpY1_round_dc 8b"},
	{_h_enc_vp8_seg2Y1_quant_ac, 0x144, 0x00003fff, 0, 1,
	 "VP8 segment2 qpY1_quant_ac 14b"},
	{_h_enc_vp8_seg2Y1_zbin_ac, 0x144, 0x007fc000, 14, 1,
	 "VP8 segment2 qpY1_zbin_ac 9b"},
	{_h_enc_vp8_seg2Y1_round_ac, 0x144, 0x7f800000, 23, 1,
	 "VP8 segment2 qpY1_round_ac 8b"},
	{_h_enc_vp8_seg2Y2_quant_dc, 0x148, 0x00003fff, 0, 1,
	 "VP8 segment2 qpY2_quant_dc 14b"},
	{_h_enc_vp8_seg2Y2_zbin_dc, 0x148, 0x007fc000, 14, 1,
	 "VP8 segment2 qpY2_zbin_dc 9b"},
	{_h_enc_vp8_seg2Y2_round_dc, 0x148, 0x7f800000, 23, 1,
	 "VP8 segment2 qpY2_round_dc 8b"},
	{_h_enc_vp8_seg2Y2_quant_ac, 0x14C, 0x00003fff, 0, 1,
	 "VP8 segment2 qpY2_quant_ac 14b"},
	{_h_enc_vp8_seg2Y2_zbin_ac, 0x14C, 0x007fc000, 14, 1,
	 "VP8 segment2 qpY2_zbin_ac 9b"},
	{_h_enc_vp8_seg2Y2_round_ac, 0x14C, 0x7f800000, 23, 1,
	 "VP8 segment2 qpY2_round_ac 8b"},
	{_h_enc_vp8_seg2_ch_quant_dc, 0x150, 0x00003fff, 0, 1,
	 "VP8 segment2 qp_ch_quant_dc 14b"},
	{_h_enc_vp8_seg2_ch_zbin_dc, 0x150, 0x007fc000, 14, 1,
	 "VP8 segment2 qp_ch_zbin_dc 9b"},
	{_h_enc_vp8_seg2_ch_round_dc, 0x150, 0x7f800000, 23, 1,
	 "VP8 segment2 qp_ch_round_dc 8b"},
	{_h_enc_vp8_seg2_ch_quant_ac, 0x154, 0x00003fff, 0, 1,
	 "VP8 segment2 qp_ch_quant_ac 14b"},
	{_h_enc_vp8_seg2_ch_zbin_ac, 0x154, 0x007fc000, 14, 1,
	 "VP8 segment2 qp_ch_zbin_ac 9b"},
	{_h_enc_vp8_seg2_ch_round_ac, 0x154, 0x7f800000, 23, 1,
	 "VP8 segment2 qp_ch_round_ac 8b"},
	{_h_enc_vp8_seg2Y1_dequant_dc, 0x158, 0x000000ff, 0, 1,
	 "VP8 segment2 qpY1_dequant_dc 8b"},
	{_h_enc_vp8_seg2Y1_dequant_ac, 0x158, 0x0001ff00, 8, 1,
	 "VP8 segment2 qpY1_dequant_ac 9b"},
	{_h_enc_vp8_seg2Y2_dequant_dc, 0x158, 0x03fe0000, 17, 1,
	 "VP8 segment2 qpY2_dequant_dc 9b"},
	{_h_enc_vp8_seg2Y2_dequant_ac, 0x15C, 0x000001ff, 0, 1,
	 "VP8 segment2 qpY2_dequant_ac 9b"},
	{_h_enc_vp8_seg2_ch_dequant_dc, 0x15C, 0x0001fe00, 9, 1,
	 "VP8 segment2 qp_ch_dequant_dc 8b"},
	{_h_enc_vp8_seg2_ch_dequant_ac, 0x15C, 0x03fe0000, 17, 1,
	 "VP8 segment2 qp_ch_dequant_ac 9b"},
	{_h_enc_vp8_seg2_filter_level, 0x15C, 0xfc000000, 26, 1,
	 "VP8 segment2 filter level 6b"},
	{_h_enc_vp8_seg3Y1_quant_dc, 0x160, 0x00003fff, 0, 1,
	 "VP8 segment3 qpY1_quant_dc 14b"},
	{_h_enc_vp8_seg3Y1_zbin_dc, 0x160, 0x007fc000, 14, 1,
	 "VP8 segment3 qpY1_zbin_dc 9b"},
	{_h_enc_vp8_seg3Y1_round_dc, 0x160, 0x7f800000, 23, 1,
	 "VP8 segment3 qpY1_round_dc 8b"},
	{_h_enc_vp8_seg3Y1_quant_ac, 0x164, 0x00003fff, 0, 1,
	 "VP8 segment3 qpY1_quant_ac 14b"},
	{_h_enc_vp8_seg3Y1_zbin_ac, 0x164, 0x007fc000, 14, 1,
	 "VP8 segment3 qpY1_zbin_ac 9b"},
	{_h_enc_vp8_seg3Y1_round_ac, 0x164, 0x7f800000, 23, 1,
	 "VP8 segment3 qpY1_round_ac 8b"},
	{_h_enc_vp8_seg3Y2_quant_dc, 0x168, 0x00003fff, 0, 1,
	 "VP8 segment3 qpY2_quant_dc 14b"},
	{_h_enc_vp8_seg3Y2_zbin_dc, 0x168, 0x007fc000, 14, 1,
	 "VP8 segment3 qpY2_zbin_dc 9b"},
	{_h_enc_vp8_seg3Y2_round_dc, 0x168, 0x7f800000, 23, 1,
	 "VP8 segment3 qpY2_round_dc 8b"},
	{_h_enc_vp8_seg3Y2_quant_ac, 0x16C, 0x00003fff, 0, 1,
	 "VP8 segment3 qpY2_quant_ac 14b"},
	{_h_enc_vp8_seg3Y2_zbin_ac, 0x16C, 0x007fc000, 14, 1,
	 "VP8 segment3 qpY2_zbin_ac 9b"},
	{_h_enc_vp8_seg3Y2_round_ac, 0x16C, 0x7f800000, 23, 1,
	 "VP8 segment3 qpY2_round_ac 8b"},
	{_h_enc_vp8_seg3_ch_quant_dc, 0x170, 0x00003fff, 0, 1,
	 "VP8 segment3 qp_ch_quant_dc 14b"},
	{_h_enc_vp8_seg3_ch_zbin_dc, 0x170, 0x007fc000, 14, 1,
	 "VP8 segment3 qp_ch_zbin_dc 9b"},
	{_h_enc_vp8_seg3_ch_round_dc, 0x170, 0x7f800000, 23, 1,
	 "VP8 segment3 qp_ch_round_dc 8b"},
	{_h_enc_vp8_seg3_ch_quant_ac, 0x174, 0x00003fff, 0, 1,
	 "VP8 segment3 qp_ch_quant_ac 14b"},
	{_h_enc_vp8_seg3_ch_zbin_ac, 0x174, 0x007fc000, 14, 1,
	 "VP8 segment3 qp_ch_zbin_ac 9b"},
	{_h_enc_vp8_seg3_ch_round_ac, 0x174, 0x7f800000, 23, 1,
	 "VP8 segment3 qp_ch_round_ac 8b"},
	{_h_enc_vp8_seg3Y1_dequant_dc, 0x178, 0x000000ff, 0, 1,
	 "VP8 segment3 qpY1_dequant_dc 8b"},
	{_h_enc_vp8_seg3Y1_dequant_ac, 0x178, 0x0001ff00, 8, 1,
	 "VP8 segment3 qpY1_dequant_ac 9b"},
	{_h_enc_vp8_seg3Y2_dequant_dc, 0x178, 0x03fe0000, 17, 1,
	 "VP8 segment3 qpY2_dequant_dc 9b"},
	{_h_enc_vp8_seg3Y2_dequant_ac, 0x17C, 0x000001ff, 0, 1,
	 "VP8 segment3 qpY2_dequant_ac 9b"},
	{_h_enc_vp8_seg3_ch_dequant_dc, 0x17C, 0x0001fe00, 9, 1,
	 "VP8 segment3 qp_ch_dequant_dc 8b"},
	{_h_enc_vp8_seg3_ch_dequant_ac, 0x17C, 0x03fe0000, 17, 1,
	 "VP8 segment3 qp_ch_dequant_ac 9b"},
	{_h_enc_vp8_seg3_filter_level, 0x17C, 0xfc000000, 26, 1,
	 "VP8 segment3 filter level 6b"},

	{_h_enc_dmv_penalty1, 0x180, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values 0-3"},
	{_h_enc_dmv_penalty2, 0x184, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values 4-7"},
	{_h_enc_dmv_penalty3, 0x188, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty4, 0x18C, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty5, 0x190, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty6, 0x194, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty7, 0x198, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty8, 0x19C, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty9, 0x1A0, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty10, 0x1A4, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty11, 0x1A8, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty12, 0x1AC, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty13, 0x1B0, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty14, 0x1B4, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty15, 0x1B8, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty16, 0x1BC, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty17, 0x1C0, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty18, 0x1C4, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty19, 0x1C8, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty20, 0x1CC, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty21, 0x1D0, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty22, 0x1D4, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty23, 0x1D8, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty24, 0x1DC, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty25, 0x1E0, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty26, 0x1E4, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty27, 0x1E8, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty28, 0x1EC, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty29, 0x1F0, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty30, 0x1F4, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty31, 0x1F8, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values"},
	{_h_enc_dmv_penalty32, 0x1FC, 0xffffffff, 0, 0,
	 "DMV 4p/1p penalty values 124-127"},

	{_h_enc_dmv_qpel_penalty1, 0x200, 0xffffffff, 0, 0,
	 "DMV qpel penalty values 0-3"},
	{_h_enc_dmv_qpel_penalty2, 0x204, 0xffffffff, 0, 0,
	 "DMV qpel penalty values 4-7"},
	{_h_enc_dmv_qpel_penalty3, 0x208, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty4, 0x20C, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty5, 0x210, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty6, 0x214, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty7, 0x218, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty8, 0x21C, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty9, 0x220, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty10, 0x224, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty11, 0x228, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty12, 0x22C, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty13, 0x230, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty14, 0x234, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty15, 0x238, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty16, 0x23C, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty17, 0x240, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty18, 0x244, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty19, 0x248, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty20, 0x24C, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty21, 0x250, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty22, 0x254, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty23, 0x258, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty24, 0x25C, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty25, 0x260, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty26, 0x264, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty27, 0x268, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty28, 0x26C, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty29, 0x270, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty30, 0x274, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty31, 0x278, 0xffffffff, 0, 0,
	 "DMV qpel penalty values"},
	{_h_enc_dmv_qpel_penalty32, 0x27C, 0xffffffff, 0, 0,
	 "DMV qpel penalty values 124-127"},

	{_h_enc_vp8_cost_inter, 0x280, 0x00000fff, 0, 0,
	 "VP8 bit cost of inter type"},
	{_h_enc_vp8_dmv_cost_const, 0x280, 0x00fff000, 12, 0,
	 "VP8 coeff for dmv penalty for intra/inter selection"},
	{_h_enc_vp8_cost_golden_ref, 0x284, 0x00000fff, 0, 0,
	 "VP8 bit cost of golden ref frame"},
	{_h_enc_vp8_lf_ref_delta0, 0x288, 0x0000007f, 0, 0,
	 "VP8 loop filter delta for intra mb"},
	{_h_enc_vp8_lf_ref_delta1, 0x288, 0x00003f80, 7, 0,
	 "VP8 loop filter delta for last ref"},
	{_h_enc_vp8_lf_ref_delta2, 0x288, 0x001fc000, 14, 0,
	 "VP8 loop filter delta for golden ref"},
	{_h_enc_vp8_lf_ref_delta3, 0x288, 0x0fe00000, 21, 0,
	 "VP8 loop filter delta for alt ref"},
	{_h_enc_vp8_lf_mode_delta0, 0x28C, 0x0000007f, 0, 0,
	 "VP8 loop filter delta for BPRED"},
	{_h_enc_vp8_lf_mode_delta1, 0x28C, 0x00003f80, 7, 0,
	 "VP8 loop filter delta for ZEROMV"},
	{_h_enc_vp8_lf_mode_delta2, 0x28C, 0x001fc000, 14, 0,
	 "VP8 loop filter delta for NEWMV"},
	{_h_enc_vp8_lf_mode_delta3, 0x28C, 0x0fe00000, 21, 0,
	 "VP8 loop filter delta for SPLITMV"}

};

/*----------------------------------------------------------------------------
    local function prototypes
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    initialize empty structure with default values.
-----------------------------------------------------------------------------*/
s32 _vp8__enc_asic_controller_init(struct asic_data_s *asic)
{
	ASSERT(asic != NULL);

	/* _initialize default values from defined configuration */
	asic->regs.irq_disable = ENCH1_IRQ_DISABLE;

	asic->regs.asic_cfg_reg =
	    ((ENCH1_AXI_WRITE_ID & (255)) << 24) |
	    ((ENCH1_AXI_READ_ID & (255)) << 16) |
	    ((ENCH1_OUTPUT_SWAP_16 & (1)) << 15) |
	    ((ENCH1_BURST_LENGTH & (63)) << 8) |
	    ((ENCH1_BURST_SCMD_DISABLE & (1)) << 7) |
	    ((ENCH1_BURST_INCR_TYPE_ENABLED & (1)) << 6) |
	    ((ENCH1_BURST_DATA_DISCARD_ENABLED & (1)) << 5) |
	    ((ENCH1_ASIC_CLOCK_GATING_ENABLED & (1)) << 4) |
	    ((ENCH1_OUTPUT_SWAP_32 & (1)) << 3) |
	    ((ENCH1_OUTPUT_SWAP_8 & (1)) << 1);

#ifdef INTERNAL_TEST
	/* _with internal testing use random values for burst mode. */
	asic->regs.asic_cfg_reg |= (_ewl_read_reg(asic->ewl, 0x60) & 0xE0);
#endif

	/* _initialize default values */
	asic->regs.rounding_ctrl = 0;
	asic->regs.cp_distance_mbs = 0;
	asic->regs.recon_image_id = 0;

	/* _user must set these */
	asic->regs.input_lum_base = 0;
	asic->regs.input_cb_base = 0;
	asic->regs.input_cr_base = 0;

	asic->internal_image_luma[0].vir_addr = NULL;
	asic->internal_image_chroma[0].vir_addr = NULL;
	asic->internal_image_luma[1].vir_addr = NULL;
	asic->internal_image_chroma[1].vir_addr = NULL;
	asic->internal_image_luma[2].vir_addr = NULL;
	asic->internal_image_chroma[2].vir_addr = NULL;
	asic->size_tbl.vir_addr = NULL;
	asic->cabac_ctx.vir_addr = NULL;
	asic->mv_output.vir_addr = NULL;
	asic->prob_count.vir_addr = NULL;

#ifdef ASIC_WAVE_TRACE_TRIGGER
	asic->regs.vop_count = 0;
#endif

	/* get ASIC ID value */
	asic->regs.asic_hw_id = VP8__enc_asic_get_id(asic->ewl);

/* we do NOT reset hardware at this point because */
/* of the multi-instance support                  */

	return ENCHW_OK;
}

/*----------------------------------------------------------------------------
-
-    enc_asic_set_quant_table
-
-    set new jpeg quantization table to be used by ASIC
-
-----------------------------------------------------------------------------*/
void _vp8__enc_asic_set_quant_table(struct asic_data_s *asic,
	const u8 *lum_table, const u8 *ch_table)
{
	s32 i;

	ASSERT(lum_table);
	ASSERT(ch_table);

	for (i = 0; i < 64; i++)
		asic->regs.quant_table[i] = lum_table[qp_reorder_table[i]];
	for (i = 0; i < 64; i++)
		asic->regs.quant_table[64 + i] = ch_table[qp_reorder_table[i]];
}

/*----------------------------------------------------------------------------

    _enc_asic_set_register_value

    _set a value into a defined register field

-----------------------------------------------------------------------------*/
void vp8_enc_asic_set_reg_value(u32 *reg_mirror, enum reg_name name, u32 value)
{
	const struct reg_field_s *field;
	u32 reg_val;

	field = &asic_register_desc[name];

	/* _check that value fits in field */
	ASSERT(field->name == name);
	ASSERT((field->mask >> field->lsb) >= value);
	ASSERT(field->base < ASIC_SWREG_AMOUNT * 4);

	/* _clear previous value of field in register */
	reg_val = reg_mirror[field->base / 4] & ~(field->mask);

	/* _put new value of field in register */
	reg_mirror[field->base / 4] =
	    reg_val | ((value << field->lsb) & field->mask);
}

/*----------------------------------------------------------------------------

    enc_asic_get_register_value

    get an unsigned value from the ASIC registers

-----------------------------------------------------------------------------*/
u32 VP8__enc_asic_get_register_value(const void *ewl, u32 *reg_mirror,
				     enum reg_name name)
{
	const struct reg_field_s *field;
	u32 value;

	field = &asic_register_desc[name];

	ASSERT(field->base < ASIC_SWREG_AMOUNT * 4);

	value = reg_mirror[field->base / 4];
	/* = EWL_read_reg(ewl, field->base);*/
	value = (value & field->mask) >> field->lsb;

	return value;
}

/*----------------------------------------------------------------------------
-----------------------------------------------------------------------------*/
u32 VP8__enc_asic_get_id(const void *ewl)
{
	return 0x8190;		/*EWL_read_reg(ewl, 0x0);*/
}

/*----------------------------------------------------------------------------
    _when the frame is successfully encoded the internal image is recycled
    so that during the next frame the current internal image is read and
    the new reconstructed image is written. _note that this is done for
    the NEXT frame.
-----------------------------------------------------------------------------*/
#define NEXTID(current_id, max_id) ((current_id == max_id) ? 0 : current_id+1)
#define PREVID(current_id, max_id) ((current_id == 0) ? max_id : current_id-1)

void VP8__enc_asic_recycle_internal_image(struct asic_data_s *asic,
	u32 num_views, u32 view_id, u32 anchor, u32 num_ref_buffs_lum,
	u32 num_ref_buffs_chr)
{
	u32 tmp, id;

	if (num_views == 1) {
		/* H.264 base view stream, just swap buffers */
		tmp = asic->regs.internal_image_lum_base_w;
		asic->regs.internal_image_lum_base_w =
		    asic->regs.internal_image_lum_base_r[0];
		asic->regs.internal_image_lum_base_r[0] = tmp;

		tmp = asic->regs.internal_image_chr_base_w;
		asic->regs.internal_image_chr_base_w =
		    asic->regs.internal_image_chr_base_r[0];
		asic->regs.internal_image_chr_base_r[0] = tmp;
	} else {
		/* MVC stereo stream, the buffer amount tells if the second view
		 * is inter-view or inter coded. _this affects how the buffers
		 * should be swapped. */

		if ((view_id == 0) && (anchor || (num_ref_buffs_lum == 1))) {
			/* next frame is view_id=1 with inter-view prediction*/
			asic->regs.internal_image_lum_base_r[0] =
			    asic->internal_image_luma[0].phy_addr;
			asic->regs.internal_image_lum_base_w =
			    asic->internal_image_luma[1].phy_addr;
		} else if (view_id == 0) {
			/* next frame is view_id=1 with inter prediction */
			asic->regs.internal_image_lum_base_r[0] =
			    asic->internal_image_luma[1].phy_addr;
			asic->regs.internal_image_lum_base_w =
			    asic->internal_image_luma[1].phy_addr;
		} else {
			/* next frame is view_id=0 with inter prediction */
			asic->regs.internal_image_lum_base_r[0] =
			    asic->internal_image_luma[0].phy_addr;
			asic->regs.internal_image_lum_base_w =
			    asic->internal_image_luma[0].phy_addr;
		}

		if (num_ref_buffs_chr == 2) {
			if (view_id == 0) {
				/* for inter-view prediction chroma is swapped
				   after base view only */
				tmp = asic->regs.internal_image_chr_base_w;
				asic->regs.internal_image_chr_base_w =
				    asic->regs.internal_image_chr_base_r[0];
				asic->regs.internal_image_chr_base_r[0] = tmp;
			}
		} else {
			/* for view_id==1 the anchor frame uses inter-view
			   prediction, all other frames use inter-prediction.*/
			if ((view_id == 0) && anchor)
				id = asic->regs.recon_image_id;
			else
				id = PREVID(asic->regs.recon_image_id, 2);

			asic->regs.internal_image_chr_base_r[0] =
			    asic->internal_image_chroma[id].phy_addr;
			id = NEXTID(asic->regs.recon_image_id, 2);
			asic->regs.recon_image_id = id;
			asic->regs.internal_image_chr_base_w =
			    asic->internal_image_chroma[id].phy_addr;
		}
	}
}

void VP8__check_register_values(struct reg_values_s *val)
{
	u32 i;

	ASSERT(val->irq_disable <= 1);
	ASSERT(val->rlc_limit_space / 2 < (1 << 20));
	ASSERT(val->mbs_in_col <= 511);
	ASSERT(val->mbs_in_row <= 511);
	ASSERT(val->filter_disable <= 2);
	ASSERT(val->skip_penalty <= 255);
	ASSERT(val->golden_penalty <= 255);
	ASSERT(val->rec_write_disable <= 1);
	ASSERT(val->mad_threshold <= 63);
	ASSERT(val->mad_qp_delta >= -8 && val->mad_qp_delta <= 7);
	ASSERT(val->qp <= 63);
	ASSERT(val->constrained_intra_prediction <= 1);
	ASSERT(val->rounding_ctrl <= 1);
	ASSERT(val->frame_coding_type <= 3);
	ASSERT(val->coding_type <= 3);
	ASSERT(val->output_strm_size <= 0x1FFFFFF);
	/* max input for cropping */
	ASSERT(val->pixels_on_row >= 16 && val->pixels_on_row <= 8192);
	ASSERT(val->x_fill <= 3);
	ASSERT(val->y_fill <= 14 && ((val->y_fill & 0x01) == 0));
	ASSERT(val->input_luma_base_offset <= 7);
	ASSERT(val->input_chroma_base_offset <= 7);
	ASSERT(val->slice_alpha_offset >= -6 && val->slice_alpha_offset <= 6);
	ASSERT(val->slice_beta_offset >= -6 && val->slice_beta_offset <= 6);
	ASSERT(val->chroma_qp_index_offset >= -12 &&
	       val->chroma_qp_index_offset <= 12);
	ASSERT(val->slice_size_mb_rows <= 127);
	ASSERT(val->input_image_format <= ASIC_INPUT_YUYV422TILED);
	ASSERT(val->input_image_rotation <= 2);
	ASSERT(val->cp_distance_mbs <= 8191);
	if (val->coding_type == ASIC_H264) {
		ASSERT(val->roi1_delta_qp >= 0 && val->roi1_delta_qp <= 15);
		ASSERT(val->roi2_delta_qp >= 0 && val->roi2_delta_qp <= 15);
	}
	ASSERT(val->cir_start <= 65535);
	ASSERT(val->cir_interval <= 65535);
	ASSERT(val->intra_area_top <= 255);
	ASSERT(val->intra_area_left <= 255);
	ASSERT(val->intra_area_bottom <= 255);
	ASSERT(val->intra_area_right <= 255);
	ASSERT(val->roi1_top <= 255);
	ASSERT(val->roi1_left <= 255);
	ASSERT(val->roi1_bottom <= 255);
	ASSERT(val->roi1_right <= 255);
	ASSERT(val->roi2_top <= 255);
	ASSERT(val->roi2_left <= 255);
	ASSERT(val->roi2_bottom <= 255);
	ASSERT(val->roi2_right <= 255);

	if (val->coding_type != ASIC_JPEG && val->cp_target != NULL) {
		ASSERT(val->cp_target_results != NULL);

		for (i = 0; i < 10; i++)
			ASSERT(*val->cp_target < (1 << 16));

		ASSERT(val->target_error != NULL);

		for (i = 0; i < 7; i++)
			ASSERT((*val->target_error) >= -32768 &&
			       (*val->target_error) < 32768);

		ASSERT(val->delta_qp != NULL);

		for (i = 0; i < 7; i++)
			ASSERT((*val->delta_qp) >= -8 && (*val->delta_qp) < 8);
	}

	(void)val;
}

void _vp8enc_flush_regs(struct reg_values_s *val)
{
	s32 ret = vpu_client_send_reg(val->socket,
				      val->reg_mirror,
				      ASIC_SWREG_AMOUNT);
	VPU_DRV_DBG("_vp8enc_flush_regs\n");

	if (ret)
		VPU_DRV_DBG("_vp8enc_flush_regs fail\n");
	else
		VPU_DRV_DBG("_vp8enc_flush_regs success\n");
}

/*----------------------------------------------------------------------------
-    function name   : _enc_asic_frame_start
-    description     :
-    return type     : void
-    argument        : const void *ewl
-    argument        : reg_values_s * val
-----------------------------------------------------------------------------*/
void _vp8__enc_asic_frame_start(const void *ewl, struct reg_values_s *val)
{
	s32 i;
	u32 *regs = val->reg_mirror;

	VP8__check_register_values(val);

	memset(val->reg_mirror, 0, sizeof(val->reg_mirror));

	/* encoder interrupt */
	SET_REG_VALUE(regs, _h_enc_irq_disable, val->irq_disable);

	/* system configuration */
	if (val->input_image_format < ASIC_INPUT_RGB565)
		/* YUV input */
		regs[2] = val->asic_cfg_reg |
		    ((ENCH1_INPUT_SWAP_16_YUV & (1)) << 14) |
		    ((ENCH1_INPUT_SWAP_32_YUV & (1)) << 2) |
		    (ENCH1_INPUT_SWAP_8_YUV & (1));
	else if (val->input_image_format < ASIC_INPUT_RGB888)
		/* 16-bit RGB input */
		regs[2] = val->asic_cfg_reg |
		    ((ENCH1_INPUT_SWAP_16_RGB16 & (1)) << 14) |
		    ((ENCH1_INPUT_SWAP_32_RGB16 & (1)) << 2) |
		    (ENCH1_INPUT_SWAP_8_RGB16 & (1));
	else
		/* 32-bit RGB input */
		regs[2] = val->asic_cfg_reg |
		    ((ENCH1_INPUT_SWAP_16_RGB32 & (1)) << 14) |
		    ((ENCH1_INPUT_SWAP_32_RGB32 & (1)) << 2) |
		    (ENCH1_INPUT_SWAP_8_RGB32 & (1));

	/* output stream buffer */
	SET_REG_VALUE(regs, _h_enc_base_stream,
		      val->output_strm_base);

	/* _video encoding output buffers and reference picture buffers */
	if (val->coding_type != ASIC_JPEG) {
		SET_REG_VALUE(regs, _h_enc_base_control,
			      val->size_tbl_base);
		SET_REG_VALUE(regs, _h_enc_nal_size_write,
			      val->size_tbl_base != 0);
		SET_REG_VALUE(regs, _h_enc_mv_write,
			      val->mv_output_base != 0);

		SET_REG_VALUE(regs, _h_enc_base_ref_lum,
			      val->internal_image_lum_base_r[0]);
		SET_REG_VALUE(regs, _h_enc_base_ref_chr,
			      val->internal_image_chr_base_r[0]);
		SET_REG_VALUE(regs, _h_enc_base_rec_lum,
			      val->internal_image_lum_base_w);
		SET_REG_VALUE(regs, _h_enc_base_rec_chr,
			      val->internal_image_chr_base_w);
	}

	/* _input picture buffers */
	SET_REG_VALUE(regs, _h_enc_base_in_lum,
		      val->input_lum_base);
	SET_REG_VALUE(regs, _h_enc_base_in_cb,
		      val->input_cb_base);
	SET_REG_VALUE(regs, _h_enc_base_in_cr,
		      val->input_cr_base);

	/* _common control register */
	SET_REG_VALUE(regs, _h_enc_int_timeout,
		      ENCH1_TIMEOUT_INTERRUPT & 1);
	SET_REG_VALUE(regs, _h_enc_int_slice_ready,
		      val->slice_ready_interrupt);
	SET_REG_VALUE(regs, _h_enc_rec_write_disable,
		      val->rec_write_disable);
	SET_REG_VALUE(regs, _h_enc_width, val->mbs_in_row);
	SET_REG_VALUE(regs, _h_enc_height, val->mbs_in_col);
	SET_REG_VALUE(regs, _h_enc_picture_type,
		      val->frame_coding_type);
	SET_REG_VALUE(regs, _h_enc_encoding_mode, val->coding_type);

	/* _preP control */
	SET_REG_VALUE(regs, _h_enc_chr_offset,
		      val->input_chroma_base_offset);
	SET_REG_VALUE(regs, _h_enc_lum_offset,
		      val->input_luma_base_offset);
	SET_REG_VALUE(regs, _h_enc_row_length, val->pixels_on_row);
	SET_REG_VALUE(regs, _h_enc_x_fill, val->x_fill);
	SET_REG_VALUE(regs, _h_enc_y_fill, val->y_fill);
	SET_REG_VALUE(regs, _h_enc_input_format,
		      val->input_image_format);
	SET_REG_VALUE(regs, _h_enc_input_rot,
		      val->input_image_rotation);

	/* _common controls */
	SET_REG_VALUE(regs, _h_enc_cabac_enable, val->enable_cabac);
	SET_REG_VALUE(regs, _h_enc_ip_intra16_favor,
		      val->intra16_favor);
	SET_REG_VALUE(regs, _h_enc_inter_favor, val->inter_favor);
	SET_REG_VALUE(regs, _h_enc_disable_qpmv,
		      val->disable_quarter_pixel_mv);
	SET_REG_VALUE(regs, _h_enc_deblocking, val->filter_disable);
	SET_REG_VALUE(regs, _h_enc_skip_penalty, val->skip_penalty);
	SET_REG_VALUE(regs, _h_enc_split_mv, val->split_mv_mode);
	SET_REG_VALUE(regs, _h_enc_split_penalty16x8,
		      val->split_penalty[0]);
	SET_REG_VALUE(regs, _h_enc_split_penalty8x8,
		      val->split_penalty[1]);
	SET_REG_VALUE(regs, _h_enc_split_penalty8x4,
		      val->split_penalty[2]);
	SET_REG_VALUE(regs, _h_enc_split_penalty4x4,
		      val->split_penalty[3]);
	SET_REG_VALUE(regs, _h_enc_zero_mv_favor,
		      val->zero_mv_favor_div2);

	/* H.264 specific control */
	if (val->coding_type == ASIC_H264) {
		SET_REG_VALUE(regs, _h_enc_pic_init_qp,
			      val->pic_init_qp);
		SET_REG_VALUE(regs, _h_enc_slice_alpha,
			      val->slice_alpha_offset & mask_4b);
		SET_REG_VALUE(regs, _h_enc_slice_beta,
			      val->slice_beta_offset & mask_4b);
		SET_REG_VALUE(regs, _h_enc_chroma_qp,
			      val->chroma_qp_index_offset & mask_5b);
		SET_REG_VALUE(regs, _h_enc_idr_pic_id,
			      val->idr_pic_id);
		SET_REG_VALUE(regs, _h_enc_constr_ip,
			      val->constrained_intra_prediction);

		SET_REG_VALUE(regs, _h_enc_pps_id, val->pps_id);
		SET_REG_VALUE(regs, _h_enc_ip_prev_mode_favor,
			      val->prev_mode_favor);

		SET_REG_VALUE(regs, _h_enc_slice_size,
			      val->slice_size_mb_rows);
		SET_REG_VALUE(regs, _h_enc_transform8x8,
			      val->transform8x8_mode);
		SET_REG_VALUE(regs, _h_enc_cabac_init_idc,
			      val->cabac_init_idc);
		SET_REG_VALUE(regs, _h_enc_inter4_restrict,
			      val->h264_inter4x4_disabled);
		SET_REG_VALUE(regs, _h_enc_stream_mode,
			      val->h264_strm_mode);
		SET_REG_VALUE(regs, _h_enc_frame_num,
			      val->frame_num);

		SET_REG_VALUE(regs, _h_enc_mad_qp_delta,
			      val->mad_qp_delta & mask_4b);
		SET_REG_VALUE(regs, _h_enc_mad_threshold,
			      val->mad_threshold);
	}

	/* JPEG specific control */
	if (val->coding_type == ASIC_JPEG) {
		SET_REG_VALUE(regs, _h_enc_jpeg_mode,
			      val->jpeg_mode);
		SET_REG_VALUE(regs, _h_enc_jpeg_slice,
			      val->jpeg_slice_enable);
		SET_REG_VALUE(regs, _h_enc_jpeg_rst_int,
			      val->jpeg_restart_interval);
		SET_REG_VALUE(regs, _h_enc_jpeg_rst,
			      val->jpeg_restart_marker);
	}

	/* stream buffer limits */
	SET_REG_VALUE(regs, _h_enc_strm_hdr_rem1,
		      val->strm_start_msb);
	SET_REG_VALUE(regs, _h_enc_strm_hdr_rem2,
		      val->strm_start_lsb);
	SET_REG_VALUE(regs, _h_enc_strm_buf_limit,
		      val->output_strm_size);

	/* video encoding rate control regs 0x6C - 0x90,
	 * different register definitions for VP8 and H.264 */
	if (val->coding_type != ASIC_JPEG) {
		if (val->coding_type == ASIC_VP8) {
			SET_REG_VALUE(regs, _h_enc_base_ref_lum2,
				      val->internal_image_lum_base_r[1]);
			SET_REG_VALUE(regs, _h_enc_base_ref_chr2,
				      val->internal_image_chr_base_r[1]);

			SET_REG_VALUE(regs, _h_enc_vp8_y1_quant_dc,
				      val->qpY1_quant_dc[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_y1_quant_ac,
				      val->qpY1_quant_ac[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_y2_quant_dc,
				      val->qpY2_quant_dc[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_y2_quant_ac,
				      val->qpY2_quant_ac[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_ch_quant_dc,
				      val->qp_ch_quant_dc[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_ch_quant_ac,
				      val->qp_ch_quant_ac[0]);

			SET_REG_VALUE(regs, _h_enc_vp8_y1_zbin_dc,
				      val->qpY1_zbin_dc[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_y1_zbin_ac,
				      val->qpY1_zbin_ac[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_y2_zbin_dc,
				      val->qpY2_zbin_dc[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_y2_zbin_ac,
				      val->qpY2_zbin_ac[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_ch_zbin_dc,
				      val->qp_ch_zbin_dc[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_ch_zbin_ac,
				      val->qp_ch_zbin_ac[0]);

			SET_REG_VALUE(regs, _h_enc_vp8_y1_round_dc,
				      val->qpY1_round_dc[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_y1_round_ac,
				      val->qpY1_round_ac[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_y2_round_dc,
				      val->qpY2_round_dc[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_y2_round_ac,
				      val->qpY2_round_ac[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_ch_round_dc,
				      val->qp_ch_round_dc[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_ch_round_ac,
				      val->qp_ch_round_ac[0]);

			SET_REG_VALUE(regs, _h_enc_vp8_y1_dequant_dc,
				      val->qpY1_dequant_dc[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_y1_dequant_ac,
				      val->qpY1_dequant_ac[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_y2_dequant_dc,
				      val->qpY2_dequant_dc[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_y2_dequant_ac,
				      val->qpY2_dequant_ac[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_ch_dequant_dc,
				      val->qp_ch_dequant_dc[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_ch_dequant_ac,
				      val->qp_ch_dequant_ac[0]);

			SET_REG_VALUE(regs, _h_enc_vp8_mv_ref_idx,
				      val->mv_ref_idx[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_mv_ref_idx2,
				      val->mv_ref_idx[1]);
			SET_REG_VALUE(regs, _h_enc_vp8_ref2_enable,
				      val->ref2_enable);

			SET_REG_VALUE(regs, _h_enc_vp8_bool_enc_value,
				      val->bool_enc_value);
			SET_REG_VALUE(regs, _h_enc_vp8_bool_enc_value_bits,
				      val->bool_enc_value_bits);
			SET_REG_VALUE(regs, _h_enc_vp8_bool_enc_range,
				      val->bool_enc_range);

			SET_REG_VALUE(regs, _h_enc_vp8_filter_level,
				      val->filter_level[0]);
			SET_REG_VALUE(regs, _h_enc_vp8_golden_penalty,
				      val->golden_penalty);
			SET_REG_VALUE(regs, _h_enc_vp8_filter_sharpness,
				      val->filter_sharpness);
			SET_REG_VALUE(regs, _h_enc_vp8_dct_partition_count,
				      val->dct_partitions);
		} else {
			/* H.264 */
			SET_REG_VALUE(regs, _h_enc_qp, val->qp);
			SET_REG_VALUE(regs, _h_enc_max_qp, val->qp_max);
			SET_REG_VALUE(regs, _h_enc_min_qp, val->qp_min);
			SET_REG_VALUE(regs, _h_enc_cp_dist,
				      val->cp_distance_mbs);

			if (val->cp_target != NULL) {
				SET_REG_VALUE(regs, _h_enc_cp1_word_target,
					      val->cp_target[0]);
				SET_REG_VALUE(regs, _h_enc_cp2_word_target,
					      val->cp_target[1]);
				SET_REG_VALUE(regs, _h_enc_cp3_word_target,
					      val->cp_target[2]);
				SET_REG_VALUE(regs, _h_enc_cp4_word_target,
					      val->cp_target[3]);
				SET_REG_VALUE(regs, _h_enc_cp5_word_target,
					      val->cp_target[4]);
				SET_REG_VALUE(regs, _h_enc_cp6_word_target,
					      val->cp_target[5]);
				SET_REG_VALUE(regs, _h_enc_cp7_word_target,
					      val->cp_target[6]);
				SET_REG_VALUE(regs, _h_enc_cp8_word_target,
					      val->cp_target[7]);
				SET_REG_VALUE(regs, _h_enc_cp9_word_target,
					      val->cp_target[8]);
				SET_REG_VALUE(regs, _h_enc_cp10_word_target,
					      val->cp_target[9]);

				SET_REG_VALUE(regs, _h_enc_cp_word_error1,
					      val->target_error[0] & mask_16b);
				SET_REG_VALUE(regs, _h_enc_cp_word_error2,
					      val->target_error[1] & mask_16b);
				SET_REG_VALUE(regs, _h_enc_cp_word_error3,
					      val->target_error[2] & mask_16b);
				SET_REG_VALUE(regs, _h_enc_cp_word_error4,
					      val->target_error[3] & mask_16b);
				SET_REG_VALUE(regs, _h_enc_cp_word_error5,
					      val->target_error[4] & mask_16b);
				SET_REG_VALUE(regs, _h_enc_cp_word_error6,
					      val->target_error[5] & mask_16b);

				SET_REG_VALUE(regs, _h_enc_cp_delta_qp1,
					      val->delta_qp[0] & mask_4b);
				SET_REG_VALUE(regs, _h_enc_cp_delta_qp2,
					      val->delta_qp[1] & mask_4b);
				SET_REG_VALUE(regs, _h_enc_cp_delta_qp3,
					      val->delta_qp[2] & mask_4b);
				SET_REG_VALUE(regs, _h_enc_cp_delta_qp4,
					      val->delta_qp[3] & mask_4b);
				SET_REG_VALUE(regs, _h_enc_cp_delta_qp5,
					      val->delta_qp[4] & mask_4b);
				SET_REG_VALUE(regs, _h_enc_cp_delta_qp6,
					      val->delta_qp[5] & mask_4b);
				SET_REG_VALUE(regs, _h_enc_cp_delta_qp7,
					      val->delta_qp[6] & mask_4b);
			}
		}
	}

	/* _stream start offset */
	SET_REG_VALUE(regs, _h_enc_start_offset, val->first_free_bit);

	/* _stabilization */
	if (val->coding_type != ASIC_JPEG) {
		SET_REG_VALUE(regs, _h_enc_base_next_lum,
			      val->vs_next_luma_base);
		SET_REG_VALUE(regs, _h_enc_stab_mode, val->vs_mode);
	}

	SET_REG_VALUE(regs, _h_enc_dmv_penalty4p, val->diff_mv_penalty[0]);
	SET_REG_VALUE(regs, _h_enc_dmv_penalty1p, val->diff_mv_penalty[1]);
	SET_REG_VALUE(regs, _h_enc_dmv_penalty_qp, val->diff_mv_penalty[2]);

	SET_REG_VALUE(regs, _h_enc_base_cabac_ctx, val->cabac_ctx_base);
	SET_REG_VALUE(regs, _h_enc_base_mv_write, val->mv_output_base);

	SET_REG_VALUE(regs, _h_enc_rgb_coeff_a,
		      val->color_conversion_coeff_a & mask_16b);
	SET_REG_VALUE(regs, _h_enc_rgb_coeff_b,
		      val->color_conversion_coeff_b & mask_16b);
	SET_REG_VALUE(regs, _h_enc_rgb_coeff_c,
		      val->color_conversion_coeff_c & mask_16b);
	SET_REG_VALUE(regs, _h_enc_rgb_coeff_e,
		      val->color_conversion_coeff_e & mask_16b);
	SET_REG_VALUE(regs, _h_enc_rgb_coeff_f,
		      val->color_conversion_coeff_f & mask_16b);

	SET_REG_VALUE(regs, _h_enc_r_mask_msb,
		      val->r_mask_msb & mask_5b);
	SET_REG_VALUE(regs, _h_enc_g_mask_msb,
		      val->g_mask_msb & mask_5b);
	SET_REG_VALUE(regs, _h_enc_b_mask_msb,
		      val->b_mask_msb & mask_5b);

	SET_REG_VALUE(regs, _h_enc_cir_start, val->cir_start);
	SET_REG_VALUE(regs, _h_enc_cir_interval, val->cir_interval);

	SET_REG_VALUE(regs, _h_enc_intra_area_left, val->intra_area_left);
	SET_REG_VALUE(regs, _h_enc_intra_area_right, val->intra_area_right);
	SET_REG_VALUE(regs, _h_enc_intra_area_top, val->intra_area_top);
	SET_REG_VALUE(regs, _h_enc_intra_area_bottom, val->intra_area_bottom);
	SET_REG_VALUE(regs, _h_enc_roi1_left, val->roi1_left);
	SET_REG_VALUE(regs, _h_enc_roi1_right, val->roi1_right);
	SET_REG_VALUE(regs, _h_enc_roi1_top, val->roi1_top);
	SET_REG_VALUE(regs, _h_enc_roi1_bottom, val->roi1_bottom);

	SET_REG_VALUE(regs, _h_enc_roi2_left, val->roi2_left);
	SET_REG_VALUE(regs, _h_enc_roi2_right, val->roi2_right);
	SET_REG_VALUE(regs, _h_enc_roi2_top, val->roi2_top);
	SET_REG_VALUE(regs, _h_enc_roi2_bottom, val->roi2_bottom);

	/* H.264 specific */
	if (val->coding_type == ASIC_H264) {
		/* _limit ROI delta Q_ps so that ROI area QP is always >= 0.
		 * ASIC doesn't check this. */
		SET_REG_VALUE(regs, _h_enc_roi1_delta_qp,
			      MIN(val->qp, val->roi1_delta_qp));
		SET_REG_VALUE(regs, _h_enc_roi2_delta_qp,
			      MIN(val->qp, val->roi2_delta_qp));

		SET_REG_VALUE(regs, _h_enc_intra_slice_map1,
			      val->intra_slice_map1);
		SET_REG_VALUE(regs, _h_enc_intra_slice_map2,
			      val->intra_slice_map2);
		SET_REG_VALUE(regs, _h_enc_intra_slice_map3,
			      val->intra_slice_map3);

		/* MVC */
		SET_REG_VALUE(regs, _h_enc_mvc_anchor_pic_flag,
			      val->mvc_anchor_pic_flag);
		SET_REG_VALUE(regs, _h_enc_mvc_priority_id,
			      val->mvc_priority_id);
		SET_REG_VALUE(regs, _h_enc_mvc_view_id, val->mvc_view_id);
		SET_REG_VALUE(regs, _h_enc_mvc_temporal_id,
			      val->mvc_temporal_id);
		SET_REG_VALUE(regs, _h_enc_mvc_inter_view_flag,
			      val->mvc_inter_view_flag);
	}

	/* VP8 specific */
	if (val->coding_type == ASIC_VP8) {
		SET_REG_VALUE(regs, _h_enc_base_partition1,
			      val->partition_base[0]);
		SET_REG_VALUE(regs, _h_enc_base_partitirk,
			      val->partition_base[1]);
		SET_REG_VALUE(regs, _h_enc_base_vp8_prob_count,
			      val->prob_count_base);

		SET_REG_VALUE(regs, _h_enc_vp8_mode0_penalty,
			      val->intra_mode_penalty[0]);
		SET_REG_VALUE(regs, _h_enc_vp8_mode1_penalty,
			      val->intra_mode_penalty[1]);
		SET_REG_VALUE(regs, _h_enc_vp8_mode2_penalty,
			      val->intra_mode_penalty[2]);
		SET_REG_VALUE(regs, _h_enc_vp8_mode3_penalty,
			      val->intra_mode_penalty[3]);

		SET_REG_VALUE(regs, _h_enc_vp8_bmode0_penalty,
			      val->intra_bmode_penalty[0]);
		SET_REG_VALUE(regs, _h_enc_vp8_bmode1_penalty,
			      val->intra_bmode_penalty[1]);
		SET_REG_VALUE(regs, _h_enc_vp8_bmode2_penalty,
			      val->intra_bmode_penalty[2]);
		SET_REG_VALUE(regs, _h_enc_vp8_bmode3_penalty,
			      val->intra_bmode_penalty[3]);
		SET_REG_VALUE(regs, _h_enc_vp8_bmode4_penalty,
			      val->intra_bmode_penalty[4]);
		SET_REG_VALUE(regs, _h_enc_vp8_bmode5_penalty,
			      val->intra_bmode_penalty[5]);
		SET_REG_VALUE(regs, _h_enc_vp8_bmode6_penalty,
			      val->intra_bmode_penalty[6]);
		SET_REG_VALUE(regs, _h_enc_vp8_bmode7_penalty,
			      val->intra_bmode_penalty[7]);
		SET_REG_VALUE(regs, _h_enc_vp8_bmode8_penalty,
			      val->intra_bmode_penalty[8]);
		SET_REG_VALUE(regs, _h_enc_vp8_bmode9_penalty,
			      val->intra_bmode_penalty[9]);

		SET_REG_VALUE(regs, _h_enc_vp8_segment_enable,
			      val->segment_enable);
		SET_REG_VALUE(regs, _h_enc_vp8_segment_map_update,
			      val->segment_map_update);
		SET_REG_VALUE(regs, _h_enc_base_vp8_segment_map,
			      val->segment_map_base);

		for (i = 0; i < 3; i++) {
			int reg_end = _h_enc_vp8_seg2_y1_quant_dc;
			int reg_start = _h_enc_vp8_seg1_y1_quant_dc;
			s32 off = (reg_end - reg_start) * i;
			SET_REG_VALUE(regs, _h_enc_vp8_seg1_y1_quant_dc + off,
				      val->qpY1_quant_dc[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1_y1_quant_ac + off,
				      val->qpY1_quant_ac[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1Y2_quant_dc + off,
				      val->qpY2_quant_dc[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1Y2_quant_ac + off,
				      val->qpY2_quant_ac[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1_ch_quant_dc + off,
				      val->qp_ch_quant_dc[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1_ch_quant_ac + off,
				      val->qp_ch_quant_ac[i + 1]);

			SET_REG_VALUE(regs, _h_enc_vp8_seg1Y1_zbin_dc + off,
				      val->qpY1_zbin_dc[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1Y1_zbin_ac + off,
				      val->qpY1_zbin_ac[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1Y2_zbin_dc + off,
				      val->qpY2_zbin_dc[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1Y2_zbin_ac + off,
				      val->qpY2_zbin_ac[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1_ch_zbin_dc + off,
				      val->qp_ch_zbin_dc[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1_ch_zbin_ac + off,
				      val->qp_ch_zbin_ac[i + 1]);

			SET_REG_VALUE(regs, _h_enc_vp8_seg1Y1_round_dc + off,
				      val->qpY1_round_dc[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1Y1_round_ac + off,
				      val->qpY1_round_ac[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1Y2_round_dc + off,
				      val->qpY2_round_dc[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1Y2_round_ac + off,
				      val->qpY2_round_ac[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1_ch_round_dc + off,
				      val->qp_ch_round_dc[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1_ch_round_ac + off,
				      val->qp_ch_round_ac[i + 1]);

			SET_REG_VALUE(regs, _h_enc_vp8_seg1Y1_dequant_dc + off,
				      val->qpY1_dequant_dc[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1Y1_dequant_ac + off,
				      val->qpY1_dequant_ac[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1Y2_dequant_dc + off,
				      val->qpY2_dequant_dc[i + 1]);
			SET_REG_VALUE(regs, _h_enc_vp8_seg1Y2_dequant_ac + off,
				      val->qpY2_dequant_ac[i + 1]);
			SET_REG_VALUE(regs,
				      _h_enc_vp8_seg1_ch_dequant_dc + off,
				      val->qp_ch_dequant_dc[i + 1]);
			SET_REG_VALUE(regs,
				      _h_enc_vp8_seg1_ch_dequant_ac + off,
				      val->qp_ch_dequant_ac[i + 1]);

			SET_REG_VALUE(regs, _h_enc_vp8_seg1_filter_level + off,
				      val->filter_level[i + 1]);
		}

		SET_REG_VALUE(regs, _h_enc_vp8_lf_ref_delta0,
			      val->lf_ref_delta[0] & mask_7b);
		SET_REG_VALUE(regs, _h_enc_vp8_lf_ref_delta1,
			      val->lf_ref_delta[1] & mask_7b);
		SET_REG_VALUE(regs, _h_enc_vp8_lf_ref_delta2,
			      val->lf_ref_delta[2] & mask_7b);
		SET_REG_VALUE(regs, _h_enc_vp8_lf_ref_delta3,
			      val->lf_ref_delta[3] & mask_7b);
		SET_REG_VALUE(regs, _h_enc_vp8_lf_mode_delta0,
			      val->lf_mode_delta[0] & mask_7b);
		SET_REG_VALUE(regs, _h_enc_vp8_lf_mode_delta1,
			      val->lf_mode_delta[1] & mask_7b);
		SET_REG_VALUE(regs, _h_enc_vp8_lf_mode_delta2,
			      val->lf_mode_delta[2] & mask_7b);
		SET_REG_VALUE(regs, _h_enc_vp8_lf_mode_delta3,
			      val->lf_mode_delta[3] & mask_7b);
	}
#ifdef ASIC_WAVE_TRACE_TRIGGER
	if (val->vop_count++ == get_trigger_point()) {
		/* logic analyzer triggered by writing to the ID reg */
		_ewl_write_reg(ewl, 0x00, ~0);
	}
#endif

	/* _write reg_mirror to registers, 0x4 to 0xF8 */
	/*{
	   s32 i;

	   for(i = 1; i <= 62; i++)
	   EWL_write_reg(ewl, HSWREG(i), regs[i]);*/

	   /*swreg[64]=0x100 to swreg[95]=0x17C, VP8 regs */
	   /*for(i = 64; i <= 95; i++)
	   EWL_write_reg(ewl, HSWREG(i), regs[i]);
	   } */

	{
		s32 i = 0;

		/* _write DMV penalty tables to regs */
		for (i = 0; i < 128; i += 4) {
			/* swreg[96]=0x180 to swreg[127]=0x1FC */
			regs[96 + (i / 4)] =
			    ((val->dmv_penalty[i] << 24) |
			     (val->dmv_penalty[i + 1] << 16) |
			     (val->dmv_penalty[i + 2] << 8) |
			     (val->dmv_penalty[i + 3]));
		}
		for (i = 0; i < 128; i += 4) {
			/* swreg[128]=0x200 to swreg[159]=0x27C */
			regs[128 + (i / 4)] =
			    ((val->dmv_qpel_penalty[i] << 24) |
			     (val->dmv_qpel_penalty[i + 1] << 16) |
			     (val->dmv_qpel_penalty[i + 2] << 8) |
			     (val->dmv_qpel_penalty[i + 3]));
		}
	}

	/*{
	   s32 i = 0;
		*/
	   /* _write DMV penalty tables to regs */
	   /*for(i = 0; i < 128; i += 4)
	   {*/
	   /* swreg[96]=0x180 to swreg[127]=0x1FC */
	   /*EWL_write_reg(ewl, HSWREG(96 + (i/4)),
	   (val->dmv_penalty[i    ] << 24) |
	   (val->dmv_penalty[i + 1] << 16) |
	   (val->dmv_penalty[i + 2] << 8) |
	   (val->dmv_penalty[i + 3]));
	   }
	   for(i = 0; i < 128; i += 4)
	   {*/
	   /* swreg[128]=0x200 to swreg[159]=0x27C /*/
	   /*EWL_write_reg(ewl, HSWREG(128 + (i/4)),
	   (val->dmv_qpel_penalty[i    ] << 24) |
	   (val->dmv_qpel_penalty[i + 1] << 16) |
	   (val->dmv_qpel_penalty[i + 2] << 8) |
	   (val->dmv_qpel_penalty[i + 3]));
	   }*/

	   /* swreg[160]=0x280 to swreg[163]=0x28C, VP8 regs */
	   /*for(i = 160; i <= 163; i++)
	   EWL_write_reg(ewl, HSWREG(i), regs[i]);
	   } */

#ifdef TRACE_REGS
	_enc_trace_regs(ewl, 0, 0);
#endif

	/* _register with enable bit is written last */
	regs[14] |= ASIC_STATUS_ENABLE;

	/*EWL_enableHW(ewl, HSWREG(14), regs[14]);*/
	_vp8enc_flush_regs(val);
}

/*----------------------------------------------------------------------------
-----------------------------------------------------------------------------*/
void VP8__enc_asic_frame_continue(const void *ewl, struct reg_values_s *val)
{
	/* clear status bits, clear IRQ => HW restart */
	u32 status = val->reg_mirror[1];

	status &= (~ASIC_STATUS_ALL);
	status &= ~ASIC_IRQ_LINE;

	val->reg_mirror[1] = status;

	/*_check_register_values(val); */

	/* _write only registers which may be updated mid frame */
	/*EWL_write_reg(ewl, HSWREG(24), (val->rlc_limit_space / 2));*/
	val->reg_mirror[24] = val->rlc_limit_space / 2;

	val->reg_mirror[5] = val->rlc_base;
	/*EWL_write_reg(ewl, HSWREG(5), val->reg_mirror[5]);*/

#ifdef TRACE_REGS
	_enc_trace_regs(ewl, 0,
			_enc_asic_get_register_value(ewl, val->reg_mirror,
						     _h_enc_mb_count));
#endif

	/* _register with status bits is written last */
	/*EWL_enableHW(ewl, HSWREG(1), val->reg_mirror[1]);*/
}

/*----------------------------------------------------------------------------
-----------------------------------------------------------------------------*/
void VP8__enc_asic_get_registers(const void *ewl, struct reg_values_s *val)
{
	/* HW output stream size, bits to bytes */
	val->output_strm_size =
	    VP8__enc_asic_get_register_value(ewl, val->reg_mirror,
					     _h_enc_strm_buf_limit) / 8;

	if (val->coding_type != ASIC_JPEG && val->cp_target != NULL) {
		/* video coding with MB rate control ON */
		u32 i;
		u32 cpt_prev = 0;
		u32 overflow = 0;

		for (i = 0; i < 10; i++) {
			u32 cpt;

			/* checkpoint result div32 */
			cpt = VP8__enc_asic_get_register_value
				(ewl, val->reg_mirror,
				 (enum reg_name)(_h_enc_cp1_word_target + i)) *
			      32;

			/* detect any overflow, overflow div32 is
			   65536 => overflow at 21 bits */
			if (cpt < cpt_prev)
				overflow += (1 << 21);
			cpt_prev = cpt;

			val->cp_target_results[i] = cpt + overflow;
		}
	}

	/* QP sum div2 */
	val->qp_sum =
	    VP8__enc_asic_get_register_value(ewl, val->reg_mirror,
					     _h_enc_qp_sum) * 2;

	/* MAD MB count */
	val->mad_count =
	    VP8__enc_asic_get_register_value(ewl, val->reg_mirror,
					     _h_enc_mad_count);

	/* _non-zero coefficient count */
	val->rlc_count =
	    VP8__enc_asic_get_register_value(ewl, val->reg_mirror,
					     _h_enc_rlc_sum) * 4;

	/* get stabilization results if needed */
	if (val->vs_mode != 0) {
		/*s32 i;

		   for(i = 40; i <= 50; i++)
		   {
		   val->reg_mirror[i] = EWL_read_reg(ewl, HSWREG(i));
		   } */
	}
#ifdef TRACE_REGS
	_enc_trace_regs(ewl, 1,
			_enc_asic_get_register_value(ewl, val->reg_mirror,
						     _h_enc_mb_count));
#endif
}

/*----------------------------------------------------------------------------
-----------------------------------------------------------------------------*/
void _vp8__enc_asic_stop(const void *ewl)
{
	/*EWL_disableHW(ewl, HSWREG(14), 0);*/
}

/*----------------------------------------------------------------------------
-----------------------------------------------------------------------------*/
u32 _vp8__enc_asic_get_status(struct reg_values_s *val)
{
	return val->reg_mirror[1];	/*EWL_read_reg(ewl, HSWREG(1));*/
}
