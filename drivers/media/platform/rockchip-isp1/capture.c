/*
 * Rockchip driver for CIF ISP 1.0
 *
 * Copyright (C) 2017 Fuzhou Rockchip Electronics Co., Ltd.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include <linux/delay.h>
#include <media/v4l2-common.h>
#include <media/v4l2-event.h>
#include <media/v4l2-fh.h>
#include <media/v4l2-ioctl.h>
#include <media/v4l2-subdev.h>
#include <media/videobuf2-dma-contig.h>
#include "capture.h"
#include "regs.h"
#include "rkisp1.h"

#define RKISP1_INVALID_BUFF_ADDR ((u32)~0)
#define CIF_ISP_REQ_BUFS_MIN 2
#define CIF_ISP_REQ_BUFS_MAX 8

#define RKFMT_RAW(_fo, _mb, _bp) \
{ \
	.fourcc = _fo, \
	.mbus_code = _mb, \
	.colorspace = V4L2_COLORSPACE_SRGB, \
	.fmt_type = CIF_FMT_PIX_TYPE_BAYER, \
	.bpp = _bp, \
	.mplanes = 1, \
}

#define RKFMT_RGB(_fo, _bp) \
{ \
	.fourcc = _fo, \
	.colorspace = V4L2_COLORSPACE_SRGB, \
	.fmt_type = CIF_FMT_PIX_TYPE_RGB, \
	.bpp = _bp, \
	.mplanes = 1, \
}

#define RKFMT_YUV(_fo, _mb, _bp, _xsubs, _ysubs, _cp, _mp, _uv) \
{ \
	.fourcc = _fo, \
	.mbus_code = _mb, \
	.colorspace = V4L2_COLORSPACE_JPEG, \
	.fmt_type = CIF_FMT_PIX_TYPE_YUV, \
	.bpp = _bp, \
	.xsubs = _xsubs, \
	.ysubs = _ysubs, \
	.cplanes = _cp, \
	.mplanes = _mp, \
	.uv_swap = _uv, \
}

/*
 * mp sink source: isp
 * sp sink source : isp, no dma now
 * mp sink pad fmts: yuv 422, raw
 * sp sink pad fmts: yuv422( source isp), yuv420......
 * mp source fmts: yuv, raw, no jpeg now
 * sp source fmts: yuv, rgb?
 *
 */

#define STREAM_PAD_SINK 0
#define STREAM_PAD_SOURCE 1

#define STREAM_MAX_MP_RSZ_OUTPUT_WIDTH (4416)
#define STREAM_MAX_MP_RSZ_OUTPUT_HEIGHT (3312)
#define STREAM_MAX_SP_RSZ_OUTPUT_WIDTH (1920)
#define STREAM_MAX_SP_RSZ_OUTPUT_HEIGHT (1080)
#define STREAM_MIN_RSZ_OUTPUT_WIDTH (32)
#define STREAM_MIN_RSZ_OUTPUT_HEIGHT (16)

#define STREAM_MAX_MP_SP_INPUT_WIDTH STREAM_MAX_MP_RSZ_OUTPUT_WIDTH
#define STREAM_MAX_MP_SP_INPUT_HEIGHT STREAM_MAX_MP_RSZ_OUTPUT_HEIGHT
#define STREAM_MIN_MP_SP_INPUT_WIDTH (32)
#define STREAM_MIN_MP_SP_INPUT_HEIGHT (32)

#ifndef DIV_TRUNCATE
#define DIV_TRUNCATE(x, y) ((x) / (y))
#endif

/*
 * crop only accept yuv422 format
 * resizer can accept yuv444,yuv422,yuv420 format, can output yuv422, yuv420,
 * yuv444 format
 * sp resizer has tow data source: DMA-reader or crop
 * mp resizer has only one data source:  crop
 * if format is unsupported by path, crop and resizer should be bypassed
 * (disabled)
 */

#define CIF_PATH_MAIN    0
#define CIF_PATH_SELF    1
#define CIF_PATH_NUM     2
#define CIF_PATH_IN      0
#define CIF_PATH_OUT     1
#define CIF_PATH_PAD_NUM 2
#define CIF_FMT_NUM_MAX  25


static const struct rkisp1_fmt rkisp1_output_formats[] = {
	/* yuv422 */
	RKFMT_YUV(V4L2_PIX_FMT_YUYV, 	MEDIA_BUS_FMT_YUYV8_2X8, 	16, 2, 4, 1, 1, 0),
	RKFMT_YUV(V4L2_PIX_FMT_YVYU, 	MEDIA_BUS_FMT_YVYU8_2X8, 	16, 2, 4, 1, 1, 1),
	RKFMT_YUV(V4L2_PIX_FMT_UYVY, 	MEDIA_BUS_FMT_UYVY8_2X8, 	16, 2, 4, 1, 1, 0),
	RKFMT_YUV(V4L2_PIX_FMT_VYUY, 	MEDIA_BUS_FMT_VYUY8_2X8, 	16, 2, 4, 1, 1, 1),
	RKFMT_YUV(V4L2_PIX_FMT_YUV422P, MEDIA_BUS_FMT_YUYV8_2X8, 	16, 2, 4, 3, 1, 0),
	RKFMT_YUV(V4L2_PIX_FMT_NV16, 	MEDIA_BUS_FMT_YUYV8_2X8, 	16, 2, 4, 2, 1, 0),
	RKFMT_YUV(V4L2_PIX_FMT_NV61, 	MEDIA_BUS_FMT_YVYU8_2X8, 	16, 2, 4, 2, 1, 1),
	RKFMT_YUV(V4L2_PIX_FMT_YVU422M, MEDIA_BUS_FMT_YUYV8_2X8, 	16, 2, 4, 3, 3, 1),
	/* yuv420 */
	RKFMT_YUV(V4L2_PIX_FMT_NV21, 	MEDIA_BUS_FMT_YUYV8_1_5X8, 	12, 2, 2, 2, 1, 1),
	RKFMT_YUV(V4L2_PIX_FMT_NV12, 	MEDIA_BUS_FMT_YVYU8_1_5X8, 	12, 2, 2, 2, 1, 0),
	RKFMT_YUV(V4L2_PIX_FMT_NV21M, 	MEDIA_BUS_FMT_YUYV8_1_5X8, 	12, 2, 2, 2, 2, 1),
	RKFMT_YUV(V4L2_PIX_FMT_NV12M, 	MEDIA_BUS_FMT_YVYU8_1_5X8, 	12, 2, 2, 2, 2, 0),
	RKFMT_YUV(V4L2_PIX_FMT_YVU420, 	MEDIA_BUS_FMT_YVYU8_1_5X8, 	12, 2, 2, 3, 1, 1),
	/* yuv444 */
	RKFMT_YUV(V4L2_PIX_FMT_YUV444M, MEDIA_BUS_FMT_YUV8_1X24,	24, 4, 4, 3, 3, 0),
	/* yuv400 */
	RKFMT_YUV(V4L2_PIX_FMT_GREY, 	MEDIA_BUS_FMT_Y8_1X8, 		8, 	0, 0, 1, 1, 0),
	/* raw */
	RKFMT_RAW(V4L2_PIX_FMT_SRGGB8, 	MEDIA_BUS_FMT_SRGGB8_1X8, 	8),
	RKFMT_RAW(V4L2_PIX_FMT_SGRBG8, 	MEDIA_BUS_FMT_SGRBG8_1X8, 	8),
	RKFMT_RAW(V4L2_PIX_FMT_SGBRG8, 	MEDIA_BUS_FMT_SGBRG8_1X8, 	8),
	RKFMT_RAW(V4L2_PIX_FMT_SBGGR8, 	MEDIA_BUS_FMT_SBGGR8_1X8, 	8),
	RKFMT_RAW(V4L2_PIX_FMT_SRGGB8, 	MEDIA_BUS_FMT_SRGGB10_1X10, 10),
	RKFMT_RAW(V4L2_PIX_FMT_SGRBG8, 	MEDIA_BUS_FMT_SGRBG10_1X10, 10),
	RKFMT_RAW(V4L2_PIX_FMT_SGBRG8, 	MEDIA_BUS_FMT_SGBRG10_1X10, 10),
	RKFMT_RAW(V4L2_PIX_FMT_SBGGR8, 	MEDIA_BUS_FMT_SBGGR10_1X10, 10),
	RKFMT_RAW(V4L2_PIX_FMT_SRGGB8, 	MEDIA_BUS_FMT_SRGGB12_1X12, 12),
	RKFMT_RAW(V4L2_PIX_FMT_SGRBG8, 	MEDIA_BUS_FMT_SGRBG12_1X12, 12),
	RKFMT_RAW(V4L2_PIX_FMT_SGBRG8, 	MEDIA_BUS_FMT_SGBRG12_1X12, 12),
	RKFMT_RAW(V4L2_PIX_FMT_SBGGR8, 	MEDIA_BUS_FMT_SBGGR12_1X12, 12),
	/* rgb */
	RKFMT_RGB(V4L2_PIX_FMT_RGB24, 	24),
	RKFMT_RGB(V4L2_PIX_FMT_RGB565, 	16),
};


static const struct rkisp1_fmt mp_out_fmts[] = {
	/* yuv422 */
	RKFMT_YUV(V4L2_PIX_FMT_YUYV, 	MEDIA_BUS_FMT_YUYV8_2X8, 	16, 2, 4, 1, 1, 0),
	RKFMT_YUV(V4L2_PIX_FMT_YVYU, 	MEDIA_BUS_FMT_YVYU8_2X8, 	16, 2, 4, 1, 1, 1),
	RKFMT_YUV(V4L2_PIX_FMT_UYVY, 	MEDIA_BUS_FMT_UYVY8_2X8, 	16, 2, 4, 1, 1, 0),
	RKFMT_YUV(V4L2_PIX_FMT_VYUY, 	MEDIA_BUS_FMT_VYUY8_2X8, 	16, 2, 4, 1, 1, 1),
	RKFMT_YUV(V4L2_PIX_FMT_YUV422P, MEDIA_BUS_FMT_YUYV8_2X8, 	16, 2, 4, 3, 1, 0),
	RKFMT_YUV(V4L2_PIX_FMT_NV16, 	MEDIA_BUS_FMT_YUYV8_2X8, 	16, 2, 4, 2, 1, 0),
	RKFMT_YUV(V4L2_PIX_FMT_NV61, 	MEDIA_BUS_FMT_YVYU8_2X8, 	16, 2, 4, 2, 1, 1),
	RKFMT_YUV(V4L2_PIX_FMT_YVU422M, MEDIA_BUS_FMT_YUYV8_2X8, 	16, 2, 4, 3, 3, 1),
	/* yuv420 */
	RKFMT_YUV(V4L2_PIX_FMT_NV21, 	MEDIA_BUS_FMT_YUYV8_1_5X8, 	12, 2, 2, 2, 1, 1),
	RKFMT_YUV(V4L2_PIX_FMT_NV12, 	MEDIA_BUS_FMT_YVYU8_1_5X8, 	12, 2, 2, 2, 1, 0),
	RKFMT_YUV(V4L2_PIX_FMT_NV21M, 	MEDIA_BUS_FMT_YUYV8_1_5X8, 	12, 2, 2, 2, 2, 1),
	RKFMT_YUV(V4L2_PIX_FMT_NV12M, 	MEDIA_BUS_FMT_YVYU8_1_5X8, 	12, 2, 2, 2, 2, 0),
	RKFMT_YUV(V4L2_PIX_FMT_YVU420, 	MEDIA_BUS_FMT_YVYU8_1_5X8, 	12, 2, 2, 3, 1, 1),
	/* yuv444 */
	RKFMT_YUV(V4L2_PIX_FMT_YUV444M, MEDIA_BUS_FMT_YUV8_1X24,	24, 4, 4, 3, 3, 0),
	/* yuv400 */
	RKFMT_YUV(V4L2_PIX_FMT_GREY, 	MEDIA_BUS_FMT_Y8_1X8, 		8, 	0, 0, 1, 1, 0),
	/* raw */
	RKFMT_RAW(V4L2_PIX_FMT_SRGGB8, 	MEDIA_BUS_FMT_SRGGB8_1X8, 	8),
	RKFMT_RAW(V4L2_PIX_FMT_SGRBG8, 	MEDIA_BUS_FMT_SGRBG8_1X8, 	8),
	RKFMT_RAW(V4L2_PIX_FMT_SGBRG8, 	MEDIA_BUS_FMT_SGBRG8_1X8, 	8),
	RKFMT_RAW(V4L2_PIX_FMT_SBGGR8, 	MEDIA_BUS_FMT_SBGGR8_1X8, 	8),
	RKFMT_RAW(V4L2_PIX_FMT_SRGGB8, 	MEDIA_BUS_FMT_SRGGB10_1X10, 10),
	RKFMT_RAW(V4L2_PIX_FMT_SGRBG8, 	MEDIA_BUS_FMT_SGRBG10_1X10, 10),
	RKFMT_RAW(V4L2_PIX_FMT_SGBRG8, 	MEDIA_BUS_FMT_SGBRG10_1X10, 10),
	RKFMT_RAW(V4L2_PIX_FMT_SBGGR8, 	MEDIA_BUS_FMT_SBGGR10_1X10, 10),
	RKFMT_RAW(V4L2_PIX_FMT_SRGGB8, 	MEDIA_BUS_FMT_SRGGB12_1X12, 12),
	RKFMT_RAW(V4L2_PIX_FMT_SGRBG8, 	MEDIA_BUS_FMT_SGRBG12_1X12, 12),
	RKFMT_RAW(V4L2_PIX_FMT_SGBRG8, 	MEDIA_BUS_FMT_SGBRG12_1X12, 12),
	RKFMT_RAW(V4L2_PIX_FMT_SBGGR8, 	MEDIA_BUS_FMT_SBGGR12_1X12, 12),
};

