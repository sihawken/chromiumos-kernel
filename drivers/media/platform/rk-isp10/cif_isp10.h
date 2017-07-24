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

#ifndef _RKISP1_H
#define _RKISP1_H

#include <linux/platform_device.h>
#include <linux/platform_data/rk_isp10_platform.h>
#include <media/v4l2-controls_rockchip.h>

#include "cif_isp10_common.h"
#include "cif_isp10_isp.h"
#include "cif_isp10_path.h"
#include "cif_isp10_path_video.h"
#include "cif_isp10_pltfrm.h"

/* Definitions */

#define CONFIG_CIF_ISP_AUTO_UPD_CFG_BUG

#define RKISP1_NUM_INPUTS    10

/* FORMAT */
#define MAX_NB_FORMATS          30

#define CONTRAST_DEF            0x80
#define BRIGHTNESS_DEF          0x0
#define HUE_DEF                 0x0

/*
 *	MIPI CSI2.0
 */
#define CSI2_DT_YUV420_8b       (0x18)
#define CSI2_DT_YUV420_10b      (0x19)
#define CSI2_DT_YUV422_8b       (0x1E)
#define CSI2_DT_YUV422_10b      (0x1F)
#define CSI2_DT_RGB565          (0x22)
#define CSI2_DT_RGB666          (0x23)
#define CSI2_DT_RGB888          (0x24)
#define CSI2_DT_RAW8            (0x2A)
#define CSI2_DT_RAW10           (0x2B)
#define CSI2_DT_RAW12           (0x2C)

enum rkisp1_pm_state {
	RKISP1_PM_STATE_OFF,
	RKISP1_PM_STATE_SUSPENDED,
	RKISP1_PM_STATE_SW_STNDBY,
	RKISP1_PM_STATE_STREAMING
};

enum rkisp1_inp {
	RKISP1_INP_CSI = 0x10000000,
	RKISP1_INP_CPI = 0x20000000,

	RKISP1_INP_DMA = 0x30000000,	/* DMA -> ISP */
	RKISP1_INP_DMA_IE = 0x31000000,	/* DMA -> IE */
	RKISP1_INP_DMA_SP = 0x32000000,	/* DMA -> SP */
	RKISP1_INP_DMA_MAX = 0x33000000,

	RKISP1_INP_MAX = 0x7fffffff
};

#define RKISP1_INP_IS_DMA(inp) \
	(((inp) & 0xf0000000) == RKISP1_INP_DMA)
#define RKISP1_INP_IS_MIPI(inp) \
	(((inp) & 0xf0000000) == RKISP1_INP_CSI)
#define RKISP1_INP_IS_DVP(inp) \
	(((inp) & 0xf0000000) == RKISP1_INP_CPI)
#define RKISP1_INP_NEED_ISP(inp) \
	((inp) <  RKISP1_INP_DMA_IE)
#define RKISP1_INP_DMA_CNT() \
	((RKISP1_INP_DMA_MAX -\
	RKISP1_INP_DMA) >> 24)

enum rkisp1_pinctrl_state {
	RKISP1_PINCTRL_STATE_SLEEP,
	RKISP1_PINCTRL_STATE_INACTIVE,
	RKISP1_PINCTRL_STATE_DEFAULT,
	RKISP1_PINCTRL_STATE_ACTIVE
};

enum rkisp1_flash_mode {
	RKISP1_FLASH_MODE_OFF,
	RKISP1_FLASH_MODE_FLASH,
	RKISP1_FLASH_MODE_TORCH,
};

enum rkisp1_cid {
	RKISP1_CID_FLASH_MODE = 0,
	RKISP1_CID_EXPOSURE_TIME = 1,
	RKISP1_CID_ANALOG_GAIN = 2,
	RKISP1_CID_WB_TEMPERATURE = 3,
	RKISP1_CID_BLACK_LEVEL = 4,
	RKISP1_CID_AUTO_GAIN = 5,
	RKISP1_CID_AUTO_EXPOSURE = 6,
	RKISP1_CID_AUTO_WHITE_BALANCE = 7,
	RKISP1_CID_FOCUS_ABSOLUTE = 8,
	RKISP1_CID_AUTO_N_PRESET_WHITE_BALANCE = 9,
	RKISP1_CID_SCENE_MODE = 10,
	RKISP1_CID_SUPER_IMPOSE = 11,
	RKISP1_CID_IMAGE_EFFECT = 12,
	RKISP1_CID_HFLIP = 13,
	RKISP1_CID_VFLIP = 14,
	RKISP1_CID_AUTO_FPS = 15,
	RKISP1_CID_VBLANKING = 16,
	RKISP1_CID_ISO_SENSITIVITY = 17,

};

