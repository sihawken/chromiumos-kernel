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
#include "cif_isp10.h"
#include "cif_isp10_path.h"
#include <media/v4l2-subdev.h>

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

#define STREAM_PATH_DEFAULT_WIDTH (640)
#define STREAM_PATH_DEFAULT_HEIGHT (480)

struct cif_isp10_fmt cifisp_stream_mp_intput_formats[] = {
	{
		.name		= "YUV422-Interleaved",
		.fourcc = V4L2_PIX_FMT_YUYV,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_1X16,
		.cif_fmt = CIF_YUV422I,
		.flags	= 0,
		.depth	= 16,
		.rotation = false,
		.overlay = false,
	},
	/* mp */
	{
		.name		= "BAYERRAW-SRGGB12",
		.fourcc = V4L2_PIX_FMT_SRGGB12,
		.mbus_code = MEDIA_BUS_FMT_SRGGB12_1X12,
		.cif_fmt = CIF_BAYER_SRGGB12,
		.flags	= 0,
		.depth	= 16,
		.rotation = false,
		.overlay = false,
	},
};

struct cif_isp10_fmt cifisp_stream_sp_intput_formats[] = {
	{
		.name		= "YUV422-Interleaved",
		.fourcc = V4L2_PIX_FMT_YUYV,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_1X16,
		.cif_fmt = CIF_YUV422I,
		.flags	= 0,
		.depth	= 16,
		.rotation = false,
		.overlay = false,
	},
	/* TODO: DMA in fmts */
};

struct cif_isp10_fmt cifisp_stream_mp_output_formats[] = {
	/************ sp & mp common *********/
	/* ************* YUV422 ************* */
	{
		.name		= "YUV422-Interleaved",
		.fourcc = V4L2_PIX_FMT_YUYV,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YUV422I,
		.flags	= 0,
		.depth	= 16,
		.rotation = false,
		.overlay = false,
	},
	{
		.name		= "YVU422-Interleaved",
		.fourcc = V4L2_PIX_FMT_UYVY,
		.mbus_code = MEDIA_BUS_FMT_UYVY8_2X8,
		.cif_fmt = CIF_UYV422I,
		.flags	= 0,
		.depth	= 16,
		.rotation = false,
		.overlay = false,
	},
	{
		.name		= "YUV422-Planar",
		.fourcc = V4L2_PIX_FMT_YUV422P,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YUV422P,
		.flags	= 0,
		.depth	= 16,
		.rotation = false,
		.overlay = false,
	},
	{
		.name		= "YUV422-Semi-Planar",
		.fourcc = V4L2_PIX_FMT_NV16,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YUV422SP,
		.flags	= 0,
		.depth	= 16,
		.rotation = false,
		.overlay = false,
	},
	/* ************* YUV420 ************* */
	{
		.name		= "YUV420-Planar",
		.fourcc = V4L2_PIX_FMT_YUV420,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YUV420P,
		.flags	= 0,
		.depth	= 12,
		.rotation = false,
		.overlay = false,
	},
	{
		.name		= "YVU420-Planar",
		.fourcc = V4L2_PIX_FMT_YVU420,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YVU420P,
		.flags	= 0,
		.depth	= 12,
		.rotation = false,
		.overlay = false,
	},
	{
		.name		= "YUV420-Semi-Planar",
		.fourcc = V4L2_PIX_FMT_NV12,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YUV420SP,
		.flags	= 0,
		.depth	= 12,
		.rotation = false,
		.overlay = false,
	},
	{
		.name		= "YVU420-Semi-Planar",
		.fourcc = V4L2_PIX_FMT_NV21,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YVU420SP,
		.flags	= 0,
		.depth	= 12,
		.rotation = false,
		.overlay = false,
	},
	/* ************* YUV400 ************* */
	{
		.name		= "YVU400-Grey-Planar",
		.fourcc = V4L2_PIX_FMT_GREY,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YUV400,
		.flags	= 0,
		.depth	= 8,
		.rotation = false,
		.overlay = false,
	},
	/* ************* YUV444 ************* */
	{
		.name		= "YVU444-Planar",
		.fourcc = V4L2_PIX_FMT_YUV444,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YUV444P,
		.flags	= 0,
		.depth	= 16,
		.rotation = false,
		.overlay = false,
	},
	{
		.name		= "YVU444-Semi-Planar",
		.fourcc = V4L2_PIX_FMT_NV24,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YUV444SP,
		.flags	= 0,
		.depth	= 16,
		.rotation = false,
		.overlay = false,
	},
	/****************mp only*****************/
	/****************RAW10******************/
	//TODO: raw ?
	{
		.name		= "BAYERRAW-SRGGB12",
		.fourcc = V4L2_PIX_FMT_SRGGB12,
		.mbus_code = MEDIA_BUS_FMT_SRGGB12_1X12,
		.cif_fmt = CIF_BAYER_SRGGB12,
		.flags	= 0,
		.depth	= 16,
		.rotation = false,
		.overlay = false,
	},
};

