/*
 * Rockchip RK3288 VPU codec driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Alpha Lin <Alpha.Lin@rock-chips.com>
 *
 * Copyright (C) 2014 Google, Inc.
 *	Tomasz Figa <tfiga@chromium.org>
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

#include <linux/bug.h>
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/stddef.h>
#include <linux/vmalloc.h>

#include "rk3288_vpu_common.h"

#define ASSERT(x)		WARN_ON(!(x))

#define VP8_CABAC_CTX_OFFSET	192
#define VP8_CABAC_CTX_SIZE	((55 + 96) << 3)

struct rk3288_vpu_hw_work {
	struct work_struct work;
	struct rk3288_vpu_ctx *ctx;
};

/**
 * struct rk3288_vpu_reg - Information about a rk3288 vpu reg config entry
 *
 * @name:		Name of this reg entry
 * @base:		Offset(Byte) in whole regs buf
 * @mask:		Value mask
 * @lsb:		Offset(Bit) in this reg(u32) value
 */
struct rk3288_vpu_reg {
	const char* name;
	const u32 base;
	const u32 mask;
	const u32 lsb;
};

#define RK3288_VPU_REG_DECLARE(reg, mask, base, lsb)	\
	static const struct rk3288_vpu_reg reg =	\
		{ #reg, mask, base, lsb }

/* output dst buffer, align to 8 Bytes */
RK3288_VPU_REG_DECLARE(ENC_BASE_STREAM, 0x014, 0xffffffff, 0);

/* output dst buffer's align offset(bits) */
RK3288_VPU_REG_DECLARE(ENC_STARET_OFFSET, 0x094, 0x1f800000, 23);

/* output ctrl buf, hw put output buffers' sizes in this */
RK3288_VPU_REG_DECLARE(ENC_BASE_CONTROL, 0x018, 0xffffffff, 0);

/* output mv buf */
RK3288_VPU_REG_DECLARE(ENC_BASE_MV_WRITE, 0x0d0, 0xffffffff, 0);

/* input cabac table */
RK3288_VPU_REG_DECLARE(ENC_BASE_CABAC_CTX, 0x0cc, 0xffffffff, 0);

/* input segment map */
RK3288_VPU_REG_DECLARE(ENC_BASE_VP8_SEGMENT_MAP, 0x11c, 0xffffffff, 0);

/* output dct partition addr & its size limit */
RK3288_VPU_REG_DECLARE(ENC_BASE_PARTITION_1, 0x0e8, 0xffffffff, 0);
RK3288_VPU_REG_DECLARE(ENC_STREAM_BUF_LIMIT, 0x060, 0xffffffff, 0);

/* output ref & rec buf addrs */
RK3288_VPU_REG_DECLARE(ENC_BASE_REF_LUM, 0x01c, 0xffffffff, 0);
RK3288_VPU_REG_DECLARE(ENC_BASE_REF_CHR, 0x020, 0xffffffff, 0);
RK3288_VPU_REG_DECLARE(ENC_BASE_REC_LUM, 0x024, 0xffffffff, 0);
RK3288_VPU_REG_DECLARE(ENC_BASE_REC_CHR, 0x028, 0xffffffff, 0);

/* input src bufs */
RK3288_VPU_REG_DECLARE(ENC_BASE_IN_LUM, 0x02c, 0xffffffff, 0);
RK3288_VPU_REG_DECLARE(ENC_BASE_IN_CB, 0x030, 0xffffffff, 0);
RK3288_VPU_REG_DECLARE(ENC_BASE_IN_CR, 0x034, 0xffffffff, 0);

#define FIX_SIZE(w, h)			(round_up(w, 16) * round_up(h, 16))

#define U32_ELEM(array, offset)		(((u32 *)array)[(offset) >> 2])

static u32 rk3288_vpu_get_reg(struct memory_area *regs,
			      const struct rk3288_vpu_reg *reg)
{
	u32 val = 0;

	ASSERT(((u32)regs->data % 4) == 0);
	ASSERT(regs->size > reg->base);

	val = U32_ELEM(regs->data, reg->base);
	return (val & reg->mask) >> reg->lsb;
}

static void rk3288_vpu_update_reg(struct memory_area *regs,
				  const struct rk3288_vpu_reg *reg, u32 value)
{
	u32 val = 0;
	u32 new_val = 0;

	ASSERT(((u32)regs->data % 4) == 0);
	ASSERT((reg->mask >> reg->lsb) >= value);
	ASSERT(regs->size > reg->base);

	val = U32_ELEM(regs->data, reg->base);
	new_val = ((value << reg->lsb) & reg->mask) | (val & ~(reg->mask));

	U32_ELEM(regs->data, reg->base) = new_val;
}

static int dma_alloc(struct rk3288_vpu_dev *dev, size_t size,
		     struct dma_addr *addr)
{
	addr->vir_addr = dma_alloc_coherent(&dev->plat_dev->dev, size,
					    &addr->dma_addr, GFP_KERNEL);
	return addr->vir_addr == NULL ? -1 : 0;
}

static void dma_free(struct rk3288_vpu_dev *dev, size_t size,
		     struct dma_addr *addr)
{
	dma_free_coherent(&dev->plat_dev->dev, size, addr->vir_addr,
			  addr->dma_addr);
}

void rk3288_vpu_prepare_destination(struct rk3288_vpu_ctx *ctx,
				    void *dst, size_t dst_size,
				    const u8 *header)
{
	ASSERT(dst_size >= RK3288_HEADER_SIZE);
	memcpy(dst, (void *)header, RK3288_HEADER_SIZE);
}

int rk3288_vpu_init(struct rk3288_vpu_ctx *ctx)
{
	enum VPU_CLIENT_TYPE client_type = VPU_TYPE_BUTT;

	int ret = 0;
	const size_t w = ctx->src_fmt.width;
	const size_t h = ctx->src_fmt.height;
	const size_t ref_size = FIX_SIZE(w, h) * 3 / 2;
	const size_t mv_size = DIV_ROUND_UP(w, 16) * DIV_ROUND_UP(h, 16) << 2;

	const u32 codec_mode = ctx->vpu_dst_fmt->codec_mode;

	struct rk3288_vpu_hw_ctx *hw_ctx = &ctx->hw_ctx;

	memset(hw_ctx, 0, sizeof(struct rk3288_vpu_hw_ctx));

	if (dma_alloc(ctx->dev, CTRL_BUF_SIZE, &hw_ctx->ctrl_buf) != 0) {
		vpu_err("allocate failed\n");
		ret = -ENOMEM;
		goto failed;
	}

	if (dma_alloc(ctx->dev, mv_size, &hw_ctx->mv_buf) != 0) {
		vpu_err("allocate failed\n");
		ret = -ENOMEM;
		goto failed;
	}

	if (dma_alloc(ctx->dev, ref_size << 1,
		      &hw_ctx->ext_buf) != 0) {
		vpu_err("allocate failed\n");
		ret = -ENOMEM;
		goto failed;
	}
	hw_ctx->ref_buf = hw_ctx->ext_buf.dma_addr;

	/* create work queue for hw enc/dec work */
	hw_ctx->work_queue = create_singlethread_workqueue("vpu work queue");
	if (hw_ctx->work_queue == NULL) {
		vpu_err("create vpu work queue failed\n");
		ret = -EINVAL;
		goto failed;
	}

	hw_ctx->session_id = vcodec_create_session();
	if (!hw_ctx->session_id) {
		vpu_err("failed to create session!\n");
		ret = -EINVAL;
		goto failed;
	}

	switch (codec_mode) {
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
	vcodec_set_client_type(client_type, hw_ctx->session_id);

	return ret;

failed:

	rk3288_vpu_deinit(ctx);
	return ret;
}

void rk3288_vpu_deinit(struct rk3288_vpu_ctx *ctx)
{
	const size_t w = ctx->src_fmt.width;
	const size_t h = ctx->src_fmt.height;
	const size_t ref_size = FIX_SIZE(w, h) * 3 / 2;
	const size_t mv_size = DIV_ROUND_UP(w, 16) * DIV_ROUND_UP(h, 16) << 2;

	struct rk3288_vpu_hw_ctx *hw_ctx = &ctx->hw_ctx;

	if (hw_ctx->session_id) {
		vcodec_reclaim_session(hw_ctx->session_id);
		hw_ctx->session_id = 0;
	}

	if (hw_ctx->work_queue != NULL) {
		destroy_workqueue(hw_ctx->work_queue);
		hw_ctx->work_queue = NULL;
	}

	if (hw_ctx->ctrl_buf.vir_addr != NULL) {
		dma_free(ctx->dev, CTRL_BUF_SIZE, &hw_ctx->ctrl_buf);
		hw_ctx->ctrl_buf.vir_addr = NULL;
	}

	if (hw_ctx->mv_buf.vir_addr != NULL) {
		dma_free(ctx->dev, mv_size, &hw_ctx->mv_buf);
		hw_ctx->mv_buf.vir_addr = NULL;
	}

	if (hw_ctx->ext_buf.vir_addr != NULL) {
		dma_free(ctx->dev, ref_size << 1, &hw_ctx->ext_buf);
		hw_ctx->ext_buf.vir_addr = NULL;
	}
}

size_t rk3288_vpu_process_destination(struct rk3288_vpu_ctx *ctx,
				    void *dst, size_t dst_size)
{
	struct rk3288_vpu_hw_ctx *hw_ctx = &ctx->hw_ctx;

	/* hardware will pass output sizes through this */
	u32 *size_array = (u32 *)hw_ctx->ctrl_buf.vir_addr;
	size_t ext_hdr_size = size_array[0];
	size_t data_size = size_array[1];

	/***
	 * From:
	 * |<--hdr-->|<--ext hdr-->|<-gap->|<---dct part---
	 * |<-------dct part offset------->|
	 *
	 * To:
	 * |<--hdr-->|<--ext hdr-->|<---dct part---
	 ***/
	void *move_dst = dst + hw_ctx->hdr_size + ext_hdr_size;
	void *move_src = dst + hw_ctx->dct_partition_offset;
	ASSERT((dst_size - hw_ctx->dct_partition_offset) > data_size);

	memmove(move_dst, move_src, data_size);

	return hw_ctx->hdr_size + ext_hdr_size + data_size;
}

static void vp8_patch_regs(struct rk3288_vpu_ctx *ctx,
			   struct memory_area *regs)
{
	struct rk3288_vpu_hw_ctx *hw_ctx = &ctx->hw_ctx;
	struct rk3288_vpu_run_data *data = &ctx->run.data;

	size_t width = ctx->src_fmt.width;
	size_t height = ctx->src_fmt.height;
	size_t ref_size = FIX_SIZE(width, height) * 3 / 2;

	dma_addr_t cabac_ctx_addr = data->priv_src_buf +
				    VP8_CABAC_CTX_OFFSET;

	dma_addr_t rec_buf = hw_ctx->ext_buf.dma_addr +
			     ((hw_ctx->ref_buf == hw_ctx->ext_buf.dma_addr) ?
			     ref_size : 0);

	/* userspace will pass hdr size through this  */
	size_t hdr_size = rk3288_vpu_get_reg(regs, &ENC_BASE_STREAM);

	/***
	 * stream addr-->|
	 * align 64bits->|<-start offset->|
	 * |<---------header size-------->|<---dst buf---
	 ***/
	dma_addr_t dst_buf = data->dst_buf + hw_ctx->hdr_size;
	dma_addr_t stream_addr = round_down(dst_buf, 8);
	u32 start_offset = (dst_buf - stream_addr) << 3;
	hw_ctx->hdr_size = hdr_size;

	/* 1 / 10 for header, rest for dct partion */
	hw_ctx->dct_partition_offset = round_up(data->dst_size / 10, 8);

	rk3288_vpu_update_reg(regs, &ENC_BASE_STREAM, stream_addr);
	rk3288_vpu_update_reg(regs, &ENC_STARET_OFFSET, start_offset);

	rk3288_vpu_update_reg(regs, &ENC_BASE_CONTROL,
			      hw_ctx->ctrl_buf.dma_addr);
	rk3288_vpu_update_reg(regs, &ENC_BASE_MV_WRITE,
			      hw_ctx->mv_buf.dma_addr);

	rk3288_vpu_update_reg(regs, &ENC_BASE_PARTITION_1,
			      data->dst_buf + hw_ctx->dct_partition_offset);
	rk3288_vpu_update_reg(regs, &ENC_STREAM_BUF_LIMIT,
			      data->dst_size - hw_ctx->dct_partition_offset);

	/* set ref buf */
	rk3288_vpu_update_reg(regs, &ENC_BASE_REF_LUM,
			      hw_ctx->ref_buf);
	rk3288_vpu_update_reg(regs, &ENC_BASE_REF_CHR,
			      hw_ctx->ref_buf + FIX_SIZE(width, height));

	/* set rec buf */
	rk3288_vpu_update_reg(regs, &ENC_BASE_REC_LUM,
			      rec_buf);
	rk3288_vpu_update_reg(regs, &ENC_BASE_REC_CHR,
			      rec_buf + FIX_SIZE(width, height));
	hw_ctx->ref_buf = rec_buf;

#if 0
	/* TODO:set src bufs */
	/* set src bufs */
	rk3288_vpu_update_reg(regs, &ENC_BASE_IN_LUM,
			      data->src_buf_lum);
	rk3288_vpu_update_reg(regs, &ENC_BASE_IN_CB,
			      data->src_buf_cb);
	rk3288_vpu_update_reg(regs, &ENC_BASE_IN_CR,
			      data->src_buf_cr);
#else
	/* just for test */
	rk3288_vpu_update_reg(regs, &ENC_BASE_IN_LUM,
			      data->src_buf);
	rk3288_vpu_update_reg(regs, &ENC_BASE_IN_CB,
			      data->src_buf);
	rk3288_vpu_update_reg(regs, &ENC_BASE_IN_CR,
			      data->src_buf);
#endif

	/* these two tables are stored in contiguous space */
	rk3288_vpu_update_reg(regs, &ENC_BASE_CABAC_CTX,
			      cabac_ctx_addr);
	rk3288_vpu_update_reg(regs, &ENC_BASE_VP8_SEGMENT_MAP,
			      cabac_ctx_addr + VP8_CABAC_CTX_SIZE);
}

static void rockchip_vpu_task_func(struct work_struct *work)
{
	int ret = 0;

	struct rk3288_vpu_hw_work *hw_work = container_of(work,
					     struct rk3288_vpu_hw_work,
					     work);
	struct rk3288_vpu_ctx *ctx = hw_work->ctx;
	struct rk3288_vpu_hw_ctx *hw_ctx = &ctx->hw_ctx;
	struct rk3288_vpu_run_data *data = &ctx->run.data;

	u32 codec_mode = ctx->vpu_dst_fmt->codec_mode;

	struct memory_area regs = {
		.data = (void *)data->cpu_parameters,
		.size = RK3288_REG_PARAMS_SIZE
	};

	switch (codec_mode) {
	case RK_VPU_CODEC_H264D:
	case RK_VPU_CODEC_VP8D:
	case RK_VPU_CODEC_H264E: {
		vpu_err("skip for now\n");
		break;
	}
	case RK_VPU_CODEC_VP8E: {

		vp8_patch_regs(ctx, &regs);

		/* write regs buf to hw */
		vcodec_set_reg(&regs, hw_ctx->session_id);

		/* TODO:remove workqueue, handle this in irq handler */
		/* trigger encode and wait for result */
		ret = vcodec_get_reg(&regs, hw_ctx->session_id);

		break;
	}
	default: {
		vpu_err("unknown vpu work type %d\n", codec_mode);
		break;
	}
	}

	/* TODO:call this in irq handler */
	rk3288_vpu_run_done(ctx, data, ret);
	kfree(hw_work);
}

void rk3288_vpu_run(struct rk3288_vpu_ctx *ctx,
		    struct rk3288_vpu_run_data *data)
{
	struct rk3288_vpu_hw_ctx *hw_ctx = &ctx->hw_ctx;
	struct rk3288_vpu_hw_work *hw_work = NULL;

	hw_work = kzalloc(sizeof(struct rk3288_vpu_hw_work), GFP_KERNEL);
	if (hw_work == NULL) {
		vpu_err("allocate failed\n");
		rk3288_vpu_run_done(ctx, data, -ENOMEM);
		return;
	}

	hw_work->ctx = ctx;

	INIT_WORK(&hw_work->work, rockchip_vpu_task_func);
	queue_work(hw_ctx->work_queue, &hw_work->work);
}