/* correspond to bit field values */
enum rkisp1_image_effect {
	RKISP1_IE_BW = 0,
	RKISP1_IE_NEGATIVE = 1,
	RKISP1_IE_SEPIA = 2,
	RKISP1_IE_C_SEL = 3,
	RKISP1_IE_EMBOSS = 4,
	RKISP1_IE_SKETCH = 5,
	RKISP1_IE_NONE	/* not a bit field value */
};

#define RKISP1_PIX_FMT_MASK                  0xf0000000
#define RKISP1_PIX_FMT_MASK_BPP              0x0003f000
#define RKISP1_PIX_FMT_YUV_MASK_CPLANES      0x00000003
#define RKISP1_PIX_FMT_YUV_MASK_UVSWAP       0x00000004
#define RKISP1_PIX_FMT_YUV_MASK_YCSWAP       0x00000008
#define RKISP1_PIX_FMT_YUV_MASK_X            0x00000f00
#define RKISP1_PIX_FMT_YUV_MASK_Y            0x000000f0
#define RKISP1_PIX_FMT_RGB_MASK_PAT          0x000000f0
#define RKISP1_PIX_FMT_BAYER_MASK_PAT        0x000000f0
#define RKISP1_PIX_FMT_GET_BPP(pix_fmt) \
	(((pix_fmt) & RKISP1_PIX_FMT_MASK_BPP) >> 12)
#define cif_isp10_pix_fmt_set_bpp(pix_fmt, bpp) \
	{ \
		pix_fmt = (((pix_fmt) & ~RKISP1_PIX_FMT_MASK_BPP) | \
			(((bpp) << 12) & RKISP1_PIX_FMT_MASK_BPP)); \
	}

#define RKISP1_PIX_FMT_YUV_GET_NUM_CPLANES(pix_fmt) \
	((pix_fmt) & RKISP1_PIX_FMT_YUV_MASK_CPLANES)
#define RKISP1_PIX_FMT_YUV_IS_YC_SWAPPED(pix_fmt) \
	((pix_fmt) & RKISP1_PIX_FMT_YUV_MASK_YCSWAP)
#define RKISP1_PIX_FMT_YUV_IS_UV_SWAPPED(pix_fmt) \
		((pix_fmt) & RKISP1_PIX_FMT_YUV_MASK_UVSWAP)
#define RKISP1_PIX_FMT_YUV_GET_X_SUBS(pix_fmt) \
	(((pix_fmt) & RKISP1_PIX_FMT_YUV_MASK_X) >> 8)
#define RKISP1_PIX_FMT_YUV_GET_Y_SUBS(pix_fmt) \
	(((pix_fmt) & RKISP1_PIX_FMT_YUV_MASK_Y) >> 4)
#define cif_isp10_pix_fmt_set_y_subs(pix_fmt, y_subs) \
	{ \
		pix_fmt = (((pix_fmt) & ~RKISP1_PIX_FMT_YUV_MASK_Y) | \
			((y_subs << 4) & RKISP1_PIX_FMT_YUV_MASK_Y)); \
	}
#define cif_isp10_pix_fmt_set_x_subs(pix_fmt, x_subs) \
	{ \
		pix_fmt = (((pix_fmt) & ~RKISP1_PIX_FMT_YUV_MASK_X) | \
			(((x_subs) << 8) & RKISP1_PIX_FMT_YUV_MASK_X)); \
	}
#define cif_isp10_pix_fmt_set_yc_swapped(pix_fmt, yc_swapped) \
	{ \
		pix_fmt = (((pix_fmt) & ~RKISP1_PIX_FMT_YUV_MASK_YCSWAP) | \
			(((yc_swapped) << 3) & \
			RKISP1_PIX_FMT_YUV_MASK_YCSWAP)); \
	}

#define RKISP1_PIX_FMT_BAYER_PAT_IS_BGGR(pix_fmt) \
	(((pix_fmt) & RKISP1_PIX_FMT_BAYER_MASK_PAT) == 0x0)
#define RKISP1_PIX_FMT_BAYER_PAT_IS_GBRG(pix_fmt) \
	(((pix_fmt) & RKISP1_PIX_FMT_BAYER_MASK_PAT) == 0x10)
#define RKISP1_PIX_FMT_BAYER_PAT_IS_GRBG(pix_fmt) \
	(((pix_fmt) & RKISP1_PIX_FMT_BAYER_MASK_PAT) == 0x20)
#define RKISP1_PIX_FMT_BAYER_PAT_IS_RGGB(pix_fmt) \
	(((pix_fmt) & RKISP1_PIX_FMT_BAYER_MASK_PAT) == 0x30)

#define RKISP1_PIX_FMT_IS_YUV(pix_fmt) \
	(((pix_fmt) & RKISP1_PIX_FMT_MASK) == 0x10000000)
