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

#ifndef _RKISP1_COMMON_H
#define _RKISP1_COMMON_H

#include <media/media-device.h>
#include <media/media-entity.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/videobuf2-dma-contig.h>

#define RKISP1_V4L2_SP_DEV_MAJOR 0
#define RKISP1_V4L2_ISP_DEV_MAJOR 1
#define RKISP1_V4L2_MP_DEV_MAJOR 2

struct cif_isp10_v4l2_fh;

#define GRP_ID_SENSOR           (1 << 8)
#define GRP_ID_MIPIPHY          (1 << 9)
#define GRP_ID_ISP              (1 << 10)
#define GRP_ID_ISP_MP		(1 << 11)
#define GRP_ID_ISP_SP		(1 << 12)

enum isp_subdev_index {
	IDX_SENSOR,
	IDX_MIPIPHY,
	IDX_ISP,
	IDX_ISP_PATH,
	IDX_MAX,
};

enum cif_isp10_sd_type {
	RKISP1_SD_SENSOR = 0,
	RKISP1_SD_PHY_CSI,
	RKISP1_SD_VCM,
	RKISP1_SD_FLASH,
	RKISP1_SD_MAX,
};

enum cif_isp10_stream_id {
	RKISP1_STREAM_SP = 0x1,
	RKISP1_STREAM_MP = 0x2,
	RKISP1_STREAM_ISP = 0x4
};

#define RKISP1_ALL_STREAMS \
	(RKISP1_STREAM_SP | RKISP1_STREAM_MP)

struct cif_isp10_pipeline;

typedef int (*cif_isp10_pipeline_open) (struct cif_isp10_pipeline * p,
					struct media_entity * me, bool prepare);

typedef int (*cif_isp10_pipeline_close) (struct cif_isp10_pipeline * p);

typedef int (*cif_isp10_pipeline_set_stream) (struct cif_isp10_pipeline * p,
					      bool on);

/*
 * struct cif_isp10_pipeline - An ISP hardware pipeline
 * @entities: Bitmask of entities in the pipeline (indexed by entity ID)
 */
struct cif_isp10_pipeline {
	struct media_pipeline pipe;
	struct v4l2_subdev *subdevs[IDX_MAX];
	cif_isp10_pipeline_open open;
	cif_isp10_pipeline_close close;
	cif_isp10_pipeline_set_stream set_stream;
};

/* One structure per video node */
struct cif_isp10_vdev_node {
	struct vb2_queue buf_queue;
	struct mutex qlock;
	struct video_device vdev;
	struct media_pad pad;
	struct cif_isp10_pipeline pipe;
};

enum cif_isp10_pix_fmt {
	/* YUV */
	CIF_YUV400 = 0x10008000,
	CIF_YVU400 = 0x10008004,

	CIF_YUV420I = 0x1000c220,
	CIF_YUV420SP = 0x1000c221,	/* NV12 */
	CIF_YUV420P = 0x1000c222,
	CIF_YVU420I = 0x1000c224,
	CIF_YVU420SP = 0x1000c225,	/* NV21 */
	CIF_YVU420P = 0x1000c226,	/* YV12 */

	CIF_YUV422I = 0x10010240,
	CIF_YUV422SP = 0x10010241,
	CIF_YUV422P = 0x10010242,
	CIF_YVU422I = 0x10010244,
	CIF_YVU422SP = 0x10010245,
	CIF_YVU422P = 0x10010246,

	CIF_YUV444I = 0x10018440,
	CIF_YUV444SP = 0x10018441,
	CIF_YUV444P = 0x10018442,
	CIF_YVU444I = 0x10018444,
	CIF_YVU444SP = 0x10018445,
	CIF_YVU444P = 0x10018446,

	CIF_UYV400 = 0x10008008,

	CIF_UYV420I = 0x1000c228,
	CIF_UYV420SP = 0x1000c229,
	CIF_UYV420P = 0x1000c22a,
	CIF_VYU420I = 0x1000c22c,
	CIF_VYU420SP = 0x1000c22d,
	CIF_VYU420P = 0x1000c22e,

	CIF_UYV422I = 0x10010248,
	CIF_UYV422SP = 0x10010249,
	CIF_UYV422P = 0x1001024a,
	CIF_VYU422I = 0x1001024c,
	CIF_VYU422SP = 0x1001024d,
	CIF_VYU422P = 0x1001024e,

	CIF_UYV444I = 0x10018448,
	CIF_UYV444SP = 0x10018449,
	CIF_UYV444P = 0x1001844a,
	CIF_VYU444I = 0x1001844c,
	CIF_VYU444SP = 0x1001844d,
	CIF_VYU444P = 0x1001844e,

	/* RGB */
	CIF_RGB565 = 0x20010000,
	CIF_RGB666 = 0x20012000,
	CIF_RGB888 = 0x20018000,

	/* RAW Bayer */
	CIF_BAYER_SBGGR8 = 0x30008000,
	CIF_BAYER_SGBRG8 = 0x30008010,
	CIF_BAYER_SGRBG8 = 0x30008020,
	CIF_BAYER_SRGGB8 = 0x30008030,

	CIF_BAYER_SBGGR10 = 0x3000a000,
	CIF_BAYER_SGBRG10 = 0x3000a010,
	CIF_BAYER_SGRBG10 = 0x3000a020,
	CIF_BAYER_SRGGB10 = 0x3000a030,

	CIF_BAYER_SBGGR12 = 0x3000c000,
	CIF_BAYER_SGBRG12 = 0x3000c010,
	CIF_BAYER_SGRBG12 = 0x3000c020,
	CIF_BAYER_SRGGB12 = 0x3000c030,

	/* Data */
	CIF_DATA = 0x70000000,

	CIF_UNKNOWN_FORMAT = 0x80000000
};

enum cif_isp10_pix_fmt_quantization {
	RKISP1_QUANTIZATION_DEFAULT = 0,
	RKISP1_QUANTIZATION_FULL_RANGE = 1,
	RKISP1_QUANTIZATION_LIM_RANGE = 2
};

struct cif_isp10_frm_fmt {
	u32 width;
	u32 height;
	u32 stride;
	u32 std_id;
	enum cif_isp10_pix_fmt pix_fmt;
	enum cif_isp10_pix_fmt_quantization quantization;
	struct v4l2_rect defrect;
};

struct cif_isp10_fmt {
	char *name;
	u32 fourcc;
	u32 mbus_code;
	u32 cif_fmt;
	int flags;
	int depth;
	unsigned char rotation;
	unsigned char overlay;
};

enum cif_isp10_state {
	/* path not yet opened: */
	RKISP1_STATE_DISABLED = 0,
	/* path opened but not yet configured: */
	RKISP1_STATE_INACTIVE = 1,
	/* path opened and configured, ready for streaming: */
	RKISP1_STATE_READY = 2,
	/* path is streaming: */
	RKISP1_STATE_STREAMING = 3
};

static inline
    struct cif_isp10_vdev_node *vdev_to_node(struct video_device *vdev)
{
	return container_of(vdev, struct cif_isp10_vdev_node, vdev);
}

static inline struct cif_isp10_vdev_node *queue_to_node(struct vb2_queue *q)
{
	return container_of(q, struct cif_isp10_vdev_node, buf_queue);
}

#endif /* _RKISP1_COMMON_H */
