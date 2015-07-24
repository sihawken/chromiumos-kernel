/*
 *  soc-hda-sst-cldma.c - Code Loader DMA handler
 *
 *  Copyright (C) 2015 Intel Corp
 *  Author: Subhransu S. Prusty <subhransu.s.prusty@intel.com>
 *  ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; version 2 of the License.
 *
 *  This program is distributed in the hope that it will be useful, but
 *  WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  General Public License for more details.
 *
 *
 * ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
 */

#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/kthread.h>
#include <linux/mutex.h>
#include <linux/irqreturn.h>
#include <sound/soc-hda-sst-dsp.h>

void ssth_cldma_int_enable(struct sst_dsp_ctx *ctx)
{
	sst_updatel_bits(ctx, HDA_ADSP_REG_ADSPIC,
			ADSPIC_CL_DMA, 0x2);
}
void ssth_cldma_int_disable(struct sst_dsp_ctx *ctx)
{
	sst_updatel_bits(ctx, HDA_ADSP_REG_ADSPIC,
			ADSPIC_CL_DMA, 0);
}

/* Code loader helper APIs */
static void ssth_skl_cl_setup_bdle(struct sst_dsp_ctx *ctx, struct snd_dma_buffer *dmab_data,
		u32 **bdlp)
{
	u32 *bdl = *bdlp;

	phys_addr_t addr = virt_to_phys(dmab_data->area);

	bdl[0] = cpu_to_le32(lower_32_bits(addr));
	bdl[1] = cpu_to_le32(upper_32_bits(addr));
	bdl[2] = ctx->cl_dev.bufsize;
	bdl[3] = 0;
}

/* Setup controller*/
static void ssth_skl_cl_setup_controller(struct sst_dsp_ctx  *ctx,
		struct snd_dma_buffer *dmab_bdl, unsigned int max_size)
{
	sst_writel(ctx, CL_SD_BDLPL, CL_SD_BDLPLBA(dmab_bdl->addr));
	sst_writel(ctx, CL_SD_BDLPU, CL_SD_BDLPUBA(dmab_bdl->addr));

	sst_writel(ctx, CL_SD_CBL, max_size);
	sst_writel(ctx, CL_SD_LVI, 0);
	sst_updatel(ctx, CL_SD_CTL, IOCE_MASK, CL_SD_CTL_IOCE(1));
	sst_updatel(ctx, CL_SD_CTL, FEIE_MASK, CL_SD_CTL_FEIE(1));
	sst_updatel(ctx, CL_SD_CTL, DEIE_MASK, CL_SD_CTL_DEIE(1));
	sst_updatel(ctx, CL_SD_CTL, STRM_MASK,
				CL_SD_CTL_STRM(1));
}

static void ssth_skl_setup_spb(struct sst_dsp_ctx  *ctx, unsigned int size)
{
	sst_updatel(ctx, CL_SPBFIFO_SPBFCCTL,
			SPIBE_MASK, CL_SPBFIFO_SPBFCCTL_SPIBE(1));
}

static void ssth_skl_cleanup_spb(struct sst_dsp_ctx *ctx)
{
	sst_updatel(ctx, CL_SPBFIFO_SPBFCCTL,
			SPIBE_MASK,  CL_SPBFIFO_SPBFCCTL_SPIBE(0));
	sst_writel(ctx, CL_SPBFIFO_SPIB, 0);
}

static void ssth_skl_cl_trigger(struct sst_dsp_ctx  *ctx, bool enable, int sz)
{
	if (enable) {
		sst_updatel(ctx, CL_SD_CTL, RUN_MASK, CL_SD_CTL_RUN(1));
		sst_writel(ctx, CL_SPBFIFO_SPIB, sz);
	} else
		sst_updatel(ctx, CL_SD_CTL, RUN_MASK, CL_SD_CTL_RUN(0));
}

