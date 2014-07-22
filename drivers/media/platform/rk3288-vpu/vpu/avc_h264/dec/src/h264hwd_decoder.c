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
    1. _include headers
-----------------------------------------------------------------------------*/
#define ALOG_TAG "h264dec"

#include <linux/printk.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>

#include "../include/h264hwd_container.h"

#include "../include/h264hwd_decoder.h"
#include "../include/h264hwd_nal_unit.h"
#include "../include/h264hwd_byte_stream.h"
#include "../include/h264hwd_seq_param_set.h"
#include "../include/h264hwd_pic_param_set.h"
#include "../include/h264hwd_slice_header.h"
#include "../include/h264hwd_util.h"
#include "../include/h264hwd_dpb.h"
#include "../include/h264decapi.h"
#include "../../../common/include/vpu_def.h"

/*-----------------------------------------------------------------------------
    2. _external compiler flags
-------------------------------------------------------------------------------

-------------------------------------------------------------------------------
    3. _module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. _local function prototypes
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------

	function name: h264bsd_init

	functional description:
		initialize the decoder.

	inputs:
		no_output_reordering  flag to indicate the decoder that it does
		not have to perform reordering of display images.

	outputs:
		p_storage            pointer to initialized storage structure

	returns:
		none

-----------------------------------------------------------------------------*/

void h264bsd_init(struct storage_t *p_storage)
{
	ASSERT(p_storage);

	h264bsd_init_storage(p_storage);

	p_storage->dpb = p_storage->dpbs[0];
}

