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
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------

    Table of contents

    1. Include headers
    2. Module defines
    3. Data types
    4. Function prototypes

-----------------------------------------------------------------------------*/

#ifndef H264HWD_STORAGE_H
#define H264HWD_STORAGE_H

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include "basetype.h"

#include "h264hwd_cfg.h"
#include "h264hwd_seq_param_set.h"
#include "h264hwd_pic_param_set.h"
#include "h264hwd_nal_unit.h"
#include "h264hwd_slice_header.h"
#include "h264hwd_seq_param_set.h"
#include "h264hwd_dpb.h"
#include "h264hwd_pic_order_cnt.h"

/*----------------------------------------------------------------------------
    2. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    3. Data types
-----------------------------------------------------------------------------*/

struct TIME_STAMP_H264 {
	u32 _time_low;
	u32 _time_high;
};

struct VPU_BITSTREAM_H264 {
	u32 _start_code;
	u32 _slice_length;
	struct TIME_STAMP_H264 _slice_time;
	u32 _slice_type;
	u32 _slice_num;
	u32 _res[2];
};		/*completely same as RK28 */
/*
typedef struct
{
    u32 slice_id;
    u32 num_decoded_mbs;
    u32 last_mb_addr;
} slice_storage_t;
*/
/* structure to store parameters needed for access unit boundary checking */
struct aub_check_t {
	struct nal_unit_t nu_prev[1];
	u32 prev_frame_num;
	u32 prev_idr_pic_id;
	u32 prev_pic_order_cnt_lsb;
	s32 prev_delta_pic_order_cnt_bottom;
	s32 prev_delta_pic_order_cnt[2];
	u32 prev_field_pic_flag;
	u32 prev_bottom_field_flag;
	u32 first_call_flag;
	u32 new_picture;
};

/* storage data structure, holds all data of a decoder instance */
struct storage_t {
	/* active paramet set ids and pointers */
	u32 old_sps_id;
	u32 active_pps_id;
	u32 active_sps_id;
	u32 active_sps_changed;
	u32 active_view_sps_id[MAX_NUM_VIEWS];
	struct pic_param_set_t *active_pps;
	struct seq_param_set_t *active_sps;
	struct seq_param_set_t active_view_sps[MAX_NUM_VIEWS];
	struct seq_param_set_t *sps[MAX_NUM_SEQ_PARAM_SETS];
	struct pic_param_set_t pps[MAX_NUM_PIC_PARAM_SETS];

	u32 pic_size_in_mbs;

	/* this flag is set after all macroblocks of a picture successfully
	 *decoded -> redundant slices not decoded */
	u32 skip_redundant_slices;
	u32 pic_started;

	/* flag to indicate if current access unit contains any valid slices */
	u32 valid_slice_in_access_unit;

	/* store information needed for handling of slice decoding */
	/*slice_storage_t slice[1];*/

	/* number of concealed macroblocks in the current image */
	u32 num_concealed_mbs;

	/* picId given by application */
	u32 current_pic_id;

	/* pointer to DPB of current view */
	struct dpb_storage_t *dpb;

	/* DPB */
	struct dpb_storage_t dpbs[MAX_NUM_VIEWS][2];

	/* structure to store picture order count related information */
	struct poc_storage_t poc[2];

	/* access unit boundary checking related data */
	struct aub_check_t aub[1];

	/* current processed image */
	/*struct dpb_mem_t *curr_image;*/

	/* last valid NAL unit header is stored here */
	struct nal_unit_t prev_nal_unit[1];

	/* slice header, second structure used as a temporary storage while
	 *decoding slice header, first one stores last successfully decoded
	 *slice header */
	struct slice_header_t slice_header[2];

	/* fields to store old stream buffer pointers, needed when only part of
	 *a stream buffer is processed by h264bsdDecode function */
	u32 prev_buf_not_finished;
	const u8 *prev_buf_pointer;
	u32 prev_bytes_consumed;
	struct strm_data_t strm[1];
	struct strm_data_t strm_cavlc;
	struct nal_unit_t nal_unit;
	u32 cavlc_fill_en;

	u32 second_field;
	u32 checked_aub;	/* signal that AUB was checked already */
	u32 prev_idr_pic_ready;	/* for FFWD workaround */

	/*u32 intra_freeze;*/
	u32 picture_broken;

	/* by default set according to ENABLE_2ND_CHROMA*/
	/*u32 enable2nd_chroma; */
	/* compiler flag, may be overridden by testbench */

	/* pointers to 2nd chroma output, only available if extension enabled */
	/*u32 *p_ch2;*/
	/*u32 b_ch2;*/

	/*u32 pp_used;*/
	/*u32 use_smoothing;*/
	/*u32 current_marked;*/
	/*s32 is_flash_player;*/

	u32 mvc;
	u32 view;
	u32 view_id[MAX_NUM_VIEWS];
	u32 out_view;
	u32 num_views;
	/*u32 base_opposite_field_pic;*/
	u32 inter_view_ref;
	void *vpumem_ctx;
};

/*----------------------------------------------------------------------------
    4. Function prototypes
-----------------------------------------------------------------------------*/

void h264bsd_init_storage(struct storage_t *p_storage);
/*void h264bsd_reset_storage(struct storage_t *p_storage);*/
void h264bsd_free_seq_param_set(struct seq_param_set_t *sps);
void h264bsd_free_seq_param_set_by_id(struct storage_t *p_storage, u32 id);
u32 h264bsd_is_start_of_picture(struct storage_t *p_storage);
u32 h264bsd_store_seq_param_set(struct storage_t *p_storage,
				struct seq_param_set_t *p_seq_param_set);
u32 h264bsd_store_pic_param_set(struct storage_t *p_storage,
				struct pic_param_set_t *p_pic_param_set);
u32 h264bsd_activate_param_sets(struct storage_t *p_storage, u32 pps_id,
				u32 is_idr);

u32 h264bsd_check_access_unit_boundary(struct strm_data_t *strm,
				       struct nal_unit_t *nu_next,
				       struct storage_t *storage,
				       u32 *access_unit_boundary_flag);

u32 h264bsd_valid_param_sets(struct storage_t *p_storage);

u32 h264bsd_allocate_sw_resources(struct storage_t *p_storage,
				  u32 is_high_supported, u32 ts_en);

#endif				/* #ifdef H264HWD_STORAGE_H */
