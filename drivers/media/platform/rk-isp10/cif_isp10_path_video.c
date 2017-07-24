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

#include <media/v4l2-common.h>
#include <media/v4l2-controls_rockchip.h>
#include <media/v4l2-event.h>
#include <media/v4l2-fh.h>
#include <media/v4l2-ioctl.h>
#include <media/videobuf2-dma-contig.h>

#include "cif_isp10.h"
#include "cif_isp10_path_video.h"
#include "cif_isp10_regs.h"

extern int isp_pipeline_open(struct cif_isp10_pipeline *p,
			     struct media_entity *me, bool prepare);
extern int isp_pipeline_close(struct cif_isp10_pipeline *p);
extern int isp_pipeline_set_stream(struct cif_isp10_pipeline *p, bool on);

/* spinlock define */
spinlock_t iowrite32_verify_lock;

#define RKISP1_INVALID_BUFF_ADDR ((u32)~0)

struct v4l2_fmtdesc output_formats[MAX_NB_FORMATS];

static void cif_isp10_start_mi(struct rkisp1_device *dev,
			       bool start_mi_sp, bool start_mi_mp);

static void cif_isp10_stop_mi(struct rkisp1_device *dev,
			      bool stop_mi_sp, bool stop_mi_mp);

static int cif_isp10_mi_frame_end(struct rkisp1_device *dev,
				  enum cif_isp10_stream_id stream_id);

static const struct cif_isp10_fmt cif_isp10_output_formats[] = {
/* ************* YUV422 ************* */
	{
	 .name = "YUV422-Interleaved",
	 .fourcc = V4L2_PIX_FMT_YUYV,
	 .flags = 0,
	 .depth = 16,
	 .rotation = false,
	 .overlay = false,
	},
	{
	 .name = "YUV422-Interleaved",
	 .fourcc = V4L2_PIX_FMT_YUYV,
	 .flags = 0,
	 .depth = 16,
	 .rotation = false,
	 .overlay = false,
	},
	{
	 .name = "YVU422-Interleaved",
	 .fourcc = V4L2_PIX_FMT_UYVY,
	 .flags = 0,
	 .depth = 16,
	 .rotation = false,
	 .overlay = false,
	},
	{
	 .name = "YUV422-Planar",
	 .fourcc = V4L2_PIX_FMT_YUV422P,
	 .flags = 0,
	 .depth = 16,
	 .rotation = false,
	 .overlay = false,
	},
	{
	 .name = "YUV422-Semi-Planar",
	 .fourcc = V4L2_PIX_FMT_NV16,
	 .flags = 0,
	 .depth = 16,
	 .rotation = false,
	 .overlay = false,
	},
/* ************* YUV420 ************* */
	{
	 .name = "YUV420-Planar",
	 .fourcc = V4L2_PIX_FMT_YUV420,
	 .flags = 0,
	 .depth = 12,
	 .rotation = false,
	 .overlay = false,
	},
	{
	 .name = "YUV420-Planar",
	 .fourcc = V4L2_PIX_FMT_YUV420,
	 .flags = 0,
	 .depth = 12,
	 .rotation = false,
	 .overlay = false,
	},
	{
	 .name = "YVU420-Planar",
	 .fourcc = V4L2_PIX_FMT_YVU420,
	 .flags = 0,
	 .depth = 12,
	 .rotation = false,
	 .overlay = false,
	},
	{
	 .name = "YUV420-Semi-Planar",
	 .fourcc = V4L2_PIX_FMT_NV12,
	 .flags = 0,
	 .depth = 12,
	 .rotation = false,
	 .overlay = false,
	},
	{
	 .name = "YVU420-Semi-Planar",
	 .fourcc = V4L2_PIX_FMT_NV21,
	 .flags = 0,
	 .depth = 12,
	 .rotation = false,
	 .overlay = false,
	},
/* ************* YUV400 ************* */
	{
	 .name = "YVU400-Grey-Planar",
	 .fourcc = V4L2_PIX_FMT_GREY,
	 .flags = 0,
	 .depth = 8,
	 .rotation = false,
	 .overlay = false,
	},
/* ************* YUV444 ************* */
	{
	 .name = "YVU444-Planar",
	 .fourcc = V4L2_PIX_FMT_YUV444,
	 .flags = 0,
	 .depth = 16,
	 .rotation = false,
	 .overlay = false,
	},
	{
	 .name = "YVU444-Semi-Planar",
	 .fourcc = V4L2_PIX_FMT_NV24,
	 .flags = 0,
	 .depth = 16,
	 .rotation = false,
	 .overlay = false,
	},
/* ************ RGB565 *********** */
	{
	 .name = "RGB565",
	 .fourcc = V4L2_PIX_FMT_RGB565,
	 .flags = 0,
	 .depth = 16,
	 .rotation = false,
	 .overlay = false,
	},
/* ************ SGRBG8 *********** */
	{
	 .name = "SGRBG8",
	 .fourcc = V4L2_PIX_FMT_SGRBG8,
	 .flags = 0,
	 .depth = 8,
	 .rotation = false,
	 .overlay = false,
	},
};

static struct cif_isp10_buffer *to_cif_isp10_vb(struct vb2_v4l2_buffer *vb)
{
	return container_of(vb, struct cif_isp10_buffer, vb);
}

static struct vb2_queue *to_vb2_queue(struct file *file)
{
	struct video_device *vdev = video_devdata(file);
	struct cif_isp10_vdev_node *node = vdev_to_node(vdev);

	WARN_ON(!vdev);

	return &node->buf_queue;
}

static inline
    struct cif_isp10_stream *node_to_stream(struct cif_isp10_vdev_node *node)
{
	return container_of(node, struct cif_isp10_stream, vnode);
}

static enum cif_isp10_stream_id file_to_stream_id(struct file *file)
{
	struct video_device *vdev = video_devdata(file);
	struct cif_isp10_vdev_node *node = vdev_to_node(vdev);
	struct cif_isp10_stream *stream =
	    container_of(node, struct cif_isp10_stream, vnode);

	return stream->id;
}

static enum cif_isp10_stream_id queue_to_stream_id(struct vb2_queue *queue)
{
	struct cif_isp10_vdev_node *node = queue_to_node(queue);

	return node_to_stream(node)->id;
}

static const char *cif_isp10_v4l2_buf_type_string(enum v4l2_buf_type buf_type)
{
	switch (buf_type) {
	case V4L2_BUF_TYPE_VIDEO_CAPTURE:
		return "VIDEO_CAPTURE";
	case V4L2_BUF_TYPE_VIDEO_OUTPUT:
		return "VIDEO_OUTPUT";
	default:
		break;
	}
	return "UNKNOWN/UNSUPPORTED";
}

static enum cif_isp10_pix_fmt cif_isp10_v4l2_pix_fmt2cif_isp10_pix_fmt(u32
								       v4l2_pix_fmt)
{
	switch (v4l2_pix_fmt) {
	case V4L2_PIX_FMT_GREY:
		return CIF_YUV400;
	case V4L2_PIX_FMT_YUV420:
		return CIF_YUV420P;
	case V4L2_PIX_FMT_YVU420:
		return CIF_YVU420P;
	case V4L2_PIX_FMT_NV12:
		return CIF_YUV420SP;
	case V4L2_PIX_FMT_NV21:
		return CIF_YVU420SP;
	case V4L2_PIX_FMT_YUYV:
		return CIF_YUV422I;
	case V4L2_PIX_FMT_UYVY:
		return CIF_UYV422I;
	case V4L2_PIX_FMT_YUV422P:
		return CIF_YUV422P;
	case V4L2_PIX_FMT_NV16:
		return CIF_YUV422SP;
	case V4L2_PIX_FMT_YUV444:
		return CIF_YUV444P;
	case V4L2_PIX_FMT_NV24:
		return CIF_YUV444SP;
	case V4L2_PIX_FMT_RGB565:
		return CIF_RGB565;
	case V4L2_PIX_FMT_RGB24:
		return CIF_RGB888;
	case V4L2_PIX_FMT_SBGGR8:
		return CIF_BAYER_SBGGR8;
	case V4L2_PIX_FMT_SGBRG8:
		return CIF_BAYER_SGBRG8;
	case V4L2_PIX_FMT_SGRBG8:
		return CIF_BAYER_SGRBG8;
	case V4L2_PIX_FMT_SRGGB8:
		return CIF_BAYER_SRGGB8;
	case V4L2_PIX_FMT_SBGGR10:
		return CIF_BAYER_SBGGR10;
	case V4L2_PIX_FMT_SGBRG10:
		return CIF_BAYER_SGBRG10;
	case V4L2_PIX_FMT_SGRBG10:
		return CIF_BAYER_SGRBG10;
	case V4L2_PIX_FMT_SRGGB10:
		return CIF_BAYER_SRGGB10;
	case V4L2_PIX_FMT_SBGGR12:
		return CIF_BAYER_SBGGR12;
	case V4L2_PIX_FMT_SGBRG12:
		return CIF_BAYER_SGBRG12;
	case V4L2_PIX_FMT_SGRBG12:
		return CIF_BAYER_SGRBG12;
	case V4L2_PIX_FMT_SRGGB12:
		return CIF_BAYER_SRGGB12;
	default:
		cif_isp10_pltfrm_pr_err(NULL,
					"unknown or unsupported V4L2 pixel format %c%c%c%c\n",
					(u8) (v4l2_pix_fmt & 0xff),
					(u8) ((v4l2_pix_fmt >> 8) & 0xff),
					(u8) ((v4l2_pix_fmt >> 16) & 0xff),
					(u8) ((v4l2_pix_fmt >> 24) & 0xff));
		return CIF_UNKNOWN_FORMAT;
	}
}

void cif_isp10_init_video_output_formats(void)
{
	unsigned int i = 0;
	int ret = 0;		/* RF */
	int xgold_num_format = 0;

	/* RF */
	xgold_num_format =
		(sizeof(cif_isp10_output_formats) / sizeof(struct cif_isp10_fmt));

	for (i = 0; i < xgold_num_format; i++) {
		struct v4l2_fmtdesc fmtdesc;

		memset(&fmtdesc, 0, sizeof(fmtdesc));
		fmtdesc.index = i;
		fmtdesc.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;

		strlcpy((&fmtdesc)->description,
			cif_isp10_output_formats[(&fmtdesc)->index].name,
			sizeof((&fmtdesc)->description));
		(&fmtdesc)->pixelformat =
		    cif_isp10_output_formats[(&fmtdesc)->index].fourcc;
		(&fmtdesc)->flags =
		    cif_isp10_output_formats[(&fmtdesc)->index].flags;

		if (ret < 0)
			break;

		output_formats[i] = fmtdesc;
	}
}

static struct v4l2_fmtdesc *get_cif_isp10_output_format_desc(int index)
{
	if ((index < 0) || (index > ARRAY_SIZE(cif_isp10_output_formats)))
		return NULL;

	return &output_formats[index];
}

static u32 cif_isp10_calc_llength(u32 width,
				  u32 stride, enum cif_isp10_pix_fmt pix_fmt)
{
	if (stride == 0)
		return width;

	if (RKISP1_PIX_FMT_IS_YUV(pix_fmt)) {
		u32 num_cplanes =
		    RKISP1_PIX_FMT_YUV_GET_NUM_CPLANES(pix_fmt);
		if (num_cplanes == 0)
			return 8 * stride / RKISP1_PIX_FMT_GET_BPP(pix_fmt);
		else
			return stride;
	} else if (RKISP1_PIX_FMT_IS_RGB(pix_fmt)) {
		return 8 * stride / RKISP1_PIX_FMT_GET_BPP(pix_fmt);
	} else {
		return width;
	}
}

static int cif_isp10_s_fmt_mp(struct rkisp1_device *dev,
			      struct rkisp1_strm_fmt *strm_fmt, u32 stride)
{
	cif_isp10_pltfrm_pr_dbg(dev->dev,
				"%s %dx%d@%d/%dfps, stride = %d, quantization: %d\n",
				cif_isp10_pix_fmt_string(strm_fmt->frm_fmt.
							 pix_fmt),
				strm_fmt->frm_fmt.width,
				strm_fmt->frm_fmt.height,
				strm_fmt->frm_intrvl.numerator,
				strm_fmt->frm_intrvl.denominator, stride,
				strm_fmt->frm_fmt.quantization);

	/* TBD: check whether format is a valid format for MP */