static int h264bsd_decode_nal_coded_slice(struct dec_container_t *p_dec_cont,
	struct nal_unit_t nal_unit, struct storage_t *p_storage,
	u32 pic_id, struct strm_data_t *strm, u32 *read_bytes, int *ret)
{
	u32 tmp;

	VPU_DRV_DBG("decode slice header\n");

	if (nal_unit.nal_unit_type == NAL_CODED_SLICE_EXT) {
		/* just one view enable */
		goto NEXT_NAL;

		p_storage->view = 1;
		/* view_id not equal to view_id
		   of the 1.non-phy_base view -> skip */
		if (nal_unit.view_id !=
		    p_storage->view_id[p_storage->view])
			goto NEXT_NAL;
	} else {
		p_storage->view = 0;
	}

	/* picture successfully finished and still decoding same old
	 * access unit -> no need to decode redundant slices */
	if (p_storage->skip_redundant_slices) {
		VPU_DRV_DBG("skipping redundant slice\n");
		*ret = H264BSD_RDY;
		goto NEXT_NAL;
	}

	if (h264bsd_is_start_of_picture(p_storage)) {
		u32 pps_id, sps_id;
		p_storage->num_concealed_mbs = 0;
		p_storage->current_pic_id = pic_id;

		tmp = h264bsd_check_pps_id(strm, &pps_id);
		ASSERT(tmp == ROCKCHIP_OK);
		/* store old active_sps_id and return headers ready
		 * indication if active_sps changes */
		sps_id = p_storage->active_view_sps_id[p_storage->view];

		tmp = h264bsd_activate_param_sets(p_storage, pps_id,
			IS_IDR_NAL_UNIT(&nal_unit) ?
			ROCKCHIP_TRUE : ROCKCHIP_FALSE);
		if (tmp != ROCKCHIP_OK) {
			VPU_DRV_ERR("_param set activation");
			*ret = H264BSD_PARAM_SET_ERROR;
			goto NEXT_NAL;
		}

		if (p_storage->active_sps_changed) {
			h264bsd_flush_dpb(p_storage->dpb);
			*read_bytes = 0;
			p_storage->active_sps_changed = 0;
			p_storage->pic_started = ROCKCHIP_FALSE;
			return H264BSD_HDRS_RDY;
		}

		if (sps_id != p_storage->active_sps_id) {
			struct seq_param_set_t *old_sps = NULL;
			struct seq_param_set_t *new_sps = p_storage->active_sps;
			u32 no_output_of_prior_pics_flag = 1;

			if (p_storage->old_sps_id < MAX_NUM_SEQ_PARAM_SETS)
				old_sps =
				    p_storage->sps[p_storage->old_sps_id];

			*read_bytes = 0;
			p_storage->prev_buf_not_finished = ROCKCHIP_TRUE;

			if (IS_IDR_NAL_UNIT(&nal_unit)) {
				tmp = h264bsd_check_prior_pics_flag
					(&no_output_of_prior_pics_flag,
					 strm,
					 new_sps,
					 p_storage->active_pps,
					 NAL_CODED_SLICE_IDR);
				/*nal_unit.nal_unit_type); */
			} else {
				tmp = ROCKCHIP_NOK;
			}

			if ((tmp != ROCKCHIP_OK) ||
			    (no_output_of_prior_pics_flag != 0) ||
			    (old_sps == NULL) ||
			    (old_sps->pic_width_in_mbs !=
			     new_sps->pic_width_in_mbs) ||
			    (old_sps->pic_height_in_mbs !=
			     new_sps->pic_height_in_mbs) ||
			    (old_sps->max_dpb_size !=
			     new_sps->max_dpb_size))
				p_storage->dpb->flushed = 0;
			else
				h264bsd_flush_dpb(p_storage->dpb);

			p_storage->old_sps_id = p_storage->active_sps_id;
			p_storage->pic_started = ROCKCHIP_FALSE;
			return H264BSD_HDRS_RDY;
		}

		if (p_storage->active_pps->num_slice_groups != 1) {
			*read_bytes = 0;
			return H264BSD_FMO;
		}
	}

	p_storage->strm_cavlc = *strm;
	p_storage->nal_unit = nal_unit;
	p_storage->cavlc_fill_en = 0;
	tmp = h264bsd_decode_slice_header
		(strm,
		 p_storage->slice_header + 1,
		 p_storage->active_sps,
		 p_storage->active_pps,
		 &nal_unit,
		 p_storage->dpb->num_ref_frames);

	if ((tmp & 0xffff) == 0x4567) {
		p_storage->cavlc_fill_en = 1;
		vpu_mem_clean(p_dec_cont->stream_mem);
		p_dec_cont->hw_length += (((tmp >> 16) + 7) / 8);
		/*VPU_DRV_DBG("p_dec_cont->hw_length %d,
		  %d", p_dec_cont->hw_length, (((tmp>>16)+7)/8));*/
		tmp = ROCKCHIP_OK;
	}

	if (tmp != ROCKCHIP_OK) {
		if (H264DEC_SYNC_STREAM != p_dec_cont->dec_stat)
			VPU_DRV_ERR("SLICE_HEADER");

		*ret = H264BSD_ERROR;
		p_dec_cont->dec_stat = H264DEC_SYNC_STREAM;
		VPU_DRV_DBG("SLICE_HEADER error %d !!\n", tmp);
		goto NEXT_NAL;
	}
	if (H264DEC_SYNC_STREAM == p_dec_cont->dec_stat) {
		p_storage->dpb->resync_poc =
			p_storage->slice_header[1].pic_order_cnt_lsb;
		p_storage->dpb->resync_zone =
			p_storage->active_sps->num_ref_frames;
		VPU_DRV_DBG("found resync point\n");
	}
	VPU_DRV_DBG("frame_num=%d, bottom_field_flag=%d, slicetype=%d\n",
		    p_storage->slice_header[1].frame_num,
		    p_storage->slice_header[1].bottom_field_flag,
		    p_storage->slice_header[1].slice_type);

	p_dec_cont->dec_stat = H264DEC_INITIALIZED;

	p_storage->pic_started = ROCKCHIP_TRUE;

	if (h264bsd_is_start_of_picture(p_storage)) {
		struct slice_header_t *p_slice_curr =
			p_storage->slice_header + 1;
		struct slice_header_t *p_slice_prev =
			p_storage->slice_header + 0;
		u32 base_opposite_field_pic;
		/*tmp = p_storage->second_field;*/
		base_opposite_field_pic =
			h264bsd_is_opposite_field_pic
			(p_slice_curr, p_slice_prev, NULL,
			 p_storage->dpb->prev_ref_frame_num,
			 p_storage->aub->new_picture);

		if (base_opposite_field_pic && p_storage->dpb->previous_out) {
			VPU_DRV_DBG("path 0\n");
			p_storage->dpb->current_out =
				p_storage->dpb->previous_out;
			p_storage->dpb->previous_out = NULL;
			p_storage->dpb->fieldmark |= 2;
		} else {
			u32 pic_struct_curr =
				(p_slice_curr->field_pic_flag == 0) ?
				(u32) (FRAME) :
				(p_slice_curr->bottom_field_flag);
			u32 pic_struct_prev =
				(p_slice_prev->field_pic_flag == 0) ?
				(u32) (FRAME) :
				(p_slice_prev->bottom_field_flag);
			u32 err = 0, need_check = 0/*, match_field = 1 */;
			s32 diff = 0;
			u32 i;

			if ((p_slice_curr->slice_type == (B_SLICE + 5)) ||
			    (p_slice_curr->slice_type == B_SLICE)) {
				struct dpb_storage_t *dpb = p_storage->dpb;
				struct dpb_picture_t **buffer = dpb->buffer;
				u32 slicecnt = 0, index = 0;

				for (i = 0; i < dpb->dpb_size; i++) {
					if (buffer[i] && buffer[i]->data) {
						slicecnt++;
						index = i;
					}
				}

				if ((slicecnt == 1) && p_dec_cont->ts_en) {
					if (buffer[index]->is_idr == 0) {
						/*not skip b slice when idr*/
						p_storage->dpb->fieldmark = 0;
						p_storage->slice_header[0] =
						    p_storage->slice_header[1];
						/* lost 1 p slice */
						VPU_DRV_DBG("skip b slice.");
						return H264BSD_UNPAIRED_FIELD;
					}
				}
			}

			if ((p_storage->dpb->fieldmark == 1) &&
			    p_slice_curr->field_pic_flag &&
			    p_slice_prev->field_pic_flag)
				VPU_DRV_DBG("it may be lost one field!");

			switch (pic_struct_curr) {
			case FRAME:
				if (pic_struct_prev == TOPFIELD) {
					VPU_DRV_PRT(4, "current frame:");
					VPU_DRV_PRT(4, "missing prev");
					VPU_DRV_PRT(4, " bottom field\n");
					mark_error_dpb_slot(p_storage->dpb);
				}
				p_storage->dpb->fieldmark = 3;
				break;
			case TOPFIELD:
				if ((pic_struct_prev == TOPFIELD) &&
				    ((p_storage->dpb->num_ref_frames != 0))) {
					/* || ((p_slice_curr->slice_type !=
					   I_SLICE) &&
					   (p_slice_curr->slice_type != &&
					   (I_SLICE+5))))) {*/
					VPU_DRV_PRT(4, "current top field:");
					VPU_DRV_PRT(4, "missing prev");
					VPU_DRV_PRT(4, " bottom field\n");
					mark_error_dpb_slot(p_storage->dpb);
					need_check = 1;
				}

				if (!need_check &&
				    p_storage->dpb->fieldmark == 1)
					/*clear only one field, I slice */
					mark_error_dpb_slot(p_storage->dpb);
				p_storage->dpb->fieldmark = 1;
				break;
			case BOTFIELD:
				if (pic_struct_prev == BOTFIELD) {
					VPU_DRV_PRT(4, "curr bottom field:");
					VPU_DRV_PRT(4, "missing curr");
					VPU_DRV_PRT(4, " top field or");
					VPU_DRV_PRT(4, " mismatch top\n");
					mark_error_dpb_slot(p_storage->dpb);
					need_check = 1;
					p_storage->dpb->fieldmark = 0;
					break;
				}

				if (!need_check &&
				    p_storage->dpb->fieldmark == 1) {
					/*clear only one field, I slice */
					mark_error_dpb_slot(p_storage->dpb);
				}
				p_storage->dpb->fieldmark = 1;
				break;
			default:
				err = 1;
				break;
			}
			if (need_check && p_slice_curr->frame_num !=
			    p_slice_prev->frame_num &&
			    p_slice_curr->frame_num !=
			    p_storage->dpb->prev_ref_frame_num) {
				VPU_DRV_DBG("mismatch frame_num %d and %d\n",
					    p_slice_curr->frame_num,
					    p_slice_prev->frame_num);
				/*if (match_field) {*/
				p_storage->slice_header[0] =
					p_storage->slice_header[1];
				/*}*/
				p_storage->dpb->prev_ref_frame_num = 0;
				err |= 2;
			}
			/*VPU_DRV_ERR("path 1 err %d\n", err);*/
			/*if (p_storage->num_views == 0 ?*/
			/*tmp : (p_storage->slice_header->field_pic_flag &&*/
			/*    p_storage->view == 0))*/
			if (err) {
				/*p_storage->second_field = 0;*/
				/*VPU_DRV_ERR("_second field missing...");*/
				*read_bytes = 0;
				/*p_storage->prev_buf_not_finished =
				  ROCKCHIP_TRUE;*/
				/*p_storage->checked_aub = 1;*/
				/*VPU_DRV_ERR("found unpaired field\n");*/
				_mmcop5(p_storage->dpb, 0);
				p_storage->dpb->fieldmark = 0;
				return H264BSD_UNPAIRED_FIELD;
			}

			diff = (s32)p_slice_curr->frame_num -
				(s32) p_slice_prev->frame_num;
			if (((((diff == 2) ||
			       (diff == -2)) &&
			      (p_dec_cont->ts_en == 3)) ||
			     ((diff > 2) ||
			      (diff < -2))) &&
			    ((p_slice_curr->slice_type != (I_SLICE + 5)) &&
			     (p_slice_curr->slice_type != I_SLICE)) &&
			    (p_slice_curr->frame_num > 1) &&
			    p_dec_cont->ts_en) {
				VPU_DRV_DBG("discard slicemismatch frm_num\n");
				VPU_DRV_DBG("cur %d\n",
					    p_slice_curr->frame_num);
				VPU_DRV_DBG("and prev %d, do mmco5!\n",
					    p_slice_prev->frame_num);

				mark_error_dpb_slot(p_storage->dpb);
				_mmcop5(p_storage->dpb, 0);
				p_storage->dpb->fieldmark = 0;
				p_storage->slice_header[0] =
					p_storage->slice_header[1];
				return H264BSD_UNPAIRED_FIELD;
			}

			if (((p_slice_curr->slice_type == (I_SLICE + 5)) ||
			     (p_slice_curr->slice_type == I_SLICE)) &&
			    (!IS_IDR_NAL_UNIT(&nal_unit)) &&
			    ((diff > 2) ||
			     (diff < -2)) &&
			    p_dec_cont->ts_en) {
				VPU_DRV_DBG("lost slice before I slice cur %d",
					    p_slice_curr->frame_num);
				VPU_DRV_DBG("and prev %d, do mmco5!\n",
					    p_slice_prev->frame_num);

				mark_error_dpb_slot(p_storage->dpb);
				_mmcop5(p_storage->dpb, 0);
			}

			if (!IS_IDR_NAL_UNIT(&nal_unit) &&
			    !p_dec_cont->gaps_checked_for_this) {
				tmp = h264bsd_check_gaps_in_frame_num
				    (p_storage, p_storage->dpb,
				     p_storage->slice_header[1].frame_num,
				     nal_unit.nal_ref_idc != 0 ?
					    ROCKCHIP_TRUE : ROCKCHIP_FALSE,
				     0);

				p_dec_cont->gaps_checked_for_this =
					ROCKCHIP_TRUE;
				if (tmp != ROCKCHIP_OK) {
					p_dec_cont->gaps_checked_for_this =
						ROCKCHIP_FALSE;
					VPU_DRV_ERR("_gaps in frame num");
					*ret = H264BSD_ERROR;
					goto NEXT_NAL;
				}
			}

			p_storage->dpb->current_out = NULL;
			if (NULL == h264bsd_allocate_dpb_image
			    (p_storage, p_storage->dpb)) {
				return H264BSD_MEMFAIL;
			}
		}
	} else {
		if (p_storage->slice_header[1].redundant_pic_cnt != 0) {
			*ret = H264BSD_RDY;
			goto NEXT_NAL;
		}
	}

	VPU_DRV_DBG("vali slice TRUE\n");

	/* store slice header to storage if successfully decoded */
	p_storage->slice_header[0] = p_storage->slice_header[1];
	p_storage->valid_slice_in_access_unit = ROCKCHIP_TRUE;
	p_storage->prev_nal_unit[0] = nal_unit;

	if (IS_B_SLICE(p_storage->slice_header[1].slice_type)) {
		if ((p_dec_cont->h264_profile_support ==
		     H264_BASELINE_PROFILE)) {
			VPU_DRV_ERR("B_SLICE not allowed in baseline decoder");
			*ret = H264BSD_ERROR;
			goto NEXT_NAL;
		}

		if (p_dec_cont->asic_buff->enable_dmv_and_poc == 0) {
			VPU_DRV_DBG("B_SLICE in baseline stream!!!\n");
			VPU_DRV_DBG("DMV and POC writing were not enabled!\n");
			VPU_DRV_DBG("B_SLICE decoding will not be accurate!");

			/* enable DMV and POC writing */
			p_dec_cont->asic_buff->
			    enable_dmv_and_poc = 1;
		}
	}

	/* _for VLC mode, end SW decode here */
	VPU_DRV_DBG("\tVLC mode! _skip slice data decoding\n");
	_set_pic_nums(p_storage->dpb, p_storage->slice_header->frame_num);

	return H264BSD_PIC_RDY;

NEXT_NAL:
	return -1;
}