struct cif_isp10_fmt cifisp_stream_sp_output_formats[] = {
	/************ sp & mp common *********/
	/* ************* YUV422 ************* */
	{
		.name		= "YUV422-Interleaved",
		.fourcc = V4L2_PIX_FMT_YUYV,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YUV422I,
		.flags	= 0,
		.depth	= 16,
		.rotation = false,
		.overlay = false,
	},
	{
		.name		= "YVU422-Interleaved",
		.fourcc = V4L2_PIX_FMT_UYVY,
		.mbus_code = MEDIA_BUS_FMT_UYVY8_2X8,
		.cif_fmt = CIF_UYV422I,
		.flags	= 0,
		.depth	= 16,
		.rotation = false,
		.overlay = false,
	},
	{
		.name		= "YUV422-Planar",
		.fourcc = V4L2_PIX_FMT_YUV422P,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YUV422P,
		.flags	= 0,
		.depth	= 16,
		.rotation = false,
		.overlay = false,
	},
	{
		.name		= "YUV422-Semi-Planar",
		.fourcc = V4L2_PIX_FMT_NV16,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YUV422SP,
		.flags	= 0,
		.depth	= 16,
		.rotation = false,
		.overlay = false,
	},
	/* ************* YUV420 ************* */
	{
		.name		= "YUV420-Planar",
		.fourcc = V4L2_PIX_FMT_YUV420,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YUV420P,
		.flags	= 0,
		.depth	= 12,
		.rotation = false,
		.overlay = false,
	},
	{
		.name		= "YVU420-Planar",
		.fourcc = V4L2_PIX_FMT_YVU420,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YVU420P,
		.flags	= 0,
		.depth	= 12,
		.rotation = false,
		.overlay = false,
	},
	{
		.name		= "YUV420-Semi-Planar",
		.fourcc = V4L2_PIX_FMT_NV12,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YUV420SP,
		.flags	= 0,
		.depth	= 12,
		.rotation = false,
		.overlay = false,
	},
	{
		.name		= "YVU420-Semi-Planar",
		.fourcc = V4L2_PIX_FMT_NV21,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YVU420SP,
		.flags	= 0,
		.depth	= 12,
		.rotation = false,
		.overlay = false,
	},
	/* ************* YUV400 ************* */
	{
		.name		= "YVU400-Grey-Planar",
		.fourcc = V4L2_PIX_FMT_GREY,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YUV400,
		.flags	= 0,
		.depth	= 8,
		.rotation = false,
		.overlay = false,
	},
	/* ************* YUV444 ************* */
	{
		.name		= "YVU444-Planar",
		.fourcc = V4L2_PIX_FMT_YUV444,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YUV444P,
		.flags	= 0,
		.depth	= 16,
		.rotation = false,
		.overlay = false,
	},
	{
		.name		= "YVU444-Semi-Planar",
		.fourcc = V4L2_PIX_FMT_NV24,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt = CIF_YUV444SP,
		.flags	= 0,
		.depth	= 16,
		.rotation = false,
		.overlay = false,
	},
	//TODO: rgb?
};

/*
 *  consider in and out fmts
 *  consider input source
 */