	if (RKISP1_PIX_FMT_IS_RAW_BAYER(strm_fmt->frm_fmt.pix_fmt)) {
		if ((dev->strm_vdevs.sp_vdev.state ==
		     RKISP1_STATE_READY) ||
		    (dev->strm_vdevs.mp_vdev.state ==
		     RKISP1_STATE_STREAMING))
			cif_isp10_pltfrm_pr_warn(dev->dev,
						 "cannot output RAW data when SP is active, you "
						 "will not be able to (re-)start streaming\n");
		dev->strm_vdevs.mi_config.raw_enable = true;
	}

	dev->strm_vdevs.mp_vdev.path_cfg.output = strm_fmt->frm_fmt;
	dev->strm_vdevs.mp_vdev.path_cfg.output.stride = stride;

	dev->strm_vdevs.mp_vdev.path_cfg.llength =
	    cif_isp10_calc_llength(strm_fmt->frm_fmt.width,
				   stride, strm_fmt->frm_fmt.pix_fmt);
	cif_isp10_pltfrm_pr_dbg(dev->dev,
				"mp llength=0x%x\n",
				dev->strm_vdevs.mp_vdev.path_cfg.llength);

	dev->strm_vdevs.mp_vdev.updt_cfg = true;
	dev->strm_vdevs.mp_vdev.state = RKISP1_STATE_READY;

	return 0;
}

static int cif_isp10_s_fmt_sp(struct rkisp1_device *dev,
			      struct rkisp1_strm_fmt *strm_fmt, u32 stride)
{
	cif_isp10_pltfrm_pr_dbg(dev->dev,
				"%s %dx%d@%d/%dfps, stride = %d, quantization: %d\n",
				cif_isp10_pix_fmt_string(strm_fmt->frm_fmt.
							 pix_fmt),
				strm_fmt->frm_fmt.width,
				strm_fmt->frm_fmt.height,
				strm_fmt->frm_intrvl.numerator,
				strm_fmt->frm_intrvl.denominator, stride,
				strm_fmt->frm_fmt.quantization);

	if (dev->strm_vdevs.mi_config.raw_enable)
		cif_isp10_pltfrm_pr_warn(dev->dev,
					 "cannot activate SP when MP is set to RAW data output, "
					 "you will not be able to (re-)start streaming\n");

	/* TBD: more detailed check whether format is a valid format for SP */
	/* TBD: remove the mode stuff */
	if (!RKISP1_PIX_FMT_IS_YUV(strm_fmt->frm_fmt.pix_fmt) &&
	    !RKISP1_PIX_FMT_IS_RGB(strm_fmt->frm_fmt.pix_fmt)) {
		cif_isp10_pltfrm_pr_err(dev->dev,
					"format %s %dx%d@%d/%dfps, stride = %d not supported "
					"on SP\n",
					cif_isp10_pix_fmt_string
					(strm_fmt->frm_fmt.pix_fmt),
					strm_fmt->frm_fmt.width,
					strm_fmt->frm_fmt.height,
					strm_fmt->frm_intrvl.numerator,
					strm_fmt->frm_intrvl.denominator,
					stride);
		return -EINVAL;
	}

	dev->strm_vdevs.sp_vdev.path_cfg.output = strm_fmt->frm_fmt;
	dev->strm_vdevs.sp_vdev.path_cfg.llength =
	    cif_isp10_calc_llength(strm_fmt->frm_fmt.width,
				   stride, strm_fmt->frm_fmt.pix_fmt);

	dev->strm_vdevs.sp_vdev.updt_cfg = true;
	dev->strm_vdevs.sp_vdev.state = RKISP1_STATE_READY;

	return 0;
}

static int cif_isp10_s_fmt(struct rkisp1_device *dev,
			   enum cif_isp10_stream_id stream_id,
			   struct rkisp1_strm_fmt *strm_fmt, u32 stride)
{
	cif_isp10_pltfrm_pr_dbg(NULL, "%s\n",
				cif_isp10_stream_id_string(stream_id));

	switch (stream_id) {
	case RKISP1_STREAM_SP:
		return cif_isp10_s_fmt_sp(dev, strm_fmt, stride);
	case RKISP1_STREAM_MP:
		return cif_isp10_s_fmt_mp(dev, strm_fmt, stride);
	default:
		cif_isp10_pltfrm_pr_err(NULL,
					"unknown/unsupported stream ID %d\n",
					stream_id);
		return -EINVAL;
	}

	return 0;
}

static int
rkisp1_config_stream_path(struct rkisp1_device *dev, u32 stream_ids)
{
	u32 dpcl = cif_ioread32(dev->config.base_addr + CIF_VI_DPCL);

	cif_isp10_pltfrm_pr_dbg(dev->dev, "\n");

	/* chan_mode */
	if (stream_ids & RKISP1_STREAM_SP)
		dpcl |= CIF_VI_DPCL_CHAN_MODE_SP;

	if (stream_ids & RKISP1_STREAM_MP) {
		dpcl |= CIF_VI_DPCL_CHAN_MODE_MP;
		dpcl |= CIF_VI_DPCL_MP_MUX_MRSZ_MI;
	}
	cif_iowrite32(dpcl, dev->config.base_addr + CIF_VI_DPCL);

	cif_isp10_pltfrm_pr_dbg(dev->dev, "CIF_DPCL 0x%08x\n", dpcl);

	return 0;
}

static int rkisp1_config_mi_mp(struct rkisp1_device *dev)
{
	enum cif_isp10_pix_fmt out_pix_fmt =
	    dev->strm_vdevs.mp_vdev.path_cfg.output.pix_fmt;
	u32 llength = dev->strm_vdevs.mp_vdev.path_cfg.llength;
	u32 width = dev->strm_vdevs.mp_vdev.path_cfg.output.width;
	u32 height = dev->strm_vdevs.mp_vdev.path_cfg.output.height;
	u32 writeformat = RKISP1_BUFF_FMT_PLANAR;
	u32 swap_cb_cr = 0;
	u32 bpp = RKISP1_PIX_FMT_GET_BPP(out_pix_fmt);
	u32 size = llength * height * bpp / 8;
	u32 mi_ctrl;

	cif_isp10_pltfrm_pr_dbg(dev->dev,
				"%s %dx%d, llength = %d\n",
				cif_isp10_pix_fmt_string(out_pix_fmt),
				width, height, llength);

	dev->strm_vdevs.mp_vdev.path_cfg.y_size = size;
	dev->strm_vdevs.mp_vdev.path_cfg.cb_size = 0;
	dev->strm_vdevs.mp_vdev.path_cfg.cr_size = 0;
	if (RKISP1_PIX_FMT_IS_YUV(out_pix_fmt)) {
		u32 num_cplanes =
		    RKISP1_PIX_FMT_YUV_GET_NUM_CPLANES(out_pix_fmt);
		if (num_cplanes == 0) {
			writeformat = RKISP1_BUFF_FMT_INTERLEAVED;
		} else {
			dev->strm_vdevs.mp_vdev.path_cfg.y_size =
			    (dev->strm_vdevs.mp_vdev.path_cfg.y_size * 4) /
			    (4 +
			     (RKISP1_PIX_FMT_YUV_GET_X_SUBS(out_pix_fmt) *
			      RKISP1_PIX_FMT_YUV_GET_Y_SUBS(out_pix_fmt) /
			      2));

			dev->strm_vdevs.mp_vdev.path_cfg.cb_size =
			    size - dev->strm_vdevs.mp_vdev.path_cfg.y_size;

			if (num_cplanes == 1) {
				writeformat = RKISP1_BUFF_FMT_SEMIPLANAR;
			} else if (num_cplanes == 2) {
				writeformat = RKISP1_BUFF_FMT_PLANAR;
				dev->strm_vdevs.mp_vdev.path_cfg.cb_size /= 2;
			}
			/* for U<->V swapping: */
			dev->strm_vdevs.mp_vdev.path_cfg.cr_size =
			    dev->strm_vdevs.mp_vdev.path_cfg.cb_size;
		}
		if (RKISP1_PIX_FMT_YUV_IS_UV_SWAPPED(out_pix_fmt))
			swap_cb_cr = CIF_MI_XTD_FMT_CTRL_MP_CB_CR_SWAP;

		if (writeformat == RKISP1_BUFF_FMT_SEMIPLANAR) {
			dev->strm_vdevs.mp_vdev.path_cfg.cb_offs =
			    dev->strm_vdevs.mp_vdev.path_cfg.y_size;
			dev->strm_vdevs.mp_vdev.path_cfg.cr_offs =
			    dev->strm_vdevs.mp_vdev.path_cfg.cb_offs;
		} else if (writeformat == RKISP1_BUFF_FMT_PLANAR) {
			if (swap_cb_cr) {
				swap_cb_cr = 0;
				dev->strm_vdevs.mp_vdev.path_cfg.cr_offs =
				    dev->strm_vdevs.mp_vdev.path_cfg.y_size;
				dev->strm_vdevs.mp_vdev.path_cfg.cb_offs =
				    dev->strm_vdevs.mp_vdev.path_cfg.cr_offs +
				    dev->strm_vdevs.mp_vdev.path_cfg.cr_size;
			} else {
				dev->strm_vdevs.mp_vdev.path_cfg.cb_offs =
				    dev->strm_vdevs.mp_vdev.path_cfg.y_size;
				dev->strm_vdevs.mp_vdev.path_cfg.cr_offs =
				    dev->strm_vdevs.mp_vdev.path_cfg.cb_offs +
				    dev->strm_vdevs.mp_vdev.path_cfg.cb_size;
			}
		}
	} else if (RKISP1_PIX_FMT_IS_RAW_BAYER(out_pix_fmt)) {
		if (RKISP1_PIX_FMT_GET_BPP(out_pix_fmt) > 8) {
			writeformat = RKISP1_BUFF_FMT_RAW12;
			dev->strm_vdevs.mp_vdev.path_cfg.y_size = width *
			    height * 2;
		} else {
			writeformat = RKISP1_BUFF_FMT_RAW8;
			dev->strm_vdevs.mp_vdev.path_cfg.y_size = width *
			    height;
		}
		dev->strm_vdevs.mp_vdev.path_cfg.cb_offs = 0;
		dev->strm_vdevs.mp_vdev.path_cfg.cr_offs = 0;
		dev->strm_vdevs.mp_vdev.path_cfg.cb_size = 0;
		dev->strm_vdevs.mp_vdev.path_cfg.cr_size = 0;
	}

	cif_iowrite32_verify(dev->strm_vdevs.mp_vdev.path_cfg.y_size,
			     dev->config.base_addr + CIF_MI_MP_Y_SIZE_INIT,
			     CIF_MI_ADDR_SIZE_ALIGN_MASK);
	cif_iowrite32_verify(dev->strm_vdevs.mp_vdev.path_cfg.cb_size,
			     dev->config.base_addr + CIF_MI_MP_CB_SIZE_INIT,
			     CIF_MI_ADDR_SIZE_ALIGN_MASK);
	cif_iowrite32_verify(dev->strm_vdevs.mp_vdev.path_cfg.cr_size,
			     dev->config.base_addr + CIF_MI_MP_CR_SIZE_INIT,
			     CIF_MI_ADDR_SIZE_ALIGN_MASK);
	cif_iowrite32OR_verify(CIF_MI_MP_FRAME,
			       dev->config.base_addr + CIF_MI_IMSC, ~0);

	if (swap_cb_cr) {
		cif_iowrite32OR(swap_cb_cr,
				dev->config.base_addr + CIF_MI_XTD_FORMAT_CTRL);
	}

	mi_ctrl = cif_ioread32(dev->config.base_addr + CIF_MI_CTRL) |
	    CIF_MI_CTRL_MP_WRITE_FMT(writeformat) |
	    CIF_MI_CTRL_BURST_LEN_LUM_64 |
	    CIF_MI_CTRL_BURST_LEN_CHROM_64 |
	    CIF_MI_CTRL_INIT_BASE_EN |
	    CIF_MI_CTRL_INIT_OFFSET_EN | CIF_MI_MP_AUTOUPDATE_ENABLE;

	cif_iowrite32_verify(mi_ctrl, dev->config.base_addr + CIF_MI_CTRL, ~0);

	cif_isp10_pltfrm_pr_dbg(dev->dev,
				"\n  MI_CTRL 0x%08x\n"
				"  MI_STATUS 0x%08x\n"
				"  MI_MP_Y_SIZE %d\n"
				"  MI_MP_CB_SIZE %d\n"
				"  MI_MP_CR_SIZE %d\n",
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_CTRL),
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_STATUS),
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_MP_Y_SIZE_INIT),
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_MP_CB_SIZE_INIT),
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_MP_CR_SIZE_INIT));

	return 0;
}