/*----------------------------------------------------------------------------

	function: h264bsd_decode_vlc

	functional description:
		decode a NAL unit until a slice header.
		this function calls other modules to perform
		tasks like
		* extract and decode NAL unit from the byte stream
		* decode parameter sets
		* decode slice header and slice data
		* conceal errors in the picture
		* perform deblocking filtering

		this function contains top level control logic of the decoder.

	inputs:
		p_storage        pointer to storage data structure
		byte_strm        pointer to stream buffer given by application
		len             length of the buffer in bytes
		pic_id           identifier for a picture, assigned by the
				application

	outputs:
		read_bytes       number of bytes read from the stream is stored
				here

	returns:
		H264BSD_RDY             decoding finished, nothing special
		H264BSD_PIC_RDY         decoding of a picture finished
		H264BSD_HDRS_RDY        param sets activated, information like
				    picture dimensions etc can be read
		H264BSD_ERROR           error in decoding
		H264BSD_PARAM_SET_ERROR serius error in decoding, failed to
				    activate param sets

-----------------------------------------------------------------------------*/
u32 h264bsd_decode(struct dec_container_t *p_dec_cont, const u8 *byte_strm,
	u32 len, u32 pic_id, u32 *read_bytes)
{
	u32 tmp;
	u32 access_unit_boundary_flag = ROCKCHIP_FALSE;
	struct storage_t *p_storage;
	struct nal_unit_t nal_unit;
	struct strm_data_t strm;
	u32 ret = 0;
	struct seq_param_set_t *seq_param_set;

	VPU_DRV_DBG("h264bsd_decode\n");

	ASSERT(p_dec_cont);
	ASSERT(byte_strm);
	ASSERT(len);
	ASSERT(read_bytes);

	p_storage = &p_dec_cont->storage;
	ASSERT(p_storage);

	VPU_DRV_DBG("valid slice in access unit %d\n",
		    p_storage->valid_slice_in_access_unit);

	p_storage->strm[0].remove_emul3_byte = 0;
	strm.remove_emul3_byte = 0;

	/* if previous buffer was not finished and same pointer given ->
	   skip NAL unit extraction */
	if (p_storage->prev_buf_not_finished && byte_strm ==
	    p_storage->prev_buf_pointer) {
		strm = p_storage->strm[0];
		strm.p_strm_curr_pos = strm.p_strm_buff_start;
		strm.strm_buff_read_bits = 0;
		strm.bit_pos_in_word = 0;
		*read_bytes = p_storage->prev_bytes_consumed;
	} else {
		tmp = h264bsd_extract_nal_unit
			(byte_strm, len, &strm, read_bytes);
		if (tmp != ROCKCHIP_OK) {
			VPU_DRV_ERR("BYTE_STREAM");
			return H264BSD_ERROR;
		}
		/* store stream */
		p_storage->strm[0] = strm;
		p_storage->prev_bytes_consumed = *read_bytes;
		p_storage->prev_buf_pointer = byte_strm;
	}

	p_storage->prev_buf_not_finished = ROCKCHIP_FALSE;

	tmp = h264bsd_decode_nal_unit(&strm, &nal_unit);
	if (tmp != ROCKCHIP_OK) {
		ret = H264BSD_ERROR;
		goto NEXT_NAL;
	}

	if (p_dec_cont->disable_mvc && nal_unit.nal_unit_type ==
	    NAL_SUBSET_SEQ_PARAM_SET)
		return H264BSD_MEMFAIL;

	/* _discard unspecified, reserved, SPS
	   extension and auxiliary picture slices */
	if (nal_unit.nal_unit_type == 0 ||
	    (nal_unit.nal_unit_type >= 13 &&
	     (p_storage->mvc == 0 ||
	      (nal_unit.nal_unit_type != 14 &&
	       nal_unit.nal_unit_type != 15 &&
	       nal_unit.nal_unit_type != 20)))) {
		/*
		UNSPECIFIED, REGISTERED, SPS ext or AUX slice
		*/
		VPU_DRV_DBG("DISCARDED NAL\n");
		ret = H264BSD_RDY;
		goto NEXT_NAL;
	}

	if (nal_unit.nal_ref_idc == 0) {
		if (NULL == p_storage->active_sps ||
		    NULL == p_storage->active_pps) {
			ret = H264BSD_NONREF_PIC_SKIPPED;
			goto NEXT_NAL;
		}
	}

	if (!p_storage->checked_aub) {
		tmp = h264bsd_check_access_unit_boundary
			(&strm, &nal_unit, p_storage,
			 &access_unit_boundary_flag);
		if (tmp != ROCKCHIP_OK) {
			VPU_DRV_ERR("ACCESS UNIT BOUNDARY CHECK");
			if (tmp == PARAM_SET_ERROR)
				ret = (H264BSD_PARAM_SET_ERROR);
			else
				ret = (H264BSD_ERROR);
			goto NEXT_NAL;
		}
	} else {
		p_storage->checked_aub = 0;
	}

	if (access_unit_boundary_flag) {
		VPU_DRV_DBG("_access unit boundary, NAL TYPE %d\n",
			    nal_unit.nal_unit_type);

		/* conceal if picture started and param sets activated */
		if (0) {
			VPU_DRV_DBG("new access unit and\n");
			VPU_DRV_DBG("previous not finished\n");
			VPU_DRV_DBG("PICTURE FREEZE CONCEAL...\n");

			if (!p_storage->valid_slice_in_access_unit) {
				VPU_DRV_DBG("!valid_sliceunit\n");
				/*if (!p_storage->second_field)*/
				{
					/*VPU_DRV_ERR
					  ("h264bsd_allocate_dpb_image
					  in h264bsd_decode 0\n");*/
					/*if (NULL ==
					  h264bsd_allocate_dpb_image
					  (p_storage->dpb)) {*/
					/*    return H264BSD_MEMFAIL;*/
					/*}*/
					/*p_storage->slice_header->
					  field_pic_flag = 0;*/
				}
			}

			p_storage->skip_redundant_slices = ROCKCHIP_FALSE;

			/* current NAL unit should be decoded on next
			   activation-> set read_bytes to 0 */
			*read_bytes = 0;
			p_storage->prev_buf_not_finished = ROCKCHIP_TRUE;
			VPU_DRV_DBG("...DONE\n");

			return H264BSD_NEW_ACCESS_UNIT;
		} else {
			VPU_DRV_DBG("vali slice false\n");
			p_storage->valid_slice_in_access_unit = ROCKCHIP_FALSE;
		}

		p_storage->skip_redundant_slices = ROCKCHIP_FALSE;
	}

	VPU_DRV_DBG("nal unit type: %d\n", nal_unit.nal_unit_type);

	switch (nal_unit.nal_unit_type) {
	case NAL_SEQ_PARAM_SET:
	case NAL_SUBSET_SEQ_PARAM_SET:
		VPU_DRV_DBG("SEQ PARAM SET\n");
		seq_param_set = kzalloc(sizeof(struct seq_param_set_t),
					GFP_KERNEL);
		if (seq_param_set) {
			tmp = h264bsd_decode_seq_param_set
			    (&strm, seq_param_set,
			     nal_unit.nal_unit_type ==
				    NAL_SEQ_PARAM_SET ? 0 : 1);
			if (tmp != ROCKCHIP_OK) {
				VPU_DRV_ERR("SPS decoding");
				ret = H264BSD_ERROR;
			} else {
				tmp = h264bsd_store_seq_param_set
					(p_storage, seq_param_set);
				if (tmp != ROCKCHIP_OK) {
					VPU_DRV_ERR("SPS allocation");
					ret = H264BSD_ERROR;
				}
				if (nal_unit.nal_unit_type ==
				    NAL_SUBSET_SEQ_PARAM_SET) {
					int i;
					for (i = 0; i < MAX_NUM_VIEWS; i++)
						p_storage->view_id[i] =
						    seq_param_set->
						    mvc.view_id[i];
				}
			}

			if (p_dec_cont &&
			    (!seq_param_set->frm_mbs_only_flag)) {
				if (seq_param_set->
				    mb_adaptive_frame_field_flag) {
					p_dec_cont->ts_en = 0;
				} else {
					p_dec_cont->ts_en = 1;
				}
			}

			if (ret) {
				h264bsd_free_seq_param_set
					(seq_param_set);
			}
		}

		ret = H264BSD_RDY;
		goto NEXT_NAL;
	case NAL_PIC_PARAM_SET:
		{
			struct pic_param_set_t *pic_param_set =
				kzalloc(sizeof(struct pic_param_set_t),
					GFP_KERNEL);
			if (pic_param_set == NULL) {
				VPU_DRV_ERR("allocate failed\n");
				goto NEXT_NAL;
			}

			VPU_DRV_DBG("PIC PARAM SET\n");
			tmp =
			    h264bsd_decode_pic_param_set(&strm, pic_param_set);
			if (tmp != ROCKCHIP_OK) {
				VPU_DRV_ERR("PIC_PARAM_SET decoding");
				ret = H264BSD_ERROR;
			} else {
				tmp = h264bsd_store_pic_param_set
					(p_storage, pic_param_set);
				if (tmp != ROCKCHIP_OK) {
					VPU_DRV_ERR("PPS allocation");
					ret = H264BSD_ERROR;
				}
			}

			kfree(pic_param_set);
			ret = H264BSD_RDY;
			goto NEXT_NAL;
		}
	case NAL_CODED_SLICE_IDR:
		VPU_DRV_DBG("IDR ");
		/* fall through */
	case NAL_CODED_SLICE:
	case NAL_CODED_SLICE_EXT:
		tmp = h264bsd_decode_nal_coded_slice(p_dec_cont,
			nal_unit,
			p_storage,
			pic_id,
			&strm,
			read_bytes,
			&ret);
		if (0 > tmp)
			goto NEXT_NAL;
		else
			return tmp;
		break;

	case NAL_SEI:
		VPU_DRV_DBG("SEI MESSAGE, NOT DECODED\n");
		ret = H264BSD_RDY;
		goto NEXT_NAL;
	case NAL_END_OF_SEQUENCE:
		VPU_DRV_DBG("END_OF_SEQUENCE, NOT DECODED\n");
		ret = H264BSD_RDY;
		goto NEXT_NAL;
	case NAL_END_OF_STREAM:
		VPU_DRV_DBG("END_OF_STREAM, NOT DECODED\n");
		ret = H264BSD_RDY;
		goto NEXT_NAL;
	case NAL_PREFIX:
		p_storage->view = 0;
		p_storage->inter_view_ref = nal_unit.inter_view_flag;
		goto NEXT_NAL;
	default:
		VPU_DRV_DBG("NOT IMPLEMENTED YET %d\n",
			    nal_unit.nal_unit_type);
		ret = H264BSD_RDY;
		goto NEXT_NAL;
	}

	return H264BSD_RDY;

NEXT_NAL:
	{
		const u8 *next = h264bsd_find_next_start_code
			(strm.p_strm_buff_start, strm.strm_buff_size);

		if (next != NULL) {
			*read_bytes = (u32) (next - byte_strm);
			p_storage->prev_bytes_consumed = *read_bytes;
		}
	}

	return ret;
}