static const struct cif_isp10_fmt *
cifisp_stream_find_format(enum cif_isp10_stream_id id,
			  const u32 pad,
			  const u32 *pixelfmt,
			  const u32 *mbus_code,
			  const u32 *ciffmt,
			  int index)
{
	const struct cif_isp10_fmt *fmt, *def_fmt = NULL,*array_fmt;
	unsigned int i, cur_id = 0,array_size;

	if ((id != CIF_ISP10_STREAM_SP) || (id != CIF_ISP10_STREAM_MP))
		return NULL;
	if ((pad != STREAM_PAD_SINK) || (pad != STREAM_PAD_SOURCE))
		return NULL;
	if (id == CIF_ISP10_STREAM_MP) {
		if (pad == STREAM_PAD_SINK) {
			array_fmt = cifisp_stream_mp_intput_formats;
			array_size = ARRAY_SIZE(cifisp_stream_mp_intput_formats);
		} else {
			array_fmt = cifisp_stream_sp_intput_formats;
			array_size = ARRAY_SIZE(cifisp_stream_sp_intput_formats);
		}
	} else {
		if (pad == STREAM_PAD_SINK) {
			array_fmt = cifisp_stream_mp_output_formats;
			array_size = ARRAY_SIZE(cifisp_stream_mp_output_formats);
		} else {
			array_fmt = cifisp_stream_sp_output_formats;
			array_size = ARRAY_SIZE(cifisp_stream_sp_output_formats);
		}
	}
	if (index >= (int)array_size)
		return NULL;

	for (i = 0; i < array_size; i++) {
		fmt = &array_fmt[i];
		if (pixelfmt && fmt->fourcc == *pixelfmt)
			return fmt;
		if (mbus_code && fmt->mbus_code == *mbus_code)
			return fmt;
		if (ciffmt && fmt->cif_fmt == *ciffmt)
			return fmt;
		if (index == cur_id)
			def_fmt =  fmt;
		cur_id++;
	}

	return def_fmt;
}

static struct cif_isp10_device *stream_to_dev(struct cif_isp10_stream *stream)
{
	if (CIF_ISP10_STREAM_SP == stream->id)
		return container_of(stream, struct cif_isp10_device, sp_stream);
	else
		return container_of(stream, struct cif_isp10_device, mp_stream);
}

static int cifisp_stream_subdev_enum_mbus_code(struct v4l2_subdev *sd,
					struct v4l2_subdev_pad_config *cfg,
					struct v4l2_subdev_mbus_code_enum *code)
{
    const struct cif_isp10_fmt *fmt;
	struct cif_isp10_stream *stream =
		(struct cif_isp10_stream *)v4l2_get_subdevdata(sd);

	fmt = cifisp_stream_find_format(stream->id, code->pad, NULL, NULL, NULL, code->index);
	if (!fmt)
		return -EINVAL;
	code->code = fmt->mbus_code;

	return 0;
}

static struct v4l2_mbus_framefmt *
__cifisp_stream_subdev_get_try_fmt(struct v4l2_subdev *sd,
				   struct v4l2_subdev_pad_config *cfg,
				   unsigned int pad)
{
	return v4l2_subdev_get_try_format(sd, cfg, pad);
}

static int cifisp_stream_subdev_get_fmt(struct v4l2_subdev *sd,
					struct v4l2_subdev_pad_config *cfg,
					struct v4l2_subdev_format *fmt)
{
	struct v4l2_mbus_framefmt *mf = &fmt->format;
	struct cif_isp10_stream *stream =
		(struct cif_isp10_stream *)v4l2_get_subdevdata(sd);
	struct cif_isp10_device *dev = sd_to_isp_dev(sd);
	struct cif_isp10_frm_fmt *input_fmt;
	struct cif_isp10_frm_fmt *output_fmt;
	const struct cif_isp10_fmt * cif_fmt;

	cif_isp10_pltfrm_pr_dbg(dev->dev, "%s:%d\n", __func__, __LINE__);
	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
		mf = __cifisp_stream_subdev_get_try_fmt(sd, cfg, fmt->pad);
		fmt->format = *mf;
		return 0;
	}

	if (CIF_ISP10_STREAM_SP == stream->id) {
		input_fmt = dev->config.sp_config.rsz_config.input;
		output_fmt = &dev->config.sp_config.rsz_config.output;
	} else {
		input_fmt = dev->config.mp_config.rsz_config.input;
		output_fmt = &dev->config.mp_config.rsz_config.output;
	}

	if (fmt->pad == STREAM_PAD_SINK) {
		/* full camera input frame size */
		mf->width = input_fmt->width;
		mf->height = input_fmt->height;
		cif_fmt = cifisp_stream_find_format(stream->id, fmt->pad, NULL, NULL, &input_fmt->pix_fmt, -1);
		if (!cif_fmt)
			return -EINVAL;
		if (CIF_ISP10_PIX_FMT_IS_YUV(input_fmt->pix_fmt))
			mf->colorspace = V4L2_COLORSPACE_JPEG;
		else
			mf->colorspace = V4L2_COLORSPACE_SRGB;
		mf->code = cif_fmt->mbus_code;
	} else {
		/* crop or compose(scale) size */
		mf->width = output_fmt->width;
		mf->height = output_fmt->width;
		cif_fmt = cifisp_stream_find_format(stream->id, fmt->pad, NULL, NULL, &output_fmt->pix_fmt, -1);
		if (!cif_fmt)
			return -EINVAL;
		if (CIF_ISP10_PIX_FMT_IS_YUV(input_fmt->pix_fmt))
			mf->colorspace = V4L2_COLORSPACE_JPEG;
		else
			mf->colorspace = V4L2_COLORSPACE_SRGB;
		mf->code = cif_fmt->mbus_code;
	}
	cif_isp10_pltfrm_pr_dbg(dev->dev, "%s:%d\n", __func__, __LINE__);

	return 0;
}