static int rkisp1_config_mi_sp(struct rkisp1_device *dev)
{
	enum cif_isp10_pix_fmt out_pix_fmt =
	    dev->strm_vdevs.sp_vdev.path_cfg.output.pix_fmt;
	enum cif_isp10_pix_fmt in_pix_fmt =
	    dev->strm_vdevs.sp_vdev.path_cfg.output.pix_fmt;
	u32 llength = dev->strm_vdevs.sp_vdev.path_cfg.llength;
	u32 width = dev->strm_vdevs.sp_vdev.path_cfg.output.width;
	u32 height = dev->strm_vdevs.sp_vdev.path_cfg.output.height;
	u32 writeformat = RKISP1_BUFF_FMT_PLANAR;
	u32 swap_cb_cr = 0;
	u32 bpp = RKISP1_PIX_FMT_GET_BPP(out_pix_fmt);
	u32 size = llength * height * bpp / 8;
	u32 input_format = 0;
	u32 output_format;
	u32 mi_ctrl;

	cif_isp10_pltfrm_pr_dbg(dev->dev,
				"%s %dx%d, llength = %d\n",
				cif_isp10_pix_fmt_string(out_pix_fmt),
				width, height, llength);

	if (!RKISP1_PIX_FMT_IS_YUV(in_pix_fmt)) {
		cif_isp10_pltfrm_pr_err(dev->dev,
					"unsupported format %s (must be YUV)\n",
					cif_isp10_pix_fmt_string(in_pix_fmt));
		return -EINVAL;
	}

	dev->strm_vdevs.sp_vdev.path_cfg.y_size = size;
	dev->strm_vdevs.sp_vdev.path_cfg.cb_size = 0;
	dev->strm_vdevs.sp_vdev.path_cfg.cr_size = 0;
	if (RKISP1_PIX_FMT_IS_YUV(out_pix_fmt)) {
		u32 num_cplanes =
		    RKISP1_PIX_FMT_YUV_GET_NUM_CPLANES(out_pix_fmt);
		if (num_cplanes == 0) {
			writeformat = RKISP1_BUFF_FMT_INTERLEAVED;
		} else {
			dev->strm_vdevs.sp_vdev.path_cfg.y_size =
			    (dev->strm_vdevs.sp_vdev.path_cfg.y_size * 4) /
			    (4 +
			     (RKISP1_PIX_FMT_YUV_GET_X_SUBS(out_pix_fmt) *
			      RKISP1_PIX_FMT_YUV_GET_Y_SUBS(out_pix_fmt) /
			      2));
			dev->strm_vdevs.sp_vdev.path_cfg.cb_size =
			    size - dev->strm_vdevs.sp_vdev.path_cfg.y_size;
			if (num_cplanes == 1) {
				writeformat = RKISP1_BUFF_FMT_SEMIPLANAR;
			} else if (num_cplanes == 2) {
				writeformat = RKISP1_BUFF_FMT_PLANAR;
				dev->strm_vdevs.sp_vdev.path_cfg.cb_size /= 2;
			}
			/* for U<->V swapping: */
			dev->strm_vdevs.sp_vdev.path_cfg.cr_size =
			    dev->strm_vdevs.sp_vdev.path_cfg.cb_size;
		}
		if (RKISP1_PIX_FMT_YUV_IS_UV_SWAPPED(out_pix_fmt))
			swap_cb_cr = CIF_MI_XTD_FMT_CTRL_SP_CB_CR_SWAP;

		if ((RKISP1_PIX_FMT_YUV_GET_X_SUBS(out_pix_fmt) == 0) &&
		    (RKISP1_PIX_FMT_YUV_GET_Y_SUBS(out_pix_fmt) == 0))
			output_format = CIF_MI_CTRL_SP_OUTPUT_FMT_YUV400;
		else if ((RKISP1_PIX_FMT_YUV_GET_X_SUBS(out_pix_fmt) == 2) &&
			 (RKISP1_PIX_FMT_YUV_GET_Y_SUBS(out_pix_fmt) == 2))
			output_format = CIF_MI_CTRL_SP_OUTPUT_FMT_YUV420;
		else if ((RKISP1_PIX_FMT_YUV_GET_X_SUBS(out_pix_fmt) == 2) &&
			 (RKISP1_PIX_FMT_YUV_GET_Y_SUBS(out_pix_fmt) == 4))
			output_format = CIF_MI_CTRL_SP_OUTPUT_FMT_YUV422;
		else if ((RKISP1_PIX_FMT_YUV_GET_X_SUBS(out_pix_fmt) == 4) &&
			 (RKISP1_PIX_FMT_YUV_GET_Y_SUBS(out_pix_fmt) == 4))
			output_format = CIF_MI_CTRL_SP_OUTPUT_FMT_YUV444;
		else {
			cif_isp10_pltfrm_pr_err(dev->dev,
						"unsupported YUV output format %s\n",
						cif_isp10_pix_fmt_string
						(out_pix_fmt));
			return -EINVAL;
		}
	} else if (RKISP1_PIX_FMT_IS_RGB(out_pix_fmt)) {
		if (out_pix_fmt == CIF_RGB565) {
			output_format = CIF_MI_CTRL_SP_OUTPUT_FMT_RGB565;
		} else if (out_pix_fmt == CIF_RGB666) {
			output_format = CIF_MI_CTRL_SP_OUTPUT_FMT_RGB666;
		} else if (out_pix_fmt == CIF_RGB888) {
			output_format = CIF_MI_CTRL_SP_OUTPUT_FMT_RGB888;
		} else {
			cif_isp10_pltfrm_pr_err(dev->dev,
						"unsupported RGB output format %s\n",
						cif_isp10_pix_fmt_string
						(out_pix_fmt));
			return -EINVAL;
		}
	} else {
		cif_isp10_pltfrm_pr_err(dev->dev,
					"unsupported output format %s\n",
					cif_isp10_pix_fmt_string(out_pix_fmt));
		return -EINVAL;
	}

	if ((RKISP1_PIX_FMT_YUV_GET_X_SUBS(in_pix_fmt) == 0) &&
	    (RKISP1_PIX_FMT_YUV_GET_Y_SUBS(in_pix_fmt) == 0))
		input_format = CIF_MI_CTRL_SP_INPUT_FMT_YUV400;
	else if ((RKISP1_PIX_FMT_YUV_GET_X_SUBS(in_pix_fmt) == 2) &&
		 (RKISP1_PIX_FMT_YUV_GET_Y_SUBS(in_pix_fmt) == 2))
		input_format = CIF_MI_CTRL_SP_INPUT_FMT_YUV420;
	else if ((RKISP1_PIX_FMT_YUV_GET_X_SUBS(in_pix_fmt) == 2) &&
		 (RKISP1_PIX_FMT_YUV_GET_Y_SUBS(in_pix_fmt) == 4))
		input_format = CIF_MI_CTRL_SP_INPUT_FMT_YUV422;
	else if ((RKISP1_PIX_FMT_YUV_GET_X_SUBS(in_pix_fmt) == 4) &&
		 (RKISP1_PIX_FMT_YUV_GET_Y_SUBS(in_pix_fmt) == 4))
		input_format = CIF_MI_CTRL_SP_INPUT_FMT_YUV444;
	else {
		cif_isp10_pltfrm_pr_err(dev->dev,
					"unsupported YUV input format %s\n",
					cif_isp10_pix_fmt_string(in_pix_fmt));
		return -EINVAL;
	}

	if (writeformat == RKISP1_BUFF_FMT_SEMIPLANAR) {
		dev->strm_vdevs.sp_vdev.path_cfg.cb_offs =
		    dev->strm_vdevs.sp_vdev.path_cfg.y_size;
		dev->strm_vdevs.sp_vdev.path_cfg.cr_offs =
		    dev->strm_vdevs.sp_vdev.path_cfg.cb_offs;
	} else if (writeformat == RKISP1_BUFF_FMT_PLANAR) {
		if (swap_cb_cr) {
			swap_cb_cr = 0;
			dev->strm_vdevs.sp_vdev.path_cfg.cr_offs =
			    dev->strm_vdevs.sp_vdev.path_cfg.y_size;
			dev->strm_vdevs.sp_vdev.path_cfg.cb_offs =
			    dev->strm_vdevs.sp_vdev.path_cfg.cr_offs +
			    dev->strm_vdevs.sp_vdev.path_cfg.cr_size;
		} else {
			dev->strm_vdevs.sp_vdev.path_cfg.cb_offs =
			    dev->strm_vdevs.sp_vdev.path_cfg.y_size;
			dev->strm_vdevs.sp_vdev.path_cfg.cr_offs =
			    dev->strm_vdevs.sp_vdev.path_cfg.cb_offs +
			    dev->strm_vdevs.sp_vdev.path_cfg.cb_size;
		}
	}

	cif_isp10_pltfrm_pr_dbg(NULL, "%d\n", __LINE__);

	cif_iowrite32_verify(dev->strm_vdevs.sp_vdev.path_cfg.y_size,
			     dev->config.base_addr + CIF_MI_SP_Y_SIZE_INIT,
			     CIF_MI_ADDR_SIZE_ALIGN_MASK);

	cif_isp10_pltfrm_pr_dbg(NULL, "%d\n", __LINE__);
	cif_iowrite32_verify(dev->strm_vdevs.sp_vdev.path_cfg.y_size,
			     dev->config.base_addr + CIF_MI_SP_Y_PIC_SIZE,
			     CIF_MI_ADDR_SIZE_ALIGN_MASK);
	cif_iowrite32_verify(dev->strm_vdevs.sp_vdev.path_cfg.cb_size,
			     dev->config.base_addr + CIF_MI_SP_CB_SIZE_INIT,
			     CIF_MI_ADDR_SIZE_ALIGN_MASK);
	cif_iowrite32_verify(dev->strm_vdevs.sp_vdev.path_cfg.cr_size,
			     dev->config.base_addr + CIF_MI_SP_CR_SIZE_INIT,
			     CIF_MI_ADDR_SIZE_ALIGN_MASK);
	cif_iowrite32_verify(width,
			     dev->config.base_addr + CIF_MI_SP_Y_PIC_WIDTH,
			     ~0x3);
	cif_iowrite32_verify(height,
			     dev->config.base_addr + CIF_MI_SP_Y_PIC_HEIGHT,
			     ~0x3);
	cif_iowrite32_verify(llength,
			     dev->config.base_addr + CIF_MI_SP_Y_LLENGTH, ~0x3);
	cif_iowrite32OR_verify(CIF_MI_SP_FRAME,
			       dev->config.base_addr + CIF_MI_IMSC, ~0);

	if (swap_cb_cr) {
		cif_iowrite32OR(swap_cb_cr,
				dev->config.base_addr + CIF_MI_XTD_FORMAT_CTRL);
	}

	cif_isp10_pltfrm_pr_dbg(NULL, "%d\n", __LINE__);

	mi_ctrl = cif_ioread32(dev->config.base_addr + CIF_MI_CTRL) |
	    CIF_MI_CTRL_SP_WRITE_FMT(writeformat) |
	    input_format |
	    output_format |
	    CIF_MI_CTRL_BURST_LEN_LUM_64 |
	    CIF_MI_CTRL_BURST_LEN_CHROM_64 |
	    CIF_MI_CTRL_INIT_BASE_EN |
	    CIF_MI_CTRL_INIT_OFFSET_EN | CIF_MI_SP_AUTOUPDATE_ENABLE;
	cif_iowrite32_verify(mi_ctrl, dev->config.base_addr + CIF_MI_CTRL, ~0);

	cif_isp10_pltfrm_pr_dbg(dev->dev,
				"\n  MI_CTRL 0x%08x\n"
				"  MI_STATUS 0x%08x\n"
				"  MI_SP_Y_SIZE %d\n"
				"  MI_SP_CB_SIZE %d\n"
				"  MI_SP_CR_SIZE %d\n"
				"  MI_SP_PIC_WIDTH %d\n"
				"  MI_SP_PIC_HEIGHT %d\n"
				"  MI_SP_PIC_LLENGTH %d\n"
				"  MI_SP_PIC_SIZE %d\n",
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_CTRL),
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_STATUS),
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_SP_Y_SIZE_INIT),
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_SP_CB_SIZE_INIT),
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_SP_CR_SIZE_INIT),
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_SP_Y_PIC_WIDTH),
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_SP_Y_PIC_HEIGHT),
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_SP_Y_LLENGTH),
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_SP_Y_PIC_SIZE));

	return 0;
}

