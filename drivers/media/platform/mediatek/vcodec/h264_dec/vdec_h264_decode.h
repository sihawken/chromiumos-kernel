/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: PC Chen <pc.chen@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef _VDEC_H264_DECODE_
#define _VDEC_H264_DECODE_

#include "mtk_vcodec_util.h"

#include "vdec_drv_base.h"
#include "vdec_h264_if.h"
#include "vdec_h264_header.h"
#include "vdec_h264_vpu.h"

#define MAX_H264_SPS_COUNT		32
#define MAX_H264_PPS_COUNT		256
#define HDR_PARSING_BUF_SZ		1024

#define MAX_H264_WIDTH			4096
#define MAX_H264_HEIGHT			2176
#define MIN_H264_WIDTH			64
#define MIN_H264_HEIGHT			64
#define MAX_H264_FRM_SZ			(MAX_H264_WIDTH * MAX_H264_HEIGHT)

#define NON_IDR_SLICE			0x01
#define IDR_SLICE			0x05
#define H264_SEI			0x06
#define H264_SPS			0x07
#define H264_PPS			0x08
#define H264_AUD			0x09
#define H264_END_SEQ			0x0A
#define H264_PREFIX_NAL			0x0E
#define H264_SUB_SPS			0x0F
#define H264_SLICE_EXT			0x14

/* Slice_type */
#define H264_P_SLICE			0
#define H264_B_SLICE			1
#define H264_I_SLICE			2
#define H264_SP_SLICE			3
#define H264_SI_SLICE			4
#define H264_P_SLICE_ALL		5
#define H264_B_SLICE_ALL		6
#define H264_I_SLICE_ALL		7
#define H264_SP_SLICE_ALL		8
#define H264_SI_SLICE_ALL		9
#define H264_SLICE_TYPE_MAX		10

#define VDEC_FB_ID_UNKNOWN		0xFF

/* AVC Profile IDC definitions */
#define BASELINE_PROFILE		66
#define MAIN_PROFILE			77
#define EXTENDED_PROFILE		88
#define FREXT_HP_PROFILE		100
#define FREXT_HI10P_PROFILE		110
#define FREXT_HI422_PROFILE		122
#define FREXT_HI444_PROFILE		244
#define FREXT_CAVLC444_PROFILE		44
#define SCALABLE_BASELINE_PROFILE	83
#define SCALABLE_HIGH_PROFILE		86
#define MULTIVIEW_HIGH_PROFILE		118
#define MULTIVIEW_STEREO_HIGH_PROFILE	128

#define YUV400				0
#define YUV420				1
#define YUV422				2
#define YUV444				3

#define H264_MAX_FB_NUM			17
#define H264_MAX_REF_PIC_LIST_NUM	3
#define H264_DPB_FBUF_UNKNOWN		0xFF
#define H264_FRM_IDX_UNKNOWN		0xFFFFFFFF
#define H264_FRM_NUM_UNKNOWN		0xFFFFFFFF
#define H264_FRM_NUM_WRAP_UNKNOWN	0x7FFFFFFF
#define H264_MAX_POC			0x7FFFFFFF
#define H264_MIN_POC			0x80000001
#define H264_MAX_PIC_NUM		0xEFFFFFFF

#define H264_MAX_SPS_NUM		32
#define H264_MAX_PPS_NUM		256

#define H264_MAX_REF_LIST_NUM		6

#define START_CODE			0x00000001

#define DEC_FLAG_CHG_FBUF		(0x1U << 0)

#define NO_PIC				0
#define TOP_FIELD			1
#define BOT_FIELD			2
#define FRAME				3
#define TOP_BOTTOM_FIELD		4

#define IS_REF_PIC(arg) ((arg) > 0)
#define IS_IDR_PIC(arg) ((arg) == IDR_SLICE)
#define IS_FRM_PIC(arg) ((arg) == FRAME)
#define IS_TOP_FLD(arg) ((arg) == TOP_FIELD)
#define IS_BOT_FLD(arg) ((arg) == BOT_FIELD)
#define IS_S_REF(arg)	((arg) == SREF_PIC)
#define IS_L_REF(arg)	((arg) == LREF_PIC)

#define IS_I_SLICE(type)				\
	((type == H264_I_SLICE) ||			\
	 (type == H264_SI_SLICE) ||			\
	 (type == H264_I_SLICE_ALL))

#define IS_P_SLICE(type)				\
	((type == H264_P_SLICE) ||			\
	 (type == H264_SP_SLICE) ||			\
	 (type == H264_P_SLICE_ALL))

