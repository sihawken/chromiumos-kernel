/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                           --
--                                                                           --
--                   (C) COPYRIGHT 2013 ROCKCHIP PRODUCTS OY                  --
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
    1. Include headers
-----------------------------------------------------------------------------*/
#define ALOG_TAG "DPB"

#include <linux/slab.h>

#include "../include/h264hwd_cfg.h"
#include "../include/h264hwd_dpb.h"
#include "../include/h264hwd_slice_header.h"
#include "../include/h264hwd_image.h"
#include "../include/h264hwd_util.h"
#include "../include/h264decapi.h"
#include "../include/basetype.h"
#include "../include/dwl.h"

#define SHOW_DPB		0
#define SHOW_SMALL_POC		0

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/* Function style implementation for IS_REFERENCE() macro to fix compiler
 * warnings */
static u32 _is_reference(const struct dpb_picture_t *a, const u32 f)
{
	switch (f) {
	case TOPFIELD:
		return a->status[0] && a->status[0] != EMPTY;
	case BOTFIELD:
		return a->status[1] && a->status[1] != EMPTY;
	default:
		return a->status[0] && a->status[0] != EMPTY &&
		    a->status[1] && a->status[1] != EMPTY;
	}
}

static u32 _is_reference_field(const struct dpb_picture_t *a)
{
	return (a->status[0] != UNUSED && a->status[0] != EMPTY) ||
	    (a->status[1] != UNUSED && a->status[1] != EMPTY);
}

static u32 _is_existing(const struct dpb_picture_t *a, const u32 f)
{
	if (f < FRAME)
		return (a->status[f] > NON_EXISTING) &&
		    (a->status[f] != EMPTY);
	else
		return (a->status[0] > NON_EXISTING) &&
		    (a->status[0] != EMPTY) &&
		    (a->status[1] > NON_EXISTING) && (a->status[1] != EMPTY);
}

static u32 _is_short_term(const struct dpb_picture_t *a, const u32 f)
{
	if ((f < FRAME))
		return (a->status[f] == NON_EXISTING ||
			a->status[f] == SHORT_TERM);
	else
		return (a->status[0] == NON_EXISTING ||
			a->status[0] == SHORT_TERM) &&
			(a->status[1] == NON_EXISTING ||
			 a->status[1] == SHORT_TERM);
}

static u32 _is_short_term_field(const struct dpb_picture_t *a)
{
	return (a->status[0] == NON_EXISTING || a->status[0] == SHORT_TERM) ||
	    (a->status[1] == NON_EXISTING || a->status[1] == SHORT_TERM);
}

static u32 _is_long_term(const struct dpb_picture_t *a, const u32 f)
{
	if (f < FRAME)
		return a->status[f] == LONG_TERM;
	else
		return a->status[0] == LONG_TERM && a->status[1] == LONG_TERM;
}

static u32 _is_long_term_field(const struct dpb_picture_t *a)
{
	return (a->status[0] == LONG_TERM) || (a->status[1] == LONG_TERM);
}

static u32 _is_unused(const struct dpb_picture_t *a, const u32 f)
{
	if (f < FRAME)
		return (a->status[f] == UNUSED);
	else
		return (a->status[0] == UNUSED) && (a->status[1] == UNUSED);
}

static void _set_status(struct dpb_picture_t *pic,
	const enum dpb_picture_status_e s, const u32 f)
{
	if (f < FRAME) {
		pic->status[f] = s;
	} else {
		pic->status[0] = s;
		pic->status[1] = s;
	}
}

static void _set_poc(struct dpb_picture_t *pic, const s32 *poc, const u32 f)
{
	if (f < FRAME) {
#if SHOW_DPB
		VPU_DRV_ERR("field set poc %d ts high %d low %d\n", poc[f],
			    pic->_time_high, pic->_time_low);
#endif
		pic->pic_order_cnt[f] = poc[f];
	} else {
#if SHOW_DPB
		VPU_DRV_ERR("frame set poc %d %d ts high %d low %d\n", poc[0],
			    poc[1], pic->_time_high, pic->_time_low);
#endif
		pic->pic_order_cnt[0] = poc[0];
		pic->pic_order_cnt[1] = poc[1];
	}
}

s32 _get_poc(struct dpb_picture_t *pic)
{
	s32 poc0 =
	    (pic->status[0] == EMPTY ? 0x7FFFFFFF : pic->pic_order_cnt[0]);
	s32 poc1 =
	    (pic->status[1] == EMPTY ? 0x7FFFFFFF : pic->pic_order_cnt[1]);
	return MIN(poc0, poc1);
}

#define IS_REFERENCE(a, f)	_is_reference(a, f)
#define IS_EXISTING(a, f)	_is_existing((a), f)
#define IS_REFERENCE_F(a)	_is_reference_field((a))
#define IS_SHORT_TERM(a, f)	_is_short_term((a), f)
#define IS_SHORT_TERM_F(a)	_is_short_term_field((a))
#define IS_LONG_TERM(a, f)	_is_long_term((a), f)
#define IS_LONG_TERM_F(a)	_is_long_term_field((a))
#define IS_UNUSED(a, f)		_is_unused((a), f)
#define SET_STATUS(pic, s, f)	_set_status((pic), s, f)
#define SET_POC(pic, poc, f)	_set_poc((pic), poc, f)
#define GET_POC(pic)		_get_poc((pic))

#define MAX_NUM_REF_IDX_L0_ACTIVE	16

#define MEM_STAT_DPB		0x1
#define MEM_STAT_OUT		0x2
#define INVALID_MEM_IDX		0xFF

static u32 _dpb_buf_free(struct dpb_storage_t *dpb, struct dpb_picture_t *p);

#define DISPLAY_SMOOTHING (dpb->tot_buffers > dpb->dpb_size + 1)
/*----------------------------------------------------------------------------
    4. _local function prototypes
-----------------------------------------------------------------------------*/

static s32 _compare_pictures(const void *ptr1, const void *ptr2);
static s32 _compare_pictures_b(const void *ptr1, const void *ptr2,
			       s32 curr_poc);

static s32 _compare_fields(const void *ptr1, const void *ptr2);
static s32 _compare_fields_b(const void *ptr1, const void *ptr2,
	s32 curr_poc);

static u32 _mmcop1(struct dpb_storage_t *dpb, u32 curr_pic_num,
		   u32 difference_of_pic_nums, u32 pic_struct);

static u32 _mmcop2(struct dpb_storage_t *dpb, u32 long_term_pic_num,
	u32 pic_struct);

static u32 _mmcop3(struct dpb_storage_t *dpb, u32 curr_pic_num,
		   u32 difference_of_pic_nums, u32 long_term_frame_idx,
		   u32 pic_struct);

static u32 _mmcop4(struct dpb_storage_t *dpb, u32 max_long_term_frame_idx,
		   u32 pic_struct);

static u32 _mmcop6(struct dpb_storage_t *dpb, u32 frame_num,
	s32 *pic_order_cnt, u32 long_term_frame_idx, u32 pic_struct);

static u32 _sliding_window_ref_pic_marking(struct dpb_storage_t *dpb);

static /*@null@ */ struct dpb_picture_t *_find_smallest_pic_order_cnt(
	struct dpb_storage_t *dpb, u32 flush);

static u32 _output_picture(struct dpb_storage_t *dpb, u32 flush);

#if SHOW_DPB
static void h264bsd_dpb_dump(struct dpb_storage_t *dpb);
#endif

struct dpb_mem_t *new_dpb_mem(struct dpb_storage_t *dpb)
{
	struct dpb_mem_t *p = kzalloc(sizeof(struct dpb_mem_t), GFP_KERNEL);
	if (p) {
		if (0 ==
		    vpu_malloc_from_pool(&p->mem, dpb->picbuffsie,
					 dpb->vpumem_ctx)) {
			p->phy_addr = (u32) p->mem.phy_addr;
			p->vir_addr = (u32) p->mem.vir_addr;
			p->mem_status = MEM_AVAIL;
			list_add_tail(&p->list, &dpb->mem_list);
			return p;
		}
		kfree(p);
	}
	return NULL;
}

s32 free_dpb_mem(struct dpb_mem_t **p)
{
	struct dpb_mem_t *ptr = NULL;
	ptr = *p;
	if (!p || !ptr || !DPBMEM_IS_AVAIL(ptr)) {
		VPU_DRV_ERR("free_dpb_mem invalid parameter\n");
		/*if (ptr)*/
		/*    free(ptr);*/
		if (p)
			*p = NULL;
		return -1;
	}

	VPU_DRV_DBG("free_dpb_mem 0x%x\n", ptr->mem.phy_addr);

	vpu_free_linear(&ptr->mem);
	list_del_init(&ptr->list);
	ptr->mem_status = 0;
	ptr->phy_addr = 0;
	ptr->vir_addr = 0;
	kfree(ptr);
	*p = NULL;
	return 0;
}

s32 free_dpb_mem_from_dpb(struct dpb_mem_t **p)
{
	struct dpb_mem_t *ptr;
	ptr = *p;
	if (!p || !ptr || !DPBMEM_IS_AVAIL(ptr)) {
		VPU_DRV_ERR("free_dpb_mem_from_dpb invalid parameter\n");
		/*free(p);*/
		return -1;
	}

	ptr->mem_status &= ~MEM_DPB_USE;
	ptr->mem_status |= MEM_DPBDONE;

	VPU_DRV_DBG("free_dpb_mem_from_dpb ptr->mem_status=%d\n",
		    ptr->mem_status);

	if (DPBMEM_IS_DPBDONE(ptr) && DPBMEM_IS_OUTDONE(ptr))
		return free_dpb_mem(p);
	return 0;
}

s32 free_dpb_mem_from_out(struct dpb_mem_t **p)
{
	struct dpb_mem_t *ptr = NULL;
	ptr = *p;
	if (!p || !ptr || !DPBMEM_IS_AVAIL(ptr)) {
		VPU_DRV_ERR("free_dpb_mem_from_out invalid parameter\n");
		/*free(p);*/
		return -1;
	}

	ptr->mem_status &= ~MEM_OUT_USE;
	ptr->mem_status |= MEM_OUTDONE;

	VPU_DRV_DBG("free_dpb_mem_from_out ptr->mem_status=%d\n",
		    ptr->mem_status);
	if (DPBMEM_IS_DPBDONE(ptr) && DPBMEM_IS_OUTDONE(ptr))
		return free_dpb_mem(p);
	return 0;
}

struct dpb_picture_t *new_dpb_slot(struct dpb_storage_t *dpb)
{
	VPU_DRV_DBG("new_dpb_slot#\n");
	if (list_empty(&dpb->dpb_free)) {
		VPU_DRV_ERR("no dpb_slot to allocate, error !!\n");
		/*free(dpb);*/
		/*return NULL; */
		if (_sliding_window_ref_pic_marking(dpb) == ROCKCHIP_NOK) {
			VPU_DRV_ERR("no dpb_slot to FREE, error !!\n");
			return NULL;
		}
	}

	if (!list_empty(&dpb->dpb_free)) {
		struct dpb_picture_t *p =
		    list_entry(dpb->dpb_free.next, struct dpb_picture_t, list);
		list_del_init(&p->list);
		memset(p, 0, sizeof(struct dpb_picture_t));
		return p;
	} else {
		VPU_DRV_ERR("DPB also not free one dpbslot!\n");
		return NULL;
	}
}

s32 free_dpb_slot(struct dpb_storage_t *dpb, struct dpb_picture_t **p)
{
	struct dpb_picture_t *ptr = NULL;
	ptr = *p;
	if (!p || !ptr) {
		VPU_DRV_ERR("free_dpb_slot invalid parameter ptr is 0x%.8x\n",
			    (u32)p);
		return -1;
	}

	VPU_DRV_DBG("free_dpb_slot# %d\n", GET_POC(ptr));

	list_del_init(&ptr->list);
	memset(ptr, 0, sizeof(struct dpb_picture_t));
	list_add_tail(&ptr->list, &dpb->dpb_free);
	*p = NULL;
	return 0;
}