static const struct rkisp1_fmt sp_out_fmts[] = {
	/* yuv422 */
	RKFMT_YUV(V4L2_PIX_FMT_YUYV, 	MEDIA_BUS_FMT_YUYV8_2X8, 	16, 2, 4, 1, 1, 0),
	RKFMT_YUV(V4L2_PIX_FMT_YVYU, 	MEDIA_BUS_FMT_YVYU8_2X8, 	16, 2, 4, 1, 1, 1),
	RKFMT_YUV(V4L2_PIX_FMT_UYVY, 	MEDIA_BUS_FMT_UYVY8_2X8, 	16, 2, 4, 1, 1, 0),
	RKFMT_YUV(V4L2_PIX_FMT_VYUY, 	MEDIA_BUS_FMT_VYUY8_2X8, 	16, 2, 4, 1, 1, 1),
	RKFMT_YUV(V4L2_PIX_FMT_YUV422P, MEDIA_BUS_FMT_YUYV8_2X8, 	16, 2, 4, 3, 1, 0),
	RKFMT_YUV(V4L2_PIX_FMT_NV16, 	MEDIA_BUS_FMT_YUYV8_2X8, 	16, 2, 4, 2, 1, 0),
	RKFMT_YUV(V4L2_PIX_FMT_NV61, 	MEDIA_BUS_FMT_YVYU8_2X8, 	16, 2, 4, 2, 1, 1),
	RKFMT_YUV(V4L2_PIX_FMT_YVU422M, MEDIA_BUS_FMT_YUYV8_2X8, 	16, 2, 4, 3, 3, 1),
	/* yuv420 */
	RKFMT_YUV(V4L2_PIX_FMT_NV21, 	MEDIA_BUS_FMT_YUYV8_1_5X8, 	12, 2, 2, 2, 1, 1),
	RKFMT_YUV(V4L2_PIX_FMT_NV12, 	MEDIA_BUS_FMT_YVYU8_1_5X8, 	12, 2, 2, 2, 1, 0),
	RKFMT_YUV(V4L2_PIX_FMT_NV21M, 	MEDIA_BUS_FMT_YUYV8_1_5X8, 	12, 2, 2, 2, 2, 1),
	RKFMT_YUV(V4L2_PIX_FMT_NV12M, 	MEDIA_BUS_FMT_YVYU8_1_5X8, 	12, 2, 2, 2, 2, 0),
	RKFMT_YUV(V4L2_PIX_FMT_YVU420, 	MEDIA_BUS_FMT_YVYU8_1_5X8, 	12, 2, 2, 3, 1, 1),
	/* yuv444 */
	RKFMT_YUV(V4L2_PIX_FMT_YUV444M, MEDIA_BUS_FMT_YUV8_1X24,	24, 4, 4, 3, 3, 0),
	/* yuv400 */
	RKFMT_YUV(V4L2_PIX_FMT_GREY, 	MEDIA_BUS_FMT_Y8_1X8, 		8, 	0, 0, 1, 1, 0),
	/* rgb */
	RKFMT_RGB(V4L2_PIX_FMT_RGB24, 	24),
	RKFMT_RGB(V4L2_PIX_FMT_RGB565, 	16),
};

static const
struct rkisp1_fmt *find_fmt(const struct rkisp1_fmt *fmt_array,
				int array_size, const u32 *pixelfmt, int index)
{
	const struct rkisp1_fmt *fmt, *def_fmt = NULL;
	int i;

	for (i = 0; i < array_size; i++) {
		fmt = &fmt_array[i];
		if (pixelfmt && fmt->fourcc == *pixelfmt)
			return fmt;
		if (index == i)
			def_fmt = fmt;
	}
	return def_fmt;
}

static int cif_mbus_to_cifmt(const struct v4l2_mbus_framefmt *mbus,
			     struct cif_frm_fmt *cifmt)
{
	int i;

	cifmt->width = mbus->width;
	cifmt->height = mbus->height;

	for (i = 0; i < ARRAY_SIZE(rkisp1_output_formats); ++i) {
		/* TODO: should do more checks */
		if (rkisp1_output_formats[i].mbus_code == mbus->code)
			break;
	}

	if (WARN_ON(i == ARRAY_SIZE(rkisp1_output_formats)))
		return 0;

	cifmt->frm_fmt = &rkisp1_output_formats[i];

	return 0;
}

static struct
v4l2_subdev *rkisp1_remote_subdev(struct rkisp1_vdev_node *video, u32 *pad)
{
	struct media_pad *remote;

	remote = media_entity_remote_pad(&video->pad);

	if (remote == NULL ||
	    media_entity_type(remote->entity) != MEDIA_ENT_T_V4L2_SUBDEV)
		return NULL;

	if (pad)
		*pad = remote->index;

	return media_entity_to_v4l2_subdev(remote->entity);
}

static int
__get_format(struct rkisp1_vdev_node *video,
		       struct cif_frm_fmt *cifmt)
{
	struct v4l2_subdev_format fmt;
	struct v4l2_subdev *subdev;
	u32 pad;
	int ret;

	subdev = rkisp1_remote_subdev(video, &pad);
	if (subdev == NULL)
		return -EINVAL;

	fmt.pad = pad;
	fmt.which = V4L2_SUBDEV_FORMAT_ACTIVE;

	ret = v4l2_subdev_call(subdev, pad, get_fmt, NULL, &fmt);

	if (ret < 0)
		return ret;
	return cif_mbus_to_cifmt(&fmt.format, cifmt);
}

static int rkisp1_set_fmt(struct rkisp1_stream *stream,
				struct cif_frm_fmt *strm_fmt)
{
	struct rkisp1_device *dev = stream->ispdev;
	const struct rkisp1_fmt *cif_fmt;

	cif_fmt = find_fmt(stream->out_fmts, stream->fmt_size,
					&strm_fmt->frm_fmt->fourcc, -1);
	strm_fmt->frm_fmt = cif_fmt;

	switch (stream->id) {
	case RKISP1_STREAM_SP:
		/* TBD: more detailed check whether format is a valid format for SP */
		/* TBD: remove the mode stuff */
		if (!RKFMT_IS_YUV(cif_fmt) && !RKFMT_IS_RGB(cif_fmt)) {
			v4l2_warn(&dev->v4l2_dev,
				"format %c%c%c%c %dx%d, not supported on SP, "
				"set to the first supported format\n",
				(strm_fmt->frm_fmt->fourcc & 0xff),
				(strm_fmt->frm_fmt->fourcc >> 8) & 0xff,
				(strm_fmt->frm_fmt->fourcc >> 16) & 0xff,
				(strm_fmt->frm_fmt->fourcc >> 24) & 0xff,
				strm_fmt->width, strm_fmt->height);
			cif_fmt = stream->out_fmts;
		}
		break;
	case RKISP1_STREAM_MP:
		if (RKFMT_IS_RAW_BAYER(cif_fmt)) {
			if ((stream->state == RKISP1_STATE_READY) ||
				(stream->state == RKISP1_STATE_STREAMING))
				v4l2_warn(&dev->v4l2_dev,
					"cannot output RAW data "
					"when SP is active, you "
					"will not be able to "
					"(re-)start streaming\n");
			dev->strm_vdevs.mi_config.raw_enable = true;
		}
	}

	stream->path_cfg.output = *strm_fmt;
	stream->path_cfg.llength = strm_fmt->width;
	stream->updt_cfg = true;
	stream->state = RKISP1_STATE_READY;

	return 0;
}

static void __rkisp1_disable_dcrop(struct rkisp1_stream *stream,
							bool async)
{
	struct rkisp1_device *dev = stream->ispdev;
	void __iomem *base = dev->config.base_addr;
	void __iomem *dc_ctrl_addr = base + CIF_DUAL_CROP_CTRL;
	unsigned int dc_ctrl = readl(dc_ctrl_addr);

	if (stream->id == RKISP1_STREAM_SP)
		dc_ctrl &= ~(CIF_DUAL_CROP_SP_MODE_YUV |
			     CIF_DUAL_CROP_SP_MODE_RAW);
	else
		dc_ctrl &= ~(CIF_DUAL_CROP_MP_MODE_YUV |
			     CIF_DUAL_CROP_MP_MODE_RAW);

	if (async)
		dc_ctrl |= CIF_DUAL_CROP_GEN_CFG_UPD;
	else
		dc_ctrl |= CIF_DUAL_CROP_CFG_UPD;
	writel(readl(dc_ctrl_addr) | dc_ctrl, dc_ctrl_addr);
}

static int rkisp1_config_dcrop(struct rkisp1_stream *stream,
						bool async)
{
	struct rkisp1_device *dev = stream->ispdev;
	void __iomem *base = dev->config.base_addr;
	struct v4l2_rect *dcrop = &stream->dcrop;
	struct cif_frm_fmt input_fmt;
	unsigned int dc_ctrl = readl(base + CIF_DUAL_CROP_CTRL);

	if (__get_format(&stream->vnode, &input_fmt))
		return -EINVAL;

	if (dcrop->width == input_fmt.width &&
	    dcrop->height == input_fmt.height &&
	    dcrop->left == 0 && dcrop->top == 0) {
		__rkisp1_disable_dcrop(stream, async);
		return 0;
	}

	if (stream->id == RKISP1_STREAM_MP) {
		writel(dcrop->left, base + CIF_DUAL_CROP_M_H_OFFS);
		writel(dcrop->top, base+ CIF_DUAL_CROP_M_V_OFFS);
		writel(dcrop->width, base+ CIF_DUAL_CROP_M_H_SIZE);
		writel(dcrop->height, base + CIF_DUAL_CROP_M_V_SIZE);

		dc_ctrl |= CIF_DUAL_CROP_MP_MODE_YUV;
		if (async)
			dc_ctrl |= CIF_DUAL_CROP_GEN_CFG_UPD;
		else
			dc_ctrl |= CIF_DUAL_CROP_CFG_UPD;

		writel(dc_ctrl, base + CIF_DUAL_CROP_CTRL);
	} else if (stream->id == RKISP1_STREAM_SP) {
		writel(dcrop->left, base + CIF_DUAL_CROP_S_H_OFFS);
		writel(dcrop->top, base + CIF_DUAL_CROP_S_V_OFFS);
		writel(dcrop->width, base + CIF_DUAL_CROP_S_H_SIZE);
		writel(dcrop->height, base + CIF_DUAL_CROP_S_V_SIZE);

		dc_ctrl |= CIF_DUAL_CROP_SP_MODE_YUV;
		if (async)
			dc_ctrl |= CIF_DUAL_CROP_GEN_CFG_UPD;
		else
			dc_ctrl |= CIF_DUAL_CROP_CFG_UPD;

		writel(dc_ctrl, base + CIF_DUAL_CROP_CTRL);
	}

	return 0;
}

static void __rkisp1_disable_rsz(struct rkisp1_stream *stream,
							bool async)
{
	struct rkisp1_device *dev = stream->ispdev;
	void __iomem *rsz_ctrl_addr = dev->config.base_addr;

	if (stream->id == RKISP1_STREAM_SP)
		rsz_ctrl_addr += CIF_MRSZ_CTRL;
	else
		rsz_ctrl_addr += CIF_SRSZ_CTRL;

	writel(0, rsz_ctrl_addr);
	if (async){
		writel(readl(rsz_ctrl_addr) | CIF_RSZ_CTRL_CFG_UPD,
			rsz_ctrl_addr);
	}
}

