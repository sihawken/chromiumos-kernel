/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Frederic Chen <frederic.chen@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */


#include <linux/device.h>
#include <linux/platform_device.h>
#include "mtk_isp-ctx.h"
#include "camera_dip.h"
#include "camera_dip-v4l2.h"
#include "mtk-mdp3-regs.h"
#include "mtk-img-ipi.h"

#define MTK_ISP_DEV_DIP_MEDIA_MODEL_NAME			"MTK-ISP-DIP-V4L2"
#define MTK_ISP_DEV_DIP_PREVIEW_NAME			MTK_ISP_DEV_DIP_MEDIA_MODEL_NAME
#define MTK_ISP_DEV_DIP_CAPTURE_NAME			"MTK-ISP-DIP-CAP-V4L2"

#ifdef MTK_ISP_CTX_DIP_V4L2_UT
#include "mtk_isp-dev-ctx-dip-test.h"
#endif

static int mtk_isp_ctx_dip_start(struct mtk_isp_ctx *dev_ctx,
	struct mtk_isp_ctx_start_param *param);

static int mtk_isp_ctx_dip_open(struct mtk_isp_ctx *dev_ctx,
	struct mtk_isp_ctx_open_param *param);

static int mtk_isp_ctx_dip_release(struct mtk_isp_ctx *dev_ctx,
	struct mtk_isp_ctx_release_param *param);

static int mtk_isp_ctx_dip_streamon(struct mtk_isp_ctx *dev_ctx,
	struct mtk_isp_ctx_streamon_param *param);

static int mtk_isp_ctx_dip_streamoff(struct mtk_isp_ctx *dev_ctx,
	struct mtk_isp_ctx_streamoff_param *param);

/* The implementation of DIP device context operation */
struct mtk_isp_ctx_ops mtk_isp_ctx_dip_ops = {
	.open = mtk_isp_ctx_dip_open,
	.release = mtk_isp_ctx_dip_release,
	.start = mtk_isp_ctx_dip_start,
	.finish = mtk_isp_ctx_core_job_finish,
	.streamon = mtk_isp_ctx_dip_streamon,
	.streamoff = mtk_isp_ctx_dip_streamoff,
};

/* The setting for the quick conifgurtion provided */
/* by mtk_isp_ctx_core_steup */
struct mtk_isp_ctx_setting mtk_isp_ctx_dip_preview_setting = {
	.device_name = MTK_ISP_DEV_DIP_PREVIEW_NAME,
	.ops = &mtk_isp_ctx_dip_ops,
};

struct mtk_isp_ctx_setting mtk_isp_ctx_dip_capture_setting = {
	.device_name = MTK_ISP_DEV_DIP_CAPTURE_NAME,
	.ops = &mtk_isp_ctx_dip_ops,
};

static struct mtk_isp_ctx_format fw_param_fmts[] = {
	{
		.fmt.meta = {
			.dataformat = V4L2_META_FMT_MTISP_PARAMS,
			.max_buffer_size = 1024 * 30,
		},
	},
};


static struct mtk_isp_ctx_format in_fmts[] = {
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_B10,
			.mdp_color = MDP_COLOR_BAYER10,
			.depth = { 10 },
			.row_depth = { 10 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_F10,
			.mdp_color = MDP_COLOR_FULLG10,
			.depth = { 15 },
			.row_depth = { 15 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_VYUY,
			.mdp_color = MDP_COLOR_VYUY,
			.depth	 = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YUYV,
			.mdp_color = MDP_COLOR_YUYV,
			.depth	 = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YVYU,
			.mdp_color = MDP_COLOR_YVYU,
			.depth	 = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
};

static struct mtk_isp_ctx_format out_fmts[] = {
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_VYUY,
			.mdp_color = MDP_COLOR_VYUY,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YUYV,
			.mdp_color = MDP_COLOR_YUYV,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YVYU,
			.mdp_color = MDP_COLOR_YVYU,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YVU420,
			.mdp_color = MDP_COLOR_YV12,
			.depth = { 12 },
			.row_depth = { 8 },
			.num_planes = 1,
		},
	},
};

static struct mtk_isp_ctx_queue_desc
	output_queues[MTK_ISP_CTX_P2_TOTAL_OUTPUT] = {
	{
		.id = MTK_ISP_CTX_P2_RAW_QUEUE_IN,
		.name = "Raw Input",
		.capture = 0,
		.image = 1,
		.fmts = in_fmts,
		.num_fmts = ARRAY_SIZE(in_fmts),
		.default_fmt_idx = 0,
	},
	{
		.id = MTK_ISP_CTX_P2_TUNING_QUEUE_IN,
		.name = "Tuning",
		.capture = 0,
		.image = 0,
		.fmts = fw_param_fmts,
		.num_fmts = 1,
		.default_fmt_idx = 0,
	},
};

