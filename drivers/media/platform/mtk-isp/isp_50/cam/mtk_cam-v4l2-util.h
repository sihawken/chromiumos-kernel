/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Frederic Chen <frederic.chen@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

#ifndef __MTK_CAM_DEV_V4L2_H__
#define __MTK_CAM_DEV_V4L2_H__

#include <media/v4l2-device.h>
#include <media/videobuf2-v4l2.h>

#define V4L2_EVENT_MTK_CAM_CLASS	\
	(V4L2_EVENT_PRIVATE_START | 0x200)
#define V4L2_EVENT_MTK_CAM_ENGINE_STATE	\
	(V4L2_EVENT_MTK_CAM_CLASS | 0x1)
#define V4L2_EVENT_MTK_CAM_FRAME_DONE	\
	(V4L2_EVENT_MTK_CAM_CLASS | 0x2)

/* For v4l2 event data, must smaller than 64 bytes */
struct mtk_cam_dev_stat_event_data {
	__u32 frame_number;
	__u32 irq_status_mask;
	__u32 dma_status_mask;
};

struct mtk_cam_dev_frame_done_event_data {
	__u32 frame_id;
	__u32 user_sequence;
};

#endif /* __MTK_CAM_DEV_V4L2_H__ */
