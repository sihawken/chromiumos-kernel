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

#include <linux/fs.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/pm.h>
#include <linux/pm_runtime.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/of.h>
#include <linux/of_platform.h>

#include <asm/dma-iommu.h>

#include "rk3288_vpu_common.h"

#define DUMP_FILE "/usr/local/vpu.dump"

int rk3288_vpu_write(const char *file, void *buf, size_t size)
{
	const char __user *p = (__force const char __user *)buf;
	struct file *filp = filp_open(file ? file : DUMP_FILE,
			O_CREAT | O_RDWR | O_APPEND, 0644);
	mm_segment_t fs;
	int ret;

	if (IS_ERR(filp)) {
		printk("open(%s) failed\n", file ? file : DUMP_FILE);
		return -ENODEV;
	}

	fs = get_fs();
	set_fs(KERNEL_DS);

	filp->f_pos = 0;
	ret = filp->f_op->write(filp, p, size, &filp->f_pos);

	filp_close(filp, NULL);
	set_fs(fs);

	return ret;
}

/* Encoder registers. */
#define VEPU_REG_INTERRUPT			0x004
#define     VEPU_REG_INTERRUPT_DIS_BIT		BIT(1)
#define     VEPU_REG_INTERRUPT_BIT		BIT(0)
#define VEPU_REG_AXI_CTRL			0x008
#define     VEPU_REG_AXI_CTRL_OUTPUT_SWAP16	BIT(15)
#define     VEPU_REG_AXI_CTRL_INPUT_SWAP16	BIT(14)
#define     VEPU_REG_AXI_CTRL_BURST_LEN(x)	((x) << 8)
#define     VEPU_REG_AXI_CTRL_GATE_BIT		BIT(4)
#define     VEPU_REG_AXI_CTRL_OUTPUT_SWAP32	BIT(3)
#define     VEPU_REG_AXI_CTRL_INPUT_SWAP32	BIT(2)
#define     VEPU_REG_AXI_CTRL_OUTPUT_SWAP8	BIT(1)
#define     VEPU_REG_AXI_CTRL_INPUT_SWAP8	BIT(0)
#define VEPU_REG_ADDR_OUTPUT_STREAM		0x014
#define VEPU_REG_ADDR_OUTPUT_CTRL		0x018
#define VEPU_REG_ADDR_REF_LUMA			0x01c
#define VEPU_REG_ADDR_REF_CHROMA		0x020
#define VEPU_REG_ADDR_REC_LUMA			0x024
#define VEPU_REG_ADDR_REC_CHROMA		0x028
#define VEPU_REG_ADDR_IN_LUMA			0x02c
#define VEPU_REG_ADDR_IN_CB			0x030
#define VEPU_REG_ADDR_IN_CR			0x034
#define VEPU_REG_ENC_CTRL			0x038
#define     VEPU_REG_ENC_CTRL_NAL_MODE_BIT	BIT(29)
#define     VEPU_REG_ENC_CTRL_WIDTH(w)		((w) << 19)
#define     VEPU_REG_ENC_CTRL_HEIGHT(h)		((h) << 10)
#define     VEPU_REG_ENC_CTRL_KEYFRAME_BIT	BIT(3)
#define     VEPU_REG_ENC_CTRL_ENC_MODE_VP8	(0x1 << 1)
#define     VEPU_REG_ENC_CTRL_EN_BIT		BIT(0)
#define VEPU_REG_IN_IMG_CTRL			0x03c
#define     VEPU_REG_IN_IMG_CTRL_ROW_LEN(x)	((x) << 12)
#define     VEPU_REG_IN_IMG_CTRL_OVRFLR_D4(x)	((x) << 10)
#define     VEPU_REG_IN_IMG_CTRL_OVRFLB_D4(x)	((x) << 6)
#define     VEPU_REG_IN_IMG_CTRL_FMT(x)		((x) << 2)
#define VEPU_REG_ENC_CTRL0			0x040
#define VEPU_REG_ENC_CTRL1			0x044
#define VEPU_REG_ENC_CTRL2			0x048
#define VEPU_REG_ENC_CTRL3			0x04c
#define VEPU_REG_ENC_CTRL5			0x050
#define VEPU_REG_ENC_CTRL4			0x054
#define VEPU_REG_STR_HDR_REM_MSB		0x058
#define VEPU_REG_STR_HDR_REM_LSB		0x05c
#define VEPU_REG_STR_BUF_LIMIT			0x060
#define VEPU_REG_MAD_CTRL			0x064
#define VEPU_REG_ADDR_VP8_PROB_CNT		0x068
#define VEPU_REG_QP_VAL				0x06c
#define VEPU_REG_VP8_QP_VAL(i)			(0x06c + ((i) * 0x4))
#define VEPU_REG_CHECKPOINT(i)			(0x070 + ((i) * 0x4))
#define VEPU_REG_CHKPT_WORD_ERR(i)		(0x084 + ((i) * 0x4))
#define VEPU_REG_VP8_BOOL_ENC			0x08c
#define VEPU_REG_CHKPT_DELTA_QP			0x090
#define VEPU_REG_VP8_CTRL0			0x090
#define VEPU_REG_RLC_CTRL			0x094
#define     VEPU_REG_RLC_CTRL_STR_OFFS_SHIFT	23
#define     VEPU_REG_RLC_CTRL_STR_OFFS_MASK	(0x3f << 23)
#define VEPU_REG_MB_CTRL			0x098
#define VEPU_REG_ADDR_CABAC_TBL			0x0cc
#define VEPU_REG_ADDR_MV_OUT			0x0d0
#define VEPU_REG_RGB_YUV_COEFF(i)		(0x0d4 + ((i) * 0x4))
#define VEPU_REG_RGB_MASK_MSB			0x0dc
#define VEPU_REG_INTRA_AREA_CTRL		0x0e0
#define VEPU_REG_CIR_INTRA_CTRL			0x0e4
#define VEPU_REG_INTRA_SLICE_BITMAP(i)		(0x0e8 + ((i) * 0x4))
#define VEPU_REG_ADDR_VP8_DCT_PART(i)		(0x0e8 + ((i) * 0x4))
#define VEPU_REG_FIRST_ROI_AREA			0x0f0
#define VEPU_REG_SECOND_ROI_AREA		0x0f4
#define VEPU_REG_MVC_CTRL			0x0f8
#define VEPU_REG_VP8_INTRA_PENALTY(i)		(0x100 + ((i) * 0x4))
#define VEPU_REG_ADDR_VP8_SEG_MAP		0x11c
#define VEPU_REG_VP8_SEG_QP(i)			(0x120 + ((i) * 0x4))
#define VEPU_REG_DMV_4P_1P_PENALTY(i)		(0x180 + ((i) * 0x4))
#define VEPU_REG_DMV_QPEL_PENALTY(i)		(0x200 + ((i) * 0x4))
#define VEPU_REG_VP8_CTRL1			0x280
#define VEPU_REG_VP8_BIT_COST_GOLDEN		0x284
#define VEPU_REG_VP8_LOOP_FLT_DELTA(i)		(0x288 + ((i) * 0x4))