static int cif_isp10_stream_stop_sp(struct rkisp1_device *dev)
{
	int ret = 0;
	unsigned long flags = 0;

	if (!dev->strm_vdevs.mi_config.async_updt) {
		local_irq_save(flags);
		cif_isp10_stop_mi(dev, true, false);
		local_irq_restore(flags);
	}

	if (dev->strm_vdevs.sp_vdev.state != RKISP1_STATE_STREAMING)
		return 0;

	dev->strm_vdevs.sp_vdev.stop = true;
	ret = cif_isp10_pltfrm_event_wait_timeout(dev->dev,
						  &dev->strm_vdevs.sp_vdev.done,
						  dev->strm_vdevs.
						  sp_vdev.state !=
						  RKISP1_STATE_STREAMING,
						  1000000);
	if (ret < 0) {
		cif_isp10_pltfrm_pr_warn(NULL,
					 "waiting on event returned with error %d\n",
					 ret);
		return ret;
	}
	dev->strm_vdevs.sp_vdev.stop = false;
	if (dev->strm_vdevs.sp_vdev.path_cfg.busy)
		cif_isp10_pltfrm_pr_warn(NULL,
					 "SP path still active while stopping it\n");

	return 0;
}

static int cif_isp10_stream_stop_mp(struct rkisp1_device *dev)
{
	int ret = 0;
	unsigned long flags = 0;

	if (!dev->strm_vdevs.mi_config.async_updt) {
		local_irq_save(flags);
		cif_isp10_stop_mi(dev, false, true);
		local_irq_restore(flags);
	}

	if (dev->strm_vdevs.mp_vdev.state != RKISP1_STATE_STREAMING)
		return 0;

	dev->strm_vdevs.mp_vdev.stop = true;
	ret = cif_isp10_pltfrm_event_wait_timeout(dev->dev,
						  &dev->strm_vdevs.mp_vdev.done,
						  dev->strm_vdevs.
						  mp_vdev.state !=
						  RKISP1_STATE_STREAMING,
						  1000000);
	if (ret < 0) {
		cif_isp10_pltfrm_pr_warn(NULL,
					 "waiting on event returned with error %d\n",
					 ret);
		return 0;
	}
	dev->strm_vdevs.mp_vdev.stop = false;
	if (dev->strm_vdevs.mp_vdev.path_cfg.busy)
		cif_isp10_pltfrm_pr_warn(NULL,
					 "MP path still active while stopping it\n");

	return 0;
}

