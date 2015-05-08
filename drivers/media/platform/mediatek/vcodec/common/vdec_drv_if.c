/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: PC Chen <pc.chen@mediatek.com>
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

#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/interrupt.h>

#include "mtk_vcodec_drv.h"
#include "mtk_vcodec_dec.h"
#include "mtk_vcodec_pm.h"

#include "vdec_drv_if.h"
#include "vdec_drv_base.h"
#include "vdec_h264_if.h"

#define DEC_MAX_WIDTH		4096
#define DEC_MAX_HEIGHT		2176

static int vdec_find_free_fb(unsigned long handle, struct vdec_fb *fb)
{
	unsigned int i;
	struct vdec_handle *h = ((struct vdec_handle *)handle);

	for (i = 0; i < MAX_BUFFER_SIZE; i++) {
		if (h->frm_bufs[i].fb == NULL) {
			h->frm_bufs[i].fb = fb;
			h->frm_bufs[i].fb->fb_status = FB_ST_NORMAL;
			h->frm_bufs[i].disp_flag = false;
			if (NULL != fb)
				pr_debug("Set fb[%d]=0x%0lx, VA : 0x%0lx", i,
					 (unsigned long)fb, fb->base.va);
			return 0;
		}
	}

	pr_debug("vdec_find_free_fb no found?");

	return -EBUSY;
}

static void vdec_dump_fbufs(unsigned long handle)
{
	unsigned int i;
	struct vdec_handle *h = ((struct vdec_handle *)handle);

	pr_debug("-----Start vdec_dump_fbufs-----");

	for (i = 0; i < MAX_BUFFER_SIZE; i++)
		if (h->frm_bufs[i].fb)
			pr_debug("fb[%d] = 0x%lx, VA : 0x%lx disp=%d\n", i,
				 (unsigned long)h->frm_bufs[i].fb,
				h->frm_bufs[i].fb->base.va,
				h->frm_bufs[i].disp_flag);

	pr_debug("-----End vdec_dump_fbufs-----");
}

static struct vdec_fb *vdec_get_disp_fb(unsigned long handle,
					struct vdec_fb *fb)
{
	unsigned int i;
	struct vdec_handle *h = ((struct vdec_handle *)handle);

	for (i = 0; i < MAX_BUFFER_SIZE; i++) {
		if (h->frm_bufs[i].fb != NULL &&
		    !h->frm_bufs[i].disp_flag &&
		    h->frm_bufs[i].fb == fb) {
			pr_debug("Get disp fb[%d] = 0x%lx, VA : 0x%lx\n",
				 i, (unsigned long)h->frm_bufs[i].fb,
				fb->base.va);
			h->frm_bufs[i].disp_flag = true;
			return h->frm_bufs[i].fb;
		}
	}

	pr_debug("vdec_get_disp_fb not fuond, 0x%p VA : 0x%08lx\n", fb ,
		 fb->base.va);
	vdec_dump_fbufs(handle);

	return NULL;
}

static struct vdec_fb *vdec_get_free_fb(unsigned long handle,
					struct vdec_fb *fb)
{
	unsigned int i;
	struct vdec_handle *h = ((struct vdec_handle *)handle);
	struct vdec_fb *free_fb = NULL;

	for (i = 0; i < MAX_BUFFER_SIZE; i++) {
		if ((fb != NULL && h->frm_bufs[i].fb == fb) ||
		    (fb == NULL && h->frm_bufs[i].fb != NULL)) {
			free_fb = h->frm_bufs[i].fb;
			h->frm_bufs[i].disp_flag = false;
			h->frm_bufs[i].fb = NULL;
			pr_debug("Get Free fb[%d] = %p, VA : 0x%lx\n",
				 i, free_fb, free_fb->base.va);
			break;
		}
	}

	if (free_fb == NULL && fb != NULL) {
		pr_debug("vdec_get_free_fb not fuond, VA : 0x%08lx\n",
			 fb->base.va);
		vdec_dump_fbufs(handle);
	}