static const struct cif_isp10_fmt *
cifisp_stream_subdev_try_format(struct cif_isp10_stream *stream,
				struct v4l2_subdev_pad_config *cfg,
				unsigned int pad,
				struct v4l2_mbus_framefmt *fmt,
				enum v4l2_subdev_format_whence which)
{
	const struct cif_isp10_fmt * cif_fmt = NULL;
	struct cif_isp10_frm_fmt *input_fmt;

	switch (pad) {
	case STREAM_PAD_SINK:
		cif_fmt = cifisp_stream_find_format(stream->id, pad, NULL, &fmt->code, NULL, -1);
		if (cif_fmt)
			fmt->code = cif_fmt->mbus_code;
		else
			fmt->code = MEDIA_BUS_FMT_YUYV8_2X8;

		fmt->width = clamp_t(u32, fmt->width,
				     STREAM_MIN_MP_SP_INPUT_WIDTH,
				     STREAM_MAX_MP_SP_INPUT_WIDTH);
		fmt->height = clamp_t(u32, fmt->height,
				      STREAM_MIN_MP_SP_INPUT_HEIGHT,
				      STREAM_MAX_MP_SP_INPUT_HEIGHT);
		break;

        case STREAM_PAD_SOURCE:
		cif_fmt = cifisp_stream_find_format(stream->id, pad, NULL, &fmt->code, NULL, -1);
		if (cif_fmt)
			fmt->code = cif_fmt->mbus_code;
		else
			fmt->code = MEDIA_BUS_FMT_YUYV8_2X8;

		if (stream->id == CIF_ISP10_STREAM_MP) {
			struct cif_isp10_device *dev = container_of(stream, struct cif_isp10_device, mp_stream);

			input_fmt = dev->config.mp_config.rsz_config.input;
			if (input_fmt->pix_fmt == CIF_BAYER_SRGGB12)
				fmt->code = MEDIA_BUS_FMT_SRGGB12_1X12;
			fmt->width = clamp_t(u32, fmt->width,
					     STREAM_MIN_RSZ_OUTPUT_WIDTH,
					     STREAM_MAX_MP_RSZ_OUTPUT_WIDTH);
			fmt->height = clamp_t(u32, fmt->height,
					      STREAM_MIN_RSZ_OUTPUT_HEIGHT,
					      STREAM_MAX_MP_RSZ_OUTPUT_HEIGHT);
		} else {
			fmt->width = clamp_t(u32, fmt->width,
					     STREAM_MIN_RSZ_OUTPUT_WIDTH,
					     STREAM_MAX_SP_RSZ_OUTPUT_WIDTH);
			fmt->height = clamp_t(u32, fmt->height,
					      STREAM_MIN_RSZ_OUTPUT_HEIGHT,
					      STREAM_MAX_SP_RSZ_OUTPUT_HEIGHT);
		}
		break;
	}

	if (fmt->code == MEDIA_BUS_FMT_SRGGB12_1X12)
		fmt->colorspace = V4L2_COLORSPACE_SRGB;
	else
		fmt->colorspace = V4L2_COLORSPACE_JPEG;

	fmt->field = V4L2_FIELD_NONE;

	return cif_fmt;
}

static int cifisp_stream_subdev_set_fmt(struct v4l2_subdev *sd,
					struct v4l2_subdev_pad_config *cfg,
					struct v4l2_subdev_format *fmt)
{
	struct v4l2_mbus_framefmt *mf = &fmt->format;
	struct cif_isp10_stream *stream =
		(struct cif_isp10_stream *)v4l2_get_subdevdata(sd);
	struct cif_isp10_device *dev = sd_to_isp_dev(sd);
	struct cif_isp10_frm_fmt *input_fmt;
	struct cif_isp10_frm_fmt *output_fmt;
	const struct cif_isp10_fmt *cif_fmt;

