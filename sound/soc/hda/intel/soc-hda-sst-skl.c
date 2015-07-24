/*
 *  soc_hda_sst-skl.c - HDA DSP library functions for SKL platform
 *
 *  Copyright (C) 2014 Intel Corp
 *  Author:Rafal Redzimski <rafal.f.redzimski@intel.com>
 *		 Jeeja KP <jeeja.kp@intel.com>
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
#include <linux/firmware.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/io.h>
#include <sound/soc-hda-sst-ipc.h>
#include <sound/soc-hda-sst-dsp.h>
#include "soc-hda-sst-skl-fw.h"

#define SKL_FW_ROM_BASEFW_ENTERED_TIMEOUT		300
#define SKL_ROM_INIT_DONE_TIMEOUT 1000
#define SKL_FWLOAD_DONE_TIMEOUT 10000

/* Intel® HD Audio L2 local SRAM Windoww 0*/
#define SKL_HDA_ADSP_SRAM0_BASE		0x8000

/* Firmware status window */
#define SKL_HDA_ADSP_REG_FW_STATUS	SKL_HDA_ADSP_SRAM0_BASE
#define SKL_HDA_ADSP_REG_ERRORCODE	(SKL_HDA_ADSP_REG_FW_STATUS + 0x4)
#define SKL_HDA_ADSP_REG_ROM_INFO	(SKL_HDA_ADSP_REG_FW_STATUS + 0x18)
#define SKL_HDA_ADSP_CDMA_WA(val)	(val & (1 << 9))

static int sst_skl_load_base_firmware(struct sst_dsp_ctx *ctx);
static int sst_skl_set_dsp_D0(struct sst_dsp_ctx *ctx);
static int sst_skl_set_dsp_D3(struct sst_dsp_ctx *ctx);
static uint sst_skl_get_errorcode(struct sst_dsp_ctx *ctx);
static bool sst_skl_is_cldma_wa(struct sst_dsp_ctx *ctx);

struct sst_ops skl_ops = {
	/*.parse_fw = sst_skl_parse_fw_image,*/
	.set_state_D0 = sst_skl_set_dsp_D0,
	.set_state_D3 = sst_skl_set_dsp_D3,
	.load_fw = sst_skl_load_base_firmware,
	.get_fw_errorcode = sst_skl_get_errorcode,
};


#define INSTANCE_ID 0
#define FW_MODULE_ID 0

static int sst_skl_set_dsp_D0(struct sst_dsp_ctx *ctx)
{
	int ret;

	dev_dbg(ctx->dev, "In %s:\n", __func__);

	ret = sst_skl_load_base_firmware(ctx);
	if (ret < 0) {
		dev_err(ctx->dev, "unable to load firmware\n");
		return ret;
	}

	sst_dsp_set_state_locked(ctx, SST_DSP_RUNNING);
	return ret;
}


static int sst_skl_set_dsp_D3(struct sst_dsp_ctx *ctx)
{
	int ret;
	struct dxstate_info dx;

	dev_dbg(ctx->dev, "In %s:\n", __func__);
	if (!sst_dsp_is_running(ctx))
		return 0;

	dx.core_mask = DSP_CORE0_MASK;
	dx.dx_mask = ADSP_IPC_D3_MASK;
	ret = cavs_sst_ipc_set_dx(ctx->ipc, INSTANCE_ID, FW_MODULE_ID, &dx);
	if (ret < 0) {
		dev_err(ctx->dev, "Failed to set DSP to D3 state\n");
		return ret;
	}

	ret = sst_disable_dsp_core(ctx);
	if (ret < 0) {
		dev_err(ctx->dev, "disable dsp core failed ret: %d\n", ret);
		ret = -EIO;
	}
	sst_dsp_set_state_locked(ctx, SST_DSP_RESET);
	return ret;
}

static bool check_fw_status(struct sst_dsp_ctx *ctx, u32 status)
{
	u32 cur_sts;
	cur_sts = sst_readl_alt(ctx, SKL_HDA_ADSP_REG_FW_STATUS) & FW_STATUS_MASK;
	return (cur_sts == status) ? true : false;
}

static int sst_req_firmware(struct sst_dsp_ctx *ctx, u32 *fw_pg_count)
{
	struct sst_fw_image_manifest *manifest;
	int ret = 0;
	u32 fw_sz;

	ret = request_firmware(&ctx->fw, "dsp_fw_release.bin", ctx->dev);
	if (ret < 0) {
		dev_err(ctx->dev, "Request firmware failed %d\n", ret);
		sst_disable_dsp_core(ctx);
		return -EIO;
	}
	manifest = (struct sst_fw_image_manifest *)ctx->fw->data;
	*fw_pg_count =
		manifest->adsp_fw_bin_desc.header.preload_page_count;
	fw_sz = *fw_pg_count * PAGE_SIZE;

	dev_info(ctx->dev, "ADSP FW version: %u.%u.%.2u.%u\n",
			manifest->adsp_fw_bin_desc.header.major_version,
			manifest->adsp_fw_bin_desc.header.minor_version,
			manifest->adsp_fw_bin_desc.header.hotfix_version,
			manifest->adsp_fw_bin_desc.header.build_version);

	if (fw_sz > ctx->fw->size) {
		dev_err(ctx->dev, "Preloaded base fw size is bigger then whole fw image");
		sst_disable_dsp_core(ctx);
		release_firmware(ctx->fw);
		ret = -EIO;
	}
	return 0;
}

int sst_skl_init(struct device *dev, void __iomem *mmio_base, int irq,
		struct sst_dsp_loader_ops dsp_ops, struct sst_dsp_ctx **dsp)
{
	struct sst_dsp_ctx *ctx;
	u32 fw_pg_count = 0;
	int ret = 0;

