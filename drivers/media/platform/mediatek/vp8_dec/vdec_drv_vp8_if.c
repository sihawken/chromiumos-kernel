/*
* Copyright (c) 2015 MediaTek Inc.
* Author: Jungchang Tsao <jungchang.tsao@mediatek.com>
*
* This program is free software; you can redistribute it and/or
* modify
* it under the terms of the GNU General Public License version 2 as
* published by the Free Software Foundation.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*/

#include <linux/types.h>

#include "vdec_drv_vp8_if.h"
#include "vdec_drv_vp8.h"
#include "vdec_drv_vp8_utility.h"

#define VP8_DEC_LOG_FILE "/tmp/vp8_dec.internal.log.txt"

static int vp8_dec_init(struct mtk_vcodec_ctx *ctx, struct mtk_vcodec_mem *bs,
			unsigned long *h_vdec, struct vdec_pic_info *pic_info)
{
	struct vdec_vp8_handle *handle;
	unsigned char *bs_va = (unsigned char *)bs->va;

	handle = kzalloc(sizeof(*handle), GFP_KERNEL);
	if (!handle)
		return -ENOMEM;

	(*h_vdec) = (unsigned long)handle;

#if VP8_DEC_LOG_EN
#if (VP8_DEC_LOG_DUMP || VP8_DEC_CRC_DUMP)
	handle->log = filp_open(VP8_DEC_LOG_FILE, O_RDWR | O_CREAT | O_TRUNC,
				0);
	if (!handle->log || IS_ERR(handle->log)) {
		handle->log = 0;
		pr_err("fail to create the log file %s\n", VP8_DEC_LOG_FILE);
	}
#endif
#endif

	VP8_DEC_LOGD(handle->log, "vp8_dec_init +\n");

	handle->frm_cnt = 0;
	handle->dec_mode = VP8_DEC_VIDEO_MODE;
	handle->wrapper_off = false;
	handle->mb_row_size = VP8_DEC_MB_ROW_SIZE_MAX;
	handle->ctx = ctx;
	handle->dev = mtk_vcodec_get_plat_dev(ctx);

	if (0 != vp8_dec_vpu_init(handle, ((*(bs_va + 9) << 24) |
				  (*(bs_va + 8) << 16) | (*(bs_va + 7) << 8) |
				  *(bs_va + 6)))) {
		VP8_DEC_LOGE(handle->log, "[E]vp8_dec_vpu_init -\n");
		return -EINVAL;
	}

	if (0 != vp8_get_hw_reg_base(handle)) {
		VP8_DEC_LOGE(handle->log, "[E]vp8_get_hw_reg_base\n");
		return -EINVAL;
	}

	if (0 != vp8_init_proc(handle, pic_info)) {
		VP8_DEC_LOGE(handle->log, "[E]vp8_init_proc\n");
		return -EINVAL;
	}

	if (0 != vp8_alloc_work_buf(handle)) {
		VP8_DEC_LOGE(handle->log, "[E]vp8_alloc_work_buf\n");
		return -EINVAL;
	}

	VP8_DEC_LOGD(handle->log, "vp8_dec_init -\n");

	return 0;
}

int vp8_dec_decode(unsigned long h_vdec, struct mtk_vcodec_mem *bs,
		   struct vdec_fb *fb, bool *res_chg)
{
	struct vdec_vp8_handle *handle = (struct vdec_vp8_handle *)
			h_vdec;
	struct vdec_vp8_frm_hdr *frm_hdr = &handle->vpu.drv->frm_hdr;

	VP8_DEC_LOGD(handle->log, "vp8_dec_decode +\n");

	handle->cur_fb = fb;

	if ((bs == NULL) && (fb == NULL)) {
		vp8_reset(handle);
		VP8_DEC_LOGI(handle->log, "vp8_dec_decode [EOS] -\n");
		return 0;
	}

	if (bs == NULL) {
		VP8_DEC_LOGE(handle->log,
			     "[E]VP8 Decoder received NULL bs buffer\n");
		vp8_add_to_fb_free_list(handle, fb);
		return -EINVAL;
	}

	frm_hdr->fifo_start_va = (unsigned long)bs->va;
	frm_hdr->fifo_start_pa = bs->dma_addr;
	frm_hdr->fifo_end_va = (unsigned long)bs->va + bs->size + 1024;
	frm_hdr->fifo_end_pa = bs->dma_addr + bs->size + 1024;
	frm_hdr->frm_size = bs->size;
	frm_hdr->vld_start_va = (unsigned long)bs->va;
	frm_hdr->vld_start_pa = bs->dma_addr;
	frm_hdr->write_pos_va = (unsigned long)bs->va + bs->size + 1024;
	frm_hdr->write_pos_pa = bs->dma_addr + bs->size + 1024;
	VP8_DEC_LOGI(handle->log, "Input BS Size = %ld\n", bs->size);

	VP8_BENCHMARK_START(handle);
	if (0 != vp8_dec_proc(handle)) {
		VP8_DEC_LOGE(handle->log, "[E]vp8_dec_proc\n");
		vp8_add_to_fb_free_list(handle, fb);
		return -EINVAL;
	}
	VP8_BENCHMARK_END(handle, VDEC_VP8_DEC_TIME);

	if (frm_hdr->resolution_changed) {
		*res_chg = true;
		vp8_add_to_fb_free_list(handle, fb);
		return -EINVAL;
	}

	VP8_BENCHMARK_START(handle);
	if (0 != vp8_check_proc(handle)) {
		VP8_DEC_LOGE(handle->log, "[E]vp8_check_proc\n");
		vp8_add_to_fb_free_list(handle, fb);
		return -EINVAL;
	}
	VP8_BENCHMARK_END(handle, VDEC_VP8_WAIT_TIME);