	cif_isp10_pltfrm_pr_dbg(dev->dev, "%s:%d\n", __func__, __LINE__);
	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
		mf = __cifisp_stream_subdev_get_try_fmt(sd, cfg, fmt->pad);
		fmt->format = *mf;
		return 0;
	}

	if (((CIF_ISP10_STREAM_SP == stream->id) && (stream->state == CIF_ISP10_STATE_STREAMING)) ||
		((CIF_ISP10_STREAM_MP == stream->id) && (stream->state == CIF_ISP10_STATE_STREAMING)))
		return -EBUSY;

	cif_fmt = cifisp_stream_subdev_try_format(stream, cfg, fmt->pad, mf, fmt->which);

	if (CIF_ISP10_STREAM_SP == stream->id) {
		input_fmt = dev->config.sp_config.rsz_config.input;
		output_fmt = &dev->config.sp_config.rsz_config.output;
	} else {
		input_fmt = dev->config.mp_config.rsz_config.input;
		output_fmt = &dev->config.mp_config.rsz_config.output;
	}

	if (fmt->pad == STREAM_PAD_SINK) {
		struct v4l2_mbus_framefmt s_mf;
		input_fmt->width = mf->width;
		input_fmt->height = mf->height;
		input_fmt->defrect.left = 0;
		input_fmt->defrect.top = 0;
		input_fmt->defrect.width = input_fmt->width;
		input_fmt->defrect.height = input_fmt->height;
		input_fmt->pix_fmt = cif_fmt->cif_fmt;
		/* TODO */
		//input_fmt->pix_fmt =
		//input_fmt->quantization

		/* propagate to source pad */
		s_mf.width = input_fmt->defrect.width;
		s_mf.height = input_fmt->defrect.height;
		cif_fmt = cifisp_stream_subdev_try_format(stream, cfg, STREAM_PAD_SOURCE, &s_mf, fmt->which);
		output_fmt->width = s_mf.width;
		output_fmt->height = s_mf.height;
		output_fmt->defrect.left = 0;
		output_fmt->defrect.top = 0;
		output_fmt->defrect.width = output_fmt->width;
		output_fmt->defrect.height = output_fmt->height;
		output_fmt->pix_fmt = cif_fmt->cif_fmt;
		/* TODO */
		//output_fmt->pix_fmt =
		//output_fmt->quantization =
	} else {
		output_fmt->width = mf->width;
		output_fmt->height = mf->height;
		output_fmt->defrect.left = 0;
		output_fmt->defrect.top = 0;
		output_fmt->defrect.width = output_fmt->width;
		output_fmt->defrect.height = output_fmt->height;
		/* TODO */
		//output_fmt->pix_fmt =
		//output_fmt->quantization =
	}
	cif_isp10_pltfrm_pr_dbg(dev->dev, "%s:%d\n", __func__, __LINE__);

	return 0;
}