struct dpb_out_picture_t *new_out_slot(struct dpb_storage_t *dpb)
{
	struct dpb_out_picture_t *p = kzalloc(sizeof(struct dpb_out_picture_t),
					      GFP_KERNEL);
	if (p)
		/*memset(p, 0, sizeof(struct dpb_out_picture_t)); */
		list_add_tail(&p->list, &dpb->out_list);
	return p;
}

s32 free_out_slot(struct dpb_out_picture_t *p)
{
	if (!p) {
		VPU_DRV_ERR("free_out_slot invalid zero parameter\n");
		return -1;
	}

	list_del_init(&p->list);
	kfree(p);
	return 0;
}

s32 mark_error_dpb_slot(struct dpb_storage_t *dpb)
{
	s32 ret = 0;
	struct dpb_out_picture_t *p_out;

	/*VPU_DRV_ERR("mark_error_dpb_slot");*/
	if (dpb->current_out) {
		/*VPU_DRV_ERR("clear current_out  idx %d",
		  dpb->current_out->dpb_idx);*/
		list_for_each_entry(p_out, &dpb->out_list, list) {
			if (p_out->data == dpb->current_out->data)
				/*find the outslot in outlist,
				  not clear current_out*/
				return ret;
		}
		if (dpb->current_out->to_be_displayed && dpb->fullness)
			dpb->fullness--;
		if (IS_REFERENCE_F(dpb->current_out))
			dpb->num_ref_frames--;
		ret = free_dpb_mem(&dpb->current_out->data);
		if (ret)
			VPU_DRV_ERR("error in mark_error_dpb_slot\n");

		if (dpb->buffer[dpb->current_out->dpb_idx]) {
			ret =
			    free_dpb_slot(dpb,
					  &dpb->buffer[dpb->current_out->
						       dpb_idx]);
			if (ret)
				VPU_DRV_ERR("error in mark_error_dpb_slot\n");
		}
		if (dpb->previous_out == dpb->current_out) {
			VPU_DRV_ERR("clear previous_out");
			dpb->previous_out = NULL;
		}
	}
	dpb->current_out = NULL;
	if (dpb->previous_out && dpb->previous_out->is_field_pic != 0 &&
	    dpb->previous_out->is_field_pic != 3) {
		if (dpb->previous_out->to_be_displayed && dpb->fullness)
			dpb->fullness--;
		if (IS_REFERENCE_F(dpb->previous_out))
			dpb->num_ref_frames--;
		ret = free_dpb_mem(&dpb->previous_out->data);
		if (ret)
			VPU_DRV_ERR("error in mark_error_dpb_slot\n");

		if (dpb->buffer[dpb->previous_out->dpb_idx]) {
			ret =
			    free_dpb_slot(dpb,
					  &dpb->buffer[dpb->previous_out->
						       dpb_idx]);
			if (ret)
				VPU_DRV_ERR("error in mark_error_dpb_slot\n");
		}
	}
	dpb->previous_out = NULL;
	return ret;
}

/*----------------------------------------------------------------------------
-
-    function: _compare_pictures
-
-       functional description:
-           function to compare dpb pictures, used by the qsort() function.
-           order of the pictures after sorting shall be as follows:
-               1) short term reference pictures starting with the largest
-                  pic_num
-               2) long term reference pictures starting with the smallest
-                  long_term_pic_num
-               3) pictures unused for reference but needed for display
-               4) other pictures
-
-       _returns:
-           -1      pic 1 is greater than pic 2
-            0      equal from comparison point of view
-            1      pic 2 is greater then pic 1
-
-----------------------------------------------------------------------------*/

s32 _compare_pictures(const void *ptr1, const void *ptr2)
{
	const struct dpb_picture_t *pic1, *pic2;

	ASSERT(ptr1);
	ASSERT(ptr2);

	if (!ptr1 && !ptr2)
		return 0;
	else if (ptr1 && !ptr2)
		return -1;
	else if (!ptr1 && ptr2)
		return 1;

	pic1 = (struct dpb_picture_t *)ptr1;
	pic2 = (struct dpb_picture_t *)ptr2;

	/* both are non-reference pictures, check if needed for display */
	if (!IS_REFERENCE(pic1, FRAME) && !IS_REFERENCE(pic2, FRAME)) {
		if (pic1->to_be_displayed && !pic2->to_be_displayed)
			return -1;
		else if (!pic1->to_be_displayed && pic2->to_be_displayed)
			return 1;
		else
			return 0;
	} else if (!IS_REFERENCE(pic2, FRAME)) {
		/* only pic 1 needed for reference -> greater */
		return -1;
	} else if (!IS_REFERENCE(pic1, FRAME)) {
		/* only pic 2 needed for reference -> greater */
		return 1;
	} else if (IS_SHORT_TERM(pic1, FRAME) && IS_SHORT_TERM(pic2, FRAME)) {
		/* both are short term reference pictures -> check pic_num */
		if (pic1->pic_num > pic2->pic_num)
			return -1;
		else if (pic1->pic_num < pic2->pic_num)
			return 1;
		else
			return 0;
	} else if (IS_SHORT_TERM(pic1, FRAME)) {
		/* only pic 1 is short term -> greater */
		return -1;
	} else if (IS_SHORT_TERM(pic2, FRAME)) {
		/* only pic 2 is short term -> greater */
		return 1;
	} else {
		/* both are long term reference pictures ->
		 * check pic_num (contains the
		 * long_term_pic_num */
		if (pic1->pic_num > pic2->pic_num)
			return 1;
		else if (pic1->pic_num < pic2->pic_num)
			return -1;
		else
			return 0;
	}
}

s32 _compare_fields(const void *ptr1, const void *ptr2)
{
	struct dpb_picture_t *pic1, *pic2;

	if (!ptr1 && !ptr2)
		return 0;
	else if (ptr1 && !ptr2)
		return -1;
	else if (!ptr1 && ptr2)
		return 1;

	ASSERT(ptr1);
	ASSERT(ptr2);

	pic1 = (struct dpb_picture_t *)ptr1;
	pic2 = (struct dpb_picture_t *)ptr2;

	/* both are non-reference pictures, check if needed for display */
	if (!IS_REFERENCE_F(pic1) && !IS_REFERENCE_F(pic2))
		return 0;
	/* only pic 1 needed for reference -> greater */
	else if (!IS_REFERENCE_F(pic2))
		return -1;
	/* only pic 2 needed for reference -> greater */
	else if (!IS_REFERENCE_F(pic1))
		return 1;
	/* both are short term reference pictures -> check pic_num */
	else if (IS_SHORT_TERM_F(pic1) && IS_SHORT_TERM_F(pic2)) {
		if (pic1->pic_num > pic2->pic_num)
			return -1;
		else if (pic1->pic_num < pic2->pic_num)
			return 1;
		else
			return 0;
	}
	/* only pic 1 is short term -> greater */
	else if (IS_SHORT_TERM_F(pic1))
		return -1;
	/* only pic 2 is short term -> greater */
	else if (IS_SHORT_TERM_F(pic2))
		return 1;
	/* both are long term reference pictures -> check pic_num (contains the
	 * long_term_pic_num */
	else {
		if (pic1->pic_num > pic2->pic_num)
			return 1;
		else if (pic1->pic_num < pic2->pic_num)
			return -1;
		else
			return 0;
	}
}

/*----------------------------------------------------------------------------
-
-    function: _compare_pictures_b
-
-        functional description:
-            function to compare dpb pictures, used by the qsort() function.
-            order of the pictures after sorting shall be as follows:
-               1) short term reference pictures with POC less than current POC
-                   in descending order
-               2) short term reference pictures with POC greater than current
-                   POC in ascending order
-               3) long term reference pictures starting with the smallest
-                   long_term_pic_num
-
-        returns:
-            -1      pic 1 is greater than pic 2
-             0      equal from comparison point of view
-             1      pic 2 is greater then pic 1
-
-----------------------------------------------------------------------------*/

s32 _compare_pictures_b(const void *ptr1, const void *ptr2, s32 curr_poc)
{
	struct dpb_picture_t *pic1, *pic2;
	s32 poc1, poc2;

	ASSERT(ptr1);
	ASSERT(ptr2);

	if (!ptr1 && !ptr2)
		return 0;
	else if (ptr1 && !ptr2)
		return -1;
	else if (!ptr1 && ptr2)
		return 1;

	pic1 = (struct dpb_picture_t *)ptr1;
	pic2 = (struct dpb_picture_t *)ptr2;

	/* both are non-reference pictures */
	if (!IS_REFERENCE(pic1, FRAME) && !IS_REFERENCE(pic2, FRAME))
		return 0;
	/* only pic 1 needed for reference -> greater */
	else if (!IS_REFERENCE(pic2, FRAME))
		return -1;
	/* only pic 2 needed for reference -> greater */
	else if (!IS_REFERENCE(pic1, FRAME))
		return 1;
	/* both are short term reference pictures -> check pic_order_cnt */
	else if (IS_SHORT_TERM(pic1, FRAME) && IS_SHORT_TERM(pic2, FRAME)) {
		poc1 = MIN(pic1->pic_order_cnt[0], pic1->pic_order_cnt[1]);
		poc2 = MIN(pic2->pic_order_cnt[0], pic2->pic_order_cnt[1]);

		if (poc1 < curr_poc && poc2 < curr_poc)
			return (poc1 < poc2 ? 1 : -1);
		else
			return (poc1 < poc2 ? -1 : 1);
	}
	/* only pic 1 is short term -> greater */
	else if (IS_SHORT_TERM(pic1, FRAME))
		return -1;
	/* only pic 2 is short term -> greater */
	else if (IS_SHORT_TERM(pic2, FRAME))
		return 1;
	/* both are long term reference pictures -> check pic_num (contains the
	 * long_term_pic_num */
	else {
		if (pic1->pic_num > pic2->pic_num)
			return 1;
		else if (pic1->pic_num < pic2->pic_num)
			return -1;
		else
			return 0;
	}
}

s32 _compare_fields_b(const void *ptr1, const void *ptr2, s32 curr_poc)
{
	struct dpb_picture_t *pic1, *pic2;
	s32 poc1, poc2;

	ASSERT(ptr1);
	ASSERT(ptr2);

	if (!ptr1 && !ptr2)
		return 0;
	else if (ptr1 && !ptr2)
		return -1;
	else if (!ptr1 && ptr2)
		return 1;

	pic1 = (struct dpb_picture_t *)ptr1;
	pic2 = (struct dpb_picture_t *)ptr2;

	/* both are non-reference pictures */
	if (!IS_REFERENCE_F(pic1) && !IS_REFERENCE_F(pic2))
		return 0;
	/* only pic 1 needed for reference -> greater */
	else if (!IS_REFERENCE_F(pic2))
		return -1;
	/* only pic 2 needed for reference -> greater */
	else if (!IS_REFERENCE_F(pic1))
		return 1;
	/* both are short term reference pictures -> check pic_order_cnt */
	else if (IS_SHORT_TERM_F(pic1) && IS_SHORT_TERM_F(pic2)) {
		poc1 = IS_SHORT_TERM(pic1, FRAME) ?
		    MIN(pic1->pic_order_cnt[0], pic1->pic_order_cnt[1]) :
		    IS_SHORT_TERM(pic1, TOPFIELD) ? pic1->pic_order_cnt[0] :
		    pic1->pic_order_cnt[1];
		poc2 = IS_SHORT_TERM(pic2, FRAME) ?
		    MIN(pic2->pic_order_cnt[0], pic2->pic_order_cnt[1]) :
		    IS_SHORT_TERM(pic2, TOPFIELD) ? pic2->pic_order_cnt[0] :
		    pic2->pic_order_cnt[1];

		if (poc1 <= curr_poc && poc2 <= curr_poc)
			return (poc1 < poc2 ? 1 : -1);
		else
			return (poc1 < poc2 ? -1 : 1);
	}
	/* only pic 1 is short term -> greater */
	else if (IS_SHORT_TERM_F(pic1))
		return -1;
	/* only pic 2 is short term -> greater */
	else if (IS_SHORT_TERM_F(pic2))
		return 1;
	/* both are long term reference pictures -> check pic_num (contains the
	 * long_term_pic_num */
	else {
		if (pic1->pic_num > pic2->pic_num)
			return 1;
		else if (pic1->pic_num < pic2->pic_num)
			return -1;
		else
			return 0;
	}
}