/*----------------------------------------------------------------------------

	function: h264bsd_pic_width

	functional description:
		get width of the picture in macroblocks

	inputs:
		p_storage    pointer to storage data structure

	outputs:
		none

	returns:
		picture width
		0 if parameters sets not yet activated

-----------------------------------------------------------------------------*/

u32 h264bsd_pic_width(struct storage_t *p_storage)
{
	ASSERT(p_storage);

	if (p_storage->active_sps)
		return p_storage->active_sps->pic_width_in_mbs;
	else
		return 0;
}

/*----------------------------------------------------------------------------

    _function: h264bsd_pic_height

	_functional description:
	    _get height of the picture in macroblocks

	_inputs:
	    p_storage    pointer to storage data structure

	_outputs:
	    none

	_returns:
	    picture width
	    0 if parameters sets not yet activated

-----------------------------------------------------------------------------*/

u32 h264bsd_pic_height(struct storage_t *p_storage)
{
	ASSERT(p_storage);

	if (p_storage->active_sps)
		return p_storage->active_sps->pic_height_in_mbs;
	else
		return 0;
}

/*----------------------------------------------------------------------------

	function: h264bsd_is_mono_chrome

	functional description:

	inputs:
		p_storage    pointer to storage data structure

	outputs:

	returns:

-----------------------------------------------------------------------------*/