	return free_fb;
}

int vdec_if_query_capability(enum vdec_query_type type, void *in, void *out)
{
	struct vdec_query_vid_fmt *in_fmt;
	struct vdec_query_vid_fmt *out_fmt;

	pr_debug("vdec_if_query_capability()\n");

	if (!out)
		return -EINVAL;

	switch (type) {
	case QUERY_TYPE_FBTYPE:
		*((unsigned int *)out) = FBTYPE_YUV420_BK_16x1;
		break;

	case QUERY_TYPE_VIDEO_FORMAT:
		if (!in)
			return -EINVAL;
		in_fmt  = (struct vdec_query_vid_fmt *)in;
		out_fmt = (struct vdec_query_vid_fmt *)out;

		out_fmt->width = DEC_MAX_WIDTH;
		out_fmt->height = DEC_MAX_HEIGHT;
		out_fmt->resolution = RESOLUTION_SUPPORT_2160P;
		out_fmt->stride_align = 16;
		out_fmt->slice_height_align  = 32;
		out_fmt->pixel_fmt = PIXEL_FORMAT_YUV_420_PLANAR_MTK;

		switch (in_fmt->vid_fmt) {
		case VIDEO_FMT_H264:
			out_fmt->vid_fmt = VIDEO_FMT_H264;
			out_fmt->profile = PROFILE_H264_BASELINE |
					   PROFILE_H264_CONSTRAINED_BASELINE |
					   PROFILE_H264_MAIN |
					   PROFILE_H264_HIGH;
			out_fmt->level = VIDEO_LEVEL_5;
			break;

		case VIDEO_FMT_VP8:
			out_fmt->vid_fmt = VIDEO_FMT_VP8;
			out_fmt->profile = MPEG_PROFILE_MPEG4_SIMPLE;
			out_fmt->level = VIDEO_LEVEL_MEDIUM;
			break;

		case VIDEO_FMT_VP8_WEBP_PICTURE_MODE:
			out_fmt->vid_fmt = VIDEO_FMT_VP8_WEBP_PICTURE_MODE;
			out_fmt->profile = MPEG_PROFILE_MPEG4_SIMPLE;
			out_fmt->level = VIDEO_LEVEL_MEDIUM;
			break;

		case VIDEO_FMT_VP8_WEBP_MB_ROW_MODE:
			out_fmt->vid_fmt = VIDEO_FMT_VP8_WEBP_MB_ROW_MODE;
			out_fmt->profile = MPEG_PROFILE_MPEG4_SIMPLE;
			out_fmt->level = VIDEO_LEVEL_MEDIUM;
			break;

		default:
			return -EINVAL;
		}

		if ((in_fmt->profile & out_fmt->profile) == 0 ||
		    in_fmt->level > out_fmt->level            ||
		    in_fmt->resolution > out_fmt->resolution  ||
		    in_fmt->width > out_fmt->width            ||
		    in_fmt->width * in_fmt->height >
		    out_fmt->width * out_fmt->height) {
			pr_err("IN: profile %d level %d, res=%d, wxh=%dx%d",
			       in_fmt->profile, in_fmt->level,
			       in_fmt->resolution,
			       in_fmt->width, in_fmt->height);

			pr_err("OUT: profile %d level %d, res=%d, wxh=%dx%d",
			       in_fmt->profile, out_fmt->level,
			       out_fmt->resolution,
			       out_fmt->width, out_fmt->height);

			return -EINVAL;
		}
		break;

	default:
		return -EINVAL;
	}

	return 0;
}