/* Decoder registers. */
#define VDPU_REG_DEC_INTERRUPT			0x004
#define     VDPU_REG_DEC_INTERRUPT_BIT		BIT(8)
#define     VDPU_REG_DEC_INTERRUPT_DIS_BIT	BIT(4)
#define     VDPU_REG_DEC_INTERRUPT_DEC_EN_BIT	BIT(0)
#define VDPU_REG_AXI_CTRL			0x008
#define     VDPU_REG_AXI_CTRL_GATE_BIT		BIT(10)

/* FIXME: Remove register-level abstraction and use writel() directly. */
#define VPU_REG_EN_DEC				1
#define VPU_REG_DEC_GATE			2

/* Various parameters specific to VP8 encoder. */
#define VP8_CABAC_CTX_OFFSET			192
#define VP8_CABAC_CTX_SIZE			((55 + 96) << 3)

#define CTRL_BUF_SIZE				1024

#define VP8_KEY_FRAME_HDR_SIZE			10
#define VP8_INTER_FRAME_HDR_SIZE		3

#define VP8_FRAME_TAG_KEY_FRAME_BIT		BIT(0)
#define VP8_FRAME_TAG_LENGTH_SHIFT		5
#define VP8_FRAME_TAG_LENGTH_MASK		(0x7ffff << 5)

/**
 * struct rk3288_vpu_variant - information about VPU hardware variant
 *
 * @hw_id:		Top 16 bits (product ID) of hardware ID register.
 * @enc_offset:		Offset from VPU base to encoder registers.
 * @enc_reg_num:	Number of registers of encoder block.
 * @dec_offset:		Offset from VPU base to decoder registers.
 * @dec_reg_num:	Number of registers of decoder block.
 */
struct rk3288_vpu_variant {
	u16 hw_id;
	unsigned enc_offset;
	unsigned enc_reg_num;
	unsigned dec_offset;
	unsigned dec_reg_num;
};

/* Supported VPU variants. */
static const struct rk3288_vpu_variant rk3288_vpu_variants[] = {
	{
		.hw_id = 0x4831,
		.enc_offset = 0x0,
		.enc_reg_num = 164,
		.dec_offset = 0x400,
		.dec_reg_num = 60 + 41,
	},
};

/**
 * struct rk3288_vpu_codec_ops - codec mode specific operations
 *
 * @init:	Prepare for streaming. Called from VB2 .start_streaming()
 *		when streaming from both queues is being enabled.
 * @exit:	Clean-up after streaming. Called from VB2 .stop_streaming()
 *		when streaming from first of both enabled queues is being
 *		disabled.
 * @run:	Start single {en,de)coding run. Called from non-atomic context
 *		to indicate that a pair of buffers is ready and the hardware
 *		should be programmed and started.
 * @done:	Read back processing results and additional data from hardware.
 * @reset:	Reset the hardware in case of a timeout.
 */
struct rk3288_vpu_codec_ops {
	int (*init)(struct rk3288_vpu_ctx *);
	void (*exit)(struct rk3288_vpu_ctx *);

	void (*run)(struct rk3288_vpu_ctx *);
	void (*done)(struct rk3288_vpu_ctx *, int);
	void (*reset)(struct rk3288_vpu_ctx *);
};

/*
 * Hardware control routines.
 */

static int rk3288_vpu_identify(struct rk3288_vpu_dev *vpu)
{
	u32 hw_id;
	int i;

	hw_id = readl(vpu->base) >> 16;

	dev_info(vpu->dev, "Read hardware ID: %x\n", hw_id);

	for (i = 0; i < ARRAY_SIZE(rk3288_vpu_variants); ++i) {
		if (hw_id == rk3288_vpu_variants[i].hw_id) {
			vpu->variant = &rk3288_vpu_variants[i];
			return 0;
		}
	}

	return -ENOENT;
}