static struct mtk_isp_ctx_queue_desc
	capture_queues[MTK_ISP_CTX_P2_TOTAL_CAPTURE] = {
	{
		.id = MTK_ISP_CTX_P2_MDP0_QUEUE_OUT,
		.name = "MDP0",
		.capture = 1,
		.image = 1,
		.fmts = out_fmts,
		.num_fmts = ARRAY_SIZE(out_fmts),
		.default_fmt_idx = 1,
	},
	{
		.id = MTK_ISP_CTX_P2_MDP1_QUEUE_OUT,
		.name = "MDP1",
		.capture = 1,
		.image = 1,
		.fmts = out_fmts,
		.num_fmts = ARRAY_SIZE(out_fmts),
		.default_fmt_idx = 1,
	},
};

static struct mtk_isp_ctx_queues_setting preview_queues_setting = {
	.master = MTK_ISP_CTX_P2_RAW_QUEUE_IN,
	.output_queue_descs = output_queues,
	.total_output_queues = MTK_ISP_CTX_P2_TOTAL_OUTPUT,
	.capture_queue_descs = capture_queues,
	.total_capture_queues = MTK_ISP_CTX_P2_TOTAL_CAPTURE,
};

static struct mtk_isp_ctx_queues_setting capture_queues_setting = {
	.master = MTK_ISP_CTX_P2_RAW_QUEUE_IN,
	.output_queue_descs = output_queues,
	.total_output_queues = MTK_ISP_CTX_P2_TOTAL_OUTPUT,
	.capture_queue_descs = capture_queues,
	.total_capture_queues = MTK_ISP_CTX_P2_TOTAL_CAPTURE,
};

#ifdef MTK_ISP_CTX_DIP_V4L2_UT
static int check_and_refill_dip_ut_start_ipi_param(
	struct img_ipi_frameparam *ipi_param,
	struct mtk_isp_ctx_buffer *ctx_buf_in,
	struct mtk_isp_ctx_buffer *ctx_buf_out)
{
	/* Check the buffer size information from user space */
	int ret = 0;
	unsigned char *buffer_ptr = NULL;
	const unsigned int src_width = 3264;
	const unsigned int src_height = 1836;
	const unsigned int dst_width = 1920;
	const unsigned int dst_height = 1080;
	const unsigned int in_stride_size =
		sizeof(g_imgi_array_3264x1836_b10) / src_height;
	const unsigned int out_size = dst_width * dst_height * 2;
	const unsigned int out_stride_size = dst_width * 2;
	const unsigned int crop_top = 0;
	const unsigned int crop_left = 0;
	const unsigned int crop_width = src_width;
	const unsigned int crop_height = src_height;
	const unsigned int crop_left_subpix = 0;
	const unsigned int crop_top_subpix = 0;
	const unsigned int crop_width_subpix = 0;
	const unsigned int crop_height_subpix = 0;
	const unsigned int rotation = 0;


	/* Copy the image to the buffer address */
	if (ctx_buf_in == NULL) {
		pr_err("[CHK] ctx_buf_in(%llx) can't be NULL\n",
			(unsigned long long) ctx_buf_in);
		ret = -EINVAL;
	} else {
		if (ctx_buf_in->vaddr == NULL) {
			pr_err("[CHK] ctx_buf_in(%llx)->vaddr(%llx) can't be NULL\n",
				(unsigned long long) ctx_buf_in,
				(unsigned long long)ctx_buf_in->vaddr);
			ret = -EINVAL;
		}
		buffer_ptr = ctx_buf_in->vaddr;
		pr_err("[CHK] Load image data(%llx) to vaddr(%llx)\n",
		(unsigned long long)g_imgi_array_3264x1836_b10,
		(unsigned long long)buffer_ptr);
		memcpy(buffer_ptr, g_imgi_array_3264x1836_b10,
			sizeof(g_imgi_array_3264x1836_b10));
	}

	if (ipi_param->num_inputs != 1 || ipi_param->num_outputs != 1
		|| ipi_param->type != STREAM_ISP_IC) {
		pr_err("PARAM-CHK:Faild,num_in(%d),num_out(%d),type(%d)\n",
			ipi_param->num_inputs, ipi_param->num_outputs,
			ipi_param->type);
		ret = -EINVAL;
	}

	if (ipi_param->inputs[0].buffer.format.width !=
			src_width ||
		ipi_param->inputs[0].buffer.format.height !=
			src_height) {
		pr_err("PARAM-CHK:Failed,input w(%d),h(%d) should be w(%d),h(%d)\n",
			ipi_param->inputs[0].buffer.format.width,
			ipi_param->inputs[0].buffer.format.height,
			src_width,
			src_height);
		ret = -EINVAL;
	}

	if (ipi_param->inputs[0].buffer.format.colorformat
			!= MDP_COLOR_BAYER10) {
		pr_err("PARAM-CHK:Failed,input colorformat(%d) should be(%d)\n",
			ipi_param->inputs[0].buffer.format.colorformat,
			MDP_COLOR_BAYER10);
		ret = -EINVAL;
	}

