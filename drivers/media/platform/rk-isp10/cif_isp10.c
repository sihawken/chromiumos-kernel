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

#include <linux/videodev2.h>
#include <media/videobuf2-dma-contig.h>
#include "cif_isp10_regs.h"
#include "cif_isp10.h"
#include "cif_isp10_path.h"
#include "cif_isp10_path_video.h"
#include "cif_isp10_mipiphy.h"
#include <linux/pm_runtime.h>
#include <linux/vmalloc.h>

struct cif_isp10_hw_error {
	char *name;
	unsigned int count;
	unsigned int mask;
	unsigned int type;	/* isp:0 ;mipi:1 */
};

static struct cif_isp10_hw_error cif_isp10_hw_errors[] = {
	{
	 .name = "isp_data_loss",
	 .count = 0,
	 .mask = CIF_ISP_DATA_LOSS,
	 .type = 0,
	 },
	{
	 .name = "isp_pic_size_err",
	 .count = 0,
	 .mask = CIF_ISP_PIC_SIZE_ERROR,
	 .type = 0,
	 },
	{
	 .name = "mipi_fifo_err",
	 .count = 0,
	 .mask = CIF_MIPI_SYNC_FIFO_OVFLW(1),
	 .type = 1,
	 },
	{
	 .name = "dphy_err_sot",
	 .count = 0,
	 .mask = CIF_MIPI_ERR_SOT(3),
	 .type = 1,
	 },
	{
	 .name = "dphy_err_sot_sync",
	 .count = 0,
	 .mask = CIF_MIPI_ERR_SOT_SYNC(3),
	 .type = 1,
	 },
	{
	 .name = "dphy_err_eot_sync",
	 .count = 0,
	 .mask = CIF_MIPI_ERR_EOT_SYNC(3),
	 .type = 1,
	 },
	{
	 .name = "dphy_err_ctrl",
	 .count = 0,
	 .mask = CIF_MIPI_ERR_CTRL(3),
	 .type = 1,
	 },
	{
	 .name = "csi_err_protocol",
	 .count = 0,
	 .mask = CIF_MIPI_ERR_PROTOCOL,
	 .type = 2,
	 },
	{
	 .name = "csi_err_ecc1",
	 .count = 0,
	 .mask = CIF_MIPI_ERR_ECC1,
	 .type = 2,
	 },
	{
	 .name = "csi_err_ecc2",
	 .count = 0,
	 .mask = CIF_MIPI_ERR_ECC2,
	 .type = 2,
	 },
	{
	 .name = "csi_err_cs",
	 .count = 0,
	 .mask = CIF_MIPI_ERR_CS,
	 .type = 2,
	 },
	{
	 .name = "fifo_ovf",
	 .count = 0,
	 .mask = (3 << 0),
	 .type = 2,
	 },
	{
	 .name = "isp_outform",
	 .count = 0,
	 .mask = CIF_ISP_ERR_OUTFORM_SIZE,
	 .type = 0,
	 },
	{
	 .name = "isp_stab",
	 .count = 0,
	 .mask = CIF_ISP_ERR_IS_SIZE,
	 .type = 0,
	 },
	{
	 .name = "isp_inform",
	 .count = 0,
	 .mask = CIF_ISP_ERR_INFORM_SIZE,
	 .type = 0,
	}
};

#ifndef DIV_ROUND_UP
#define DIV_ROUND_UP(x, y) (((x) + (y) - 1) / (y))
#endif

/* TODO: define the isp frame size constrains */
#define CIF_ISP_INPUT_WIDTH_MAX 	(4032)
#define CIF_ISP_INPUT_HEIGHT_MAX 	(3024)
#define CIF_ISP_INPUT_WIDTH_MIN		(32)
#define CIF_ISP_INPUT_HEIGHT_MIN	(32)
#define CIF_ISP_OUTPUT_WIDTH_MAX 	(CIF_ISP_INPUT_WIDTH_MAX)
#define CIF_ISP_OUTPUT_HEIGHT_MAX 	(CIF_ISP_INPUT_HEIGHT_MAX)
#define CIF_ISP_OUTPUT_WIDTH_MIN	(CIF_ISP_INPUT_WIDTH_MIN)
#define CIF_ISP_OUTPUT_HEIGHT_MIN	(CIF_ISP_INPUT_HEIGHT_MIN)

#define CIF_ISP_DEFAULT_WIDTH		(800)
#define CIF_ISP_DEFAULT_HEIGHT		(600)

/* Structures and Types */

/* Static Functions */
const char *cif_isp10_stream_id_string(
	enum cif_isp10_stream_id stream_id)
{
	switch (stream_id) {
	case CIF_ISP10_STREAM_SP:
		return "SP";
	case CIF_ISP10_STREAM_MP:
		return "MP";
	default:
		BUG();
		return "UNKNOWN/UNSUPPORTED";
	}
}

const char *cif_isp10_interface_string(
	enum pltfrm_cam_itf_type itf)
{
	switch (itf) {
	case PLTFRM_CAM_ITF_MIPI:
		return "MIPI";
	case PLTFRM_CAM_ITF_BT601_8:
		return "DVP_BT601_8Bit";
	case PLTFRM_CAM_ITF_BT656_8:
		return "DVP_BT656_8Bit";
	case PLTFRM_CAM_ITF_BT601_10:
		return "DVP_BT601_10Bit";
	case PLTFRM_CAM_ITF_BT656_10:
		return "DVP_BT656_10Bit";
	case PLTFRM_CAM_ITF_BT601_12:
		return "DVP_BT601_12Bit";
	case PLTFRM_CAM_ITF_BT656_12:
		return "DVP_BT656_12Bit";
	case PLTFRM_CAM_ITF_BT601_16:
		return "DVP_BT601_16Bit";
	case PLTFRM_CAM_ITF_BT656_16:
		return "DVP_BT656_16Bit";
	default:
		return "UNKNOWN/UNSUPPORTED";
	}
}

const char *cif_isp10_img_src_state_string(
	enum cif_isp10_img_src_state state)
{
	switch (state) {
	case CIF_ISP10_IMG_SRC_STATE_OFF:
		return "OFF";
	case CIF_ISP10_IMG_SRC_STATE_SW_STNDBY:
		return "SW_STNDBY";
	case CIF_ISP10_IMG_SRC_STATE_STREAMING:
		return "STREAMING";
	default:
		return "UNKNOWN/UNSUPPORTED";
	}
}

const char *cif_isp10_state_string(
	enum cif_isp10_state state)
{
	switch (state) {
	case CIF_ISP10_STATE_DISABLED:
		return "DISABLED";
	case CIF_ISP10_STATE_INACTIVE:
		return "INACTIVE";
	case CIF_ISP10_STATE_READY:
		return "READY";
	case CIF_ISP10_STATE_STREAMING:
		return "STREAMING";
	default:
		return "UNKNOWN/UNSUPPORTED";
	}
}

const char *cif_isp10_pm_state_string(
	enum cif_isp10_pm_state pm_state)
{
	switch (pm_state) {
	case CIF_ISP10_PM_STATE_OFF:
		return "OFF";
	case CIF_ISP10_PM_STATE_SW_STNDBY:
		return "STANDBY";
	case CIF_ISP10_PM_STATE_SUSPENDED:
		return "SUSPENDED";
	case CIF_ISP10_PM_STATE_STREAMING:
		return "STREAMING";
	default:
		return "UNKNOWN/UNSUPPORTED";
	}
}

const char *cif_isp10_inp_string(
	enum cif_isp10_inp inp)
{
	switch (inp) {
	case CIF_ISP10_INP_CSI:
		return "CSI";
	case CIF_ISP10_INP_CPI:
		return "CPI";
	default:
		return "UNKNOWN/UNSUPPORTED";
	}
}

enum cif_isp10_pix_fmt img_src_v4l2_subdev_pix_fmt2cif_isp10_pix_fmt(
	int img_src_pix_fmt)
{
	switch (img_src_pix_fmt) {
	case MEDIA_BUS_FMT_YUYV8_1_5X8:
	case MEDIA_BUS_FMT_YUYV8_2X8:
	case MEDIA_BUS_FMT_YUYV10_2X10:
	case MEDIA_BUS_FMT_YUYV8_1X16:
	case MEDIA_BUS_FMT_YUYV10_1X20:
		return CIF_YUV422I;
	case MEDIA_BUS_FMT_UYVY8_1_5X8:
	case MEDIA_BUS_FMT_UYVY8_2X8:
	case MEDIA_BUS_FMT_UYVY8_1X16:
		return CIF_UYV422I;
	case MEDIA_BUS_FMT_RGB565_2X8_BE:
	case MEDIA_BUS_FMT_RGB565_2X8_LE:
		return CIF_RGB565;
	case MEDIA_BUS_FMT_RGB666_1X18:
		return CIF_RGB666;
	case MEDIA_BUS_FMT_RGB888_1X24:
	case MEDIA_BUS_FMT_RGB888_2X12_BE:
	case MEDIA_BUS_FMT_RGB888_2X12_LE:
		return CIF_RGB888;
	case MEDIA_BUS_FMT_SBGGR8_1X8:
		return CIF_BAYER_SBGGR8;
	case MEDIA_BUS_FMT_SGBRG8_1X8:
		return CIF_BAYER_SGBRG8;
	case MEDIA_BUS_FMT_SGRBG8_1X8:
		return CIF_BAYER_SGRBG8;
	case MEDIA_BUS_FMT_SRGGB8_1X8:
		return CIF_BAYER_SRGGB8;
	case MEDIA_BUS_FMT_SBGGR10_ALAW8_1X8:
	case MEDIA_BUS_FMT_SBGGR10_DPCM8_1X8:
	case MEDIA_BUS_FMT_SBGGR10_2X8_PADHI_BE:
	case MEDIA_BUS_FMT_SBGGR10_2X8_PADHI_LE:
	case MEDIA_BUS_FMT_SBGGR10_2X8_PADLO_BE:
	case MEDIA_BUS_FMT_SBGGR10_2X8_PADLO_LE:
	case MEDIA_BUS_FMT_SBGGR10_1X10:
		return CIF_BAYER_SBGGR10;
	case MEDIA_BUS_FMT_SGBRG10_ALAW8_1X8:
	case MEDIA_BUS_FMT_SGBRG10_DPCM8_1X8:
	case MEDIA_BUS_FMT_SGBRG10_1X10:
		return CIF_BAYER_SGBRG10;
	case MEDIA_BUS_FMT_SGRBG10_ALAW8_1X8:
	case MEDIA_BUS_FMT_SGRBG10_DPCM8_1X8:
	case MEDIA_BUS_FMT_SGRBG10_1X10:
		return CIF_BAYER_SGRBG10;
	case MEDIA_BUS_FMT_SRGGB10_ALAW8_1X8:
	case MEDIA_BUS_FMT_SRGGB10_DPCM8_1X8:
	case MEDIA_BUS_FMT_SRGGB10_1X10:
		return CIF_BAYER_SRGGB10;
	case MEDIA_BUS_FMT_SBGGR12_1X12:
		return CIF_BAYER_SBGGR12;
	case MEDIA_BUS_FMT_SGBRG12_1X12:
		return CIF_BAYER_SGBRG12;
	case MEDIA_BUS_FMT_SGRBG12_1X12:
		return CIF_BAYER_SGRBG12;
	case MEDIA_BUS_FMT_SRGGB12_1X12:
		return CIF_BAYER_SRGGB12;
	default:
		return CIF_UNKNOWN_FORMAT;
	}
}

const char *cif_isp10_pix_fmt_string(int pixfmt)
{
	switch (pixfmt) {
	case CIF_YUV400:
		return "YUV400";
	case CIF_YUV420I:
		return "YUV420I";
	case CIF_YUV420SP:
		return "YUV420SP";
	case CIF_YUV420P:
		return "YUV420P";
	case CIF_YVU420I:
		return "YVU420I";
	case CIF_YVU420SP:
		return "YVU420SP";
	case CIF_YVU420P:
		return "YVU420P";
	case CIF_YUV422I:
		return "YUV422I";
	case CIF_YUV422SP:
		return "YUV422SP";
	case CIF_YUV422P:
		return "YUV422P";
	case CIF_YVU422I:
		return "YVU422I";
	case CIF_YVU422SP:
		return "YVU422SP";
	case CIF_YVU422P:
		return "YVU422P";
	case CIF_YUV444I:
		return "YUV444I";
	case CIF_YUV444SP:
		return "YUV444SP";
	case CIF_YUV444P:
		return "YUV444P";
	case CIF_YVU444I:
		return "YVU444I";
	case CIF_YVU444SP:
		return "YVU444SP";
	case CIF_YVU444P:
		return "YVU444SP";
	case CIF_UYV400:
		return "UYV400";
	case CIF_UYV420I:
		return "UYV420I";
	case CIF_UYV420SP:
		return "UYV420SP";
	case CIF_UYV420P:
		return "UYV420P";
	case CIF_VYU420I:
		return "VYU420I";
	case CIF_VYU420SP:
		return "VYU420SP";
	case CIF_VYU420P:
		return "VYU420P";
	case CIF_UYV422I:
		return "UYV422I";
	case CIF_UYV422SP:
		return "UYV422I";
	case CIF_UYV422P:
		return "UYV422P";
	case CIF_VYU422I:
		return "VYU422I";
	case CIF_VYU422SP:
		return "VYU422SP";
	case CIF_VYU422P:
		return "VYU422P";
	case CIF_UYV444I:
		return "UYV444I";
	case CIF_UYV444SP:
		return "UYV444SP";
	case CIF_UYV444P:
		return "UYV444P";
	case CIF_VYU444I:
		return "VYU444I";
	case CIF_VYU444SP:
		return "VYU444SP";
	case CIF_VYU444P:
		return "VYU444P";
	case CIF_RGB565:
		return "RGB565";
	case CIF_RGB666:
		return "RGB666";
	case CIF_RGB888:
		return "RGB888";
	case CIF_BAYER_SBGGR8:
		return "BAYER BGGR8";
	case CIF_BAYER_SGBRG8:
		return "BAYER GBRG8";
	case CIF_BAYER_SGRBG8:
		return "BAYER GRBG8";
	case CIF_BAYER_SRGGB8:
		return "BAYER RGGB8";
	case CIF_BAYER_SBGGR10:
		return "BAYER BGGR10";
	case CIF_BAYER_SGBRG10:
		return "BAYER GBRG10";
	case CIF_BAYER_SGRBG10:
		return "BAYER GRBG10";
	case CIF_BAYER_SRGGB10:
		return "BAYER RGGB10";
	case CIF_BAYER_SBGGR12:
		return "BAYER BGGR12";
	case CIF_BAYER_SGBRG12:
		return "BAYER GBRG12";
	case CIF_BAYER_SGRBG12:
		return "BAYER GRBG12";
	case CIF_BAYER_SRGGB12:
		return "BAYER RGGB12";
	case CIF_DATA:
		return "DATA";
	default:
		return "unknown/unsupported";
	}
}