u32 h264bsd_is_mono_chrome(struct storage_t *p_storage)
{
	ASSERT(p_storage);

	if (p_storage->active_sps)
		return p_storage->active_sps->mono_chrome;
	else
		return 0;
}

/*-----------------------------------------------------------------------------

	function: h264bsd_check_valid_param_sets

	functional description:
		check if any valid parameter set combinations (SPS/PPS) exists.

	inputs:
		p_storage    pointer to storage structure

	returns:
		1       at least one valid SPS/PPS combination found
		0       no valid param set combinations found

-----------------------------------------------------------------------------*/

u32 h264bsd_check_valid_param_sets(struct storage_t *p_storage)
{
	ASSERT(p_storage);
	return h264bsd_valid_param_sets(p_storage) == ROCKCHIP_OK ? 1 : 0;
}

/*-----------------------------------------------------------------------------

    _function: h264bsd_aspect_ratio_idc

	_functional description:
	    _get value of aspect_ratio_idc received in the VUI data

	_inputs:
	    p_storage    pointer to storage structure

	_outputs:
	    value of aspect_ratio_idc if received
	    0   otherwise (this is the default value)

-----------------------------------------------------------------------------*/
u32 h264bsd_aspect_ratio_idc(const struct storage_t *p_storage)
{
/* _variables */
	const struct seq_param_set_t *sps;

/* _code */

	ASSERT(p_storage);
	sps = p_storage->active_sps;

	if (sps && sps->vui_parameters_present_flag &&
	    sps->vui_parameters->aspect_ratio_present_flag)
		return sps->vui_parameters->aspect_ratio_idc;
	else			/* default unspecified */
		return 0;
}

