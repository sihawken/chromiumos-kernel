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
-----------------------------------------------------------------------------*/

#include "../include/enccommon.h"
#include "../include/vp8picturebuffer.h"

/*----------------------------------------------------------------------------
	External compiler flags
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
	Module defines
-----------------------------------------------------------------------------*/

/* Enable this to print contents of picture buffer
#define TRACE_PIC_BUFFER*/

/*----------------------------------------------------------------------------
	Local function prototypes
-----------------------------------------------------------------------------*/
static s32 _alloc(struct ref_pic *ref_pic, s32 width, s32 height);
static void _ref_pic_list_initialization(struct pic_buffer *ref);
static void _reset_ref_pic(struct ref_pic *ref_pic);
#ifdef TRACE_PIC_BUFFER
static void _print_pic_buffer(struct pic_buffer *pic_buffer);
#endif

/*----------------------------------------------------------------------------
	_picture_buffer_alloc
-----------------------------------------------------------------------------*/
s32 _picture_buffer_alloc(struct pic_buffer *pic_buffer, s32 width, s32 height)
{
	s32 i;
	s32 ret;

	/* be sure that everything is initialized if something goes wrong */
	memset(pic_buffer->ref_pic, 0, sizeof(pic_buffer->ref_pic));
	memset(pic_buffer->ref_pic_list, 0, sizeof(pic_buffer->ref_pic_list));

	/* reference frame base (lum,cb) and macroblock stuff */
	for (i = 0; i < BUFFER_SIZE + 1; i++) {
		ret = _alloc(&pic_buffer->ref_pic[i], width, height);
		if (ret != ENCHW_OK) {
			_picture_buffer_free(pic_buffer);
			return ENCHW_NOK;
		}
		/* back reference pointer (pointer to itself) */
		pic_buffer->ref_pic[i].ref_pic = &pic_buffer->ref_pic[i];
	}
	pic_buffer->cur_pic = &pic_buffer->ref_pic[0];

	return ENCHW_OK;
}

/*----------------------------------------------------------------------------
	_picture_buffer_free
-----------------------------------------------------------------------------*/
void _picture_buffer_free(struct pic_buffer *pic_buffer)
{
	memset(pic_buffer->ref_pic, 0, sizeof(pic_buffer->ref_pic));
}

/*----------------------------------------------------------------------------
	alloc reserve memory of reference picture.
-----------------------------------------------------------------------------*/
s32 _alloc(struct ref_pic *ref_pic, s32 width, s32 height)
{
	ref_pic->picture.lum_width = width;
	ref_pic->picture.lum_height = height;
	ref_pic->picture.ch_width = width / 2;
	ref_pic->picture.ch_height = height / 2;
	ref_pic->picture.lum = 0;
	ref_pic->picture.cb = 0;

	return ENCHW_OK;
}

void _initialize_picture_buffer(struct pic_buffer *pic_buffer)
{
	s32 i;

	/* I frame (key frame) resets reference pictures */
	if (pic_buffer->cur_pic->i_frame) {
		pic_buffer->cur_pic->p_frame = false;
		pic_buffer->cur_pic->ipf = true;
		pic_buffer->cur_pic->grf = true;
		pic_buffer->cur_pic->arf = true;
		for (i = 0; i < BUFFER_SIZE + 1; i++) {
			if (&pic_buffer->ref_pic[i] != pic_buffer->cur_pic)
				_reset_ref_pic(&pic_buffer->ref_pic[i]);
		}
	}

	/* initialize reference picture list, note that API (user) can change
	 * reference picture list */
	for (i = 0; i < BUFFER_SIZE; i++)
		_reset_ref_pic(&pic_buffer->ref_pic_list[i]);
	_ref_pic_list_initialization(pic_buffer);
}

