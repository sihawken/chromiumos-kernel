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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef __MTK_ISP_DEV_V4L2_H__
#define __MTK_ISP_DEV_V4L2_H__

#include <media/v4l2-device.h>
#include <media/videobuf2-v4l2.h>


/*
 * Events
 *
 * V4L2_EVENT_MTK_ISP_ENGINE_STATE: AF statistics data ready
 * V4L2_EVENT_MTK_ISP_FRAME_DONE: Hardware has finished a frame
 */

#define V4L2_EVENT_MTK_ISP_CLASS	\
	(V4L2_EVENT_PRIVATE_START | 0x200)
#define V4L2_EVENT_MTK_ISP_ENGINE_STATE	\
	(V4L2_EVENT_MTK_ISP_CLASS | 0x1)
#define V4L2_EVENT_MTK_ISP_FRAME_DONE	\
	(V4L2_EVENT_MTK_ISP_CLASS | 0x2)

/* For v4l2 event data, must smaller than 64 bytes */
struct mtk_isp_dev_stat_event_data {
	__u32 frame_number;
	__u32 irq_status_mask;
	__u32 dma_status_mask;
};

struct mtk_isp_dev_frame_done_event_data {
	__u32 frame_id;	/* The frame id of mtk_isp_ctx_buf */
	__u32 user_sequence;	/* Sequence number assigned by user, */
				/* for example, p1's magic number */
};

#endif /* __MTK_ISP_DEV_V4L2_H__ */