	if (ipi_param->inputs[0].buffer.format.plane_fmt[0].size
			!= sizeof(g_imgi_array_3264x1836_b10)) {
		pr_err("[CHK]Failed,input size(%u) should be(%ld)\n",
			ipi_param->inputs[0].buffer.format.plane_fmt[0].size,
			sizeof(g_imgi_array_3264x1836_b10));
		ret = -EINVAL;
	}

	if (ipi_param->inputs[0].buffer.format.plane_fmt[0].stride
			!= in_stride_size) {
		pr_err("[CHK]Failed,intput stride size(%d) should be(%d)\n",
			ipi_param->inputs[0].buffer.format.plane_fmt[0].stride,
			in_stride_size);
		ret = -EINVAL;
	}

	if (ipi_param->inputs[0].buffer.format.ycbcr_prof != 1) {
		pr_err("[CHK]Failed,intput ycbcr_prof(%d) should be(%d)\n",
			ipi_param->inputs[0].buffer.format.ycbcr_prof,
			1);
		ret = -EINVAL;
	}

	if (ipi_param->inputs[0].buffer.usage != 0) {
		pr_err("[CHK]Failed, input buffer usage (%d) should be(%d)\n",
			ipi_param->inputs[0].buffer.usage,
			0);
		ret = -EINVAL;
	}

	if (ipi_param->outputs[0].buffer.usage != 0) {
		pr_err("[CHK]Failed, output buffer usage (%d) should be(%d)\n",
			ipi_param->outputs[0].buffer.usage,
			0);
		ret = -EINVAL;
	}

	if (ipi_param->outputs[0].buffer.format.width != dst_width ||
		ipi_param->outputs[0].buffer.format.height != dst_height) {
		pr_err("[CHK]Failed,output w(%d),h(%d) should be w(%d),h(%d)\n",
			ipi_param->outputs[0].buffer.format.width,
			ipi_param->outputs[0].buffer.format.height,
			dst_width,
			dst_width);
		ret = -EINVAL;
	}

	if (ipi_param->outputs[0].buffer.format.colorformat
			!= MDP_COLOR_YUYV) {
		pr_err("[CHK]Failed,input colorformat(%d) should be(%d)\n",
			ipi_param->outputs[0].buffer.format.colorformat,
			MDP_COLOR_YUYV);
		ret = -EINVAL;
	}

	if (ipi_param->outputs[0].buffer.format.ycbcr_prof
			!= 0) {
		pr_err("[CHK]Failed,intput ycbcr_prof(%d) should be(%d)\n",
			ipi_param->outputs[0].buffer.format.ycbcr_prof,
			0);
		ret = -EINVAL;
	}

	if (ipi_param->outputs[0].buffer.format.plane_fmt[0].size
			!= out_size) {
		pr_err("[CHK]Failed,input size(%u) should be(%u)\n",
			ipi_param->outputs[0].buffer.format.plane_fmt[0].size,
			out_size);
		ret = -EINVAL;
	}

	if (ipi_param->outputs[0].buffer.format.plane_fmt[0].stride
			!= out_stride_size) {
		pr_err("[CHK]Failed,output stride size(%d) should be(%d)\n",
			ipi_param->outputs[0].buffer.format.plane_fmt[0].stride,
			out_stride_size);
		ret = -EINVAL;
	}

	if (ipi_param->outputs[0].crop.left != crop_left ||
		ipi_param->outputs[0].crop.top != crop_top ||
		ipi_param->outputs[0].crop.width != crop_width ||
		ipi_param->outputs[0].crop.height != crop_height ||
		ipi_param->outputs[0].crop.left_subpix != crop_left_subpix ||
		ipi_param->outputs[0].crop.top_subpix != crop_top_subpix ||
		ipi_param->outputs[0].crop.width_subpix != crop_width_subpix ||
		ipi_param->outputs[0].crop.height_subpix !=
			crop_height_subpix ||
		ipi_param->outputs[0].rotation != rotation) {
		pr_err("[CHK]Failed, crop setting: c_l(%d),c_t(%d),c_w(%d),c_h(%d)\n"
			ipi_param->outputs[0].crop.left,
			ipi_param->outputs[0].crop.top,
			ipi_param->outputs[0].crop.width,
			ipi_param->outputs[0].crop.height);
		pr_err("c_ls(%d),c_ts(%d),c_ws(%d),c_hs(%d),r(%d)\n",
			ipi_param->outputs[0].crop.left_subpix,
			ipi_param->outputs[0].crop.top_subpix,
			ipi_param->outputs[0].crop.width_subpix,
			ipi_param->outputs[0].crop.height_subpix,
			ipi_param->outputs[0].rotation);

		pr_err("[CHK]crop setting must be: c_l(%d),c_t(%d),c_w(%d),c_h(%d)\n"
			crop_left, crop_top, crop_width, crop_height);

		pr_err("c_ls(%d),c_ts(%d),c_ws(%d),c_hs(%d),r(%d)\n",
			crop_left_subpix, crop_top_subpix, crop_width_subpix,
			crop_height_subpix, rotation);
		ret = -EINVAL;
	}