static int rkisp1_config_rsz(struct rkisp1_stream *stream,
							bool async)
{
	struct rkisp1_device *dev = stream->ispdev;
	void __iomem	*base = dev->config.base_addr;
	void __iomem *scale_h_y_addr = base;
	void __iomem *scale_h_cr_addr = base;
	void __iomem *scale_h_cb_addr = base;
	void __iomem *scale_v_y_addr = base;
	void __iomem *scale_v_c_addr = base;
	void __iomem *rsz_ctrl_addr = base;
	struct cif_frm_fmt input_fmt;
	struct cif_frm_fmt output_fmt;
	u32 rsz_ctrl;
	u32 input_width_y;
	u32 output_width_y;
	u32 input_height_y;
	u32 output_height_y;
	u32 input_width_c;
	u32 output_width_c;
	u32 input_height_c;
	u32 output_height_c;
	u32 scale_h_c;
	u32 i;

	if (__get_format(&stream->vnode, &input_fmt))
		return -EINVAL;
	output_fmt = stream->path_cfg.output;

	/* Convert input size to cropped size */
	if (stream->dcrop.width != input_fmt.width ||
	    stream->dcrop.height != input_fmt.height ||
	    stream->dcrop.left != 0 || stream->dcrop.top != 0) {
		input_fmt.width = stream->dcrop.width;
		input_fmt.height = stream->dcrop.height;
	}

	if ((input_fmt.width == output_fmt.width &&
	     input_fmt.height == output_fmt.height) ||
	    !CIFISP_BUSCODE_FMT_IS_YUV(input_fmt.frm_fmt->mbus_code)) {
		__rkisp1_disable_rsz(stream, async);
		return 0;
	}

	if (stream->id == RKISP1_STREAM_MP) {
		rsz_ctrl_addr += CIF_MRSZ_CTRL;
		scale_h_y_addr += CIF_MRSZ_SCALE_HY;
		scale_v_y_addr += CIF_MRSZ_SCALE_VY;
		scale_h_cb_addr += CIF_MRSZ_SCALE_HCB;
		scale_h_cr_addr += CIF_MRSZ_SCALE_HCR;
		scale_v_c_addr += CIF_MRSZ_SCALE_VC;
		/* No phase offset */
		writel(0, base + CIF_MRSZ_PHASE_HY);
		writel(0, base + CIF_MRSZ_PHASE_HC);
		writel(0, base + CIF_MRSZ_PHASE_VY);
		writel(0, base + CIF_MRSZ_PHASE_VC);
		/* Linear interpolation */
		for (i = 0; i < 64; i++) {
			writel(i, base + CIF_MRSZ_SCALE_LUT_ADDR);
			writel(i, base + CIF_MRSZ_SCALE_LUT);
		}
	} else {
		rsz_ctrl_addr += CIF_SRSZ_CTRL;
		scale_h_y_addr += CIF_SRSZ_SCALE_HY;
		scale_v_y_addr += CIF_SRSZ_SCALE_VY;
		scale_h_cb_addr += CIF_SRSZ_SCALE_HCB;
		scale_h_cr_addr += CIF_SRSZ_SCALE_HCR;
		scale_v_c_addr += CIF_SRSZ_SCALE_VC;
		/* No phase offset */
		writel(0, base + CIF_SRSZ_PHASE_HY);
		writel(0, base + CIF_SRSZ_PHASE_HC);
		writel(0, base + CIF_SRSZ_PHASE_VY);
		writel(0, base + CIF_SRSZ_PHASE_VC);
		/* Linear interpolation */
		for (i = 0; i < 64; i++) {
			writel(i,
				  base +
				  CIF_SRSZ_SCALE_LUT_ADDR);
			writel(i,
				  base + CIF_SRSZ_SCALE_LUT);
		}
	}

	/* set RSZ input and output */
	v4l2_info(&dev->v4l2_dev,
		  "stream: %d fmt: %08x %dx%d -> fmt: %08x %dx%d\n",
		  stream->id, input_fmt.frm_fmt->mbus_code,
		  input_fmt.width, input_fmt.height,
		  output_fmt.frm_fmt->mbus_code, output_fmt.width,
		  output_fmt.height);

	/* set input and output sizes for scale calculation */
	input_width_y = input_fmt.width;
	output_width_y = output_fmt.width;
	input_height_y = input_fmt.height;
	output_height_y = output_fmt.height;
	input_width_c = input_width_y;
	output_width_c = output_width_y;
	input_height_c = input_height_y;
	output_height_c = output_height_y;

	if (CIFISP_BUSCODE_FMT_IS_YUV(input_fmt.frm_fmt->mbus_code)) {
		input_width_c = input_width_y * input_fmt.frm_fmt->xsubs / 4;
		input_height_c = input_height_y * input_fmt.frm_fmt->ysubs / 4;
		output_width_c = output_width_y * input_fmt.frm_fmt->xsubs / 4;
		output_height_c = output_height_y * input_fmt.frm_fmt->ysubs / 4;

		v4l2_info(&dev->v4l2_dev, "chroma scaling %dx%d -> %dx%d\n",
			  input_width_c, input_height_c,
			  output_width_c, output_height_c);

		if (((input_width_c == 0) && (output_width_c > 0)) ||
		    ((input_height_c == 0) && (output_height_c > 0))) {
			v4l2_err(&dev->v4l2_dev,
				 "Invalid convert from monochrome to chromatic\n");
			return -EINVAL;
		}
	} else {
		if ((input_width_y != output_width_y) ||
		    (input_height_y != output_height_y)) {
			v4l2_err(&dev->v4l2_dev,
				 "%dx%d -> %dx%d isn't support, "
				 "can only scale YUV input\n", input_width_y,
				 input_height_y, output_width_y,
				 output_height_y);
			return -EINVAL;
		}
	}

	/* calculate and set scale */
	rsz_ctrl = 0;
	if (input_width_y < output_width_y) {
		rsz_ctrl |= CIF_RSZ_CTRL_SCALE_HY_ENABLE |
		    CIF_RSZ_CTRL_SCALE_HY_UP;
		writel(DIV_TRUNCATE((input_width_y - 1)
				       * CIF_RSZ_SCALER_BYPASS,
				       output_width_y - 1), scale_h_y_addr);
	} else if (input_width_y > output_width_y) {
		rsz_ctrl |= CIF_RSZ_CTRL_SCALE_HY_ENABLE;
		writel(DIV_TRUNCATE
			  ((output_width_y - 1) * CIF_RSZ_SCALER_BYPASS,
			   input_width_y - 1) + 1, scale_h_y_addr);
	}
	if (input_width_c < output_width_c) {
		rsz_ctrl |= CIF_RSZ_CTRL_SCALE_HC_ENABLE |
		    CIF_RSZ_CTRL_SCALE_HC_UP;
		scale_h_c = DIV_TRUNCATE((input_width_c - 1)
					 * CIF_RSZ_SCALER_BYPASS,
					 output_width_c - 1);
		writel(scale_h_c, scale_h_cb_addr);
		writel(scale_h_c, scale_h_cr_addr);
	} else if (input_width_c > output_width_c) {
		rsz_ctrl |= CIF_RSZ_CTRL_SCALE_HC_ENABLE;
		scale_h_c = DIV_TRUNCATE((output_width_c - 1)
					 * CIF_RSZ_SCALER_BYPASS,
					 input_width_c - 1) + 1;
		writel(scale_h_c, scale_h_cb_addr);
		writel(scale_h_c, scale_h_cr_addr);
	}

	if (input_height_y < output_height_y) {
		rsz_ctrl |= CIF_RSZ_CTRL_SCALE_VY_ENABLE |
		    CIF_RSZ_CTRL_SCALE_VY_UP;
		writel(DIV_TRUNCATE
			  ((input_height_y - 1) * CIF_RSZ_SCALER_BYPASS,
			   output_height_y - 1), scale_v_y_addr);
	} else if (input_height_y > output_height_y) {
		rsz_ctrl |= CIF_RSZ_CTRL_SCALE_VY_ENABLE;
		writel(DIV_TRUNCATE
			  ((output_height_y - 1) * CIF_RSZ_SCALER_BYPASS,
			   input_height_y - 1) + 1, scale_v_y_addr);
	}

	if (input_height_c < output_height_c) {
		rsz_ctrl |= CIF_RSZ_CTRL_SCALE_VC_ENABLE |
		    CIF_RSZ_CTRL_SCALE_VC_UP;
		writel(DIV_TRUNCATE
			  ((input_height_c - 1) * CIF_RSZ_SCALER_BYPASS,
			   output_height_c - 1), scale_v_c_addr);
	} else if (input_height_c > output_height_c) {
		rsz_ctrl |= CIF_RSZ_CTRL_SCALE_VC_ENABLE;
		writel(DIV_TRUNCATE((output_height_c - 1)
				       * CIF_RSZ_SCALER_BYPASS,
				       input_height_c - 1) + 1, scale_v_c_addr);
	}

	writel(rsz_ctrl, rsz_ctrl_addr);

	if (stream->id == RKISP1_STREAM_MP) {
		if (async){
			int d = CIF_RSZ_CTRL_CFG_UPD;
			void *a = base + CIF_MRSZ_CTRL;
			writel(readl(a) | d, a);
		}

		v4l2_info(&dev->v4l2_dev,
			  "\n  MRSZ_CTRL 0x%08x/0x%08x\n"
			  "  MRSZ_SCALE_HY %d/%d\n"
			  "  MRSZ_SCALE_HCB %d/%d\n"
			  "  MRSZ_SCALE_HCR %d/%d\n"
			  "  MRSZ_SCALE_VY %d/%d\n"
			  "  MRSZ_SCALE_VC %d/%d\n"
			  "  MRSZ_PHASE_HY %d/%d\n"
			  "  MRSZ_PHASE_HC %d/%d\n"
			  "  MRSZ_PHASE_VY %d/%d\n"
			  "  MRSZ_PHASE_VC %d/%d\n",
			  readl(base + CIF_MRSZ_CTRL),
			  readl(base + CIF_MRSZ_CTRL_SHD),
			  readl(base + CIF_MRSZ_SCALE_HY),
			  readl(base + CIF_MRSZ_SCALE_HY_SHD),
			  readl(base + CIF_MRSZ_SCALE_HCB),
			  readl(base + CIF_MRSZ_SCALE_HCB_SHD),
			  readl(base + CIF_MRSZ_SCALE_HCR),
			  readl(base + CIF_MRSZ_SCALE_HCR_SHD),
			  readl(base + CIF_MRSZ_SCALE_VY),
			  readl(base + CIF_MRSZ_SCALE_VY_SHD),
			  readl(base + CIF_MRSZ_SCALE_VC),
			  readl(base + CIF_MRSZ_SCALE_VC_SHD),
			  readl(base + CIF_MRSZ_PHASE_HY),
			  readl(base + CIF_MRSZ_PHASE_HY_SHD),
			  readl(base + CIF_MRSZ_PHASE_HC),
			  readl(base + CIF_MRSZ_PHASE_HC_SHD),
			  readl(base + CIF_MRSZ_PHASE_VY),
			  readl(base + CIF_MRSZ_PHASE_VY_SHD),
			  readl(base + CIF_MRSZ_PHASE_VC),
			  readl(base + CIF_MRSZ_PHASE_VC_SHD));
	} else {
		if (async){
			int d = CIF_RSZ_CTRL_CFG_UPD;
			void *a = base + CIF_SRSZ_CTRL;
			writel(readl(a) | d, a);
		}

		v4l2_info(&dev->v4l2_dev,
			  "\n  SRSZ_CTRL 0x%08x/0x%08x\n"
			  "  SRSZ_SCALE_HY %d/%d\n"
			  "  SRSZ_SCALE_HCB %d/%d\n"
			  "  SRSZ_SCALE_HCR %d/%d\n"
			  "  SRSZ_SCALE_VY %d/%d\n"
			  "  SRSZ_SCALE_VC %d/%d\n"
			  "  SRSZ_PHASE_HY %d/%d\n"
			  "  SRSZ_PHASE_HC %d/%d\n"
			  "  SRSZ_PHASE_VY %d/%d\n"
			  "  SRSZ_PHASE_VC %d/%d\n",
			  readl(base + CIF_SRSZ_CTRL),
			  readl(base + CIF_SRSZ_CTRL_SHD),
			  readl(base + CIF_SRSZ_SCALE_HY),
			  readl(base + CIF_SRSZ_SCALE_HY_SHD),
			  readl(base + CIF_SRSZ_SCALE_HCB),
			  readl(base + CIF_SRSZ_SCALE_HCB_SHD),
			  readl(base + CIF_SRSZ_SCALE_HCR),
			  readl(base + CIF_SRSZ_SCALE_HCR_SHD),
			  readl(base + CIF_SRSZ_SCALE_VY),
			  readl(base + CIF_SRSZ_SCALE_VY_SHD),
			  readl(base + CIF_SRSZ_SCALE_VC),
			  readl(base + CIF_SRSZ_SCALE_VC_SHD),
			  readl(base + CIF_SRSZ_PHASE_HY),
			  readl(base + CIF_SRSZ_PHASE_HY_SHD),
			  readl(base + CIF_SRSZ_PHASE_HC),
			  readl(base + CIF_SRSZ_PHASE_HC_SHD),
			  readl(base + CIF_SRSZ_PHASE_VY),
			  readl(base + CIF_SRSZ_PHASE_VY_SHD),
			  readl(base + CIF_SRSZ_PHASE_VC),
			  readl(base + CIF_SRSZ_PHASE_VC_SHD));
	}

	return 0;
}

static int rkisp1_config_path_chain_mode(struct rkisp1_stream *stream)
{
	struct rkisp1_device *dev = stream->ispdev;
	void __iomem *base = dev->config.base_addr;
	u32 dpcl = readl(base + CIF_VI_DPCL);

	/* chan_mode */
	if (stream->id & RKISP1_STREAM_SP)
		dpcl |= CIF_VI_DPCL_CHAN_MODE_SP;

	if ((stream->id & RKISP1_STREAM_MP) &&
	    !(stream->input_sel == RKISP1_SP_INP_DMA_SP)) {
		dpcl |= CIF_VI_DPCL_CHAN_MODE_MP;
		dpcl |= CIF_VI_DPCL_MP_MUX_MRSZ_MI;
	}

	writel(dpcl, base + CIF_VI_DPCL);

	return 0;
}

static int rkisp1_start_stream_path(struct rkisp1_stream *stream)
{
	struct rkisp1_device *dev = stream->ispdev;
	int ret;

	ret = rkisp1_config_rsz(stream, true);
	if (ret < 0) {
		v4l2_err(&dev->v4l2_dev, "failed with error %d\n", ret);
		return ret;
	}

	ret = rkisp1_config_dcrop(stream, true);
	if (ret < 0) {
		v4l2_err(&dev->v4l2_dev, "failed with error %d\n", ret);
		return ret;
	}

	rkisp1_config_path_chain_mode(stream);

	return 0;
}

static int rkisp1_config_stream_path(struct rkisp1_stream *stream)
{
	struct rkisp1_device *dev = stream->ispdev;
	void __iomem *base = dev->config.base_addr;
	u32 dpcl = readl(base + CIF_VI_DPCL);

	/* chan_mode */
	if (stream->id & RKISP1_STREAM_SP)
		dpcl |= CIF_VI_DPCL_CHAN_MODE_SP;

	if (stream->id & RKISP1_STREAM_MP) {
		dpcl |= CIF_VI_DPCL_CHAN_MODE_MP;
		dpcl |= CIF_VI_DPCL_MP_MUX_MRSZ_MI;
	}
	writel(dpcl, base + CIF_VI_DPCL);

	return 0;
}

static int rkisp1_config_mi_mp(struct rkisp1_stream *stream)
{
	struct rkisp1_device *dev = stream->ispdev;
	void __iomem *base = dev->config.base_addr;
	struct cif_frm_fmt *out_frm_fmt = &stream->path_cfg.output;
	const struct rkisp1_fmt *cif_fmt = out_frm_fmt->frm_fmt;
	u32 llength = stream->path_cfg.llength;
	u32 width = out_frm_fmt->width;
	u32 height = out_frm_fmt->height;
	u32 writeformat = CIF_MI_CTRL_MP_WRITE_FMT_YUV_PLA_OR_RAW8;
	u32 swap_cb_cr = 0;
	u32 bpp = cif_fmt->bpp;
	u32 size = llength * height * bpp / 8;
	u32 mi_ctrl, val;
	void *addr;

	v4l2_info(&dev->v4l2_dev,
		  "%c%c%c%c %dx%d, llength = %d\n",
		  (cif_fmt->fourcc & 0xff),
		  (cif_fmt->fourcc >> 8) & 0xff,
		  (cif_fmt->fourcc >> 16) & 0xff,
		  (cif_fmt->fourcc >> 24) & 0xff, width, height, llength);

	stream->path_cfg.y_size = size;
	stream->path_cfg.cb_size = 0;
	stream->path_cfg.cr_size = 0;
	if (RKFMT_IS_YUV(cif_fmt)) {
		u32 num_cplanes = cif_fmt->cplanes;

		if (num_cplanes == 1) {
			writeformat = CIF_MI_CTRL_MP_WRITE_FMT_YUV_INT_OR_RAW12;
		} else {
			stream->path_cfg.y_size =
			    (stream->path_cfg.y_size * 4) /
			    (4 + (cif_fmt->xsubs * cif_fmt->ysubs / 2));

			stream->path_cfg.cb_size =
			    size - stream->path_cfg.y_size;

			if (num_cplanes == 2) {
				writeformat = CIF_MI_CTRL_MP_WRITE_FMT_YUV_SPLA;
				if (cif_fmt->uv_swap)
					swap_cb_cr =
					    CIF_MI_XTD_FMT_CTRL_MP_CB_CR_SWAP;
			} else if (num_cplanes == 3) {
				writeformat =
				CIF_MI_CTRL_MP_WRITE_FMT_YUV_PLA_OR_RAW8;
				stream->path_cfg.cb_size /= 2;
			}
			/* for U<->V swapping: */
			stream->path_cfg.cr_size =
			    stream->path_cfg.cb_size;
		}

	} else if (RKFMT_IS_RAW_BAYER(cif_fmt)) {
		if (cif_fmt->bpp > 8) {
			writeformat = CIF_MI_CTRL_MP_WRITE_FMT_YUV_INT_OR_RAW12;
			stream->path_cfg.y_size = width *
			    height * 2;
		} else {
			writeformat = CIF_MI_CTRL_MP_WRITE_FMT_YUV_PLA_OR_RAW8;
			stream->path_cfg.y_size = width *
			    height;
		}
		stream->path_cfg.cb_size = 0;
		stream->path_cfg.cr_size = 0;
	}

	val = stream->path_cfg.y_size;
	addr = base + CIF_MI_MP_Y_SIZE_INIT;
	writel(val, addr);
	val = stream->path_cfg.cb_size;
	addr = base + CIF_MI_MP_CB_SIZE_INIT;
	writel(val, addr);
	val = stream->path_cfg.cr_size;
	addr = base + CIF_MI_MP_CR_SIZE_INIT;
	writel(val, addr);
	addr = base + CIF_MI_IMSC;
	val = CIF_MI_MP_FRAME | readl(addr);
	writel(val, addr);

	if (swap_cb_cr) {
		val = swap_cb_cr;
		addr = base + CIF_MI_XTD_FORMAT_CTRL;
		writel(readl(addr) | val, addr);
	}

	mi_ctrl = readl(base + CIF_MI_CTRL) | writeformat |
	    CIF_MI_CTRL_BURST_LEN_LUM_64 |
	    CIF_MI_CTRL_BURST_LEN_CHROM_64 |
	    CIF_MI_CTRL_INIT_BASE_EN |
	    CIF_MI_CTRL_INIT_OFFSET_EN | CIF_MI_MP_AUTOUPDATE_ENABLE;

	writel(mi_ctrl, base + CIF_MI_CTRL);

	v4l2_info(&dev->v4l2_dev,
		  "\n  MI_CTRL 0x%08x\n"
		  "  MI_STATUS 0x%08x\n"
		  "  MI_MP_Y_SIZE %d\n"
		  "  MI_MP_CB_SIZE %d\n"
		  "  MI_MP_CR_SIZE %d\n",
		  readl(base + CIF_MI_CTRL),
		  readl(base + CIF_MI_STATUS),
		  readl(base + CIF_MI_MP_Y_SIZE_INIT),
		  readl(base + CIF_MI_MP_CB_SIZE_INIT),
		  readl(base + CIF_MI_MP_CR_SIZE_INIT));

	return 0;
}