int cif_isp10_set_pm_state(
	struct cif_isp10_device *dev,
	enum cif_isp10_pm_state pm_state)
{
	cif_isp10_pltfrm_pr_dbg(dev->dev, "%s -> %s\n",
		cif_isp10_pm_state_string(dev->pm_state),
		cif_isp10_pm_state_string(pm_state));

	if (dev->pm_state == pm_state)
		return 0;

	switch (pm_state) {
	case CIF_ISP10_PM_STATE_OFF:
	case CIF_ISP10_PM_STATE_SUSPENDED:
		if ((dev->pm_state == CIF_ISP10_PM_STATE_SW_STNDBY) ||
			(dev->pm_state == CIF_ISP10_PM_STATE_STREAMING)) {
			pm_runtime_put_sync(dev->dev);
		}
		break;
	case CIF_ISP10_PM_STATE_SW_STNDBY:
	case CIF_ISP10_PM_STATE_STREAMING:
		if ((dev->pm_state == CIF_ISP10_PM_STATE_OFF) ||
			(dev->pm_state == CIF_ISP10_PM_STATE_SUSPENDED)) {
			pm_runtime_get_sync(dev->dev);
		}
		break;
	default:
		cif_isp10_pltfrm_pr_err(dev->dev,
			"unknown or unsupported PM state %d\n", pm_state);
		return -EINVAL;
	}

	dev->pm_state = pm_state;

	return 0;
}

#if 0
static int cif_isp10_img_src_set_state(
	struct cif_isp10_device *dev,
	enum cif_isp10_img_src_state state)
{
	int ret = 0;
	//TODO(zsq)
	struct v4l2_subdev *sensor = dev->subdevs[CIF_ISP10_SD_SENSOR];
	struct v4l2_subdev *flash  = dev->subdevs[CIF_ISP10_SD_FLASH];

	cif_isp10_pltfrm_pr_dbg(dev->dev, "%s -> %s\n",
		cif_isp10_img_src_state_string(dev->img_src_state),
		cif_isp10_img_src_state_string(state));

	if (dev->img_src_state == state)
		return 0;

	switch (state) {
	case CIF_ISP10_IMG_SRC_STATE_OFF:
		// TODO(zsq) flash subdev is not ready yet.
		if (flash)
			v4l2_info(flash, "TODO: set flash sd mode\n");
		ret = v4l2_subdev_call(sensor, core, s_power, 0);
		break;
	case CIF_ISP10_IMG_SRC_STATE_SW_STNDBY:
		if (dev->img_src_state == CIF_ISP10_IMG_SRC_STATE_STREAMING) {
			ret = v4l2_subdev_call(sensor, video, s_stream, 0);
		} else {
			ret = v4l2_subdev_call(sensor, core, s_power, 1);
		}
		break;
	case CIF_ISP10_IMG_SRC_STATE_STREAMING:
		ret = v4l2_subdev_call(sensor, video, s_stream, 1);
		if (IS_ERR_VALUE(ret))
			break;
		if (dev->config.flash_mode != CIF_ISP10_FLASH_MODE_OFF) {
			// TODO(zsq) flash subdev is not ready yet.
			if (flash)
				v4l2_info(flash, "TODO: set flash sd mode\n");
		}
		break;
	default:
		break;
	}

	if (!IS_ERR_VALUE(ret))
		dev->img_src_state = state;
	else
		cif_isp10_pltfrm_pr_err(dev->dev,
			"failed with err %d\n", ret);

	return ret;
}
#endif


//TODO(zsq) why CIF_* formats?
static int cif_isp10_pix_fmt2img_src_v4l2_subdev_pix_fmt(
	enum cif_isp10_pix_fmt cif_isp10_pix_fmt)
{
	switch (cif_isp10_pix_fmt) {
	case CIF_YUV422I:
		return MEDIA_BUS_FMT_YUYV8_2X8;
	case CIF_UYV422I:
		return MEDIA_BUS_FMT_UYVY8_2X8;
	case CIF_RGB565:
		return MEDIA_BUS_FMT_RGB565_2X8_LE;
	case CIF_RGB666:
		return MEDIA_BUS_FMT_RGB666_1X18;
	case CIF_RGB888:
		return MEDIA_BUS_FMT_RGB888_1X24;
	case CIF_BAYER_SBGGR8:
		return MEDIA_BUS_FMT_SBGGR8_1X8;
	case CIF_BAYER_SGBRG8:
		return MEDIA_BUS_FMT_SGBRG8_1X8;
	case CIF_BAYER_SGRBG8:
		return MEDIA_BUS_FMT_SGRBG8_1X8;
	case CIF_BAYER_SRGGB8:
		return MEDIA_BUS_FMT_SRGGB8_1X8;
	case CIF_BAYER_SBGGR10:
		return MEDIA_BUS_FMT_SBGGR10_1X10;
	case CIF_BAYER_SGBRG10:
		return MEDIA_BUS_FMT_SGBRG10_1X10;
	case CIF_BAYER_SGRBG10:
		return MEDIA_BUS_FMT_SGRBG10_1X10;
	case CIF_BAYER_SRGGB10:
		return MEDIA_BUS_FMT_SRGGB10_1X10;
	case CIF_BAYER_SBGGR12:
		return MEDIA_BUS_FMT_SBGGR12_1X12;
	case CIF_BAYER_SGBRG12:
		return MEDIA_BUS_FMT_SGBRG12_1X12;
	case CIF_BAYER_SGRBG12:
		return MEDIA_BUS_FMT_SGRBG12_1X12;
	case CIF_BAYER_SRGGB12:
		return MEDIA_BUS_FMT_SRGGB12_1X12;
	default:
		return -EINVAL;
	}
}

int cif_isp10_subdev_s_strm_fmt(struct v4l2_subdev *subdev,
				struct cif_isp10_strm_fmt *strm_fmt)
{
	int ret = 0;
	struct v4l2_subdev_format format;

	format.which = V4L2_SUBDEV_FORMAT_ACTIVE;
	format.format.code = cif_isp10_pix_fmt2img_src_v4l2_subdev_pix_fmt(
		strm_fmt->frm_fmt.pix_fmt);
	format.format.width = strm_fmt->frm_fmt.width;
	format.format.height = strm_fmt->frm_fmt.height;
	ret = v4l2_subdev_call(subdev, pad, set_fmt, NULL, &format);
	if (IS_ERR_VALUE(ret))
		goto err;
	return 0;
err:
	pr_err("img_src.%s ERR: failed with error %d\n", __func__, ret);
	return ret;
}

/*
 * This should only be called when configuring CIF
 * or at the frame end interrupt
 */
static void cif_isp10_config_ism(struct cif_isp10_device *dev, bool async)
{
	const struct cif_isp10_ism_config *pconfig =
		&dev->config.isp_config.ism_config;

	if (pconfig->ism_en) {
		cif_isp10_pltfrm_pr_dbg(dev->dev, "%dx%d -> %dx%d@(%d,%d)\n",
			dev->isp_dev.input_width,
			dev->isp_dev.input_height,
			pconfig->ism_params.h_size,
			pconfig->ism_params.v_size,
			pconfig->ism_params.h_offs,
			pconfig->ism_params.v_offs);
		cif_iowrite32(pconfig->ism_params.recenter,
			dev->config.base_addr + CIF_ISP_IS_RECENTER);
		cif_iowrite32(pconfig->ism_params.max_dx,
			dev->config.base_addr + CIF_ISP_IS_MAX_DX);
		cif_iowrite32(pconfig->ism_params.max_dy,
			dev->config.base_addr + CIF_ISP_IS_MAX_DY);
		cif_iowrite32(pconfig->ism_params.displace,
			dev->config.base_addr + CIF_ISP_IS_DISPLACE);
		cif_iowrite32(pconfig->ism_params.h_offs,
			dev->config.base_addr + CIF_ISP_IS_H_OFFS);
		cif_iowrite32(pconfig->ism_params.v_offs,
			dev->config.base_addr + CIF_ISP_IS_V_OFFS);
		cif_iowrite32(pconfig->ism_params.h_size,
			dev->config.base_addr + CIF_ISP_IS_H_SIZE);
		cif_iowrite32(pconfig->ism_params.v_size,
			dev->config.base_addr + CIF_ISP_IS_V_SIZE);
		cif_iowrite32OR(1,
			dev->config.base_addr + CIF_ISP_IS_CTRL);
		dev->config.isp_config.output.width =
			dev->config.isp_config.ism_config.ism_params.h_size;
		dev->config.isp_config.output.height =
			dev->config.isp_config.ism_config.ism_params.v_size;
	} else {
		cif_iowrite32(pconfig->ism_params.recenter,
			dev->config.base_addr + CIF_ISP_IS_RECENTER);
		cif_iowrite32(pconfig->ism_params.max_dx,
			dev->config.base_addr + CIF_ISP_IS_MAX_DX);
		cif_iowrite32(pconfig->ism_params.max_dy,
			dev->config.base_addr + CIF_ISP_IS_MAX_DY);
		cif_iowrite32(pconfig->ism_params.displace,
			dev->config.base_addr + CIF_ISP_IS_DISPLACE);
		cif_iowrite32(0,
			dev->config.base_addr + CIF_ISP_IS_H_OFFS);
		cif_iowrite32(0,
			dev->config.base_addr + CIF_ISP_IS_V_OFFS);
		cif_iowrite32(dev->config.isp_config.output.width,
			dev->config.base_addr + CIF_ISP_IS_H_SIZE);
		cif_iowrite32(dev->config.isp_config.output.height,
			dev->config.base_addr + CIF_ISP_IS_V_SIZE);
		cif_iowrite32(0,
			dev->config.base_addr + CIF_ISP_IS_CTRL);
	}

	if (async)
		cif_iowrite32OR(CIF_ISP_CTRL_ISP_CFG_UPD,
			dev->config.base_addr + CIF_ISP_CTRL);

	cif_isp10_pltfrm_pr_dbg(dev->dev,
		"\n  ISP_IS_H_OFFS %d/%d\n"
		"  ISP_IS_V_OFFS %d/%d\n"
		"  ISP_IS_H_SIZE %d/%d\n"
		"  ISP_IS_V_SIZE %d/%d\n"
		"  ISP_IS_RECENTER 0x%08x\n"
		"  ISP_IS_MAX_DX %d\n"
		"  ISP_IS_MAX_DY %d\n"
		"  ISP_IS_DISPLACE 0x%08x\n"
		"  ISP_IS_CTRL 0x%08x\n",
		cif_ioread32(dev->config.base_addr +
			CIF_ISP_IS_H_OFFS),
		cif_ioread32(dev->config.base_addr +
			CIF_ISP_IS_H_OFFS_SHD),
		cif_ioread32(dev->config.base_addr +
			CIF_ISP_IS_V_OFFS),
		cif_ioread32(dev->config.base_addr +
			CIF_ISP_IS_V_OFFS_SHD),
		cif_ioread32(dev->config.base_addr +
			CIF_ISP_IS_H_SIZE),
		cif_ioread32(dev->config.base_addr +
			CIF_ISP_IS_H_SIZE_SHD),
		cif_ioread32(dev->config.base_addr +
			CIF_ISP_IS_V_SIZE),
		cif_ioread32(dev->config.base_addr +
			CIF_ISP_IS_V_SIZE_SHD),
		cif_ioread32(dev->config.base_addr +
			CIF_ISP_IS_RECENTER),
		cif_ioread32(dev->config.base_addr +
			CIF_ISP_IS_MAX_DX),
		cif_ioread32(dev->config.base_addr +
			CIF_ISP_IS_MAX_DY),
		cif_ioread32(dev->config.base_addr +
			CIF_ISP_IS_DISPLACE),
		cif_ioread32(dev->config.base_addr +
			CIF_ISP_IS_CTRL));
}