	return ret;

}
#endif /* MTK_ISP_CTX_DIP_V4L2_UT */


static enum mdp_ycbcr_profile map_ycbcr_prof_mplane(
	struct v4l2_pix_format_mplane *pix_mp,
	u32 mdp_color)
{
	if (MDP_COLOR_IS_RGB(mdp_color))
		return MDP_YCBCR_PROFILE_FULL_BT601;

	switch (pix_mp->colorspace) {
	case V4L2_COLORSPACE_JPEG:
		return MDP_YCBCR_PROFILE_JPEG;
	case V4L2_COLORSPACE_REC709:
	case V4L2_COLORSPACE_DCI_P3:
		if (V4L2_QUANTIZATION_FULL_RANGE == pix_mp->quantization)
			return MDP_YCBCR_PROFILE_FULL_BT709;
		return MDP_YCBCR_PROFILE_BT709;
	case V4L2_COLORSPACE_BT2020:
		if (V4L2_QUANTIZATION_FULL_RANGE == pix_mp->quantization)
			return MDP_YCBCR_PROFILE_FULL_BT2020;
		return MDP_YCBCR_PROFILE_BT2020;
	}
	/* V4L2_COLORSPACE_SRGB or else */
	if (V4L2_QUANTIZATION_FULL_RANGE == pix_mp->quantization)
		return MDP_YCBCR_PROFILE_FULL_BT601;
	return MDP_YCBCR_PROFILE_BT601;
}

/* Stride that is accepted by MDP HW */
/* Required MDP macro: */
/* - MDP_COLOR_BITS_PER_PIXEL */
/* - MDP_COLOR_GET_PLANE_COUNT */
/* - MDP_COLOR_IS_BLOCK_MODE */
static u32 dip_mdp_fmt_get_stride(const struct mtk_isp_ctx_mdp_format *fmt,
	u32 bytesperline, unsigned int plane)
{
	enum mdp_color c = fmt->mdp_color;
	u32 stride;

	stride = (bytesperline * MDP_COLOR_BITS_PER_PIXEL(c))
		/ fmt->row_depth[0];
	if (0 == plane)
		return stride;
	if (plane < MDP_COLOR_GET_PLANE_COUNT(c)) {
		if (MDP_COLOR_IS_BLOCK_MODE(c))
			stride = stride / 2;
		return stride;
	}
	return 0;
}

/* Stride that is accepted by MDP HW of format with contiguous planes */
/* - MDP_COLOR_GET_PLANE_COUNT */
/* - MDP_COLOR_GET_H_SUBSAMPLE */
/* - MDP_COLOR_IS_UV_COPLANE */
/* - MDP_COLOR_IS_BLOCK_MODE */
static u32 dip_mdp_fmt_get_stride_contig(
	const struct mtk_isp_ctx_mdp_format *fmt,
	u32 pix_stride, unsigned int plane)
{
	enum mdp_color c = fmt->mdp_color;
	u32 stride = pix_stride;

	if (0 == plane)
		return stride;
	if (plane < MDP_COLOR_GET_PLANE_COUNT(c)) {
		stride = stride >> MDP_COLOR_GET_H_SUBSAMPLE(c);
		if (MDP_COLOR_IS_UV_COPLANE(c) && !MDP_COLOR_IS_BLOCK_MODE(c))
			stride = stride * 2;
		return stride;
	}
	return 0;
}

/* Plane size that is accepted by MDP HW */
/* Stride that is accepted by MDP HW of format with contiguous planes */
/* - MDP_COLOR_BITS_PER_PIXEL */
/* - MDP_COLOR_GET_PLANE_COUNT */
/* - MDP_COLOR_GET_V_SUBSAMPLE */
/* - MDP_COLOR_IS_BLOCK_MODE */
static u32 dip_mdp_fmt_get_plane_size(
	const struct mtk_isp_ctx_mdp_format *fmt,
	u32 stride, u32 height, unsigned int plane)
{
	enum mdp_color c = fmt->mdp_color;
	u32 bytesperline;

	bytesperline = (stride * fmt->row_depth[0])
		/ MDP_COLOR_BITS_PER_PIXEL(c);
	if (0 == plane)
		return bytesperline * height;
	if (plane < MDP_COLOR_GET_PLANE_COUNT(c)) {
		height = height >> MDP_COLOR_GET_V_SUBSAMPLE(c);
		if (MDP_COLOR_IS_BLOCK_MODE(c))
			bytesperline = bytesperline * 2;
		return bytesperline * height;
	}
	return 0;
}