static int rkisp1_config_mi_sp(struct rkisp1_stream *stream)
{
	struct rkisp1_device *dev = stream->ispdev;
	void __iomem *base = dev->config.base_addr;
	struct cif_frm_fmt *out_frm_fmt = &stream->path_cfg.output;
	const struct rkisp1_fmt *out_cif_fmt = out_frm_fmt->frm_fmt;
	struct cif_frm_fmt in_frm_fmt;
	const struct rkisp1_fmt *in_cif_fmt;
	u32 llength = stream->path_cfg.llength;
	u32 width = out_frm_fmt->width;
	u32 height = out_frm_fmt->height;
	u32 writeformat = CIF_MI_CTRL_MP_WRITE_FMT_YUV_PLA_OR_RAW8;
	u32 swap_cb_cr = 0;
	u32 bpp = out_cif_fmt->bpp;
	u32 size = llength * height * bpp / 8;
	u32 input_format = 0;
	u32 output_format;
	u32 mi_ctrl, val;
	void *addr;

	v4l2_info(&dev->v4l2_dev,
		  "%c%c%c%c %dx%d, llength = %d\n",
		  (out_cif_fmt->fourcc & 0xff),
		  (out_cif_fmt->fourcc >> 8) & 0xff,
		  (out_cif_fmt->fourcc >> 16) & 0xff,
		  (out_cif_fmt->fourcc >> 24) & 0xff, width, height, llength);

	if (__get_format(&stream->vnode, &in_frm_fmt))
		return -EINVAL;
	in_cif_fmt = in_frm_fmt.frm_fmt;
	if (!RKFMT_IS_YUV(in_cif_fmt)) {
		v4l2_err(&dev->v4l2_dev,
			 "unsupported format %c%c%c%c "
			 "(must be YUV)\n",
			 (out_cif_fmt->fourcc & 0xff),
			 (out_cif_fmt->fourcc >> 8) & 0xff,
			 (out_cif_fmt->fourcc >> 16) & 0xff,
			 (out_cif_fmt->fourcc >> 24) & 0xff);
		return -EINVAL;
	}

	stream->path_cfg.y_size = size;
	stream->path_cfg.cb_size = 0;
	stream->path_cfg.cr_size = 0;
	if (RKFMT_IS_YUV(out_cif_fmt)) {
		u32 num_cplanes = out_cif_fmt->cplanes;

		if (num_cplanes == 1) {
			writeformat = CIF_MI_CTRL_MP_WRITE_FMT_YUV_INT_OR_RAW12;
		} else {
			stream->path_cfg.y_size =
			    (stream->path_cfg.y_size * 4) /
			    (4 + out_cif_fmt->xsubs * out_cif_fmt->ysubs / 2);
			stream->path_cfg.cb_size =
			    size - stream->path_cfg.y_size;
			if (num_cplanes == 2) {
				writeformat = CIF_MI_CTRL_MP_WRITE_FMT_YUV_SPLA;
			} else if (num_cplanes == 3) {
				writeformat =
				CIF_MI_CTRL_MP_WRITE_FMT_YUV_PLA_OR_RAW8;
				stream->path_cfg.cb_size /= 2;
				if (out_cif_fmt->uv_swap)
					swap_cb_cr =
					    CIF_MI_XTD_FMT_CTRL_SP_CB_CR_SWAP;
			}
			/* for U<->V swapping: */
			stream->path_cfg.cr_size = stream->path_cfg.cb_size;
		}
		if (out_cif_fmt->uv_swap)
			swap_cb_cr = CIF_MI_XTD_FMT_CTRL_SP_CB_CR_SWAP;

		if ((out_cif_fmt->xsubs == 0) && (out_cif_fmt->ysubs == 0))
			output_format = CIF_MI_CTRL_SP_OUTPUT_FMT_YUV400;
		else if ((out_cif_fmt->xsubs == 2) && (out_cif_fmt->ysubs == 2))
			output_format = CIF_MI_CTRL_SP_OUTPUT_FMT_YUV420;
		else if ((out_cif_fmt->xsubs == 2) && (out_cif_fmt->ysubs == 4))
			output_format = CIF_MI_CTRL_SP_OUTPUT_FMT_YUV422;
		else if ((out_cif_fmt->xsubs == 4) && (out_cif_fmt->ysubs == 4))
			output_format = CIF_MI_CTRL_SP_OUTPUT_FMT_YUV444;
		else {
			v4l2_err(&dev->v4l2_dev,
				 "unsupported yuv output format "
				 "%c%c%c%c (must be YUV)\n",
				 (out_cif_fmt->fourcc & 0xff),
				 (out_cif_fmt->fourcc >> 8) & 0xff,
				 (out_cif_fmt->fourcc >> 16) & 0xff,
				 (out_cif_fmt->fourcc >> 24) & 0xff);
			return -EINVAL;
		}
	} else if (RKFMT_IS_RGB(out_cif_fmt)) {
		if (out_cif_fmt->fourcc == V4L2_PIX_FMT_RGB565) {
			output_format = CIF_MI_CTRL_SP_OUTPUT_FMT_RGB565;
		} else if (out_cif_fmt->fourcc == V4L2_PIX_FMT_BGR666) {
			output_format = CIF_MI_CTRL_SP_OUTPUT_FMT_RGB666;
		} else if (out_cif_fmt->fourcc == V4L2_PIX_FMT_RGB24) {
			output_format = CIF_MI_CTRL_SP_OUTPUT_FMT_RGB888;
		} else {
			v4l2_err(&dev->v4l2_dev,
				 "unsupported RGB output format "
				 "%c%c%c%c\n",
				 (out_cif_fmt->fourcc & 0xff),
				 (out_cif_fmt->fourcc >> 8) & 0xff,
				 (out_cif_fmt->fourcc >> 16) & 0xff,
				 (out_cif_fmt->fourcc >> 24) & 0xff);
			return -EINVAL;
		}
	} else {
		v4l2_err(&dev->v4l2_dev,
			 "unsupported yuv output format "
			 "%c%c%c%c\n",
			 (out_cif_fmt->fourcc & 0xff),
			 (out_cif_fmt->fourcc >> 8) & 0xff,
			 (out_cif_fmt->fourcc >> 16) & 0xff,
			 (out_cif_fmt->fourcc >> 24) & 0xff);
		return -EINVAL;
	}

	if ((in_cif_fmt->xsubs == 0) && (in_cif_fmt->ysubs == 0))
		input_format = CIF_MI_CTRL_SP_INPUT_FMT_YUV400;
	else if ((in_cif_fmt->xsubs == 2) && (in_cif_fmt->ysubs == 2))
		input_format = CIF_MI_CTRL_SP_INPUT_FMT_YUV420;
	else if ((in_cif_fmt->xsubs == 2) && (in_cif_fmt->ysubs == 4))
		input_format = CIF_MI_CTRL_SP_INPUT_FMT_YUV422;
	else if ((in_cif_fmt->xsubs == 4) && (in_cif_fmt->ysubs == 4))
		input_format = CIF_MI_CTRL_SP_INPUT_FMT_YUV444;
	else {
		v4l2_err(&dev->v4l2_dev,
			 "unsupported yuv input format "
			 "%c%c%c%c\n",
			 (out_cif_fmt->fourcc & 0xff),
			 (out_cif_fmt->fourcc >> 8) & 0xff,
			 (out_cif_fmt->fourcc >> 16) & 0xff,
			 (out_cif_fmt->fourcc >> 24) & 0xff);
		return -EINVAL;
	}

	val = stream->path_cfg.y_size;
	addr = base + CIF_MI_SP_Y_SIZE_INIT;
	writel(val, addr);
	val = stream->path_cfg.y_size;
	addr = base + CIF_MI_SP_Y_PIC_SIZE;
	writel(val, addr);
	val = stream->path_cfg.cb_size;
	addr = base + CIF_MI_SP_CB_SIZE_INIT;
	writel(val, addr);
	val = stream->path_cfg.cr_size;
	addr = base + CIF_MI_SP_CR_SIZE_INIT;
	writel(val, addr);
	addr = base + CIF_MI_SP_Y_PIC_WIDTH;
	writel(width, addr);
	addr = base + CIF_MI_SP_Y_PIC_HEIGHT;
	writel(height, addr);
	addr = base + CIF_MI_SP_Y_LLENGTH;
	writel(llength, addr);
	addr = base + CIF_MI_IMSC;
	val = CIF_MI_SP_FRAME | readl(addr);
	writel(val, addr);

	if (swap_cb_cr) {
		val = swap_cb_cr;
		addr = base + CIF_MI_XTD_FORMAT_CTRL;
		writel(readl(addr) | val, addr);
	}

	mi_ctrl = readl(base + CIF_MI_CTRL) | writeformat |
	    input_format |
	    output_format |
	    CIF_MI_CTRL_BURST_LEN_LUM_64 |
	    CIF_MI_CTRL_BURST_LEN_CHROM_64 |
	    CIF_MI_CTRL_INIT_BASE_EN |
	    CIF_MI_CTRL_INIT_OFFSET_EN | CIF_MI_SP_AUTOUPDATE_ENABLE;
	addr = base + CIF_MI_CTRL;
	writel(mi_ctrl, addr);

	v4l2_info(&dev->v4l2_dev,
		  "\n  MI_CTRL 0x%08x\n"
		  "  MI_STATUS 0x%08x\n"
		  "  MI_SP_Y_SIZE %d\n"
		  "  MI_SP_CB_SIZE %d\n"
		  "  MI_SP_CR_SIZE %d\n"
		  "  MI_SP_PIC_WIDTH %d\n"
		  "  MI_SP_PIC_HEIGHT %d\n"
		  "  MI_SP_PIC_LLENGTH %d\n"
		  "  MI_SP_PIC_SIZE %d\n",
		  readl(base + CIF_MI_CTRL),
		  readl(base + CIF_MI_STATUS),
		  readl(base + CIF_MI_SP_Y_SIZE_INIT),
		  readl(base + CIF_MI_SP_CB_SIZE_INIT),
		  readl(base + CIF_MI_SP_CR_SIZE_INIT),
		  readl(base + CIF_MI_SP_Y_PIC_WIDTH),
		  readl(base + CIF_MI_SP_Y_PIC_HEIGHT),
		  readl(base + CIF_MI_SP_Y_LLENGTH),
		  readl(base + CIF_MI_SP_Y_PIC_SIZE));

	return 0;
}

static void rkisp1_stop_mi(struct rkisp1_device *dev,
			      bool stop_mi_sp, bool stop_mi_mp)
{
	void __iomem *base = dev->config.base_addr;
	u32 val;
	void *addr;

	if (stop_mi_sp &&
	    (dev->strm_vdevs.sp_vdev.state != RKISP1_STATE_STREAMING))
		stop_mi_sp = false;
	if (stop_mi_mp &&
	    (dev->strm_vdevs.mp_vdev.state != RKISP1_STATE_STREAMING))
		stop_mi_mp = false;

	if (!stop_mi_sp && !stop_mi_mp)
		return;

	if (stop_mi_sp && stop_mi_mp) {
		val = (u32)~(CIF_MI_SP_FRAME | CIF_MI_MP_FRAME);
		addr = base + CIF_MI_IMSC;
		val = val & readl(addr);
		writel(val, addr);
		val = CIF_MI_SP_FRAME | CIF_MI_MP_FRAME;
		addr = base + CIF_MI_ICR;
		writel(val, addr);
		val = (u32)~CIF_MI_CTRL_SP_ENABLE;
		addr = base + CIF_MI_CTRL;
		val = val & readl(addr);
		writel(val, addr);
		val = (u32)~(CIF_MI_CTRL_MP_ENABLE_IN |
			CIF_MI_CTRL_SP_ENABLE | CIF_MI_CTRL_RAW_ENABLE);
		addr = base + CIF_MI_CTRL;
		val = val & readl(addr);
		writel(val, addr);
		addr = base + CIF_MI_INIT;
		writel(CIF_MI_INIT_SOFT_UPD, addr);
	} else if (stop_mi_sp) {
		writel(CIF_MI_SP_FRAME, base + CIF_MI_ICR);
		val = (u32)~CIF_MI_CTRL_SP_ENABLE;
		addr = base + CIF_MI_CTRL;
		val = val & readl(addr);
		writel(val, addr);
	} else if (stop_mi_mp) {
		writel(CIF_MI_MP_FRAME, base + CIF_MI_ICR);
		val = (u32)~(CIF_MI_CTRL_MP_ENABLE_IN | CIF_MI_CTRL_RAW_ENABLE);
		addr = base + CIF_MI_CTRL;
		val = val & readl(addr);
		writel(val, addr);
	}
}

static int rkisp1_stream_stop(struct rkisp1_stream *stream)
{
	struct v4l2_device *v4l2_dev = &stream->ispdev->v4l2_dev;
	int ret = 0;
	unsigned long flags = 0;

	if (!stream->ispdev->strm_vdevs.mi_config.async_updt) {
		local_irq_save(flags);
		rkisp1_stop_mi(stream->ispdev, true, false);
		local_irq_restore(flags);
	}

	if (stream->state != RKISP1_STATE_STREAMING)
		return 0;

	stream->stop = true;
	ret = wait_event_interruptible_timeout(stream->done,
			stream->state != RKISP1_STATE_STREAMING, 1 * HZ);
	if (ret < 0) {
		v4l2_warn(v4l2_dev,
			  "waiting on event returned with error %d\n", ret);
		return ret;
	}
	stream->stop = false;
	if (stream->path_cfg.busy) {
		v4l2_warn(v4l2_dev,
			  "SP path still active while stopping it\n");
	}

	__rkisp1_disable_dcrop(stream, true);
	__rkisp1_disable_rsz(stream, true);

	return 0;
}

