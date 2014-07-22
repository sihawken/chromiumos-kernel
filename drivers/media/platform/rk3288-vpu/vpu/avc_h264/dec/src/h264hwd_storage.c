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

#include <linux/vmalloc.h>
#include <linux/slab.h>

#include "../include/h264hwd_storage.h"
#include "../include/h264hwd_util.h"
#include "../include/h264hwd_slice_group_map.h"
#include "../include/h264hwd_dpb.h"
#include "../include/h264hwd_nal_unit.h"
#include "../include/h264hwd_slice_header.h"
#include "../include/h264hwd_seq_param_set.h"
#include "../include/dwl.h"
/*#include <string.h>*/

#define ALOGE printk
#define ALOGV printk
#define ALOGW printk

/*----------------------------------------------------------------------------
    2. External compiler flags
------------------------------------------------------------------------------

------------------------------------------------------------------------------
    3. Module defines
-----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------
    4. Local function prototypes
-----------------------------------------------------------------------------*/

static u32 _check_pps(struct pic_param_set_t *pps, struct seq_param_set_t *sps);

/*----------------------------------------------------------------------------
-
-  _function name: h264bsd_init_storage
-
-      _functional description:
-          _initialize storage structure. _sets contents of the storage to '0'
-          except for the active parameter set ids, which are initialized
-          to invalid values.
-
-      _inputs:
-
-      _outputs:
-          p_storage    initialized data stored here
-
-      _returns:
-          none
-
-----------------------------------------------------------------------------*/

void h264bsd_init_storage(struct storage_t *p_storage)
{
	u32 i;

	ASSERT(p_storage);

	memset(p_storage, 0, sizeof(struct storage_t));

	p_storage->active_sps_id = MAX_NUM_SEQ_PARAM_SETS;
	p_storage->active_pps_id = MAX_NUM_PIC_PARAM_SETS;
	for (i = 0; i < MAX_NUM_VIEWS; i++)
		p_storage->active_view_sps_id[i] = MAX_NUM_SEQ_PARAM_SETS;
	p_storage->old_sps_id = MAX_NUM_SEQ_PARAM_SETS;
	p_storage->aub->first_call_flag = ROCKCHIP_TRUE;
}

static void h264bsd_free_vui_parameters(struct seq_param_set_t *sps)
{
	kfree(sps->vui_parameters);
	sps->vui_parameters = NULL;
}

void h264bsd_free_seq_param_set(struct seq_param_set_t *sps)
{
	if (sps) {
		h264bsd_free_vui_parameters(sps);
		kfree(sps);
	}
}

void h264bsd_free_seq_param_set_by_id(struct storage_t *p_storage, u32 id)
{
	struct seq_param_set_t *sps = p_storage->sps[id];
	p_storage->sps[id] = NULL;
	if (sps)
		h264bsd_free_seq_param_set(sps);
}

/*----------------------------------------------------------------------------
-
-  _function: h264bsd_store_seq_param_set
-
-      _functional description:
-          _store sequence parameter set into the storage. _if active SPS is
-          overwritten -> check if contents changes and if it does, set
-          parameters to force reactivation of parameter sets
-
-      _inputs:
-          p_storage        pointer to storage structure
-          p_seq_param_set    pointer to param set to be stored
-
-      _outputs:
-          none
-
-      _returns:
-          ROCKCHIP_OK                success
-          MEMORY_ALLOCATION_ERROR  failure in memory allocation
-
-----------------------------------------------------------------------------*/

u32 h264bsd_store_seq_param_set(struct storage_t *p_storage,
				struct seq_param_set_t *p_seq_param_set)
{
	u32 id;

	ASSERT(p_storage);
	ASSERT(p_seq_param_set);
	ASSERT(p_seq_param_set->seq_parameter_set_id < MAX_NUM_SEQ_PARAM_SETS);

	id = p_seq_param_set->seq_parameter_set_id;