/*----------------------------------------------------------------------------

    _function: h264bsd_sar_size

	_functional description:
	    _get value of sample_aspect_ratio size received in the VUI data

	_inputs:
	    p_storage    pointer to storage structure

	_outputs:
	    values of sample_aspect_ratio size if received
	    0   otherwise (this is the default value)

-----------------------------------------------------------------------------*/
void h264bsd_sar_size(const struct storage_t *p_storage, u32 *sar_width,
		      u32 *sar_height)
{
/* _variables */
	const struct seq_param_set_t *sps;

/* _code */

	ASSERT(p_storage);
	sps = p_storage->active_sps;

	if (sps && p_storage->active_sps->vui_parameters_present_flag &&
	    sps->vui_parameters->aspect_ratio_present_flag &&
	    sps->vui_parameters->aspect_ratio_idc == 255) {
		*sar_width = sps->vui_parameters->sar_width;
		*sar_height = sps->vui_parameters->sar_height;
	} else {
		*sar_width = 0;
		*sar_height = 0;
	}
}

/*----------------------------------------------------------------------------

    _function: h264bsd_video_range

	_functional description:
	    _get value of video_full_range_flag received in the VUI data.

	_inputs:
	    p_storage    pointer to storage structure

	_returns:
	    1   video_full_range_flag received and value is 1
	    0   otherwise

-----------------------------------------------------------------------------*/