void _update_picture_buffer(struct pic_buffer *pic_buffer)
{
	struct ref_pic *cur_pic, *tmp, *ref_pic, *ref_pic_list;
	s32 i, j;

	ref_pic_list = pic_buffer->ref_pic_list;/* reference frame list */
	ref_pic = pic_buffer->ref_pic;	/* reference frame store */
	cur_pic = pic_buffer->cur_pic;	/* reconstructed picture */
	pic_buffer->last_pic = pic_buffer->cur_pic;

	/* reset old marks from reference frame store if user wants to change
	 * current ips/grf/arf frames. */

	/* input picture marking */
	for (i = 0; i < pic_buffer->size + 1; i++) {
		if (&ref_pic[i] == cur_pic)
			continue;
		if (cur_pic->ipf)
			ref_pic[i].ipf = false;
		if (cur_pic->grf)
			ref_pic[i].grf = false;
		if (cur_pic->arf)
			ref_pic[i].arf = false;
	}

	/* reference picture marking */
	for (i = 0; i < pic_buffer->size; i++) {
		for (j = 0; j < pic_buffer->size + 1; j++) {
			if (ref_pic_list[i].grf)
				ref_pic[j].grf = false;
			if (ref_pic_list[i].arf)
				ref_pic[j].arf = false;
		}
	}

	/* reference picture status is changed */
	for (i = 0; i < pic_buffer->size; i++) {
		if (ref_pic_list[i].grf)
			ref_pic_list[i].ref_pic->grf = true;
		if (ref_pic_list[i].arf)
			ref_pic_list[i].ref_pic->arf = true;
	}

	/* find new picture not used as reference and set it to new cur_pic */
	for (i = 0; i < pic_buffer->size + 1; i++) {
		tmp = &ref_pic[i];
		if (!tmp->ipf && !tmp->arf && !tmp->grf) {
			pic_buffer->cur_pic = &ref_pic[i];
			break;
		}
	}
}

void _ref_pic_list_initialization(struct pic_buffer *pic_buffer)
{
	struct ref_pic *cur_pic, *ref_pic, *ref_pic_list;
	s32 i, j = 0;

	ref_pic_list = pic_buffer->ref_pic_list;/* reference frame list */
	ref_pic = pic_buffer->ref_pic;	/* reference frame store */
	cur_pic = pic_buffer->cur_pic;	/* reconstructed picture */

	/* the first in the list is immediately previous picture. note that
	 * cur_pic (the picture under reconstruction) is skipped */
	for (i = 0; i < pic_buffer->size + 1; i++) {
		if (ref_pic[i].ipf && (&ref_pic[i] != cur_pic)) {
			ref_pic_list[j++] = ref_pic[i];
			break;
		}
	}

	/* the second in the list is golden frame */
	for (i = 0; i < pic_buffer->size + 1; i++) {
		if (ref_pic[i].grf && (&ref_pic[i] != cur_pic)) {
			ref_pic_list[j++] = ref_pic[i];
			break;
		}
	}

	/* the third in the list is alternative reference frame */
	for (i = 0; i < pic_buffer->size + 1; i++) {
		if (ref_pic[i].arf && (&ref_pic[i] != cur_pic)) {
			ref_pic_list[j] = ref_pic[i];
			break;
		}
	}

	/* reset the ipf/grf/arf flags */
	for (i = 0; i < pic_buffer->size; i++) {
		ref_pic_list[i].ipf = false;
		ref_pic_list[i].grf = false;
		ref_pic_list[i].arf = false;
	}
}

void _reset_ref_pic(struct ref_pic *ref_pic)
{
	ref_pic->poc = -1;
	ref_pic->i_frame = false;
	ref_pic->p_frame = false;
	ref_pic->show = false;
	ref_pic->ipf = false;
	ref_pic->arf = false;
	ref_pic->grf = false;
	ref_pic->search = false;
}