int vdec_if_create(void *ctx, unsigned long *handle, enum vdec_video_fmt fmt)
{
	struct vdec_handle *h_vdec;

	pr_debug("%s()->fmt=%x\n", __func__, fmt);

	h_vdec = kzalloc(sizeof(*h_vdec), GFP_KERNEL);
	if (!h_vdec)
		return -ENOMEM;

	pr_debug(" vdec_handle = 0x%lx\n", (unsigned long)h_vdec);

	h_vdec->fmt = fmt;

	switch (fmt) {
	case VIDEO_FMT_H264:
		h_vdec->dec_if = get_h264_dec_comm_if();
		break;
	default:
		pr_err("vdec_if_create FAIL:%d\n", fmt);
		return -EINVAL;
	}

	h_vdec->drv_init_flag = false;
	h_vdec->ctx = ctx;
	*handle = (unsigned long)h_vdec;

	return 0;
}

int vdec_if_init(unsigned long handle, struct vdec_ringbuf *bs,
		 struct vdec_seq_info *seq)
{
	struct vdec_handle *h = ((struct vdec_handle *)handle);
	int err = 0;

	pr_debug("->%s()\n", __func__);

	if (!h)
		return -EINVAL;

	switch (h->fmt) {
	case VIDEO_FMT_H264:
	case VIDEO_FMT_VP8:
	case VIDEO_FMT_VP8_WEBP_PICTURE_MODE:
	case VIDEO_FMT_VP8_WEBP_MB_ROW_MODE:
		break;

	default:
		pr_err("[ERR] vdec_if_init, fmt not support => %d\n", h->fmt);
		return -EINVAL;
	}

	mtk_vdec_lock(h->ctx);
	mtk_vcodec_dec_clock_on();
	err = h->dec_if->init(&h->drv_handle, h->ctx, bs, seq, h->fmt);
	mtk_vcodec_dec_clock_off();
	mtk_vdec_unlock(h->ctx);

	if (err != 0)
		h->drv_init_flag = false;
	else
		h->drv_init_flag = true;

	return err;
}

int vdec_if_decode(unsigned long handle, struct vdec_ringbuf *bs,
		   struct vdec_fb *fb, enum vdec_status *status)
{
	int ret = 0;
	struct vdec_handle *h = ((struct vdec_handle *)handle);

	pr_debug("vdec_if_decode, decode type -> %d\n",
		 ((struct vdec_handle *)handle)->fmt);

	if (!status)
		return -EINVAL;

	if (fb != NULL)
		vdec_find_free_fb(handle, fb);

	if (bs) {
		if ((bs->base.va & 63) != 0 ||
		    (bs->base.pa & 63) != 0) {
			pr_err("Err:in buf not 64 align, VA=0x%lx,PA=0x%lx",
			       bs->base.va, bs->base.pa);
			return -EINVAL;
		}

		if ((fb->base.va & 511) != 0 ||
		    (fb->base.pa & 511) != 0) {
			pr_err("Err:out buf not 512 align, VA=0x%lx, PA=0x%lx",
			       fb->base.va, fb->base.pa);
			return -EINVAL;
		}
	}

	if (!h->ctx) {
		pr_debug("%s,%d:Error: h->ctx == 0 !\n", __func__, __LINE__);
		return -EINVAL;
	}
	pr_debug("%s,: ctx_id=%d\n", __func__, h->ctx->idx);

	mtk_vdec_lock(h->ctx);
	mtk_vcodec_dec_clock_on();
	pr_debug("enable dec irq\n");
	enable_irq(h->ctx->dev->dec_irq);
	ret = h->dec_if->decode(h->drv_handle, bs, fb, status);
	pr_debug("disable dec irq\n");
	disable_irq(h->ctx->dev->dec_irq);
	mtk_vcodec_dec_clock_off();
	mtk_vdec_unlock(h->ctx);

	if (!bs) {
		pr_debug("vdec_if_decode EOF\n");
		h->flush_all_flag = true;
		vdec_dump_fbufs(handle);
	}

	pr_debug("vdec_if_decode -- ret = %d\n", ret);

	return ret;
}