int cif_isp10_streamon(struct rkisp1_device *dev, u32 stream_ids)
{
	int ret = 0;
	bool streamon_sp = stream_ids & RKISP1_STREAM_SP;
	bool streamon_mp = stream_ids & RKISP1_STREAM_MP;
	struct cif_isp10_vdev_node *node;

	cif_isp10_pltfrm_pr_dbg(dev->dev,
				"SP state = %s, MP state = %s, "
				"streamon SP = %d, streamon MP = %d\n",
				cif_isp10_state_string(dev->strm_vdevs.sp_vdev.
						       state),
				cif_isp10_state_string(dev->strm_vdevs.mp_vdev.
						       state), streamon_sp,
				streamon_mp);

	if (!((streamon_sp &&
	       (dev->strm_vdevs.sp_vdev.state != RKISP1_STATE_STREAMING)) ||
	      (streamon_mp &&
	       (dev->strm_vdevs.mp_vdev.state != RKISP1_STATE_STREAMING))))
		return 0;

	if (streamon_sp &&
	    (dev->strm_vdevs.sp_vdev.state != RKISP1_STATE_READY)) {
		cif_isp10_pltfrm_pr_err(dev->dev,
					"cannot start streaming on SP path, "
					"path not yet enabled\n");
		return -EBUSY;
	}

	if (streamon_mp &&
	    (dev->strm_vdevs.mp_vdev.state != RKISP1_STATE_READY)) {
		cif_isp10_pltfrm_pr_err(dev->dev,
					"cannot start streaming on MP path, path not yet "
					"enabled\n");
		return -EBUSY;
	}

	if (streamon_sp && dev->strm_vdevs.mi_config.raw_enable &&
	    (streamon_mp ||
	     (dev->strm_vdevs.mp_vdev.state == RKISP1_STATE_STREAMING))) {
		cif_isp10_pltfrm_pr_err(dev->dev,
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
		cif_isp10_stream_stop_sp(dev);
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
		cif_isp10_stream_stop_mp(dev);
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

int cif_isp10_streamoff(struct rkisp1_device *dev, u32 stream_ids)
{
	int ret = 0;
	bool streamoff_sp = stream_ids & RKISP1_STREAM_SP;
	bool streamoff_mp = stream_ids & RKISP1_STREAM_MP;
	struct cif_isp10_vdev_node *node;

	cif_isp10_pltfrm_pr_dbg(dev->dev,
				"SP state = %s, MP state = %s, streamoff SP = %d, "
				"streamoff MP = %d\n",
				cif_isp10_state_string(dev->strm_vdevs.sp_vdev.
						       state),
				cif_isp10_state_string(dev->strm_vdevs.mp_vdev.
						       state), streamoff_sp,
				streamoff_mp);

	//TODO power off flash. Flash subdev is not ready yet

	/* pipeline stream off  */
	if (streamoff_sp) {
		cif_isp10_stream_stop_sp(dev);
		node = &dev->strm_vdevs.sp_vdev.vnode;
		ret = (node->pipe.set_stream) (&node->pipe, false);
		if (ret < 0)
			return ret;
	}

	if (streamoff_mp) {
		cif_isp10_stream_stop_mp(dev);
		node = &dev->strm_vdevs.mp_vdev.vnode;
		ret = (node->pipe.set_stream) (&node->pipe, false);
		if (ret < 0)
			return ret;
	}

	if ((streamoff_sp) &&
	    (dev->strm_vdevs.sp_vdev.state == RKISP1_STATE_READY))
		dev->strm_vdevs.sp_vdev.state = RKISP1_STATE_INACTIVE;
	if (streamoff_mp) {
		dev->strm_vdevs.mi_config.raw_enable = false;
		dev->strm_vdevs.mp_vdev.path_cfg.output.width = 0;
		dev->strm_vdevs.mp_vdev.path_cfg.output.height = 0;
		dev->strm_vdevs.mp_vdev.path_cfg.output.pix_fmt =
		    CIF_UNKNOWN_FORMAT;
		if (dev->strm_vdevs.mp_vdev.state == RKISP1_STATE_READY)
			dev->strm_vdevs.mp_vdev.state =
			    RKISP1_STATE_INACTIVE;
	}
	if ((dev->strm_vdevs.mp_vdev.state <= RKISP1_STATE_INACTIVE) &&
	    (dev->strm_vdevs.sp_vdev.state <= RKISP1_STATE_INACTIVE)) {
		dev->isp_sdev.isp_dev.input_width = 0;
		dev->isp_sdev.isp_dev.input_height = 0;
		dev->isp_sdev.isp_config.ism_config.ism_en = 0;
	}

	return 0;
}

static int cif_isp10_v4l2_streamon(struct file *file,
				   void *priv, enum v4l2_buf_type buf_type)
{
	int ret;
	struct video_device *vdev = video_devdata(file);
	struct cif_isp10_vdev_node *node = vdev_to_node(vdev);
	struct rkisp1_device *dev = video_get_drvdata(vdev);
	struct vb2_queue *queue = to_vb2_queue(file);
	u32 stream_ids = file_to_stream_id(file);

	ret = media_entity_pipeline_start(&node->vdev.entity, &node->pipe.pipe);
	if (ret < 0) {
		cif_isp10_pltfrm_pr_err(dev->dev, "failed with error %d\n",
					ret);
		return ret;
	}

	ret = node->pipe.open(&node->pipe, &node->vdev.entity, true);
	if (ret < 0) {
		cif_isp10_pltfrm_pr_err(dev->dev, "failed with error %d\n",
					ret);
		return ret;
	}

	ret = cif_isp10_streamon(dev, stream_ids);
	if (ret < 0) {
		cif_isp10_pltfrm_pr_err(dev->dev, "failed with error %d\n",
					ret);
		return ret;
	}

	ret = vb2_streamon(queue, buf_type);
	if (ret < 0) {
		cif_isp10_pltfrm_pr_err(dev->dev, "videobuf_streamon failed\n");
		return ret;
	}

	return 0;
}

static int cif_isp10_v4l2_streamoff(struct file *file,
				    void *priv, enum v4l2_buf_type buf_type)
{
	int ret = 0;
	struct vb2_queue *queue = to_vb2_queue(file);
	struct video_device *vdev = video_devdata(file);
	struct cif_isp10_vdev_node *node = vdev_to_node(vdev);

	cif_isp10_pltfrm_pr_dbg(NULL, "%s\n",
				cif_isp10_v4l2_buf_type_string(queue->type));

	ret = vb2_streamoff(queue, queue->type);
	if (ret < 0) {
		cif_isp10_pltfrm_pr_err(NULL,
					"videobuf_streamoff failed with error %d\n",
					ret);
		return ret;
	}

	ret = node->pipe.close(&node->pipe);
	if (ret < 0) {
		cif_isp10_pltfrm_pr_err(NULL,
					"pipeline close failed with error %d\n",
					ret);
		return ret;
	}

	media_entity_pipeline_stop(&node->vdev.entity);
	return 0;
}

static int cif_isp10_v4l2_s_fmt(struct file *file,
				void *priv, struct v4l2_format *f)
{
	int ret;
	struct video_device *vdev = video_devdata(file);
	struct rkisp1_device *dev = video_get_drvdata(vdev);
	struct rkisp1_strm_fmt strm_fmt;

	cif_isp10_pltfrm_pr_dbg(NULL, "\n");

	strm_fmt.frm_fmt.pix_fmt =
	    cif_isp10_v4l2_pix_fmt2cif_isp10_pix_fmt(f->fmt.pix.pixelformat);
	strm_fmt.frm_fmt.width = f->fmt.pix.width;
	strm_fmt.frm_fmt.height = f->fmt.pix.height;
	strm_fmt.frm_fmt.defrect.width = f->fmt.pix.width;
	strm_fmt.frm_fmt.defrect.height = f->fmt.pix.height;
	strm_fmt.frm_fmt.defrect.top = 0;
	strm_fmt.frm_fmt.defrect.left = 0;
/* strm_fmt.frm_fmt.quantization = f->fmt.pix.quantization; */
	strm_fmt.frm_fmt.quantization = 0;
	ret = cif_isp10_s_fmt(dev,
			      file_to_stream_id(file),
			      &strm_fmt, f->fmt.pix.bytesperline);
	if (ret < 0) {
		cif_isp10_pltfrm_pr_err(NULL, "failed with error %d\n", ret);
		return ret;
	}

	return 0;
}

/* existence of this function is checked by V4L2 */
static int cif_isp10_v4l2_g_fmt(struct file *file,
				void *priv, struct v4l2_format *f)
{
	return -EINVAL;
}

static int cif_isp10_calc_min_out_buff_size(struct rkisp1_device *dev,
					    enum cif_isp10_stream_id stream_id,
					    u32 * size)
{
	enum cif_isp10_pix_fmt pix_fmt;
	u32 llength;
	u32 height;
	u32 bpp;
	struct cif_isp10_stream *stream;

	cif_isp10_pltfrm_pr_dbg(NULL,
				"%s\n", cif_isp10_stream_id_string(stream_id));

	if (stream_id == RKISP1_STREAM_SP)
		stream = &dev->strm_vdevs.sp_vdev;
	else
		stream = &dev->strm_vdevs.mp_vdev;

	pix_fmt = stream->path_cfg.output.pix_fmt;
	llength = stream->path_cfg.llength;
	height = stream->path_cfg.output.height;
	cif_isp10_pltfrm_pr_dbg(NULL,
				"mi_path->llength: 0x%x\n",
				stream->path_cfg.llength);

	if (RKISP1_PIX_FMT_IS_RAW_BAYER(pix_fmt) &&
	    RKISP1_PIX_FMT_GET_BPP(pix_fmt) > 8)
		/* RAW input > 8BPP is stored with 16BPP by MI */
		bpp = 16;
	else
		bpp = RKISP1_PIX_FMT_GET_BPP(pix_fmt);
	*size = llength * height * bpp / 8;

	cif_isp10_pltfrm_pr_dbg(NULL, "calculated buffer size: %d\n", *size);

	return 0;
}

static int cif_isp10_v4l2_vb2_queue_setup(struct vb2_queue *queue,
					  const void *parg,
					  unsigned int *num_buffers,
					  unsigned int *num_planes,
					  unsigned int sizes[],
					  void *alloc_ctxs[])
{
	int ret;
	struct rkisp1_device *dev = queue->drv_priv;
	enum cif_isp10_stream_id id = queue_to_stream_id(queue);

	if (*num_planes == 0) {	/* Called from VIDIOC_REQBUFS */
		*num_buffers = 4;
		*num_planes = 1;
		alloc_ctxs[0] = dev->alloc_ctx;
		ret = cif_isp10_calc_min_out_buff_size(dev, id, &sizes[0]);
		if (ret < 0)
			return -EINVAL;
	} else {		/* Called from VIDIOC_CREATE_BUFS */
		if (*num_buffers < 4 || *num_planes != 1) {
			cif_isp10_pltfrm_pr_warn(NULL, "Buffers invalid\n");
			return -EINVAL;
		}
	}

	cif_isp10_pltfrm_pr_dbg(NULL, "%s count %d, size %d\n",
				cif_isp10_v4l2_buf_type_string(queue->type),
				*num_buffers, sizes[0]);

	return 0;
}

static void cif_isp10_v4l2_vb2_queue(struct vb2_buffer *vb)
{
	struct vb2_v4l2_buffer *vbuf = to_vb2_v4l2_buffer(vb);
	struct cif_isp10_buffer *ispbuf = to_cif_isp10_vb(vbuf);
	struct vb2_queue *queue = vb->vb2_queue;
	struct rkisp1_device *dev = queue->drv_priv;
	enum cif_isp10_stream_id id = queue_to_stream_id(queue);
	struct cif_isp10_stream *stream = to_stream_by_id(dev, id);
	unsigned long lock_flags = 0;

	cif_isp10_pltfrm_pr_dbg(NULL,
				"buffer type %s\n",
				cif_isp10_v4l2_buf_type_string(queue->type));

	spin_lock_irqsave(&dev->strm_vdevs.vbq_lock, lock_flags);
	list_add_tail(&ispbuf->queue, &stream->buf_queue);
	spin_unlock_irqrestore(&dev->strm_vdevs.vbq_lock, lock_flags);
}

static void cif_isp10_v4l2_vb2_stop_streaming(struct vb2_queue *queue)
{
	struct cif_isp10_vdev_node *node;
	enum cif_isp10_stream_id id = queue_to_stream_id(queue);
	struct cif_isp10_stream *stream = NULL;
	struct rkisp1_device *dev;
	struct cif_isp10_buffer *buf, *buf_tmp;
	unsigned long lock_flags = 0;

	node = queue_to_node(queue);

	dev = video_get_drvdata(&node->vdev);

	stream = to_stream_by_id(dev, id);

	if (cif_isp10_streamoff(dev, id))
		return;

	spin_lock_irqsave(&dev->strm_vdevs.vbq_lock, lock_flags);

	if (stream->curr_buf) {
		vb2_buffer_done(&stream->curr_buf->vb.vb2_buf,
				VB2_BUF_STATE_ERROR);
		stream->curr_buf = NULL;
	}
	if (stream->next_buf) {
		vb2_buffer_done(&stream->next_buf->vb.vb2_buf,
				VB2_BUF_STATE_ERROR);
		stream->next_buf = NULL;
	}

	list_for_each_entry_safe(buf, buf_tmp, &stream->buf_queue, queue) {
		list_del(&buf->queue);
		vb2_buffer_done(&buf->vb.vb2_buf, VB2_BUF_STATE_ERROR);
	}
	spin_unlock_irqrestore(&dev->strm_vdevs.vbq_lock, lock_flags);
}

static int
cif_isp10_v4l2_vb2_start_streaming(struct vb2_queue *queue, unsigned int count)
{
	int ret = 0;
	struct cif_isp10_vdev_node *node;
	enum cif_isp10_stream_id id = queue_to_stream_id(queue);
	struct cif_isp10_stream *stream = NULL;
	struct rkisp1_device *dev;
	bool start_sp = false, start_mp = false;

	node = queue_to_node(queue);
	dev = video_get_drvdata(&node->vdev);
	stream = to_stream_by_id(dev, id);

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
		ret = rkisp1_config_stream_path(dev, RKISP1_STREAM_SP);
		if (ret < 0)
			return ret;

		ret = rkisp1_config_mi_sp(dev);
		if (ret < 0)
			return ret;

		cif_isp10_start_mi(dev, true, false);
		dev->strm_vdevs.sp_vdev.state = RKISP1_STATE_STREAMING;
	}
	if (start_mp &&
	    (dev->strm_vdevs.mp_vdev.state != RKISP1_STATE_STREAMING)) {
		ret = rkisp1_config_stream_path(dev, RKISP1_STREAM_MP);
		if (ret < 0)
			return ret;
		ret = rkisp1_config_mi_mp(dev);
		if (ret < 0)
			return ret;

		cif_isp10_start_mi(dev, false, true);
		dev->strm_vdevs.mp_vdev.state = RKISP1_STATE_STREAMING;
	}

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

static struct vb2_ops cif_isp10_v4l2_vb2_ops = {
	.queue_setup = cif_isp10_v4l2_vb2_queue_setup,
	.buf_queue = cif_isp10_v4l2_vb2_queue,
	//.buf_cleanup  = cif_isp10_v4l2_vb2_release,
	//.buf_init     = cif_isp10_v4l2_vb2_init,
	.wait_prepare = vb2_ops_wait_prepare,
	.wait_finish = vb2_ops_wait_finish,
	.stop_streaming = cif_isp10_v4l2_vb2_stop_streaming,
	.start_streaming = cif_isp10_v4l2_vb2_start_streaming,
};

static int cif_isp10_init_vb2_queue(struct vb2_queue *q,
				    struct rkisp1_device *dev,
				    enum v4l2_buf_type buf_type)
{
	struct cif_isp10_vdev_node *node;

	memset(q, 0, sizeof(*q));
	node = queue_to_node(q);
	mutex_init(&node->qlock);

	q->type = buf_type;
	q->io_modes = VB2_MMAP | VB2_USERPTR;
	q->drv_priv = dev;
	q->ops = &cif_isp10_v4l2_vb2_ops;
	q->mem_ops = &vb2_dma_contig_memops;
	q->buf_struct_size = sizeof(struct cif_isp10_buffer);
	q->min_buffers_needed = 4;
	q->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
	q->lock = &node->qlock;

	return vb2_queue_init(q);
}

static void cifisp_isp10_video_init_default_fmt(struct cif_isp10_stream *stream)
{
	struct rkisp1_strm_fmt strm_fmt;
	struct rkisp1_device *dev = stream_to_dev(stream);

	strm_fmt.frm_fmt.pix_fmt = CIF_YUV422I;
	strm_fmt.frm_fmt.width = 800;
	strm_fmt.frm_fmt.height = 600;
	strm_fmt.frm_fmt.quantization = 0;
	strm_fmt.frm_fmt.defrect.width = strm_fmt.frm_fmt.width;
	strm_fmt.frm_fmt.defrect.height = strm_fmt.frm_fmt.height;
	strm_fmt.frm_fmt.defrect.top = 0;
	strm_fmt.frm_fmt.defrect.left = 0;
	cif_isp10_s_fmt(dev, stream->id, &strm_fmt, strm_fmt.frm_fmt.width * 2);
}

static void cif_isp10_init_stream(struct rkisp1_device *dev,
				  enum cif_isp10_stream_id stream_id)
{
	struct cif_isp10_stream *stream = NULL;

	stream = to_stream_by_id(dev, stream_id);
	switch (stream_id) {
	case RKISP1_STREAM_SP:
		dev->strm_vdevs.sp_vdev.path_cfg.busy = false;
		break;
	case RKISP1_STREAM_MP:
		dev->strm_vdevs.mi_config.raw_enable = false;
		dev->strm_vdevs.mp_vdev.path_cfg.busy = false;
		break;
	default:
		break;
	}

	INIT_LIST_HEAD(&stream->buf_queue);
	stream->next_buf = NULL;
	stream->curr_buf = NULL;
	stream->updt_cfg = false;
	stream->stop = false;
	stream->stall = false;
	stream->restart = false;

	cifisp_isp10_video_init_default_fmt(stream);

	cif_isp10_pltfrm_event_clear(dev->dev, &stream->done);
}

int cif_isp10_stream_init(struct rkisp1_device *dev, u32 stream_ids)
{
	cif_isp10_pltfrm_pr_dbg(NULL, "0x%08x\n", stream_ids);

	if (stream_ids & ~(RKISP1_ALL_STREAMS)) {
		cif_isp10_pltfrm_pr_err(NULL,
					"unknown/unsupported stream IDs 0x%08x\n",
					stream_ids);
		return -EINVAL;
	}

	/* set default input, failure is not fatal here */
	if ((dev->strm_vdevs.sp_vdev.state == RKISP1_STATE_DISABLED) &&
	    (dev->strm_vdevs.mp_vdev.state == RKISP1_STATE_DISABLED)) {
		dev->isp_sdev.isp_config.si_enable = false;
		dev->isp_sdev.isp_config.ie_config.effect = RKISP1_IE_NONE;
	}

	if (stream_ids & RKISP1_STREAM_SP)
		cif_isp10_init_stream(dev, RKISP1_STREAM_SP);
	if (stream_ids & RKISP1_STREAM_MP)
		cif_isp10_init_stream(dev, RKISP1_STREAM_MP);

	return 0;
}

int cif_isp10_stream_release(struct rkisp1_device *dev, int stream_ids)
{
	int ret;
	struct cif_isp10_stream *strm_dev;
	struct cif_isp10_vdev_node *node;

	cif_isp10_pltfrm_pr_dbg(NULL, "0x%08x\n", stream_ids);

	if ((dev->strm_vdevs.sp_vdev.state == RKISP1_STATE_DISABLED) &&
	    (dev->strm_vdevs.mp_vdev.state == RKISP1_STATE_DISABLED))
		return 0;

	if (stream_ids & ~(RKISP1_ALL_STREAMS)) {
		cif_isp10_pltfrm_pr_err(NULL,
					"unknown/unsupported stream IDs 0x%08x\n",
					stream_ids);
		return -EINVAL;
	}

	if (stream_ids & RKISP1_STREAM_SP) {
		strm_dev = &dev->strm_vdevs.sp_vdev;

		if (strm_dev->state == RKISP1_STATE_STREAMING) {
			cif_isp10_pltfrm_pr_warn(dev->dev,
						 "CIF SP in streaming state, should be stopped"
						 "before release, trying to stop it\n");
			cif_isp10_stream_stop_sp(dev);
			node = &strm_dev->vnode;

			ret = (node->pipe.set_stream) (&node->pipe, false);
			if (ret < 0)
				return ret;
		}
		strm_dev->state = RKISP1_STATE_DISABLED;
	}
	if (stream_ids & RKISP1_STREAM_MP) {
		strm_dev = &dev->strm_vdevs.mp_vdev;

		if (strm_dev->state == RKISP1_STATE_STREAMING) {
			cif_isp10_pltfrm_pr_warn(dev->dev,
						 "CIF MP in streaming state, should be stopped"
						 "before release, trying to stop it\n");
			cif_isp10_stream_stop_mp(dev);
			node = &strm_dev->vnode;

			ret = (node->pipe.set_stream) (&node->pipe, false);
			if (ret < 0)
				return ret;
		}
		strm_dev->state = RKISP1_STATE_DISABLED;
	}

	return 0;
}

/* fops **********************************************************************/
static int cif_isp10_v4l2_open(struct file *file)
{
	int ret;
	struct video_device *vdev = video_devdata(file);
	struct rkisp1_device *dev = video_get_drvdata(vdev);

	cif_isp10_pltfrm_pr_dbg(NULL,
				"video device video%d.%d (%s)\n",
				vdev->num, vdev->minor, vdev->name);

	ret = v4l2_fh_open(file);
	if (ret) {
		cif_isp10_pltfrm_pr_err(NULL, "v4l2_fh_open failed %d\n", ret);
		return ret;
	}

	/* Already initialized */
	if (!v4l2_fh_is_singular_file(file))
		return 0;

	/* First open of the device, so initialize everything */
	ret = cif_isp10_stream_init(dev, file_to_stream_id(file));
	if (ret < 0) {
		cif_isp10_pltfrm_pr_err(NULL, "failed with error %d\n", ret);
		v4l2_fh_release(file);
		return ret;
	}

	return 0;
}

static int cif_isp10_v4l2_release(struct file *file)
{
	int ret = 0;
	struct vb2_queue *queue = to_vb2_queue(file);
	struct rkisp1_device *dev = queue->drv_priv;
	enum cif_isp10_stream_id stream_id = file_to_stream_id(file);

	cif_isp10_pltfrm_pr_dbg(dev->dev, "%s\n",
				cif_isp10_v4l2_buf_type_string(queue->type));

	if (v4l2_fh_is_singular_file(file)) {
		/* Last close, so uninitialize hardware */
		ret = cif_isp10_stream_release(dev, stream_id);
		if (ret < 0)
			cif_isp10_pltfrm_pr_err(dev->dev,
					"failed with error %d\n", ret);
	}

	vb2_fop_release(file);

	return ret;
}

const struct v4l2_file_operations cif_isp10_v4l2_fops = {
	.open = cif_isp10_v4l2_open,
	.unlocked_ioctl = video_ioctl2,
#ifdef CONFIG_COMPAT
	.compat_ioctl32 = video_ioctl2,
#endif
	.release = cif_isp10_v4l2_release,
	//.poll = cif_isp10_v4l2_poll,
	//.mmap = cif_isp10_v4l2_mmap,
	.poll = vb2_fop_poll,
	.mmap = vb2_fop_mmap,
};

static int cif_isp10_v4l2_querycap(struct file *file,
				   void *priv, struct v4l2_capability *cap)
{
	struct vb2_queue *queue = to_vb2_queue(file);
	struct video_device *vdev = video_devdata(file);
	struct rkisp1_device *dev = queue->drv_priv;
	u32 stream_ids = file_to_stream_id(file);

	strcpy(cap->driver, DRIVER_NAME);
	strlcpy(cap->card, vdev->name, sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info),
		 "platform:" DRIVER_NAME "-%03i", dev->dev_id);

	if ((stream_ids == RKISP1_STREAM_SP) ||
	    (stream_ids == RKISP1_STREAM_MP))
		cap->device_caps = V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_STREAMING;
	cap->capabilities = V4L2_CAP_VIDEO_CAPTURE |
	    V4L2_CAP_STREAMING | V4L2_CAP_DEVICE_CAPS;

	return 0;
}

static int cif_isp10_v4l2_subscribe_event(struct v4l2_fh *fh, const struct v4l2_event_subscription
					  *sub)
{
	if (sub->type != V4L2_EVENT_FRAME_SYNC)
		return -EINVAL;

	return v4l2_event_subscribe(fh, sub, 16, NULL);
}

static int cif_isp10_v4l2_unsubscribe_event(struct v4l2_fh *fh, const struct v4l2_event_subscription
					    *sub)
{
	return v4l2_event_unsubscribe(fh, sub);
}

void cif_isp10_v4l2_event(struct rkisp1_device *dev, __u32 frame_sequence)
{
	struct v4l2_event ev;

	memset(&ev, 0, sizeof(ev));
	ev.type = V4L2_EVENT_FRAME_SYNC;
	ev.u.frame_sync.frame_sequence = frame_sequence;
	v4l2_event_queue(&dev->strm_vdevs.sp_vdev.vnode.vdev, &ev);
}

//TODO remove RK_VIDIOC_SENSOR_MODE_DATA, revise later

const static char *cif_isp10_g_input_name(struct rkisp1_device *dev,
					  unsigned int input_index)
{
	if (input_index != 0) {
		cif_isp10_pltfrm_pr_dbg(NULL,
					"index %d out of bounds\n",
					input_index);
		return NULL;
	}

	return dev_driver_string(dev->subdevs[RKISP1_SD_SENSOR]->dev);
}

/* TODO: support only one input now */

static int cif_isp10_v4l2_enum_input(struct file *file, void *priv,
				     struct v4l2_input *input)
{
	struct vb2_queue *queue = to_vb2_queue(file);
	struct rkisp1_device *dev = queue->drv_priv;
	const char *inp_name;

	if (queue->type != V4L2_BUF_TYPE_VIDEO_CAPTURE) {
		cif_isp10_pltfrm_pr_err(NULL,
					"wrong buffer queue %d\n", queue->type);
		return -EINVAL;
	}

	inp_name = cif_isp10_g_input_name(dev, input->index);
	if (IS_ERR_OR_NULL(inp_name))
		return IS_ERR(inp_name) ? PTR_ERR(inp_name) : -EINVAL;

	input->type = V4L2_INPUT_TYPE_CAMERA;
	input->std = V4L2_STD_UNKNOWN;
	strncpy(input->name, inp_name, sizeof(input->name) - 1);

	return 0;
}

#ifdef NOT_YET
static int mainpath_try_fmt_cap(struct v4l2_format *f)
{
	int ifmt = 0;
	struct v4l2_pix_format *pix = &f->fmt.pix;

	cif_isp10_pltfrm_pr_dbg(NULL, "\n");

	for (ifmt = 0; ifmt < get_cif_isp10_output_format_size(); ifmt++) {
		if (pix->pixelformat ==
		    get_cif_isp10_output_formats(ifmt)->fourcc)
			break;
	}

	if (ifmt == get_cif_isp10_output_format_size())
		ifmt = 0;

	pix->bytesperline = pix->width *
	    get_cif_isp10_output_formats(ifmt)->depth / 8;

	switch (pix->pixelformat) {
	case V4L2_PIX_FMT_YUYV:
	case V4L2_PIX_FMT_UYVY:
	case V4L2_PIX_FMT_YUV422P:
	case V4L2_PIX_FMT_NV16:
	case V4L2_PIX_FMT_YUV420:
	case V4L2_PIX_FMT_YVU420:
	case V4L2_PIX_FMT_NV12:
	case V4L2_PIX_FMT_NV21:
	case V4L2_PIX_FMT_GREY:
	case V4L2_PIX_FMT_YUV444:
	case V4L2_PIX_FMT_NV24:
		pix->colorspace = V4L2_COLORSPACE_JPEG;
		break;
	case V4L2_PIX_FMT_RGB32:
	case V4L2_PIX_FMT_BGR32:
	case V4L2_PIX_FMT_RGB565:
	case V4L2_PIX_FMT_RGB565X:
	case V4L2_PIX_FMT_SGRBG10:
		pix->colorspace = V4L2_COLORSPACE_SRGB;
		break;
	default:
		WARN_ON(1);
		break;
	}

	return 0;
}
#endif

static int cif_isp10_v4l2_enum_fmt_cap(struct file *file, void *fh,
				       struct v4l2_fmtdesc *f)
{
	if ((f->index >= ARRAY_SIZE(cif_isp10_output_formats)) ||
	    (get_cif_isp10_output_format_desc(f->index)->pixelformat == 0)) {
		cif_isp10_pltfrm_pr_err(NULL, "index %d\n", f->index);
		return -EINVAL;
	}
	strlcpy(f->description,
		get_cif_isp10_output_format_desc(f->index)->description,
		sizeof(f->description));
	f->pixelformat =
	    get_cif_isp10_output_format_desc(f->index)->pixelformat;
	f->flags = get_cif_isp10_output_format_desc(f->index)->flags;

	return 0;
}

static const struct v4l2_ioctl_ops cif_isp10_v4l2_sp_ioctlops = {
	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = cif_isp10_v4l2_streamon,
	.vidioc_streamoff = cif_isp10_v4l2_streamoff,
	.vidioc_enum_input = cif_isp10_v4l2_enum_input,
	//.vidioc_s_ctrl = cif_isp10_v4l2_s_ctrl,
	.vidioc_s_fmt_vid_overlay = cif_isp10_v4l2_s_fmt,
	.vidioc_g_fmt_vid_overlay = cif_isp10_v4l2_g_fmt,
	.vidioc_g_fmt_vid_cap = cif_isp10_v4l2_g_fmt,
	.vidioc_s_fmt_vid_cap = cif_isp10_v4l2_s_fmt,
	.vidioc_querycap = cif_isp10_v4l2_querycap,
	.vidioc_subscribe_event = cif_isp10_v4l2_subscribe_event,
	.vidioc_unsubscribe_event = cif_isp10_v4l2_unsubscribe_event,
};

static const struct v4l2_ioctl_ops cif_isp10_v4l2_mp_ioctlops = {
	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = cif_isp10_v4l2_streamon,
	.vidioc_streamoff = cif_isp10_v4l2_streamoff,
	.vidioc_enum_input = cif_isp10_v4l2_enum_input,
	/* TODO: use ctrl handler instead */
	//.vidioc_g_ctrl = mainpath_g_ctrl,
	//.vidioc_s_ctrl = cif_isp10_v4l2_s_ctrl,
	.vidioc_s_fmt_vid_cap = cif_isp10_v4l2_s_fmt,
	.vidioc_g_fmt_vid_cap = cif_isp10_v4l2_g_fmt,
	.vidioc_enum_fmt_vid_cap = cif_isp10_v4l2_enum_fmt_cap,
	.vidioc_querycap = cif_isp10_v4l2_querycap,
};

static int cif_isp10_v4l2_register_video_device(struct rkisp1_device *dev,
						struct video_device *vdev,
						const char *name,
						int qtype,
						int major, const struct
						v4l2_file_operations *fops,
						const struct v4l2_ioctl_ops
						*ioctl_ops)
{
	int ret;
	struct cif_isp10_vdev_node *node = vdev_to_node(vdev);

	node->pipe.open = isp_pipeline_open;
	node->pipe.close = isp_pipeline_close;
	node->pipe.set_stream = isp_pipeline_set_stream;

	vdev->release = video_device_release;
	strlcpy(vdev->name, name, sizeof(vdev->name));
	vdev->fops = fops;
	video_set_drvdata(vdev, dev);
	vdev->minor = -1;
	vdev->ioctl_ops = ioctl_ops;
	vdev->v4l2_dev = &dev->v4l2_dev;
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
		cif_isp10_pltfrm_pr_err(NULL,
					"video_register_device failed with error %d\n",
					ret);
		return ret;
	}

	cif_isp10_pltfrm_pr_info(NULL,
				 "video device video%d.%d (%s) successfully registered\n",
				 major, vdev->minor, name);

	dev->alloc_ctx = vb2_dma_contig_init_ctx(dev->dev);
	cif_isp10_init_vb2_queue(&node->buf_queue, dev,
				 V4L2_BUF_TYPE_VIDEO_CAPTURE);
	vdev->queue = &node->buf_queue;

	return 0;
}

int cif_isp10_register_videodev(struct rkisp1_device *dev,
				enum cif_isp10_stream_id stream_id)
{
	if (stream_id == RKISP1_STREAM_SP)
		return cif_isp10_v4l2_register_video_device(dev,
							    &dev->strm_vdevs.
							    sp_vdev.vnode.vdev,
							    SP_VDEV_NAME,
							    V4L2_CAP_VIDEO_CAPTURE,
							    RKISP1_V4L2_SP_DEV_MAJOR,
							    &cif_isp10_v4l2_fops,
							    &cif_isp10_v4l2_sp_ioctlops);
	else
		return cif_isp10_v4l2_register_video_device(dev,
							    &dev->strm_vdevs.
							    mp_vdev.vnode.vdev,
							    MP_VDEV_NAME,
							    V4L2_CAP_VIDEO_CAPTURE,
							    RKISP1_V4L2_MP_DEV_MAJOR,
							    &cif_isp10_v4l2_fops,
							    &cif_isp10_v4l2_mp_ioctlops);
}

void cif_isp10_unregister_videodev(struct rkisp1_device *dev,
				   enum cif_isp10_stream_id stream_id)
{
	if (stream_id == RKISP1_STREAM_SP) {
		media_entity_cleanup(&dev->strm_vdevs.sp_vdev.vnode.
				     vdev.entity);
		video_unregister_device(&dev->strm_vdevs.sp_vdev.vnode.vdev);
	} else {
		media_entity_cleanup(&dev->strm_vdevs.mp_vdev.vnode.
				     vdev.entity);
		video_unregister_device(&dev->strm_vdevs.mp_vdev.vnode.vdev);
	}
}

static void cif_isp10_stop_mi(struct rkisp1_device *dev,
			      bool stop_mi_sp, bool stop_mi_mp)
{
	cif_isp10_pltfrm_pr_dbg(dev->dev, "\n");

	if (stop_mi_sp &&
	    (dev->strm_vdevs.sp_vdev.state != RKISP1_STATE_STREAMING))
		stop_mi_sp = false;
	if (stop_mi_mp &&
	    (dev->strm_vdevs.mp_vdev.state != RKISP1_STATE_STREAMING))
		stop_mi_mp = false;

	if (!stop_mi_sp && !stop_mi_mp)
		return;

	if (stop_mi_sp && stop_mi_mp) {
		cif_iowrite32AND_verify(~(CIF_MI_SP_FRAME | CIF_MI_MP_FRAME),
					dev->config.base_addr + CIF_MI_IMSC,
					~0);
		cif_iowrite32(CIF_MI_SP_FRAME | CIF_MI_MP_FRAME,
			      dev->config.base_addr + CIF_MI_ICR);
		cif_iowrite32AND_verify(~CIF_MI_CTRL_SP_ENABLE,
					dev->config.base_addr + CIF_MI_CTRL,
					~0);
		cif_iowrite32AND_verify(~
					(CIF_MI_CTRL_MP_ENABLE_IN |
					 CIF_MI_CTRL_SP_ENABLE |
					 CIF_MI_CTRL_RAW_ENABLE),
					dev->config.base_addr + CIF_MI_CTRL,
					~0);
		cif_iowrite32(CIF_MI_INIT_SOFT_UPD,
			      dev->config.base_addr + CIF_MI_INIT);
	} else if (stop_mi_sp) {
		cif_iowrite32(CIF_MI_SP_FRAME,
			      dev->config.base_addr + CIF_MI_ICR);
		cif_iowrite32AND_verify(~CIF_MI_CTRL_SP_ENABLE,
					dev->config.base_addr + CIF_MI_CTRL,
					~0);
	} else if (stop_mi_mp) {
		cif_iowrite32(CIF_MI_MP_FRAME,
			      dev->config.base_addr + CIF_MI_ICR);
		cif_iowrite32AND_verify(~(CIF_MI_CTRL_MP_ENABLE_IN |
					  CIF_MI_CTRL_RAW_ENABLE),
					dev->config.base_addr + CIF_MI_CTRL,
					~0);
	}
}

static void cif_isp10_start_mi(struct rkisp1_device *dev,
			       bool start_mi_sp, bool start_mi_mp)
{
	cif_isp10_pltfrm_pr_dbg(dev->dev, "\n");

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
		spin_lock(&dev->strm_vdevs.vbq_lock);
		cif_isp10_mi_frame_end(dev, RKISP1_STREAM_SP);
		spin_unlock(&dev->strm_vdevs.vbq_lock);
		dev->strm_vdevs.sp_vdev.stall = false;
	}

	if (start_mi_mp) {
		dev->strm_vdevs.mp_vdev.path_cfg.next_buff_addr =
		    RKISP1_INVALID_BUFF_ADDR;
		dev->strm_vdevs.mp_vdev.path_cfg.curr_buff_addr =
		    RKISP1_INVALID_BUFF_ADDR;
		spin_lock(&dev->strm_vdevs.vbq_lock);
		cif_isp10_mi_frame_end(dev, RKISP1_STREAM_MP);
		spin_unlock(&dev->strm_vdevs.vbq_lock);
		dev->strm_vdevs.mp_vdev.stall = false;
	}

	cif_iowrite32OR(CIF_MI_INIT_SOFT_UPD,
			dev->config.base_addr + CIF_MI_INIT);
	cif_isp10_pltfrm_pr_dbg(NULL, "CIF_MI_INIT_SOFT_UPD\n");

	if (start_mi_sp) {
		spin_lock(&dev->strm_vdevs.vbq_lock);
		cif_isp10_mi_frame_end(dev, RKISP1_STREAM_SP);
		spin_unlock(&dev->strm_vdevs.vbq_lock);
		if (dev->strm_vdevs.sp_vdev.curr_buf)
			dev->strm_vdevs.sp_vdev.path_cfg.busy = true;
	}

	if (start_mi_mp) {
		spin_lock(&dev->strm_vdevs.vbq_lock);
		cif_isp10_mi_frame_end(dev, RKISP1_STREAM_MP);
		spin_unlock(&dev->strm_vdevs.vbq_lock);
		if (dev->strm_vdevs.mp_vdev.curr_buf)
			dev->strm_vdevs.mp_vdev.path_cfg.busy = true;
	}

	if (!dev->strm_vdevs.mi_config.async_updt)
		cif_iowrite32OR(CIF_ISP_CTRL_ISP_GEN_CFG_UPD,
				dev->config.base_addr + CIF_ISP_CTRL);
}