static void rk3288_vpu_power_on(struct rk3288_vpu_dev *vpu)
{
	vpu_debug(5, "power on\n");

	/* TODO: Clock gating. */

	pm_runtime_get_sync(vpu->dev);

	vpu_debug(5, "done\n");
}

static void rk3288_vpu_power_off(struct rk3288_vpu_dev *vpu)
{
	vpu_debug(5, "power off\n");

	pm_runtime_mark_last_busy(vpu->dev);
	pm_runtime_put_autosuspend(vpu->dev);

	/* TODO: Clock gating. */

	vpu_debug(5, "done\n");
}

/*
 * Interrupt handlers.
 */

static irqreturn_t vepu_irq(int irq, void *dev_id)
{
	struct rk3288_vpu_dev *vpu = dev_id;
	struct rk3288_vpu_ctx *ctx = vpu->current_ctx;
	u32 status = readl(vpu->enc_base + VEPU_REG_INTERRUPT);

	writel(0, vpu->enc_base + VEPU_REG_INTERRUPT);

	if (status & VEPU_REG_INTERRUPT_BIT) {
		writel(0, vpu->enc_base + VEPU_REG_AXI_CTRL);
		rk3288_vpu_power_off(vpu);
		cancel_delayed_work(&vpu->watchdog_work);
		ctx->hw.codec_ops->done(ctx, 0);
	}

	return IRQ_HANDLED;
}

static irqreturn_t vdpu_irq(int irq, void *dev_id)
{
	struct rk3288_vpu_dev *vpu = dev_id;
	struct rk3288_vpu_ctx *ctx = vpu->current_ctx;
	u32 i;
	u32 status = readl(vpu->dec_base + VDPU_REG_DEC_INTERRUPT);

	writel(0, vpu->dec_base + VDPU_REG_DEC_INTERRUPT);

	vpu_debug(1, "vdpu_irq status: %08x\n", status);

	/* dump decode regs */
	vpu_debug(3, "vdpu_irq, these regs will be return from hw:\n");
	for (i = 0; i < vpu->variant->dec_reg_num; i++) {
		vpu_debug(3, "MARK: get reg[%03d]: %08x\n",
			i, readl(vpu->dec_base + i * 4));
	}
	vpu_debug(3, "\n");

	if (status & VDPU_REG_DEC_INTERRUPT_BIT) {
		rk3288_vpu_power_off(vpu);
		cancel_delayed_work(&vpu->watchdog_work);
		ctx->hw.codec_ops->done(ctx, 0);
	}

	return IRQ_HANDLED;
}

static void rk3288_vpu_watchdog(struct work_struct *work)
{
	struct rk3288_vpu_dev *vpu = container_of(to_delayed_work(work),
					struct rk3288_vpu_dev, watchdog_work);
	struct rk3288_vpu_ctx *ctx = vpu->current_ctx;
	unsigned long flags;

	spin_lock_irqsave(&vpu->irqlock, flags);

	ctx->hw.codec_ops->reset(ctx);

	spin_unlock_irqrestore(&vpu->irqlock, flags);

	rk3288_vpu_power_off(vpu);
	ctx->hw.codec_ops->done(ctx, -EFAULT);
}

void rk3288_vpu_decode(struct rk3288_vpu_dev *vpu, const u32 *regs)
{
	unsigned p, r;

	rk3288_vpu_power_on(vpu);

	/* dump decode regs */
	vpu_debug(3, "rk3288_vpu_decode, these regs will be set to hw:\n");
	for (p = 0; p < vpu->variant->dec_reg_num; p++) {
		vpu_debug(3, "MARK: set reg[%03d]: %08x\n", p, regs[p]);
	}
	vpu_debug(3, "\n");

	/* sizeof(u32) = 0x4 */
	for (p = vpu->variant->dec_reg_num - 1,
	     r = (vpu->variant->dec_reg_num - 1)*0x4;
	     r > VDPU_REG_AXI_CTRL; --p, r -= 0x4)
		writel_relaxed(regs[p], vpu->dec_base + r);

	wmb();

	schedule_delayed_work(&vpu->watchdog_work, msecs_to_jiffies(2000));

	writel_relaxed(regs[VPU_REG_DEC_GATE] | VDPU_REG_AXI_CTRL_GATE_BIT,
			vpu->dec_base + VDPU_REG_AXI_CTRL);
	writel(regs[VPU_REG_EN_DEC] | VDPU_REG_DEC_INTERRUPT_DEC_EN_BIT,
		vpu->dec_base + VDPU_REG_DEC_INTERRUPT);
}

/*
 * Initialization/clean-up.
 */

#if defined(CONFIG_ROCKCHIP_IOMMU)
static int rk3288_vpu_iommu_init(struct rk3288_vpu_dev *vpu)
{
	int ret;

	vpu->mapping = arm_iommu_create_mapping(&platform_bus_type,
						0x10000000, SZ_1G);
	if (IS_ERR(vpu->mapping)) {
		ret = PTR_ERR(vpu->mapping);
		return ret;
	}

	vpu->dev->dma_parms = devm_kzalloc(vpu->dev,
						sizeof(*vpu->dev->dma_parms),
						GFP_KERNEL);
	dma_set_max_seg_size(vpu->dev, 0xffffffffu);

	ret = arm_iommu_attach_device(vpu->dev, vpu->mapping);
	if (ret)
		goto err_release_mapping;

	return 0;

err_release_mapping:
	arm_iommu_release_mapping(vpu->mapping);

	return ret;
}

