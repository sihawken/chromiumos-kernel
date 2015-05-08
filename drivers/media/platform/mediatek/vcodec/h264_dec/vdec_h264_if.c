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

#include <linux/slab.h>

#include "vdec_drv_base.h"
#include "vdec_h264_if.h"
#include "vdec_h264_decode.h"
#include "vdec_h264_header.h"

#define H264_DRV_IF_MAGIC_CODE		0xabba4321

static int vdec_if_h264_init(unsigned long *h_vdec, void *ctx,
			     struct vdec_ringbuf *bs,
			     struct vdec_seq_info *seq,
			     enum vdec_video_fmt fmt)
{
	struct vdec_h264 *h = NULL;
	int err = 0;

	pr_debug("->%s()\n", __func__);

	if (!h_vdec || !bs || !seq) {
		pr_err("invalid input argument\n");
		return -EINVAL;
	}

	memset(seq, 0, sizeof(struct vdec_seq_info));
	h = kzalloc(sizeof(*h), GFP_KERNEL);
	if (!h) {
		err = -ENOMEM;
		goto error;
	}
	h->magic = H264_DRV_IF_MAGIC_CODE;
	h->ctx = ctx;

	err = vdec_h264_open(h, (unsigned char *)bs->base.va, bs->base.size,
			     (unsigned int)bs->base.pa, &h->h_inst);
	if (err != 0) {
		pr_err("%s: fail to open vdec_h264 = %d!\n", __func__, err);
		goto error;
	}

	err = vdec_h264_get_seq(h->h_inst, seq);
	if (err != 0) {
		pr_err("%s: failed to get seq info = %d !\n", __func__, err);
		goto error;
	}

	*h_vdec = (unsigned long)h;

	return 0;

error:
	kfree(h);
	return err;
}

static int vdec_if_h264_deinit(unsigned long h_vdec)
{
	struct vdec_h264 *h = NULL;

	if (!h_vdec)
		return -EINVAL;

	h = (struct vdec_h264 *)h_vdec;

	if (H264_DRV_IF_MAGIC_CODE != h->magic) {
		pr_err("%s: invalid magic code !\n", __func__);
		return -EINVAL;
	}

	vdec_h264_destroy(h->h_inst);
	kfree(h);

	return 0;
}

static int vdec_if_h264_decode(unsigned long h_vdec, struct vdec_ringbuf *bs,
			       struct vdec_fb *fb, enum vdec_status *status)
{
	struct vdec_h264 *h = NULL;
	int err;

	if (!h_vdec || !status)
		return -EINVAL;

	h = (struct vdec_h264 *)h_vdec;

	if (H264_DRV_IF_MAGIC_CODE != h->magic) {
		pr_err("invalid magic code !\n");
		return -EINVAL;
	}

	*status = 0;

	/* bs == NULL means EOS, flush all frame buffers */
	if (NULL == bs) {
		pr_debug("flush all frame buffers\n");
		return vdec_h264_decode(h->h_inst, 1, NULL, 0, bs, fb);
	}

	err = vdec_h264_decode(h->h_inst, 1, (unsigned char *)bs->base.va,
			       bs->base.size, bs, fb);
	if (err != 0) {
		pr_debug("vdec_h264_decode = %d\n", err);
		return err;
	}

	vdec_h264_get_fb_count(h->h_inst);

	return 0;
}

static struct vdec_fb *vdec_if_h264_get_dispbuf(unsigned long h_vdec)
{
	struct vdec_h264 *h = NULL;
	struct vdec_fb *fb;
	int err;

	if (!h_vdec)
		return NULL;

	h = (struct vdec_h264 *)h_vdec;

	if (H264_DRV_IF_MAGIC_CODE != h->magic) {
		pr_err("invalid magic code !\n");
		return NULL;
	}

	err = vdec_h264_get_disp_fb(h->h_inst, &fb);
	if (err != 0) {
		pr_debug("failed to get display fb %d\n", err);
		return NULL;
	} else {
		return fb;
	}
}

static struct vdec_fb *vdec_if_h264_get_freebuf(unsigned long h_vdec)
{
	struct vdec_h264 *h = NULL;
	struct vdec_fb *fb;
	int err;

	pr_debug("%s()->\n", __func__);

	if (!h_vdec)
		return NULL;

	h = (struct vdec_h264 *)h_vdec;

	if (H264_DRV_IF_MAGIC_CODE != h->magic) {
		pr_err("%s: invalid magic code !\n", __func__);
		return NULL;
	}

	err = vdec_h264_get_free_fb(h->h_inst, &fb);
	if (err != 0) {
		pr_debug("%s: failed to get free fb %d\n", __func__, err);
		return NULL;
	} else {
		return fb;
	}
}

static int vdec_if_h264_get_param(unsigned long h_vdec,
				  enum vdec_get_type type, void *in,
				  void *out)
{
	struct vdec_h264 *h = NULL;

	if (!h_vdec)
		return -EINVAL;

	h = (struct vdec_h264 *)h_vdec;

	if (H264_DRV_IF_MAGIC_CODE != h->magic) {
		pr_err("%s: invalid magic code !\n", __func__);
		return -EINVAL;
	}
	return vdec_h264_get_para(h->h_inst, type, in, out);
}

static int vdec_if_h264_set_param(unsigned long h_vdec,
				  enum vdec_set_type type, void *in)
{
	struct vdec_h264 *h = NULL;

	if (!h_vdec)
		return -EINVAL;

	h = (struct vdec_h264 *)h_vdec;

	if (H264_DRV_IF_MAGIC_CODE != h->magic) {
		pr_err("%s: invalid magic code !\n", __func__);
		return -EINVAL;
	}

	return vdec_h264_set_para(h->h_inst, type, in);
}

struct vdec_common_if vdec_h264_if = {
	vdec_if_h264_init,
	vdec_if_h264_decode,
	vdec_if_h264_get_param,
	vdec_if_h264_set_param,
	vdec_if_h264_deinit,
	vdec_if_h264_get_dispbuf,
	vdec_if_h264_get_freebuf,
};

struct vdec_common_if *get_h264_dec_comm_if(void)
{
	return &vdec_h264_if;
}