static void ssth_skl_cl_cleaup(struct sst_dsp_ctx  *ctx)
{
	sst_updatel(ctx, CL_SD_CTL, IOCE_MASK, CL_SD_CTL_IOCE(0));
	sst_updatel(ctx, CL_SD_CTL, FEIE_MASK, CL_SD_CTL_FEIE(0));
	sst_updatel(ctx, CL_SD_CTL, DEIE_MASK, CL_SD_CTL_DEIE(0));
	sst_updatel(ctx, CL_SD_CTL, STRM_MASK, CL_SD_CTL_STRM(0));

	sst_writel(ctx, CL_SD_BDLPL, CL_SD_BDLPLBA(0));
	sst_writel(ctx, CL_SD_BDLPU, 0);

	sst_writel(ctx, CL_SD_CBL, 0);
	sst_writel(ctx, CL_SD_LVI, 0);
}

void ssth_skl_cl_dma_free_buf(struct sst_dsp_ctx *ctx)
{
	ctx->dsp_ops.free_dma_buf(ctx->dev, &ctx->cl_dev.dmab_bdl);
	ctx->dsp_ops.free_dma_buf(ctx->dev, &ctx->cl_dev.dmab_data);
	ssth_skl_cl_cleaup(ctx);
	ssth_skl_cleanup_spb(ctx);
}
EXPORT_SYMBOL_GPL(ssth_skl_cl_dma_free_buf);

void ssth_skl_cl_dma_transfer(struct sst_dsp_ctx *ctx, const void *data, unsigned int size)
{
	unsigned int cur_pos, offset;

	if ((size % PAGE_SIZE) != 0)
		offset = PAGE_SIZE;
	else
		offset = size;
	cur_pos = ctx->cl_dev.mailbox_offset + offset;
	ctx->cl_dev.spib += offset;
	if (cur_pos > ctx->cl_dev.bufsize) {
		ctx->cl_dev.mailbox_offset = 0;
		cur_pos = offset;
	}

	memcpy(ctx->cl_dev.dmab_data.area + ctx->cl_dev.mailbox_offset, data, size);
	ctx->cl_dev.mailbox_offset = cur_pos;

	/* Setup controller*/
	ssth_skl_cl_setup_controller(ctx, &ctx->cl_dev.dmab_bdl, ctx->cl_dev.spib);
	ssth_skl_setup_spb(ctx, ctx->cl_dev.spib);
	ssth_skl_cl_trigger(ctx, true, ctx->cl_dev.spib);
}
EXPORT_SYMBOL_GPL(ssth_skl_cl_dma_transfer);

void ssth_skl_cl_cleanup_transfer(struct sst_dsp_ctx *ctx)
{
	ssth_skl_cl_trigger(ctx, false, 0);
}
EXPORT_SYMBOL_GPL(ssth_skl_cl_cleanup_transfer);

int ssth_cl_dma_prepare(struct sst_dsp_ctx *ctx, u32 pg_count)
{
	int ret = 0;
	u32 *bdl;

	ctx->cl_dev.bufsize = pg_count * PAGE_SIZE;

	dev_dbg(ctx->dev, "%s: buffer size: %u\n", __func__, ctx->cl_dev.bufsize);

	/* Allocate buffer*/
	ret = ctx->dsp_ops.alloc_dma_buf(ctx->dev,
			&ctx->cl_dev.dmab_data, ctx->cl_dev.bufsize);
	if (ret < 0) {
		dev_err(ctx->dev, "Alloc buffer for base fw failed: %x", ret);
		return ret;
	}
	/* Setup CL DMA ring buffer */
	/* Allocate bdl */
	ret = ctx->dsp_ops.alloc_dma_buf(ctx->dev,
			&ctx->cl_dev.dmab_bdl, PAGE_SIZE);
	if (ret < 0) {
		dev_err(ctx->dev, "Alloc buffer for blde failed: %x", ret);
		ctx->dsp_ops.free_dma_buf(ctx->dev, &ctx->cl_dev.dmab_data);
		return ret;
	}
	bdl = (u32 *)ctx->cl_dev.dmab_bdl.area;

	/* Allocate BDLs */
	ssth_skl_cl_setup_bdle(ctx, &ctx->cl_dev.dmab_data, &bdl);

	return ret;
}
EXPORT_SYMBOL_GPL(ssth_cl_dma_prepare);