	if (frm_hdr->show_frame == 0) {
		fb->status |= FB_ST_NOT_DISPLAY;
		VP8_DEC_LOGD(handle->log, "[vp8_dec_decode] fb no display\n");
	}

	handle->frm_cnt++;
	*res_chg = false;
	VP8_DEC_LOGD(handle->log, "vp8_dec_decode -\n");

	return 0;
}

static void vp8_dec_get_dispbuf(unsigned long h_vdec, struct vdec_fb **fb)
{
	struct vdec_vp8_fb_node *node;
	struct vdec_vp8_handle *handle = (struct vdec_vp8_handle *)h_vdec;

	VP8_DEC_LOGD(handle->log, "vp8_dec_get_dispbuf +\n");

	node = list_first_entry_or_null(&handle->disp_rdy_list,
					struct vdec_vp8_fb_node, list);
	if (node) {
		list_move_tail(&node->list, &handle->disp_fb_list);
		*fb = node->fb;
	} else {
		*fb = NULL;
	}

	VP8_DEC_LOGD(handle->log, "vp8_dec_get_dispbuf -\n");
}

static void vp8_dec_get_freebuf(unsigned long h_vdec, struct vdec_fb **fb)
{
	struct vdec_vp8_fb_node *node;
	struct vdec_vp8_handle *handle = (struct vdec_vp8_handle *)h_vdec;

	VP8_DEC_LOGD(handle->log, "vp8_dec_get_freebuf +\n");

	node = list_first_entry_or_null(&handle->dec_free_list,
					struct vdec_vp8_fb_node, list);
	if (node) {
		list_move_tail(&node->list, &handle->dec_fb_list);
		*fb = node->fb;
	} else {
		*fb = NULL;
	}

	VP8_DEC_LOGD(handle->log, "vp8_dec_get_freebuf -\n");
}

static void vp8_dec_get_pic_info(unsigned long h_vdec, void *out)
{
	struct vdec_vp8_handle *handle = (struct vdec_vp8_handle *)h_vdec;
	struct vdec_pic_info *pic = out;

	pic->pic_w = handle->vpu.drv->frm_hdr.width;
	pic->pic_h = handle->vpu.drv->frm_hdr.height;
	pic->buf_w = handle->vpu.drv->work_buf.frmbuf_width;
	pic->buf_h = handle->vpu.drv->work_buf.frmbuf_height;

	VP8_DEC_LOGI(handle->log, "pic(%d, %d), buf(%d, %d)\n",
		     pic->pic_w, pic->pic_h, pic->buf_w,
		     pic->buf_h);
}

static void vp8_dec_get_crop_info(unsigned long h_vdec, void *out)
{
	struct vdec_vp8_handle *handle = (struct vdec_vp8_handle *)h_vdec;
	struct v4l2_crop *cr = out;

	cr->c.left = 0;
	cr->c.top = 0;
	cr->c.width = handle->vpu.drv->frm_hdr.width;
	cr->c.height = handle->vpu.drv->frm_hdr.height;
	VP8_DEC_LOGI(handle->log, "get crop info l=%d, t=%d, w=%d, h=%d\n",
		     cr->c.left, cr->c.top, cr->c.width, cr->c.height);
}

int vp8_dec_get_param(unsigned long h_vdec, enum vdec_get_param_type type,
		      void *out)
{
	VP8_DEC_LOGD(handle->log, "vp8_dec_get_param %d +\n", type);

	switch (type) {
	case GET_PARAM_DISP_FRAME_BUFFER:
		vp8_dec_get_dispbuf(h_vdec, out);
		break;

	case GET_PARAM_FREE_FRAME_BUFFER:
		vp8_dec_get_freebuf(h_vdec, out);
		break;

	case GET_PARAM_PIC_INFO:
		vp8_dec_get_pic_info(h_vdec, out);
		break;

	case GET_PARAM_CROP_INFO:
		vp8_dec_get_crop_info(h_vdec, out);
		break;

	case GET_PARAM_DPB_SIZE:
		*((unsigned int *)out) = 4;
		break;

	default:
		VP8_DEC_LOGE(handle->log, "[E]vp8_dec_get_param %d\n", type);
		return -EINVAL;
	}

	VP8_DEC_LOGD(handle->log, "vp8_dec_get_param %d -\n", type);

	return 0;
}

int vp8_dec_deinit(unsigned long h_vdec)
{
	int ret = 0;
	struct vdec_vp8_handle *handle = (struct vdec_vp8_handle *)
			h_vdec;

	VP8_DEC_LOGD(handle->log, "vp8_dec_deinit +\n");

	if (0 != vp8_dec_vpu_deinit(handle)) {
		VP8_DEC_LOGE(handle->log, "[E]vp8_dec_vpu_deinit\n");
		ret = -EINVAL;
	}

	if (0 != vp8_free_work_buf(handle)) {
		VP8_DEC_LOGE(handle->log, "[E]vp8_free_work_buf\n");
		ret = -EINVAL;
	}

#if VP8_DEC_LOG_EN
#if (VP8_DEC_LOG_DUMP || VP8_DEC_CRC_DUMP)
	if (handle->log)
		filp_close(handle->log, NULL);
#endif
#endif

	VP8_BENCHMARK_DUMP(handle);

	kfree((struct vdec_vp8_handle *)h_vdec);

	VP8_DEC_LOGD(handle->log, "vp8_dec_deinit -\n");

	return ret;
}

struct vdec_common_if vdec_vp8_if = {
	vp8_dec_init,
	vp8_dec_decode,
	vp8_dec_get_param,
	vp8_dec_deinit,
};

struct vdec_common_if *get_vp8_dec_comm_if(void)
{
	return &vdec_vp8_if;
}