static void rk3288_vpu_iommu_cleanup(struct rk3288_vpu_dev *vpu)
{
	arm_iommu_detach_device(vpu->dev);
	arm_iommu_release_mapping(vpu->mapping);
}
#else
static inline int rk3288_vpu_iommu_init(struct rk3288_vpu_dev *vpu)
{
	return 0;
}

static inline void rk3288_vpu_iommu_cleanup(struct rk3288_vpu_dev *vpu) { }
#endif

int rk3288_vpu_hw_probe(struct rk3288_vpu_dev *vpu)
{
	struct resource *res;
	int irq_enc, irq_dec;
	int ret;

	pr_info("probe device %s\n", dev_name(vpu->dev));

	INIT_DELAYED_WORK(&vpu->watchdog_work, rk3288_vpu_watchdog);

	vpu->aclk_vcodec = devm_clk_get(vpu->dev, "aclk_vcodec");
	if (IS_ERR(vpu->aclk_vcodec)) {
		dev_err(vpu->dev, "failed to get aclk_vcodec\n");
		return PTR_ERR(vpu->aclk_vcodec);
	}

	vpu->hclk_vcodec = devm_clk_get(vpu->dev, "hclk_vcodec");
	if (IS_ERR(vpu->hclk_vcodec)) {
		dev_err(vpu->dev, "failed to get hclk_vcodec\n");
		return PTR_ERR(vpu->hclk_vcodec);
	}

	res = platform_get_resource(vpu->pdev, IORESOURCE_MEM, 0);
	vpu->base = devm_ioremap_resource(vpu->dev, res);
	if (IS_ERR(vpu->base))
		return PTR_ERR(vpu->base);

	clk_prepare_enable(vpu->aclk_vcodec);
	clk_prepare_enable(vpu->hclk_vcodec);

	pm_runtime_set_autosuspend_delay(vpu->dev, 100);
	pm_runtime_use_autosuspend(vpu->dev);
	pm_runtime_enable(vpu->dev);

	rk3288_vpu_power_on(vpu);

	ret = rk3288_vpu_identify(vpu);
	if (ret < 0) {
		dev_err(vpu->dev, "failed to identify hardware variant\n");
		goto err_power;
	}

	vpu->enc_base = vpu->base + vpu->variant->enc_offset;
	vpu->dec_base = vpu->base + vpu->variant->dec_offset;

	ret = dma_set_coherent_mask(vpu->dev, DMA_BIT_MASK(32));
	if (ret) {
		dev_err(vpu->dev, "could not set DMA coherent mask\n");
		goto err_power;
	}

	ret = rk3288_vpu_iommu_init(vpu);
	if (ret)
		goto err_power;

	irq_enc = platform_get_irq_byname(vpu->pdev, "vepu");
	if (irq_enc <= 0) {
		dev_err(vpu->dev, "could not get vepu IRQ\n");
		ret = -ENXIO;
		goto err_iommu;
	}

	ret = devm_request_threaded_irq(vpu->dev, irq_enc, NULL, vepu_irq,
					IRQF_ONESHOT, dev_name(vpu->dev), vpu);
	if (ret) {
		dev_err(vpu->dev, "could not request vepu IRQ\n");
		goto err_iommu;
	}

	irq_dec = platform_get_irq_byname(vpu->pdev, "vdpu");
	if (irq_dec <= 0) {
		dev_err(vpu->dev, "could not get vdpu IRQ\n");
		ret = -ENXIO;
		goto err_iommu;
	}

	ret = devm_request_threaded_irq(vpu->dev, irq_dec, NULL, vdpu_irq,
					IRQF_ONESHOT, dev_name(vpu->dev), vpu);
	if (ret) {
		dev_err(vpu->dev, "could not request vdpu IRQ\n");
		goto err_iommu;
	}

	rk3288_vpu_power_off(vpu);

	return 0;

err_iommu:
	rk3288_vpu_iommu_cleanup(vpu);
err_power:
	rk3288_vpu_power_off(vpu);
	pm_runtime_disable(vpu->dev);
	clk_disable_unprepare(vpu->hclk_vcodec);
	clk_disable_unprepare(vpu->aclk_vcodec);

	return ret;
}

void rk3288_vpu_hw_remove(struct rk3288_vpu_dev *vpu)
{
	rk3288_vpu_iommu_cleanup(vpu);

	pm_runtime_disable(vpu->dev);

	clk_disable_unprepare(vpu->hclk_vcodec);
	clk_disable_unprepare(vpu->aclk_vcodec);
}

/*
 * The hardware takes care only of ext hdr and dct partition. The software
 * must take care of frame header.
 *
 * Buffer layout as received from hardware:
 *   |<--gap-->|<--ext hdr-->|<-gap->|<---dct part---
 *   |<-------dct part offset------->|
 *
 * Required buffer layout:
 *   |<--hdr-->|<--ext hdr-->|<---dct part---
 */
