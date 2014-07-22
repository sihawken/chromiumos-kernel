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
-
-    Table of contents
-
-     1. Include headers
-     2. External compiler flags
-     3. Module defines
-     4. Local function prototypes
-     5. Functions
-          h264bsdDecodePicOrderCnt
-
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include "../include/h264hwd_util.h"
#include "../include/h264hwd_pic_order_cnt.h"

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. Local function prototypes
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
-
-   _function: h264bsd_decode_pic_order_cnt
-
-       _functional description:
-           _compute picture order count for a picture. _function implements
-           computation of all POC types (0, 1 and 2), type is obtained from
-           sps. _see standard for description of the POC types and how POC is
-           computed for each type.
-
-           _function returns the minimum of top field and bottom field pic
-           order counts.
-
-       _inputs:
-           poc         pointer to previous results
-           sps         pointer to sequence parameter set
-           slic_header  pointer to current slice header, frame number and
-                       other params needed for POC computation
-           p_nal_unit    pointer to current NAL unit structrue, function needs
-                       to know if this is an IDR picture and also if this is
-                       a reference picture
-
-       _outputs:
-           poc         results stored here for computation of next POC
-
-       _returns:
-           picture order count
-
-----------------------------------------------------------------------------*/

void h264bsd_decode_pic_order_cnt(struct poc_storage_t *poc,
				  const struct seq_param_set_t *sps,
				  const struct slice_header_t *p_slice_header,
				  const struct nal_unit_t *p_nal_unit)
{
	u32 i;
	s32 pic_order_cnt;
	u32 frame_num_offset, abs_frame_num, pic_order_cnt_cycle_cnt;
	u32 frame_num_in_pic_order_cnt_cycle;
	s32 expected_delta_pic_order_cnt_cycle;

	ASSERT(poc);
	ASSERT(sps);
	ASSERT(p_slice_header);
	ASSERT(p_nal_unit);
	ASSERT(sps->pic_order_cnt_type <= 2);

	/* check if current slice includes mmco equal to 5 */
	poc->contains_mmco5 = ROCKCHIP_FALSE;
	if (p_slice_header->dec_ref_pic_marking.
	    adaptive_ref_pic_marking_mode_flag) {
		i = 0;
		while (p_slice_header->dec_ref_pic_marking.
		       operation[i].memory_management_control_operation) {
			if (p_slice_header->dec_ref_pic_marking.
			    operation[i].memory_management_control_operation ==
			    5) {
				poc->contains_mmco5 = ROCKCHIP_TRUE;
				break;
			}
			i++;
		}
	}
	switch (sps->pic_order_cnt_type) {
	case 0:
		/* set prev_pic_order_cnt values for IDR frame */
		if (IS_IDR_NAL_UNIT(p_nal_unit)) {
			poc->prev_pic_order_cnt_msb = 0;
			poc->prev_pic_order_cnt_lsb = 0;
			poc->minus_poc = 0;
		}

		/* compute pic_order_cnt_msb
		   (stored in pic_order_cnt variable) */
		if ((p_slice_header->pic_order_cnt_lsb <
		     poc->prev_pic_order_cnt_lsb) &&
		    ((poc->prev_pic_order_cnt_lsb -
		      p_slice_header->pic_order_cnt_lsb) >=
		     sps->max_pic_order_cnt_lsb / 2)) {
			pic_order_cnt =
			    poc->prev_pic_order_cnt_msb +
			    (s32) sps->max_pic_order_cnt_lsb;
		} else if ((p_slice_header->pic_order_cnt_lsb >
			    poc->prev_pic_order_cnt_lsb) &&
			   ((p_slice_header->pic_order_cnt_lsb -
			     poc->prev_pic_order_cnt_lsb) >
			    sps->max_pic_order_cnt_lsb / 2)) {
			pic_order_cnt =
			    poc->prev_pic_order_cnt_msb -
			    (s32) sps->max_pic_order_cnt_lsb;
			poc->minus_poc = 1;
		} else {
			pic_order_cnt = poc->prev_pic_order_cnt_msb;
		}

		/* standard specifies that prev_pic_order_cnt_msb is from
		 * previous rererence frame -> replace old value only if
		 * current frame is rererence frame */
		if (p_nal_unit->nal_ref_idc)
			poc->prev_pic_order_cnt_msb = pic_order_cnt;

		/* compute top field order cnt (stored in pic_order_cnt) */
		pic_order_cnt += (s32) p_slice_header->pic_order_cnt_lsb;

		/* standard specifies that prev_pic_order_cnt_lsb is from
		 * previous rererence frame -> replace old value only if
		 * current frame is rererence frame */
		if (p_nal_unit->nal_ref_idc) {
			/* if current frame contains mmco5 -> modify values
			   to be stored */
			if (poc->contains_mmco5) {
				s32 x =
				    p_slice_header->delta_pic_order_cnt_bottom;
				poc->prev_pic_order_cnt_msb = 0;
				/* prev_pic_order_cnt_lsb should be the top
				 * field pic_order_cnt if previous frame
				 * included mmco5. _top field pic_order_cnt
				 * for frames containing mmco5 is obtained
				 * by subtracting the pic_order_cnt from
				 * original top field order count -> value
				 * is zero if top field was the minimum,
				 * i.e. delta for bottom was positive,
				 * otherwise value is
				 * -delta_pic_order_cnt_bottom */
				if (x < 0 &&
				    !p_slice_header->bottom_field_flag)
					poc->prev_pic_order_cnt_lsb =
						(u32)(-x);
				else
					poc->prev_pic_order_cnt_lsb = 0;
				/*pic_order_cnt =
				  poc->prev_pic_order_cnt_lsb;*/
			} else {
				poc->prev_pic_order_cnt_lsb =
				    p_slice_header->pic_order_cnt_lsb;
			}
		}

		/*if (!p_slice_header->field_pic_flag ||
		  !p_slice_header->bottom_field_flag) */
		poc->pic_order_cnt[0] = pic_order_cnt;

		if (!p_slice_header->field_pic_flag)
			poc->pic_order_cnt[1] = pic_order_cnt +
			    p_slice_header->delta_pic_order_cnt_bottom;
		else
			/*else if (p_slice_header->bottom_field_flag) */
			poc->pic_order_cnt[1] = pic_order_cnt;

		break;

	case 1:
		/* step 1 (in the description in the standard) */
		if (IS_IDR_NAL_UNIT(p_nal_unit)) {
			frame_num_offset = 0;
			poc->minus_poc = 0;
		} else if (poc->prev_frame_num > p_slice_header->frame_num) {
			frame_num_offset =
			    poc->prev_frame_num_offset + sps->max_frame_num;
		} else {
			frame_num_offset = poc->prev_frame_num_offset;
		}

		/* step 2 */
		if (sps->num_ref_frames_in_pic_order_cnt_cycle)
			abs_frame_num =
			    frame_num_offset + p_slice_header->frame_num;
		else
			abs_frame_num = 0;

		if (p_nal_unit->nal_ref_idc == 0 && abs_frame_num > 0)
			abs_frame_num -= 1;

		/* step 4 */
		expected_delta_pic_order_cnt_cycle = 0;
		for (i = 0; i < sps->num_ref_frames_in_pic_order_cnt_cycle; i++)
			expected_delta_pic_order_cnt_cycle +=
			    sps->offset_for_ref_frame[i];

		/* step 3 */
		if (abs_frame_num > 0) {
			pic_order_cnt_cycle_cnt =
			    (abs_frame_num -
			     1) / sps->num_ref_frames_in_pic_order_cnt_cycle;
			frame_num_in_pic_order_cnt_cycle =
			    (abs_frame_num -
			     1) % sps->num_ref_frames_in_pic_order_cnt_cycle;

			/* step 5 (pic_order_cnt used to store
			   expected_pic_order_cnt) */
			pic_order_cnt =
			    (s32) pic_order_cnt_cycle_cnt
			    * expected_delta_pic_order_cnt_cycle;
			for (i = 0; i <= frame_num_in_pic_order_cnt_cycle; i++)
				pic_order_cnt += sps->offset_for_ref_frame[i];
		} else {
			pic_order_cnt = 0;
		}

		if (p_nal_unit->nal_ref_idc == 0)
			pic_order_cnt += sps->offset_for_non_ref_pic;

		/* if current picture contains mmco5 ->
		 * set prev_frame_num_offset and prev_frame_num to 0
		 * for computation of pic_order_cnt of
		 * next frame, otherwise store frame_num and frame_num_offset
		 * to poc structure */
		if (!poc->contains_mmco5) {
			poc->prev_frame_num_offset = frame_num_offset;
			poc->prev_frame_num = p_slice_header->frame_num;
		} else {
			poc->prev_frame_num_offset = 0;
			poc->prev_frame_num = 0;
			pic_order_cnt = 0;
		}

		/* step 6 */

		if (!p_slice_header->field_pic_flag) {
			poc->pic_order_cnt[0] = pic_order_cnt +
			    p_slice_header->delta_pic_order_cnt[0];
			poc->pic_order_cnt[1] = poc->pic_order_cnt[0] +
			    sps->offset_for_top_to_bottom_field +
			    p_slice_header->delta_pic_order_cnt[1];
		} else if (!p_slice_header->bottom_field_flag) {
			poc->pic_order_cnt[0] =
			    pic_order_cnt +
			    p_slice_header->delta_pic_order_cnt[0];
			poc->pic_order_cnt[1] = poc->pic_order_cnt[0];
		} else {
			poc->pic_order_cnt[0] =
			    pic_order_cnt +
			    sps->offset_for_top_to_bottom_field +
			    p_slice_header->delta_pic_order_cnt[0];
			poc->pic_order_cnt[1] = poc->pic_order_cnt[0];
		}

		break;

	default:		/* case 2 */
		/* derive frame_num_offset */
		if (IS_IDR_NAL_UNIT(p_nal_unit))
			frame_num_offset = 0;
		else if (poc->prev_frame_num > p_slice_header->frame_num)
			frame_num_offset =
			    poc->prev_frame_num_offset + sps->max_frame_num;
		else
			frame_num_offset = poc->prev_frame_num_offset;

		/* derive pic_order_cnt (type 2 has same value for top
		 * and bottom field order cnts) */
		if (IS_IDR_NAL_UNIT(p_nal_unit)) {
			pic_order_cnt = 0;
			poc->minus_poc = 0;
		} else if (p_nal_unit->nal_ref_idc == 0) {
			pic_order_cnt =
			    2 * (s32) (frame_num_offset +
				       p_slice_header->frame_num) - 1;
		} else {
			pic_order_cnt =
			    2 * (s32) (frame_num_offset +
				       p_slice_header->frame_num);
		}

		poc->pic_order_cnt[0] = pic_order_cnt;
		poc->pic_order_cnt[1] = pic_order_cnt;

		/*
		   if (!p_slice_header->field_pic_flag)
		   {
		   poc->pic_order_cnt[0] = poc->pic_order_cnt[1] =
		   pic_order_cnt;
		   }
		   else if (!p_slice_header->bottom_field_flag)
		   poc->pic_order_cnt[0] = pic_order_cnt;
		   else
		   poc->pic_order_cnt[1] = pic_order_cnt;
		 */

		/* if current picture contains mmco5 -> set
		 * prev_frame_num_offset and
		 * prev_frame_num to 0 for computation of pic_order_cnt of next
		 * frame, otherwise store frame_num and frame_num_offset to poc
		 * structure */
		if (!poc->contains_mmco5) {
			poc->prev_frame_num_offset = frame_num_offset;
			poc->prev_frame_num = p_slice_header->frame_num;
		} else {
			poc->prev_frame_num_offset = 0;
			poc->prev_frame_num = 0;
			pic_order_cnt = 0;
		}
		break;
	}
}