static void cif_isp10_mi_update_buff_addr(struct rkisp1_device *dev,
					  enum cif_isp10_stream_id strm_id)
{
	if (strm_id == RKISP1_STREAM_SP) {
		cif_iowrite32_verify(dev->strm_vdevs.sp_vdev.
				     path_cfg.next_buff_addr,
				     dev->config.base_addr +
				     CIF_MI_SP_Y_BASE_AD_INIT,
				     CIF_MI_ADDR_SIZE_ALIGN_MASK);
		cif_iowrite32_verify(dev->strm_vdevs.sp_vdev.
				     path_cfg.next_buff_addr +
				     dev->strm_vdevs.sp_vdev.path_cfg.cb_offs,
				     dev->config.base_addr +
				     CIF_MI_SP_CB_BASE_AD_INIT,
				     CIF_MI_ADDR_SIZE_ALIGN_MASK);
		cif_iowrite32_verify(dev->strm_vdevs.sp_vdev.
				     path_cfg.next_buff_addr +
				     dev->strm_vdevs.sp_vdev.path_cfg.cr_offs,
				     dev->config.base_addr +
				     CIF_MI_SP_CR_BASE_AD_INIT,
				     CIF_MI_ADDR_SIZE_ALIGN_MASK);
		/*
		 * There have bee repeatedly issues with
		 * the offset registers, it is safer to write
		 * them each time, even though it is always
		 * 0 and even though that is the
		 * register's default value
		 */
		cif_iowrite32_verify(0,
				     dev->config.base_addr +
				     CIF_MI_SP_Y_OFFS_CNT_INIT,
				     CIF_MI_ADDR_SIZE_ALIGN_MASK);
		cif_iowrite32_verify(0,
				     dev->config.base_addr +
				     CIF_MI_SP_CB_OFFS_CNT_INIT,
				     CIF_MI_ADDR_SIZE_ALIGN_MASK);
		cif_iowrite32_verify(0,
				     dev->config.base_addr +
				     CIF_MI_SP_CR_OFFS_CNT_INIT,
				     CIF_MI_ADDR_SIZE_ALIGN_MASK);
		cif_isp10_pltfrm_pr_dbg(dev->dev,
					"\n  MI_SP_Y_BASE_AD 0x%08x/0x%08x\n"
					"  MI_SP_CB_BASE_AD 0x%08x/0x%08x\n"
					"  MI_SP_CR_BASE_AD 0x%08x/0x%08x\n",
					cif_ioread32(dev->config.base_addr +
						     CIF_MI_SP_Y_BASE_AD_INIT),
					cif_ioread32(dev->config.base_addr +
						     CIF_MI_SP_Y_BASE_AD_SHD),
					cif_ioread32(dev->config.base_addr +
						     CIF_MI_SP_CB_BASE_AD_INIT),
					cif_ioread32(dev->config.base_addr +
						     CIF_MI_SP_CB_BASE_AD_SHD),
					cif_ioread32(dev->config.base_addr +
						     CIF_MI_SP_CR_BASE_AD_INIT),
					cif_ioread32(dev->config.base_addr +
						     CIF_MI_SP_CR_BASE_AD_SHD));
	} else if (strm_id == RKISP1_STREAM_MP) {
		cif_iowrite32_verify(dev->strm_vdevs.mp_vdev.
				     path_cfg.next_buff_addr,
				     dev->config.base_addr +
				     CIF_MI_MP_Y_BASE_AD_INIT,
				     CIF_MI_ADDR_SIZE_ALIGN_MASK);
		cif_iowrite32_verify(dev->strm_vdevs.mp_vdev.
				     path_cfg.next_buff_addr +
				     dev->strm_vdevs.mp_vdev.path_cfg.cb_offs,
				     dev->config.base_addr +
				     CIF_MI_MP_CB_BASE_AD_INIT,
				     CIF_MI_ADDR_SIZE_ALIGN_MASK);
		cif_iowrite32_verify(dev->strm_vdevs.mp_vdev.
				     path_cfg.next_buff_addr +
				     dev->strm_vdevs.mp_vdev.path_cfg.cr_offs,
				     dev->config.base_addr +
				     CIF_MI_MP_CR_BASE_AD_INIT,
				     CIF_MI_ADDR_SIZE_ALIGN_MASK);
		/*
		 * There have bee repeatedly issues with
		 * the offset registers, it is safer to write
		 * them each time, even though it is always
		 * 0 and even though that is the
		 * register's default value
		 */
		cif_iowrite32_verify(0,
				     dev->config.base_addr +
				     CIF_MI_MP_Y_OFFS_CNT_INIT,
				     CIF_MI_ADDR_SIZE_ALIGN_MASK);
		cif_iowrite32_verify(0,
				     dev->config.base_addr +
				     CIF_MI_MP_CB_OFFS_CNT_INIT,
				     CIF_MI_ADDR_SIZE_ALIGN_MASK);
		cif_iowrite32_verify(0,
				     dev->config.base_addr +
				     CIF_MI_MP_CR_OFFS_CNT_INIT,
				     CIF_MI_ADDR_SIZE_ALIGN_MASK);
		cif_isp10_pltfrm_pr_dbg(dev->dev,
					"\n  MI_MP_Y_BASE_AD 0x%08x/0x%08x\n"
					"  MI_MP_CB_BASE_AD 0x%08x/0x%08x\n"
					"  MI_MP_CR_BASE_AD 0x%08x/0x%08x\n",
					cif_ioread32(dev->config.base_addr +
						     CIF_MI_MP_Y_BASE_AD_INIT),
					cif_ioread32(dev->config.base_addr +
						     CIF_MI_MP_Y_BASE_AD_SHD),
					cif_ioread32(dev->config.base_addr +
						     CIF_MI_MP_CB_BASE_AD_INIT),
					cif_ioread32(dev->config.base_addr +
						     CIF_MI_MP_CB_BASE_AD_SHD),
					cif_ioread32(dev->config.base_addr +
						     CIF_MI_MP_CR_BASE_AD_INIT),
					cif_ioread32(dev->config.base_addr +
						     CIF_MI_MP_CR_BASE_AD_SHD));
	}
}

