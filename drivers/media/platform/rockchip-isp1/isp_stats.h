/*
 * Rockchip driver for CIF ISP 1.0
 * (Based on Intel driver for sofiaxxx)
 *
 * Copyright (C) 2015 Intel Mobile Communications GmbH
 * Copyright (C) 2017 Fuzhou Rockchip Electronics Co., Ltd.
 *
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef _RKISP1_ISP_STATS_H
#define _RKISP1_ISP_STATS_H

#include <media/rkisp1-config.h>
#include "common.h"

struct rkisp1_isp_stats_vdev;

enum rkisp1_isp_readout_cmd {
	RKISP1_ISP_READOUT_MEAS,
	/* TODO: metadata */
	RKISP1_ISP_READOUT_META,
};

struct rkisp1_isp_readout_work {
	struct work_struct work;
	struct rkisp1_isp_stats_vdev *stats_vdev;

	unsigned int frame_id;
	enum rkisp1_isp_readout_cmd readout;
	struct vb2_buffer *vb;
	unsigned int stream_id;
};

struct rkisp1_isp_stats_vdev {
	struct rkisp1_vdev_node vnode;
	struct cifisp_stat_buffer meas_stats;

	/* ISP statistics related */
	spinlock_t irq_lock;
	struct list_head stat;		/* stats buffer list */

	bool streamon;
	void __iomem *base_addr;	/* registers base address */
	unsigned int v_blanking_us;

	unsigned int frame_id;
	unsigned int active_meas;

	struct timeval vs_t;	/* updated each frame */
	struct timeval fi_t;	/* updated each frame */
	struct workqueue_struct *readout_wq;
};

void rkisp1_stats_frame_in(struct rkisp1_isp_stats_vdev *stats_vdev,
			   const struct timeval *fi_t);

void rkisp1_stats_v_start(struct rkisp1_isp_stats_vdev *stats_vdev,
			  const struct timeval *vs_t);

int rkisp1_stats_isr(struct rkisp1_isp_stats_vdev *stats_vdev, u32 isp_mis);

int rkisp1_register_stats_vdev(struct rkisp1_isp_stats_vdev *stats_vdev,
			       struct v4l2_device *v4l2_dev,
			       void __iomem *base_addr);

void rkisp1_unregister_stats_vdev(struct rkisp1_isp_stats_vdev *stats_vdev);

#endif /* _RKISP1_ISP_STATS_H */