void rk3288_vpu_assemble_bitstream(struct rk3288_vpu_ctx *ctx,
				  struct rk3288_vpu_buf *dst_buf)
{
	size_t ext_hdr_size = dst_buf->vp8e.ext_hdr_size;
	size_t dct_size = dst_buf->vp8e.dct_size;
	size_t hdr_size = dst_buf->vp8e.hdr_size;
	size_t dst_size;
	size_t tag_size;
	void *dst;
	u32 *tag;

	dst_size = vb2_plane_size(dst_buf->b, 0);
	dst = vb2_plane_vaddr(dst_buf->b, 0);
	tag = dst; /* To access frame tag words. */

	if (WARN_ON(hdr_size + ext_hdr_size + dct_size > dst_size))
		return;
	if (WARN_ON(dst_buf->vp8e.dct_offset + dct_size > dst_size))
		return;

	vpu_debug(6, "%s: hdr_size = %u, ext_hdr_size = %u, dct_size = %u\n",
			__func__, hdr_size, ext_hdr_size, dct_size);

	memmove(dst + hdr_size + ext_hdr_size,
		dst + dst_buf->vp8e.dct_offset, dct_size);
	memcpy(dst, dst_buf->vp8e.header, hdr_size);

	/* Patch frame tag at first 32-bit word of the frame. */
	if (dst_buf->flags & VPU_BUF_FLAG_KEYFRAME) {
		tag_size = VP8_KEY_FRAME_HDR_SIZE;
		tag[0] &= ~VP8_FRAME_TAG_KEY_FRAME_BIT;
	} else {
		tag_size = VP8_INTER_FRAME_HDR_SIZE;
		tag[0] |= VP8_FRAME_TAG_KEY_FRAME_BIT;
	}

	tag[0] &= ~VP8_FRAME_TAG_LENGTH_MASK;
	tag[0] |= (hdr_size + ext_hdr_size - tag_size)
						<< VP8_FRAME_TAG_LENGTH_SHIFT;

	vb2_set_plane_payload(dst_buf->b, 0,
				hdr_size + ext_hdr_size + dct_size);
}

static inline unsigned int size_rounded_to_mb(unsigned int w, unsigned int h)
{
	return round_up(w, MB_DIM) * round_up(h, MB_DIM);
}



static int rk3288_vpu_vp8e_init(struct rk3288_vpu_ctx *ctx)
{
	struct rk3288_vpu_dev *vpu = ctx->dev;
	size_t height = ctx->src_fmt.height;
	size_t width = ctx->src_fmt.width;
	size_t ref_buf_size;
	size_t mv_size;
	int ret;

	ctx->hw.vp8e.ctrl_buf = dma_alloc_coherent(vpu->dev, CTRL_BUF_SIZE,
					&ctx->hw.vp8e.ctrl_buf_dma, GFP_KERNEL);
	if (!ctx->hw.vp8e.ctrl_buf) {
		vpu_err("failed to allocate ctrl buffer\n");
		return -ENOMEM;
	}

	mv_size = DIV_ROUND_UP(width, 16) * DIV_ROUND_UP(height, 16) / 4;
	ctx->hw.vp8e.mv_buf = dma_alloc_coherent(vpu->dev, mv_size,
					&ctx->hw.vp8e.mv_buf_dma, GFP_KERNEL);
	if (!ctx->hw.vp8e.mv_buf) {
		vpu_err("failed to allocate MV buffer\n");
		ret = -ENOMEM;
		goto err_ctrl_buf;
	}

	ref_buf_size = size_rounded_to_mb(width, height) * 3 / 2;
	ctx->hw.vp8e.ext_buf = dma_alloc_coherent(vpu->dev, 2 * ref_buf_size,
					&ctx->hw.vp8e.ext_buf_dma, GFP_KERNEL);
	if (!ctx->hw.vp8e.ext_buf) {
		vpu_err("failed to allocate ext buffer\n");
		ret = -ENOMEM;
		goto err_mv_buf;
	}

	return 0;

err_mv_buf:
	dma_free_coherent(vpu->dev, mv_size, ctx->hw.vp8e.mv_buf,
				ctx->hw.vp8e.mv_buf_dma);
err_ctrl_buf:
	dma_free_coherent(vpu->dev, CTRL_BUF_SIZE, ctx->hw.vp8e.ctrl_buf,
				ctx->hw.vp8e.ctrl_buf_dma);

	return ret;
}

static void rk3288_vpu_vp8e_exit(struct rk3288_vpu_ctx *ctx)
{
	struct rk3288_vpu_dev *vpu = ctx->dev;
	size_t height = ctx->src_fmt.height;
	size_t width = ctx->src_fmt.width;
	size_t ref_buf_size;
	size_t mv_size;

	dma_free_coherent(vpu->dev, CTRL_BUF_SIZE, ctx->hw.vp8e.ctrl_buf,
				ctx->hw.vp8e.ctrl_buf_dma);

	mv_size = DIV_ROUND_UP(width, 16) * DIV_ROUND_UP(height, 16) / 4;
	dma_free_coherent(vpu->dev, mv_size, ctx->hw.vp8e.mv_buf,
				ctx->hw.vp8e.mv_buf_dma);

	ref_buf_size = size_rounded_to_mb(width, height) * 3 / 2;
	dma_free_coherent(vpu->dev, 2 * ref_buf_size, ctx->hw.vp8e.ext_buf,
				ctx->hw.vp8e.ext_buf_dma);
}