static int cif_isp10_update_mi_mp(struct rkisp1_device *dev)
{
	enum cif_isp10_pix_fmt out_pix_fmt =
	    dev->strm_vdevs.mp_vdev.path_cfg.output.pix_fmt;

	cif_isp10_pltfrm_pr_dbg(NULL,
				"curr 0x%08x next 0x%08x\n",
				dev->strm_vdevs.mp_vdev.path_cfg.curr_buff_addr,
				dev->strm_vdevs.mp_vdev.path_cfg.
				next_buff_addr);

	if (dev->strm_vdevs.mp_vdev.path_cfg.next_buff_addr !=
	    dev->strm_vdevs.mp_vdev.path_cfg.curr_buff_addr) {
		if (dev->strm_vdevs.mp_vdev.path_cfg.next_buff_addr ==
		    RKISP1_INVALID_BUFF_ADDR) {
			/* disable MI MP */
			cif_isp10_pltfrm_pr_dbg(NULL, "disabling MP MI\n");
			cif_iowrite32AND_verify(~(CIF_MI_CTRL_MP_ENABLE_IN |
						  CIF_MI_CTRL_RAW_ENABLE),
						dev->config.base_addr +
						CIF_MI_CTRL, ~0);
		} else if (dev->strm_vdevs.mp_vdev.path_cfg.curr_buff_addr ==
			   RKISP1_INVALID_BUFF_ADDR) {
			/* re-enable MI MP */
			cif_isp10_pltfrm_pr_dbg(NULL, "enabling MP MI\n");
			cif_iowrite32(CIF_MI_MP_FRAME,
				      dev->config.base_addr + CIF_MI_ICR);
			cif_iowrite32AND_verify(~(CIF_MI_CTRL_MP_ENABLE_IN |
						  CIF_MI_CTRL_RAW_ENABLE),
						dev->config.base_addr +
						CIF_MI_CTRL, ~0);
			if (RKISP1_PIX_FMT_IS_RAW_BAYER(out_pix_fmt)) {
				cif_iowrite32OR_verify(CIF_MI_CTRL_RAW_ENABLE,
						       dev->config.base_addr +
						       CIF_MI_CTRL, ~0);
			} else if (RKISP1_PIX_FMT_IS_YUV(out_pix_fmt)) {
				cif_iowrite32OR_verify(CIF_MI_CTRL_MP_ENABLE_IN,
						       dev->config.base_addr +
						       CIF_MI_CTRL, ~0);
			}
		}
		cif_isp10_mi_update_buff_addr(dev, RKISP1_STREAM_MP);
		dev->strm_vdevs.mp_vdev.path_cfg.curr_buff_addr =
		    dev->strm_vdevs.mp_vdev.path_cfg.next_buff_addr;
	}

	return 0;
}

