/*
 * Rockchip RK3288 VPU codec driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 * 	Alpha Lin <Alpha.Lin@rock-chips.com>
 *
 * Copyright (C) 2014 Google, Inc.
 * 	Tomasz Figa <tfiga@chromium.org>
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/slab.h>
#include <linux/vmalloc.h>
#include <linux/sched.h>
#include <linux/stddef.h>

#include "rk3288_vpu_hw.h"

struct rk3288_vpu_hw_work {
	struct work_struct work;
	struct rk3288_vpu_hw_context *ctx;
	struct rk3288_vpu_run_data *data;
};

void rk3288_vpu_prepare_destination(struct rk3288_vpu_hw_context *ctx,
		void *dst, size_t dst_size,
		struct v4l2_priv_ctrl_rk3288_dst_hdr *header)
{
#if 0
	/* TODO:define rk3288_keyframe_hdr rk3288_pframe_hdr */
	enum rk3288_dst_header_type type =
		(enum rk3288_dst_header_type)header->type;
	int hdr_size = 0;

	switch (type) {
		case RK3288_KEYFRAME_HDR:
			hdr_size = sizeof(struct rk3288_keyframe_hdr);
			memcpy(dst, header->keyfrm_hdr, hdr_size);
			break;
		case RK3288_PFRAME_HDR:
			hdr_size = sizeof(struct rk3288_pframe_hdr);
			memcpy(dst, header->pframe_hdr, hdr_size);
					sizeof(struct rk3288_pframe_hdr));
			break;
	}
#endif

	/* TODO:store hdr_size somewhere, rockchip_vpu_task_func may need it */
}

int rk3288_vpu_init(struct rk3288_vpu_dev *dev,
		struct rk3288_vpu_hw_context *ctx,
		enum vpu_codec_mode type)
{
	enum VPU_CLIENT_TYPE client_type = VPU_TYPE_BUTT;

	memset(ctx, 0, sizeof(struct rk3288_vpu_hw_context));
	ctx->dev = dev;
	ctx->type = type;

	/* create work queue for hw enc/dec work */
	ctx->work_queue = create_singlethread_workqueue("vpu work queue");
	if (ctx->work_queue == NULL) {
		vpu_err("create vpu work queue failed\n");
		goto failed;
	}

#if 0
	/* TODO:add vcodec_service.c */
	ctx->session_id = vcodec_create_session();
	if (!ctx->session_id) {
		vpu_err("failed to create session!\n");
		goto failed;
	}

	switch (type) {
		case RK_VPU_CODEC_H264E:
		case RK_VPU_CODEC_VP8E:
			client_type = VPU_ENC;
			break;
		case RK_VPU_CODEC_H264D:
		case RK_VPU_CODEC_VP8D:
			client_type = VPU_DEC;
			break;
		default:
			client_type = VPU_TYPE_BUTT;
	}
	vcodec_set_client_type(client_type, ctx->session_id);
#endif
	return 0;

failed:

	rk3288_vpu_deinit(ctx);
	return -EINVAL;
}

void rk3288_vpu_deinit(struct rk3288_vpu_hw_context *ctx)
{
#if 0
	/* TODO:add vcodec_service.c */
	if (ctx->session_id) {
		vcodec_reclaim_session(ctx->session_id);
		ctx->session_id = 0;
	}
#endif

	if (ctx->work_queue != NULL) {
		destroy_workqueue(ctx->work_queue);
		ctx->work_queue = NULL;
	}
}

static void rockchip_vpu_task_func(struct work_struct *work)
{
	struct rk3288_vpu_hw_work *hw_work = container_of(work,
			struct rk3288_vpu_hw_work,
			work);
	struct rk3288_vpu_hw_context *ctx = hw_work->ctx;
	struct rk3288_vpu_run_data *data = hw_work->data;

	int ret = 0;
	switch (ctx->type) {
		case RK_VPU_CODEC_H264D:
		case RK_VPU_CODEC_VP8D:
		case RK_VPU_CODEC_H264E: {
			vpu_err("skip for now\n");
			break;
		}
		case RK_VPU_CODEC_VP8E: {
#if 0
			/* should there be a common struct for ptr & size? */
			struct vpu_req regs;
			regs.req = (RK_U32 *)data->cpu_parameters->data;
			regs.size = (RK_U32)data->cpu_parameters->size;
#endif
			/***
			 * TODO:
			 * process rk3288_vpu_run_data, update regs
			 *

--------output buffer addr + header size, addr aligns 8
  { HEncBaseStream, 0x014, 0xffffffff,  0, 0, "Base address for output stream data" },
--------store output buffer align bits
  { HEncStartOffset, 0x094, 0x1f800000, 23, 0, "Stream start offset = amount of StrmHdrRem (bits) [0..63]" },

--------alloc 1k for it
  { HEncBaseControl, 0x018, 0xffffffff,  0, 0, "Base address for output control data" },
--------alloc w * h * 3 / 2 for each one, w should aligns to 16
  { HEncBaseRefLum, 0x01c, 0xffffffff,  0, 0, "Base address for reference luma" },
  { HEncBaseRefChr, 0x020, 0xffffffff,  0, 0, "Base address for reference chroma" },
  { HEncBaseRecLum, 0x024, 0xffffffff,  0, 0, "Base address for reconstructed luma" },
  { HEncBaseRecChr, 0x028, 0xffffffff,  0, 0, "Base address for reconstructed chroma" },
  { HEncBaseInLum, 0x02c, 0xffffffff,  0, 0, "Base address for input picture luma" },
  { HEncBaseInCb, 0x030, 0xffffffff,  0, 0, "Base address for input picture cb" },
  { HEncBaseInCr, 0x034, 0xffffffff,  0, 0, "Base address for input picture cr" },

--------get those addrs from priv data(dma) and store in cpu param(regs)
  { HEncBaseCabacCtx, 0x0cc, 0xffffffff,  0, 0, "Base address for cabac context tables (H264) or probability tables (VP8)" },
  { HEncBaseVp8SegmentMap, 0x11C, 0xffffffff,  0, 0, "Base address for VP8 segmentation map, segmentId 2-bits/macroblock" },

			 ***/

#if 0
			/* TODO:add vcodec_service.c */
			vcodec_set_reg(&regs, ctx->session_id);

			/* trigger encode and wait for result */
			ret = vcodec_get_reg(&regs,
					ctx->session_id);
#endif
			/***
			 * TODO:
			 * 1,update rk3288_vpu_run_data(from regs)
			 * 2,move output buffers together
			 ***/

			break;
		}
		default: {
			vpu_err("unknown vpu work type %d\n", ctx->type);
			break;
		}
	}

	rk3288_vpu_run_done(ctx, data, ret);
	kfree(hw_work);
}

void rk3288_vpu_run(struct rk3288_vpu_hw_context *ctx,
		struct rk3288_vpu_run_data *data)
{
	struct rk3288_vpu_hw_work *hw_work = NULL;

	hw_work = kzalloc(sizeof(struct rk3288_vpu_hw_work), GFP_KERNEL);
	if (hw_work == NULL) {
		vpu_err("allocate failed\n");
		rk3288_vpu_run_done(ctx, data, -ENOMEM);
		return;
	}

	hw_work->ctx = ctx;
	hw_work->data = data;

	INIT_WORK(&hw_work->work, rockchip_vpu_task_func);
	queue_work(ctx->work_queue, &hw_work->work);
}