static bool is_contig_mp_buffer(struct mtk_isp_ctx_buffer *ctx_buf)
{
	struct v4l2_pix_format_mplane *pix_mp = &ctx_buf->fmt.pix_mp;

	if (MDP_COLOR_GET_PLANE_COUNT(ctx_buf->ctx_fmt->fmt.img.mdp_color) == 1) {
		/* debug only */
		if (V4L2_PIX_FMT_YVU420 == pix_mp->pixelformat)
			pr_err("V4L2_PIX_FMT_YVU420 sould be contig_mp_buffer\n");
		return false;
	} else {
		return true;
	}
}

static int fill_ipi_img_param_mp(struct img_image_buffer *b,
	struct mtk_isp_ctx_buffer *ctx_buf, char *buf_name)
{
	struct v4l2_pix_format_mplane *pix_mp = NULL;
	struct mtk_isp_ctx_mdp_format *mdp_fmt = NULL;
	unsigned int i;
	unsigned int total_plane_size = 0;

	if (ctx_buf->ctx_fmt == NULL) {
		pr_err("%s's ctx format not set\n", buf_name);
		return -EINVAL;
	}

	pix_mp = &ctx_buf->fmt.pix_mp;
	mdp_fmt = &ctx_buf->ctx_fmt->fmt.img;

	b->format.colorformat = ctx_buf->ctx_fmt->fmt.img.mdp_color;
	b->format.width = ctx_buf->fmt.pix_mp.width;
	b->format.height = ctx_buf->fmt.pix_mp.height;
	b->format.ycbcr_prof = map_ycbcr_prof_mplane(pix_mp,
		ctx_buf->ctx_fmt->fmt.img.mdp_color);

	pr_info("IPI(%s): w(%d),h(%d),c(%x)\n",
		buf_name,
		b->format.width,
		b->format.height,
		b->format.colorformat);

	for (i = 0; i < pix_mp->num_planes; ++i) {
		u32 stride = dip_mdp_fmt_get_stride(
			mdp_fmt, pix_mp->plane_fmt[i].bytesperline, i);

		b->format.plane_fmt[i].stride = stride;
		b->format.plane_fmt[i].size = dip_mdp_fmt_get_plane_size(
			mdp_fmt, stride, pix_mp->height, i);
		b->iova[i] = ctx_buf->daddr;
		pr_info("Contiguous-mp-buf:plane(%i),stride(%d),size(%d),iova(%llx)",
					  i,
					  b->format.plane_fmt[i].stride,
					  b->format.plane_fmt[i].size,
					  (unsigned long long) b->iova[i]);
		total_plane_size = b->format.plane_fmt[i].size;
	}

	for (; i < MDP_COLOR_GET_PLANE_COUNT(b->format.colorformat); ++i) {
		u32 stride = dip_mdp_fmt_get_stride_contig(
			mdp_fmt, b->format.plane_fmt[0].stride, i);

		b->format.plane_fmt[i].stride = stride;
		b->format.plane_fmt[i].size = dip_mdp_fmt_get_plane_size(
			mdp_fmt, stride, pix_mp->height, i);
		b->iova[i] = b->iova[i-1] + b->format.plane_fmt[i-1].size;
		pr_info("Contiguous-mp-buf:plane(%i),stride(%d),size(%d),iova(%llx)",
					  i,
					  b->format.plane_fmt[i].stride,
					  b->format.plane_fmt[i].size,
					  (unsigned long long) b->iova[i]);
		total_plane_size += b->format.plane_fmt[i].size;
	}

	b->usage = ctx_buf->buffer_usage;

	pr_info("Contiguous-mp-buf(%s),v4l2-sizeimage(%d),total-plane-size(%d)\n",
		buf_name,
		pix_mp->plane_fmt[0].sizeimage,
		total_plane_size);

	return 0;
}

static int fill_ipi_img_param(struct img_image_buffer *img,
	struct mtk_isp_ctx_buffer *ctx_buf, char *buf_name)
{
		img->format.width = ctx_buf->fmt.pix_mp.width;
		img->format.height = ctx_buf->fmt.pix_mp.height;

		if (ctx_buf->ctx_fmt != NULL) {
			img->format.colorformat =
				ctx_buf->ctx_fmt->fmt.img.mdp_color;
		} else {
			pr_err("%s's ctx format not set\n", buf_name);
			return -EINVAL;
		}

		img->format.plane_fmt[0].size =
			ctx_buf->fmt.pix_mp.plane_fmt[0].sizeimage;
		img->format.plane_fmt[0].stride =
			ctx_buf->fmt.pix_mp.plane_fmt[0].bytesperline;
		img->iova[0] = ctx_buf->daddr;
		img->usage = ctx_buf->buffer_usage;

		pr_debug("IPI(%s): w(%d),h(%d),c(%x),size(%d)\n",
			buf_name,
			img->format.width,
			img->format.height,
			img->format.colorformat);

		pr_debug("stride(%d),ycbcr(%d),iova(%llx),u(%d)\n",
			img->format.plane_fmt[0].size,
			img->format.plane_fmt[0].stride,
			img->format.ycbcr_prof,
			(unsigned long long)img->iova[0],
			img->usage);