#if 0
static int cif_isp10_config_img_src(struct cif_isp10_device *dev)
{
	int ret = 0;
	//TODO(zsq)
	//struct v4l2_subdev *sensor = dev->subdevs[CIF_ISP10_SD_SENSOR];

	cif_isp10_pltfrm_pr_dbg(dev->dev, "\n");

	ret = cif_isp10_img_src_set_state(dev,
		CIF_ISP10_IMG_SRC_STATE_SW_STNDBY);
	if (IS_ERR_VALUE(ret))
		goto err;

	if (!dev->sp_stream.updt_cfg && !dev->mp_stream.updt_cfg)
		return 0;

	/* TODO(zsq) Make it right
	ret = v4l2_subdev_call(sensor, core, ioctl,
			       PLTFRM_CIFCAM_G_ITF_CFG,
			       &dev->config.cam_itf);
	if (IS_ERR_VALUE(ret))
		goto err;
	*/
	dev->config.cam_itf.type = PLTFRM_CAM_ITF_MIPI;
	dev->config.cam_itf.cfg.mipi.dphy_index = 0;
	dev->config.cam_itf.cfg.mipi.vc = 0;
	dev->config.cam_itf.cfg.mipi.nb_lanes = 2;
	dev->config.cam_itf.cfg.mipi.bit_rate = 840;

	//TODO(zsq) SENSOR_MODE_DATA is deleted
	cif_isp10_pltfrm_pr_dbg(dev->dev,
		"cam_itf: (type: 0x%x, dphy: %d, vc: %d, nb_lanes: %d, bitrate: %d)",
		dev->config.cam_itf.type,
		dev->config.cam_itf.cfg.mipi.dphy_index,
		dev->config.cam_itf.cfg.mipi.vc,
		dev->config.cam_itf.cfg.mipi.nb_lanes,
		dev->config.cam_itf.cfg.mipi.bit_rate);
	return 0;
err:
	cif_isp10_pltfrm_pr_err(dev->dev,
		"failed with error %d\n", ret);
	return ret;
}
#endif

static int cif_isp10_config_isp(
	struct cif_isp10_device *dev)
{
	int ret = 0;
	u32 yuv_seq = 0;
	u32 bpp;
	u32 isp_input_sel = 0;
	u32 isp_bayer_pat = 0;
	u32 acq_mult = 1;
	u32 irq_mask = 0;
	u32 signal = 0;
	enum cif_isp10_pix_fmt in_pix_fmt;
	struct cif_isp10_frm_fmt *output;
	struct pltfrm_cam_itf *cam_itf;

	cif_iowrite32OR(CIF_ICCL_ISP_CLK,
		dev->config.base_addr + CIF_ICCL);

	in_pix_fmt = dev->config.isp_config.input.pix_fmt;

	output = &dev->config.isp_config.output;
	cam_itf = &dev->config.cam_itf;

	if (CIF_ISP10_PIX_FMT_IS_RAW_BAYER(in_pix_fmt)) {
		if (!dev->config.mi_config.raw_enable) {
			if ((dev->cif_streamon_cnt > 0) &&
			   ((dev->mp_stream.state == 
			    CIF_ISP10_STATE_STREAMING) ||
			    (dev->sp_stream.state ==
			    CIF_ISP10_STATE_STREAMING))) {
				if (dev->config.mi_config.mp.output.
					quantization !=
					dev->config.mi_config.sp.output.
					quantization) {
					cif_isp10_pltfrm_pr_err(dev->dev,
						"colorspace quantization (mp: %d, sp: %d) is not support!\n",
						dev->
						config.mi_config.mp.output.
						quantization,
						dev->
						config.mi_config.sp.output.
						quantization);
				}
			}

			if (dev->sp_stream.state == CIF_ISP10_STATE_STREAMING) {
				output->quantization =
				dev->config.mi_config.sp.output.quantization;
			}

			if (dev->mp_stream.state == CIF_ISP10_STATE_STREAMING) {
				output->quantization =
				dev->config.mi_config.sp.output.quantization;
			}

			cif_iowrite32(0xc,
				dev->config.base_addr + CIF_ISP_DEMOSAIC);

			if (PLTFRM_CAM_ITF_IS_BT656(dev->config.cam_itf.type)) {
				cif_iowrite32(
					CIF_ISP_CTRL_ISP_MODE_BAYER_ITU656,
					dev->config.base_addr + CIF_ISP_CTRL);
			} else {
				cif_iowrite32(
					CIF_ISP_CTRL_ISP_MODE_BAYER_ITU601,
					dev->config.base_addr + CIF_ISP_CTRL);
			}
		} else {
			if (PLTFRM_CAM_ITF_IS_BT656(dev->config.cam_itf.type)) {
				cif_iowrite32(
					CIF_ISP_CTRL_ISP_MODE_RAW_PICT_ITU656,
					dev->config.base_addr + CIF_ISP_CTRL);
			} else {
				cif_iowrite32(CIF_ISP_CTRL_ISP_MODE_RAW_PICT,
					dev->config.base_addr + CIF_ISP_CTRL);
			}
		}

		bpp = CIF_ISP10_PIX_FMT_GET_BPP(in_pix_fmt);
		if (bpp == 8) {
			isp_input_sel = CIF_ISP_ACQ_PROP_IN_SEL_8B_MSB;
		} else if (bpp == 10) {
			isp_input_sel = CIF_ISP_ACQ_PROP_IN_SEL_10B_MSB;
		} else if (bpp == 12) {
			isp_input_sel = CIF_ISP_ACQ_PROP_IN_SEL_12B;
		} else {
			cif_isp10_pltfrm_pr_err(dev->dev,
				"%d bits per pixel not supported\n", bpp);
			ret = -EINVAL;
			goto err;
		}
		if (CIF_ISP10_PIX_FMT_BAYER_PAT_IS_BGGR(in_pix_fmt)) {
			isp_bayer_pat = CIF_ISP_ACQ_PROP_BAYER_PAT_BGGR;
		} else if (CIF_ISP10_PIX_FMT_BAYER_PAT_IS_GBRG(in_pix_fmt)) {
			isp_bayer_pat = CIF_ISP_ACQ_PROP_BAYER_PAT_GBRG;
		} else if (CIF_ISP10_PIX_FMT_BAYER_PAT_IS_GRBG(in_pix_fmt)) {
			isp_bayer_pat = CIF_ISP_ACQ_PROP_BAYER_PAT_GRBG;
		} else if (CIF_ISP10_PIX_FMT_BAYER_PAT_IS_RGGB(in_pix_fmt)) {
			isp_bayer_pat = CIF_ISP_ACQ_PROP_BAYER_PAT_RGGB;
		} else {
			cif_isp10_pltfrm_pr_err(dev->dev,
				"BAYER pattern not supported\n");
			ret = -EINVAL;
			goto err;
		}
	} else if (CIF_ISP10_PIX_FMT_IS_YUV(in_pix_fmt)) {
		acq_mult = 2;
		if (PLTFRM_CAM_ITF_IS_MIPI(dev->config.cam_itf.type)) {
			isp_input_sel = CIF_ISP_ACQ_PROP_IN_SEL_12B;
			cif_iowrite32(CIF_ISP_CTRL_ISP_MODE_ITU601,
				      dev->config.base_addr + CIF_ISP_CTRL);
		} else if (PLTFRM_CAM_ITF_IS_DVP( dev->config.cam_itf.type)) {
			if (PLTFRM_CAM_ITF_IS_BT656(dev->config.cam_itf.type)) {
				cif_iowrite32(CIF_ISP_CTRL_ISP_MODE_ITU656,
					dev->config.base_addr + CIF_ISP_CTRL);
			} else {
				cif_iowrite32(CIF_ISP_CTRL_ISP_MODE_ITU601,
					dev->config.base_addr + CIF_ISP_CTRL);
			}

			switch (PLTFRM_CAM_ITF_DVP_BW(dev->config.cam_itf.type)) {
			case 8:
				isp_input_sel =
				CIF_ISP_ACQ_PROP_IN_SEL_8B_ZERO;
				break;
			case 10:
				isp_input_sel =
				CIF_ISP_ACQ_PROP_IN_SEL_10B_ZERO;
				break;
			case 12:
				isp_input_sel =
				CIF_ISP_ACQ_PROP_IN_SEL_12B;
				break;
			default:
				cif_isp10_pltfrm_pr_err(dev->dev,
					"%s isn't support for cif isp10\n",
					cif_isp10_interface_string(
					dev->config.cam_itf.type));
				break;
			}
		} else {
			cif_isp10_pltfrm_pr_err(dev->dev,
				"%s isn't support for cif isp10\n",
				cif_isp10_interface_string(
				dev->config.cam_itf.type));
		}
		/*
		 * ISP DATA LOSS is only meaningful
		 * when input is not DMA
		 */
		irq_mask |= CIF_ISP_DATA_LOSS;

		if (CIF_ISP10_PIX_FMT_YUV_IS_YC_SWAPPED(in_pix_fmt)) {
			yuv_seq = CIF_ISP_ACQ_PROP_CBYCRY;
			cif_isp10_pix_fmt_set_yc_swapped(output->pix_fmt, 0);
		} else if (CIF_ISP10_PIX_FMT_YUV_IS_UV_SWAPPED(in_pix_fmt)) {
			yuv_seq = CIF_ISP_ACQ_PROP_YCRYCB;
		} else {
			yuv_seq = CIF_ISP_ACQ_PROP_YCBYCR;
		}
	} else {
		cif_isp10_pltfrm_pr_err(dev->dev,
			"format %s not supported\n",
			cif_isp10_pix_fmt_string(in_pix_fmt));
		ret = -EINVAL;
		goto err;
	}

	/* Set up input acquisition properties*/
	if (PLTFRM_CAM_ITF_IS_DVP(cam_itf->type)) {
		signal =
			((cam_itf->cfg.dvp.pclk == PLTFRM_CAM_SDR_POS_EDG) ?
			CIF_ISP_ACQ_PROP_POS_EDGE : CIF_ISP_ACQ_PROP_NEG_EDGE);

		if (PLTFRM_CAM_ITF_IS_BT601(cam_itf->type)) {
			signal |=
				(cam_itf->cfg.dvp.vsync ==
				PLTFRM_CAM_SIGNAL_HIGH_LEVEL) ?
				CIF_ISP_ACQ_PROP_VSYNC_HIGH :
				CIF_ISP_ACQ_PROP_VSYNC_LOW;

			signal |=
				(cam_itf->cfg.dvp.hsync ==
				PLTFRM_CAM_SIGNAL_HIGH_LEVEL) ?
				CIF_ISP_ACQ_PROP_HSYNC_HIGH :
				CIF_ISP_ACQ_PROP_HSYNC_LOW;

		} else {
			signal |= CIF_ISP_ACQ_PROP_HSYNC_HIGH |
					CIF_ISP_ACQ_PROP_VSYNC_HIGH;
		}
	} else {
		signal = CIF_ISP_ACQ_PROP_NEG_EDGE |
			      CIF_ISP_ACQ_PROP_HSYNC_HIGH |
			      CIF_ISP_ACQ_PROP_VSYNC_HIGH;
	}

	cif_iowrite32(signal |
			      yuv_seq |
			      CIF_ISP_ACQ_PROP_FIELD_SEL_ALL |
			      isp_input_sel |
			      isp_bayer_pat |
			      (0 << 20),  /* input_selection_no_app */
			      dev->config.base_addr + CIF_ISP_ACQ_PROP);
	cif_iowrite32(0,
		dev->config.base_addr + CIF_ISP_ACQ_NR_FRAMES);

	/* Acquisition Size */
	cif_iowrite32(dev->config.isp_config.input.defrect.left,
		dev->config.base_addr + CIF_ISP_ACQ_H_OFFS);
	cif_iowrite32(dev->config.isp_config.input.defrect.top,
		dev->config.base_addr + CIF_ISP_ACQ_V_OFFS);
	cif_iowrite32(
		acq_mult * dev->config.isp_config.input.defrect.width,
		dev->config.base_addr + CIF_ISP_ACQ_H_SIZE);
	cif_iowrite32(
		dev->config.isp_config.input.defrect.height,
		dev->config.base_addr + CIF_ISP_ACQ_V_SIZE);

	cif_iowrite32(output->defrect.top,
		dev->config.base_addr + CIF_ISP_OUT_V_OFFS);
	cif_iowrite32(output->defrect.left,
		dev->config.base_addr + CIF_ISP_OUT_H_OFFS);
	cif_iowrite32(output->width,
		dev->config.base_addr + CIF_ISP_OUT_H_SIZE);
	cif_iowrite32(output->height,
		dev->config.base_addr + CIF_ISP_OUT_V_SIZE);

	dev->isp_dev.input_width =
		dev->config.isp_config.input.defrect.width;
	dev->isp_dev.input_height =
		dev->config.isp_config.input.defrect.height;

	/* interrupt mask */
	irq_mask |=
		CIF_ISP_FRAME |
		CIF_ISP_PIC_SIZE_ERROR |
		CIF_ISP_FRAME_IN |
		CIF_ISP_V_START;
	cif_iowrite32(irq_mask,
		dev->config.base_addr + CIF_ISP_IMSC);

	if (!dev->config.mi_config.raw_enable)
		cifisp_configure_isp(&dev->isp_dev,
			in_pix_fmt,
			output->quantization);
	else
		cifisp_disable_isp(&dev->isp_dev);