	ctx = devm_kzalloc(dev, sizeof(*ctx), GFP_KERNEL);
	if (ctx == NULL)
		return -ENOMEM;
	ctx->mmio_base = mmio_base;
	ctx->irq = irq;
	ctx->dev = dev;

	dev_dbg(dev, "mmio_base: 0x%p\n", ctx->mmio_base);
	mutex_init(&ctx->cl_dev.cl_dma_lock);
	ctx->dsp_ops = dsp_ops;
	ctx->window.w0stat = mmio_base + SKL_HDA_ADSP_SRAM0_BASE;
	ctx->window.w0up = mmio_base + SKL_HDA_ADSP_SRAM0_BASE + WINDOW0_STAT_SIZE;
	ctx->window.w1 = mmio_base + HDA_ADSP_SRAM1_BASE;
	ctx->window.w0stat_size = WINDOW0_STAT_SIZE;
	ctx->window.w0up_size = WINDOW0_UP_SIZE;
	ctx->window.w1_size = WINDOW1_SIZE;

	ctx->ops = skl_ops;

	ret = sst_dsp_init(ctx);
	if (ret < 0)
		return ret;
	ret = sst_req_firmware(ctx, &fw_pg_count);
	if (ret < 0)
		return ret;
	ret = ssth_cl_dma_prepare(ctx, fw_pg_count);
	if (ret < 0)
		return ret;
	ret = ctx->ops.load_fw(ctx);
	if (ret < 0) {
		dev_err(dev, "Load base fw failed : %x", ret);
		return ret;
	}
	ctx->ipc_mailbox_uses_cldma = sst_skl_is_cldma_wa(ctx);

	if (dsp)
		*dsp = ctx;
	return 0;
}
EXPORT_SYMBOL_GPL(sst_skl_init);

int sst_skl_free(struct sst_dsp_ctx *ctx)
{
	int ret = 0;

	dev_dbg(ctx->dev, "In %s\n", __func__);

	release_firmware(ctx->fw);
	ssth_skl_cl_dma_free_buf(ctx);
	sst_disable_dsp_core(ctx);

	return ret;
}
EXPORT_SYMBOL_GPL(sst_skl_free);

static int sst_skl_transfer_firmware(struct sst_dsp_ctx  *ctx)
{
	int ret = 0;

	mutex_lock(&ctx->cl_dev.cl_dma_lock);
	ssth_skl_cl_dma_transfer(ctx, ctx->fw->data, ctx->cl_dev.bufsize);

	ret = sst_register_poll(ctx,
			SKL_HDA_ADSP_REG_FW_STATUS,
			FW_STATUS_MASK,
			FW_ROM_BASEFW_ENTERED,
			SKL_FW_ROM_BASEFW_ENTERED_TIMEOUT,
			"Firmware boot");

	/* Reset controller*/
	ssth_skl_cl_cleanup_transfer(ctx);
	mutex_unlock(&ctx->cl_dev.cl_dma_lock);

	return ret;
}

static int sst_skl_load_base_firmware(struct sst_dsp_ctx *ctx)
{
	int ret = 0, i;
	u32 reg;

	ctx->ipc->boot_complete = false;
	ret = sst_boot_dsp(ctx);
	if (ret < 0) {
		dev_err(ctx->dev, "Boot dsp core failed ret: %d", ret);
		return ret;
	}

	/*enable Interrupt */
	cavs_sst_ipc_int_enable(ctx);
	cavs_sst_ipc_op_int_enable(ctx);

	/*check ROM Status */
	for (i = SKL_ROM_INIT_DONE_TIMEOUT; i > 0; --i) {
		if (check_fw_status(ctx, FW_ROM_INIT_DONE)) {
			dev_dbg(ctx->dev, "ROM loaded, we can continue with FW loading\n");
			break;
		}
		mdelay(1);
	}
	if (!i) {
		reg = sst_readl_alt(ctx, SKL_HDA_ADSP_REG_FW_STATUS);
		dev_err(ctx->dev, "Timeout waiting for ROM init done, reg:0x%x\n", reg);
		ret = -EIO;
		goto sst_load_base_firmware_failed;
	}

	ret = sst_skl_transfer_firmware(ctx);
	if (ret < 0) {
		dev_err(ctx->dev, "Transfer firmware failed: %d\n", ret);
		goto sst_load_base_firmware_failed;
	} else {
		dev_dbg(ctx->dev, "Download firmware successful\n");

		ret = wait_event_timeout(ctx->ipc->boot_wait, ctx->ipc->boot_complete,
						msecs_to_jiffies(IPC_BOOT_MSECS));
		if (ret == 0) {
			dev_err(ctx->dev, "DSP boot failed, FW Ready timed-out\n");
			ret = -EIO;
			goto sst_load_base_firmware_failed;
		}
		sst_dsp_set_state_locked(ctx, SST_DSP_RUNNING);
	}
	return 0;

sst_load_base_firmware_failed:
	sst_disable_dsp_core(ctx);
	return ret;
}

static uint sst_skl_get_errorcode(struct sst_dsp_ctx *ctx)
{
	 return sst_readl_alt(ctx, SKL_HDA_ADSP_REG_ERRORCODE);
}

static bool sst_skl_is_cldma_wa(struct sst_dsp_ctx *ctx)
{
	unsigned int val;

	val = sst_readl_alt(ctx, SKL_HDA_ADSP_REG_ROM_INFO);
	return SKL_HDA_ADSP_CDMA_WA(val) ? true : false;
}