static int vdec_get_type_disp_frame_buffer(struct vdec_handle *h,
					   struct vdec_fb **fb)
{
	struct vdec_fb *disp_fb;

	pr_debug("%s()->\n", __func__);

	if (!h || !fb)
		return -EINVAL;

	disp_fb = h->dec_if->get_display_buffer(h->drv_handle);
	if (disp_fb != NULL) {
		disp_fb = vdec_get_disp_fb((unsigned long)h, disp_fb);
		*fb = disp_fb;
	} else {
		*fb = NULL;
	}

	return 0;
}

static int vdec_get_type_free_frame_buffer(struct vdec_handle *h,
					   struct vdec_fb **fb)
{
	struct vdec_fb *free_fb;

	pr_debug("%s()->\n", __func__);

	if (!h || !fb)
		return -EINVAL;

	free_fb = h->dec_if->get_free_buffer(h->drv_handle);
	if (free_fb != NULL) {
		free_fb = vdec_get_free_fb((unsigned long)h, free_fb);
		*fb = free_fb;
	} else {
		*fb = NULL;
	}

	if (h->flush_all_flag && free_fb == NULL) {
		pr_debug("Flush all buffer now\n");
		free_fb = vdec_get_free_fb((unsigned long)h, NULL);
		if (free_fb == NULL)
			h->flush_all_flag = false;
		*fb = free_fb;
	}

	return 0;
}

int vdec_if_get_param(unsigned long handle, enum vdec_get_type type,
		      void *in, void *out)
{
	int ret = 0;
	struct vdec_handle *h = (struct vdec_handle *)handle;

	pr_debug("vdec_if_get_param h=0x%lx++ type=%d\n", handle, type);

	if (!h || !out)
		return -EINVAL;

	switch (type) {
	case GET_TYPE_DISP_FRAME_BUFFER:
		ret = vdec_get_type_disp_frame_buffer(h, out);
		break;

	case GET_TYPE_FREE_FRAME_BUFFER:
		ret = vdec_get_type_free_frame_buffer(h, out);
		break;

	case GET_TYPE_GET_PIXEL_FORMAT:
		*(unsigned long *)out = (unsigned long)
					PIXEL_FORMAT_YUV_420_PLANAR_MTK;
		break;

	default:
		ret = h->dec_if->get_param(h->drv_handle, type, in, out);
		break;
	}
	pr_debug("vdec_if_get_param  ret = %d--\n", ret);
	return ret;
}

int vdec_if_set_param(unsigned long handle, enum vdec_set_type type, void *in)
{
	int ret = 0;
	struct vdec_handle *h = (struct vdec_handle *)handle;
	struct vdec_set_dec_mode *m;

	pr_debug("vdec_if_set_param %d type\n", type);

	switch (type) {
	case SET_TYPE_SET_DECODE_MODE:
		if (h != NULL && h->drv_handle != 0) {
			m = (struct vdec_set_dec_mode *)in;
			h->dec_mode.mode = m->mode;
			h->dec_mode.disp_frm_num = m->disp_frm_num;
			h->dec_mode.drop_frm_num = m->drop_frm_num;

			ret = h->dec_if->set_param(h->drv_handle,
						   SET_TYPE_SET_DECODE_MODE,
						   in);
		}
		break;

	default:
		if (h != NULL)
			ret = h->dec_if->set_param(h->drv_handle, type, in);
		break;
	}

	return ret;
}

int vdec_if_deinit(unsigned long handle)
{
	int ret = 0;
	struct vdec_handle *h = (struct vdec_handle *)handle;

	pr_debug("vdec_if_deinit\n");

	if (h->drv_init_flag) {
		ret = h->dec_if->deinit(h->drv_handle);
		h->drv_init_flag = false;
	}

	return ret;
}

int vdec_if_release(unsigned long handle)
{
	struct vdec_handle *h = (struct vdec_handle *)handle;

	pr_debug("vdec_if_release\n");

	kfree(h);

	return 0;
}