/*----------------------------------------------------------------------------
-	_picture_buffer_set_ref
-
-        set the ASIC reference and reconstructed frame buffers based
-        on the user preference and picture buffer.
-----------------------------------------------------------------------------*/
void _picture_buffer_set_ref(struct pic_buffer *pic_buffer,
	struct asic_data_s *asic)
{
	s32 i, ref_idx = -1, ref_idx2 = -1;
	struct ref_pic *ref_pic_list = pic_buffer->ref_pic_list;
	s32 no_grf = 0, no_arf = 0;

	/* amount of buffered frames limits grf/arf availability. */
	if (pic_buffer->size < 2) {
		no_grf = 1;
		pic_buffer->cur_pic->grf = false;
	}
	if (pic_buffer->size < 3) {
		no_arf = 1;
		pic_buffer->cur_pic->arf = false;
	}

	/* if current picture shall refresh grf/arf remove marks from
	   ref list */
	for (i = 0; i < pic_buffer->size; i++) {
		if (pic_buffer->cur_pic->grf || no_grf)
			pic_buffer->ref_pic_list[i].grf = false;
		if (pic_buffer->cur_pic->arf || no_arf)
			pic_buffer->ref_pic_list[i].arf = false;
	}

	/* ASIC can use one or two reference frame, use the first ones
	   marked. */
	for (i = 0; i < BUFFER_SIZE; i++) {
		if ((i < pic_buffer->size) && ref_pic_list[i].search) {
			if (ref_idx == -1)
				ref_idx = i;
			else if (ref_idx2 == -1)
				ref_idx2 = i;
			else
				ref_pic_list[i].search = 0;
		} else {
			ref_pic_list[i].search = 0;
		}
	}

	/* if no reference specified, use ipf */
	if (ref_idx == -1)
		ref_idx = 0;

	asic->regs.mv_ref_idx[0] = ref_idx;
	asic->regs.mv_ref_idx[1] = ref_idx;

	/* set the reference buffer for ASIC, no reference for intra frames */
	if (pic_buffer->cur_pic->p_frame) {
		/* mark the ref pic that is used */
		pic_buffer->ref_pic_list[ref_idx].search = 1;

		/* check that enough frame buffers is available. */
		ASSERT(ref_pic_list[ref_idx].picture.lum);

		asic->regs.internal_image_lum_base_r[0] =
		    ref_pic_list[ref_idx].picture.lum;
		asic->regs.internal_image_chr_base_r[0] =
		    ref_pic_list[ref_idx].picture.cb;
		asic->regs.internal_image_lum_base_r[1] =
		    ref_pic_list[ref_idx].picture.lum;
		asic->regs.internal_image_chr_base_r[1] =
		    ref_pic_list[ref_idx].picture.cb;
		asic->regs.mv_ref_idx[0] = ref_idx;
		asic->regs.mv_ref_idx[1] = ref_idx;
		asic->regs.ref2_enable = 0;

		/* enable second reference frame usage */
		if (ref_idx2 != -1) {
			asic->regs.internal_image_lum_base_r[1] =
			    ref_pic_list[ref_idx2].picture.lum;
			asic->regs.internal_image_chr_base_r[1] =
			    ref_pic_list[ref_idx2].picture.cb;
			asic->regs.mv_ref_idx[1] = ref_idx2;
			asic->regs.ref2_enable = 1;
		}
	}

