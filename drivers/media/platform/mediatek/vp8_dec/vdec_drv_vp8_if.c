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

int vp8_dec_init(unsigned long *h_vdec, void *ctx,
		 struct vdec_ringbuf *bs, struct vdec_seq_info *seq,
		 enum vdec_video_fmt format)
{
	struct vdec_vp8_handle *handle;
	unsigned char *bs_va = (unsigned char *)bs->base.va;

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

	if (format != VIDEO_FMT_VP8) {
		VP8_DEC_LOGE(handle->log, "[E]VP8 Dec Mode = %d\n", format);
		return -EINVAL;
	}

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

	if (0 != vp8_init_proc(handle, seq)) {
		VP8_DEC_LOGE(handle->log, "[E]vp8_init_proc\n");
		return -EINVAL;
	}

	if (0 != vp8_alloc_work_buf(handle)) {
		VP8_DEC_LOGE(handle->log, "[E]vp8_alloc_work_buf\n");
		return -EINVAL;
	}

	/* ----> HW limitation */
	if ((handle->vpu.drv->work_buf.frmbuf_width > 4096) ||
	    (handle->vpu.drv->work_buf.frmbuf_height > 2160)) {
		VP8_DEC_LOGE(handle->log,
			     "[E] (W,H)=(%d,%d) not supported by VP8 decoder\n",
			     handle->vpu.drv->work_buf.frmbuf_width,
			     handle->vpu.drv->work_buf.frmbuf_height);
		return -EINVAL;
	}
	/* <---- HW limitation */

	VP8_DEC_LOGD(handle->log, "vp8_dec_init -\n");

	return 0;
}

int vp8_dec_decode(unsigned long h_vdec, struct vdec_ringbuf *bs,
		   struct vdec_fb *fb, enum vdec_status *status)
{
	struct vdec_vp8_handle *handle = (struct vdec_vp8_handle *)
			h_vdec;
	struct vdec_vp8_frm_hdr *frm_hdr = &handle->vpu.drv->frm_hdr;

	VP8_DEC_LOGD(handle->log, "vp8_dec_decode +\n");

	handle->cur_fb = fb;

	if ((bs == NULL) && (fb == NULL)) {
		vp8_fb_use_list_to_fb_free_list(handle);
		vp8_reset(handle);
		VP8_DEC_LOGI(handle->log, "vp8_dec_decode [EOS] -\n");
		return 0;
	}

	if ((handle->vpu.drv->work_buf.frmbuf_width > 4096) ||
	    (handle->vpu.drv->work_buf.frmbuf_height > 2160)) {
		VP8_DEC_LOGE(handle->log,
			     "[E] (W,H)=(%d,%d) not supported by VP8 decoder\n",
			     handle->vpu.drv->work_buf.frmbuf_width,
			     handle->vpu.drv->work_buf.frmbuf_height);
		vp8_add_to_fb_free_list(handle, fb);
		return -EINVAL;
	}

	if (bs == NULL) {
		VP8_DEC_LOGE(handle->log,
			     "[E]VP8 Decoder received NULL bs buffer\n");
		vp8_add_to_fb_free_list(handle, fb);
		return -EINVAL;
	}

	frm_hdr->fifo_start_va = bs->base.va;
	frm_hdr->fifo_start_pa = bs->base.pa;
	frm_hdr->fifo_end_va = bs->base.va + bs->base.size + 1024;
	frm_hdr->fifo_end_pa = bs->base.pa + bs->base.size + 1024;
	frm_hdr->frm_size = bs->base.size;
	frm_hdr->vld_start_va = bs->base.va;
	frm_hdr->vld_start_pa = bs->base.pa;
	frm_hdr->write_pos_va = bs->base.va + bs->base.size + 1024;
	frm_hdr->write_pos_pa = bs->base.pa + bs->base.size + 1024;
	VP8_DEC_LOGI(handle->log, "Input BS Size = %ld\n", bs->base.size);

	VP8_BENCHMARK_START(handle);
	if (0 != vp8_dec_proc(handle)) {
		VP8_DEC_LOGE(handle->log, "[E]vp8_dec_proc\n");
		vp8_add_to_fb_free_list(handle, fb);
		return -EINVAL;
	}
	VP8_BENCHMARK_END(handle, VDEC_VP8_DEC_TIME);

	if (frm_hdr->resolution_changed) {
		*status = VDEC_ST_RESOULTION_CHANGED;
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
		fb->fb_status |= FB_ST_NOT_DISPLAY;
		VP8_DEC_LOGD(handle->log, "[vp8_dec_decode] fb no display\n");
	}

	handle->frm_cnt++;

	VP8_DEC_LOGD(handle->log, "vp8_dec_decode -\n");

	return 0;
}

struct vdec_fb *vp8_dec_get_dispbuf(unsigned long h_vdec)
{
	struct vdec_fb *disp_buf = NULL;
	struct vdec_vp8_handle *handle = (struct vdec_vp8_handle *)
			h_vdec;

	VP8_DEC_LOGD(handle->log, "vp8_dec_get_dispbuf +\n");

	disp_buf = vp8_rm_from_fb_disp_list(handle);

	VP8_DEC_LOGD(handle->log, "vp8_dec_get_dispbuf -\n");

	return disp_buf;
}

struct vdec_fb *vp8_dec_get_freebuf(unsigned long h_vdec)
{
	struct vdec_fb *free_buf = NULL;
	struct vdec_vp8_handle *handle = (struct vdec_vp8_handle *)
			h_vdec;

	VP8_DEC_LOGD(handle->log, "vp8_dec_get_freebuf +\n");

	free_buf = vp8_rm_from_fb_free_list(handle);

	VP8_DEC_LOGD(handle->log, "vp8_dec_get_freebuf -\n");

	return free_buf;
}

int vp8_dec_get_param(unsigned long h_vdec, enum vdec_get_type type,
		      void *in_param, void *out_param)
{
	int ret = 0;
	struct vdec_vp8_handle *handle = (struct vdec_vp8_handle *)
			h_vdec;
	struct vdec_pic_info *pic_info = NULL;

	VP8_DEC_LOGD(handle->log, "vp8_dec_get_param %d +\n", type);

	switch (type) {
	case GET_TYPE_GET_PICTURE_INFO:
		pic_info = (struct vdec_pic_info *)out_param;
		pic_info->pic_w = handle->vpu.drv->frm_hdr.width;
		pic_info->pic_h = handle->vpu.drv->frm_hdr.height;
		pic_info->buf_w = handle->vpu.drv->work_buf.frmbuf_width;
		pic_info->buf_h = handle->vpu.drv->work_buf.frmbuf_height;

		VP8_DEC_LOGI(handle->log, "pic(%d, %d), buf(%d, %d)\n",
			     pic_info->pic_w, pic_info->pic_h, pic_info->buf_w,
			     pic_info->buf_h);
		break;

	case GET_TYPE_QUERY_VIDEO_DPB_SIZE:
		*((unsigned int *)out_param) = 4;
		break;

	default:
		VP8_DEC_LOGE(handle->log, "[E]vp8_dec_get_param %d\n", type);
		ret = -EINVAL;
		break;
	}

	VP8_DEC_LOGD(handle->log, "vp8_dec_get_param %d -\n", type);

	return ret;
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
	NULL,
	vp8_dec_deinit,
	vp8_dec_get_dispbuf,
	vp8_dec_get_freebuf,
};

struct vdec_common_if *get_vp8_dec_comm_if(void)
{
	return &vdec_vp8_if;
}