	cif_isp10_pltfrm_pr_dbg(
		dev->dev,
		"\n  ISP_CTRL 0x%08x\n"
		"  ISP_IMSC 0x%08x\n"
		"  ISP_ACQ_PROP 0x%08x\n"
		"  ISP_ACQ %dx%d@(%d,%d)\n"
		"  ISP_OUT %dx%d@(%d,%d)\n"
		"  ISP_IS %dx%d@(%d,%d)\n",
		cif_ioread32(dev->config.base_addr + CIF_ISP_CTRL),
		cif_ioread32(dev->config.base_addr + CIF_ISP_IMSC),
		cif_ioread32(dev->config.base_addr + CIF_ISP_ACQ_PROP),
		cif_ioread32(dev->config.base_addr + CIF_ISP_ACQ_H_SIZE),
		cif_ioread32(dev->config.base_addr + CIF_ISP_ACQ_V_SIZE),
		cif_ioread32(dev->config.base_addr + CIF_ISP_ACQ_H_OFFS),
		cif_ioread32(dev->config.base_addr + CIF_ISP_ACQ_V_OFFS),
		cif_ioread32(dev->config.base_addr + CIF_ISP_OUT_H_SIZE),
		cif_ioread32(dev->config.base_addr + CIF_ISP_OUT_V_SIZE),
		cif_ioread32(dev->config.base_addr + CIF_ISP_OUT_H_OFFS),
		cif_ioread32(dev->config.base_addr + CIF_ISP_OUT_V_OFFS),
		cif_ioread32(dev->config.base_addr + CIF_ISP_IS_H_SIZE),
		cif_ioread32(dev->config.base_addr + CIF_ISP_IS_V_SIZE),
		cif_ioread32(dev->config.base_addr + CIF_ISP_IS_H_OFFS),
		cif_ioread32(dev->config.base_addr + CIF_ISP_IS_V_OFFS));

	return 0;
err:
	cif_isp10_pltfrm_pr_err(dev->dev,
		"failed with error %d\n", ret);
	return ret;
}

static int cif_isp10_config_mipi(
	struct cif_isp10_device *dev)
{
	int ret = 0;
	u32 data_type;
	u32 mipi_ctrl;
	u32 shutdown_lanes;
	u32 i;
	enum cif_isp10_pix_fmt in_pix_fmt;

	if (!CIF_ISP10_INP_IS_MIPI(dev->config.input_sel)) {
		cif_iowrite32AND(~CIF_ICCL_MIPI_CLK,
			dev->config.base_addr + CIF_ICCL);
		cif_isp10_pltfrm_pr_dbg(NULL,
			"MIPI disabled\n");
		return 0;
	}
	cif_iowrite32OR(CIF_ICCL_MIPI_CLK,
		dev->config.base_addr + CIF_ICCL);

	in_pix_fmt = dev->config.isp_config.input.pix_fmt;

	cif_isp10_pltfrm_pr_dbg(dev->dev,
		"input %s, vc = %d, nb_lanes = %d\n",
		cif_isp10_inp_string(dev->config.input_sel),
		dev->config.cam_itf.cfg.mipi.vc,
		dev->config.cam_itf.cfg.mipi.nb_lanes);

	if ((dev->config.cam_itf.cfg.mipi.nb_lanes == 0) ||
		(dev->config.cam_itf.cfg.mipi.nb_lanes > 4)) {
		cif_isp10_pltfrm_pr_err(dev->dev,
			"invalid number (%d) of MIPI lanes, valid range is [1..4]\n",
			dev->config.cam_itf.cfg.mipi.nb_lanes);
		ret = -EINVAL;
		goto err;
	}

	shutdown_lanes = 0x00;
	for (i = 0; i < dev->config.cam_itf.cfg.mipi.nb_lanes; i++)
		shutdown_lanes |= (1 << i);

	mipi_ctrl =
		CIF_MIPI_CTRL_NUM_LANES(
			dev->config.cam_itf.cfg.mipi.nb_lanes - 1) |
		CIF_MIPI_CTRL_ERR_SOT_HS_ENA |
		CIF_MIPI_CTRL_ERR_SOT_SYNC_HS_SKIP |
		CIF_MIPI_CTRL_SHUTDOWNLANES(0xf) |
		CIF_MIPI_CTRL_ERR_SOT_SYNC_HS_ENA |
		CIF_MIPI_CTRL_ERR_SOT_HS_ENA |
		CIF_MIPI_CTRL_CLOCKLANE_ENA;

	cif_iowrite32(mipi_ctrl,
		dev->config.base_addr + CIF_MIPI_CTRL);

	cif_iowrite32(mipi_ctrl | 0xf << 8, //TODO(zsq): for phy0/phy1, shutdown lanes is different?
		dev->config.base_addr + CIF_MIPI_CTRL);

	/* Configure Data Type and Virtual Channel */
	if (CIF_ISP10_PIX_FMT_IS_YUV(in_pix_fmt)) {
		if ((CIF_ISP10_PIX_FMT_YUV_GET_X_SUBS(in_pix_fmt) == 2) &&
			(CIF_ISP10_PIX_FMT_YUV_GET_Y_SUBS(in_pix_fmt) == 2) &&
			(CIF_ISP10_PIX_FMT_GET_BPP(in_pix_fmt) == 12))
			data_type = CSI2_DT_YUV420_8b;
		else if ((CIF_ISP10_PIX_FMT_YUV_GET_X_SUBS(in_pix_fmt) == 2) &&
			(CIF_ISP10_PIX_FMT_YUV_GET_Y_SUBS(in_pix_fmt) == 2) &&
			(CIF_ISP10_PIX_FMT_GET_BPP(in_pix_fmt) == 15))
			data_type = CSI2_DT_YUV420_10b;
		else if ((CIF_ISP10_PIX_FMT_YUV_GET_X_SUBS(in_pix_fmt) == 2) &&
			(CIF_ISP10_PIX_FMT_YUV_GET_Y_SUBS(in_pix_fmt) == 4) &&
			(CIF_ISP10_PIX_FMT_GET_BPP(in_pix_fmt) == 16))
			data_type = CSI2_DT_YUV422_8b;
		else if ((CIF_ISP10_PIX_FMT_YUV_GET_X_SUBS(in_pix_fmt) == 2) &&
			(CIF_ISP10_PIX_FMT_YUV_GET_Y_SUBS(in_pix_fmt) == 4) &&
			(CIF_ISP10_PIX_FMT_GET_BPP(in_pix_fmt) == 20))
			data_type = CSI2_DT_YUV422_10b;
		else {
			cif_isp10_pltfrm_pr_err(dev->dev,
				"unsupported format %s\n",
				cif_isp10_pix_fmt_string(in_pix_fmt));
			ret = -EINVAL;
			goto err;
		}
	} else if (CIF_ISP10_PIX_FMT_IS_RAW_BAYER(in_pix_fmt)) {
		if (CIF_ISP10_PIX_FMT_GET_BPP(in_pix_fmt) == 8) {
			data_type = CSI2_DT_RAW8;
		} else if (CIF_ISP10_PIX_FMT_GET_BPP(in_pix_fmt) == 10) {
			data_type = CSI2_DT_RAW10;
		} else if (CIF_ISP10_PIX_FMT_GET_BPP(in_pix_fmt) == 12) {
			data_type = CSI2_DT_RAW12;
		} else {
			cif_isp10_pltfrm_pr_err(dev->dev,
				"unsupported format %s\n",
				cif_isp10_pix_fmt_string(in_pix_fmt));
			ret = -EINVAL;
			goto err;
		}
	} else if (in_pix_fmt == CIF_RGB565) {
		data_type = CSI2_DT_RGB565;
	} else if (in_pix_fmt == CIF_RGB666) {
		data_type = CSI2_DT_RGB666;
	} else if (in_pix_fmt == CIF_RGB888) {
		data_type = CSI2_DT_RGB888;
	} else {
		cif_isp10_pltfrm_pr_err(dev->dev,
			"unsupported format %s\n",
			cif_isp10_pix_fmt_string(in_pix_fmt));
		ret = -EINVAL;
		goto err;
	}

	cif_iowrite32(
		CIF_MIPI_DATA_SEL_DT(data_type) |
		CIF_MIPI_DATA_SEL_VC(
			dev->config.cam_itf.cfg.mipi.vc),
		dev->config.base_addr + CIF_MIPI_IMG_DATA_SEL);

	/* Enable MIPI interrupts */
	cif_iowrite32(~0,
		dev->config.base_addr + CIF_MIPI_ICR);
	/*
	 * Disable CIF_MIPI_ERR_DPHY interrupt here temporary for
	 * isp bus may be dead when switch isp.
	 */
	cif_iowrite32(
		CIF_MIPI_FRAME_END |
		CIF_MIPI_ERR_CSI |
		CIF_MIPI_ERR_DPHY |
		CIF_MIPI_SYNC_FIFO_OVFLW(3) |
		CIF_MIPI_ADD_DATA_OVFLW,
		dev->config.base_addr + CIF_MIPI_IMSC);

	cif_isp10_pltfrm_pr_dbg(dev->dev,
		"\n  MIPI_CTRL 0x%08x\n"
		"  MIPI_IMG_DATA_SEL 0x%08x\n"
		"  MIPI_STATUS 0x%08x\n"
		"  MIPI_IMSC 0x%08x\n",
		cif_ioread32(dev->config.base_addr + CIF_MIPI_CTRL),
		cif_ioread32(dev->config.base_addr + CIF_MIPI_IMG_DATA_SEL),
		cif_ioread32(dev->config.base_addr + CIF_MIPI_STATUS),
		cif_ioread32(dev->config.base_addr + CIF_MIPI_IMSC));

	return 0;
err:
	cif_isp10_pltfrm_pr_err(dev->dev,
		"failed with error %d\n", ret);
	return ret;
}


static int cif_isp10_config_path(struct cif_isp10_device *dev)
{
	u32 dpcl = cif_ioread32(dev->config.base_addr + CIF_VI_DPCL);

	cif_isp10_pltfrm_pr_dbg(dev->dev, "\n");

	/* if_sel */
	if (PLTFRM_CAM_ITF_IS_DVP(dev->config.cam_itf.type)) {
		dpcl |= CIF_VI_DPCL_IF_SEL_PARALLEL;
	} else if (PLTFRM_CAM_ITF_IS_MIPI(dev->config.cam_itf.type)) {
		dpcl |= CIF_VI_DPCL_IF_SEL_MIPI;
	} else {
		cif_isp10_pltfrm_pr_err(dev->dev,
			"Sensor Interface: 0x%x isn't support\n",
			dev->config.cam_itf.type);
		return -EINVAL;
	}

	/* chan_mode */
	/* move to cif_isp10_config_stream_path */
	#if 0
	if (stream_ids & CIF_ISP10_STREAM_SP)
		dpcl |= CIF_VI_DPCL_CHAN_MODE_SP;

	if (stream_ids & CIF_ISP10_STREAM_MP) {
		dpcl |= CIF_VI_DPCL_CHAN_MODE_MP;
		dpcl |= CIF_VI_DPCL_MP_MUX_MRSZ_MI;
	}
	#endif
	cif_iowrite32(dpcl,
		dev->config.base_addr + CIF_VI_DPCL);

	cif_isp10_pltfrm_pr_dbg(dev->dev, "CIF_DPCL 0x%08x\n", dpcl);

	return 0;
}

static void cif_isp10_config_clk(
	struct cif_isp10_device *dev)
{
	cif_iowrite32(CIF_CCL_CIF_CLK_ENA,
		dev->config.base_addr + CIF_CCL);
	cif_iowrite32(0x0000187B, dev->config.base_addr + CIF_ICCL);

	cif_isp10_pltfrm_pr_dbg(dev->dev,
		"\n  CIF_CCL 0x%08x\n"
		"  CIF_ICCL 0x%08x\n",
		cif_ioread32(dev->config.base_addr + CIF_CCL),
		cif_ioread32(dev->config.base_addr + CIF_ICCL));
}

static int cif_isp10_config_cif(struct cif_isp10_device *dev)
{
	int ret = 0;
	u32 cif_id;

	cif_isp10_pltfrm_pr_dbg(dev->dev,
		"PM state = %s, SP state = %s, MP state = %s\n",
		cif_isp10_pm_state_string(dev->pm_state),
		cif_isp10_state_string(dev->sp_stream.state),
		cif_isp10_state_string(dev->mp_stream.state));

	cif_isp10_pltfrm_rtrace_printf(NULL,
		"start configuring CIF...\n");

	//ret = cif_isp10_set_pm_state(dev,
	//	CIF_ISP10_PM_STATE_SW_STNDBY);
	//if (IS_ERR_VALUE(ret))
	//	goto err;

	cif_id = cif_ioread32(dev->config.base_addr + CIF_VI_ID);
	dev->config.out_of_buffer_stall =
			CIF_ISP10_ALWAYS_STALL_ON_NO_BUFS;

	cif_isp10_pltfrm_pr_dbg(dev->dev,
		"CIF_ID 0x%08x\n", cif_id);

	/*
	 * Cancel isp reset internal here temporary for
	 * isp bus may be dead when switch isp.
	 */
	/*
	 * cif_iowrite32(CIF_IRCL_CIF_SW_RST,
	 * dev->config.base_addr + CIF_IRCL);
	 */

	/* Decide when to switch to asynchronous mode */
	/*
	 * TODO: remove dev->isp_dev.ycflt_en check for
	 * HW with the scaler fix.
	 */
	dev->config.mi_config.async_updt = CIF_ISP10_ALWAYS_ASYNC;
	if (dev->config.isp_config.ism_config.ism_en)
		dev->config.mi_config.async_updt |=
			CIF_ISP10_ASYNC_ISM;
	
	/* TODO : get config of dev->config.cam_itf firstly */
	if (PLTFRM_CAM_ITF_IS_MIPI(dev->config.cam_itf.type)) {
		ret = cif_isp10_config_mipi(dev);
		if (IS_ERR_VALUE(ret))
			goto err;
	}

	ret = cif_isp10_config_isp(dev);
	if (IS_ERR_VALUE(ret))
		goto err;

	ret = cif_isp10_config_path(dev);
	if (IS_ERR_VALUE(ret))
		goto err;

	cif_isp10_config_ism(dev, true);
	dev->config.isp_config.ism_config.ism_update_needed = false;

	/* Turn off XNR vertical subsampling when ism cropping is enabled */
	if (dev->config.isp_config.ism_config.ism_en) {
		if (!dev->isp_dev.cif_ism_cropping)
			dev->isp_dev.cif_ism_cropping = true;
	} else {
		if (dev->isp_dev.cif_ism_cropping)
			dev->isp_dev.cif_ism_cropping = false;
	}

	if (dev->config.mi_config.async_updt)
		cif_isp10_pltfrm_pr_dbg(dev->dev,
			"CIF in asynchronous mode (0x%08x)\n",
			dev->config.mi_config.async_updt);
	/* cif_isp10_config_cif is alway called when cif is at off state,
	  * so here is safe to clear cif_streamon_cnt.
	  */
	dev->cif_streamon_cnt = 0;
	return 0;
err:
	cif_isp10_pltfrm_pr_err(dev->dev,
		"failed with error %d\n", ret);
	return ret;
}