		return 0;
}

static int fill_input_ipi_param(struct img_input *iin,
	struct mtk_isp_ctx_buffer *ctx_buf, char *buf_name)
{
		struct img_image_buffer *img = &iin->buffer;
		/* Will map the vale with V4L2 color space in the future */
		img->format.ycbcr_prof = 1;
		if (is_contig_mp_buffer(ctx_buf))
			return fill_ipi_img_param_mp(img, ctx_buf, buf_name);
		else
			return fill_ipi_img_param(img, ctx_buf, buf_name);
}

static int fill_output_ipi_param(struct img_output *iout,
	struct mtk_isp_ctx_buffer *ctx_buf_out,
	struct mtk_isp_ctx_buffer *ctx_buf_in, char *buf_name)
{
		int r = 0;
		struct img_image_buffer *img = &iout->buffer;

		/* Will map the vale with V4L2 color space in the future */
		img->format.ycbcr_prof = 0;

		if (is_contig_mp_buffer(ctx_buf_out))
			r = fill_ipi_img_param_mp(img, ctx_buf_out, buf_name);
		else
			r = fill_ipi_img_param(img, ctx_buf_out, buf_name);

		iout->crop.left = 0;
		iout->crop.top = 0;
		iout->crop.width = ctx_buf_in->fmt.pix_mp.width;
		iout->crop.height = ctx_buf_in->fmt.pix_mp.height;
		iout->crop.left_subpix = 0;
		iout->crop.top_subpix = 0;
		iout->crop.width_subpix = 0;
		iout->crop.height_subpix = 0;
		iout->rotation = ctx_buf_out->rotation;

		pr_info("IPI-ext(%s):c_l(%d),c_t(%d),c_w(%d),c_h(%d)\n",
			buf_name, iout->crop.left, iout->crop.top,
			iout->crop.width,
			iout->crop.height);

		pr_info("c_ls(%d),c_ts(%d),c_ws(%d),c_hs(%d),r(%d)\n",
			iout->crop.left_subpix,
			iout->crop.top_subpix,
			iout->crop.width_subpix, iout->crop.height_subpix,
			iout->rotation);

		return r;
}

static int mtk_isp_ctx_dip_start(struct mtk_isp_ctx *dev_ctx,
		struct mtk_isp_ctx_start_param *param)
{
	struct platform_device *pdev = dev_ctx->pdev;
	int i = 0;
	int ret = 0;
	int out_img_buf_idx = 0;
	struct mtk_isp_dev_stat_event_data event_data;
	struct img_ipi_frameparam dip_param;
	struct mtk_isp_ctx_buffer *ctx_buf_in = NULL;
	struct mtk_isp_ctx_buffer *ctx_buf_out = NULL;
	struct mtk_isp_ctx_buffer *ctx_buf_tuning = NULL;

	int scan_queue_idx[] = {
		MTK_ISP_CTX_P2_RAW_QUEUE_IN, MTK_ISP_CTX_P2_TUNING_QUEUE_IN,
		MTK_ISP_CTX_P2_MDP0_QUEUE_OUT,	MTK_ISP_CTX_P2_MDP1_QUEUE_OUT};
	int total_buffer_scan = ARRAY_SIZE(scan_queue_idx);

	if (pdev == NULL || param == NULL) {
		dev_err(&pdev->dev,
			"pdev(%llx) and param(%llx) in start can't be NULL\n",
			(long long)pdev, (long long)param);
		return -EINVAL;
	}

	dev_dbg(&pdev->dev,
		"trigger mtk_isp_dip_start: pdev(%llx), frame(%x)\n",
		(long long)pdev, param->frame_bundle->id);

	/* Fill ipi params for P2 driver */
	memset(&dip_param, 0, sizeof(struct img_ipi_frameparam));

	dip_param.index = param->frame_bundle->id;
	dip_param.num_outputs = param->frame_bundle->num_img_capture_bufs;
	dip_param.num_inputs = param->frame_bundle->num_img_output_bufs;
	dip_param.type = STREAM_ISP_IC;

	dev_dbg(&pdev->dev, "DIP frame idx(%d),num_out(%d),num_in(%d)\n",
		param->frame_bundle->id,
		dip_param.num_outputs,
		dip_param.num_inputs);


	/* Tuning buffer */
	ctx_buf_tuning =
		param->frame_bundle->buffers[MTK_ISP_CTX_P2_TUNING_QUEUE_IN];
	if (ctx_buf_tuning != NULL) {
		dev_dbg(&pdev->dev,
			"Tunning buf queued: pa(%llx),va(%llx),iova(%llx)\n",
			(unsigned long long)ctx_buf_tuning->paddr,
			(unsigned long long)ctx_buf_tuning->vaddr,
			(unsigned long long)ctx_buf_tuning->daddr);
		dip_param.tuning_data.pa = (uint32_t)ctx_buf_tuning->paddr;
		dip_param.tuning_data.va = (uint64_t)ctx_buf_tuning->vaddr;
		dip_param.tuning_data.iova = (uint32_t)ctx_buf_tuning->daddr;
	} else {
		dev_dbg(&pdev->dev,
			"Doesn't enqueued tunning buffer, by-pass\n");
	dip_param.tuning_data.pa = 0;
	dip_param.tuning_data.va = 0;
	dip_param.tuning_data.iova = 0;
	}