	/* sequence parameter set with id equal to id of active sps */
	if (id == p_storage->active_sps_id) {
		/* if seq parameter set contents changes
		 *    -> overwrite and re-activate when next IDR picture decoded
		 *    ids of active param sets set to invalid values to force
		 *    re-activation. _memories allocated for old sps freed
		 * otherwise free memeries allocated for just decoded sps and
		 * continue */
		if (h264bsd_compare_seq_param_sets
		    (p_seq_param_set, p_storage->active_sps) != 0) {
			p_storage->active_sps_id = MAX_NUM_SEQ_PARAM_SETS + 1;
			p_storage->active_pps_id = MAX_NUM_PIC_PARAM_SETS + 1;
			p_storage->active_sps = NULL;
			p_storage->active_pps = NULL;
		}
	}
	h264bsd_free_seq_param_set_by_id(p_storage, id);

	p_storage->sps[id] = p_seq_param_set;

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-  _function: h264bsd_store_pic_param_set
-
-      _functional description:
-          _store picture parameter set into the storage. _if active PPS is
-          overwritten -> check if active SPS changes and if it does -> set
-          parameters to force reactivation of parameter sets
-
-      _inputs:
-          p_storage        pointer to storage structure
-          p_pic_param_set    pointer to param set to be stored
-
-      _outputs:
-          none
-
-      _returns:
-          ROCKCHIP_OK                success
-          MEMORY_ALLOCATION_ERROR  failure in memory allocation
-
-----------------------------------------------------------------------------*/

void h264bsd_modify_scaling_lists(struct storage_t *p_storage,
				  struct pic_param_set_t *p_pic_param_set)
{
	u32 i;
	struct seq_param_set_t *sps;

	sps = p_storage->sps[p_pic_param_set->seq_parameter_set_id];
	/*sps not yet decoded -> cannot copy */
	/* TODO: set flag to handle "missing" SPS lists properly */
	if (sps == NULL)
		return;

	if (!p_pic_param_set->scaling_matrix_present_flag &&
	    sps->scaling_matrix_present_flag) {
		p_pic_param_set->scaling_matrix_present_flag = 1;
		memcpy(p_pic_param_set->scaling_list, sps->scaling_list,
		       sizeof(sps->scaling_list));
	} else if (sps->scaling_matrix_present_flag) {
		if (!p_pic_param_set->scaling_list_present[0]) {
			/* we trust our memcpy */
			memcpy(p_pic_param_set->scaling_list[0],
			       sps->scaling_list[0], 16 * sizeof(u8));
			for (i = 1; i < 3; i++)
				if (!p_pic_param_set->scaling_list_present[i])
					memcpy(p_pic_param_set->scaling_list[i],
					       p_pic_param_set->scaling_list[i -
									     1],
					       16 * sizeof(u8));
		}
		if (!p_pic_param_set->scaling_list_present[3]) {
			memcpy(p_pic_param_set->scaling_list[3],
			       sps->scaling_list[3], 16 * sizeof(u8));
			for (i = 4; i < 6; i++)
				if (!p_pic_param_set->scaling_list_present[i])
					memcpy(p_pic_param_set->scaling_list[i],
					       p_pic_param_set->scaling_list[i -
									     1],
					       16 * sizeof(u8));
		}
		for (i = 6; i < 8; i++)
			if (!p_pic_param_set->scaling_list_present[i])
				memcpy(p_pic_param_set->scaling_list[i],
				       sps->scaling_list[i], 64 * sizeof(u8));
	}
}

u32 h264bsd_store_pic_param_set(struct storage_t *p_storage,
				struct pic_param_set_t *p_pic_param_set)
{
	u32 id;

	ASSERT(p_storage);
	ASSERT(p_pic_param_set);
	ASSERT(p_pic_param_set->pic_parameter_set_id < MAX_NUM_PIC_PARAM_SETS);
	ASSERT(p_pic_param_set->seq_parameter_set_id < MAX_NUM_SEQ_PARAM_SETS);

