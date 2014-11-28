/*
 * Rockchip RK3288 VPU codec decoder driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Herman Chen <herman.chen@rock-chips.com>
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

#ifndef _RK3288_VDPU_HW_
#define _RK3288_VDPU_HW_

#include <linux/types.h>
#include <linux/v4l2-controls.h>

#include "rk3288_vpu_common.h"

/* picture type */
enum DPB_PIC_TYPE {
	PIC_TOP 		= 0,
	PIC_BOT 		= 1,
	PIC_FRAME		= 2,
};

/* picture status */
enum DPB_PIC_STATUS {
	PIC_EMPTY		= 0x0,	/* invalid or undecoded status */
	PIC_UNUSED		= 0x1,	/* valid but unreferenced status */
	PIC_SHORT_TERM		= 0x2,	/* valid and used as short term referenced */
	PIC_LONG_TERM		= 0x3,	/* valid and used as long  term referenced */
	PIC_NON_EXISTING	= 0x4,	/* valid but in frame gap, can not display */
};

/* in one dpb entry it may contains two fields */
struct rk3288_vpu_h264_dpb_entry {
	enum DPB_PIC_STATUS status[2];
	u16 frame_num;
	u16 pic_num;
	u16 top_field_order_cnt;
	u16 bottom_field_order_cnt;
	dma_addr_t addr;
	size_t size;
};

/*
 * rk3288 platform special parameter which is not included in v4l2-controls.h
 */
struct rk3288_vpu_264_dec_priv_data {
	u32 poc_stream_len;
	u8 have_start_code;
};

struct rk3288_vpu_h264_dec_param {
	u32 num_slices;
	u8 idr_pic_flag;
	u8 nal_ref_idc;
	struct rk3288_vpu_h264_dpb_entry dpb[16];
	struct rk3288_vpu_264_dec_priv_data priv;
};

#define CABAC_INIT_BUFFER_SIZE		3680
#define SCALING_LIST_SIZE		6*16+2*64
#define POC_BUFFER_SIZE			34*4

/* data struct for private buffer data */
struct rk3288_vpu_264_dec_priv_tbl {
	u8 cabac_table[CABAC_INIT_BUFFER_SIZE];
	u8 poc[POC_BUFFER_SIZE];
	u8 scaling_list[SCALING_LIST_SIZE];
};

struct rk3288_vpu_h264_dec_run_data {
	struct v4l2_ctrl_h264_sps *sps;
	struct v4l2_ctrl_h264_pps *pps;
	struct v4l2_ctrl_h264_scaling_matrix *scaling_matrix;
	struct v4l2_ctrl_h264_slice_param *slice_param;

	/* source stream buffer */
	dma_addr_t src_buf;
	size_t src_size;

	/*
	   destination picture buffer, it contains three parts:
	   luma           - size: width * height
	   chroma         - size: width * height / 2
	   mv information - size: width * height / 2
	   total size will be width * height * 2
	*/
	dma_addr_t dst_buf;
	size_t dst_size;

	struct rk3288_vpu_h264_dec_param *dec_param;
};

/* malloc the extra data for decoder */
typedef int (*Malloc_ext_run_data_func)(struct rk3288_vpu_ctx *ctx, struct rk3288_vpu_hw_work *hw_work);
/* free the extra data for decoder */
typedef void (*Free_ext_run_data_func)(struct rk3288_vpu_ctx *ctx, void *data);
/* get the regs buf used by decoder */
u32* (*Get_reg_buf_func)(struct rk3288_vpu_hw_work *hw_work);
size_t (*Get_reg_buf_size_func)(struct rk3288_vpu_hw_work *hw_work);

/* refer to rk3288_vpu_hw.c, extract the following from it, TODO*/
struct rk3288_vpu_hw_work {
	struct work_struct work;
	struct rk3288_vpu_ctx *ctx;
	/* decoders' extra data
	 * For h264D, struct rk3288_vpu_h264_dec_ext_run_data
	 */
	void *ext_run_data;
	Malloc_ext_run_data_func ext_malloc_func;
	Free_ext_run_data_func ext_free_func;

	/* decoders' general interface, get reg buf and size */
	Get_reg_buf_func get_reg_buf_func;
	Get_reg_buf_size_func get_reg_buf_size_func;
};