#if 0
static void cif_isp10_stream_metadata_reset(
	struct cif_isp10_stream *stream_dev
)
{
	unsigned int i;
	struct v4l2_buffer_metadata_s *metadata;
	struct cifisp_isp_metadata *isp_metadata;

	if (stream_dev->metadata.d) {
		for (i = 0; i < stream_dev->metadata.cnt; i++) {
			metadata = (struct v4l2_buffer_metadata_s *)
				(stream_dev->metadata.d +
				i * CAMERA_METADATA_LEN);
			isp_metadata = (struct cifisp_isp_metadata *)
				metadata->isp;
			isp_metadata->other_cfg.s_frame_id = 0xffffffff;
			isp_metadata->meas_cfg.s_frame_id = 0xffffffff;
		}
	}
}

#endif


static int cif_isp10_stop(struct cif_isp10_device *dev)
{
	unsigned long flags = 0;
	int timeout;

	cif_isp10_pltfrm_pr_dbg(dev->dev,
		"SP state = %s, MP state = %s, img_src state = %s\n",
		cif_isp10_state_string(dev->sp_stream.state),
		cif_isp10_state_string(dev->mp_stream.state),
		cif_isp10_img_src_state_string(dev->img_src_state));
	
	if (--dev->cif_streamon_cnt == 0) {
		/*
		 * Modify ISP stop sequence for isp bus dead:
		 * ISP(mi) stop in mi frame end -> Stop ISP(mipi) ->
		 * Stop ISP(isp) ->wait for ISP isp off
		 */
		local_irq_save(flags);
		/* stop and clear MI, MIPI, and ISP interrupts */
		cif_iowrite32(0, dev->config.base_addr + CIF_MIPI_IMSC);
		cif_iowrite32(~0, dev->config.base_addr + CIF_MIPI_ICR);

		cif_iowrite32(0, dev->config.base_addr + CIF_ISP_IMSC);
		cif_iowrite32(~0, dev->config.base_addr + CIF_ISP_ICR);

		cif_iowrite32_verify(0,
			dev->config.base_addr + CIF_MI_IMSC, ~0);
		cif_iowrite32(~0, dev->config.base_addr + CIF_MI_ICR);

		cif_iowrite32AND(~CIF_MIPI_CTRL_OUTPUT_ENA,
			dev->config.base_addr + CIF_MIPI_CTRL);
		/* stop ISP */
		cif_iowrite32AND(~(CIF_ISP_CTRL_ISP_INFORM_ENABLE |
			CIF_ISP_CTRL_ISP_ENABLE),
			dev->config.base_addr + CIF_ISP_CTRL);
		cif_iowrite32OR(CIF_ISP_CTRL_ISP_CFG_UPD,
			dev->config.base_addr + CIF_ISP_CTRL);

		timeout = 100;
		while ((timeout-- > 0) &&
			((cif_ioread32(dev->config.base_addr + CIF_ISP_RIS)
			& CIF_ISP_OFF) != CIF_ISP_OFF)) {
			msleep(20);
		};
		local_irq_restore(flags);

		//if (IS_ERR_VALUE(cif_isp10_img_src_set_state(dev,
		//	CIF_ISP10_IMG_SRC_STATE_SW_STNDBY)))
		//	cif_isp10_pltfrm_pr_dbg(dev->dev,
		//		"unable to put image source into standby\n");
		//if (IS_ERR_VALUE(cif_isp10_set_pm_state(dev,
		//	CIF_ISP10_PM_STATE_SW_STNDBY)))
		//	cif_isp10_pltfrm_pr_dbg(dev->dev,
		//	"unable to put CIF into standby\n");
	} 
	cif_isp10_pltfrm_pr_dbg(dev->dev,
		"SP state = %s, MP state = %s, img_src state = %s\n"
		"  MI_CTRL 0x%08x\n"
		"  ISP_CTRL 0x%08x\n"
		"  MIPI_CTRL 0x%08x\n",
		cif_isp10_state_string(dev->sp_stream.state),
		cif_isp10_state_string(dev->mp_stream.state),
		cif_isp10_img_src_state_string(dev->img_src_state),
		cif_ioread32(dev->config.base_addr + CIF_MI_CTRL),
		cif_ioread32(dev->config.base_addr + CIF_ISP_CTRL),
		cif_ioread32(dev->config.base_addr + CIF_MIPI_CTRL));

	return 0;
}

static int cif_isp10_start(struct cif_isp10_device *dev)
{
	unsigned int ret;

	cif_isp10_pltfrm_pr_dbg(dev->dev,
		"SP state = %s, MP state = %s, img_src state = %s,"
		"isp start cnt = %d\n",
		cif_isp10_state_string(dev->sp_stream.state),
		cif_isp10_state_string(dev->mp_stream.state),
		cif_isp10_img_src_state_string(dev->img_src_state),
		dev->cif_streamon_cnt);

	if (dev->cif_streamon_cnt++ > 0)
		return 0;
	
	/* Activate MIPI */
	if (CIF_ISP10_INP_IS_MIPI(dev->config.input_sel))
		cif_iowrite32OR(CIF_MIPI_CTRL_OUTPUT_ENA,
			dev->config.base_addr + CIF_MIPI_CTRL);

	/* Activate ISP ! */
	if (CIF_ISP10_INP_NEED_ISP(dev->config.input_sel))
		cif_iowrite32OR(CIF_ISP_CTRL_ISP_CFG_UPD |
			CIF_ISP_CTRL_ISP_INFORM_ENABLE |
			CIF_ISP_CTRL_ISP_ENABLE,
			dev->config.base_addr + CIF_ISP_CTRL);

	ret = cif_isp10_set_pm_state(dev,
		CIF_ISP10_PM_STATE_STREAMING);
	if (IS_ERR_VALUE(ret))
		goto err;

	/*
	 * CIF spec says to wait for sufficient time after enabling
	 * the MIPI interface and before starting the sensor output.
	 */
	mdelay(1);
	/* start sensor output! */
	dev->isp_dev.frame_id = 0;
	dev->isp_dev.frame_id_setexp = 0;
	//TODO(zsq): spinlock bad magic: spin_lock_irq(&dev->isp_dev.lock);
	/* TODO: move to video node */
	#if 0
	list_for_each_entry_safe(
		vb, n, &dev->isp_dev.stat, queued_entry) {
		if (vb->state == VB2_BUF_STATE_DONE) {
			//vb->field_count = -1;
			cif_isp10_pltfrm_pr_info(
				dev->dev,
				"discard vb: %d\n", vb->index);
		}
	}
	//spin_unlock_irq(&dev->isp_dev.lock);
	#endif

	cif_isp10_pltfrm_rtrace_printf(dev->dev,
		"starting image source...\n");

	cif_isp10_pltfrm_pr_dbg(dev->dev,
		"SP state = %s, MP state = %s, img_src state = %s\n"
		"  MI_CTRL 0x%08x\n"
		"  ISP_CTRL 0x%08x\n"
		"  MIPI_CTRL 0x%08x\n",
		cif_isp10_state_string(dev->sp_stream.state),
		cif_isp10_state_string(dev->mp_stream.state),
		cif_isp10_img_src_state_string(dev->img_src_state),
		cif_ioread32(dev->config.base_addr + CIF_MI_CTRL),
		cif_ioread32(dev->config.base_addr + CIF_ISP_CTRL),
		cif_ioread32(dev->config.base_addr + CIF_MIPI_CTRL));

	return 0;
err:
	cif_isp10_pltfrm_pr_dbg(dev->dev,
		"SP state = %s, MP state = %s, img_src state = %s\n"
		"  MI_CTRL 0x%08x\n"
		"  ISP_CTRL 0x%08x\n"
		"  MIPI_CTRL 0x%08x\n",
		cif_isp10_state_string(dev->sp_stream.state),
		cif_isp10_state_string(dev->mp_stream.state),
		cif_isp10_img_src_state_string(dev->img_src_state),
		cif_ioread32(dev->config.base_addr + CIF_MI_CTRL),
		cif_ioread32(dev->config.base_addr + CIF_ISP_CTRL),
		cif_ioread32(dev->config.base_addr + CIF_MIPI_CTRL));
	cif_isp10_pltfrm_pr_err(dev->dev,
		"failed with err %d\n", ret);
	return ret;
}

/* Function to be called inside ISR to update CIF ISM/DCROP/RSZ */
static int cif_isp10_update_ism_dcr_rsz(
	struct cif_isp10_device *dev)
{
	int ret = 0;

	if (dev->config.isp_config.ism_config.ism_update_needed) {
		if (dev->config.isp_config.ism_config.ism_en) {
			if (!dev->isp_dev.cif_ism_cropping)
				dev->isp_dev.cif_ism_cropping = true;
		} else {
			if (dev->isp_dev.cif_ism_cropping)
				dev->isp_dev.cif_ism_cropping = false;
		}
	}

	/*
	 * Update ISM, cif_isp10_config_ism() changes the output size of isp,
	 * so it must be called before cif_isp10_config_rsz()
	 */
	if (dev->config.isp_config.ism_config.ism_update_needed) {
		cif_isp10_config_ism(dev, false);
		dev->config.isp_config.ism_config.ism_update_needed = false;
		cif_iowrite32OR(CIF_ISP_CTRL_ISP_CFG_UPD,
			dev->config.base_addr + CIF_ISP_CTRL);

		if (dev->config.isp_config.ism_config.ism_en)
			dev->config.mi_config.async_updt |= CIF_ISP10_ASYNC_ISM;
	}

	cif_isp10_pltfrm_pr_err(dev->dev,
		"failed with err %d\n", ret);
	return ret;
}


// TODO revise the img_src_exps

/* Public Functions */
void cif_isp10_sensor_mode_data_sync(
	struct cif_isp10_device *dev,
	unsigned int frame_id,
	struct isp_supplemental_sensor_mode_data *data)
{
	struct cif_isp10_img_src_data *last_data;
	struct cif_isp10_img_src_data *new_data;

	mutex_lock(&dev->img_src_exps.mutex);
	if (dev->img_src_exps.data[0].v_frame_id <
		dev->img_src_exps.data[1].v_frame_id) {
		last_data = &dev->img_src_exps.data[0];
		new_data = &dev->img_src_exps.data[1];
	} else {
		last_data = &dev->img_src_exps.data[1];
		new_data = &dev->img_src_exps.data[0];
	}

	if (frame_id >= new_data->v_frame_id) {
		memcpy(data,
			&new_data->data,
			sizeof(struct isp_supplemental_sensor_mode_data));
	} else {
		memcpy(data,
			&last_data->data,
			sizeof(struct isp_supplemental_sensor_mode_data));
	}
	mutex_unlock(&dev->img_src_exps.mutex);
}

static struct cif_isp10_fmt cifisp_isp_output_formats[] = {
	{
		.name      = "YUV422-Interleaved",
		.fourcc    = V4L2_PIX_FMT_YUYV,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_1X16,
		.cif_fmt   = CIF_YUV422I,
		.flags	   = 0,
		.depth	   = 16,
		.rotation  = false,
		.overlay   = false,
	},
	{
		.name      = "BAYERRAW-SRGGB12",
		.fourcc    = V4L2_PIX_FMT_SRGGB12,
		.mbus_code = MEDIA_BUS_FMT_SRGGB12_1X12,
		.cif_fmt   = CIF_BAYER_SRGGB12,
		.flags	   = 0,
		.depth	   = 16,
		.rotation  = false,
		.overlay   = false,
	},
};

static struct cif_isp10_fmt cifisp_isp_input_formats[] = {
	/* ************* YUV422 ************* */
	{
		.name      = "YUV422-Interleaved",
		.fourcc    = V4L2_PIX_FMT_YUYV,
		.mbus_code = MEDIA_BUS_FMT_YUYV8_2X8,
		.cif_fmt   = CIF_YUV422I,
		.flags	   = 0,
		.depth	   = 16,
		.rotation  = false,
		.overlay   = false,
	},
	{
		.name      = "YVU422-Interleaved",
		.fourcc    = V4L2_PIX_FMT_UYVY,
		.mbus_code = MEDIA_BUS_FMT_UYVY8_2X8,
		.cif_fmt   = CIF_UYV422I,
		.flags	   = 0,
		.depth	   = 16,
		.rotation  = false,
		.overlay   = false,
	},
	/****************RAW10******************/
	{
		.name      = "BAYERRAW-SRGGB10",
		.fourcc    = V4L2_PIX_FMT_SRGGB10,
		.mbus_code = MEDIA_BUS_FMT_SRGGB10_1X10,
		.cif_fmt   = CIF_BAYER_SRGGB10,
		.flags	   = 0,
		.depth	   = 16,
		.rotation  = false,
		.overlay   = false,
	},
};