static inline u32 enc_in_img_ctrl(struct v4l2_pix_format_mplane *pix_fmt,
				  struct rk3288_vpu_fmt *fmt)
{
	unsigned bytes_per_line, overfill_r, overfill_t;

	bytes_per_line = pix_fmt->plane_fmt[0].bytesperline;
	overfill_r = (pix_fmt->width % MB_DIM) / 4;
	overfill_t = (pix_fmt->height % MB_DIM) / 4;

	return VEPU_REG_IN_IMG_CTRL_ROW_LEN(bytes_per_line)
			| VEPU_REG_IN_IMG_CTRL_OVRFLR_D4(overfill_r)
			| VEPU_REG_IN_IMG_CTRL_OVRFLB_D4(overfill_t)
			| VEPU_REG_IN_IMG_CTRL_FMT(fmt->hw_fmt);
}

static void rk3288_vpu_vp8e_set_buffers(struct rk3288_vpu_dev *vpu,
					struct rk3288_vpu_ctx *ctx)
{
	const struct rk3288_vp8e_reg_params *params = ctx->run.vp8e.reg_params;
	dma_addr_t ref_buf_dma, rec_buf_dma;
	dma_addr_t stream_dma;
	size_t rounded_size;
	dma_addr_t dst_dma;
	u32 start_offset;
	size_t dst_size;

	rounded_size = size_rounded_to_mb(ctx->src_fmt.width,
						ctx->src_fmt.height);

	ref_buf_dma = rec_buf_dma = ctx->hw.vp8e.ext_buf_dma;
	if (ctx->hw.vp8e.ref_rec_ptr)
		ref_buf_dma += rounded_size * 3 / 2;
	else
		rec_buf_dma += rounded_size * 3 / 2;
	ctx->hw.vp8e.ref_rec_ptr ^= 1;

	dst_dma = vb2_dma_contig_plane_dma_addr(ctx->run.dst->b, 0);
	dst_size = vb2_plane_size(ctx->run.dst->b, 0);

	/*
	 * stream addr-->|
	 * align 64bits->|<-start offset->|
	 * |<---------header size-------->|<---dst buf---
	 */
	start_offset = (params->rlc_ctrl & VEPU_REG_RLC_CTRL_STR_OFFS_MASK)
					>> VEPU_REG_RLC_CTRL_STR_OFFS_SHIFT;
	stream_dma = dst_dma + params->hdr_len;

	/**
	 * Userspace will pass 8 bytes aligned size(round_down) to us,
	 * so we need to plus start offset to get real header size.
	 *
	 * |<-aligned size->|<-start offset->|
	 * |<----------header size---------->|
	 */
	ctx->run.dst->vp8e.hdr_size = params->hdr_len + (start_offset >> 3);

	if (params->enc_ctrl & VEPU_REG_ENC_CTRL_KEYFRAME_BIT)
		ctx->run.dst->flags |= VPU_BUF_FLAG_KEYFRAME;
	else
		ctx->run.dst->flags &= ~VPU_BUF_FLAG_KEYFRAME;

	/*
	 * We assume here that 1/10 of the buffer is enough for headers.
	 * DCT partition will be placed in remaining 9/10 of the buffer.
	 */
	ctx->run.dst->vp8e.dct_offset = round_up(dst_size / 10, 8);

	/* Destination buffer. */
	writel_relaxed(stream_dma, vpu->enc_base + VEPU_REG_ADDR_OUTPUT_STREAM);
	writel_relaxed(dst_dma + ctx->run.dst->vp8e.dct_offset,
			vpu->enc_base + VEPU_REG_ADDR_VP8_DCT_PART(0));
	writel_relaxed(dst_size - ctx->run.dst->vp8e.dct_offset,
			vpu->enc_base + VEPU_REG_STR_BUF_LIMIT);

	/* Auxilliary buffers. */
	writel_relaxed(ctx->hw.vp8e.ctrl_buf_dma,
			vpu->enc_base + VEPU_REG_ADDR_OUTPUT_CTRL);
	writel_relaxed(ctx->hw.vp8e.mv_buf_dma,
			vpu->enc_base + VEPU_REG_ADDR_MV_OUT);
	writel_relaxed(ctx->run.priv_dst_buf,
			vpu->enc_base + VEPU_REG_ADDR_VP8_PROB_CNT);
	writel_relaxed(ctx->run.priv_src_buf + VP8_CABAC_CTX_OFFSET,
			vpu->enc_base + VEPU_REG_ADDR_CABAC_TBL);
	writel_relaxed(ctx->run.priv_src_buf
			+ VP8_CABAC_CTX_OFFSET + VP8_CABAC_CTX_SIZE,
			vpu->enc_base + VEPU_REG_ADDR_VP8_SEG_MAP);

	/* Reference buffers. */
	writel_relaxed(ref_buf_dma,
			vpu->enc_base + VEPU_REG_ADDR_REF_LUMA);
	writel_relaxed(ref_buf_dma + rounded_size,
			vpu->enc_base + VEPU_REG_ADDR_REF_CHROMA);

	/* Reconstruction buffers. */
	writel_relaxed(rec_buf_dma,
			vpu->enc_base + VEPU_REG_ADDR_REC_LUMA);
	writel_relaxed(rec_buf_dma + rounded_size,
			vpu->enc_base + VEPU_REG_ADDR_REC_CHROMA);