void rk3288_vpu_h264_dec_run(struct rk3288_vpu_ctx *ctx,
		struct rk3288_vpu_h264_dec_run_data *data);

void rk3288_vpu_h264_dec_run_done(struct rk3288_vpu_ctx *ctx, struct rk3288_vpu_h264_dec_run_data *data, int result);


/* vp8 decode interface */
#define VP8HWD_VP8             2
#define VP8HWD_WEBP		       3

#define MAX_NBR_OF_SEGMENTS             (4)
#define MAX_NBR_OF_DCT_PARTITIONS       (8)

struct rk3288_vpu_vp8_dec_run_data {
	/* address data */
	/* segment map buffer */
	dma_addr_t segment_buf;

	/*
	 * segment map buffer size requirement:
	 * size = (mb_width*mb_height+3)>>2;
	 * size = 64*((size + 63) >> 6);
	*/
	size_t segment_size;

	/* destination reconstruct picture buffer */
	dma_addr_t dst_buf;
	size_t dst_size;

	/* stream buffer */
	dma_addr_t stream_buf;
	size_t stream_length;
	u32 stream_count;

	/* reference frame buffer */
	dma_addr_t ref_buf;
	/* golden frame buffer */
	dma_addr_t golden_buf;
	/* alternate frame buffer */`
	dma_addr_t alternate_buf;

	/* flags for buffer copy method */
	u32 copy_buffer_to_alternate;
	u32 copy_buffer_to_golden;

	/*
	 * probability table - total size 1208 byte
	 * NOTE: format is defined by hardware. It is better to let userspace
	 * gives all the data then kernel driver copy it to table
	 * Or driver can sync these data to dma_buffer?
	 */
	dma_addr_t prob_table;	/* address for hardware register */
	u8* prob_buf;		    /* address for cpu write */
	u8* prob_usr;		    /* the source prob table from userspace */


	/* vp8 video data */
	/* general information */
	u8  vp_version;
	u8  key_frame;        // current frame key frame flag
	u8  coeff_skip_mode;
	u8  decode_mode;      // three mode: VP7, VP8, WEBP

	/* current frame dimensions */
	u32 width;
	u32 height;

	/* loop filter */
	u32 loop_filter_type;
	u32 loop_filter_level;
	u32 loop_filter_sharpness;

	/* segment loop filter */
	u32 segment_filter_mode;
	s32 segment_filter[MAX_NBR_OF_SEGMENTS];

	/* segment and macroblock specific values */
	u32 segmentation_enabled;
	u32 segmentation_map_update;

	/* bool decoder status */
	u32 bool_value;
	u32 bool_range;

	/* quantization parameters */
	u32 qp_y_ac;
	u32 qp_y_dc;
	u32 qp_y2_ac;
	u32 qp_y2_dc;
	u32 qp_ch_ac;
	u32 qp_ch_dc;
	s32 segment_qp[MAX_NBR_OF_SEGMENTS];

	/* mode ref loop filter */
	u32 mode_ref_lf_enabled;
	s32 mb_ref_lf_delta[4];
	s32 mb_mode_lf_delta[4];

	/* stream buffer related position information */
	u32 stream_start_bit_pos;
	u32 stream_end_pos;

	/* DCT coefficient partitions */
	u32 offset_to_dct_parts;
	u32 nbr_dct_partitions;
	u32 dct_partition_offsets[MAX_NBR_OF_DCT_PARTITIONS];

	/* control partition */
	u32 control_partition_offset;
	u32 control_partition_start_bits;
	size_t control_partition_len;

	u32 ref_sign_bias[2];
};

struct rk3288_vpu_vp8_dec_done_data {
	/*
	 * vp8 need to save prob count for next frame. So driver needs to handle
	 * return data. maybe v4l2 driver copy it
	 */
};

void rk3288_vpu_vp8_dec_run(struct rk3288_vpu_ctx *ctx,
						struct rk3288_vpu_vp8_dec_run_data *data);

int rk3288_vpu_vp8_dec_run_done(struct rk3288_vpu_ctx *ctx,
						struct rk3288_vpu_vp8_dec_run_data *data);

#endif /*_RK3288_VDPU_HW_*/
