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

#define DRIVER_NAME "rkisp1"
#define ISP_VDEV_NAME DRIVER_NAME  "_ispdev"
#define SP_VDEV_NAME DRIVER_NAME   "_selfpath"
#define MP_VDEV_NAME DRIVER_NAME   "_mainpath"
#define DMA_VDEV_NAME DRIVER_NAME  "_dmapath"

/*
 * as linux/media-bus-format.h said, these value can't be changed,
 * so it's safe to define following macros.
 */
#define CIFISP_BUSCODE_FMT_IS_YUV(code) \
	(code >= MEDIA_BUS_FMT_Y8_1X8 && code < MEDIA_BUS_FMT_SBGGR8_1X8)

#define CIFISP_BUSCODE_FMT_IS_RAW(code) \
	(code >= MEDIA_BUS_FMT_SBGGR8_1X8 && code < MEDIA_BUS_FMT_JPEG_1X8)


#define RKISP1_V4L2_SP_DEV_MAJOR 0
#define RKISP1_V4L2_ISP_DEV_MAJOR 1
#define RKISP1_V4L2_MP_DEV_MAJOR 2

#define GRP_ID_SENSOR			(1 << 0)
#define GRP_ID_MIPIPHY			(1 << 1)
#define GRP_ID_ISP			(1 << 2)
#define GRP_ID_ISP_MP			(1 << 3)
#define GRP_ID_ISP_SP			(1 << 4)

#define RKISP1_DEFAULT_WIDTH 800
#define RKISP1_DEFAULT_HEIGHT 600

#define RKISP1_STREAM_SP	1 << 0
#define RKISP1_STREAM_MP	1 << 1
#define RKISP1_STREAM_ALL	(RKISP1_STREAM_SP | RKISP1_STREAM_MP)

enum isp_subdev_index {
	IDX_SENSOR,
	IDX_MIPIPHY,
	IDX_ISP,
	IDX_MAX,
};

enum cif_isp10_sd_type {
	RKISP1_SD_SENSOR,
	RKISP1_SD_PHY_CSI,
	RKISP1_SD_VCM,
	RKISP1_SD_FLASH,
	RKISP1_SD_MAX,
};

struct rkisp1_pipeline;

typedef int (*rkisp1_pipeline_open) (struct rkisp1_pipeline *p,
					struct media_entity *me, bool prepare);

typedef int (*rkisp1_pipeline_close) (struct rkisp1_pipeline *p);

typedef int (*rkisp1_pipeline_set_stream) (struct rkisp1_pipeline *p,
					      bool on);

/*
 * struct rkisp1_pipeline - An ISP hardware pipeline
 * @entities: Bitmask of entities in the pipeline (indexed by entity ID)
 */
struct rkisp1_pipeline {
	struct media_pipeline pipe;
	struct v4l2_subdev *subdevs[IDX_MAX];
	rkisp1_pipeline_open open;
	rkisp1_pipeline_close close;
	rkisp1_pipeline_set_stream set_stream;
};

/* One structure per video node */
struct rkisp1_vdev_node {
	struct vb2_queue buf_queue;
	struct mutex vlock;
	struct video_device vdev;
	struct media_pad pad;
	struct rkisp1_pipeline pipe;
};

enum cif_fmt_pix_type {
	CIF_FMT_PIX_TYPE_YUV,
	CIF_FMT_PIX_TYPE_RGB,
	CIF_FMT_PIX_TYPE_BAYER,
	CIF_FMT_PIX_TYPE_JPEG,
	CIF_FMT_PIX_TYPE_MAX
};

enum cif_fmt_raw_pat_type {
	CIF_FMT_RAW_PAT_TYPE_BGGR,
	CIF_FMT_RAW_PAT_TYPE_GBRG,
	CIF_FMT_RAW_PAT_TYPE_GRBG,
	CIF_FMT_RAW_PAT_TYPE_RGGB,
	CIF_FMT_RAW_PAT_TYPE_MAX,
};

/*
  * @fourcc: pixel format
  * @mbus_code: pixel format over bus
  * @colorspace: 
  * @fmt_type: helper filed for pixel format
  * @bpp: bits per pixel
  * @xsubs: horizon color samples in a 4*4 matrix, for yuv
  * @ysubs: vertical color samples in a 4*4 matrix, for yuv
  * @bayer_pat: 
  * @cplanes: number of colour planes
  * @mplanes: number of stored memory planes
  * @uv_swap: if cb cr swaped, for yuv
  * @yc_swap: if cb/cr comes before y, for yuv
  */
struct rkisp1_fmt {
	u32 fourcc;
	u32 mbus_code;
	u8 colorspace;
	u8 fmt_type;
	u8 bpp;
	u8 xsubs;
	u8 ysubs;
	u8 bayer_pat;
	u8 cplanes;
	u8 mplanes;
	u8 uv_swap;
	u8 yc_swap;
};

/* help macros */
#define CIF_PIX_FMT_BAYER_PAT_IS_BGGR(pix_fmt) \
	(pix_fmt->bayer_pat == CIF_FMT_RAW_PAT_TYPE_BGGR)
#define CIF_PIX_FMT_BAYER_PAT_IS_GBRG(pix_fmt) \
	(pix_fmt->bayer_pat == CIF_FMT_RAW_PAT_TYPE_GBRG)
#define CIF_PIX_FMT_BAYER_PAT_IS_GRBG(pix_fmt) \
	(pix_fmt->bayer_pat == CIF_FMT_RAW_PAT_TYPE_GRBG)
#define RKFMT_BAYER_PAT_IS_RGGB(pix_fmt) \
	(pix_fmt->bayer_pat == CIF_FMT_RAW_PAT_TYPE_RGGB)
#define RKFMT_IS_YUV(pix_fmt) (pix_fmt->fmt_type == CIF_FMT_PIX_TYPE_YUV)
#define RKFMT_IS_RGB(pix_fmt) (pix_fmt->fmt_type == CIF_FMT_PIX_TYPE_RGB)
#define RKFMT_IS_RAW_BAYER(pix_fmt) \
	(pix_fmt->fmt_type == CIF_FMT_PIX_TYPE_BAYER)

struct cif_frm_fmt {
	const struct rkisp1_fmt *frm_fmt;
	u32 width;
	u32 height;
	enum v4l2_quantization quantization;
};

enum rkisp1_state {
	/* path not yet opened: */
	RKISP1_STATE_DISABLED,
	/* path opened but not yet configured: */
	RKISP1_STATE_INACTIVE,
	/* path opened and configured, ready for streaming: */
	RKISP1_STATE_READY,
	/* path is streaming: */
	RKISP1_STATE_STREAMING
};

struct rkisp1_buffer {
	struct vb2_v4l2_buffer vb;
	struct list_head queue;
};

struct rkisp1_win {
	int w;
	int h;
};

static inline
struct rkisp1_vdev_node *vdev_to_node(struct video_device *vdev)
{
	return container_of(vdev, struct rkisp1_vdev_node, vdev);
}

static inline struct rkisp1_vdev_node *queue_to_node(struct vb2_queue *q)
{
	return container_of(q, struct rkisp1_vdev_node, buf_queue);
}

static inline struct rkisp1_buffer *to_rkisp1_buffer(struct vb2_v4l2_buffer *vb)
{
	return container_of(vb, struct rkisp1_buffer, vb);
}

static inline struct vb2_queue *to_vb2_queue(struct file *file)
{
	struct rkisp1_vdev_node *vnode = video_drvdata(file);

	return &vnode->buf_queue;
}

#endif /* _RKISP1_COMMON_H */
