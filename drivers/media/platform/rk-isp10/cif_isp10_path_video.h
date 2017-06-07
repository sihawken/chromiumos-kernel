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

#ifndef _CIF_ISP10_PATH_VIDEO_H
#define _CIF_ISP10_PATH_VIDEO_H

#include "cif_isp10_common.h"

struct cif_isp10_device;

int cif_isp10_register_videodev(struct cif_isp10_device *dev,
				enum cif_isp10_stream_id stream_id);
				
void cif_isp10_unregister_videodev(struct cif_isp10_device *dev,
				   enum cif_isp10_stream_id stream_id);

void cif_isp10_v4l2_event(struct cif_isp10_device *dev, __u32 frame_sequence);

void cif_isp10_init_video_output_formats(void);

int cif_isp10_mi_isr(unsigned int mi_mis, void *cntxt);

int cif_isp10_stream_init(struct cif_isp10_device *dev, u32 stream_ids);
int cif_isp10_stream_release(struct cif_isp10_device *dev, int stream_ids);

int cif_isp10_streamon(struct cif_isp10_device *dev, u32 stream_ids);
int cif_isp10_streamoff(struct cif_isp10_device *dev, u32 stream_ids);

#endif