static int cifisp_stream_subdev_try_crop_scale(struct cif_isp10_stream *stream,
					       struct v4l2_rect *input,
					       u32 target)
{
	struct cif_isp10_frm_fmt *input_fmt;
	struct cif_isp10_frm_fmt *output_fmt;
	struct cif_isp10_device *dev = stream_to_dev(stream);
	u32 max_rsz_out_h, max_rsz_out_v;

	if (CIF_ISP10_STREAM_SP == stream->id) {
		input_fmt = dev->config.sp_config.rsz_config.input;
		output_fmt = &dev->config.sp_config.rsz_config.output;
		max_rsz_out_h = STREAM_MAX_SP_RSZ_OUTPUT_WIDTH;
		max_rsz_out_v = STREAM_MAX_SP_RSZ_OUTPUT_HEIGHT;
	} else {
		input_fmt = dev->config.mp_config.rsz_config.input;
		output_fmt = &dev->config.mp_config.rsz_config.output;
		max_rsz_out_h = STREAM_MAX_MP_RSZ_OUTPUT_WIDTH;
		max_rsz_out_v = STREAM_MAX_MP_RSZ_OUTPUT_HEIGHT;
	}

	if (target == V4L2_SEL_TGT_CROP) {
		//crop
		input->left = clamp_t(u32, input->left, 0,
				input_fmt->width - STREAM_MIN_MP_SP_INPUT_WIDTH);
		input->top = clamp_t(u32, input->top, 0,
				input_fmt->height - STREAM_MIN_MP_SP_INPUT_HEIGHT);
		input->width = clamp_t(u32, input->width, STREAM_MIN_MP_SP_INPUT_WIDTH,
				input_fmt->width - input->left);
		input->height = clamp_t(u32, input->height, STREAM_MIN_MP_SP_INPUT_HEIGHT,
				input_fmt->height - input->top);
		//TODO: should deal with align ?

		input_fmt->defrect.left = input->left;
		input_fmt->defrect.top = input->top;
		input_fmt->defrect.width = input->width;
		input_fmt->defrect.height = input->height;

		//propagate to source
		output_fmt->width = input_fmt->defrect.width;
		output_fmt->height = input_fmt->defrect.height;
		output_fmt->defrect.left = 0;
		output_fmt->defrect.top = 0;
		output_fmt->defrect.width = output_fmt->width;
		output_fmt->defrect.height = output_fmt->height;
	} else if (target == V4L2_SEL_TGT_COMPOSE) {
		//scale
		/* compose for scaling, offset must be 0 */
		input->left = 0;
		input->top = 0;
		input->width = clamp_t(u32, input->width, STREAM_MIN_RSZ_OUTPUT_WIDTH,
							  max_rsz_out_h);
		input->height = clamp_t(u32, input->height, STREAM_MIN_RSZ_OUTPUT_HEIGHT,
							  max_rsz_out_v);
		output_fmt->width = input->width;
		output_fmt->height = input->height;
		output_fmt->defrect.left = 0;
		output_fmt->defrect.top = 0;
		output_fmt->defrect.width = output_fmt->width;
		output_fmt->defrect.height = output_fmt->height;
	} else {
		return -EINVAL;
	}

	return 0;
}

static int cifisp_stream_subdev_set_selection(struct v4l2_subdev *sd,
				struct v4l2_subdev_pad_config *cfg,
				struct v4l2_subdev_selection *sel)
{
	struct cif_isp10_stream *stream =
		(struct cif_isp10_stream *)v4l2_get_subdevdata(sd);

	cif_isp10_pltfrm_pr_dbg(stream_to_dev(stream)->dev, "%s:%d\n", __func__, __LINE__);
	if (sel->target != V4L2_SEL_TGT_CROP ||
		sel->target != V4L2_SEL_TGT_COMPOSE ||
		sel->pad != STREAM_PAD_SINK)
			return -EINVAL;
	if (sel->which == V4L2_SUBDEV_FORMAT_TRY) {
		//TODO
		//v4l2_subdev_get_try_crop(sd, cfg, sel->pad);
		//v4l2_subdev_get_try_compose(sd, cfg, sel->pad);
		return 0;
	}
	cif_isp10_pltfrm_pr_dbg(stream_to_dev(stream)->dev, "%s:%d\n", __func__, __LINE__);
	return cifisp_stream_subdev_try_crop_scale(stream, &sel->r, sel->target);
}

static int cifisp_stream_subdev_get_selection(struct v4l2_subdev *sd,
				struct v4l2_subdev_pad_config *cfg,
				struct v4l2_subdev_selection *sel)
{
	struct cif_isp10_stream *stream =
		(struct cif_isp10_stream *)v4l2_get_subdevdata(sd);
	struct cif_isp10_frm_fmt *input_fmt;
	struct cif_isp10_frm_fmt *output_fmt;
	struct cif_isp10_device *dev = stream_to_dev(stream);

	cif_isp10_pltfrm_pr_dbg(dev->dev, "%s:%d\n", __func__, __LINE__);
	if (sel->pad != STREAM_PAD_SINK)
		return -EINVAL;
	if (sel->which == V4L2_SUBDEV_FORMAT_TRY) {
		//TODO
		//v4l2_subdev_get_try_crop(sd, cfg, sel->pad);
		//v4l2_subdev_get_try_compose(sd, cfg, sel->pad);
		return 0;
	}

	if (CIF_ISP10_STREAM_SP == stream->id) {
		input_fmt = dev->config.sp_config.rsz_config.input;
		output_fmt = &dev->config.sp_config.rsz_config.output;
	} else {
		input_fmt = dev->config.mp_config.rsz_config.input;
		output_fmt = &dev->config.mp_config.rsz_config.output;
	}