	/* Source buffer. */
	writel_relaxed(vb2_dma_contig_plane_dma_addr(ctx->run.src->b, PLANE_Y),
			vpu->enc_base + VEPU_REG_ADDR_IN_LUMA);
	writel_relaxed(vb2_dma_contig_plane_dma_addr(ctx->run.src->b, PLANE_CB),
			vpu->enc_base + VEPU_REG_ADDR_IN_CB);
	writel_relaxed(vb2_dma_contig_plane_dma_addr(ctx->run.src->b, PLANE_CR),
			vpu->enc_base + VEPU_REG_ADDR_IN_CR);

	/* Source parameters. */
	writel_relaxed(enc_in_img_ctrl(&ctx->src_fmt, ctx->vpu_src_fmt),
			vpu->enc_base + VEPU_REG_IN_IMG_CTRL);
}

static void rk3288_vpu_vp8e_set_params(struct rk3288_vpu_dev *vpu,
				       struct rk3288_vpu_ctx *ctx)
{
	const struct rk3288_vp8e_reg_params *params = ctx->run.vp8e.reg_params;
	int i;

	writel_relaxed(params->enc_ctrl0, vpu->enc_base + VEPU_REG_ENC_CTRL0);
	writel_relaxed(params->enc_ctrl1, vpu->enc_base + VEPU_REG_ENC_CTRL1);
	writel_relaxed(params->enc_ctrl2, vpu->enc_base + VEPU_REG_ENC_CTRL2);
	writel_relaxed(params->enc_ctrl3, vpu->enc_base + VEPU_REG_ENC_CTRL3);
	writel_relaxed(params->enc_ctrl5, vpu->enc_base + VEPU_REG_ENC_CTRL5);
	writel_relaxed(params->enc_ctrl4, vpu->enc_base + VEPU_REG_ENC_CTRL4);
	writel_relaxed(params->str_hdr_rem_msb,
			vpu->enc_base + VEPU_REG_STR_HDR_REM_MSB);
	writel_relaxed(params->str_hdr_rem_lsb,
			vpu->enc_base + VEPU_REG_STR_HDR_REM_LSB);
	writel_relaxed(params->mad_ctrl, vpu->enc_base + VEPU_REG_MAD_CTRL);

	for (i = 0; i < ARRAY_SIZE(params->qp_val); ++i)
		writel_relaxed(params->qp_val[i],
				vpu->enc_base + VEPU_REG_VP8_QP_VAL(i));

	writel_relaxed(params->bool_enc, vpu->enc_base + VEPU_REG_VP8_BOOL_ENC);
	writel_relaxed(params->vp8_ctrl0, vpu->enc_base + VEPU_REG_VP8_CTRL0);
	writel_relaxed(params->rlc_ctrl, vpu->enc_base + VEPU_REG_RLC_CTRL);
	writel_relaxed(params->mb_ctrl, vpu->enc_base + VEPU_REG_MB_CTRL);

	for (i = 0; i < ARRAY_SIZE(params->rgb_yuv_coeff); ++i)
		writel_relaxed(params->rgb_yuv_coeff[i],
				vpu->enc_base + VEPU_REG_RGB_YUV_COEFF(i));

	writel_relaxed(params->rgb_mask_msb,
			vpu->enc_base + VEPU_REG_RGB_MASK_MSB);
	writel_relaxed(params->intra_area_ctrl,
			vpu->enc_base + VEPU_REG_INTRA_AREA_CTRL);
	writel_relaxed(params->cir_intra_ctrl,
			vpu->enc_base + VEPU_REG_CIR_INTRA_CTRL);
	writel_relaxed(params->first_roi_area,
			vpu->enc_base + VEPU_REG_FIRST_ROI_AREA);
	writel_relaxed(params->second_roi_area,
			vpu->enc_base + VEPU_REG_SECOND_ROI_AREA);
	writel_relaxed(params->mvc_ctrl,
			vpu->enc_base + VEPU_REG_MVC_CTRL);

	for (i = 0; i < ARRAY_SIZE(params->intra_penalty); ++i)
		writel_relaxed(params->intra_penalty[i],
				vpu->enc_base + VEPU_REG_VP8_INTRA_PENALTY(i));

	for (i = 0; i < ARRAY_SIZE(params->seg_qp); ++i)
		writel_relaxed(params->seg_qp[i],
				vpu->enc_base + VEPU_REG_VP8_SEG_QP(i));

	for (i = 0; i < ARRAY_SIZE(params->dmv_4p_1p_penalty); ++i)
		writel_relaxed(params->dmv_4p_1p_penalty[i],
				vpu->enc_base + VEPU_REG_DMV_4P_1P_PENALTY(i));

	for (i = 0; i < ARRAY_SIZE(params->dmv_qpel_penalty); ++i)
		writel_relaxed(params->dmv_qpel_penalty[i],
				vpu->enc_base + VEPU_REG_DMV_QPEL_PENALTY(i));

	writel_relaxed(params->vp8_ctrl1, vpu->enc_base + VEPU_REG_VP8_CTRL1);
	writel_relaxed(params->bit_cost_golden,
			vpu->enc_base + VEPU_REG_VP8_BIT_COST_GOLDEN);

	for (i = 0; i < ARRAY_SIZE(params->loop_flt_delta); ++i)
		writel_relaxed(params->loop_flt_delta[i],
				vpu->enc_base + VEPU_REG_VP8_LOOP_FLT_DELTA(i));
}