int rkisp1_streamon(struct rkisp1_stream *stream)
{
	struct v4l2_device *v4l2_dev = &stream->ispdev->v4l2_dev;
	struct rkisp1_device *dev = stream->ispdev;
	bool streamon_sp = stream->id & RKISP1_STREAM_SP;
	bool streamon_mp = stream->id & RKISP1_STREAM_MP;
	struct rkisp1_vdev_node *node;
	int ret = 0;

	if (stream->state == RKISP1_STATE_STREAMING)
		return 0;

	if (stream->state != RKISP1_STATE_READY) {
		v4l2_err(v4l2_dev, "can't stream on, path not enabled\n");
		return -EBUSY;
	}

	if (streamon_sp && dev->strm_vdevs.mi_config.raw_enable &&
	    (streamon_mp ||
	     (dev->strm_vdevs.mp_vdev.state == RKISP1_STATE_STREAMING))) {
		v4l2_err(&dev->v4l2_dev,
			 "cannot start streaming on SP path when MP is active "
			 "and set to RAW output\n");
		return -EBUSY;
	}

	if (streamon_mp &&
	    (dev->strm_vdevs.sp_vdev.state == RKISP1_STATE_STREAMING))
		dev->strm_vdevs.mp_vdev.updt_cfg = true;
	if (streamon_sp &&
	    (dev->strm_vdevs.mp_vdev.state == RKISP1_STATE_STREAMING))
		dev->strm_vdevs.sp_vdev.updt_cfg = true;

	if (streamon_sp && dev->strm_vdevs.sp_vdev.updt_cfg &&
	    (dev->strm_vdevs.mp_vdev.state == RKISP1_STATE_STREAMING)) {
		rkisp1_stream_stop(stream);
		/* pipeline stream off */
		node = &dev->strm_vdevs.sp_vdev.vnode;
		ret = (node->pipe.set_stream) (&node->pipe, false);
		if (ret < 0)
			return ret;

		streamon_mp = true;
		dev->strm_vdevs.mp_vdev.updt_cfg = true;
		dev->strm_vdevs.mp_vdev.restart = true;
	}
	if (streamon_mp && dev->strm_vdevs.mp_vdev.updt_cfg &&
	    (dev->strm_vdevs.sp_vdev.state == RKISP1_STATE_STREAMING)) {
		rkisp1_stream_stop(stream);
		/* pipeline stream off */
		node = &dev->strm_vdevs.mp_vdev.vnode;
		ret = (node->pipe.set_stream) (&node->pipe, false);
		if (ret < 0)
			return ret;

		streamon_sp = true;
		dev->strm_vdevs.sp_vdev.updt_cfg = true;
		dev->strm_vdevs.sp_vdev.restart = true;
	}

	return 0;
}

int rkisp1_streamoff(struct rkisp1_stream *stream)
{
	struct rkisp1_device *dev = stream->ispdev;
	bool streamoff_sp = stream->id & RKISP1_STREAM_SP;
	bool streamoff_mp = stream->id & RKISP1_STREAM_MP;
	struct rkisp1_vdev_node *node = &stream->vnode;
	int ret = 0;

	rkisp1_stream_stop(stream);
	ret = (node->pipe.set_stream) (&node->pipe, false);
	if (ret < 0)
		return ret;

	if ((streamoff_sp) &&
	    (dev->strm_vdevs.sp_vdev.state == RKISP1_STATE_READY))
		dev->strm_vdevs.sp_vdev.state = RKISP1_STATE_INACTIVE;
	if (streamoff_mp) {
		dev->strm_vdevs.mi_config.raw_enable = false;
		dev->strm_vdevs.mp_vdev.path_cfg.output.width = 0;
		dev->strm_vdevs.mp_vdev.path_cfg.output.height = 0;
		if (dev->strm_vdevs.mp_vdev.state == RKISP1_STATE_READY)
			dev->strm_vdevs.mp_vdev.state = RKISP1_STATE_INACTIVE;
	}
	if ((dev->strm_vdevs.mp_vdev.state <= RKISP1_STATE_INACTIVE) &&
	    (dev->strm_vdevs.sp_vdev.state <= RKISP1_STATE_INACTIVE)) {
		/*TODO: maybe set in isp_params.c*/
		/*dev->isp_sdev.isp_dev.input_width = 0;
		dev->isp_sdev.isp_dev.input_height = 0;*/
	}

	return 0;
}

static int rkisp1_v4l2_streamon(struct file *file,
				   void *priv, enum v4l2_buf_type buf_type)
{
	struct rkisp1_stream *stream = video_drvdata(file);
	struct v4l2_device *v4l2_dev = &stream->ispdev->v4l2_dev;
	struct rkisp1_vdev_node *node = &stream->vnode;
	struct vb2_queue *queue = &stream->vnode.buf_queue;
	struct rkisp1_device *dev = stream->ispdev;
	struct cif_frm_fmt *video_fmt = &stream->path_cfg.output;
	struct cif_frm_fmt remote_fmt;
	int ret;

	ret = media_entity_pipeline_start(&node->vdev.entity, &node->pipe.pipe);
	if (ret < 0) {
		v4l2_err(&dev->v4l2_dev, "start pipeline failed %d\n", ret);
		return ret;
	}

	ret = __get_format(node, &remote_fmt);
	if (ret < 0)
		return ret;

	if (video_fmt->frm_fmt->fourcc != remote_fmt.frm_fmt->fourcc ||
	    video_fmt->height != remote_fmt.height ||
	    video_fmt->width != remote_fmt.width){
		v4l2_warn(v4l2_dev, "check video format failed\n");
	}

	if (stream->dcrop.width > remote_fmt.width ||
	    stream->dcrop.height > remote_fmt.height ||
	    stream->dcrop.height == 0 || stream->dcrop.width == 0 ){
		v4l2_warn(v4l2_dev, "validate crop values failed\n");
		stream->dcrop.width = remote_fmt.width;
		stream->dcrop.height = remote_fmt.height;
	}

	ret = node->pipe.open(&node->pipe, &node->vdev.entity, true);
	if (ret < 0) {
		v4l2_err(v4l2_dev, "open cif pipeline failed %d\n", ret);
		return ret;
	}

	ret = rkisp1_streamon(stream);
	if (ret < 0) {
		v4l2_err(v4l2_dev, "stream on failed %d\n", ret);
		return ret;
	}

	ret = vb2_streamon(queue, buf_type);
	if (ret < 0) {
		v4l2_err(v4l2_dev, "videobuf_streamon failed\n");
		return ret;
	}

	return 0;
}

static int rkisp1_v4l2_streamoff(struct file *file,
				    void *priv, enum v4l2_buf_type buf_type)
{
	struct rkisp1_stream *stream = video_drvdata(file);
	struct v4l2_device *v4l2_dev = &stream->ispdev->v4l2_dev;
	struct rkisp1_vdev_node *node = &stream->vnode;
	struct vb2_queue *queue = &stream->vnode.buf_queue;
	int ret = 0;

	ret = vb2_streamoff(queue, queue->type);
	if (ret < 0) {
		v4l2_err(v4l2_dev, "videobuf_streamoff failed with error %d\n", ret);
		return ret;
	}

	ret = node->pipe.close(&node->pipe);
	if (ret < 0) {
		v4l2_err(v4l2_dev, "pipeline close failed with error %d\n", ret);
		return ret;
	}

	media_entity_pipeline_stop(&node->vdev.entity);
	return 0;
}

static int fmt_calc_plane_size(const struct rkisp1_fmt *fmt,
				   u32 width, u32 height, int plane_idx,
				   u32 *sizeimage, u32 *bpl)
{
	int mplanes = fmt->mplanes;
	int cplanes = fmt->cplanes;
	u32 image_size = sizeimage ? *sizeimage : 0;
	u32 bytesperline = bpl ? *bpl : 0;

	if (plane_idx >= mplanes)
		return -EINVAL;

	if (mplanes > 1) {
		if (plane_idx == 0) {
			bytesperline = width;
			image_size = width * height;
		} else if (mplanes == 2) {
			bytesperline = (fmt->xsubs / 4 * 2) * width;
			image_size = max(image_size,
					 height * (bytesperline * fmt->ysubs /
						   4));
		} else {
			bytesperline = (fmt->xsubs / 4) * width;
			image_size = max(image_size,
					 height * (bytesperline * fmt->ysubs /
						   4));
		}

	} else {
		if (cplanes > 1)
			bytesperline = width;
		if ((cplanes == 2) &&
		    (bytesperline == 0
		     || (bytesperline * 8) / fmt->bpp < width))
			bytesperline = (width * fmt->bpp) / 8;

		image_size = max(image_size, height * width * fmt->bpp / 8);

	}

	if (bpl)
		*bpl = bytesperline;
	if (sizeimage)
		*sizeimage = image_size;

	return 0;
}

static void fmt_to_v4l2_mplane_fmt(struct cif_frm_fmt *strm_fmt,
				       struct v4l2_pix_format_mplane *pix)
{
	struct v4l2_plane_pix_format *plane_fmt;
	int i;

	pix->colorspace = strm_fmt->frm_fmt->colorspace;
	pix->field = V4L2_FIELD_NONE;
	pix->num_planes = strm_fmt->frm_fmt->mplanes;
	pix->pixelformat = strm_fmt->frm_fmt->fourcc;
	pix->height = strm_fmt->height;
	pix->width = strm_fmt->width;

	for (i = 0; i < pix->num_planes; i++) {
		plane_fmt = &pix->plane_fmt[i];
		fmt_calc_plane_size(strm_fmt->frm_fmt, pix->width,
					pix->height, i, &plane_fmt->sizeimage,
					&plane_fmt->bytesperline);
	}
}

static int rkisp1_try_fmt_vid_cap_mplane(struct file *file, void *fh,
				       struct v4l2_format *f)
{
	struct rkisp1_stream *stream = video_drvdata(file);
	struct cif_frm_fmt strm_fmt;
	const struct rkisp1_fmt *fmt;

	fmt = find_fmt(stream->out_fmts, stream->fmt_size,
				&f->fmt.pix_mp.pixelformat, -1);

	strm_fmt.frm_fmt = fmt;
	/* TODO: do more checks on resolution */
	strm_fmt.width = f->fmt.pix_mp.width;
	strm_fmt.height = f->fmt.pix_mp.height;
	/* TODO: quantization */
	strm_fmt.quantization = 0;
	fmt_to_v4l2_mplane_fmt(&strm_fmt, &f->fmt.pix_mp);

	return 0;
}

static int rkisp1_s_fmt_vid_cap_mplane(struct file *file,
				       void *priv, struct v4l2_format *f)
{
	struct rkisp1_stream *stream = video_drvdata(file);
	struct rkisp1_device *dev = stream->ispdev;
	struct cif_frm_fmt strm_fmt;
	const struct rkisp1_fmt *fmt;
	int ret;

	rkisp1_try_fmt_vid_cap_mplane(file, priv, f);

	fmt = find_fmt(stream->out_fmts, stream->fmt_size,
				&f->fmt.pix_mp.pixelformat, -1);

	strm_fmt.frm_fmt = fmt;
	/* TODO: do more checks on resolution */
	strm_fmt.width = f->fmt.pix_mp.width;
	strm_fmt.height = f->fmt.pix_mp.height;
	/* TODO: quantization */
	strm_fmt.quantization = 0;

	ret = rkisp1_set_fmt(stream, &strm_fmt);
	if (ret < 0) {
		v4l2_err(&dev->v4l2_dev, "failed with error %d\n", ret);
		return ret;
	}

	return 0;
}

static int rkisp1_g_fmt_vid_cap_mplane(struct file *file, void *fh,
				       struct v4l2_format *f)
{
	struct rkisp1_stream *stream = video_drvdata(file);
	struct cif_frm_fmt *strm_fmt = &stream->path_cfg.output;

	fmt_to_v4l2_mplane_fmt(strm_fmt, &f->fmt.pix_mp);
	return 0;
}

static int rkisp1_queue_setup(struct vb2_queue *queue,
					  const void *parg,
					  unsigned int *num_buffers,
					  unsigned int *num_planes,
					  unsigned int sizes[],
					  void *alloc_ctxs[])
{
	struct rkisp1_stream *stream = queue->drv_priv;
	struct rkisp1_device *dev = stream->ispdev;
	u32 id = stream->id;
	int i;
	const struct v4l2_format *pfmt = parg;
	const struct v4l2_pix_format_mplane *pixm = NULL;
	const struct rkisp1_fmt *cif_fmt = NULL;
	u32 imagsize = 0;

	if (pfmt) {
		pixm = &pfmt->fmt.pix_mp;
	if(id == RKISP1_STREAM_SP)
	cif_fmt = find_fmt(sp_out_fmts, ARRAY_SIZE(sp_out_fmts),
					&pixm->pixelformat, -1);
	else
	cif_fmt = find_fmt(mp_out_fmts, ARRAY_SIZE(mp_out_fmts),
					&pixm->pixelformat, -1);
	} else {
		cif_fmt = stream->path_cfg.output.frm_fmt;
	}

	*num_buffers = clamp_t(u32, *num_buffers, CIF_ISP_REQ_BUFS_MIN,
			       CIF_ISP_REQ_BUFS_MAX);
	*num_planes = cif_fmt->mplanes;

	for (i = 0; i < cif_fmt->mplanes; i++) {
		if (pixm) {
			const struct v4l2_plane_pix_format *plane_fmt =
			    &pixm->plane_fmt[i];

			imagsize = plane_fmt->sizeimage;
			fmt_calc_plane_size(cif_fmt, pixm->width,
						pixm->height, i,
						&imagsize, NULL);
		} else {
			struct cif_frm_fmt *strm_fmt = &stream->path_cfg.output;

			fmt_calc_plane_size(cif_fmt, strm_fmt->width,
						strm_fmt->height, i,
						&imagsize, NULL);
		}

		sizes[i] = imagsize;
		alloc_ctxs[0] = dev->alloc_ctx;
	}

	v4l2_info(&dev->v4l2_dev, "%s count %d, size %d\n",
		  v4l2_type_names[queue->type], *num_buffers, sizes[0]);

	return 0;
}

static int rkisp1_g_selection(struct file *file, void *prv,
				       struct v4l2_selection *sel)
{
	struct rkisp1_stream *stream = video_drvdata(file);
	struct cif_frm_fmt input_fmt;
	struct cif_frm_fmt output_fmt;
	struct v4l2_rect *dcrop;

	if (__get_format(&stream->vnode, &input_fmt))
		return -EINVAL;
	output_fmt = stream->path_cfg.output;
	dcrop = &stream->dcrop;