	switch (sel->target) {
	case V4L2_SEL_TGT_COMPOSE_BOUNDS:
		sel->r.width = output_fmt->width;
		sel->r.height = output_fmt->height;
		sel->r.left = 0;
		sel->r.top = 0;
		return 0;
	case V4L2_SEL_TGT_CROP_BOUNDS:
		sel->r.width = input_fmt->width;
		sel->r.height = input_fmt->height;
		sel->r.left = 0;
		sel->r.top = 0;
		return 0;
	case V4L2_SEL_TGT_CROP:
		sel->r = input_fmt->defrect;
		break;
	case V4L2_SEL_TGT_COMPOSE:
		sel->r = output_fmt->defrect;
		break;
	default:
		return -EINVAL;
	}

	cif_isp10_pltfrm_pr_dbg(dev->dev, "%s:%d\n", __func__, __LINE__);

	return 0;
}

static int __cifisp_stream_subdev_set_power(struct v4l2_subdev *sd, int on)
{
	//TODO: not implemented now
	return 0;
}

/*
 * called by pipeline subdev call, usually called by start_streaming callback of vb2
 */
static int __cifisp_stream_subdev_s_stream(struct v4l2_subdev *sd, int on)
{
	cif_isp10_pltfrm_pr_dbg(sd_to_isp_dev(sd)->dev, "%s:%d\n", __func__, __LINE__);
	// 1. sd to path
	// 2. get cur path state
	// 3. check steam on condition ?
	// 4. config path mi to 'on'
	cif_isp10_pltfrm_pr_dbg(sd_to_isp_dev(sd)->dev, "%s:%d\n", __func__, __LINE__);

	return 0;
}

static const struct v4l2_subdev_pad_ops cifisp_isp_stream_subdev_pad_ops = {
        .enum_mbus_code = cifisp_stream_subdev_enum_mbus_code,
        .get_selection = cifisp_stream_subdev_get_selection,
        .set_selection = cifisp_stream_subdev_set_selection,
        .get_fmt = cifisp_stream_subdev_get_fmt,
        .set_fmt = cifisp_stream_subdev_set_fmt,
};

static const struct v4l2_subdev_video_ops cifisp_isp_stream_subdev_video_ops = {
        .s_stream = __cifisp_stream_subdev_s_stream,
};

static const struct v4l2_subdev_core_ops cifisp_isp_stream_core_ops = {
        .s_power = __cifisp_stream_subdev_set_power,
};

static struct v4l2_subdev_ops cifisp_isp_stream_subdev_ops = {
        .core = &cifisp_isp_stream_core_ops,
        .video = &cifisp_isp_stream_subdev_video_ops,
        .pad = &cifisp_isp_stream_subdev_pad_ops,
};

static void cifisp_isp_stream_init_default_fmt(struct cif_isp10_stream *stream)
{
	struct cif_isp10_frm_fmt *input_fmt;
	struct cif_isp10_frm_fmt *output_fmt;
	struct cif_isp10_device *dev = stream_to_dev(stream);

	if (CIF_ISP10_STREAM_SP == stream->id) {
		dev->config.sp_config.rsz_config.input =
			&dev->config.isp_config.output;
		input_fmt = dev->config.sp_config.rsz_config.input;
		output_fmt = &dev->config.sp_config.rsz_config.output;
	} else {
		input_fmt = dev->config.mp_config.rsz_config.input;
		output_fmt = &dev->config.mp_config.rsz_config.output;
	}

	input_fmt->pix_fmt = CIF_YUV422I;
	input_fmt->width = STREAM_PATH_DEFAULT_WIDTH;
	input_fmt->height = STREAM_PATH_DEFAULT_HEIGHT;
	input_fmt->defrect.left = 0;
	input_fmt->defrect.top = 0;
	input_fmt->defrect.width = input_fmt->width;
	input_fmt->defrect.height = input_fmt->height;

	//propagate to source
	output_fmt->width = input_fmt->defrect.width;
	output_fmt->height = input_fmt->defrect.height;
	output_fmt->defrect.left = 0;
	output_fmt->defrect.top = 0;
	output_fmt->defrect.width = output_fmt->width;
	output_fmt->defrect.height = output_fmt->height;
}

