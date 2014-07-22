/*----------------------------------------------------------------------------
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
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

#ifndef H264HWD_DPB_H
#define H264HWD_DPB_H

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include "basetype.h"

#include "h264hwd_slice_header.h"
#include "h264hwd_image.h"

#include "dwl.h"
#include <linux/types.h>
/*#include "vpu_list.h"*/

/*----------------------------------------------------------------------------
    2. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    3. Data types
-----------------------------------------------------------------------------*/

/* enumeration to represent status of buffered image */
enum dpb_picture_status_e {
	UNUSED = 0,
	NON_EXISTING,
	SHORT_TERM,
	LONG_TERM,
	EMPTY
};

#define MEM_AVAIL               (0x1)
#define MEM_DPB_USE             (0x2)
#define MEM_DPBDONE             (0x4)
#define MEM_OUT_USE             (0x8)
#define MEM_OUTDONE             (0x10)

#define DPBMEM_IS_AVAIL(p)      ((p)->mem_status&MEM_AVAIL)
#define DPBMEM_IS_DPB_USE(p)    ((p)->mem_status&MEM_DPB_USE)
#define DPBMEM_IS_DPBDONE(p)    ((p)->mem_status&MEM_DPBDONE)
#define DPBMEM_IS_OUT_USE(p)    ((p)->mem_status&MEM_OUT_USE)
#define DPBMEM_IS_OUTDONE(p)    ((p)->mem_status&MEM_OUTDONE)

#define H264_USE_PREALLOC_VPU_MEMORY 0

struct dpb_mem_t {
	struct list_head list;
	u32 mem_status;
	u32 _time_low;
	u32 _time_high;
	u32 phy_addr;
	u32 vir_addr;
	struct vpumem_linear mem;
};

/* structure to represent a buffered picture */
struct dpb_picture_t {
	struct list_head list;
	u32 dpb_idx;
	struct dpb_mem_t *data;
	s32 pic_num;
	u32 frame_num;
	s32 pic_order_cnt[2];
	enum dpb_picture_status_e status[2];
	u32 to_be_displayed;
	u32 pic_id;
	u32 num_err_mbs;
	u32 is_idr;
	u32 is_itype;
	/* 0: for frame 1: for top field ready 2 for bottom field ready*/
	u32 is_field_pic;
	u32 _time_low;
	u32 _time_high;
	u32 h264hw_status[2];
};

/* structure to represent display image output from the buffer */
struct dpb_out_picture_t {
	struct list_head list;
	struct dpb_mem_t *data;
	u32 pic_id;
	u32 num_err_mbs;
	u32 is_idr;
	u32 interlaced;
	u32 field_picture;
	u32 top_field;
	/*_disp_linear_mem *p_dispbuffer;*/
	u32 _time_low;
	u32 _time_high;
	u32 is_field_pic;
	u32 h264hw_status[2];
};

/* structure to represent DPB */
struct dpb_storage_t {
	struct dpb_picture_t *buffer[17];
	struct dpb_picture_t *current_out;
	struct dpb_picture_t *previous_out;
	struct dpb_out_picture_t *delay_buf;
	u32 ref_list[2];
	u32 current_phy_addr;
	u32 current_vir_addr;
	u32 max_ref_frames;
	u32 dpb_size;
	u32 num_ref_frames;
	u32 fullness;
	u32 minus_poc;
	u32 poc_interval;

	u32 max_frame_num;
	u32 max_long_term_frame_idx;
	u32 prev_ref_frame_num;
	u32 last_contains_mmco5;
	u32 flushed;
	u32 pic_size_in_mbs;
	u32 dir_mv_offset;
	u32 interlaced;

	u32 num_out;

	struct list_head mem_list;
	struct list_head dpb_list;
	struct list_head dpb_free;
	struct list_head out_list;

	/* flag to prevent output when display smoothing is used and
	 * second field of a picture was just decoded */
	/*u32 no_output;*/

	u32 picbuffsie;
	s32 last_pic_order_cnt;

	struct dpb_picture_t dpb_slot[16 + 1];

	u32 fieldmark;
	u32 ts_en;
	void *vpumem_ctx;

	s32 resync_poc;
	s32 resync_zone;
};

/*----------------------------------------------------------------------------
    4. Function prototypes
-----------------------------------------------------------------------------*/

u32 h264bsd_init_dpb(struct dpb_storage_t *dpb,
		     u32 pic_size_in_mbs,
		     u32 dpb_size,
		     u32 num_ref_frames, u32 max_frame_num,
		     u32 mono_chrome, u32 is_high_supported, u32 ts_en);

u32 h264bsd_reset_dpb(struct dpb_storage_t *dpb,
		      u32 pic_size_in_mbs,
		      u32 dpb_size,
		      u32 num_ref_frames, u32 max_frame_num,
		      u32 mono_chrome, u32 is_high_supported, u32 ts_en);

u8 *h264bsd_get_ref_pic_data_vlc_mode(const struct dpb_storage_t *dpb,
				      u32 index, u32 field_mode);

u32 h264bsd_mark_dec_ref_pic(struct dpb_storage_t *dpb,
	/*@null@ */ const struct dec_ref_pic_marking_t *mark,
	u32 pic_struct, u32 frame_num, s32 *pic_order_cnt,
	u32 is_idr, u32 pic_id, u32 num_err_mbs,
	u32 is_itype);

u32 h264bsd_dpb_output_picture(struct dpb_storage_t *dpb, void *p_output);

void h264bsd_flush_dpb(struct dpb_storage_t *dpb);

void h264bsd_free_dpb(struct dpb_storage_t *dpb);

void _shell_sort(struct dpb_storage_t *dpb, u32 *list, u32 type, s32 par);
void _shell_sort_f(struct dpb_storage_t *dpb, u32 *list, u32 type,
		  s32 par);

void _set_pic_nums(struct dpb_storage_t *dpb, u32 curr_frame_num);

void h264_dpb_update_output_list(struct dpb_storage_t *dpb, u32 pic_struct);

u32 _mmcop5(struct dpb_storage_t *dpb, u32 pic_struct);

u32 _out_buf_free(struct dpb_storage_t *dpb, struct dpb_out_picture_t *p);
s32 mark_error_dpb_slot(struct dpb_storage_t *dpb);

struct dec_container_t;
void h264dec_error_con_ceal_ment(struct dec_container_t *p_dec_cont);

#endif				/* #ifdef H264HWD_DPB_H */