u32 h264bsd_video_range(struct storage_t *p_storage)
{
/* _variables */
	const struct seq_param_set_t *sps;
/* _code */

	ASSERT(p_storage);
	sps = p_storage->active_sps;

	if (sps && sps->vui_parameters_present_flag &&
	    sps->vui_parameters->video_signal_type_present_flag &&
	    sps->vui_parameters->video_full_range_flag)
		return 1;
	else/* default value of video_full_range_flag is 0 */
		return 0;
}

/*----------------------------------------------------------------------------

	function: h264bsd_matrix_coefficients

	functional description:
		get value of matrix_coefficients received in the VUI data

	inputs:
		p_storage    pointer to storage structure

	outputs:
		value of matrix_coefficients if received
		2   otherwise (this is the default value)

-----------------------------------------------------------------------------*/

u32 h264bsd_matrix_coefficients(struct storage_t *p_storage)
{
/* _variables */
	const struct seq_param_set_t *sps;

/* _code */

	ASSERT(p_storage);
	sps = p_storage->active_sps;

	if (sps && sps->vui_parameters_present_flag &&
	    sps->vui_parameters->video_signal_type_present_flag &&
	    sps->vui_parameters->colour_description_present_flag)
		return sps->vui_parameters->matrix_coefficients;
	else			/* default unspecified */
		return 2;
}