static int cifisp_isp_stream_link_setup(struct media_entity *entity,
				const struct media_pad *local,
				const struct media_pad *remote, u32 flags)
{
	//TODO
	int ret = 0;
	struct v4l2_subdev *sd = media_entity_to_v4l2_subdev(entity);
	struct cif_isp10_stream *stream =
		(struct cif_isp10_stream *)v4l2_get_subdevdata(sd);
	struct cif_isp10_device *dev = stream_to_dev(stream);

	if (CIF_ISP10_STREAM_SP == stream->id) {
		if ((local->flags == STREAM_PAD_SINK) &&
			(media_entity_type(remote->entity) == MEDIA_ENT_T_V4L2_SUBDEV)) {
			dev->config.sp_config.rsz_config.input =
							&dev->config.isp_config.output;
			cif_isp10_pltfrm_pr_dbg(dev->dev, "%s:%d\n", __func__, __LINE__);
		} else {
			//TODO
		}
	}

	return ret;
}


static const struct media_entity_operations cifisp_isp_stream_subdev_media_ops = {
        .link_setup = cifisp_isp_stream_link_setup,
};

int register_stream_subdev(struct cif_isp10_stream *stream,
			   struct v4l2_device *v4l2_dev)
{
	struct cif_isp10_device *dev = stream_to_dev(stream);
	struct v4l2_subdev *sd = NULL;
	struct v4l2_subdev_ops *subdev_ops = NULL;
	const struct media_entity_operations *me_ops = NULL;
	struct cif_isp10_stream_subdev *strm_subdev = NULL;
	const char *sd_name = '\0';
	int ret;

	cif_isp10_pltfrm_pr_dbg(dev->dev, "%s:%d\n", __func__, __LINE__);
	if (stream->id == CIF_ISP10_STREAM_SP) {
		sd = &dev->sp_strm_subdev.subdev;
		strm_subdev = &dev->sp_strm_subdev;
		subdev_ops = &cifisp_isp_stream_subdev_ops;
		me_ops	= &cifisp_isp_stream_subdev_media_ops;
		sd->grp_id = GRP_ID_ISP_SP;
		sd_name = "cif_isp10_subdev_sp";
	} else if (stream->id == CIF_ISP10_STREAM_MP) {
		sd = &dev->mp_strm_subdev.subdev;
		strm_subdev = &dev->mp_strm_subdev;
		subdev_ops = &cifisp_isp_stream_subdev_ops;
		me_ops	= &cifisp_isp_stream_subdev_media_ops;
		sd->grp_id = GRP_ID_ISP_SP;
		sd_name = "cif_isp10_subdev_mp";
	} else {
		return -EFAULT;
	}
	v4l2_subdev_init(sd, subdev_ops);
	sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	snprintf(sd->name, sizeof(sd->name), sd_name);

	strm_subdev->pads[0].flags = MEDIA_PAD_FL_SINK;
	strm_subdev->pads[1].flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_init(&sd->entity, 2, strm_subdev->pads, 0);
	if (ret)
		return ret;

	//have internal ops ?
	//sd->internal_ops = &fimc_lite_subdev_internal_ops;
	sd->entity.ops = me_ops;
	sd->owner = THIS_MODULE;
	v4l2_set_subdevdata(sd, stream);

	//create pipeline ?
	//set subdev host data ?
	//v4l2_set_subdev_hostdata(sd, ep);

	ret = v4l2_device_register_subdev(v4l2_dev, sd);
	if (ret) {
		media_entity_cleanup(&sd->entity);
		v4l2_set_subdevdata(sd, NULL);
		v4l2_err(v4l2_dev, "Failed to register %s\n", sd_name);
	}

	if (false) //TODO(zyc)
		cifisp_isp_stream_init_default_fmt(stream);
	cif_isp10_pltfrm_pr_dbg(dev->dev, "%s:%d\n", __func__, __LINE__);

	return ret;
}

void unregister_stream_subdev(struct cif_isp10_stream *stream)
{
	struct cif_isp10_device *dev = stream_to_dev(stream);
	struct v4l2_subdev *sd = NULL;

	if (stream->id == CIF_ISP10_STREAM_SP)
		sd = &dev->sp_strm_subdev.subdev;
	else if (stream->id == CIF_ISP10_STREAM_MP)
		sd = &dev->mp_strm_subdev.subdev;
	else
		return;

	media_entity_cleanup(&sd->entity);
	v4l2_device_unregister_subdev(sd);
	v4l2_set_subdevdata(sd, NULL);
}
