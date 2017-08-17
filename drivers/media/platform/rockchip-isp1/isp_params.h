/*
 * Rockchip driver for CIF ISP 1.0
 * (Based on Intel driver for sofiaxxx)
 *
 * Copyright (C) 2015 Intel Mobile Communications GmbH
 * Copyright (C) 2017 Fuzhou Rockchip Electronics Co., Ltd. *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef _RKISP1_ISP_H
#define _RKISP1_ISP_H

#include <media/rkisp1-config.h>
#include "common.h"

struct rkisp1_device;

/* simple pool, max item num size is equal to max pool size subs 1 */
#define RKISP1_ISP_PARAMS_POOL_MAX (4 + 1)

struct rkisp1_isp_params_item {
	struct cifisp_isp_params_cfg configs;

	/* frme id of the params taken effect, set when params are applied */
	unsigned int frame_id;
	unsigned int module_enables;
};

struct rkisp1_isp_params_pool {
	struct rkisp1_isp_params_item items[RKISP1_ISP_PARAMS_POOL_MAX];
	/* last configs queued in pool, to be applied */
	unsigned int last_cfg_ind;
	/* current used configs, updated after applied */
	unsigned int cur_cfg_ind;
};

struct rkisp1_isp_params_vdev {
	struct rkisp1_vdev_node vnode;
	/* Current ISP parameters */
	spinlock_t config_lock;
	struct rkisp1_isp_params_pool params_pool;

	bool streamon;
	struct rkisp1_device *dev;
	unsigned int frame_id;    /* current frame id */

	bool cif_ism_cropping;
	enum v4l2_quantization quantization;
	enum cif_fmt_raw_pat_type raw_type;

	/* input resolution needed for LSC param check */
	unsigned int isp_acq_width;
	unsigned int isp_acq_height;
	unsigned int active_lsc_width;
	unsigned int active_lsc_height;

};

/* config params before ISP streaming */
void rkisp1_configure_isp(struct rkisp1_isp_params_vdev *params_vdev,
			  struct rkisp1_fmt *in_fmt,
			  enum v4l2_quantization quantization);
void rkisp1_disable_isp(struct rkisp1_isp_params_vdev *params_vdev);

int rkisp1_register_params_vdev(struct rkisp1_isp_params_vdev *params_vdev,
				struct v4l2_device *v4l2_dev,
				struct rkisp1_device *dev);

void rkisp1_unregister_params_vdev(struct rkisp1_isp_params_vdev *params_vdev);

unsigned int rkisp1_get_active_meas(struct rkisp1_isp_params_vdev *params_vdev,
				    unsigned int frame_id);

void rkisp1_params_v_start(struct rkisp1_isp_params_vdev *params_vdev);

void rkisp1_params_isr(struct rkisp1_isp_params_vdev *params_vdev, u32 isp_mis);

#endif /* _RKISP1_ISP_H */