#define RKISP1_PIX_FMT_IS_RGB(pix_fmt) \
	(((pix_fmt) & RKISP1_PIX_FMT_MASK) == 0x20000000)
#define RKISP1_PIX_FMT_IS_RAW_BAYER(pix_fmt) \
	(((pix_fmt) & RKISP1_PIX_FMT_MASK) == 0x30000000)

#define RKISP1_PIX_FMT_IS_INTERLEAVED(pix_fmt) \
	(!RKISP1_PIX_FMT_IS_YUV(pix_fmt) ||\
	!RKISP1_PIX_FMT_YUV_GET_NUM_CPLANES(pix_fmt))

enum rkisp1_buff_fmt {
	/* values correspond to bitfield values */
	RKISP1_BUFF_FMT_PLANAR = 0,
	RKISP1_BUFF_FMT_SEMIPLANAR = 1,
	RKISP1_BUFF_FMT_INTERLEAVED = 2,

	RKISP1_BUFF_FMT_RAW8 = 0,
	RKISP1_BUFF_FMT_RAW12 = 2
};

struct rkisp1_csi_config {
	u32 vc;
	u32 nb_lanes;
	u32 bit_rate;
	/* really used csi */
	u32 used_csi;		/* xuhf@rock-chips.com: v1.0.4 */
};

struct rkisp1_paraport_config {
	u32 cif_vsync;
	u32 cif_hsync;
	u32 cif_pclk;
	/* really used csi */
	u32 used_csi;		/* xuhf@rock-chips.com: v1.0.4 */
};

struct rkisp1_frm_intrvl {
	u32 numerator;
	u32 denominator;
};

struct rkisp1_strm_fmt {
	struct cif_isp10_frm_fmt frm_fmt;
	struct rkisp1_frm_intrvl frm_intrvl;
};

struct rkisp1_strm_fmt_desc {
	bool discrete_frmsize;
	struct {
		u32 width;
		u32 height;
	} min_frmsize;
	struct {
		u32 width;
		u32 height;
	} max_frmsize;
	enum cif_isp10_pix_fmt pix_fmt;
	bool discrete_intrvl;
	struct rkisp1_frm_intrvl min_intrvl;
	struct rkisp1_frm_intrvl max_intrvl;
	struct v4l2_rect defrect;
	u32 std_id;
};

struct rkisp1_ie_config {
	enum rkisp1_image_effect effect;
};

/* IS */
struct rkisp1_ism_params {
	unsigned int ctrl;
	unsigned int recenter;
	unsigned int h_offs;
	unsigned int v_offs;
	unsigned int h_size;
	unsigned int v_size;
	unsigned int max_dx;
	unsigned int max_dy;
	unsigned int displace;
};

struct rkisp1_ism_config {
	bool ism_en;
	struct rkisp1_ism_params ism_params;
	bool ism_update_needed;
};

struct rkisp_isp_config {
	bool si_enable;
	struct rkisp1_ie_config ie_config;
	struct rkisp1_ism_config ism_config;
	struct cif_isp10_frm_fmt input;
	struct cif_isp10_frm_fmt output;
};

struct rkisp1_config {
	void __iomem *base_addr;
	enum rkisp1_flash_mode flash_mode;
	enum rkisp1_inp input_sel;
	struct pltfrm_cam_itf cam_itf;
	bool out_of_buffer_stall;
};

enum rkisp1_isp_pad {
	RKISP1_ISP_PAD_SINK,
	RKISP1_ISP_PAD_SOURCE_PATH,
	RKISP1_ISP_PAD_SOURCE_STATS,
	//TODO: meta data pad ?
	RKISP1_ISP_PAD_MAX
};

struct rkisp1_isp_subdev {
	struct v4l2_subdev isp_sub_dev;
	struct media_pad pads[RKISP1_ISP_PAD_MAX];
	struct v4l2_ctrl_handler ctrl_handler;
	struct rkisp_isp_config isp_config;
	struct cif_isp10_isp_dev isp_dev;
};

struct rkisp1_img_src_exp {
	struct list_head list;
	struct cif_isp10_img_src_ext_ctrl *exp;
};

struct rkisp1_img_src_data {
	unsigned int v_frame_id;
	struct isp_supplemental_sensor_mode_data data;
};

struct rkisp1_img_src_exps {
	spinlock_t lock;	/* protect list */
	struct list_head list;

	struct mutex mutex;	/* protect frm_exp */
	struct rkisp1_img_src_data data[2];
	unsigned char exp_valid_frms;
};

enum rkisp1_isp_vs_cmd {
	RKISP1_VS_EXP = 0,
};