/*----------------------------------------------------------------------------

    _function: hh264bsd_cropping_params

	_functional description:
	    _get cropping parameters of the active SPS

	_inputs:
	    p_storage    pointer to storage structure

	_outputs:
	    cropping_flag    flag indicating if cropping params present is
			    stored here
	    left_offset      cropping left offset in pixels is stored here
	    width           width of the image after cropping is stored here
	    top_offset       cropping top offset in pixels is stored here
	    height          height of the image after cropping is stored here

	_returns:
	    none

-----------------------------------------------------------------------------*/

void h264bsd_cropping_params(struct storage_t *p_storage, u32 *cropping_flag,
			     u32 *left_offset, u32 *width, u32 *top_offset,
			     u32 *height)
{
/* _variables */
	const struct seq_param_set_t *sps;
	u32 tmp1, tmp2;

/* _code */

	ASSERT(p_storage);
	sps = p_storage->active_sps;

	if (sps && sps->frame_cropping_flag) {
		tmp1 = sps->mono_chrome ? 1 : 2;
		tmp2 = sps->frm_mbs_only_flag ? 1 : 2;
		*cropping_flag = 1;
		*left_offset = tmp1 * sps->frame_crop_left_offset;
		*width = 16 * sps->pic_width_in_mbs -
		    tmp1 * (sps->frame_crop_left_offset +
			    sps->frame_crop_right_offset);

		*top_offset = tmp1 * tmp2 * sps->frame_crop_top_offset;
		*height = 16 * sps->pic_height_in_mbs -
		    tmp1 * tmp2 * (sps->frame_crop_top_offset +
				   sps->frame_crop_bottom_offset);
	} else {
		*cropping_flag = 0;
		*left_offset = 0;
		*width = 0;
		*top_offset = 0;
		*height = 0;
	}
}
