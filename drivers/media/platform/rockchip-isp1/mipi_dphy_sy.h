/*
 * Rockchip MIPI Synopsys DPHY driver
 *
 * Copyright (C) 2017 Fuzhou Rockchip Electronics Co., Ltd.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef __MIPI_DPHY_SY_H__
#define __MIPI_DPHY_SY_H__

#include <media/v4l2-subdev.h>

enum mipi_dphy_sy_pads {
	MIPI_DPHY_SY_PAD_SOURCE = 0,
	MIPI_DPHY_SY_PAD_SINK,
	MIPI_DPHY_SY_PADS_NUM,
};

int mipi_dphy_sy_lanes(struct v4l2_subdev *sd);

#endif /* __RKISP1_MIPI_DPHY_SY_H__ */