	switch (sel->target) {
	case V4L2_SEL_TGT_CROP_BOUNDS:
		sel->r.width = input_fmt.width;
		sel->r.height = input_fmt.height;
		sel->r.left = 0;
		sel->r.top = 0;
		break;
	case V4L2_SEL_TGT_CROP:
		sel->r.width = dcrop->width;
		sel->r.height = dcrop->height;
		sel->r.left = dcrop->left;
		sel->r.top = dcrop->top;
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static int rkisp1_s_selection(struct file *file, void *prv,
				       struct v4l2_selection *sel)
{
	struct rkisp1_stream *stream = video_drvdata(file);
	struct cif_frm_fmt input_fmt;
	struct cif_frm_fmt output_fmt;
	struct v4l2_rect *dcrop;

	if (sel->target != V4L2_SEL_TGT_CROP ||
	    sel->target != V4L2_SEL_TGT_COMPOSE)
		return -EINVAL;

	if (__get_format(&stream->vnode, &input_fmt))
		return -EINVAL;
	output_fmt = stream->path_cfg.output;
	dcrop = &stream->dcrop;

	/* check  whether input fmt is raw */
	if (stream->id == RKISP1_STREAM_MP &&
	    CIFISP_BUSCODE_FMT_IS_RAW(input_fmt.frm_fmt->mbus_code)) {
		sel->r.left = 0;
		sel->r.top = 0;
		sel->r.width = input_fmt.width;
		sel->r.height = input_fmt.height;
		return 0;
	}

	if (sel->target == V4L2_SEL_TGT_CROP) {
		/* crop */
		sel->r.left =
		    clamp_t(u32, sel->r.left, 0,
			    input_fmt.width - STREAM_MIN_MP_SP_INPUT_WIDTH);
		sel->r.top =
		    clamp_t(u32, sel->r.top, 0,
			    input_fmt.height - STREAM_MIN_MP_SP_INPUT_HEIGHT);
		sel->r.width =
		    clamp_t(u32, sel->r.width,
			    STREAM_MIN_MP_SP_INPUT_WIDTH,
			    input_fmt.width - sel->r.left);
		sel->r.height =
		    clamp_t(u32, sel->r.height,
			    STREAM_MIN_MP_SP_INPUT_HEIGHT,
			    input_fmt.height - sel->r.top);
		/* TODO: should deal with align ? */
		dcrop->left = sel->r.left;
		dcrop->top = sel->r.top;
		dcrop->width = sel->r.width;
		dcrop->height = sel->r.height;

		rkisp1_config_dcrop(stream, false);
		/* should propagate to source ? */
	}

	return 0;
}

static void rkisp1_buf_queue(struct vb2_buffer *vb)
{
	struct vb2_v4l2_buffer *vbuf = to_vb2_v4l2_buffer(vb);
	struct rkisp1_buffer *ispbuf = to_rkisp1_buffer(vbuf);
	struct vb2_queue *queue = vb->vb2_queue;
	struct rkisp1_stream *stream = queue->drv_priv;
	unsigned long lock_flags = 0;

	spin_lock_irqsave(&stream->vbq_lock, lock_flags);
	list_add_tail(&ispbuf->queue, &stream->buf_queue);
	spin_unlock_irqrestore(&stream->vbq_lock, lock_flags);
}

static void rkisp1_stop_streaming(struct vb2_queue *queue)
{
	struct rkisp1_stream *stream = queue->drv_priv;
	struct rkisp1_buffer *buf;
	unsigned long lock_flags = 0;
	int i = 0;

	if (rkisp1_streamoff(stream))
		return;

	spin_lock_irqsave(&stream->vbq_lock, lock_flags);
	buf = stream->curr_buf;
	stream->curr_buf = NULL;
	spin_unlock_irqrestore(&stream->vbq_lock, lock_flags);
	if (buf)
		vb2_buffer_done(&buf->vb.vb2_buf, VB2_BUF_STATE_ERROR);

	spin_lock_irqsave(&stream->vbq_lock, lock_flags);
	buf = stream->next_buf;
	stream->next_buf = NULL;
	spin_unlock_irqrestore(&stream->vbq_lock, lock_flags);
	if (buf)
		vb2_buffer_done(&buf->vb.vb2_buf, VB2_BUF_STATE_ERROR);

	buf = NULL;

	for (i = 0; i < CIF_ISP_REQ_BUFS_MAX; i++) {
		spin_lock_irqsave(&stream->vbq_lock, lock_flags);
		if (!list_empty(&stream->buf_queue)) {
			buf = list_first_entry(&stream->buf_queue,
					       struct rkisp1_buffer, queue);
			list_del(&buf->queue);
			spin_unlock_irqrestore(&stream->vbq_lock,
					       lock_flags);
		} else {
			spin_unlock_irqrestore(&stream->vbq_lock,
					       lock_flags);
			break;
		}

		if (buf)
			vb2_buffer_done(&buf->vb.vb2_buf, VB2_BUF_STATE_ERROR);
		buf = NULL;
	}
}

static void mi_update_buff_addr(struct rkisp1_stream *stream)
{
	struct rkisp1_device *dev = stream->ispdev;
	void __iomem *base = dev->config.base_addr;
	u32 val;
	void *addr;

	if (stream->id == RKISP1_STREAM_SP) {
		val = stream->path_cfg.next_buff_addr;
		addr = base + CIF_MI_SP_Y_BASE_AD_INIT;
		writel(val, addr);
		val = stream->path_cfg.next_buff_addr_cb;
		addr = base + CIF_MI_SP_CB_BASE_AD_INIT;
		writel(val, addr);
		val = stream->path_cfg.next_buff_addr_cr;
		addr = base + CIF_MI_SP_CR_BASE_AD_INIT;
		writel(val, addr);
		/*
		 * There have bee repeatedly issues with
		 * the offset registers, it is safer to write
		 * them each time, even though it is always
		 * 0 and even though that is the
		 * register's default value
		 */
		addr = base + CIF_MI_SP_Y_OFFS_CNT_INIT;
		writel(val, addr);
		addr = base + CIF_MI_SP_CB_OFFS_CNT_INIT;
		writel(0, addr);
		addr = base + CIF_MI_SP_CR_OFFS_CNT_INIT;
		writel(0, addr);
	} else if (stream->id == RKISP1_STREAM_MP) {
		val = stream->path_cfg.next_buff_addr;
		addr = base + CIF_MI_MP_Y_BASE_AD_INIT;
		writel(val, addr);
		val = stream->path_cfg.next_buff_addr_cb;
		addr = base + CIF_MI_MP_CB_BASE_AD_INIT;
		writel(val, addr);
		val = stream->path_cfg.next_buff_addr_cr;
		addr = base + CIF_MI_MP_CR_BASE_AD_INIT;
		writel(val, addr);
		/*
		 * There have bee repeatedly issues with
		 * the offset registers, it is safer to write
		 * them each time, even though it is always
		 * 0 and even though that is the
		 * register's default value
		 */
		addr = base + CIF_MI_MP_Y_OFFS_CNT_INIT;
		writel(0, addr);
		addr = base + CIF_MI_MP_CB_OFFS_CNT_INIT;
		writel(0, addr);
		addr = base + CIF_MI_MP_CR_OFFS_CNT_INIT;
		writel(0, addr);
	}
}

static int mi_update_mp(struct rkisp1_stream *stream)
{
	struct rkisp1_device *dev = stream->ispdev;
	void __iomem *base = dev->config.base_addr;
	struct cif_frm_fmt *out_frm_fmt = &stream->path_cfg.output;
	struct rkisp1_fmt *cif_fmt = (struct rkisp1_fmt*)out_frm_fmt->frm_fmt;
	u32 val;
	void *addr;

	if (stream->path_cfg.next_buff_addr != stream->path_cfg.curr_buff_addr) {
		if (stream->path_cfg.next_buff_addr ==
		    RKISP1_INVALID_BUFF_ADDR) {
			/* disable MI MP */
			v4l2_info(&dev->v4l2_dev, "disabling MP MI\n");
			val = (u32)~(CIF_MI_CTRL_MP_ENABLE_IN | CIF_MI_CTRL_RAW_ENABLE);
			addr = base + CIF_MI_CTRL;
			val = val & readl(addr);
			writel(val, addr);
		} else if (stream->path_cfg.curr_buff_addr ==
			   RKISP1_INVALID_BUFF_ADDR) {
			/* re-enable MI MP */
			v4l2_info(&dev->v4l2_dev, "enabling MP MI\n");
			addr = base + CIF_MI_ICR;
			writel(CIF_MI_MP_FRAME, addr);
			val = (u32)~(CIF_MI_CTRL_MP_ENABLE_IN | CIF_MI_CTRL_RAW_ENABLE);
			addr = base + CIF_MI_CTRL;
			val = val & readl(addr);
			writel(val, addr);
			if (RKFMT_IS_RAW_BAYER(cif_fmt)) {
				addr = base + CIF_MI_CTRL;
				val = CIF_MI_CTRL_RAW_ENABLE | readl(addr);
				writel(val, addr);
			} else if (RKFMT_IS_YUV(cif_fmt)) {
				addr = base + CIF_MI_CTRL;
				val = CIF_MI_CTRL_MP_ENABLE_IN | readl(addr);
				writel(val, addr);
			}
		}
		mi_update_buff_addr(stream);
		stream->path_cfg.curr_buff_addr =
		    stream->path_cfg.next_buff_addr;
		stream->path_cfg.curr_buff_addr_cb =
		    stream->path_cfg.next_buff_addr_cb;
		stream->path_cfg.curr_buff_addr_cr =
		    stream->path_cfg.next_buff_addr_cr;
	}

	return 0;
}

static int mi_update_sp(struct rkisp1_stream *stream)
{
	struct rkisp1_device *dev = stream->ispdev;
	void __iomem *base = dev->config.base_addr;
	u32 val;
	void *addr;

	if (stream->path_cfg.next_buff_addr !=
	    stream->path_cfg.curr_buff_addr) {
		if (stream->path_cfg.next_buff_addr ==
		    RKISP1_INVALID_BUFF_ADDR) {
			/* disable MI SP */
			val = (u32)~CIF_MI_CTRL_SP_ENABLE;
			addr = base + CIF_MI_CTRL;
			val = val & readl(addr);
			writel(val, addr);
		} else if (stream->path_cfg.curr_buff_addr ==
			   RKISP1_INVALID_BUFF_ADDR) {
			/* re-enable MI SP */
			writel(CIF_MI_SP_FRAME,
				  base + CIF_MI_ICR);
			val = CIF_MI_CTRL_SP_ENABLE;
			addr = base + CIF_MI_CTRL;
			val = val | readl(addr);
			writel(val, addr);
		}
		mi_update_buff_addr(stream);
		stream->path_cfg.curr_buff_addr =
		    stream->path_cfg.next_buff_addr;
		stream->path_cfg.curr_buff_addr_cb =
		    stream->path_cfg.next_buff_addr_cb;
		stream->path_cfg.curr_buff_addr_cr =
		    stream->path_cfg.next_buff_addr_cr;
	}

	return 0;
}

static int mi_frame_end(struct rkisp1_stream *stream)
{
	struct rkisp1_device *dev = stream->ispdev;
	void __iomem *base = dev->config.base_addr;
	u32 *next_buff_addr = NULL, *next_buff_addr_cb, *next_buff_addr_cr;
	int i = 0;
	struct cif_frm_fmt *fmt;
	struct rkisp1_fmt *cif_fmt;
	void __iomem *y_base_addr;
	int (*update_mi)(struct rkisp1_stream *stream);

	if (stream->id == RKISP1_STREAM_MP) {
		y_base_addr = base + CIF_MI_MP_Y_BASE_AD_SHD;
		update_mi = mi_update_mp;
	} else {
		y_base_addr = base + CIF_MI_SP_Y_BASE_AD_SHD;
		update_mi = mi_update_sp;
	}

	next_buff_addr = &stream->path_cfg.next_buff_addr;
	next_buff_addr_cb = &stream->path_cfg.next_buff_addr_cb;
	next_buff_addr_cr = &stream->path_cfg.next_buff_addr_cr;

	fmt = &stream->path_cfg.output;
	cif_fmt = (struct rkisp1_fmt*)fmt->frm_fmt;

	if (!stream->next_buf && stream->id == RKISP1_STREAM_MP) {
		stream->stall = dev->config.out_of_buffer_stall;
	} else if ((stream->next_buf) &&
		   (vb2_dma_contig_plane_dma_addr
		    (&stream->next_buf->vb.vb2_buf, 0)
		    != readl(y_base_addr))) {
		v4l2_warn(&dev->v4l2_dev,
			  "stream id: %d buffer queue is not advancing "
			  "(0x%08x/0x%08x)\n",
			  stream->id, (stream->id & RKISP1_STREAM_MP) ?
			  readl(base +
				   CIF_MI_MP_Y_BASE_AD_INIT)
			  : readl(base +
				     CIF_MI_SP_Y_BASE_AD_INIT),
			  readl(y_base_addr));
		stream->stall = true;
	}

	if (!stream->stall) {
		/*
		 * If mi restart after switch off for buffer is empty,
		 * mi may be restart failed. So mi write data to last
		 * buffer, the last buffer isn't been release to user
		 * until new buffer queue;
		 */
		if (stream->curr_buf && stream->next_buf) {
			/* stream->curr_buf->field_count = dev->isp_dev.frame_id; */
			u32 payload_size = 0;

			for (i = 0; i < cif_fmt->mplanes; i++) {
				fmt_calc_plane_size(cif_fmt, fmt->width,
							fmt->height, i,
							&payload_size, NULL);
				vb2_set_plane_payload(&stream->curr_buf->
						      vb.vb2_buf, i,
						      payload_size);
				payload_size = 0;
			}

			vb2_buffer_done(&stream->curr_buf->vb.vb2_buf,
					VB2_BUF_STATE_DONE);
			wake_up(&stream->curr_buf->vb.vb2_buf.
				vb2_queue->done_wq);
			stream->curr_buf = NULL;
		}

		if (!stream->curr_buf) {
			stream->curr_buf = stream->next_buf;
			stream->next_buf = NULL;
		}
	}

	if (!stream->next_buf) {
		struct vb2_buffer *vb2;

		if (!list_empty(&stream->buf_queue)) {
			stream->next_buf =
			    list_first_entry(&stream->buf_queue,
					     struct rkisp1_buffer, queue);
			list_del(&stream->next_buf->queue);

			vb2 = &stream->next_buf->vb.vb2_buf;
		} else if (!dev->config.out_of_buffer_stall) {
			/*
			 * If mi restart after switch off for buffer is empty,
			 * mi may be restart failed. So mi write data to last
			 * buffer, the last buffer isn't been release to user
			 * until new buffer queue;
			 *
			 * if
			 * *next_buff_addr = RKISP1_INVALID_BUFF_ADDR;
			 * mi will stop;
			 */
			vb2 = &stream->curr_buf->vb.vb2_buf;
		}

		*next_buff_addr = vb2_dma_contig_plane_dma_addr(vb2, 0);
		if (cif_fmt->mplanes > 1)
			*next_buff_addr_cb =
			    vb2_dma_contig_plane_dma_addr(vb2, 1);
		if (cif_fmt->mplanes > 2) {
			/* swap uv */
			if (cif_fmt->uv_swap) {
				*next_buff_addr_cr = *next_buff_addr_cb;
				*next_buff_addr_cb =
				    vb2_dma_contig_plane_dma_addr(vb2, 2);
			} else {
				*next_buff_addr_cr =
				    vb2_dma_contig_plane_dma_addr(vb2, 2);
			}
		}
	}
	(void)update_mi(stream);

	stream->stall = false;
	return 0;
}

static void mi_start(struct rkisp1_device *dev,
			       bool start_mi_sp, bool start_mi_mp)
{
	void __iomem *base = dev->config.base_addr;
	u32 val;
	void *addr;

	if (start_mi_sp &&
	    (dev->strm_vdevs.sp_vdev.state == RKISP1_STATE_STREAMING))
		start_mi_sp = false;
	if (start_mi_mp &&
	    (dev->strm_vdevs.mp_vdev.state == RKISP1_STATE_STREAMING))
		start_mi_mp = false;
	if (!start_mi_sp && !start_mi_mp)
		return;

	if ((start_mi_sp &&
	     (dev->strm_vdevs.mp_vdev.state == RKISP1_STATE_STREAMING)) ||
	    (start_mi_mp &&
	     (dev->strm_vdevs.sp_vdev.state == RKISP1_STATE_STREAMING)))
		WARN_ON(1);

	if (start_mi_sp) {
		dev->strm_vdevs.sp_vdev.path_cfg.next_buff_addr =
		    RKISP1_INVALID_BUFF_ADDR;
		dev->strm_vdevs.sp_vdev.path_cfg.curr_buff_addr =
		    RKISP1_INVALID_BUFF_ADDR;
		spin_lock(&dev->strm_vdevs.sp_vdev.vbq_lock);
		mi_frame_end(&dev->strm_vdevs.sp_vdev);
		spin_unlock(&dev->strm_vdevs.sp_vdev.vbq_lock);
		dev->strm_vdevs.sp_vdev.stall = false;
	}

	if (start_mi_mp) {
		dev->strm_vdevs.mp_vdev.path_cfg.next_buff_addr =
		    RKISP1_INVALID_BUFF_ADDR;
		dev->strm_vdevs.mp_vdev.path_cfg.curr_buff_addr =
		    RKISP1_INVALID_BUFF_ADDR;
		spin_lock(&dev->strm_vdevs.mp_vdev.vbq_lock);
		mi_frame_end(&dev->strm_vdevs.mp_vdev);
		spin_unlock(&dev->strm_vdevs.mp_vdev.vbq_lock);
		dev->strm_vdevs.mp_vdev.stall = false;
	}

	addr = base + CIF_MI_INIT;
	val = readl(addr) | CIF_MI_INIT_SOFT_UPD;
	writel(val, addr);

	if (start_mi_sp) {
		spin_lock(&dev->strm_vdevs.sp_vdev.vbq_lock);
		mi_frame_end(&dev->strm_vdevs.sp_vdev);
		spin_unlock(&dev->strm_vdevs.sp_vdev.vbq_lock);
		if (dev->strm_vdevs.sp_vdev.curr_buf)
			dev->strm_vdevs.sp_vdev.path_cfg.busy = true;
	}

	if (start_mi_mp) {
		spin_lock(&dev->strm_vdevs.mp_vdev.vbq_lock);
		mi_frame_end(&dev->strm_vdevs.mp_vdev);
		spin_unlock(&dev->strm_vdevs.mp_vdev.vbq_lock);
		if (dev->strm_vdevs.mp_vdev.curr_buf)
			dev->strm_vdevs.mp_vdev.path_cfg.busy = true;
	}

	if (!dev->strm_vdevs.mi_config.async_updt){
		addr = base + CIF_ISP_CTRL;
		val = CIF_ISP_CTRL_ISP_GEN_CFG_UPD;
		writel(readl(addr) | val, addr);
	}
}

static int
rkisp1_start_streaming(struct vb2_queue *queue, unsigned int count)
{
	struct rkisp1_stream *stream = queue->drv_priv;
	struct rkisp1_vdev_node *node = &stream->vnode;
	struct rkisp1_device *dev = stream->ispdev;
	int ret = 0;
	bool start_sp = false, start_mp = false;

	if (stream->id == RKISP1_STREAM_SP) {
		start_sp = true;
		if (dev->strm_vdevs.mp_vdev.restart &&
		    dev->strm_vdevs.mp_vdev.updt_cfg)
			start_mp = true;

	} else {
		start_mp = true;
		if (dev->strm_vdevs.sp_vdev.restart &&
		    dev->strm_vdevs.sp_vdev.updt_cfg)
			start_sp = true;
	}

	if (start_sp &&
	    (dev->strm_vdevs.sp_vdev.state != RKISP1_STATE_STREAMING)) {

		ret = rkisp1_config_stream_path(stream);
		if (ret < 0)
			return ret;

		ret = rkisp1_config_mi_sp(stream);
		if (ret < 0)
			return ret;

		mi_start(dev, true, false);
		dev->strm_vdevs.sp_vdev.state = RKISP1_STATE_STREAMING;
	}
	if (start_mp &&
	    (dev->strm_vdevs.mp_vdev.state != RKISP1_STATE_STREAMING)) {
		ret = rkisp1_config_stream_path(stream);
		if (ret < 0)
			return ret;
		ret = rkisp1_config_mi_mp(stream);
		if (ret < 0)
			return ret;

		mi_start(dev, false, true);
		dev->strm_vdevs.mp_vdev.state = RKISP1_STATE_STREAMING;
	}

	ret = rkisp1_start_stream_path(stream);
	if (ret < 0)
		return ret;

	/* pipeline stream on */
	ret = (node->pipe.set_stream) (&node->pipe, true);
	if (ret < 0)
		return ret;

	if (start_mp) {
		dev->strm_vdevs.mp_vdev.updt_cfg = false;
		dev->strm_vdevs.mp_vdev.restart = false;
	}

	if (start_sp) {
		dev->strm_vdevs.sp_vdev.updt_cfg = false;
		dev->strm_vdevs.sp_vdev.restart = false;
	}

	return 0;
}

static struct vb2_ops rkisp1_vb2_ops = {
	.queue_setup = rkisp1_queue_setup,
	.buf_queue = rkisp1_buf_queue,
	.wait_prepare = vb2_ops_wait_prepare,
	.wait_finish = vb2_ops_wait_finish,
	.stop_streaming = rkisp1_stop_streaming,
	.start_streaming = rkisp1_start_streaming,
};

static int rkisp_init_vb2_queue(struct vb2_queue *q,
				    struct rkisp1_stream *stream,
				    enum v4l2_buf_type buf_type)
{
	struct rkisp1_vdev_node *node;

	memset(q, 0, sizeof(*q));
	node = queue_to_node(q);

	q->type = buf_type;
	q->io_modes = VB2_MMAP | VB2_USERPTR;
	q->drv_priv = stream;
	q->ops = &rkisp1_vb2_ops;
	q->mem_ops = &vb2_dma_contig_memops;
	q->buf_struct_size = sizeof(struct rkisp1_buffer);
	q->min_buffers_needed = 4;
	q->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;

	return vb2_queue_init(q);
}

/***************************** v4l2_file_operations*******************************/
int rkisp1_stream_init(struct rkisp1_stream *stream, u32 id)
{
	struct rkisp1_device *dev = stream->ispdev;
	struct cif_frm_fmt strm_fmt;
	const u32 def_fmt = V4L2_PIX_FMT_YUYV;

	stream->path_cfg.busy = false;
	if(id & RKISP1_STREAM_MP)
		dev->strm_vdevs.mi_config.raw_enable = false;

	INIT_LIST_HEAD(&stream->buf_queue);
	stream->next_buf = NULL;
	stream->curr_buf = NULL;
	stream->updt_cfg = false;
	stream->stop = false;
	stream->stall = false;
	stream->restart = false;
	stream->id = id;
	stream->ispdev = dev;
	if (id == RKISP1_STREAM_SP){
		stream->out_fmts = sp_out_fmts;
		stream->fmt_size = ARRAY_SIZE(sp_out_fmts);
	}else{
		stream->out_fmts = mp_out_fmts;
		stream->fmt_size = ARRAY_SIZE(mp_out_fmts);
	}
	strm_fmt.width = STREAM_PATH_DEFAULT_WIDTH;
	strm_fmt.height = STREAM_PATH_DEFAULT_HEIGHT;
	strm_fmt.quantization = 0;

	strm_fmt.frm_fmt = find_fmt(stream->out_fmts, stream->fmt_size, &def_fmt, -1);

	rkisp1_set_fmt(stream, &strm_fmt);

	return 0;
}

int rkisp1_stream_release(struct rkisp1_stream *stream)
{
	struct rkisp1_vdev_node *node = &stream->vnode;
	int ret;

	if (stream->state == RKISP1_STATE_DISABLED)
		return 0;

	if (stream->state == RKISP1_STATE_STREAMING) {
		rkisp1_stream_stop(stream);
		ret = (node->pipe.set_stream) (&node->pipe, false);
		if (ret < 0)
			return ret;
	}
	stream->state = RKISP1_STATE_DISABLED;
	return 0;
}

static int rkisp1_open(struct file *file)
{
	struct rkisp1_stream *stream = video_drvdata(file);
	struct rkisp1_device *dev = stream->ispdev;
	struct v4l2_device *v4l2_dev = &dev->v4l2_dev;
	int ret;

	ret = v4l2_fh_open(file);
	if (ret < 0) {
		v4l2_err(v4l2_dev, "v4l2_fh_open failed %d\n", ret);
		return ret;
	}

	/* Already initialized */
	if (!v4l2_fh_is_singular_file(file))
		return 0;

	/* First open of the device, so initialize everything */
	ret = rkisp1_stream_init(stream, stream->id);
	if (ret < 0) {
		v4l2_err(v4l2_dev, "failed with error %d\n", ret);
		v4l2_fh_release(file);
		return ret;
	}

	return 0;
}

static int rkisp1_release(struct file *file)
{
	struct rkisp1_stream *stream = video_drvdata(file);

	if (v4l2_fh_is_singular_file(file))
		rkisp1_stream_release(stream);

	vb2_fop_release(file);
	return 0;
}

static const struct v4l2_file_operations rkisp1_fops = {
	.open = rkisp1_open,
	.release = rkisp1_release,
	.unlocked_ioctl = video_ioctl2,
#ifdef CONFIG_COMPAT
	.compat_ioctl32 = video_ioctl2,
#endif
	.poll = vb2_fop_poll,
	.mmap = vb2_fop_mmap,
};

static int subscribe_event(struct v4l2_fh *fh,
					const struct v4l2_event_subscription *sub)
{
	if (sub->type != V4L2_EVENT_FRAME_SYNC)
		return -EINVAL;

	return v4l2_event_subscribe(fh, sub, 16, NULL);
}
/*****************************mp and sp v4l2_ioctl_ops*******************************/
static int rkisp1_querycap(struct file *file,
				   void *priv, struct v4l2_capability *cap)
{
	struct rkisp1_stream *stream = video_drvdata(file);
	struct device *dev = stream->ispdev->dev;

	strlcpy(cap->driver, dev->driver->name, sizeof(cap->driver));
	strlcpy(cap->card, dev->driver->name, sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info),
				"platform:%s", dev_name(dev));
	if (stream->id & RKISP1_STREAM_ALL)
		cap->device_caps = V4L2_CAP_VIDEO_CAPTURE_MPLANE |
				   V4L2_CAP_STREAMING;
	cap->capabilities = cap->device_caps | V4L2_CAP_DEVICE_CAPS;
	return 0;
}

static int rkisp1_enum_input(struct file *file, void *priv,
				     struct v4l2_input *input)
{
	struct rkisp1_stream *stream = video_drvdata(file);
	struct v4l2_device *v4l2_dev = &stream->ispdev->v4l2_dev;
	struct vb2_queue *queue = &stream->vnode.buf_queue;
	struct rkisp1_device *dev = stream->ispdev;
	const char *inp_name;

