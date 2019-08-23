// SPDX-License-Identifier: GPL-2.0
/*
 * Virtio Video Encoder
 *
 * Copyright 2019 Google LLC.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */

#ifndef _LINUX_VIRTIO_VENC_VENC_H
#define _LINUX_VIRTIO_VENC_VENC_H

#include <linux/completion.h>
#include <linux/mutex.h>
#include <linux/virtio.h>
#include <linux/workqueue.h>
#include <media/v4l2-device.h>

#include "venc_host_messages.h"

struct virtio_venc {
	struct virtio_device *virt_dev;
	struct v4l2_device v4l2_dev;

	struct video_device enc_vdev;
	struct mutex venc_lock;

	struct virtqueue *vq_in;
	struct mutex vq_in_lock;
	struct work_struct vq_in_work;

	struct virtqueue *vq_out;
	struct mutex vq_out_lock;
	struct work_struct vq_out_work;

	struct list_head host_msg_subscriptions;
	struct list_head contexts;

	wait_queue_head_t out_waitq;

	struct venc_host_format_desc raw_formats[VENC_HOST_NUM_FORMATS];
	unsigned int num_raw_formats;
	struct venc_host_format_desc coded_formats[VENC_HOST_NUM_FORMATS];
	unsigned int num_coded_formats;

	unsigned int next_session_id;
};

struct venc_host_msg_subscription {
	struct list_head list_entry;
	struct completion completion;
	unsigned int type;
	unsigned int session_id;
	unsigned int buffer_type;
	unsigned int buffer_index;
};

#endif