	/* set the reconstructed frame buffer for ASIC. luma can be written
	 * to same buffer but chroma read and write buffers must be
	 * different. */
	asic->regs.rec_write_disable = 0;
	if (!pic_buffer->cur_pic->picture.lum) {
		struct ref_pic *cur_pic = pic_buffer->cur_pic;
		struct ref_pic *cand;
		s32 rec_idx = -1;

		/* no free luma buffer so we must "steal" a luma buffer from
		 * some other ref pic that is no longer needed. */
		for (i = 0; i < pic_buffer->size + 1; i++) {
			cand = &pic_buffer->ref_pic[i];
			if (cand == cur_pic)
				continue;
			if (((cur_pic->ipf | cand->ipf) == cur_pic->ipf) &&
			    ((cur_pic->grf | cand->grf) == cur_pic->grf) &&
			    ((cur_pic->arf | cand->arf) == cur_pic->arf))
				rec_idx = i;
		}

		if (rec_idx >= 0) {
			/* rec_idx is overwritten or unused so steal it */
			cur_pic->picture.lum =
			    pic_buffer->ref_pic[rec_idx].picture.lum;
			pic_buffer->ref_pic[rec_idx].picture.lum = 0;
		} else {
			/* _no available buffer found, must be no refresh */
			ASSERT((cur_pic->ipf | cur_pic->grf | cur_pic->arf) ==
			       0);
			asic->regs.rec_write_disable = 1;
		}
	}

	asic->regs.internal_image_lum_base_w = pic_buffer->cur_pic->picture.lum;
	asic->regs.internal_image_chr_base_w = pic_buffer->cur_pic->picture.cb;

	/* _for P-frames the chroma buffers must be different. */
	if (pic_buffer->cur_pic->p_frame)
		ASSERT(asic->regs.internal_image_chr_base_r[0] !=
		       asic->regs.internal_image_chr_base_w);

#ifdef TRACE_PIC_BUFFER
	_print_pic_buffer(pic_buffer);
#endif
}

#ifdef TRACE_PIC_BUFFER
void _print_pic_buffer(struct pic_buffer *pic_buffer)
{
	s32 i;
	ref_pic *ref_pic;

	ref_pic = pic_buffer->cur_pic;
	ALOGV("_current picture\n");
	ALOGV("_poc i_frame p_frame show ipf grf arf search:\n");
	ALOGV("%-3i %-7i %-7i %-4i %-3i %-3i %-3i %-6i %p %p %p %p\n",
	      ref_pic->poc,
	      ref_pic->i_frame,
	      ref_pic->p_frame,
	      ref_pic->show,
	      ref_pic->ipf,
	      ref_pic->grf,
	      ref_pic->arf,
	      ref_pic->search,
	      ref_pic, ref_pic->ref_pic, ref_pic->picture.lum,
	      ref_pic->picture.cb);

	ref_pic = pic_buffer->ref_pic;
	ALOGV("_ref ref_pic[pic_buffer->size + 1]\n");
	ALOGV("_poc i_frame p_frame show ipf grf arf search:\n");
	for (i = 0; i < pic_buffer->size + 1; i++) {
		ALOGV("%-3i %-7i %-7i %-4i %-3i %-3i %-3i %-6i %p %p %p %p\n",
		      ref_pic[i].poc,
		      ref_pic[i].i_frame,
		      ref_pic[i].p_frame,
		      ref_pic[i].show,
		      ref_pic[i].ipf,
		      ref_pic[i].grf,
		      ref_pic[i].arf,
		      ref_pic[i].search,
		      &ref_pic[i],
		      ref_pic[i].ref_pic,
		      ref_pic[i].picture.lum, ref_pic[i].picture.cb);
	}

	ref_pic = pic_buffer->ref_pic_list;
	ALOGV("ref ref_pic_list[pic_buffer->size]\n");
	ALOGV("poc i_frame p_frame show ipf grf arf search:\n");
	for (i = 0; i < pic_buffer->size; i++) {
		ALOGV("%-3i %-7i %-7i %-4i %-3i %-3i %-3i %-6i %p %p %p %p\n",
		      ref_pic[i].poc,
		      ref_pic[i].i_frame,
		      ref_pic[i].p_frame,
		      ref_pic[i].show,
		      ref_pic[i].ipf,
		      ref_pic[i].grf,
		      ref_pic[i].arf,
		      ref_pic[i].search,
		      &ref_pic[i],
		      ref_pic[i].ref_pic,
		      ref_pic[i].picture.lum, ref_pic[i].picture.cb);
	}
}
#endif