	if (queue->type != V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		v4l2_err(v4l2_dev, "wrong buffer queue %d\n",
			 queue->type);
		return -EINVAL;
	}

	inp_name = dev_driver_string(dev->subdevs[RKISP1_SD_SENSOR]->dev);
	if (IS_ERR(inp_name))
		return PTR_ERR(inp_name);

	input->type = V4L2_INPUT_TYPE_CAMERA;
	input->std = V4L2_STD_UNKNOWN;
	strncpy(input->name, inp_name, sizeof(input->name) - 1);

	return 0;
}

static int rkisp1_enum_fmt_vid_cap_mplane(struct file *file, void *priv,
					      struct v4l2_fmtdesc *f)
{
	struct rkisp1_stream *stream = video_drvdata(file);
	struct v4l2_device *v4l2_dev = &stream->ispdev->v4l2_dev;
	const struct rkisp1_fmt *fmt = NULL, *check_fmt;
	int i, fmt_index = 0;

	for(i = f->index; i < stream->fmt_size; i++){
		fmt = find_fmt(stream->out_fmts, stream->fmt_size, NULL, i);
		if (!fmt) {
			v4l2_err(v4l2_dev, "index %d\n", f->index);
			return -EINVAL;
		}
		check_fmt = find_fmt(stream->out_fmts, stream->fmt_size, &fmt->fourcc, -1);
		if ((check_fmt == fmt) && (fmt_index++ == f->index)) {
			f->pixelformat = fmt->fourcc;
			return 0;
		}
	}
	return -EINVAL;
}

static const struct v4l2_ioctl_ops sp_v4l2_ioctl_ops = {
	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_expbuf = vb2_ioctl_expbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = rkisp1_v4l2_streamon,
	.vidioc_streamoff = rkisp1_v4l2_streamoff,
	.vidioc_enum_input = rkisp1_enum_input,
	.vidioc_try_fmt_vid_cap_mplane = rkisp1_try_fmt_vid_cap_mplane,
	.vidioc_enum_fmt_vid_cap_mplane = rkisp1_enum_fmt_vid_cap_mplane,
	.vidioc_s_fmt_vid_cap_mplane = rkisp1_s_fmt_vid_cap_mplane,
	.vidioc_g_fmt_vid_cap_mplane = rkisp1_g_fmt_vid_cap_mplane,
	.vidioc_s_selection = rkisp1_s_selection,
	.vidioc_g_selection = rkisp1_g_selection,
	.vidioc_querycap = rkisp1_querycap,
	.vidioc_subscribe_event = subscribe_event,
	.vidioc_unsubscribe_event = v4l2_event_unsubscribe,
};

static const struct v4l2_ioctl_ops mp_v4l2_ioctl_ops = {
	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_expbuf = vb2_ioctl_expbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = rkisp1_v4l2_streamon,
	.vidioc_streamoff = rkisp1_v4l2_streamoff,
	.vidioc_enum_input = rkisp1_enum_input,
	.vidioc_try_fmt_vid_cap_mplane = rkisp1_try_fmt_vid_cap_mplane,
	.vidioc_enum_fmt_vid_cap_mplane = rkisp1_enum_fmt_vid_cap_mplane,
	.vidioc_s_fmt_vid_cap_mplane = rkisp1_s_fmt_vid_cap_mplane,
	.vidioc_g_fmt_vid_cap_mplane = rkisp1_g_fmt_vid_cap_mplane,
	.vidioc_querycap = rkisp1_querycap,
};

/*
 * pipeline management
 */

static int __isp_pipeline_prepare(struct rkisp1_pipeline *p,
				  struct media_entity *me)
{
	struct v4l2_subdev *sd;
	struct v4l2_subdev *sensor = NULL;
	int i;