static const struct cif_isp10_fmt*
cifisp_isp_subdev_find_format(const u32 pad, const u32 *pixelfmt,
			      const u32 *mbus_code, const u32 *ciffmt,
			      int index)
{
	const struct cif_isp10_fmt *fmt, *def_fmt = NULL,*array_fmt;
	unsigned int i, cur_id = 0,array_size;

	if ((pad != CIF_ISP10_ISP_PAD_SINK) || 
	    (pad != CIF_ISP10_ISP_PAD_SOURCE_PATH))
		return NULL;
	
	if (pad == CIF_ISP10_ISP_PAD_SINK) {
		array_fmt = cifisp_isp_input_formats;
		array_size = ARRAY_SIZE(cifisp_isp_input_formats);
	} else {
		array_fmt = cifisp_isp_output_formats;
		array_size = ARRAY_SIZE(cifisp_isp_output_formats);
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

static int 
cifisp_isp_subdev_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_pad_config *cfg,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	const struct cif_isp10_fmt *fmt;

	fmt = cifisp_isp_subdev_find_format(code->pad, NULL, NULL, NULL,
					    code->index);
	if (!fmt)
		return -EINVAL;
	code->code = fmt->mbus_code;

	return 0;
}

static int cifisp_isp_subdev_get_fmt(struct v4l2_subdev *sd,
				     struct v4l2_subdev_pad_config *cfg,
				     struct v4l2_subdev_format *fmt)
{
	struct v4l2_mbus_framefmt *mf        = &fmt->format;
	struct cif_isp10_device *isp_dev     = sd_to_isp_dev(sd);
	struct cif_isp10_frm_fmt *input_fmt  = 
		&isp_dev->config.isp_config.input;
	struct cif_isp10_frm_fmt *output_fmt = 
		&isp_dev->config.isp_config.output;
	const struct cif_isp10_fmt *cif_fmt;

	if ((fmt->pad != CIF_ISP10_ISP_PAD_SINK) || 
	    (fmt->pad != CIF_ISP10_ISP_PAD_SOURCE_PATH))
		return -EINVAL;

	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
		mf = v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
		fmt->format = *mf;
		return 0;
	}

	if (fmt->pad == CIF_ISP10_ISP_PAD_SINK) {
		/* full camera input frame size */
		mf->width  = input_fmt->width;
		mf->height = input_fmt->height;
		cif_fmt    = cifisp_isp_subdev_find_format(fmt->pad, NULL, NULL,
							   &input_fmt->pix_fmt,
							   -1);
		if (!cif_fmt)
			return -EINVAL;
		if (CIF_ISP10_PIX_FMT_IS_YUV(input_fmt->pix_fmt))
			mf->colorspace = V4L2_COLORSPACE_JPEG;
		else
			mf->colorspace = V4L2_COLORSPACE_SRGB;
		mf->code = cif_fmt->mbus_code;
	} else {
		/* crop size */
		mf->width = output_fmt->width;
		mf->height = output_fmt->height;
		cif_fmt = cifisp_isp_subdev_find_format(fmt->pad, NULL, NULL,
							&output_fmt->pix_fmt,
							-1);
		if (!cif_fmt)
			return -EINVAL;
		if (CIF_ISP10_PIX_FMT_IS_YUV(input_fmt->pix_fmt))
			mf->colorspace = V4L2_COLORSPACE_JPEG;
		else
			mf->colorspace = V4L2_COLORSPACE_SRGB;
		mf->code = cif_fmt->mbus_code;
	}
	return 0;
}

static const struct cif_isp10_fmt *
cifisp_isp_subdev_try_format(struct v4l2_subdev *sd,
			     struct v4l2_subdev_pad_config *cfg,
			     unsigned int pad,
			     struct v4l2_mbus_framefmt *fmt,
			     enum v4l2_subdev_format_whence which)
{
	struct cif_isp10_device *isp_dev    = sd_to_isp_dev(sd);
	struct cif_isp10_frm_fmt *output_fmt = 
		&isp_dev->config.isp_config.output;
	const struct cif_isp10_fmt *cif_fmt = NULL;

	cif_fmt = cifisp_isp_subdev_find_format(pad, NULL, &fmt->code, NULL,
						-1);
	switch(pad)	{
	case CIF_ISP10_ISP_PAD_SINK:
		if (cif_fmt)
			fmt->code = cif_fmt->mbus_code;
		else
			fmt->code = MEDIA_BUS_FMT_SRGGB10_1X10;
		fmt->width  = clamp_t(u32, fmt->width,
				      CIF_ISP_INPUT_WIDTH_MIN,
				      CIF_ISP_INPUT_WIDTH_MAX);
		fmt->height = clamp_t(u32, fmt->height,
				      CIF_ISP_INPUT_HEIGHT_MIN,
				      CIF_ISP_INPUT_HEIGHT_MAX);
		break;
	case CIF_ISP10_ISP_PAD_SOURCE_PATH:
		if (cif_fmt)
			fmt->code = cif_fmt->mbus_code;
		else
			fmt->code = MEDIA_BUS_FMT_YUYV8_1X16;
		/* Hardcode the output size to the crop rectangle size. */
		fmt->width  = output_fmt->defrect.width;
		fmt->height = output_fmt->defrect.height;
		break;
	case CIF_ISP10_ISP_PAD_SOURCE_STATS:
	default:
		break;
	}

	if (cif_fmt && CIF_ISP10_PIX_FMT_IS_RAW_BAYER(cif_fmt->cif_fmt))
		fmt->colorspace = V4L2_COLORSPACE_SRGB;
	else
		fmt->colorspace = V4L2_COLORSPACE_JPEG;
	fmt->field = V4L2_FIELD_NONE;
	return cif_fmt;
}

static int cifisp_isp_subdev_set_fmt(struct v4l2_subdev *sd,
				     struct v4l2_subdev_pad_config *cfg,
				     struct v4l2_subdev_format *fmt)
{
	struct v4l2_mbus_framefmt *mf        = &fmt->format;
	struct cif_isp10_device *isp_dev     = sd_to_isp_dev(sd);
	struct cif_isp10_frm_fmt *input_fmt  = &isp_dev->config.isp_config.input;
	struct cif_isp10_frm_fmt *output_fmt = 
		&isp_dev->config.isp_config.output;
	const struct cif_isp10_fmt *cif_fmt;

	if ((fmt->pad != CIF_ISP10_ISP_PAD_SINK) || 
	    (fmt->pad != CIF_ISP10_ISP_PAD_SOURCE_PATH))
		return -EINVAL;

	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
		mf = v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
		fmt->format = *mf;
		return 0;
	}

	if (isp_dev->pm_state == CIF_ISP10_PM_STATE_STREAMING)
		return -EINVAL;

	cif_fmt = cifisp_isp_subdev_try_format(sd, cfg, fmt->pad, mf,
					       fmt->which);

	if (fmt->pad == CIF_ISP10_ISP_PAD_SINK) {
		input_fmt->width = mf->width;
		input_fmt->height = mf->height;
		/* TODO: 
		  * not set crop size here ? 
		  * input crop size should be from sensor DTS ?
		  */
		//input_fmt->defrect.left = 0;
		//input_fmt->defrect.top = 0;
		//input_fmt->defrect.width = input_fmt->width;
		//input_fmt->defrect.height = input_fmt->height;
		input_fmt->pix_fmt = cif_fmt->cif_fmt;
		//TODO
		//input_fmt->quantization
		//propagate to source
		output_fmt->width = input_fmt->defrect.width;
		output_fmt->height = input_fmt->defrect.height;
		output_fmt->defrect.left = 0;
		output_fmt->defrect.top = 0;
		output_fmt->defrect.width = output_fmt->width;
		output_fmt->defrect.height = output_fmt->height;
		output_fmt->pix_fmt = input_fmt->pix_fmt;
	} else {
		output_fmt->pix_fmt = cif_fmt->cif_fmt;
	}
	return 0;
}

static int cifisp_stream_subdev_try_crop(struct v4l2_subdev *sd,
					 struct v4l2_rect *input,
					 u32 target)
{
	struct cif_isp10_device *isp_dev    = sd_to_isp_dev(sd);
	struct cif_isp10_frm_fmt *input_fmt = &isp_dev->config.isp_config.input;
	struct cif_isp10_frm_fmt *output_fmt = 
		&isp_dev->config.isp_config.output;
	/* TODO :
	  *  should implement V4L2_SEL_TGT_CROP for pad CIF_ISP10_ISP_PAD_SINK ?
	  */
	if (target == V4L2_SEL_TGT_CROP) {
		//crop
		input->left   = clamp_t(u32, input->left, 0,
				      input_fmt->defrect.width - \
				      CIF_ISP_OUTPUT_WIDTH_MIN);
		input->top    = clamp_t(u32, input->top, 0,
				     input_fmt->defrect.height - \
				     CIF_ISP_OUTPUT_HEIGHT_MIN);
		input->width  = clamp_t(u32, input->width, 
				       CIF_ISP_OUTPUT_WIDTH_MIN,
				       input_fmt->defrect.width - \
				       input->left);
		input->height = clamp_t(u32, input->height,
					CIF_ISP_INPUT_HEIGHT_MIN,
					input_fmt->defrect.height - \
					input->top);
		//TODO: should deal with align ?
		output_fmt->width = input->width;
		output_fmt->height = input->height;
		output_fmt->defrect.left = input->left;
		output_fmt->defrect.top = input->top;
		output_fmt->defrect.width = input->width;
		output_fmt->defrect.height = input->height;
	} else {
		return -EINVAL;
	}
	return 0;
}

static int 
cifisp_isp_subdev_get_selection(struct v4l2_subdev *sd,
				struct v4l2_subdev_pad_config *cfg,
				struct v4l2_subdev_selection *sel)
{
	struct cif_isp10_device *isp_dev    = sd_to_isp_dev(sd);
	struct cif_isp10_frm_fmt *input_fmt = &isp_dev->config.isp_config.input;
	struct cif_isp10_frm_fmt *output_fmt = 
		&isp_dev->config.isp_config.output;
	
	if (sel->pad != CIF_ISP10_ISP_PAD_SOURCE_PATH)
		return -EINVAL;
	if (sel->which == V4L2_SUBDEV_FORMAT_TRY) {
		//TODO
		//v4l2_subdev_get_try_crop(sd, cfg, sel->pad);
		return 0;
	}

	switch (sel->target) {
	case V4L2_SEL_TGT_CROP_BOUNDS:
		sel->r.width = input_fmt->defrect.width;
		sel->r.height = input_fmt->defrect.height;
		sel->r.left = 0;
		sel->r.top = 0;
		return 0;	
	case V4L2_SEL_TGT_CROP:
		sel->r = output_fmt->defrect;
		break;
	default:
		return -EINVAL;
	}
	return 0;
}

static int 
cifisp_isp_subdev_set_selection(struct v4l2_subdev *sd,
				struct v4l2_subdev_pad_config *cfg,
				struct v4l2_subdev_selection *sel)
{
	/*  TODO: 
	  *  should implement V4L2_SEL_TGT_CROP for pad CIF_ISP10_ISP_PAD_SINK ?
	  */
	if (sel->target != V4L2_SEL_TGT_CROP ||
		sel->pad != CIF_ISP10_ISP_PAD_SOURCE_PATH)
		return -EINVAL;
	
	if (sel->which == V4L2_SUBDEV_FORMAT_TRY) {
		//TODO
		//v4l2_subdev_get_try_crop(sd, cfg, sel->pad);
		return 0;
	}
	return cifisp_stream_subdev_try_crop(sd, &sel->r, sel->target);
}

static int 
cifisp_isp_subdev_s_stream(struct v4l2_subdev *sd, int on)
{
	struct cif_isp10_device *isp_dev = sd_to_isp_dev(sd);
	int ret = 0;

	if (on) {
		ret = cif_isp10_config_cif(isp_dev);
		if (IS_ERR_VALUE(ret))
			goto done;
		
		ret = cif_isp10_start(isp_dev);
		if (IS_ERR_VALUE(ret))
			goto done;
	} else {
		ret = cif_isp10_stop(isp_dev);
		if (IS_ERR_VALUE(ret))
			goto done;
	}
done:
	return ret;
}

static int cifisp_isp_subdev_s_power(struct v4l2_subdev *sd, int on)
{
	struct cif_isp10_device *dev = sd_to_isp_dev(sd);
	int ret = 0;

	if (on) {
		cif_isp10_pltfrm_pr_dbg(NULL, "streaming count %d"
			, dev->cif_streamon_cnt);
		
		ret = cif_isp10_set_pm_state(dev,
			CIF_ISP10_PM_STATE_SW_STNDBY);
		if (IS_ERR_VALUE(ret))
			goto err;
	
		/*
		 * Cancel isp reset internal here temporary for
		 * isp bus may be dead when switch isp.
		 */
		/*
		 * cif_iowrite32(CIF_IRCL_CIF_SW_RST,
		 * dev->config.base_addr + CIF_IRCL);
		 */
		
		cif_isp10_config_clk(dev);

	} else {
		if (dev->cif_streamon_cnt == 0) {
			ret = cif_isp10_set_pm_state(dev,
				CIF_ISP10_PM_STATE_OFF);
			if (IS_ERR_VALUE(ret))
				goto err;
		} else {
			cif_isp10_pltfrm_pr_dbg(NULL, "%d path is streaming,"
				"ignore the PM off request."
				, dev->cif_streamon_cnt);
		}
	}

	return 0;
err:
	return ret;
	
}


static const struct v4l2_subdev_pad_ops cifisp_isp_subdev_pad_ops = {
	.enum_mbus_code = cifisp_isp_subdev_enum_mbus_code,
	.get_selection = cifisp_isp_subdev_get_selection,
	.set_selection = cifisp_isp_subdev_set_selection,
	.get_fmt = cifisp_isp_subdev_get_fmt,
	.set_fmt = cifisp_isp_subdev_set_fmt,
};

