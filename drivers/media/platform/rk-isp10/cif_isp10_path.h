/*
 *************************************************************************
 * Rockchip driver for CIF ISP 1.0
 * (Based on Intel driver for sofiaxxx)
 *
 * Copyright (C) 2015 Intel Mobile Communications GmbH
 * Copyright (C) 2016 Fuzhou Rockchip Electronics Co., Ltd.
 *
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *************************************************************************
 */

#ifndef _CIF_ISP10_PATH_H
#define _CIF_ISP10_PATH_H

//#include "cif_isp10_common.h"
#include "cif_isp10.h"

struct cif_isp10_stream;

int register_stream_subdev(struct cif_isp10_stream *stream,
			   struct v4l2_device *v4l2_dev);

void unregister_stream_subdev(struct cif_isp10_stream *stream);

int cif_isp10_config_rsz(struct cif_isp10_device *dev,
			 enum cif_isp10_stream_id stream_id,
			 bool async);

int cif_isp10_config_dcrop(struct cif_isp10_device *dev,
			   enum cif_isp10_stream_id stream_id,
			   bool async);

#endif