	memset(p->subdevs, 0, sizeof(p->subdevs));

	while (1) {
		struct media_pad *pad = NULL;

		/* Find remote source pad */
		for (i = 0; i < me->num_pads; i++) {
			struct media_pad *spad = &me->pads[i];

			if (!(spad->flags & MEDIA_PAD_FL_SINK))
				continue;
			pad = media_entity_remote_pad(spad);
			if (pad)
				break;
		}

		if (pad == NULL ||
		    media_entity_type(pad->entity) != MEDIA_ENT_T_V4L2_SUBDEV)
			break;
		sd = media_entity_to_v4l2_subdev(pad->entity);
		switch (sd->grp_id) {
		case GRP_ID_SENSOR:
			sensor = sd;
			p->subdevs[IDX_SENSOR] = sd;
			break;
		case GRP_ID_MIPIPHY:
			p->subdevs[IDX_MIPIPHY] = sd;
			break;
		case GRP_ID_ISP:
			p->subdevs[IDX_ISP] = sd;
			break;
		default:
			break;
		}
		me = &sd->entity;
		if (me->num_pads == 1)
			break;
	}
	return 0;
}

static int __subdev_set_power(struct v4l2_subdev *sd, int on)
{
	int *use_count;
	int ret;

	v4l2_info(sd, "%d: name %s,on %d\n", __LINE__, sd->name, on);

	if (sd == NULL)
		return -ENXIO;

	use_count = &sd->entity.use_count;
	if (on && (*use_count)++ > 0)
		return 0;
	else if (!on && (*use_count == 0 || --(*use_count) > 0))
		return 0;
	ret = v4l2_subdev_call(sd, core, s_power, on);

	return ret != -ENOIOCTLCMD ? ret : 0;
}

static int isp_pipeline_s_power(struct rkisp1_pipeline *p, bool on)
{
	static const u8 seq[2][IDX_MAX] = {
		{ IDX_ISP, IDX_SENSOR, IDX_MIPIPHY },
		{ IDX_ISP, IDX_SENSOR, IDX_MIPIPHY },
	};
	int i, ret = 0;

	if (p->subdevs[IDX_SENSOR] == NULL)
		return -ENXIO;

	for (i = 0; i < IDX_MAX; i++) {
		unsigned int idx = seq[on][i];

		ret = __subdev_set_power(p->subdevs[idx], on);
		if (ret < 0 && ret != -ENXIO)
			goto error;
	}

	return 0;
error:
	for (; i >= 0; i--) {
		unsigned int idx = seq[on][i];

		__subdev_set_power(p->subdevs[idx], !on);
	}
	return ret;
}

static int isp_pipeline_open(struct rkisp1_pipeline *p, struct media_entity *me,
		      bool prepare)
{
	int ret;
	struct v4l2_subdev *sd;

	if (WARN_ON(p == NULL || me == NULL))
		return -EINVAL;

	if (prepare)
		__isp_pipeline_prepare(p, me);

	sd = p->subdevs[IDX_SENSOR];
	if (sd == NULL)
		return -EINVAL;

	ret = isp_pipeline_s_power(p, 1);
	if (ret < 0)
		return ret;

	return 0;
}

static int isp_pipeline_close(struct rkisp1_pipeline *p)
{
	int ret;

	ret = isp_pipeline_s_power(p, 0);

	return ret == -ENXIO ? 0 : ret;
}

static int isp_pipeline_set_stream(struct rkisp1_pipeline *p, bool on)
{
	static const u8 seq[2][IDX_MAX] = {
		{ IDX_MIPIPHY, IDX_SENSOR, IDX_ISP },
		{ IDX_ISP, IDX_MIPIPHY, IDX_SENSOR },
	};
	int i, ret = 0;

	if (p->subdevs[IDX_SENSOR] == NULL)
		return -ENODEV;

	for (i = 0; i < IDX_MAX; i++) {
		unsigned int idx = seq[on][i];

		ret = v4l2_subdev_call(p->subdevs[idx], video, s_stream, on);

		if (ret < 0 && ret != -ENOIOCTLCMD && ret != -ENODEV)
			goto error;
	}

	return 0;
error:
	for (; i >= 0; i--) {
		unsigned int idx = seq[on][i];

		v4l2_subdev_call(p->subdevs[idx], video, s_stream, !on);
	}
	return ret;
}

static void rkisp1_unregister_stream_vdev(struct rkisp1_stream *stream)
{	
	media_entity_cleanup(&stream->vnode.vdev.entity);
	video_unregister_device(&stream->vnode.vdev);
}

void rkisp1_unregister_stream_vdevs(struct rkisp1_device *dev)
{
	struct rkisp1_stream *mp_stream = &dev->strm_vdevs.mp_vdev;
	struct rkisp1_stream *sp_stream = &dev->strm_vdevs.sp_vdev;

	rkisp1_unregister_stream_vdev(mp_stream);
	rkisp1_unregister_stream_vdev(sp_stream);
}
static int rkisp1_register_stream_vdev(struct rkisp1_stream *stream)
{
	struct rkisp1_device *dev = stream->ispdev;
	struct v4l2_device *v4l2_dev = &dev->v4l2_dev;
	struct video_device *vdev = &stream->vnode.vdev;
	struct rkisp1_vdev_node *node;
	int ret, major, qtype;

	if (stream->id == RKISP1_STREAM_SP){
		strlcpy(vdev->name, SP_VDEV_NAME, sizeof(vdev->name));
		vdev->ioctl_ops = &sp_v4l2_ioctl_ops;
		major = RKISP1_V4L2_SP_DEV_MAJOR;
		qtype = V4L2_CAP_VIDEO_CAPTURE;
		stream->out_fmts = sp_out_fmts;
		stream->fmt_size = ARRAY_SIZE(sp_out_fmts);
	}else{
		strlcpy(vdev->name, MP_VDEV_NAME, sizeof(vdev->name));
		vdev->ioctl_ops = &mp_v4l2_ioctl_ops;
		major = RKISP1_V4L2_MP_DEV_MAJOR;
		qtype = V4L2_CAP_VIDEO_CAPTURE;
		stream->out_fmts = mp_out_fmts;
		stream->fmt_size = ARRAY_SIZE(mp_out_fmts);
	}
	node = vdev_to_node(vdev);
	node->pipe.open = isp_pipeline_open;
	node->pipe.close = isp_pipeline_close;
	node->pipe.set_stream = isp_pipeline_set_stream;
	mutex_init(&node->vlock);

	vdev->release = video_device_release_empty;
	vdev->fops = &rkisp1_fops;
	vdev->minor = -1;
	vdev->v4l2_dev = v4l2_dev;
	vdev->lock = &node->vlock;
	video_set_drvdata(vdev, stream);
	if (qtype == V4L2_BUF_TYPE_VIDEO_OUTPUT) {
		vdev->vfl_dir = VFL_DIR_TX;
		node->pad.flags = MEDIA_PAD_FL_SOURCE;
	} else {
		vdev->vfl_dir = VFL_DIR_RX;
		node->pad.flags = MEDIA_PAD_FL_SINK;
	}

	ret = media_entity_init(&vdev->entity, 1, &node->pad, 0);
	if (ret < 0)
		return ret;

	ret = video_register_device(vdev, VFL_TYPE_GRABBER, major);
	if (ret < 0) {
		v4l2_err(v4l2_dev,
			 "video_register_device failed with error %d\n", ret);
		return ret;
	}

	stream->ispdev->alloc_ctx = vb2_dma_contig_init_ctx(v4l2_dev->dev);
	rkisp_init_vb2_queue(&node->buf_queue, stream,
				 V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE);
	vdev->queue = &node->buf_queue;

	return 0;
}

int rkisp1_register_stream_vdevs(struct rkisp1_device *dev)
{
	struct rkisp1_stream *mp_stream = &dev->strm_vdevs.mp_vdev;
	struct rkisp1_stream *sp_stream = &dev->strm_vdevs.sp_vdev;
	int ret;

	dev->strm_vdevs.mp_vdev.ispdev = dev;
	ret = rkisp1_register_stream_vdev(mp_stream);
	if (ret < 0)
		return ret;

	dev->strm_vdevs.sp_vdev.ispdev = dev;
	ret = rkisp1_register_stream_vdev(sp_stream);
	if (ret < 0)
		goto err;

	return 0;
err:
	rkisp1_unregister_stream_vdev(mp_stream);
	return ret;
}

void rkisp1_mi_isr(unsigned int mi_mis, struct rkisp1_device *dev)
{
	void __iomem *base = dev->config.base_addr;
	unsigned int mi_mis_tmp, val;
	void *addr;

	if (mi_mis & CIF_MI_SP_FRAME) {
		dev->strm_vdevs.sp_vdev.path_cfg.busy = false;
		writel(CIF_MI_SP_FRAME, base + CIF_MI_ICR);
		mi_mis_tmp = readl(base + CIF_MI_MIS);
		if (mi_mis_tmp & CIF_MI_SP_FRAME)
			v4l2_err(&dev->v4l2_dev, "sp icr err: 0x%x\n",
				 mi_mis_tmp);
	}

	if (mi_mis & CIF_MI_MP_FRAME) {
		dev->strm_vdevs.mp_vdev.path_cfg.busy = false;
		writel(CIF_MI_MP_FRAME, base + CIF_MI_ICR);
		mi_mis_tmp = readl(base + CIF_MI_MIS);
		if (mi_mis_tmp & CIF_MI_MP_FRAME)
			v4l2_err(&dev->v4l2_dev, "mp icr err: 0x%x\n",
				 mi_mis_tmp);
	}

	if (RKISP1_MI_IS_BUSY(dev))
		goto out;
	if (dev->strm_vdevs.mi_config.async_updt) {
		u32 mp_y_off_cnt_shd =
			readl(base +
					CIF_MI_MP_Y_OFFS_CNT_SHD);
		u32 sp_y_off_cnt_shd =
			readl(base +
					CIF_MI_SP_Y_OFFS_CNT_SHD);

		writel(CIF_MI_INIT_SOFT_UPD,
				base + CIF_MI_INIT);
		if ((dev->strm_vdevs.mi_config.async_updt &
				RKISP1_ASYNC_ISM))
			dev->strm_vdevs.mi_config.async_updt &=
				~RKISP1_ASYNC_ISM;
		if (mp_y_off_cnt_shd != 0 || sp_y_off_cnt_shd != 0) {
			v4l2_info(&dev->v4l2_dev,
					"soft update too late (SP offset %d, "
					"MP offset %d)\n",
					sp_y_off_cnt_shd, mp_y_off_cnt_shd);
		}
	}

	if (dev->strm_vdevs.mp_vdev.stop &&
		(dev->strm_vdevs.mp_vdev.state == RKISP1_STATE_STREAMING)) {
		rkisp1_stop_mi(dev, false, true);
		dev->strm_vdevs.mp_vdev.state = RKISP1_STATE_READY;
		dev->strm_vdevs.mp_vdev.stop = false;

		/* Turn off MRSZ since it is not needed */
		writel(0, base + CIF_MRSZ_CTRL);
		val = CIF_RSZ_CTRL_CFG_UPD;
		addr = base + CIF_MRSZ_CTRL;
		writel(readl(addr) | val, addr);
		v4l2_info(&dev->v4l2_dev, "MP has stopped\n");
		wake_up_interruptible(&dev->strm_vdevs.mp_vdev.done);
	}
	if (dev->strm_vdevs.sp_vdev.stop &&
		(dev->strm_vdevs.sp_vdev.state == RKISP1_STATE_STREAMING)) {
		rkisp1_stop_mi(dev, true, false);
		dev->strm_vdevs.sp_vdev.state = RKISP1_STATE_READY;
		dev->strm_vdevs.sp_vdev.stop = false;

		/* Turn off SRSZ since it is not needed */
		writel(0, base + CIF_SRSZ_CTRL);
		val = CIF_RSZ_CTRL_CFG_UPD;
		addr = base + CIF_SRSZ_CTRL;
		writel((readl(addr) | (u32)(val)), addr);
		v4l2_info(&dev->v4l2_dev, "SP has stopped\n");
		wake_up_interruptible(&dev->strm_vdevs.sp_vdev.done);
	}

	if (dev->strm_vdevs.sp_vdev.state == RKISP1_STATE_STREAMING) {
		spin_lock(&dev->strm_vdevs.sp_vdev.vbq_lock);
		(void)mi_frame_end(&dev->strm_vdevs.sp_vdev);
		spin_unlock(&dev->strm_vdevs.sp_vdev.vbq_lock);
	}
	if (dev->strm_vdevs.mp_vdev.state == RKISP1_STATE_STREAMING) {
		spin_lock(&dev->strm_vdevs.mp_vdev.vbq_lock);
		(void)mi_frame_end(&dev->strm_vdevs.mp_vdev);
		spin_unlock(&dev->strm_vdevs.mp_vdev.vbq_lock);
	}

	if (dev->strm_vdevs.sp_vdev.state == RKISP1_STATE_STREAMING &&
	    dev->strm_vdevs.sp_vdev.curr_buf)
		dev->strm_vdevs.sp_vdev.path_cfg.busy = true;
	if (dev->strm_vdevs.mp_vdev.state == RKISP1_STATE_STREAMING &&
	    dev->strm_vdevs.mp_vdev.curr_buf)
		dev->strm_vdevs.mp_vdev.path_cfg.busy = true;
	/* TODO: update crop & resize */

out:
	addr = base + CIF_MI_ICR;
	val = (u32)(~(CIF_MI_MP_FRAME | CIF_MI_SP_FRAME));
	writel(val, addr);
}