static const struct v4l2_subdev_video_ops cifisp_isp_subdev_video_ops = {
	.s_stream = cifisp_isp_subdev_s_stream,
};

static const struct v4l2_subdev_core_ops cifisp_isp_core_ops = {
	//.log_status = ,
	.s_power = cifisp_isp_subdev_s_power,
};

static struct v4l2_subdev_ops cifisp_isp_subdev_ops = {
	.core = &cifisp_isp_core_ops,
	.video = &cifisp_isp_subdev_video_ops,
	.pad = &cifisp_isp_subdev_pad_ops,
};

/* called when link up */
static int 
subdev_get_camitf_info(struct cif_isp10_device *isp_dev,
			struct v4l2_subdev *subdev) 
{
	cif_isp10_pltfrm_pr_dbg(NULL, "subdev %p, %p, id: %d, %d,name %s, %s"
		, subdev, isp_dev->subdevs[CIF_ISP10_SD_SENSOR],
		subdev->grp_id, isp_dev->subdevs[CIF_ISP10_SD_SENSOR]->grp_id,
		subdev->name, isp_dev->subdevs[CIF_ISP10_SD_SENSOR]->name);
	if (isp_dev->subdevs[CIF_ISP10_SD_SENSOR] != subdev)
		return -EINVAL;
	
	/* TODO: get camitf from sensor */
	if (PLTFRM_CAM_ITF_IS_MIPI(isp_dev->config.cam_itf.type)) {
		isp_dev->config.cam_itf.cfg.mipi.dphy_index = 0;
		isp_dev->config.cam_itf.cfg.mipi.nb_lanes = 2;
		isp_dev->config.cam_itf.cfg.mipi.bit_rate = 1000;
		isp_dev->config.cam_itf.cfg.mipi.vc = 0;
	}

	return 0;
}


/* usually called by IOCTL MEDIA_IOC_SETUP_LINK */
static int cifisp_isp_link_setup(struct media_entity *entity,
				 const struct media_pad *local,
				 const struct media_pad *remote, u32 flags)
{
	struct v4l2_subdev *sd = media_entity_to_v4l2_subdev(entity);
	struct cif_isp10_device *isp_dev = sd_to_isp_dev(sd);

	cif_isp10_pltfrm_pr_dbg(NULL,
			"local name %s, remote name %s, falgs %u\n",
			local->entity->name,
			remote->entity->name,
			flags);
	/* TODO: get cam_itf.type from sensor */
	if (local->index == CIF_ISP10_ISP_PAD_SINK) {
		cif_isp10_pltfrm_pr_dbg(NULL,
				"%d\n", __LINE__);
		if (!(flags & MEDIA_LNK_FL_ENABLED)) {
			isp_dev->config.input_sel = 0;
			isp_dev->config.cam_itf.type = 0;
			return 0;
		}
		cif_isp10_pltfrm_pr_dbg(NULL,
				"cam_itf.type %d, isp input type %d\n",
				isp_dev->config.cam_itf.type,
				isp_dev->config.input_sel);
		if (isp_dev->config.cam_itf.type != 0)
			return -EBUSY;
		cif_isp10_pltfrm_pr_dbg(NULL,
				"%d\n", __LINE__);
		if (media_entity_type(remote->entity) ==
			MEDIA_ENT_T_V4L2_SUBDEV) {
			struct media_pad* csi_pad_src;
			struct media_entity* sensor_entity;
			
			cif_isp10_pltfrm_pr_dbg(NULL,
					"%d\n", __LINE__);
			//mipi
			isp_dev->config.input_sel = CIF_ISP10_INP_CSI;
			isp_dev->config.cam_itf.type = PLTFRM_CAM_ITF_MIPI;
			//get sensor entity linked to csi
			csi_pad_src = &remote->entity->pads[MIPIPHY_PAD_SINK];
			sensor_entity = 
				media_entity_remote_pad(csi_pad_src)->entity;
			subdev_get_camitf_info(isp_dev,
				media_entity_to_v4l2_subdev(sensor_entity));
		} else if (media_entity_type(remote->entity) ==
			MEDIA_ENT_T_V4L2_SUBDEV_SENSOR) {
			cif_isp10_pltfrm_pr_dbg(NULL,
					"%d\n", __LINE__);
			//parallel
			isp_dev->config.input_sel = CIF_ISP10_INP_CPI;
			isp_dev->config.cam_itf.type = PLTFRM_CAM_ITF_BT601_8;
		} else {
			cif_isp10_pltfrm_pr_dbg(NULL,
					"%d\n", __LINE__);
			isp_dev->config.cam_itf.type = 0;
			// DMA
			if (isp_dev->config.sp_config.input_sel !=
				CIF_ISP10_SP_INP_DMA_SP)
				isp_dev->config.input_sel = CIF_ISP10_INP_DMA;
			else
				return -EBUSY;
		}
	}

	return 0;
}


static const struct media_entity_operations cifisp_isp_subdev_media_ops = {
	.link_setup = cifisp_isp_link_setup,
	.link_validate = v4l2_subdev_link_validate,
};

static void cifisp_isp_sd_init_default_fmt(struct cif_isp10_device *isp_dev)
{
	struct cif_isp10_frm_fmt *input_fmt = &isp_dev->config.isp_config.input;
	struct cif_isp10_frm_fmt *output_fmt =
		&isp_dev->config.isp_config.output;

	input_fmt->width = CIF_ISP_DEFAULT_WIDTH;
	input_fmt->height = CIF_ISP_DEFAULT_HEIGHT;
	input_fmt->defrect.left = 0;
	input_fmt->defrect.top = 0;
	input_fmt->defrect.width = input_fmt->width;
	input_fmt->defrect.height = input_fmt->height;
	input_fmt->pix_fmt = CIF_BAYER_SRGGB10;
	//TODO
	//input_fmt->quantization
	//propagate to source
	output_fmt->width = input_fmt->defrect.width;
	output_fmt->height = input_fmt->defrect.height;
	output_fmt->defrect.left = 0;
	output_fmt->defrect.top = 0;
	output_fmt->defrect.width = output_fmt->width;
	output_fmt->defrect.height = output_fmt->height;
	output_fmt->pix_fmt = CIF_YUV422I;
}

int register_cifisp_isp_subdev(struct cif_isp10_device *isp_dev,
	struct v4l2_device *v4l2_dev)
{
	struct v4l2_subdev *sd = &isp_dev->isp_sub_dev;
	struct v4l2_ctrl_handler *handler = &isp_dev->ctrl_handler;
	int ret;
	v4l2_subdev_init(sd, &cifisp_isp_subdev_ops);
	sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	snprintf(sd->name, sizeof(sd->name), "cif-isp10-subdev-isp");

	isp_dev->pads[CIF_ISP10_ISP_PAD_SINK].flags = MEDIA_PAD_FL_SINK;
	isp_dev->pads[CIF_ISP10_ISP_PAD_SOURCE_PATH].flags = MEDIA_PAD_FL_SOURCE;
	isp_dev->pads[CIF_ISP10_ISP_PAD_SOURCE_STATS].flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_init(&sd->entity, CIF_ISP10_ISP_PAD_MAX,
				isp_dev->pads, 0);
	if (ret)
		return ret;

	//TODO: setup ctrls, eg. 3A controls
	v4l2_ctrl_handler_init(handler, 1);

	if (handler->error) {
		media_entity_cleanup(&sd->entity);
		return handler->error;
	}

	sd->ctrl_handler = handler;
	sd->entity.ops = &cifisp_isp_subdev_media_ops;
	sd->owner = THIS_MODULE;
	v4l2_set_subdevdata(sd, isp_dev);

	//group id?
	sd->grp_id = GRP_ID_ISP;
	ret = v4l2_device_register_subdev(v4l2_dev, sd);
	if (ret) {
		media_entity_cleanup(&sd->entity);
		v4l2_ctrl_handler_free(handler);
		v4l2_set_subdevdata(sd, NULL);
		v4l2_err(v4l2_dev, "Failed to register isp subdev\n");
	}

	cifisp_isp_sd_init_default_fmt(isp_dev);
		
	return ret;
}

void unregister_cifisp_isp_subdev(struct cif_isp10_device *isp_dev)
{
	struct v4l2_subdev *sd = &isp_dev->isp_sub_dev;

	media_entity_cleanup(&sd->entity);
	v4l2_device_unregister_subdev(sd);
	v4l2_ctrl_handler_free(&isp_dev->ctrl_handler);
	v4l2_set_subdevdata(sd, NULL);
}

int cif_isp10_s_isp_metadata(
	struct cif_isp10_device *dev,
	struct cif_isp10_isp_readout_work *readout_work,
	struct cifisp_isp_other_cfg *new_other,
	struct cifisp_isp_meas_cfg *new_meas,
	struct cifisp_stat_buffer *new_stats)
{
	unsigned int stream_id =
		readout_work->stream_id;
	struct vb2_buffer *vb =
		readout_work->vb;
	struct cif_isp10_stream *strm_dev = NULL;
	struct v4l2_buffer_metadata_s *metadata;
	struct cifisp_isp_metadata *isp_last;

	strm_dev = to_stream_by_id(dev, stream_id);

	if (vb && strm_dev->metadata.d) {
		metadata = (struct v4l2_buffer_metadata_s *)
			(strm_dev->metadata.d +
			vb->index * CAMERA_METADATA_LEN);

		metadata->frame_id = readout_work->frame_id;
		isp_last = (struct cifisp_isp_metadata *)metadata->isp;

		if (new_meas) {
			if ((isp_last->meas_cfg.s_frame_id == 0xffffffff) ||
				(isp_last->meas_cfg.s_frame_id <
				new_meas->s_frame_id)) {
				memcpy(&isp_last->meas_cfg,
					new_meas,
					sizeof(struct cifisp_isp_meas_cfg));
			}
		}

		if (new_other) {
			if ((isp_last->other_cfg.s_frame_id == 0xffffffff) ||
				(isp_last->other_cfg.s_frame_id <
				new_other->s_frame_id)) {
				memcpy(&isp_last->other_cfg,
					new_other,
					sizeof(struct cifisp_isp_other_cfg));
			}
		}

		if (new_stats) {
			memcpy(&isp_last->meas_stat,
				new_stats,
				sizeof(struct cifisp_stat_buffer));
			metadata->sensor.exp_time =
				new_stats->sensor_mode.exp_time;
			metadata->sensor.gain =
				new_stats->sensor_mode.gain;
		} else {
			isp_last->meas_stat.meas_type = 0x00;
		}
	}

	if (vb) {
		cif_isp10_pltfrm_pr_dbg(NULL,
				"frame done\n");
		wake_up(&vb->vb2_queue->done_wq);
	}

	return 0;
}

static int cif_isp10_v4l2_cid2v4l2_cid(u32 cif_isp10_cid)
{
	switch (cif_isp10_cid) {
	case CIF_ISP10_CID_FLASH_MODE:
		return V4L2_CID_FLASH_LED_MODE;
	case CIF_ISP10_CID_AUTO_GAIN:
		return V4L2_CID_AUTOGAIN;
	case CIF_ISP10_CID_AUTO_EXPOSURE:
		return V4L2_EXPOSURE_AUTO;
	case CIF_ISP10_CID_AUTO_WHITE_BALANCE:
		return V4L2_CID_AUTO_WHITE_BALANCE;
	case CIF_ISP10_CID_BLACK_LEVEL:
		return V4L2_CID_BLACK_LEVEL;
	case CIF_ISP10_CID_WB_TEMPERATURE:
		return V4L2_CID_WHITE_BALANCE_TEMPERATURE;
	case CIF_ISP10_CID_EXPOSURE_TIME:
		return V4L2_CID_EXPOSURE;
	case CIF_ISP10_CID_ANALOG_GAIN:
		return V4L2_CID_GAIN;
	case CIF_ISP10_CID_FOCUS_ABSOLUTE:
		return V4L2_CID_FOCUS_ABSOLUTE;
	case CIF_ISP10_CID_AUTO_N_PRESET_WHITE_BALANCE:
		return V4L2_CID_AUTO_N_PRESET_WHITE_BALANCE;
	case CIF_ISP10_CID_SCENE_MODE:
		return V4L2_CID_SCENE_MODE;
	case CIF_ISP10_CID_ISO_SENSITIVITY:
		return V4L2_CID_ISO_SENSITIVITY;
	case CIF_ISP10_CID_AUTO_FPS:
		return RK_V4L2_CID_AUTO_FPS;
	case CIF_ISP10_CID_VBLANKING:
		return RK_V4L2_CID_VBLANKING;
	case CIF_ISP10_CID_HFLIP:
		return V4L2_CID_HFLIP;
	case CIF_ISP10_CID_VFLIP:
		return V4L2_CID_VFLIP;
	default:
		cif_isp10_pltfrm_pr_err(NULL,
			"unknown/unsupported CIF ISP20 ID %d\n",
			cif_isp10_cid);
		break;
	}
	return -EINVAL;
}

