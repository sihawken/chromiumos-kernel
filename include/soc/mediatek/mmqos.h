/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2025 MediaTek Inc.
 * Author: Kyrie Wu <kyrie.wu@mediatek.com>
 */

#ifndef __MTK_MMQOS_H__
#define __MTK_MMQOS_H__

#define MTK_MMQOS_MAX_BW	(0x10000000)

#define ENABLE_INTERCONNECT_V2

enum hrt_type {
	HRT_MD,
	HRT_CAM,
	HRT_DISP,
	HRT_MML,
	HRT_TYPE_NUM,
	HRT_NONE = HRT_TYPE_NUM,
	HRT_MAX_BWL,
	HRT_DISP_BY_LARB,
	SRT_VDEC,
	SRT_VENC,
	SRT_MDP,
	SRT_MML,
};

enum {
	BW_THROTTLE_START = 1,
	BW_THROTTLE_END
};

enum hrt_scen {
	CAM_SCEN_CHANGE,
	MD_SPEECH,
};

#if IS_ENABLED(CONFIG_INTERCONNECT_MTK_MMQOS_COMMON)
void mtk_mmqos_wait_throttle_done(void);
s32 mtk_mmqos_set_hrt_bw(enum hrt_type type, u32 bw);
s32 mtk_mmqos_get_hrt_ratio(enum hrt_type type);
s32 mtk_mmqos_get_avail_hrt_bw(enum hrt_type type);
s32 mtk_mmqos_register_bw_throttle_notifier(struct notifier_block *nb);
s32 mtk_mmqos_unregister_bw_throttle_notifier(struct notifier_block *nb);
s32 mtk_mmqos_hrt_scen(enum hrt_scen, bool is_start);
s32 mtk_mmqos_system_qos_update(unsigned short qos_status);
void mtk_mmqos_is_dualpipe_enable(bool is_enable);
#else
static inline void mtk_mmqos_wait_throttle_done(void)
{
}

static inline s32 mtk_mmqos_set_hrt_bw(enum hrt_type type, u32 bw)
{
	return 0;
}

static inline s32 mtk_mmqos_get_hrt_ratio(enum hrt_type type)
{
	return 0;
}

static inline s32 mtk_mmqos_get_avail_hrt_bw(enum hrt_type type)
{
	return -1;
}

static inline s32 mtk_mmqos_register_bw_throttle_notifier(struct notifier_block *nb)
{
	return 0;
}

static inline s32 mtk_mmqos_unregister_bw_throttle_notifier(struct notifier_block *nb)
{
	return 0;
}

static inline s32 mtk_mmqos_hrt_scen(enum hrt_scen, bool is_start)
{
	return 0;
}

static inline s32 mtk_mmqos_system_qos_update(unsigned short qos_status)
{
	return 0;
}

static inline void mtk_mmqos_is_dualpipe_enable(bool is_enable)
{
}

#endif

#endif /* MTK_MMQOS_H */