static int cif_isp10_update_mi_sp(struct rkisp1_device *dev)
{
	cif_isp10_pltfrm_pr_dbg(NULL,
				"curr 0x%08x next 0x%08x\n",
				dev->strm_vdevs.sp_vdev.path_cfg.curr_buff_addr,
				dev->strm_vdevs.sp_vdev.path_cfg.
				next_buff_addr);

	if (dev->strm_vdevs.sp_vdev.path_cfg.next_buff_addr !=
	    dev->strm_vdevs.sp_vdev.path_cfg.curr_buff_addr) {
		if (dev->strm_vdevs.sp_vdev.path_cfg.next_buff_addr ==
		    RKISP1_INVALID_BUFF_ADDR) {
			/* disable MI SP */
			cif_isp10_pltfrm_pr_dbg(NULL, "disabling SP MI\n");
			/* 'switch off' MI interface */
			cif_iowrite32AND_verify(~CIF_MI_CTRL_SP_ENABLE,
						dev->config.base_addr +
						CIF_MI_CTRL, ~0);
		} else if (dev->strm_vdevs.sp_vdev.path_cfg.curr_buff_addr ==
			   RKISP1_INVALID_BUFF_ADDR) {
			/* re-enable MI SP */
			cif_isp10_pltfrm_pr_dbg(NULL, "enabling SP MI\n");
			cif_iowrite32(CIF_MI_SP_FRAME,
				      dev->config.base_addr + CIF_MI_ICR);
			cif_iowrite32OR_verify(CIF_MI_CTRL_SP_ENABLE,
					       dev->config.base_addr +
					       CIF_MI_CTRL, ~0);
		}
		cif_isp10_mi_update_buff_addr(dev, RKISP1_STREAM_SP);
		dev->strm_vdevs.sp_vdev.path_cfg.curr_buff_addr =
		    dev->strm_vdevs.sp_vdev.path_cfg.next_buff_addr;
	}

	return 0;
}

static int cif_isp10_mi_frame_end(struct rkisp1_device *dev,
				  enum cif_isp10_stream_id stream_id)
{
	struct cif_isp10_stream *stream = NULL;
	u32 *next_buff_addr = NULL;
	void __iomem *y_base_addr;
	int (*update_mi) (struct rkisp1_device * dev);

	cif_isp10_pltfrm_pr_dbg(NULL, "%s\n",
				cif_isp10_stream_id_string(stream_id));

	if (stream_id == RKISP1_STREAM_MP) {
		stream = &dev->strm_vdevs.mp_vdev;
		y_base_addr = dev->config.base_addr + CIF_MI_MP_Y_BASE_AD_SHD;
		next_buff_addr =
		    &dev->strm_vdevs.mp_vdev.path_cfg.next_buff_addr;
		update_mi = cif_isp10_update_mi_mp;
	} else {
		stream = &dev->strm_vdevs.sp_vdev;
		y_base_addr = dev->config.base_addr + CIF_MI_SP_Y_BASE_AD_SHD;
		next_buff_addr =
		    &dev->strm_vdevs.sp_vdev.path_cfg.next_buff_addr;
		update_mi = cif_isp10_update_mi_sp;
	}

	cif_isp10_pltfrm_pr_dbg(dev->dev,
				"%s Y_BASE_AD_INIT/Y_BASE_AD_SHD (0x%08x/0x%08x)\n",
				cif_isp10_stream_id_string(stream_id),
				(stream_id & RKISP1_STREAM_MP) ?
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_MP_Y_BASE_AD_INIT) :
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_SP_Y_BASE_AD_INIT),
				cif_ioread32(y_base_addr));

	if (!stream->next_buf && stream_id == RKISP1_STREAM_MP) {
		stream->stall = dev->config.out_of_buffer_stall;
	} else if ((stream->next_buf) &&
		   (vb2_dma_contig_plane_dma_addr
		    (&stream->next_buf->vb.vb2_buf, 0)
		    != cif_ioread32(y_base_addr))) {
		cif_isp10_pltfrm_pr_warn(dev->dev,
					 "%s buffer queue is not advancing (0x%08x/0x%08x)\n",
					 cif_isp10_stream_id_string(stream_id),
					 (stream_id & RKISP1_STREAM_MP) ?
					 cif_ioread32(dev->config.base_addr +
						      CIF_MI_MP_Y_BASE_AD_INIT)
					 : cif_ioread32(dev->config.base_addr +
							CIF_MI_SP_Y_BASE_AD_INIT),
					 cif_ioread32(y_base_addr));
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

			//stream->curr_buf->field_count = dev->isp_dev.frame_id;
			u32 payload_size;

			cif_isp10_calc_min_out_buff_size(dev, stream->id,
							 &payload_size);
			vb2_set_plane_payload(&stream->curr_buf->vb.vb2_buf,
					      0, payload_size);
			vb2_buffer_done(&stream->curr_buf->vb.vb2_buf,
					VB2_BUF_STATE_DONE);
			cif_isp10_pltfrm_pr_dbg(NULL, "frame done\n");
			wake_up(&stream->curr_buf->vb.vb2_buf.vb2_queue->
				done_wq);
			stream->curr_buf = NULL;
		}

		if (!stream->curr_buf) {
			stream->curr_buf = stream->next_buf;
			stream->next_buf = NULL;
		}
	}

	if (!stream->next_buf) {
		if (!list_empty(&stream->buf_queue)) {
			stream->next_buf =
			    list_first_entry(&stream->buf_queue,
					     struct cif_isp10_buffer, queue);
			list_del(&stream->next_buf->queue);
			*next_buff_addr =
			    vb2_dma_contig_plane_dma_addr(&stream->next_buf->vb.
							  vb2_buf, 0);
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
			*next_buff_addr =
			    vb2_dma_contig_plane_dma_addr(&stream->curr_buf->vb.
							  vb2_buf, 0);
		}
	}
	(void)update_mi(dev);

	stream->stall = false;

	cif_isp10_pltfrm_pr_dbg(dev->dev,
				"%s curr_buff: %d, 0x%08x next_buf: %d, 0x%x\n",
				cif_isp10_stream_id_string(stream_id),
				(stream->curr_buf) ? stream->curr_buf->vb.
				vb2_buf.index : -1, (stream->curr_buf) ? (int)
				vb2_dma_contig_plane_dma_addr(&stream->
							      curr_buf->vb.
							      vb2_buf, 0) : -1,
				(stream->next_buf) ? stream->next_buf->vb.
				vb2_buf.index : -1, *next_buff_addr);

	return 0;
}

int cif_isp10_mi_isr(unsigned int mi_mis, void *cntxt)
{
	struct rkisp1_device *dev = cntxt;
	unsigned int mi_mis_tmp;

	cif_isp10_pltfrm_pr_dbg(dev->dev,
				"\n  MI_RIS 0x%08x\n"
				"  MI_IMSC 0x%08x\n"
				"  MI_MIS 0x%08x\n",
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_RIS),
				cif_ioread32(dev->config.base_addr +
					     CIF_MI_IMSC), mi_mis);

	cif_isp10_pltfrm_rtrace_printf(dev->dev,
				       "MI_MIS %08x, MI_RIS %08x, MI_IMSC %08x\n",
				       mi_mis,
				       cif_ioread32(dev->config.base_addr +
						    CIF_MI_RIS),
				       cif_ioread32(dev->config.base_addr +
						    CIF_MI_IMSC));

	if (mi_mis & CIF_MI_SP_FRAME) {
		dev->strm_vdevs.sp_vdev.path_cfg.busy = false;
		cif_iowrite32(CIF_MI_SP_FRAME,
			      dev->config.base_addr + CIF_MI_ICR);
		mi_mis_tmp = cif_ioread32(dev->config.base_addr + CIF_MI_MIS);
		if (mi_mis_tmp & CIF_MI_SP_FRAME)
			cif_isp10_pltfrm_pr_err(dev->dev,
						"sp icr err: 0x%x\n",
						mi_mis_tmp);
	}

	if (mi_mis & CIF_MI_MP_FRAME) {
		dev->strm_vdevs.mp_vdev.path_cfg.busy = false;
		cif_iowrite32(CIF_MI_MP_FRAME,
			      dev->config.base_addr + CIF_MI_ICR);
		mi_mis_tmp = cif_ioread32(dev->config.base_addr + CIF_MI_MIS);
		if (mi_mis_tmp & CIF_MI_MP_FRAME)
			cif_isp10_pltfrm_pr_err(dev->dev,
						"mp icr err: 0x%x\n",
						mi_mis_tmp);
	}

	if (!RKISP1_MI_IS_BUSY(dev)) {
		if (dev->strm_vdevs.mi_config.async_updt) {
			u32 mp_y_off_cnt_shd =
			    cif_ioread32(dev->config.base_addr +
					 CIF_MI_MP_Y_OFFS_CNT_SHD);
			u32 sp_y_off_cnt_shd =
			    cif_ioread32(dev->config.base_addr +
					 CIF_MI_SP_Y_OFFS_CNT_SHD);

			cif_iowrite32(CIF_MI_INIT_SOFT_UPD,
				      dev->config.base_addr + CIF_MI_INIT);
			cif_isp10_pltfrm_pr_dbg(NULL, "CIF_MI_INIT_SOFT_UPD\n");
			if (!dev->isp_sdev.isp_config.ism_config.ism_en &&
			    (dev->strm_vdevs.mi_config.async_updt &
			     RKISP1_ASYNC_ISM))
				dev->strm_vdevs.mi_config.async_updt &=
				    ~RKISP1_ASYNC_ISM;
			if (mp_y_off_cnt_shd != 0 || sp_y_off_cnt_shd != 0) {
				cif_isp10_pltfrm_pr_dbg(dev->dev,
							"soft update too late (SP offset %d, "
							"MP offset %d)\n",
							sp_y_off_cnt_shd,
							mp_y_off_cnt_shd);
			}
		}

		if (dev->strm_vdevs.mp_vdev.stop &&
		    (dev->strm_vdevs.mp_vdev.state ==
		     RKISP1_STATE_STREAMING)) {
			cif_isp10_stop_mi(dev, false, true);
			dev->strm_vdevs.mp_vdev.state = RKISP1_STATE_READY;
			dev->strm_vdevs.mp_vdev.stop = false;

			/* Turn off MRSZ since it is not needed */
			cif_iowrite32(0, dev->config.base_addr + CIF_MRSZ_CTRL);
			cif_iowrite32OR(CIF_RSZ_CTRL_CFG_UPD,
					dev->config.base_addr + CIF_MRSZ_CTRL);

			cif_isp10_pltfrm_pr_dbg(NULL, "MP has stopped\n");
			cif_isp10_pltfrm_event_signal(dev->dev,
						      &dev->strm_vdevs.mp_vdev.
						      done);
		}
		if (dev->strm_vdevs.sp_vdev.stop &&
		    (dev->strm_vdevs.sp_vdev.state ==
		     RKISP1_STATE_STREAMING)) {
			cif_isp10_stop_mi(dev, true, false);
			dev->strm_vdevs.sp_vdev.state = RKISP1_STATE_READY;
			dev->strm_vdevs.sp_vdev.stop = false;

			/* Turn off SRSZ since it is not needed */
			cif_iowrite32(0, dev->config.base_addr + CIF_SRSZ_CTRL);
			cif_iowrite32OR(CIF_RSZ_CTRL_CFG_UPD,
					dev->config.base_addr + CIF_SRSZ_CTRL);

			cif_isp10_pltfrm_pr_dbg(NULL, "SP has stopped\n");
			cif_isp10_pltfrm_event_signal(dev->dev,
						      &dev->strm_vdevs.sp_vdev.
						      done);
		}

		if (dev->strm_vdevs.sp_vdev.state == RKISP1_STATE_STREAMING) {
			spin_lock(&dev->strm_vdevs.vbq_lock);
			(void)cif_isp10_mi_frame_end(dev, RKISP1_STREAM_SP);
			spin_unlock(&dev->strm_vdevs.vbq_lock);
		}
		if (dev->strm_vdevs.mp_vdev.state == RKISP1_STATE_STREAMING) {
			spin_lock(&dev->strm_vdevs.vbq_lock);
			(void)cif_isp10_mi_frame_end(dev, RKISP1_STREAM_MP);
			spin_unlock(&dev->strm_vdevs.vbq_lock);
		}

		dev->b_mi_frame_end = true;

		if ((dev->strm_vdevs.sp_vdev.state ==
		     RKISP1_STATE_STREAMING) &&
		    dev->strm_vdevs.sp_vdev.curr_buf)
			dev->strm_vdevs.sp_vdev.path_cfg.busy = true;
		if ((dev->strm_vdevs.mp_vdev.state ==
		     RKISP1_STATE_STREAMING) &&
		    dev->strm_vdevs.mp_vdev.curr_buf)
			dev->strm_vdevs.mp_vdev.path_cfg.busy = true;
		/* TODO: update crop & resize */
	}

	cif_iowrite32(~(CIF_MI_MP_FRAME | CIF_MI_SP_FRAME),
		      dev->config.base_addr + CIF_MI_ICR);

	return 0;
}