int cif_isp10_s_ctrl(
	struct cif_isp10_device *dev,
	const enum cif_isp10_cid id,
	int val)
{
	cif_isp10_pltfrm_pr_dbg(NULL,
		"id %d, val %d\n",
		id, val);

	switch (id) {
	case CIF_ISP10_CID_SUPER_IMPOSE:
		dev->config.isp_config.si_enable = val;
		break;
	case CIF_ISP10_CID_IMAGE_EFFECT:
		if ((u32)val > CIF_ISP10_IE_NONE) {
			cif_isp10_pltfrm_pr_err(NULL,
				"unknown/unsupported image effect %d\n", val);
			return -EINVAL;
		}
		dev->config.isp_config.ie_config.effect = val;
		break;
	case CIF_ISP10_CID_FLASH_MODE:
		//TODO(zsq) set flash mode via flash subdev
		break;
	case CIF_ISP10_CID_WB_TEMPERATURE:
	case CIF_ISP10_CID_ANALOG_GAIN:
	case CIF_ISP10_CID_EXPOSURE_TIME:
	case CIF_ISP10_CID_BLACK_LEVEL:
	case CIF_ISP10_CID_FOCUS_ABSOLUTE:
	case CIF_ISP10_CID_AUTO_N_PRESET_WHITE_BALANCE:
	case CIF_ISP10_CID_SCENE_MODE:
	case CIF_ISP10_CID_AUTO_FPS:
	case CIF_ISP10_CID_HFLIP:
	case CIF_ISP10_CID_VFLIP:
	{
		struct v4l2_control ctrl;
		struct v4l2_subdev *sensor = dev->subdevs[CIF_ISP10_SD_SENSOR];

		ctrl.value = val;
		//TODO(zsq) why not just use v4l2_cid
		ctrl.id = cif_isp10_v4l2_cid2v4l2_cid(id);
		return v4l2_subdev_call(sensor, core, s_ctrl, &ctrl);
	}
	default:
		cif_isp10_pltfrm_pr_err(dev->dev,
			"unknown/unsupported control %d\n", id);
		return -EINVAL;
	}

	return 0;
}

/* end */

enum {
	isp_data_loss = 0,
	isp_pic_size_err,
	mipi_fifo_err,
	dphy_err_sot,
	dphy_err_sot_sync,
	dphy_err_eot_sync,
	dphy_err_ctrl,
	csi_err_protocol,
	csi_ecc1_err,
	csi_ecc2_err,
	csi_cs_err,
};

static void cif_isp10_hw_restart(struct cif_isp10_device *dev)
{
	cif_isp10_pltfrm_pr_dbg(NULL, "\n");

	cif_isp10_hw_errors[isp_pic_size_err].count = 0;
	cif_isp10_hw_errors[isp_data_loss].count = 0;
	cif_isp10_hw_errors[csi_err_protocol].count = 0;
	cif_isp10_hw_errors[csi_ecc1_err].count = 0;
	cif_isp10_hw_errors[csi_ecc2_err].count = 0;
	cif_isp10_hw_errors[csi_cs_err].count = 0;
	cif_iowrite32(0x00000841, dev->config.base_addr + CIF_IRCL);
	cif_iowrite32(0x0, dev->config.base_addr + CIF_IRCL);

	/* enable mipi frame end interrupt */
	cif_iowrite32(CIF_MIPI_FRAME_END,
		      dev->config.base_addr + CIF_MIPI_IMSC);
	/* enable csi protocol errors interrupts */
	cif_iowrite32OR(CIF_MIPI_ERR_CSI,
			dev->config.base_addr + CIF_MIPI_IMSC);
	/* enable dphy errors interrupts */
	cif_iowrite32OR(CIF_MIPI_ERR_DPHY,
			dev->config.base_addr + CIF_MIPI_IMSC);
	/* add fifo error */
	cif_iowrite32OR(CIF_MIPI_SYNC_FIFO_OVFLW(3),
			dev->config.base_addr + CIF_MIPI_IMSC);
	/* add data overflow_error */
	cif_iowrite32OR(CIF_MIPI_ADD_DATA_OVFLW,
			dev->config.base_addr + CIF_MIPI_IMSC);

	cif_iowrite32(0x0,
		      dev->config.base_addr + CIF_MI_MP_Y_OFFS_CNT_INIT);
	cif_iowrite32(0x0,
		      dev->config.base_addr +
		      CIF_MI_MP_CR_OFFS_CNT_INIT);
	cif_iowrite32(0x0,
		      dev->config.base_addr +
		      CIF_MI_MP_CB_OFFS_CNT_INIT);
	cif_iowrite32(0x0,
		      dev->config.base_addr + CIF_MI_SP_Y_OFFS_CNT_INIT);
	cif_iowrite32(0x0,
		      dev->config.base_addr +
		      CIF_MI_SP_CR_OFFS_CNT_INIT);
	cif_iowrite32(0x0,
		      dev->config.base_addr +
		      CIF_MI_SP_CB_OFFS_CNT_INIT);
	cif_iowrite32OR(CIF_MI_CTRL_INIT_OFFSET_EN,
			dev->config.base_addr + CIF_MI_CTRL);

	/* Enable ISP ! */
	cif_iowrite32OR(CIF_ISP_CTRL_ISP_CFG_UPD |
			CIF_ISP_CTRL_ISP_INFORM_ENABLE |
			CIF_ISP_CTRL_ISP_ENABLE,
			dev->config.base_addr + CIF_ISP_CTRL);
	/* enable MIPI */
	cif_iowrite32OR(CIF_MIPI_CTRL_OUTPUT_ENA,
			dev->config.base_addr + CIF_MIPI_CTRL);
}

int cif_isp10_mipi_isr(unsigned int mipi_mis, void *cntxt)
{
	struct cif_isp10_device *dev =
	    (struct cif_isp10_device *)cntxt;
	unsigned int mipi_ris = 0;

	mipi_ris = cif_ioread32(dev->config.base_addr +	CIF_MIPI_RIS);
	mipi_mis = cif_ioread32(dev->config.base_addr + CIF_MIPI_MIS);

	cif_isp10_pltfrm_rtrace_printf(dev->dev,
		"MIPI_MIS %08x, MIPI_RIS %08x, MIPI_IMSC %08x\n",
		mipi_mis,
		mipi_ris,
		cif_ioread32(dev->config.base_addr + CIF_MIPI_IMSC));

	cif_iowrite32(~0,
		dev->config.base_addr + CIF_MIPI_ICR);

	if (mipi_mis & CIF_MIPI_ERR_DPHY) {
		cif_isp10_pltfrm_pr_warn(dev->dev,
			"CIF_MIPI_ERR_DPHY: 0x%x\n", mipi_mis);

		/*
		 * Disable DPHY errctrl interrupt, because this dphy
		 * erctrl signal is assert and until the next changes
		 * in line state. This time is may be too long and cpu
		 * is hold in this interrupt.
		 */
		if (mipi_mis & CIF_MIPI_ERR_CTRL(3))
			cif_iowrite32AND(~(CIF_MIPI_ERR_CTRL(3)),
				dev->config.base_addr + CIF_MIPI_IMSC);
	}

	if (mipi_mis & CIF_MIPI_ERR_CSI) {
		cif_isp10_pltfrm_pr_warn(dev->dev,
			"CIF_MIPI_ERR_CSI: 0x%x\n", mipi_mis);
	}

	if (mipi_mis & CIF_MIPI_SYNC_FIFO_OVFLW(3)) {
		cif_isp10_pltfrm_pr_warn(dev->dev,
			"CIF_MIPI_SYNC_FIFO_OVFLW: 0x%x\n", mipi_mis);
	}

	if (mipi_mis == CIF_MIPI_FRAME_END) {
		/*
		 * Enable DPHY errctrl interrupt again, if mipi have receive
		 * the whole frame without any error.
		 */
		cif_iowrite32OR(CIF_MIPI_ERR_CTRL(3),
			dev->config.base_addr + CIF_MIPI_IMSC);
	}

	mipi_mis = cif_ioread32(dev->config.base_addr + CIF_MIPI_MIS);

	if (mipi_mis) {
		cif_isp10_pltfrm_pr_err(dev->dev,
			"mipi_mis icr err: 0x%x\n", mipi_mis);
	}

	return 0;
}

/* ======================================================================== */
int cif_isp10_isp_isr(unsigned int isp_mis, void *cntxt)
{
	struct cif_isp10_device *dev =
	    (struct cif_isp10_device *)cntxt;
	unsigned int isp_mis_tmp = 0;
	unsigned int isp_err = 0;
	struct timeval tv;

	cif_isp10_pltfrm_pr_dbg(dev->dev,
		"ISP_MIS %08x, ISP_RIS %08x, ISP_IMSC %08x\n",
		isp_mis,
		cif_ioread32(dev->config.base_addr + CIF_ISP_RIS),
		cif_ioread32(dev->config.base_addr + CIF_ISP_IMSC));

	if (isp_mis & CIF_ISP_V_START) {
		//TODO(zsq) revise
		//struct cif_isp10_isp_vs_work *vs_wk;
		//struct cif_isp10_img_src_exp *exp;

		do_gettimeofday(&tv);
		dev->b_isp_frame_in = false;
		dev->b_mi_frame_end = false;
		cifisp_v_start(&dev->isp_dev, &tv);

		cif_iowrite32(CIF_ISP_V_START,
		      dev->config.base_addr + CIF_ISP_ICR);
		isp_mis_tmp = cif_ioread32(dev->config.base_addr + CIF_ISP_MIS);
		if (isp_mis_tmp & CIF_ISP_V_START)
			cif_isp10_pltfrm_pr_err(dev->dev,
						"isp icr v_statr err: 0x%x\n",
						isp_mis_tmp);

		if (!dev->config.mi_config.async_updt) {
			cif_iowrite32OR(CIF_ISP_CTRL_ISP_GEN_CFG_UPD,
				dev->config.base_addr + CIF_ISP_CTRL);
			cif_isp10_pltfrm_pr_dbg(NULL,
				"CIF_ISP_CTRL_ISP_GEN_CFG_UPD\n");
		}
		if (dev->sof_event)
			dev->sof_event(dev, dev->isp_dev.frame_id >> 1);
	}

	if (isp_mis & CIF_ISP_FRAME_IN) {
		do_gettimeofday(&tv);
		cif_iowrite32(CIF_ISP_FRAME_IN,
			      dev->config.base_addr + CIF_ISP_ICR);
		cifisp_frame_in(&dev->isp_dev, &tv);
	}

	if ((isp_mis & (CIF_ISP_DATA_LOSS | CIF_ISP_PIC_SIZE_ERROR))) {
		dev->sp_stream.stall = true;
		dev->mp_stream.stall = true;

		if ((isp_mis & CIF_ISP_PIC_SIZE_ERROR)) {
			/* Clear pic_size_error */
			cif_iowrite32(CIF_ISP_PIC_SIZE_ERROR,
				dev->config.base_addr +
				CIF_ISP_ICR);
			cif_isp10_hw_errors[isp_pic_size_err].count++;
			isp_err =
			    cif_ioread32(dev->config.base_addr +
					 CIF_ISP_ERR);
			dev_err(dev->dev,
				"CIF_ISP_PIC_SIZE_ERROR (0x%08x)",
				isp_err);
			cif_iowrite32(isp_err,
				dev->config.base_addr +
				CIF_ISP_ERR_CLR);
		} else if ((isp_mis & CIF_ISP_DATA_LOSS)) {
			/* Clear data_loss */
			cif_iowrite32(CIF_ISP_DATA_LOSS,
				dev->config.base_addr +
				CIF_ISP_ICR);
			cif_isp10_hw_errors[isp_data_loss].count++;
			dev_err(dev->dev,
				"CIF_ISP_DATA_LOSS\n");
			cif_iowrite32(CIF_ISP_DATA_LOSS,
				      dev->config.base_addr +
				      CIF_ISP_ICR);
		}

		/* Stop ISP */
		cif_iowrite32AND(~CIF_ISP_CTRL_ISP_INFORM_ENABLE &
				~CIF_ISP_CTRL_ISP_ENABLE,
				dev->config.base_addr + CIF_ISP_CTRL);
		/* isp_update */
		cif_iowrite32OR(CIF_ISP_CTRL_ISP_CFG_UPD,
				dev->config.base_addr + CIF_ISP_CTRL);
		cif_isp10_hw_restart(dev);
	}

	if (isp_mis & CIF_ISP_FRAME_IN) {
		cif_iowrite32(CIF_ISP_FRAME_IN,
			dev->config.base_addr + CIF_ISP_ICR);
		isp_mis_tmp = cif_ioread32(dev->config.base_addr + CIF_ISP_MIS);
		if (isp_mis_tmp & CIF_ISP_FRAME_IN)
			cif_isp10_pltfrm_pr_err(dev->dev,
						"isp icr frame_in err: 0x%x\n",
						isp_mis_tmp);

		/* restart MI if CIF has run out of buffers */
		if (!CIF_ISP10_MI_IS_BUSY(dev) &&
			(dev->config.mi_config.async_updt ||
			(!dev->sp_stream.next_buf &&
			!dev->mp_stream.next_buf))){
			u32 mi_isr = 0;

			if (dev->sp_stream.state == CIF_ISP10_STATE_STREAMING)
				mi_isr |= CIF_MI_SP_FRAME;
			if (dev->mp_stream.state == CIF_ISP10_STATE_STREAMING)
				mi_isr |= CIF_MI_MP_FRAME;
			cif_iowrite32(mi_isr,
				      dev->config.base_addr + CIF_MI_ISR);
		}
	}

	if (isp_mis & CIF_ISP_FRAME) {
		/* Clear Frame In (ISP) */
		cif_iowrite32(CIF_ISP_FRAME,
			      dev->config.base_addr + CIF_ISP_ICR);
		isp_mis_tmp = cif_ioread32(dev->config.base_addr + CIF_ISP_MIS);
		if (isp_mis_tmp & CIF_ISP_FRAME)
			cif_isp10_pltfrm_pr_err(dev->dev,
						"isp icr frame end err: 0x%x\n",
						isp_mis_tmp);

		if (dev->b_mi_frame_end)
			cif_isp10_update_ism_dcr_rsz(dev);
		dev->b_isp_frame_in = true;
	}

	cifisp_isp_isr(&dev->isp_dev, isp_mis);

	return 0;
}


