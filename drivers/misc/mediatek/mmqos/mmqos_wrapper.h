/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2025 MediaTek Inc.
 */
#ifndef __MMQOS_WRAPPER_H__
#define __MMQOS_WRAPPER_H__

#include <dt-bindings/interconnect/mtk,mmqos.h>
#include <soc/mediatek/mmqos.h>

#include "mtk-interconnect.h"

enum {
	BW_COMP_NONE = 0,
	BW_COMP_DEFAULT,
	BW_COMP_END
};

/**
 * struct mm_qos_request
 * owner_node: To update all master once.
 * master_id: Larb and port combination.
 * bw_value: Master data BW.
 * hrt_value: Master hrt BW.
 * comp_type: Compression type.
.* init: Initialized check.
 * need_update: Update check.
 * icc_path: request interconnect path
 */
struct mm_qos_request {
	struct list_head owner_node;
	u32 master_id;
	u32 bw_value;
	u32 hrt_value;
	u32 comp_type;
	bool init;
	bool need_update;
	struct icc_path *icc_path;
};

#if IS_ENABLED(CONFIG_INTERCONNECT_MTK_MMQOS_COMMON)
/**
 * mm_qos_add_request - add mm_qos_request into owner_list
 *    call this API once when init driver for efficiency
 * @owner_list: each caller should have its owner list, mmdvfs use this
 *    owner_list to update related setting at once.
 * @req: mm_qos_request to be used for mm_qos mechanism.
 * @master_id: master ID of this request, use SMI_PMQOS_ENC to construct it.
 * @dst_id: dst id of this request, can use default icc_dst_id if no assign.
 *
 * Returns 0, or -errno
 */
s32 mm_qos_add_request(struct list_head *owner_list, struct mm_qos_request *req,
		       u32 master_id, u32 dst_id);

/**
 * mm_qos_set_request - set requirement to adjust system setting
 *    this API is only used to prepare the setting, call
 *    mm_qos_update_all_request to accurately update system setting.
 * @req: mm_qos_request to be indicated for related master.
 * @bw_value: mm qos requirement
 * @hrt_value: mm qos HRT requirement
 * @comp_type: if mm qos requirement has compression or not (BW_COMP_XXX)
 *
 * Returns 0, or -errno
 */
s32 mm_qos_set_request(struct mm_qos_request *req, u32 bw_value, u32 hrt_value, u32 comp_type);

/**
 * mm_qos_set_bw_request - set mm qos bw requirement
 *    same as mm_qos_set_request, but configure bw_value only.
 * @req: mm_qos_request to be indicated for related master.
 * @bw_value: mm qos requirement
 * @comp_type: if mm qos requirement has compression or not (BW_COMP_XXX)
 *
 * Returns 0, or -errno
 */
s32 mm_qos_set_bw_request(struct mm_qos_request *req, u32 bw_value, s32 comp_type);

/**
 * mm_qos_set_hrt_request - set mm qos hrt requirement
 *    same as mm_qos_set_request, but configure hrt_value only.
 * @req: mm_qos_request to be indicated for related master.
 * @hrt_value: mm qos HRT requirement
 *
 * Returns 0, or -errno
 */
s32 mm_qos_set_hrt_request(struct mm_qos_request *req, u32 hrt_value);

/**
 * mm_qos_update_all_request - update configured requirement to system setting
 * @owner_list: this list contains all mm_qos_request items from caller
 */
void mm_qos_update_all_request(struct list_head *owner_list);

/**
 * mm_qos_remove_all_request - remove all mm_qos_request items from owner_list
 *    call this API once when exit driver for efficiency
 * @owner_list: this list contains all mm_qos_request items from caller.
 */
void mm_qos_remove_all_request(struct list_head *owner_list);

/**
 * mm_qos_update_all_request_zero - set zero to all mm_qos_request items of
 *    owner_list, and also call mm_qos_update_all_request to update
 *    system setting.
 *    Use this API when all requirements are ended.
 * @owner_list: each caller should have its owner list, mmdvfs use this
 *    owner_list to update related setting at once.
 */
void mm_qos_update_all_request_zero(struct list_head *owner_list);
#else
static inline s32 mm_qos_add_request(struct list_head *owner_list, struct mm_qos_request *req,
				     u32 master_id)
{
	return 0;
}

static inline s32 mm_qos_set_request(struct mm_qos_request *req, u32 bw_value,
				     u32 hrt_value, s32 comp_type)
{
	return 0;
}

static inline s32 mm_qos_set_bw_request(struct mm_qos_request *req, u32 bw_value, s32 comp_type)
{
	return 0;
}

static inline s32 mm_qos_set_hrt_request(struct mm_qos_request *req, u32 hrt_value)
{
	return 0;
}

static inline void mm_qos_update_all_request(struct list_head *owner_list)
{
}

static inline void mm_qos_remove_all_request(struct list_head *owner_list)
{
}

static inline void mm_qos_update_all_request_zero(struct list_head *owner_list)
{
}
#endif
#endif /* __MMQOS_WRAPPER_H__ */