	/* Raw-in buffer */
	ctx_buf_in =
		param->frame_bundle->buffers[MTK_ISP_CTX_P2_RAW_QUEUE_IN];
	if (ctx_buf_in != NULL) {
		struct img_input *iin = &dip_param.inputs[0];

		fill_input_ipi_param(iin, ctx_buf_in, "RAW");
	}

	/* MDP 0 buffer */
	ctx_buf_out =
		param->frame_bundle->buffers[MTK_ISP_CTX_P2_MDP0_QUEUE_OUT];
	if (ctx_buf_out != NULL) {
		struct img_output *iout = &dip_param.outputs[out_img_buf_idx];

		fill_output_ipi_param(iout, ctx_buf_out, ctx_buf_in, "MPD0");
		out_img_buf_idx++;
	}

	/* MDP 0 buffer */
	ctx_buf_out =
		param->frame_bundle->buffers[MTK_ISP_CTX_P2_MDP1_QUEUE_OUT];
	if (ctx_buf_out != NULL) {
		struct img_output *iout = &dip_param.outputs[out_img_buf_idx];

		fill_output_ipi_param(iout, ctx_buf_out, ctx_buf_in,  "MPD1");
		out_img_buf_idx++;
	}

	/* Dump all information carried in this param */
	for (i = 0; i < total_buffer_scan; i++) {
		int queue_idx = scan_queue_idx[i];
		dma_addr_t daddr;
		void *vaddr = NULL;
		struct mtk_isp_ctx_buffer *buf
	 = param->frame_bundle->buffers[queue_idx];

		dev_dbg(&pdev->dev, "get buf, queue = %d, addr = 0x%llx\n",
			queue_idx, (long long)buf);

		if (buf == NULL) {
			dev_dbg(&pdev->dev, "CTX buf(frame=%d, queue=%d) is NULL(disabled)\n",
				param->frame_bundle->id, queue_idx);
			continue;
		}

		daddr = buf->daddr;
		vaddr = buf->vaddr;

		if (buf->image) {
			struct v4l2_pix_format_mplane *pix_fmt =
				&buf->fmt.pix_mp;

			if (pix_fmt == NULL)
				dev_warn(&pdev->dev, "v4l2_pix_format is NULL,  queue=%d\n",
				queue_idx);
			else
				dev_info(&pdev->dev,
					"Buf from frame(%d):w(%d),h(%d),fmt(%d),color(%d),size(%d)\n",
				buf->frame_id,
				pix_fmt->width,	pix_fmt->height,
				pix_fmt->pixelformat,
				pix_fmt->colorspace,
				pix_fmt->plane_fmt[0].sizeimage);
		} else {
			struct v4l2_meta_format *meta_fmt = &buf->fmt.meta;

			if (meta_fmt == NULL)
				dev_warn(&pdev->dev, "meta_fmt is NULL,  queue=%d(disabled)\n",
				queue_idx);
			else
				dev_info(&pdev->dev,
					"Buf from frame(%d):metatype(%d), size(%d)\n",
				buf->frame_id, meta_fmt->dataformat,
				meta_fmt->buffersize);
		}
	}


	dev_info(&pdev->dev,
		"Delegate job to mtk_dip_enqueue: pdev(%llx), frame(%d)\n",
		(long long)pdev, param->frame_bundle->id);
#ifdef MTK_ISP_CTX_DIP_V4L2_UT
	ret = check_and_refill_dip_ut_start_ipi_param(&dip_param,
		ctx_buf_in, ctx_buf_out);
	if (ret)
		pr_err("DIP ipi param check failed!\n");
	else
		mtk_dip_enqueue(pdev, &dip_param);
#else
	ret = mtk_dip_enqueue(pdev, &dip_param);
#endif /* MTK_ISP_CTX_DIP_V4L2_UT */

	if (ret) {
		dev_warn(&pdev->dev,
			"mtk_dip_enqueue failed: %d, will return buffer to user directly\n",
			ret);
		return -EBUSY;
	}
	/* Send event to the usrsapce */
	event_data.frame_number = param->frame_bundle->id;
	event_data.irq_status_mask = 0;
	event_data.dma_status_mask = 0;
	mtk_isp_ctx_param_queue_event_dev_state(param,
		&event_data);
	return ret;
}

static int mtk_isp_ctx_dip_open(struct mtk_isp_ctx *dev_ctx,
		struct mtk_isp_ctx_open_param *param)
{
	struct platform_device *pdev = dev_ctx->pdev;

