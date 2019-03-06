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

#ifndef __MTK_DIP_DEV_V4L2_H__
#define __MTK_DIP_DEV_V4L2_H__

#include <media/v4l2-device.h>
#include <media/videobuf2-v4l2.h>

/*
 * Events
 *
 * V4L2_EVENT_MTK_DIP_FRAME_DONE: Hardware has finished a frame
 */

#define V4L2_EVENT_MTK_DIP_CLASS	\
	(V4L2_EVENT_PRIVATE_START | 0x200)
#define V4L2_EVENT_MTK_DIP_FRAME_DONE	\
	(V4L2_EVENT_MTK_DIP_CLASS | 0x2)


struct mtk_dip_dev_frame_done_event_data {
	__u32 frame_id;	/* The frame id of mtk_dip_ctx_buf */
	__u32 user_sequence;	/* reserved and not used now */
};

#endif /* __MTK_DIP_DEV_V4L2_H__ */