struct rkisp1_isp_vs_work {
	struct work_struct work;
	struct rkisp1_device *dev;
	enum rkisp1_isp_vs_cmd cmd;
	void *param;
};

#define RKISP1_MAX_BUS_CLK 8
struct rkisp1_device {
	unsigned int dev_id;
	struct device *dev;
	struct clk *isp_clk;
	struct clk *bus_clk[RKISP1_MAX_BUS_CLK];
	struct v4l2_device v4l2_dev;
	struct media_device media_dev;
	struct v4l2_subdev *subdevs[RKISP1_SD_MAX];
	int num_sensors;
	struct v4l2_async_notifier notifier;
	struct v4l2_async_subdev asd;

	struct cif_isp10_path_subdevs path_sdevs;
	struct cif_isp10_stream_vdevs strm_vdevs;
	struct rkisp1_isp_subdev isp_sdev;

	struct rkisp1_config config;
	enum rkisp1_pm_state pm_state;

	unsigned int img_src_cnt;	//TODO(zsq) this always be 1

	struct vb2_alloc_ctx *alloc_ctx;

	struct rkisp1_img_src_exps img_src_exps;

	int cif_streamon_cnt;
	void (*sof_event) (struct rkisp1_device * dev, __u32 frame_sequence);
	bool b_isp_frame_in;
	bool b_mi_frame_end;
	int otf_zsl_mode;
	struct flash_timeinfo_s flash_t;
};

/* Defines */
enum {
	RKISP1_ASYNC_YCFLT = 0x1,
	RKISP1_ASYNC_ISM = 0x2,
};

#define RKISP1_ALWAYS_ASYNC 0
#define RKISP1_ALWAYS_STALL_ON_NO_BUFS (false)

#define RKISP1_MI_IS_BUSY(dev) \
	(dev->strm_vdevs.mp_vdev.path_cfg.busy || \
	 dev->strm_vdevs.sp_vdev.path_cfg.busy)

/* Clean code starts from here */

int register_cifisp_isp_subdev(struct rkisp1_device *isp_dev,
			       struct v4l2_device *v4l2_dev);

void unregister_cifisp_isp_subdev(struct rkisp1_device *isp_dev);

int cif_isp10_mipi_isr(unsigned int mipi_mis, void *cntxt);

int cif_isp10_isp_isr(unsigned int isp_mis, void *cntxt);

int cif_isp10_set_pm_state(struct rkisp1_device *dev,
			   enum rkisp1_pm_state pm_state);

int cif_isp10_s_ctrl(struct rkisp1_device *dev,
		     const enum rkisp1_cid id, int val);

int cif_isp10_s_exp(struct rkisp1_device *dev,
		    struct cif_isp10_img_src_ext_ctrl *exp_ctrl);

void cif_isp10_sensor_mode_data_sync(struct rkisp1_device *dev,
				     unsigned int frame_id,
				     struct isp_supplemental_sensor_mode_data
				     *data);

const char *cif_isp10_stream_id_string(enum cif_isp10_stream_id stream_id);

const char *cif_isp10_interface_string(enum pltfrm_cam_itf_type itf);

const char *cif_isp10_state_string(enum cif_isp10_state state);

const char *rkisp1_pm_state_string(enum rkisp1_pm_state pm_state);

const char *rkisp1_inp_string(enum rkisp1_inp inp);

enum cif_isp10_pix_fmt img_src_v4l2_subdev_pix_fmt2cif_isp10_pix_fmt(int
								     img_src_pix_fmt);

const char *cif_isp10_pix_fmt_string(int pixfmt);

static inline struct rkisp1_device *sd_to_isp_dev(struct v4l2_subdev *sd)
{
	return container_of(sd->v4l2_dev, struct rkisp1_device, v4l2_dev);
}

static inline
    struct cif_isp10_stream *to_stream_by_id(struct rkisp1_device *dev,
					     enum cif_isp10_stream_id id)
{
	switch (id) {
	case RKISP1_STREAM_MP:
		return &dev->strm_vdevs.mp_vdev;
	case RKISP1_STREAM_SP:
		return &dev->strm_vdevs.sp_vdev;
	default:
		BUG();
	}
}

static inline
    struct rkisp1_device *stream_to_dev(struct cif_isp10_stream *stream)
{
	struct cif_isp10_stream_vdevs *stream_vdevs = NULL;

	if (RKISP1_STREAM_SP == stream->id)
		stream_vdevs = container_of(stream,
					    struct cif_isp10_stream_vdevs,
					    sp_vdev);
	else
		stream_vdevs = container_of(stream,
					    struct cif_isp10_stream_vdevs,
					    mp_vdev);

	return container_of(stream_vdevs, struct rkisp1_device, strm_vdevs);
}

#endif /* _RKISP1_H */