/*----------------------------------------------------------------------------
-
-    function: _find_dpb_pic
-
-       functional description:
-           function to find a reference picture from the buffer. _the picture
-           to be found is identified by pic_num and is_short_term flag.
-
-       returns:
-           index of the picture in the buffer
-           -1 if the specified picture was not found in the buffer
-
-----------------------------------------------------------------------------*/

static struct dpb_picture_t *_find_dpb_pic(struct dpb_storage_t *dpb,
	s32 pic_num, u32 is_short_term, u32 field)
{
	struct dpb_picture_t *tmp;
	struct dpb_picture_t *ret = NULL;

	if (is_short_term) {
		list_for_each_entry(tmp, &dpb->dpb_list, list) {
			if (IS_SHORT_TERM(tmp, field) &&
			    tmp->frame_num == pic_num) {
				ret = tmp;
				break;
			}
		}
	} else {
		ASSERT(pic_num >= 0);
		list_for_each_entry(tmp, &dpb->dpb_list, list) {
			if (IS_LONG_TERM(tmp, field) &&
			    tmp->pic_num == pic_num) {
				ret = tmp;
				break;
			}
		}
	}

	return ret;
}

/*----------------------------------------------------------------------------
-
-    function: _mmcop1
-
-       functional description:
-           function to mark a short-term reference picture unused for
-           reference, memory_management_control_operation equal to 1
-
-       returns:
-           ROCKCHIP_OK      success
-           ROCKCHIP_NOK     failure, picture does not exist in the buffer
-
-----------------------------------------------------------------------------*/