	id = p_pic_param_set->pic_parameter_set_id;

	/* picture parameter set with id equal to id of active pps */
	if (id == p_storage->active_pps_id) {
		/* check whether seq param set changes, force re-activation of
		 * param set if it does. _set active_sps_id to invalid value to
		 * accomplish this */
		if (p_pic_param_set->seq_parameter_set_id !=
		    p_storage->active_sps_id) {
			p_storage->active_pps_id = MAX_NUM_PIC_PARAM_SETS + 1;
		}
	}

	/* _modify scaling_lists if necessary */
	h264bsd_modify_scaling_lists(p_storage, p_pic_param_set);

	p_storage->pps[id] = *p_pic_param_set;

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-  _function: h264bsd_activate_param_sets
-
-      _functional description:
-          _activate certain SPS/PPS combination. _this function shall be
-          called in the beginning of each picture. _picture parameter set
-          can be changed as wanted, but sequence parameter set may only be
-          changed when the starting picture is an IDR picture.
-
-          _when new SPS is activated the function allocates memory for
-          macroblock storages and slice group map and (re-)initializes the
-          decoded picture buffer. _if this is not the first activation the old
-          allocations are freed and _free_dpb called before new allocations.
-
-      _inputs:
-          p_storage        pointer to storage data structure
-          pps_id           identifies the PPS to be activated, SPS id obtained
-                          from the PPS
-          is_idr           flag to indicate if the picture is an IDR picture
-
-      _outputs:
-          none
-
-      _returns:
-          ROCKCHIP_OK       success
-          ROCKCHIP_NOK      non-existing or invalid param set combination,
-                          trying to change SPS with non-IDR picture
-          MEMORY_ALLOCATION_ERROR     failure in memory allocation
-
-----------------------------------------------------------------------------*/

u32 h264bsd_activate_param_sets(struct storage_t *p_storage,
	u32 pps_id, u32 is_idr)
{
	u32 tmp;

	ASSERT(p_storage);
	ASSERT(pps_id < MAX_NUM_PIC_PARAM_SETS);

	/* check that pps parameters do not violate picture size constraints */
	tmp =
	    _check_pps(&p_storage->pps[pps_id],
		       p_storage->sps[p_storage->pps[pps_id].
				      seq_parameter_set_id]);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	/* first activation */
	if (p_storage->active_pps_id == MAX_NUM_PIC_PARAM_SETS) {
		p_storage->active_pps_id = pps_id;
		p_storage->active_pps = &p_storage->pps[pps_id];
		p_storage->active_sps_id =
		    p_storage->active_pps->seq_parameter_set_id;
		p_storage->active_view_sps_id[p_storage->view] =
		    p_storage->active_pps->seq_parameter_set_id;
		p_storage->active_sps =
		    p_storage->sps[p_storage->active_sps_id];
		p_storage->active_view_sps[p_storage->view] =
		    *p_storage->sps[p_storage->active_sps_id];
	} else if (pps_id != p_storage->active_pps_id) {
		/* sequence parameter set shall not change but before an
		   IDR picture */
		if (p_storage->active_sps_id > MAX_NUM_SEQ_PARAM_SETS)
			p_storage->active_sps_changed = 1;

		if (p_storage->pps[pps_id].seq_parameter_set_id !=
		    p_storage->active_view_sps_id[p_storage->view] ||
		    p_storage->active_sps_changed) {
			DEBUG_PRINT(("SEQ PARAM SET CHANGING...\n"));
			p_storage->active_pps_id = pps_id;
			p_storage->active_pps = &p_storage->pps[pps_id];
			p_storage->active_view_sps_id[p_storage->view] =
			    p_storage->active_pps->seq_parameter_set_id;
			p_storage->active_view_sps[p_storage->view] =
			    *p_storage->
			    sps[p_storage->active_view_sps_id[p_storage->view]];
			if (is_idr) {
				ALOGW
				    ("TRYING TO CHANGE SPS IN NON-IDR SLICE\n");
			}
		} else {
			p_storage->active_pps_id = pps_id;
			p_storage->active_pps = &p_storage->pps[pps_id];
		}
	}

	if (is_idr)
		p_storage->num_views = p_storage->view != 0;

	p_storage->active_sps_id =
	    p_storage->active_view_sps_id[p_storage->view];
	p_storage->active_sps = &p_storage->active_view_sps[p_storage->view];
	p_storage->dpb = p_storage->dpbs[p_storage->view];

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-  _function: h264bsd_is_start_of_picture
-
-      _functional description:
-          _determine if the decoder is in the start of a picture. _this
-          information is needed to decide if h264bsd_activate_param_sets and
-          h264bsd_check_gaps_in_frame_num functions should be called. function
-          considers that new picture is starting if no slice headers
-          have been successfully decoded for the current access unit.
-
-      _inputs:
-          p_storage    pointer to storage structure
-
-      _outputs:
-          none
-
-      _returns:
-          ROCKCHIP_TRUE        new picture is starting
-          ROCKCHIP_FALSE       not starting
-
-----------------------------------------------------------------------------*/

u32 h264bsd_is_start_of_picture(struct storage_t *p_storage)
{
	if (p_storage->valid_slice_in_access_unit == ROCKCHIP_FALSE)
		return ROCKCHIP_TRUE;
	else
		return ROCKCHIP_FALSE;
}

/*----------------------------------------------------------------------------
-
-  _function: h264bsd_check_access_unit_boundary
-
-      _functional description:
-          _check if next NAL unit starts a new access unit. _following
-          conditions specify start of a new access unit:
-
-              -NAL unit types 6-11, 13-18 (e.g. SPS, PPS)
-
-         following conditions checked only for slice NAL units, values
-         compared to ones obtained from previous slice:
-
-              -NAL unit type differs (slice / IDR slice)
-              -frame_num differs
-              -nal_ref_idc differs and one of the values is 0
-              -POC information differs
-              -both are IDR slices and idr_pic_id differs
-
-      _inputs:
-          strm        pointer to stream data structure
-          nu_next      pointer to NAL unit structure
-          storage     pointer to storage structure
-
-      _outputs:
-          access_unit_boundary_flag  the result is stored here,
-          ROCKCHIP_TRUE for access unit boundary, ROCKCHIP_FALSE otherwise
-
-      _returns:
-          ROCKCHIP_OK           success
-          ROCKCHIP_NOK          failure, invalid stream data
-          PARAM_SET_ERROR     invalid param set usage
-
-----------------------------------------------------------------------------*/

u32 h264bsd_check_access_unit_boundary(struct strm_data_t *strm,
				       struct nal_unit_t *nu_next,
				       struct storage_t *storage,
				       u32 *access_unit_boundary_flag)
{
	u32 tmp, pps_id, frame_num, idr_pic_id, pic_order_cnt_lsb;
	u32 field_pic_flag = 0, bottom_field_flag = 0;
	s32 delta_pic_order_cnt_bottom, delta_pic_order_cnt[2];
	struct seq_param_set_t *sps = NULL;
	struct pic_param_set_t *pps = NULL;
	u32 view = 0;

	ASSERT(strm);
	ASSERT(nu_next);
	ASSERT(storage);
	ASSERT(storage->sps);
	ASSERT(storage->pps);

	DEBUG_PRINT(("h264bsd_check_access_unit_boundary #\n"));
	/* initialize default output to ROCKCHIP_FALSE */
	*access_unit_boundary_flag = ROCKCHIP_FALSE;

	/* TODO field_pic_flag, bottom_field_flag */

	if (((nu_next->nal_unit_type > 5) && (nu_next->nal_unit_type < 12)) ||
	    ((nu_next->nal_unit_type > 12) && (nu_next->nal_unit_type <= 18))) {
		*access_unit_boundary_flag = ROCKCHIP_TRUE;
		return ROCKCHIP_OK;
	} else if (nu_next->nal_unit_type != NAL_CODED_SLICE &&
		   nu_next->nal_unit_type != NAL_CODED_SLICE_IDR &&
		   nu_next->nal_unit_type != NAL_CODED_SLICE_EXT) {
		return ROCKCHIP_OK;
	}

	/* check if this is the very first call to this function */
	if (storage->aub->first_call_flag) {
		*access_unit_boundary_flag = ROCKCHIP_TRUE;
		storage->aub->first_call_flag = ROCKCHIP_FALSE;
	}

	/* get picture parameter set id */
	tmp = h264bsd_check_pps_id(strm, &pps_id);
	if (tmp != ROCKCHIP_OK)
		return tmp;

	if (nu_next->nal_unit_type == NAL_CODED_SLICE_EXT)
		view = 1;

	/* store sps and pps in separate pointers just to make names shorter */
	pps = &storage->pps[pps_id];

	sps = storage->sps[pps->seq_parameter_set_id];

	if (NULL == pps || NULL == sps)
		return ROCKCHIP_OK;

	/* another view does not start new access unit unless new view_id is
	 * smaller than previous, but other views are handled like new access
	 * units (param set activation etc) */
	if (storage->aub->nu_prev->view_id != nu_next->view_id)
		*access_unit_boundary_flag = ROCKCHIP_TRUE;

	if (storage->aub->nu_prev->nal_ref_idc != nu_next->nal_ref_idc &&
	    (storage->aub->nu_prev->nal_ref_idc == 0 ||
	     nu_next->nal_ref_idc == 0)) {
		*access_unit_boundary_flag = ROCKCHIP_TRUE;
		storage->aub->new_picture = ROCKCHIP_TRUE;
	} else {
		storage->aub->new_picture = ROCKCHIP_FALSE;
	}

	if ((storage->aub->nu_prev->nal_unit_type == NAL_CODED_SLICE_IDR &&
	     nu_next->nal_unit_type != NAL_CODED_SLICE_IDR) ||
	    (storage->aub->nu_prev->nal_unit_type != NAL_CODED_SLICE_IDR &&
	     nu_next->nal_unit_type == NAL_CODED_SLICE_IDR))
		*access_unit_boundary_flag = ROCKCHIP_TRUE;

	tmp = h264bsd_check_frame_num(strm, sps->max_frame_num, &frame_num);
	if (tmp != ROCKCHIP_OK)
		return ROCKCHIP_NOK;

	if (storage->aub->prev_frame_num != frame_num) {
		storage->aub->prev_frame_num = frame_num;
		*access_unit_boundary_flag = ROCKCHIP_TRUE;
	}

	tmp =
	    h264bsd_check_field_pic_flag(strm, sps->max_frame_num,
					 nu_next->nal_unit_type,
					 !sps->frm_mbs_only_flag,
					 &field_pic_flag);

	if (field_pic_flag != storage->aub->prev_field_pic_flag) {
		storage->aub->prev_field_pic_flag = field_pic_flag;
		*access_unit_boundary_flag = ROCKCHIP_TRUE;
	}

	tmp = h264bsd_check_bottom_field_flag(strm, sps->max_frame_num,
					      nu_next->nal_unit_type,
					      !sps->frm_mbs_only_flag,
					      &bottom_field_flag);

	DEBUG_PRINT(("FIELD %d bottom %d\n", field_pic_flag,
		     bottom_field_flag));

	if (bottom_field_flag != storage->aub->prev_bottom_field_flag) {
		storage->aub->prev_bottom_field_flag = bottom_field_flag;
		*access_unit_boundary_flag = ROCKCHIP_TRUE;
	}

	if (nu_next->nal_unit_type == NAL_CODED_SLICE_IDR) {
		tmp = h264bsd_check_idr_pic_id(strm, sps->max_frame_num,
					       nu_next->nal_unit_type,
					       !sps->frm_mbs_only_flag,
					       &idr_pic_id);
		if (tmp != ROCKCHIP_OK)
			return ROCKCHIP_NOK;

		if (storage->aub->nu_prev->nal_unit_type ==
		    NAL_CODED_SLICE_IDR &&
		    storage->aub->prev_idr_pic_id != idr_pic_id)
			*access_unit_boundary_flag = ROCKCHIP_TRUE;

		storage->aub->prev_idr_pic_id = idr_pic_id;
	}

	if (sps->pic_order_cnt_type == 0) {
		tmp =
		    h264bsd_check_pic_order_cnt_lsb(strm, sps,
						    nu_next->nal_unit_type,
						    &pic_order_cnt_lsb);
		if (tmp != ROCKCHIP_OK)
			return ROCKCHIP_NOK;

		if (storage->aub->prev_pic_order_cnt_lsb != pic_order_cnt_lsb) {
			storage->aub->prev_pic_order_cnt_lsb =
			    pic_order_cnt_lsb;
			*access_unit_boundary_flag = ROCKCHIP_TRUE;
		}

		if (pps->pic_order_present_flag) {
			tmp = h264bsd_check_delta_pic_order_cnt_bottom
				(strm, sps, nu_next->nal_unit_type,
				 &delta_pic_order_cnt_bottom);
			if (tmp != ROCKCHIP_OK)
				return tmp;

			if (storage->aub->prev_delta_pic_order_cnt_bottom !=
			    delta_pic_order_cnt_bottom) {
				storage->aub->prev_delta_pic_order_cnt_bottom =
				    delta_pic_order_cnt_bottom;
				*access_unit_boundary_flag = ROCKCHIP_TRUE;
			}
		}
	} else if (sps->pic_order_cnt_type == 1 &&
		   !sps->delta_pic_order_always_zero_flag) {
		tmp =
		    h264bsd_check_delta_pic_order_cnt(strm, sps,
						      nu_next->nal_unit_type,
						      pps->
						      pic_order_present_flag,
						      delta_pic_order_cnt);
		if (tmp != ROCKCHIP_OK)
			return tmp;

		if (storage->aub->prev_delta_pic_order_cnt[0] !=
		    delta_pic_order_cnt[0]) {
			storage->aub->prev_delta_pic_order_cnt[0] =
			    delta_pic_order_cnt[0];
			*access_unit_boundary_flag = ROCKCHIP_TRUE;
		}

		if (pps->pic_order_present_flag)
			if (storage->aub->prev_delta_pic_order_cnt[1] !=
			    delta_pic_order_cnt[1]) {
				storage->aub->prev_delta_pic_order_cnt[1] =
				    delta_pic_order_cnt[1];
				*access_unit_boundary_flag = ROCKCHIP_TRUE;
			}
	}

	*storage->aub->nu_prev = *nu_next;

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-  _function: _check_pps
-
-      _functional description:
-          _check picture parameter set. _contents of the picture parameter
-          set information that depends on the image dimensions is checked
-          against the dimensions in the sps.
-
-      _inputs:
-          pps     pointer to picture paramter set
-          sps     pointer to sequence parameter set
-
-      _outputs:
-          none
-
-      _returns:
-          ROCKCHIP_OK      everything ok
-          ROCKCHIP_NOK     invalid data in picture parameter set
-
-----------------------------------------------------------------------------*/
u32 _check_pps(struct pic_param_set_t *pps, struct seq_param_set_t *sps)
{
	u32 i;
	u32 pic_size;

	if (NULL == sps || NULL == pps)
		return ROCKCHIP_NOK;

	pic_size = sps->pic_width_in_mbs * sps->pic_height_in_mbs;

	/* check slice group params */
	if (pps->num_slice_groups > 1) {
		/* no FMO supported if stream may contain interlaced stuff */
		if (sps->frm_mbs_only_flag == 0)
			return ROCKCHIP_NOK;

		if (pps->slice_group_map_type == 0) {
			ASSERT(pps->run_length);
			for (i = 0; i < pps->num_slice_groups; i++) {
				if (pps->run_length[i] > pic_size)
					return ROCKCHIP_NOK;
			}
		} else if (pps->slice_group_map_type == 2) {
			ASSERT(pps->top_left);
			ASSERT(pps->bottom_right);
			for (i = 0; i < pps->num_slice_groups - 1; i++) {
				if (pps->top_left[i] > pps->bottom_right[i] ||
				    pps->bottom_right[i] >= pic_size)
					return ROCKCHIP_NOK;

				if ((pps->top_left[i] % sps->pic_width_in_mbs) >
				    (pps->bottom_right[i] %
				     sps->pic_width_in_mbs))
					return ROCKCHIP_NOK;
			}
		} else if (pps->slice_group_map_type > 2 &&
			   pps->slice_group_map_type < 6) {
			if (pps->slice_group_change_rate > pic_size)
				return ROCKCHIP_NOK;
		} else if (pps->slice_group_map_type == 6 &&
			   pps->pic_size_in_map_units < pic_size)
			return ROCKCHIP_NOK;
	}

	return ROCKCHIP_OK;
}

/*----------------------------------------------------------------------------
-
-  _function: h264bsd_valid_param_sets
-
-      _functional description:
-          _check if any valid SPS/PPS combination exists in the storage.
-          _function tries each PPS in the buffer and checks if corresponding
-          SPS exists and calls _check_pps to determine if the PPS conforms
-          to image dimensions of the SPS.
-
-      _inputs:
-          p_storage    pointer to storage structure
-
-      _outputs:
-          ROCKCHIP_OK   there is at least one valid combination
-          ROCKCHIP_NOK  no valid combinations found
-
-----------------------------------------------------------------------------*/

u32 h264bsd_valid_param_sets(struct storage_t *p_storage)
{
	u32 i;
	u32 tmp;

	ASSERT(p_storage);

	for (i = 0; i < MAX_NUM_PIC_PARAM_SETS; i++) {
		tmp = _check_pps(&p_storage->pps[i],
		    p_storage->sps[p_storage->pps[i].seq_parameter_set_id]);
		if (tmp == ROCKCHIP_OK)
			return ROCKCHIP_OK;
	}

	return ROCKCHIP_NOK;
}

/*----------------------------------------------------------------------------
-  _function name   : h264bsd_allocate_sw_resources
-  _description     :
-  _return type     : u32
-  _argument        : const void *dwl
-  _argument        : storage_t *p_storage
-  _argument        : u32 is_high_supported
-----------------------------------------------------------------------------*/
u32 h264bsd_allocate_sw_resources(struct storage_t *p_storage,
	u32 is_high_supported, u32 ts_en)
{
	/*u32 tmp; */
	const struct seq_param_set_t *p_sps = p_storage->active_sps;

	p_storage->pic_size_in_mbs =
	    p_sps->pic_width_in_mbs * p_sps->pic_height_in_mbs;

	/* note that calling _reset_dpb here results in losing all
	 * pictures currently in DPB -> nothing will be output from
	 * the buffer even if no_output_of_prior_pics_flag is ROCKCHIP_FALSE */
	return h264bsd_reset_dpb(p_storage->dpb, p_storage->pic_size_in_mbs,
				 p_sps->max_dpb_size, p_sps->num_ref_frames,
				 p_sps->max_frame_num,
				 p_sps->mono_chrome, is_high_supported, ts_en);
}