	dev_dbg(&pdev->dev,
		"mtk_isp_dip_open: pdev(%llx), enabled DMA port %x\n",
		(long long)pdev, param->enabled_dma_ports);
	return mtk_dip_open(pdev);

}

static int mtk_isp_ctx_dip_release(struct mtk_isp_ctx *dev_ctx,
		struct mtk_isp_ctx_release_param *param)
{
	struct platform_device *pdev = dev_ctx->pdev;

	dev_dbg(&pdev->dev,
		"release: pdev(%llx)\n", (long long)pdev);
	return mtk_dip_release(pdev);
}


static int mtk_isp_ctx_dip_streamon(struct mtk_isp_ctx *dev_ctx,
		struct mtk_isp_ctx_streamon_param *param)
{
	struct platform_device *pdev = dev_ctx->pdev;
	unsigned short ctx_id = dev_ctx->ctx_id;

	dev_dbg(&pdev->dev,
		"streamon: pdev(%llx), ctx(%d)\n", (long long)pdev, ctx_id);
	return mtk_dip_streamon(pdev, ctx_id);
}

static int mtk_isp_ctx_dip_streamoff(struct mtk_isp_ctx *dev_ctx,
		struct mtk_isp_ctx_streamoff_param *param)
{
	struct platform_device *pdev = dev_ctx->pdev;
	unsigned short ctx_id = dev_ctx->ctx_id;

	dev_dbg(&pdev->dev,
		"streamoff: pdev(%llx), ctx(%d)\n", (long long)pdev, ctx_id);
	return mtk_dip_streamoff(pdev, ctx_id);
}

static struct mtk_isp_ctx_desc mtk_isp_ctx_desc_dip_preview = {
	"proc_device_dip_preview", mtk_isp_ctx_dip_preview_init,};

static struct mtk_isp_ctx_desc mtk_isp_ctx_desc_dip_capture = {
	"proc_device_dip_capture", mtk_isp_ctx_dip_capture_init,};

int mtk_isp_ctx_dip_v4l2_init(struct platform_device *pdev,
	struct mtk_isp_dev *isp_preview_dev,
	struct mtk_isp_dev *isp_capture_dev)
{
	struct media_device *media_dev;
	struct v4l2_device *v4l2_dev;
	struct v4l2_ctrl_handler *ctrl_handler;
	int ret = 0;

	/* initialize the v4l2 common part */
	dev_info(&pdev->dev, "init v4l2 common part: dev=%llx\n",
		(unsigned long long)&pdev->dev);

	media_dev = &isp_preview_dev->media_dev;
	v4l2_dev = &isp_preview_dev->v4l2_dev;
	ctrl_handler = &isp_preview_dev->ctx.ctrl_handler;


	ret = mtk_isp_media_register(&pdev->dev,
		media_dev,
		MTK_ISP_DEV_DIP_MEDIA_MODEL_NAME);

	ret = mtk_isp_v4l2_register(&pdev->dev,
		media_dev,
		v4l2_dev,
		ctrl_handler);

	dev_info(&pdev->dev, "init v4l2 preview part\n");
	ret = mtk_isp_dev_core_init_ext(pdev,
		isp_preview_dev, &mtk_isp_ctx_desc_dip_preview,
		media_dev, v4l2_dev);

	if (ret)
		dev_err(&pdev->dev, "Preview v4l2 part init failed: %d\n", ret);

	dev_info(&pdev->dev, "init v4l2 capture part\n");


	ret = mtk_isp_dev_core_init_ext(pdev,
		isp_capture_dev, &mtk_isp_ctx_desc_dip_capture,
		media_dev, v4l2_dev);

	if (ret)
		dev_err(&pdev->dev, "Capture v4l2 part init failed: %d\n", ret);

	return ret;
}

/* MTK ISP context initialization */
int mtk_isp_ctx_dip_preview_init(struct mtk_isp_ctx *preview_ctx)
{
	preview_ctx->ctx_id = MTK_ISP_CTX_P2_ID_PREVIEW;

	/* Initialize main data structure */
	mtk_isp_ctx_core_queue_setup(preview_ctx, &preview_queues_setting);

	return mtk_isp_ctx_core_steup(preview_ctx,
		&mtk_isp_ctx_dip_preview_setting);
}
EXPORT_SYMBOL_GPL(mtk_isp_ctx_dip_preview_init);

/* MTK ISP context initialization */
int mtk_isp_ctx_dip_capture_init(struct mtk_isp_ctx *capture_ctx)
{
	capture_ctx->ctx_id =  MTK_ISP_CTX_P2_ID_CAPTURE;
	/* Initialize main data structure */
	mtk_isp_ctx_core_queue_setup(capture_ctx, &capture_queues_setting);

	return mtk_isp_ctx_core_steup(capture_ctx,
		&mtk_isp_ctx_dip_capture_setting);

}
EXPORT_SYMBOL_GPL(mtk_isp_ctx_dip_capture_init);