static void rk3288_vpu_vp8e_run(struct rk3288_vpu_ctx *ctx)
{
	struct rk3288_vpu_dev *vpu = ctx->dev;
	u32 reg;

	/* The hardware expects the control buffer to be zeroed. */
	memset(ctx->hw.vp8e.ctrl_buf, 0, CTRL_BUF_SIZE);

	/*
	 * Program the hardware.
	 */
	rk3288_vpu_power_on(vpu);

	writel_relaxed(VEPU_REG_ENC_CTRL_ENC_MODE_VP8,
			vpu->enc_base + VEPU_REG_ENC_CTRL);

	rk3288_vpu_vp8e_set_params(vpu, ctx);
	rk3288_vpu_vp8e_set_buffers(vpu, ctx);

	/* Make sure that all registers are written at this point. */
	wmb();

	/* Set the watchdog. */
	schedule_delayed_work(&vpu->watchdog_work, msecs_to_jiffies(2000));

	/* Start the hardware. */
	reg = VEPU_REG_AXI_CTRL_OUTPUT_SWAP16
		| VEPU_REG_AXI_CTRL_INPUT_SWAP16
		| VEPU_REG_AXI_CTRL_BURST_LEN(16)
		| VEPU_REG_AXI_CTRL_GATE_BIT
		| VEPU_REG_AXI_CTRL_OUTPUT_SWAP32
		| VEPU_REG_AXI_CTRL_INPUT_SWAP32
		| VEPU_REG_AXI_CTRL_OUTPUT_SWAP8
		| VEPU_REG_AXI_CTRL_INPUT_SWAP8;
	writel(reg, vpu->enc_base + VEPU_REG_AXI_CTRL);

	writel(0, vpu->enc_base + VEPU_REG_INTERRUPT);

	reg = VEPU_REG_ENC_CTRL_NAL_MODE_BIT
		| VEPU_REG_ENC_CTRL_WIDTH(MB_WIDTH(ctx->src_fmt.width))
		| VEPU_REG_ENC_CTRL_HEIGHT(MB_HEIGHT(ctx->src_fmt.height))
		| VEPU_REG_ENC_CTRL_ENC_MODE_VP8
		| VEPU_REG_ENC_CTRL_EN_BIT;

	if (ctx->run.dst->flags & VPU_BUF_FLAG_KEYFRAME)
		reg |= VEPU_REG_ENC_CTRL_KEYFRAME_BIT;

	writel(reg, vpu->enc_base + VEPU_REG_ENC_CTRL);
}

static void rk3288_vpu_vp8e_done(struct rk3288_vpu_ctx *ctx, int result)
{
	/* Read length information of this run from utility buffer. */
	ctx->run.dst->vp8e.ext_hdr_size = ctx->hw.vp8e.ctrl_buf[0];
	ctx->run.dst->vp8e.dct_size = ctx->hw.vp8e.ctrl_buf[1];

	rk3288_vpu_run_done(ctx, result);
}

static void rk3288_vpu_enc_reset(struct rk3288_vpu_ctx *ctx)
{
	struct rk3288_vpu_dev *vpu = ctx->dev;

	writel(VEPU_REG_INTERRUPT_DIS_BIT,
		vpu->enc_base + VEPU_REG_INTERRUPT);
	writel(0, vpu->enc_base + VEPU_REG_ENC_CTRL);
	writel(0, vpu->enc_base + VEPU_REG_AXI_CTRL);
}

static void rk3288_vpu_dec_reset(struct rk3288_vpu_ctx *ctx)
{
	struct rk3288_vpu_dev *vpu = ctx->dev;

	writel(VDPU_REG_DEC_INTERRUPT_DIS_BIT,
		vpu->enc_base + VDPU_REG_DEC_INTERRUPT);
	writel(0, vpu->enc_base + VDPU_REG_AXI_CTRL);
}

static const struct rk3288_vpu_codec_ops mode_ops[] = {
	[RK_VPU_CODEC_VP8E] = {
		.init = rk3288_vpu_vp8e_init,
		.exit = rk3288_vpu_vp8e_exit,
		.run = rk3288_vpu_vp8e_run,
		.done = rk3288_vpu_vp8e_done,
		.reset = rk3288_vpu_enc_reset,
	},
	[RK_VPU_CODEC_H264D] = {
		.init = rk3288_vpu_h264d_init,
		.exit = rk3288_vpu_h264d_exit,
		.run = rk3288_vpu_h264d_run,
		.done = rk3288_vpu_run_done,
		.reset = rk3288_vpu_dec_reset,
	},
};

void rk3288_vpu_run(struct rk3288_vpu_ctx *ctx)
{
	ctx->dev->current_ctx = ctx;
	ctx->hw.codec_ops->run(ctx);
}

int rk3288_vpu_init(struct rk3288_vpu_ctx *ctx)
{
	enum rk3288_vpu_codec_mode codec_mode;

	if (ctx->vpu_dst_fmt->codec_mode != RK_VPU_CODEC_NONE)
		codec_mode = ctx->vpu_dst_fmt->codec_mode; /* Encoder */
	else
		codec_mode = ctx->vpu_src_fmt->codec_mode; /* Decoder */

	ctx->hw.codec_ops = &mode_ops[codec_mode];

	return ctx->hw.codec_ops->init(ctx);
}

void rk3288_vpu_deinit(struct rk3288_vpu_ctx *ctx)
{
	ctx->hw.codec_ops->exit(ctx);
}