static u32 _mmcop1(struct dpb_storage_t *dpb, u32 curr_pic_num,
		   u32 difference_of_pic_nums, u32 pic_struct)
{
	s32 pic_num;
	u32 field = FRAME;
	struct dpb_picture_t *dpb_pic;

	ASSERT(curr_pic_num < dpb->max_frame_num);

	if (pic_struct == FRAME) {
		pic_num = (s32) curr_pic_num - (s32) difference_of_pic_nums;
		if (pic_num < 0)
			pic_num += dpb->max_frame_num;
	} else {
		pic_num =
		    (s32)curr_pic_num * 2 + 1 - (s32)difference_of_pic_nums;

		if (pic_num < 0)
			pic_num += dpb->max_frame_num * 2;
		field = (pic_num & 1) ^ (u32) (pic_struct == TOPFIELD);
		pic_num /= 2;
	}

	dpb_pic = _find_dpb_pic(dpb, pic_num, ROCKCHIP_TRUE, field);
	if (NULL == dpb_pic)
		return ROCKCHIP_NOK;

	SET_STATUS(dpb_pic, UNUSED, field);
	if (IS_UNUSED(dpb_pic, FRAME))
		_dpb_buf_free(dpb, dpb_pic);

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-    function: _mmcop2
-
-       functional description:
-           function to mark a long-term reference picture unused for
-           reference, memory_management_control_operation equal to 2
-
-       returns:
-           ROCKCHIP_OK      success
-           ROCKCHIP_NOK     failure, picture does not exist in the buffer
-
-----------------------------------------------------------------------------*/

static u32 _mmcop2(struct dpb_storage_t *dpb, u32 long_term_pic_num,
	u32 pic_struct)
{
	u32 field = FRAME;
	struct dpb_picture_t *dpb_pic;

	if (pic_struct != FRAME) {
		field =
		    (long_term_pic_num & 1) ^ (u32) (pic_struct == TOPFIELD);
		long_term_pic_num /= 2;
	}
	dpb_pic =
	    _find_dpb_pic(dpb, (s32) long_term_pic_num, ROCKCHIP_FALSE, field);
	if (NULL == dpb_pic)
		return ROCKCHIP_NOK;

	SET_STATUS(dpb_pic, UNUSED, field);
	if (IS_UNUSED(dpb_pic, FRAME))
		_dpb_buf_free(dpb, dpb_pic);

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-    function: _mmcop3
-
-       functional description:
-           function to assing a long_term_frame_idx to a short-term reference
-           frame (i.e. to change it to a long-term reference picture),
-           memory_management_control_operation equal to 3
-
-       returns:
-           ROCKCHIP_OK      success
-           ROCKCHIP_NOK     failure, short-term picture does not exist in the
-                          buffer or is a non-existing picture, or invalid
-                          long_term_frame_idx given
-
-----------------------------------------------------------------------------*/

static u32 _mmcop3(struct dpb_storage_t *dpb, u32 curr_pic_num,
		   u32 difference_of_pic_nums, u32 long_term_frame_idx,
		   u32 pic_struct)
{
	s32 pic_num;
	u32 field = FRAME;
	struct dpb_picture_t *dpb_pic;

	ASSERT(dpb);
	ASSERT(curr_pic_num < dpb->max_frame_num);

	if (pic_struct == FRAME) {
		pic_num = (s32) curr_pic_num - (s32) difference_of_pic_nums;
		if (pic_num < 0)
			pic_num += dpb->max_frame_num;
	} else {
		pic_num =
		    (s32)curr_pic_num * 2 + 1 - (s32)difference_of_pic_nums;

		if (pic_num < 0)
			pic_num += dpb->max_frame_num * 2;
		field = (pic_num & 1) ^ (u32) (pic_struct == TOPFIELD);
		pic_num /= 2;
	}

	if ((dpb->max_long_term_frame_idx == NO_LONG_TERM_FRAME_INDICES) ||
	    (long_term_frame_idx > dpb->max_long_term_frame_idx))
		return ROCKCHIP_NOK;

	/* check if a long term picture with the same
	 * long_term_frame_idx already exist and remove it if necessary */
	list_for_each_entry(dpb_pic, &dpb->dpb_list, list) {
		if (IS_LONG_TERM_F(dpb_pic) &&
		    (u32) dpb_pic->pic_num == long_term_frame_idx &&
		    dpb_pic->frame_num != pic_num) {
			SET_STATUS(dpb_pic, UNUSED, FRAME);
			if (IS_UNUSED(dpb_pic, FRAME))
				_dpb_buf_free(dpb, dpb_pic);
			break;
		}
	}

	dpb_pic = _find_dpb_pic(dpb, pic_num, ROCKCHIP_TRUE, field);
	if (NULL == dpb_pic)
		return ROCKCHIP_NOK;
	if (!IS_EXISTING(dpb_pic, field))
		return ROCKCHIP_NOK;

	SET_STATUS(dpb_pic, LONG_TERM, field);
	dpb_pic->pic_num = (s32) long_term_frame_idx;

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-    function: _mmcop4
-
-       functional description:
-           function to set max_long_term_frame_idx,
-           memory_management_control_operation equal to 4
-
-       returns:
-           ROCKCHIP_OK      success
-
-----------------------------------------------------------------------------*/

static u32 _mmcop4(struct dpb_storage_t *dpb, u32 max_long_term_frame_idx,
		   u32 pic_struct)
{
	struct dpb_picture_t *dpb_pic, *tmp;

	dpb->max_long_term_frame_idx = max_long_term_frame_idx;

	list_for_each_entry_safe(dpb_pic, tmp, &dpb->dpb_list, list) {
		if (IS_LONG_TERM(dpb_pic, TOPFIELD) &&
		    (((u32) dpb_pic->pic_num > max_long_term_frame_idx) ||
		     (dpb->max_long_term_frame_idx ==
		      NO_LONG_TERM_FRAME_INDICES))) {
			SET_STATUS(dpb_pic, UNUSED, TOPFIELD);
			if (IS_UNUSED(dpb_pic, FRAME))
				_dpb_buf_free(dpb, dpb_pic);
		}
		if (IS_LONG_TERM(dpb_pic, BOTFIELD) &&
		    (((u32) dpb_pic->pic_num > max_long_term_frame_idx) ||
		     (dpb->max_long_term_frame_idx ==
		      NO_LONG_TERM_FRAME_INDICES))) {
			SET_STATUS(dpb_pic, UNUSED, BOTFIELD);
			if (IS_UNUSED(dpb_pic, FRAME))
				_dpb_buf_free(dpb, dpb_pic);
		}
	}
	/*
	   for(i = 0; i <= dpb->dpb_size; i++)
	   {
	   if(dpb->buffer[i] && IS_LONG_TERM(dpb->buffer[i], TOPFIELD) &&
	   (((u32) dpb->buffer[i]->pic_num > max_long_term_frame_idx) ||
	   (dpb->max_long_term_frame_idx == NO_LONG_TERM_FRAME_INDICES)))
	   {
	   SET_STATUS(dpb->buffer[i], UNUSED, TOPFIELD);
	   if(IS_UNUSED(dpb->buffer[i], FRAME))
	   {
	   _dpb_buf_free(dpb, dpb->buffer[i]);
	   }
	   }
	   if(dpb->buffer[i] && IS_LONG_TERM(dpb->buffer[i], BOTFIELD) &&
	   (((u32) dpb->buffer[i]->pic_num > max_long_term_frame_idx) ||
	   (dpb->max_long_term_frame_idx == NO_LONG_TERM_FRAME_INDICES)))
	   {
	   SET_STATUS(dpb->buffer[i], UNUSED, BOTFIELD);
	   if(IS_UNUSED(dpb->buffer[i], FRAME))
	   {
	   _dpb_buf_free(dpb, dpb->buffer[i]);
	   }
	   }
	   }
	 */

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-    function: _mmcop5
-
-       functional description:
-           function to mark all reference pictures unused for reference and
-           set max_long_term_frame_idx to NO_LONG_TERM_FRAME_INDICES,
-           memory_management_control_operation equal to 5. _function flushes
-           the buffer and places all pictures that are needed for display into
-           the output buffer.
-
-       returns:
-           ROCKCHIP_OK      success
-
-----------------------------------------------------------------------------*/

u32 _mmcop5(struct dpb_storage_t *dpb, u32 pic_struct)
{
/* _variables */

	struct dpb_picture_t *dpb_pic, *tmp;

/* _code */
#if SHOW_DPB
	VPU_DRV_ERR("_mmcop5\n");
#endif

	list_for_each_entry_safe(dpb_pic, tmp, &dpb->dpb_list, list) {
		if (IS_REFERENCE_F(dpb_pic)) {
			SET_STATUS(dpb_pic, UNUSED, FRAME);
			_dpb_buf_free(dpb, dpb_pic);
		}
	}

	/* output all pictures */
	while (_output_picture(dpb, 1) == ROCKCHIP_OK)
		;
	dpb->num_ref_frames = 0;
	dpb->max_long_term_frame_idx = NO_LONG_TERM_FRAME_INDICES;
	dpb->prev_ref_frame_num = 0;
	dpb->last_pic_order_cnt = 0x7ffffff0;

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-    _function: _mmcop6
-
-       _functional description:
-           _function to assign long_term_frame_idx to the current picture,
-           memory_management_control_operation equal to 6
-
-       _returns:
-           ROCKCHIP_OK      success
-           ROCKCHIP_NOK     invalid long_term_frame_idx or no room for current
-                          picture in the buffer
-
-----------------------------------------------------------------------------*/

static u32 _mmcop6(struct dpb_storage_t *dpb, u32 frame_num, s32 *pic_order_cnt,
		   u32 long_term_frame_idx, u32 pic_struct)
{
	struct dpb_picture_t *dpb_pic;
	struct dpb_picture_t *current_out = NULL;

	ASSERT(frame_num < dpb->max_frame_num);

	if ((dpb->max_long_term_frame_idx == NO_LONG_TERM_FRAME_INDICES) ||
	    (long_term_frame_idx > dpb->max_long_term_frame_idx))
		return ROCKCHIP_NOK;

	/* check if a long term picture with the same long_term_frame_idx
	 * already exist and remove it if necessary */
	list_for_each_entry(dpb_pic, &dpb->dpb_list, list) {
		if (IS_LONG_TERM_F(dpb_pic) &&
		    (u32) dpb_pic->pic_num == long_term_frame_idx &&
		    dpb_pic != dpb->current_out) {
			SET_STATUS(dpb_pic, UNUSED, FRAME);
			if (IS_UNUSED(dpb_pic, FRAME))
				_dpb_buf_free(dpb, dpb_pic);
			break;
		}
	}

	current_out = dpb->current_out;
	/* another field of current frame already marked */
	if (pic_struct != FRAME &&
	    current_out->status[(u32)!pic_struct] != EMPTY) {
		current_out->pic_num = (s32) long_term_frame_idx;
		SET_POC(current_out, pic_order_cnt, pic_struct);
		SET_STATUS(current_out, LONG_TERM, pic_struct);
		return ROCKCHIP_OK;
	} else if (dpb->num_ref_frames < dpb->max_ref_frames) {
		current_out->frame_num = frame_num;
		current_out->pic_num = (s32) long_term_frame_idx;
		SET_POC(current_out, pic_order_cnt, pic_struct);
		SET_STATUS(current_out, LONG_TERM, pic_struct);
		current_out->to_be_displayed = ROCKCHIP_TRUE;
		dpb->num_ref_frames++;
		dpb->fullness++;
		return ROCKCHIP_OK;
	}
	/* if there is no room, return an error */
	else {
#if SHOW_DPB
		VPU_DRV_ERR("no room in mmco6\n");
#endif
		return ROCKCHIP_NOK;
	}
}

/*----------------------------------------------------------------------------
-
-    _function: h264bsd_mark_dec_ref_pic
-
-       functional description:
-           function to perform reference picture marking process. _this
-           function should be called both for reference and non-reference
-           pictures.  _non-reference pictures shall have mark pointer set to
-           NULL.
-
-       inputs:
-           dpb         pointer to the DPB data structure
-           mark        pointer to reference picture marking commands
-           image       pointer to current picture to be placed in the buffer
-           frame_num    frame number of the current picture
-           pic_order_cnt picture order count for the current picture
-           is_idr       flag to indicate if the current picture is an
-                       IDR picture
-           current_pic_id    identifier for the current picture, from the
-                           application, stored along with the picture
-           num_err_mbs       number of concealed macroblocks in the current
-                           picture, stored along with the picture
-
-       outputs:
-           dpb         'buffer' modified, possible output frames placed into
-                       'out_buf'
-
-       returns:
-           ROCKCHIP_OK   success
-           ROCKCHIP_NOK  failure
-
-----------------------------------------------------------------------------*/

u32 h264bsd_mark_dec_ref_pic(struct dpb_storage_t *dpb,
			     const struct dec_ref_pic_marking_t *mark,
			     u32 pic_struct,
			     u32 frame_num, s32 *pic_order_cnt,
			     u32 is_idr, u32 current_pic_id, u32 num_err_mbs,
			     u32 is_itype)
{
	u32 status;
	u32 marked_as_long_term;
	u32 to_be_displayed;
	u32 second_field = 0;
	struct dpb_picture_t *current_out = dpb->current_out;

	VPU_DRV_DBG("h264bsd_mark_dec_ref_pic# %d\n", pic_struct);
	ASSERT(dpb);
	ASSERT(mark || !is_idr);
	/* removed for XXXXXXXX compliance */
	/*
	 * ASSERT(!is_idr ||
	 * (frame_num == 0 &&
	 * pic_struct == FRAME ? MIN(pic_order_cnt[0],pic_order_cnt[1]) == 0 :
	 * pic_order_cnt[pic_struct] == 0));
	 */
	ASSERT(frame_num < dpb->max_frame_num);
	ASSERT(pic_struct <= FRAME);

	if (pic_struct < FRAME) {
		if (pic_struct == 0) {
			current_out->is_idr = is_idr;
			current_out->is_itype = is_itype;
		}
	} else {
		current_out->is_idr = is_idr;
		current_out->is_itype = is_itype;
	}
	current_out->pic_id = current_pic_id;
	current_out->num_err_mbs = num_err_mbs;

	if (pic_struct < FRAME) {
		ASSERT(current_out->status[pic_struct] == EMPTY);
		if (current_out->status[(u32)!pic_struct] != EMPTY)
			second_field = 1;
		current_out->is_field_pic |= 1 << pic_struct;
	} else {
		current_out->is_field_pic = 0;
	}

	dpb->last_contains_mmco5 = ROCKCHIP_FALSE;
	status = ROCKCHIP_OK;

	to_be_displayed = ROCKCHIP_TRUE;

	/* non-reference picture, stored for display reordering purposes */
	if (mark == NULL) {
		SET_STATUS(current_out, UNUSED, pic_struct);
		current_out->frame_num = frame_num;
		current_out->pic_num = (s32) frame_num;
		SET_POC(current_out, pic_order_cnt, pic_struct);
		/* TODO: if current pic is first field of pic and will be
		 * output ->output will only contain first field, second
		 * (if present) will be output separately. _this shall be
		 * fixed when field mode output is implemented */
		if ((!second_field ||	/* first field of frame */
		     (!current_out->
		      to_be_displayed)/* first already output */))
			dpb->fullness++;
		current_out->to_be_displayed = to_be_displayed;

#if SHOW_DPB
		VPU_DRV_ERR("mark poc %d is NULL index %d\n", *pic_order_cnt,
			    current_out->data->mem.offset);
#endif
	}
	/* IDR picture */
	else if (is_idr) {
		/* flush the buffer */
		(void)_mmcop5(dpb, pic_struct);
		/* added for XXXXXXXX compliance */
		dpb->prev_ref_frame_num = frame_num;
		/* if no_output_of_prior_pics_flag was set -> the pictures
		 * preceding the IDR picture shall not be output ->
		 * set output buffer empty */
		if (mark->no_output_of_prior_pics_flag) {
			while (!list_empty(&dpb->out_list)) {
				struct dpb_out_picture_t *p =
				    list_entry(dpb->out_list.next,
					       struct dpb_out_picture_t, list);
				list_del_init(&p->list);
				_out_buf_free(dpb, p);
			}

			dpb->num_out = 0;
		}

		if (mark->long_term_reference_flag) {
			SET_STATUS(current_out, LONG_TERM, pic_struct);
			dpb->max_long_term_frame_idx = 0;
		} else {
			SET_STATUS(current_out, SHORT_TERM, pic_struct);
			dpb->max_long_term_frame_idx =
			    NO_LONG_TERM_FRAME_INDICES;
		}
		/* changed for XXXXXXXX compliance */
		current_out->frame_num = frame_num;
		current_out->pic_num = (s32) frame_num;
		SET_POC(current_out, pic_order_cnt, pic_struct);
		current_out->to_be_displayed = to_be_displayed;
		dpb->fullness = 1;
		dpb->num_ref_frames = 1;
#if SHOW_DPB
		VPU_DRV_ERR("mark poc %d is idr\n", *pic_order_cnt);
#endif
	}
	/* reference picture */
	else {
#if SHOW_DPB
		VPU_DRV_ERR("mark poc %d reference picture\n", *pic_order_cnt);
#endif
		marked_as_long_term = ROCKCHIP_FALSE;
		if (mark->adaptive_ref_pic_marking_mode_flag) {
			const struct memory_management_operation_t *operation;

			operation = mark->operation;
#if SHOW_DPB
			VPU_DRV_ERR
			    ("opt 0x%x, mmco=%d\n", operation,
			     operation->memory_management_control_operation);
#endif

			while (operation->
			       memory_management_control_operation) {
				switch (operation->
				       memory_management_control_operation) {
				case 1:
					status = _mmcop1
						(dpb,
						 frame_num,
						 operation->
						 difference_of_pic_nums,
						 pic_struct);
					break;

				case 2:
					status =
					    _mmcop2(dpb,
						    operation->
						    long_term_pic_num,
						    pic_struct);
					break;

				case 3:
					status = _mmcop3
						(dpb,
						 frame_num,
						 operation->
						    difference_of_pic_nums,
						 operation->
						    long_term_frame_idx,
						 pic_struct);
					break;

				case 4:
					status =
					    _mmcop4
						(dpb,
						 operation->
						    max_long_term_frame_idx,
						 pic_struct);
					break;

				case 5:
					status = _mmcop5(dpb, pic_struct);
					dpb->last_contains_mmco5 =
					    ROCKCHIP_TRUE;
					frame_num = 0;
					break;

				case 6:
					status = _mmcop6
						(dpb,
						 frame_num,
						 pic_order_cnt,
						 operation->
						    long_term_frame_idx,
						 pic_struct);
					if (status == ROCKCHIP_OK)
						marked_as_long_term =
						    ROCKCHIP_TRUE;
					break;

				default:
					/* invalid memory management
					   control operation */
					status = ROCKCHIP_NOK;
					break;
				}

				if (status != ROCKCHIP_OK) {
					VPU_DRV_DBG
						("op %d MMCO error found!\n",
						 operation - mark->operation);
					VPU_DRV_DBG("continue\n");
				}

				operation++;/* = &mark->operation[i] */
			}
		} else if (!second_field ||
			 current_out->status[(u32)!pic_struct] == UNUSED) {
			/* force sliding window marking if first field of
			 * current frame was non-reference frame (don't
			 * know if this is allowed, but may happen at least
			 * in erroneous streams) */
#if SHOW_DPB
			VPU_DRV_ERR("_sliding_window_ref_pic_marking\n");
#endif
			status = _sliding_window_ref_pic_marking(dpb);
		}
		/* if current picture was not marked as long-term reference by
		 * memory management control operation 6 -> mark current as
		 * short term and insert it into dpb (if there is room) */
		if (!marked_as_long_term) {
			if (dpb->num_ref_frames >= dpb->max_ref_frames &&
			    second_field == 0) {
				if (_sliding_window_ref_pic_marking(dpb) ==
				    ROCKCHIP_NOK) {
					VPU_DRV_DBG
					    ("no dpb_slot to FREE, error !!\n");
					return ROCKCHIP_NOK;
				}
			}

			current_out->frame_num = frame_num;
			current_out->pic_num = (s32) frame_num;
			SET_STATUS(current_out, SHORT_TERM, pic_struct);
			SET_POC(current_out, pic_order_cnt, pic_struct);
			if (!second_field) {
				current_out->to_be_displayed = to_be_displayed;
				dpb->fullness++;
				dpb->num_ref_frames++;
			} else if (current_out->status[(u32)!pic_struct] ==
				 UNUSED && current_out->to_be_displayed == 0) {
				/* first field non-reference and already
				   output (kind of) */
				dpb->fullness++;
				dpb->num_ref_frames++;
			}
		}
	}

	return status;
}

void h264_dpb_try_clear_slot(struct dpb_storage_t *dpb)
{
	u32 i;
	u32 clear = 0;

	for (i = 0; i <= dpb->dpb_size; i++) {
		if (dpb->buffer[i]) {
			struct dpb_picture_t *dpb_pic = dpb->buffer[i];
			if (!IS_EXISTING(dpb_pic, FRAME)) {
				struct dpb_out_picture_t *p_out;
				list_for_each_entry
					(p_out,
					 &dpb->out_list,
					 list) {
					if (p_out->data == dpb_pic->data) {
						/*find the outslot in outlist,
						  must free it*/
						free_out_slot(p_out);
						break;
					}
				}
				free_dpb_mem_from_dpb(&dpb_pic->data);
				free_dpb_mem_from_out(&dpb_pic->data);
				VPU_DRV_DBG
				    ("freemem dpb->buffer[%d]=0x%x, poc=%d, %d",
				     i, (u32) dpb->buffer[i],
				     dpb_pic->pic_order_cnt[0],
				     dpb_pic->pic_order_cnt[1]);
				VPU_DRV_DBG("freemem poc=%d", GET_POC(dpb_pic));
				if ((dpb_pic->status[0] == SHORT_TERM) ||
				    (dpb_pic->status[0] == LONG_TERM) ||
				    (dpb_pic->status[1] == SHORT_TERM) ||
				    (dpb_pic->status[1] == LONG_TERM))
					dpb->num_ref_frames--;
				free_dpb_slot(dpb, &dpb->buffer[i]);
				clear++;
				dpb->fullness--;
			} else if (IS_UNUSED(dpb_pic, FRAME)) {
				free_dpb_mem_from_dpb(&dpb_pic->data);
				free_dpb_mem_from_out(&dpb_pic->data);
				VPU_DRV_DBG("unused freemem poc=%d",
					    GET_POC(dpb_pic));
				free_dpb_slot(dpb, &dpb->buffer[i]);
				clear++;
				dpb->fullness--;
			}
		}
	}
	if (!clear)
		clear = _sliding_window_ref_pic_marking(dpb);
}

/*----------------------------------------------------------------------------
function name   : h264_dpb_update_output_list
description     :
return type     : void
argument        : struct dpb_storage_t *dpb
argument        : const image_t * image
-----------------------------------------------------------------------------*/
void h264_dpb_update_output_list(struct dpb_storage_t *dpb, u32 pic_struct)
{
	int find = 0;

	if (pic_struct != BOTFIELD) {
		struct dpb_picture_t *current_out = dpb->current_out;
		struct dpb_picture_t *dpb_pic = NULL;
		int currenoutinlist = 1;
		list_for_each_entry(dpb_pic, &dpb->dpb_list, list) {
			if (dpb_pic == dpb->current_out) {
				currenoutinlist = 0;
				break;
			}
		}
		if (currenoutinlist)
			list_add_tail(&current_out->list, &dpb->dpb_list);

	} else {
		struct dpb_picture_t *dpb_pic = NULL;
		struct dpb_picture_t *current_out = NULL;
		list_for_each_entry(dpb_pic, &dpb->dpb_list, list) {
			if (dpb_pic == dpb->current_out) {
				find = 1;
				break;
			} else {
				continue;
			}
		}
		if (!find) {
			VPU_DRV_DBG("current_out not in list, add it\n",
				    dpb->current_out);
			current_out = dpb->current_out;
			list_add_tail(&current_out->list, &dpb->dpb_list);
		}
	}

	/* dpb was initialized not to reorder the pictures -> output current
	 * picture immediately */
	/* output pictures if buffer full */

	do {
		if (ROCKCHIP_NOK == _output_picture(dpb, 0))
			break;
	} while (1);

	/* if current_out is the last element of list -> exchange
	 * with first empty slot so that only first 16 elements used
	 * as reference */

	if (NULL == dpb->current_out)
		return;

	if ((pic_struct != BOTFIELD) || !find) {
		u32 i, loop = 0;
		u32 found = 0;
		do {
			found = 0;
			for (i = 0; i <= dpb->dpb_size; i++) {
				if (dpb->buffer[i] == dpb->current_out) {
					found = 1;
					break;
				}

				if (NULL == dpb->buffer[i]) {
					dpb->buffer[i] = dpb->current_out;
					dpb->current_out->dpb_idx = i;
					found = 1;
					break;
				}
			}

			/*change with nonreference frame*/
			if ((dpb->current_out == dpb->buffer[dpb->dpb_size]) &&
			    found) {
				for (i = 0; i < dpb->dpb_size; i++) {
					if (!dpb->buffer[i]->to_be_displayed &&
					    !IS_REFERENCE(dpb->buffer[i], 0) &&
					    !IS_REFERENCE(dpb->buffer[i], 1)) {
						struct dpb_picture_t tmp_pic =
						    *dpb->current_out;

						*dpb->current_out =
						    *dpb->buffer[i];
						*dpb->buffer[i] = tmp_pic;
						dpb->current_out =
						    dpb->buffer[i];
						break;
					}
				}
			}

			if (!found) {
				VPU_DRV_DBG("no dpb_slot for current_out\n");
#if SHOW_DPB
				h264bsd_dpb_dump(dpb);
#endif
				/*free(dpb);*/
				h264_dpb_try_clear_slot(dpb);
				loop++;
			}

		} while (!found && loop < 2);
	}
}

/*----------------------------------------------------------------------------

	function: h264bsd_get_ref_pic_data_vlc_mode

	functional description:
		function to get reference picture data from the reference
		picture list

	returns:
		pointer to desired reference picture data
		NULL if invalid index or non-existing picture referred

-----------------------------------------------------------------------------*/

u8 *h264bsd_get_ref_pic_data_vlc_mode(const struct dpb_storage_t *dpb,
	u32 index, u32 field_mode)
{
	if (!field_mode) {
		if (index >= dpb->dpb_size)
			return NULL;
		else if (!IS_EXISTING(dpb->buffer[index], FRAME))
			return NULL;
		else
			return (u8 *)(dpb->buffer[index]->data->vir_addr);
	} else {
		const u32 field = (index & 1) ? BOTFIELD : TOPFIELD;
		if (index / 2 >= dpb->dpb_size)
			return NULL;
		else if (!IS_EXISTING(dpb->buffer[index / 2], field))
			return NULL;
		else
			return (u8 *)(dpb->buffer[index / 2]->data->vir_addr);
	}
}

#if SHOW_DPB
void h264bsd_dpb_dump(struct dpb_storage_t *dpb)
{
	struct dpb_picture_t *tmp;

	list_for_each_entry(tmp, &dpb->dpb_list, list) {
		VPU_DRV_PRT(4, "normal list: dpb_idx %d", tmp->dpb_idx);
		VPU_DRV_PRT(4, "pic_num %d frame_num %d",
			    tmp->pic_num, tmp->frame_num);
		VPU_DRV_PRT(4, "poc %d to_be_displayed %d IS_REFERENCE_F %d\n",
			    GET_POC(tmp), tmp->to_be_displayed,
			    IS_REFERENCE_F(tmp));
	}
	if (dpb->current_out) {
		tmp = dpb->current_out;
		VPU_DRV_PRT(4, "current_out : dpb_idx %d", tmp->dpb_idx);
		VPU_DRV_PRT(4, "pic_num %d frame_num %d",
			    tmp->pic_num, tmp->frame_num);
		VPU_DRV_PRT(4, "poc %d to_be_displayed %d IS_REFERENCE_F %d\n",
			    GET_POC(tmp), tmp->to_be_displayed,
			    IS_REFERENCE_F(tmp));
	}
	if (dpb->previous_out) {
		tmp = dpb->previous_out;
		VPU_DRV_PRT(4, "previous_out: dpb_idx %d", tmp->dpb_idx);
		VPU_DRV_PRT(4, "pic_num %d frame_num %d",
			    tmp->pic_num, tmp->frame_num);
		VPU_DRV_PRT(4, "poc %d to_be_displayed %d IS_REFERENCE_F %d\n",
			    GET_POC(tmp), tmp->to_be_displayed,
			    IS_REFERENCE_F(tmp));
	}
	VPU_DRV_ERR("last_pic_order_cnt %d\n", dpb->last_pic_order_cnt);

	return;
}
#endif

/*----------------------------------------------------------------------------

	function: h264bsd_allocate_dpb_image

	functional description:
		function to allocate memory for a image. _this function does
		not really allocate any memory but reserves one of the buffer
		positions for decoding of current picture

	returns:
		pointer to memory area for the image

-----------------------------------------------------------------------------*/

void *h264bsd_allocate_dpb_image(struct storage_t *p_storage,
	struct dpb_storage_t *dpb)
{
	struct dpb_mem_t *p_mem = NULL;
	/*s32 failed = 0;

	   struct seq_param_set_t *p_sps = p_storage->active_sps;
	   u32 picwidth = p_sps->pic_width_in_mbs*16;
	   u32 picheight = p_sps->pic_height_in_mbs*16; */
	struct dpb_picture_t *current_out = NULL;

	dpb->vpumem_ctx = p_storage->vpumem_ctx;

	p_mem = new_dpb_mem(dpb);

	if (NULL == p_mem) {
		VPU_DRV_ERR("failed");
		return NULL;
	}

	if (dpb->current_out)
		VPU_DRV_ERR("found current_out is not NULL\n");

	current_out = new_dpb_slot(dpb);
	if (current_out == NULL) {
		VPU_DRV_ERR("new_dpb_slot failed\n");
		return NULL;
	}

	/*if(dpb->ts_en)
	   {
	   int i;
	   u32 *p = p_mem->mem.vir_addr;*/
	   /*LOGE("dpb->pic_width=%d, %d", picwidth, picheight);*/
	   /*for(i=0;i<picheight;i++)
	   p[i*picwidth/4] = 0x66339988;
	   VPU_mem_clean(&p_mem->mem);
	   } */

	current_out->status[0] = EMPTY;
	current_out->status[1] = EMPTY;
	current_out->data = p_mem;
	current_out->dpb_idx = dpb->dpb_size + 1;
	current_out->h264hw_status[0] = 0;
	current_out->h264hw_status[1] = 0;
	dpb->current_out = current_out;
	dpb->previous_out = current_out;
	p_mem->mem_status |= MEM_DPB_USE;
	dpb->current_phy_addr = p_mem->phy_addr;
	dpb->current_vir_addr = p_mem->vir_addr;

	return p_mem;
}

/*----------------------------------------------------------------------------

	function: _sliding_window_ref_pic_marking

	functional description:
		function to perform sliding window refence picture marking
		process

	outputs:
		ROCKCHIP_OK      success
		ROCKCHIP_NOK     failure, no short-term reference frame
			found that could be marked unused

-----------------------------------------------------------------------------*/

static u32 _sliding_window_ref_pic_marking(struct dpb_storage_t *dpb)
{
	VPU_DRV_DBG("_sliding_window_ref_pic_marking");
	if (dpb->num_ref_frames < dpb->max_ref_frames) {
		VPU_DRV_DBG("=%d, %d\n", dpb->num_ref_frames,
			    dpb->max_ref_frames);
		return ROCKCHIP_OK;
	} else {
		s32 pic_num = 0;
		struct dpb_picture_t *dpb_pic = NULL, *tmp = NULL;
		VPU_DRV_DBG("\n");
		list_for_each_entry(tmp, &dpb->dpb_list, list) {
			if (tmp != dpb->current_out && IS_SHORT_TERM_F(tmp)) {
				VPU_DRV_DBG("tmp->poc=%d, picnum=%d, 0x%x\n",
					    GET_POC(tmp), tmp->pic_num, tmp);
				if (tmp->pic_num < pic_num ||
				    dpb_pic == NULL) {
					dpb_pic = tmp;
					pic_num = tmp->pic_num;
				}
			}
		}
		if (dpb_pic) {
			SET_STATUS(dpb_pic, UNUSED, FRAME);
			_dpb_buf_free(dpb, dpb_pic);

			return ROCKCHIP_OK;
		}
	}

	return ROCKCHIP_NOK;
}

/*----------------------------------------------------------------------------

	function: h264bsd_init_dpb

	functional description:
		function to initialize DPB. _reserves memories for the buffer,
		reference picture list and output buffer. dpb_size indicates
		the maximum DPB size indicated by the level_idc in the stream.
		if no_reordering flag is ROCKCHIP_FALSE the DPB stores dpb_size
		pictures
		for display reordering purposes. _on the other hand, if the
		flag is ROCKCHIP_TRUE the DPB only stores max_ref_frames
		reference pictures and outputs all the pictures immediately.

	inputs:
		pic_size_in_mbs    picture size in macroblocks
		dpb_size         size of the DPB (number of pictures)
		max_ref_frames    max number of reference frames
		max_frame_num     max frame number
		no_reordering    flag to indicate that DPB does not have to
			    prepare to reorder frames for display

	outputs:
		dpb             pointer to dpb data storage

	returns:
		ROCKCHIP_OK       success
		MEMORY_ALLOCATION_ERROR if memory allocation failed

-----------------------------------------------------------------------------*/

u32 h264bsd_init_dpb(struct dpb_storage_t *dpb,
		     u32 pic_size_in_mbs,
		     u32 dpb_size,
		     u32 max_ref_frames, u32 max_frame_num,
		     u32 mono_chrome, u32 is_high_supported, u32 ts_en)
{
	u32 i;
	u32 pic_buff_size;

	ASSERT(pic_size_in_mbs);
	ASSERT(max_ref_frames <= MAX_NUM_REF_PICS);
	ASSERT(max_ref_frames <= dpb_size);
	ASSERT(max_frame_num);
	ASSERT(dpb_size);

	/* we trust our memset; ignore return value */
	memset(dpb, 0, sizeof(*dpb));	/* make sure all is clean */
	INIT_LIST_HEAD(&dpb->mem_list);
	INIT_LIST_HEAD(&dpb->dpb_list);
	INIT_LIST_HEAD(&dpb->dpb_free);
	INIT_LIST_HEAD(&dpb->out_list);
	dpb->pic_size_in_mbs = pic_size_in_mbs;
	dpb->max_long_term_frame_idx = NO_LONG_TERM_FRAME_INDICES;
	dpb->max_ref_frames = MAX(max_ref_frames, 1);
	dpb->dpb_size = dpb_size;
	dpb->max_frame_num = max_frame_num;
	dpb->fullness = 0;
	dpb->num_ref_frames = 0;
	dpb->prev_ref_frame_num = 0;
	dpb->num_out = 0;
	dpb->last_pic_order_cnt = 0x7ffffff0;
	dpb->poc_interval = 2;
	dpb->ts_en = ts_en;
	dpb->resync_zone = 0;
	dpb->resync_poc = 0;

	if (is_high_supported) {
		/* yuv picture + direct mode motion vectors */
		pic_buff_size =
		    pic_size_in_mbs * ((mono_chrome ? 256 : 384) + 64);
		dpb->dir_mv_offset =
		    pic_size_in_mbs * (mono_chrome ? 256 : 384);
	} else {
		pic_buff_size = pic_size_in_mbs * 384;
	}

	dpb->picbuffsie = pic_buff_size;

	INIT_LIST_HEAD(&dpb->mem_list);
	INIT_LIST_HEAD(&dpb->dpb_list);
	INIT_LIST_HEAD(&dpb->dpb_free);
	INIT_LIST_HEAD(&dpb->out_list);

	VPU_DRV_DBG("DPBSIZE IS %d", dpb_size);
	for (i = 0; i <= dpb_size; i++)
		list_add_tail(&dpb->dpb_slot[i].list, &dpb->dpb_free);

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------

    function: h264bsd_reset_dpb

	functional description:
	    function to reset DPB. _this function should be called when an IDR
	    slice (other than the first) activates new sequence parameter set.
	    _function calls h264bsd_free_dpb to free old allocated memories and
	    h264bsd_init_dpb to re-initialize the DPB. _same inputs, outputs
	    and returns as for h264bsd_init_dpb.

-----------------------------------------------------------------------------*/

u32 h264bsd_reset_dpb(struct dpb_storage_t *dpb,
		      u32 pic_size_in_mbs,
		      u32 dpb_size,
		      u32 max_ref_frames, u32 max_frame_num,
		      u32 mono_chrome, u32 is_high_supported, u32 ts_en)
{
	ASSERT(pic_size_in_mbs);
	ASSERT(max_ref_frames <= MAX_NUM_REF_PICS);
	ASSERT(max_ref_frames <= dpb_size);
	ASSERT(max_frame_num);
	ASSERT(dpb_size);

	if (dpb->pic_size_in_mbs == pic_size_in_mbs) {
		dpb->max_long_term_frame_idx = NO_LONG_TERM_FRAME_INDICES;
		dpb->max_ref_frames =
		    (max_ref_frames != 0) ? max_ref_frames : 1;
		dpb->max_frame_num = max_frame_num;
		dpb->flushed = 0;

		if (dpb->dpb_size == dpb_size) {
			/* number of pictures and DPB size are not changing */
			/* no need to reallocate DPB */
			return ROCKCHIP_OK;
		}
	}

	h264bsd_free_dpb(dpb);

	return h264bsd_init_dpb(dpb, pic_size_in_mbs, dpb_size, max_ref_frames,
				max_frame_num, mono_chrome, is_high_supported,
				ts_en);
}

/*----------------------------------------------------------------------------

    function: _set_pic_nums

	functional description:
	    function to set pic_num values for short-term pictures in the
	    buffer. _numbering of pictures is based on frame numbers and as
	    frame numbers are modulo max_frame_num -> frame numbers of older
	    pictures in the buffer may be bigger than the curr_frame_num.
	    pic_nums will be set so that current frame has the largest pic_num
	    and all the short-term frames in the buffer will get smaller
	    pic_num
	    representing their "distance" from the current frame. _this
	    function kind of maps the modulo arithmetic back to normal.

-----------------------------------------------------------------------------*/

void _set_pic_nums(struct dpb_storage_t *dpb, u32 curr_frame_num)
{
	s32 frame_num_wrap;
	struct dpb_picture_t *dpb_pic;

	ASSERT(dpb);
	ASSERT(curr_frame_num < dpb->max_frame_num);

	list_for_each_entry(dpb_pic, &dpb->dpb_list, list) {
		if (IS_SHORT_TERM(dpb_pic, FRAME)) {
			/*buffer is short term?*/
			if (dpb_pic->frame_num > curr_frame_num)
				frame_num_wrap =
				    (s32) dpb_pic->frame_num -
				    (s32) dpb->max_frame_num;
			else
				frame_num_wrap = (s32) dpb_pic->frame_num;
			dpb_pic->pic_num = frame_num_wrap;
		}
	}
}

/*----------------------------------------------------------------------------

    _function: h264bsd_check_gaps_in_frame_num

	_functional description:
	    _function to check gaps in frame_num and generate non-existing
	    (short term) reference pictures if necessary. _this function should
	    be called only for non-IDR pictures.

	_inputs:
	    dpb         pointer to dpb data structure
	    frame_num    frame number of the current picture
	    is_ref_pic    flag to indicate if current picture is a reference or
			non-reference picture

	_outputs:
	    dpb         'buffer' possibly modified by inserting non-existing
			pictures with sliding window marking process

	_returns:
	    ROCKCHIP_OK   success
	    ROCKCHIP_NOK  error in sliding window reference picture marking or
			frame_num equal to previous reference frame used for
			a reference picture

-----------------------------------------------------------------------------*/
u32 h264bsd_check_gaps_in_frame_num(struct storage_t *p_storage,
	struct dpb_storage_t *dpb, u32 frm_num, u32 is_ref_pic,
	u32 gaps_allowed)
{
	u32 un_used_short_term_frame_num;

	ASSERT(dpb);
	ASSERT(dpb->fullness <= dpb->dpb_size);
	ASSERT(frm_num < dpb->max_frame_num);

	if (!gaps_allowed)
		return ROCKCHIP_OK;

	VPU_DRV_ERR("h264bsd_check_gaps_in_frame_num");

	if (frm_num != dpb->prev_ref_frame_num &&
	    frm_num != ((dpb->prev_ref_frame_num + 1) % dpb->max_frame_num)) {
		un_used_short_term_frame_num =
		    (dpb->prev_ref_frame_num + 1) % dpb->max_frame_num;

		do {
			/* store data pointer of last buffer position to be
			 * used as next "allocated" data pointer. if last
			 * buffer position after this process contains
			 * data pointer located in out_buf (buffer placed
			 * in the output shall not be overwritten by the
			 * current picture) */
			(void)h264bsd_allocate_dpb_image(p_storage, dpb);

			_set_pic_nums(dpb, un_used_short_term_frame_num);

			if (_sliding_window_ref_pic_marking(dpb) !=
			    ROCKCHIP_OK)
				return ROCKCHIP_NOK;

			SET_STATUS(dpb->current_out, NON_EXISTING, FRAME);
			dpb->current_out->frame_num =
			    un_used_short_term_frame_num;
			dpb->current_out->pic_num =
			    (s32) un_used_short_term_frame_num;
			dpb->current_out->pic_order_cnt[0] = 0;
			dpb->current_out->pic_order_cnt[1] = 0;
			dpb->current_out->to_be_displayed = ROCKCHIP_FALSE;
			dpb->fullness++;
			dpb->num_ref_frames++;

			/* output pictures if buffer full */
			h264_dpb_update_output_list(dpb, 0);

			un_used_short_term_frame_num =
			    (un_used_short_term_frame_num +
			     1) % dpb->max_frame_num;

		} while (un_used_short_term_frame_num != frm_num);

		/*(void)h264bsd_allocate_dpb_image(dpb);*/
		/* pictures placed in output buffer -> check that 'data' in
		 * buffer position dpb_size is not in the output buffer
		 * (this will be "allocated" by h264bsd_allocate_dpb_image)
		 * if it is -> exchange data pointer with the one stored
		 * in the beginning */
	} else if (is_ref_pic && frm_num == dpb->prev_ref_frame_num) {
		/* frame_num for reference pictures shall not be the same as
		 * for previous reference picture, otherwise accesses to
		 * pictures in the buffer cannot be solved unambiguously */
		return ROCKCHIP_NOK;
	}

	/* save current frame_num in prev_ref_frame_num. _for non-reference
	 * frame prev_frame_num is set to frame number of last non-existing
	 * frame above */
	if (is_ref_pic)
		dpb->prev_ref_frame_num = frm_num;
	else if (frm_num != dpb->prev_ref_frame_num)
		dpb->prev_ref_frame_num =
		    (frm_num + dpb->max_frame_num - 1) % dpb->max_frame_num;

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------

    function: _find_smallest_pic_order_cnt

	functional description:
	    function to find picture with smallest picture order count. this
	    will be the next picture in display order.

	returns:
	    pointer to the picture, NULL if no pictures to be displayed

-----------------------------------------------------------------------------*/
#if SHOW_SMALL_POC
#define SMALL_POC_LOG(fmt, args...)       VPU_DRV_DBG(fmt, args...)
#else
#define SMALL_POC_LOG(fmt, args...)
#endif

struct dpb_picture_t *_find_smallest_pic_order_cnt(struct dpb_storage_t *dpb,
	u32 flush)
{
	/*u32 i = 0; */
	s32 pic_order_cnt;
	struct dpb_picture_t *dpb_pic = NULL, *tmp = NULL;
	u32 isfull = 0;

	ASSERT(dpb);

	if (!dpb->ts_en) {
		if ((dpb->current_out) && (dpb->current_out->is_field_pic))
			isfull = (dpb->fullness > dpb->dpb_size) &&
			(dpb->current_out->is_field_pic == 3);
		else
			isfull = (dpb->fullness > dpb->dpb_size);
	} else {
		isfull = (dpb->fullness > dpb->dpb_size);
	}

	pic_order_cnt = 0x7FFFFFFF;

#if SHOW_SMALL_POC
	VPU_DRV_ERR
	    ("fullness %d, dpb_size %d flush %d, num_ref_frames %d\n",
	     dpb->fullness, dpb->dpb_size, flush, dpb->num_ref_frames);
	h264bsd_dpb_dump(dpb);
#endif

	if (dpb->num_ref_frames > dpb->fullness)
		VPU_DRV_DBG("fullness not equal dpb->num_ref_frames\n");

	list_for_each_entry(dpb_pic, &dpb->dpb_list, list) {
		s32 poc = GET_POC(dpb_pic);
		if (!dpb_pic->to_be_displayed) {
			SMALL_POC_LOG
			    ("POC=%d,to_be_displayed phy=0x%x continue\n", poc,
			     dpb_pic->data->mem.phy_addr);
			continue;
		} else {
			SMALL_POC_LOG("POC=%d,  phy=0x%x\n", poc,
				      dpb_pic->data->mem.phy_addr);
		}

		if (poc >= pic_order_cnt) {
			SMALL_POC_LOG("continue poc >= pic_order_cnt", poc,
				      pic_order_cnt);
			continue;
		}

		if (!flush && !isfull) {
			SMALL_POC_LOG("!flush && !isfull");
			if (0x7FFFFFF0 == dpb->last_pic_order_cnt) {
				SMALL_POC_LOG
				    ("0x7FFFFFF0 == dpb->last_pic_order_cnt");
				if (dpb->minus_poc) {
					SMALL_POC_LOG
					    ("continue dpb->minus_poc");
					continue;
				}

				if (dpb->current_out) {
					struct dpb_picture_t *curr =
						dpb->current_out;
					if (curr->is_field_pic == 1 ||
					    curr->is_field_pic == 2)
						continue;
				}
				if (dpb->fullness == 1) {
					SMALL_POC_LOG("\n");
					continue;
				}
			}

			if ((dpb->fullness <= dpb->dpb_size) &&
			    dpb->ts_en == 1) {
				SMALL_POC_LOG("\n");
				continue;
			}

			if ((poc >
			     dpb->last_pic_order_cnt + dpb->poc_interval)) {
				SMALL_POC_LOG("\n");
				continue;
			}

			if ((dpb->last_pic_order_cnt == 0) &&
			    (dpb_pic->frame_num == 1)) {
				SMALL_POC_LOG("\n");
				tmp = dpb_pic;
				pic_order_cnt = dpb_pic->pic_order_cnt[0];
				break;
			}
		}

		if (!flush) {
			SMALL_POC_LOG("!flush");
			/* not output incompelte field*/
			if (dpb->current_out) {
				if ((dpb_pic == dpb->current_out) &&
				    (dpb_pic->is_field_pic != 0 &&
				     dpb_pic->is_field_pic != 0x3)) {
					if (isfull)
						/*dpb full*/
						pic_order_cnt = poc;
					if (tmp && isfull)
						/*dpb full*/
						tmp = GET_POC(tmp) > poc ?
						NULL : tmp;
					continue;
				}
			} else {
				if (dpb_pic->is_field_pic != 0 &&
				    dpb_pic->is_field_pic != 0x3)
					continue;
			}
		}

		if (dpb_pic->pic_order_cnt[1] >= pic_order_cnt) {
			DEBUG_PRINT(("HEP %d %d\n", dpb_pic->pic_order_cnt[1],
				     pic_order_cnt));
		}
		tmp = dpb_pic;
		pic_order_cnt = dpb_pic->pic_order_cnt[0];
	}

	if ((tmp) && (dpb->last_pic_order_cnt == 0) && (pic_order_cnt > 0)) {
		if (pic_order_cnt > 2)
			dpb->poc_interval = 2;
		else
			dpb->poc_interval =
			    pic_order_cnt - dpb->last_pic_order_cnt;
	}

	if (tmp)
		VPU_DRV_DBG("poc compare end %d!\n", GET_POC(tmp));

	return tmp;
}

/*----------------------------------------------------------------------------

    function: _output_picture

	functional description:
	    function to put next display order picture into the output buffer.

	returns:
	    ROCKCHIP_OK      success
	    ROCKCHIP_NOK     no pictures to display

-----------------------------------------------------------------------------*/

u32 _output_picture(struct dpb_storage_t *dpb, u32 flush)
{
	struct dpb_picture_t *tmp;
	struct dpb_out_picture_t *dpb_out;

	ASSERT(dpb);

	tmp = _find_smallest_pic_order_cnt(dpb, flush);

	/* no pictures to be displayed */
	if (tmp == NULL)
		return ROCKCHIP_NOK;

	/* remove it from DPB */
	tmp->to_be_displayed = ROCKCHIP_FALSE;
/*
    if (!dpb->is_flash_player) {
	if ((0x7ffffff0 != dpb->last_pic_order_cnt) &&
	    (GET_POC(tmp) < dpb->last_pic_order_cnt))
	{
	    if(!IS_REFERENCE_F(tmp))
	    {
		dpb->fullness--;
	    }
	    return ROCKCHIP_NOK;
	}
    }
*/

	/* updated output list */
	/*dpb_out = &dpb->out_buf[dpb->out_indexW]; *//* next output */
	dpb_out = new_out_slot(dpb);
	if (NULL == dpb_out)
		return ROCKCHIP_NOK;
	dpb_out->data = tmp->data;
	dpb_out->is_idr = tmp->is_idr;
	dpb_out->pic_id = tmp->pic_id;
	dpb_out->num_err_mbs = tmp->num_err_mbs;
	if (dpb->resync_zone) {
		dpb->resync_zone--;
		if (GET_POC(tmp) < dpb->resync_poc)
			dpb_out->num_err_mbs = 1;
	}
	dpb_out->interlaced = dpb->interlaced;
	dpb_out->field_picture = 0;
	dpb_out->_time_low = tmp->_time_low;
	dpb_out->_time_high = tmp->_time_high;
	dpb_out->is_field_pic = tmp->is_field_pic;
	dpb_out->h264hw_status[0] = tmp->h264hw_status[0];
	dpb_out->h264hw_status[1] = tmp->h264hw_status[1];
	dpb->last_pic_order_cnt = GET_POC(tmp);

	dpb_out->data->mem_status |= MEM_OUT_USE;

	/*dpb->mem_stat[tmp->mem_idx] |= MEM_STAT_OUT;*/

	if (tmp->is_field_pic) {
		if (tmp->status[0] == EMPTY || tmp->status[1] == EMPTY) {
			dpb_out->field_picture = 1;
			dpb_out->top_field = (tmp->status[0] == EMPTY) ? 0 : 1;

			DEBUG_PRINT(("dec pic %d MISSING FIELD! %s\n",
				     dpb_out->pic_id,
				     dpb_out->top_field ? "BOTTOM" : "TOP"));
		}
	}

	if ((tmp->is_field_pic == 1) || (tmp->is_field_pic == 2)) {
		VPU_DRV_ERR("find olny one field output! poc0=%d, poc1=%d",
			    tmp->pic_order_cnt[0], tmp->pic_order_cnt[1]);
		if ((tmp->status[0] == EMPTY) && IS_EXISTING(tmp, 1))
			SET_STATUS(tmp, UNUSED, 1);

		if ((tmp->status[1] == EMPTY) && IS_EXISTING(tmp, 0))
			SET_STATUS(tmp, UNUSED, 0);
	}

	dpb->num_out++;

	if (IS_UNUSED(tmp, TOPFIELD) || IS_UNUSED(tmp, BOTFIELD)) {
		free_dpb_mem_from_dpb(&tmp->data);
		if (dpb->buffer[tmp->dpb_idx])
			free_dpb_slot(dpb, &dpb->buffer[tmp->dpb_idx]);
		else
			free_dpb_slot(dpb, &dpb->current_out);
		if (tmp == dpb->current_out)
			dpb->current_out = NULL;
	}

	if (!IS_REFERENCE_F(tmp))
		dpb->fullness--;

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------

    _function: h264bsd_dpb_output_picture

	_functional description:
	    _function to get next display order picture from the output buffer.

	_return:
	    pointer to output picture structure, NULL if no pictures to
	    display

-----------------------------------------------------------------------------*/

u32 h264bsd_dpb_output_picture(struct dpb_storage_t *dpb, void *ptr)
{
	struct H264_dec_picture *p_output = (struct H264_dec_picture *)ptr;

#if SHOW_DPB
	VPU_DRV_ERR("h264bsd_dpb_output_picture num_out %d\n", dpb->num_out);
#endif
	if (dpb->num_out && !list_empty(&dpb->out_list)) {
		struct dpb_out_picture_t *p_out =
		    list_entry(dpb->out_list.next,
			       struct dpb_out_picture_t, list);
		dpb->num_out--;

		{
			p_output->_time_low = p_out->_time_low;
			p_output->_time_high = p_out->_time_high;

			vpu_mem_duplicate(&p_output->lineardata,
					  &p_out->data->mem);
			p_output->p_output_picture =
			    (u8 *)p_out->data->vir_addr;
			p_output->output_picture_bus_address =
			    p_out->data->phy_addr;

			_out_buf_free(dpb, p_out);

			p_output->pic_id = p_out->pic_id;
			p_output->is_idr_picture = p_out->is_idr;
			p_output->nbr_of_err_mbs = p_out->num_err_mbs;

			p_output->interlaced = p_out->interlaced;
			/*p_output->field_picture = p_out->field_picture;*/
			/*p_output->top_field = p_out->top_field;*/

			free_out_slot(p_out);

			return 1;
		}
	}
	return 0;
}

/*----------------------------------------------------------------------------

    function: h264bsd_flush_dpb

	functional description:
	    function to flush the DPB. _function puts all pictures needed for
	    display into the output buffer. _this function shall be called in
	    the end of the stream to obtain pictures buffered for display
	    re-ordering purposes.

-----------------------------------------------------------------------------*/
void h264bsd_flush_dpb(struct dpb_storage_t *dpb)
{
	dpb->flushed = 1;

	/* output all pictures */
#if SHOW_DPB
	VPU_DRV_ERR("h264bsd_flush_dpb\n");
#endif

	if (dpb->dpb_list.next && dpb->dpb_list.prev) {
		struct dpb_picture_t *dpb_pic, *tmp;
		list_for_each_entry_safe(dpb_pic, tmp, &dpb->dpb_list, list) {
			if (dpb_pic && IS_REFERENCE_F(dpb_pic)) {
				SET_STATUS(dpb_pic, UNUSED, FRAME);
				_dpb_buf_free(dpb, dpb_pic);
			}
		}
		while (_output_picture(dpb, 1) == ROCKCHIP_OK)
			;
	}
	dpb->last_pic_order_cnt = 0x7ffffff0;
}

/*----------------------------------------------------------------------------

	function: h264bsd_free_dpb

	functional description:
	function to free memories reserved for the DPB.

-----------------------------------------------------------------------------*/

void h264bsd_free_dpb(struct dpb_storage_t *dpb)
{
	struct dpb_out_picture_t *p_out, *n_out;
	struct dpb_picture_t *p_slt, *n_slt;

	ASSERT(dpb);

	if (dpb->out_list.next && dpb->out_list.prev) {
		list_for_each_entry_safe(p_out, n_out, &dpb->out_list, list) {
			if (p_out->data)
				free_dpb_mem_from_out(&p_out->data);
			free_out_slot(p_out);
		}
	}

	if (dpb->dpb_list.next && dpb->dpb_list.prev) {
		list_for_each_entry_safe(p_slt, n_slt, &dpb->dpb_list, list) {
			if (p_slt->data && DPBMEM_IS_AVAIL(p_slt->data))
				free_dpb_mem(&p_slt->data);
			free_dpb_slot(dpb, &dpb->buffer[p_slt->dpb_idx]);
		}
	}
}

/*----------------------------------------------------------------------------

	function: _shell_sort

	functional description:
	sort pictures in the buffer. _function implements _shell's method,
	i.e. diminishing increment sort. see e.g. "numerical recipes in C"
	for more information.

-----------------------------------------------------------------------------*/

void _shell_sort(struct dpb_storage_t *dpb, u32 *list, u32 type, s32 par)
{
	u32 i, j;
	u32 step;
	u32 tmp;
	struct dpb_picture_t **p_pic = dpb->buffer;
	u32 num = dpb->dpb_size + 1;

	step = 7;

	while (step) {
		for (i = step; i < num; i++) {
			tmp = list[i];
			j = i;
			while (j >= step &&
			       (type ?
				_compare_pictures_b(p_pic[list[j - step]],
						    p_pic[tmp],
						    par) :
				_compare_pictures(p_pic[list[j - step]],
						  p_pic[tmp])) > 0) {
				list[j] = list[j - step];
				j -= step;
			}
			list[j] = tmp;
		}
		step >>= 1;
	}
}

/*----------------------------------------------------------------------------

	function: _shell_sort_f

	functional description:
	sort pictures in the buffer. _function implements _shell's method,
	i.e. diminishing increment sort. _see e.g. "_numerical _recipes in C"
	for more information.

-----------------------------------------------------------------------------*/

void _shell_sort_f(struct dpb_storage_t *dpb, u32 *list, u32 type, s32 par)
{
	u32 i, j;
	u32 step;
	u32 tmp;
	struct dpb_picture_t **p_pic = dpb->buffer;
	u32 num = dpb->dpb_size + 1;

	step = 7;

	while (step) {
		for (i = step; i < num; i++) {
			tmp = list[i];
			j = i;
			while (j >= step &&
			       (type ?
				_compare_fields_b(p_pic[list[j - step]],
						  p_pic[tmp],
						  par) :
				_compare_fields(p_pic[list[j - step]],
						p_pic[tmp])) > 0) {
				list[j] = list[j - step];
				j -= step;
			}
			list[j] = tmp;
		}
		step >>= 1;
	}
}

/* picture marked as unused and not to be displayed -> buffer is free for next
 * decoded pictures */
u32 _dpb_buf_free(struct dpb_storage_t *dpb, struct dpb_picture_t *p)
{
	dpb->num_ref_frames--;

#if SHOW_DPB
	VPU_DRV_ERR("_dpb_buf_free poc %d\n", GET_POC(p));
#endif

	if (!p->to_be_displayed) {
		VPU_DRV_DBG("_dpb_buf_free poc=%d\n", GET_POC(p));
		free_dpb_mem_from_dpb(&p->data);
		if (dpb->buffer[p->dpb_idx])
			free_dpb_slot(dpb, &dpb->buffer[p->dpb_idx]);
		dpb->fullness--;
	}

	return 0;
}

/* picture removed from output list -> add to free buffers if not used for
 * reference anymore */
u32 _out_buf_free(struct dpb_storage_t *dpb, struct dpb_out_picture_t *p)
{
	if (0 == free_dpb_mem_from_out(&p->data))
		;/*dpb->mem_stat[p->mem_idx] &= ~MEM_STAT_OUT;*/

	return 0;
}

void h264dec_error_con_ceal_ment_p1(struct dec_container_t *p_dec_cont,
	struct dpb_picture_t *current_out, struct seq_param_set_t *p_sps)
{
	struct storage_t *p_storage = &p_dec_cont->storage;
	struct dpb_storage_t *dpb = p_storage->dpb;
	struct dpb_picture_t *dpb_pic = NULL;
	struct dpb_picture_t *tmp = NULL;
	s32 pocdelat = 0x7FFFFFFF;
	s32 current_poc = GET_POC(current_out);

	if (!(current_out->h264hw_status[0] & 0x1000)) {
		if (p_dec_cont->ts_en == 3) {
			p_dec_cont->dommco5 = 1;
			return;
		}
		list_for_each_entry(dpb_pic, &dpb->dpb_list, list) {
			s32 poc = GET_POC(dpb_pic);

			if (poc >= current_poc)
				poc -= current_poc;
			else
				poc = current_poc - poc;

			if ((poc >= pocdelat) ||
			    (!(dpb_pic->h264hw_status[0] & 0x1000)))
				continue;

			pocdelat = poc;
			tmp = dpb_pic;
		}

		if (tmp == NULL) {
			pocdelat = 0x7FFFFFFF;
			tmp = NULL;
			dpb_pic = NULL;

			list_for_each_entry(dpb_pic, &dpb->dpb_list, list) {
				s32 poc = GET_POC(dpb_pic);

				if (poc >= current_poc)
					poc -= current_poc;
				else
					poc = current_poc - poc;

				if (poc >= pocdelat)
					continue;

				pocdelat = poc;
				tmp = dpb_pic;
			}

			if (tmp == NULL) {
				VPU_DRV_DBG
				    ("CAN NOT FIND REFRENCE BUFFER!,DO MMCO5");
				p_dec_cont->dommco5 = 1;
				return;
			}
		}
		{
			u32 picwidth = p_sps->pic_width_in_mbs * 16;
			u32 picheight = p_sps->pic_height_in_mbs * 16;
			u8 *ysrc = (u8 *)tmp->data->mem.vir_addr;
			u8 *csrc =
			    (u8 *)tmp->data->mem.vir_addr +
				picwidth * picheight;
			u8 *ydst =
			    (u8 *)dpb->current_out->data->mem.vir_addr;
			u8 *cdst =
			    (u8 *)dpb->current_out->data->mem.
			    vir_addr + picwidth * picheight;
			u8 *srcy, *dsty, *srcc, *dstc;
			u32 i;

			VPU_DRV_DBG
			    ("frame reference buffer's poc is=%d",
			     GET_POC(tmp));

			vpu_mem_invalidate(&dpb->current_out->data->mem);
			vpu_mem_invalidate(&tmp->data->mem); {
				u32 *p = (u32 *)ydst;
				for (i = 0; i < picheight; i++)
					if (p[i * picwidth / 4] ==
					    0x66339988) {
						VPU_DRV_DBG
						   ("FIND frame OUT %d",
						    i);
						break;
					}
				if (i & 0xf)
					i = i - (i & 0xf);
				if (i > 32)
					i -= 32;
				else
					i = 0;

				srcy = ysrc + i * picwidth;
				srcc = csrc + i * picwidth / 2;
				dsty = ydst + i * picwidth;
				dstc = cdst + i * picwidth / 2;
				for (; i < picheight; i++) {
					memcpy(dsty, srcy, picwidth);
					srcy += picwidth;
					dsty += picwidth;
					if (!(i & 2)) {
						memcpy(dstc, srcc, picwidth);
						srcc += picwidth;
						dstc += picwidth;
					}
				}
			}

			vpu_mem_clean(&dpb->current_out->data->mem);
		}
	}
}

void h264dec_error_con_ceal_ment_p2(struct dec_container_t *p_dec_cont,
	struct dpb_picture_t *current_out,
	struct seq_param_set_t *p_sps,
	u32 pic_struct)
{
	struct storage_t *p_storage = &p_dec_cont->storage;
	struct dpb_storage_t *dpb = p_storage->dpb;
	u32 status = current_out->h264hw_status[pic_struct];

	if (!(status & 0x1000)) {
		struct dpb_picture_t *dpb_pic = NULL;
		struct dpb_picture_t *tmp = NULL;
		s32 pocdelat = 0x7FFFFFFF;
		s32 current_poc = GET_POC(current_out);

		if (p_dec_cont->ts_en == 3) {
			p_dec_cont->dommco5 = 1;
			return;
		}
		VPU_DRV_DBG("current_out->h264hw_status[%d]=0x%x",
			    pic_struct,
			    status);

		if ((p_storage->slice_header->slice_type == I_SLICE) ||
		    (p_storage->slice_header->slice_type == (I_SLICE + 5))) {
			VPU_DRV_DBG("find I field has error, do mmco5");
			p_dec_cont->dommco5 = 1;
			return;
		}

		list_for_each_entry(dpb_pic, &dpb->dpb_list, list) {
			s32 poc = GET_POC(dpb_pic);

			if (poc >= current_poc)
				poc -= current_poc;
			else
				poc = current_poc - poc;

			if ((poc >= pocdelat) ||
			    (!(status & 0x1000)) ||
			    (dpb_pic == current_out))
				continue;

			pocdelat = poc;
			tmp = dpb_pic;
		}

		if (tmp == NULL) {
			pocdelat = 0x7FFFFFFF;
			tmp = NULL;
			dpb_pic = NULL;

			list_for_each_entry(dpb_pic, &dpb->dpb_list, list) {
				s32 poc = GET_POC(dpb_pic);

				if (poc >= current_poc)
					poc -= current_poc;
				else
					poc = current_poc - poc;

				if ((poc >= pocdelat) ||
				    (dpb_pic == current_out))
					continue;

				pocdelat = poc;
				tmp = dpb_pic;
			}

			if (tmp == NULL) {
				VPU_DRV_DBG("CAN NOT FIND REFRENCE BUFFER!");
				p_dec_cont->dommco5 = 1;
				return;
			}
		}

		{
			u32 picwidth = p_sps->pic_width_in_mbs * 16;
			u32 picheight = p_sps->pic_height_in_mbs * 16;
			u8 *ysrc = (u8 *)tmp->data->mem.vir_addr;
			u8 *csrc =
			    (u8 *)tmp->data->mem.vir_addr +
			    picwidth * picheight;
			u8 *ydst =
			    (u8 *)dpb->current_out->data->mem.vir_addr;
			u8 *cdst =
			    (u8 *)dpb->current_out->data->mem.
			    vir_addr + picwidth * picheight;
			u8 *srcy, *dsty, *srcc, *dstc;
			u32 i, j;

			VPU_DRV_DBG("reference buffer's poc is=%d",
				    GET_POC(tmp));

			vpu_mem_invalidate(&dpb->current_out->data->mem);
			vpu_mem_invalidate(&tmp->data->mem);

			if (!(status & 0x1000) && (pic_struct == 0)) {
				u32 *p = (u32 *)ydst;
				for (i = 0; i < picheight; i += 2)
					if (p[i * picwidth / 4] == 0x66339988) {
						VPU_DRV_DBG
						    ("FIND top field OUT %d",
						     i);
						break;
					}

				if (i & 2)
					i -= 2;
				if (i > 32)
					i -= 32;
				else
					i = 0;
				srcy = ysrc + i * picwidth;
				srcc = csrc + i * picwidth / 2;
				dsty = ydst + i * picwidth;
				dstc = cdst + i * picwidth / 2;
				for (; i < picheight; i += 2) {
					memcpy(dsty, srcy, picwidth);
					srcy += picwidth * 2;
					dsty += picwidth * 2;
					if (!(i & 2)) {
						memcpy(dstc, srcc,
						       picwidth);
						srcc += picwidth * 2;
						dstc += picwidth * 2;
					}
				}
			}

			if (!(status & 0x1000) && (pic_struct == 1)) {
				u32 *p = (u32 *)ydst;
				for (i = 1; i < picheight; i += 2)
					if (p[i * picwidth / 4] == 0x66339988) {
						VPU_DRV_DBG
						    ("FIND bottom field OUT %d",
						     i);
						break;
					}

				if (i & 2)
					i -= 2;
				j = (i + 1) / 2;
				if (i > 32)
					j -= 16;
				else
					j = 1;
				if (i > 32)
					i -= 32;
				else
					i = 1;
				srcy = ysrc + i * picwidth;
				srcc = csrc + j * picwidth;
				dsty = ydst + i * picwidth;
				dstc = cdst + j * picwidth;
				for (; i < picheight; i += 2) {
					memcpy(dsty, srcy, picwidth);
					srcy += (picwidth * 2);
					dsty += (picwidth * 2);
					if (!(i & 2)) {
						memcpy(dstc, srcc,
						       picwidth);
						srcc += picwidth * 2;
						dstc += picwidth * 2;
					}
				}
			}

			vpu_mem_clean(&dpb->current_out->data->mem);
		}
	}
}

void h264dec_error_con_ceal_ment(struct dec_container_t *p_dec_cont)
{
	struct storage_t *p_storage = &p_dec_cont->storage;
	struct dpb_storage_t *dpb = p_storage->dpb;
	/*struct slice_header_t *slice_header = p_storage->slice_header; */
	struct dpb_picture_t *current_out = dpb->current_out;
	struct seq_param_set_t *p_sps = p_dec_cont->storage.active_sps;
	u32 pic_struct;

	s32 poc, diff = (dpb->dpb_size * 2 + 6);
	s32 currpoc =
	    MIN(p_storage->poc->pic_order_cnt[0],
		p_storage->poc->pic_order_cnt[1]);
	/*s32 threshold = 200; */

	ASSERT((p_storage));

	if (!p_dec_cont->ts_en)
		return;

	if (NULL == dpb->current_out)
		return;

	if ((p_storage->slice_header->slice_type == (I_SLICE + 5)) ||
	    (p_storage->slice_header->slice_type == I_SLICE)) {
		u32 i, slicecnt = 0;
		struct dpb_storage_t *dpb = p_storage->dpb;
		struct dpb_picture_t **buffer = dpb->buffer;
		struct dpb_picture_t *tmp = NULL;

		for (i = 0; i < dpb->dpb_size; i++) {
			if (buffer[i] && buffer[i]->data)
				slicecnt++;
		}

		for (i = 0; i < dpb->dpb_size; i++) {
			if (buffer[i] && buffer[i]->data) {
				poc = GET_POC(buffer[i]);
				poc = currpoc - poc;
				if ((poc > diff) || (poc < -diff)) {
					if (IS_SHORT_TERM(buffer[i], FRAME) &&
					    !buffer[i]->to_be_displayed) {
						diff = poc > 0 ? poc : -poc;
						tmp = buffer[i];
					}
				}
			}
		}

		if ((tmp) && (!tmp->is_itype)) {
			VPU_DRV_DBG("remove not use reference buffer");
			VPU_DRV_PRT(4, " at long time! %d\n", diff);
			SET_STATUS(tmp, UNUSED, FRAME);
			if (IS_UNUSED(tmp, FRAME))
				_dpb_buf_free(dpb, tmp);
		}
	}

	if (p_storage->slice_header->field_pic_flag == 0) {
		current_out->h264hw_status[0] = p_dec_cont->h264hw_status[0];
		pic_struct = FRAME;
	} else {
		pic_struct = p_storage->slice_header->bottom_field_flag;
		current_out->h264hw_status[pic_struct] =
		    p_dec_cont->h264hw_status[pic_struct];
	}

	if (pic_struct < FRAME) {
		h264dec_error_con_ceal_ment_p2(p_dec_cont, current_out, p_sps,
					       pic_struct);
	} else {
		h264dec_error_con_ceal_ment_p1(p_dec_cont, current_out, p_sps);
	}
}