#define IS_B_SLICE(type)				\
	((type == H264_B_SLICE) ||			\
	 (type == H264_B_SLICE_ALL))

enum h264_dbp_size {
	H264_LEVEL_1_0 = 10,
	H264_LEVEL_1_b = 9,
	H264_LEVEL_1_1 = 11,
	H264_LEVEL_1_2 = 12,
	H264_LEVEL_1_3 = 13,
	H264_LEVEL_2_0 = 20,
	H264_LEVEL_2_1 = 21,
	H264_LEVEL_2_2 = 22,
	H264_LEVEL_3_0 = 30,
	H264_LEVEL_3_1 = 31,
	H264_LEVEL_3_2 = 32,
	H264_LEVEL_4_0 = 40,
	H264_LEVEL_4_1 = 41,
	H264_LEVEL_5_0 = 50,
	H264_LEVEL_5_1 = 51,
};

enum h264_rpic_list {
	H264_P_SREF_TFLD = 0,
	H264_P_SREF_BFLD = 1,
	H264_B0_SREF_TFLD = 2,
	H264_B0_SREF_BFLD = 3,
	H264_B1_SREF_TFLD = 4,
	H264_B1_SREF_BFLD = 5,
	H264_P_LREF_TFLD = 6,
	H264_P_LREF_BFLD = 7,
	H264_B_LREF_TFLD = 8,
	H264_B_LREF_BFLD = 9,
};

enum h264_fb_status {
	FB_STATUS_NULL = 0,
	FB_STATUS_DECODING,
	FB_STATUS_DISPLAY,
	FB_STATUS_REFERNEC,
	FB_STATUS_FREE
};

struct h264_fb_list {
	int poc;
	enum h264_fb_status buf_status;
	struct vdec_fb *fb;
};

struct vdec_h264_inst {
	int ctx_id;
	void *ctx;
	struct platform_device *dev;

	struct sps_data *cur_sps;
	struct pps_data *cur_pps;
	struct sps_data *m_sps[MAX_H264_SPS_COUNT];
	struct pps_data *m_pps[MAX_H264_PPS_COUNT];

	struct pic_info pic;
	struct dec_prm *prm;
	struct fbuf_info fbi[H264_MAX_FB_NUM];

	struct ref_pic_list m_rl[H264_MAX_REF_LIST_NUM];
	struct p_ref_prm p_ref;
	struct b_ref_prm b_ref;

	struct h264_fb_list fb_list[H264_MAX_FB_NUM];
	struct h264_fb_list fb_list_free[H264_MAX_FB_NUM];
	struct h264_fb_list fb_list_disp[H264_MAX_FB_NUM];

	struct vdec_ringbuf *cur_bs;
	struct vdec_fb *cur_fb;
	struct vdec_ringbuf cur_bitstrm;

	unsigned int multiple_slice_count;
	unsigned int buf_offset;
	unsigned int buf_aacum;
	unsigned int dpb_sz;

	struct mtk_vcodec_mem pred_buf;
	struct mtk_vcodec_mem m_mvbuf[H264_MAX_FB_NUM];
	struct mtk_vcodec_mem pp_buf;
	struct mtk_vcodec_mem ld_buf;

	bool last_pic_flag;
	bool flush_all_flag;
	bool seek_mode_flag;
	struct vdec_set_dec_mode dec_mode;
	unsigned int num_ref_frames;
	unsigned int num_nalu;
	unsigned int num_queued_fb;

	struct vdec_h264_vpu_inst vpu;
};

int vdec_h264_open(struct vdec_h264 *h, unsigned char *bs_buf,
		   unsigned int buf_sz, unsigned int bs_pa,
		   unsigned long *h_inst);
int vdec_h264_destroy(unsigned long h_inst);
int vdec_h264_get_seq(unsigned long h_inst, struct vdec_seq_info *seq);
int vdec_h264_decode(unsigned long h_inst, bool nal_start_code,
		     unsigned char *buf, unsigned int buf_sz,
		     struct vdec_ringbuf *bs, struct vdec_fb *fb);
int vdec_h264_get_disp_fb(unsigned long h_inst, struct vdec_fb **pp_fb);
int vdec_h264_get_free_fb(unsigned long h_inst, struct vdec_fb **pp_fb);
int vdec_h264_get_para(unsigned long h_inst, enum vdec_get_type type,
		       void *in, void *out);
int vdec_h264_set_para(unsigned long h_inst, enum vdec_get_type type,
		       void *in);
int vdec_h264_get_fb_count(unsigned long h_inst);

#endif
