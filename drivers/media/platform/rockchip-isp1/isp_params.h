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

#ifndef _RKISP1_ISP_H
#define _RKISP1_ISP_H

#include <media/rkisp1-config.h>
#include "common.h"

/* correspond to bit field values */
enum rkisp1_image_effect {
	RKISP1_IE_BW = 0,
	RKISP1_IE_NEGATIVE = 1,
	RKISP1_IE_SEPIA = 2,
	RKISP1_IE_C_SEL = 3,
	RKISP1_IE_EMBOSS = 4,
	RKISP1_IE_SKETCH = 5,
	RKISP1_IE_NONE		/* not a bit field value */
};

struct rkisp1_isp_other_cfgs {
	struct cifisp_isp_other_cfg *last_or_new;
	struct cifisp_isp_other_cfg *curr;
	struct cifisp_isp_other_cfg cfgs[2];
	unsigned int module_updates;
};

struct rkisp1_isp_meas_cfgs {
	struct cifisp_isp_meas_cfg *last_or_new;
	struct cifisp_isp_meas_cfg *curr;
	struct cifisp_isp_meas_cfg cfgs[2];
	unsigned int module_updates;
};

struct rkisp1_isp_params_vdev {
	struct rkisp1_vdev_node vnode;
	/*
	 * Purpose of mutex is to protect and serialize use
	 * of isp data structure and CIF API calls.
	 */
	struct mutex mutex;
	/* Current ISP parameters */
	spinlock_t config_lock;
	struct rkisp1_isp_other_cfgs other_cfgs;
	struct rkisp1_isp_meas_cfgs meas_cfgs;
	bool cif_ism_cropping;

	enum v4l2_quantization quantization;

	/* input resolution needed for LSC param check */
	unsigned int input_width;
	unsigned int input_height;
	unsigned int active_lsc_width;
	unsigned int active_lsc_height;

};

void rkisp1_configure_isp(struct rkisp1_isp_params_vdev *params_vdev,
			  struct rkisp1_fmt *in_fmt,
			  enum v4l2_quantization quantization);
void rkisp1_disable_isp(struct rkisp1_isp_params_vdev *params_vdev);

#endif /* _RKISP1_ISP_H */

