/*
 * Rockchip driver for ISP
 *
 * Copyright (C) 2016 Fuzhou Rockchip Electronics Co., Ltd.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include "cif_isp10_regs.h"
#include "rkisp_cfg.h"
#include "rkisp_drv.h"

/* TODO regmap */
static inline void rkisp_write(void __iomem *base, int addr, int val)
{
	printk("ZSQ: 0x%p = val: 0x%08x\n", base + addr, val);
	iowrite32(val, base + addr);
}

static inline void rkisp_writeOR(void __iomem *base, int addr, int val)
{
	printk("ZSQ: 0x%p | val: 0x%08x\n", base + addr, val);
	iowrite32(val | ioread32(base + addr), base + addr);
}

static inline int rkisp_read(void __iomem *base, int addr)
{
	return ioread32(base + addr);
}

#if 0
int rkisp_reset()
{
	//TODO read VI_ID
}
#endif

void rkisp_cfg_clk(void __iomem *base)
{
	rkisp_write(base, CIF_CCL, CIF_CCL_CIF_CLK_ENA);
	rkisp_write(base, CIF_ICCL, 0x0000187B); //TODO MIPI
}

/*TODO: mipi_dphy funcs split from cfg_mipi */

int rkisp_cfg_mipi_csi(struct csi_config *config)
{
	int lanes = config->lanes;
	u32 mipi_ctrl;
	u32 shutdown_lanes;
	u32 i;

	//TODO: sanity check input is mipi csi

	rkisp_writeOR(config->base, CIF_ICCL, CIF_ICCL_MIPI_CLK);

	shutdown_lanes = 0x00;
	for (i = 0; i < lanes; i++)
		shutdown_lanes |= (1 << i);

	mipi_ctrl =
		CIF_MIPI_CTRL_NUM_LANES(lanes) |
		CIF_MIPI_CTRL_ERR_SOT_HS_ENA |
		CIF_MIPI_CTRL_ERR_SOT_SYNC_HS_SKIP |
		CIF_MIPI_CTRL_SHUTDOWNLANES(shutdown_lanes) |
		CIF_MIPI_CTRL_ERR_SOT_SYNC_HS_ENA |
		CIF_MIPI_CTRL_ERR_SOT_HS_ENA |
		CIF_MIPI_CTRL_CLOCKLANE_ENA;

	rkisp_write(config->base, CIF_MIPI_CTRL, mipi_ctrl);

	/* Configure Data Type and Virtual Channel */
	rkisp_write(config->base, CIF_MIPI_IMG_DATA_SEL,
		    CIF_MIPI_DATA_SEL_DT(config->data_type) |
		    CIF_MIPI_DATA_SEL_VC(config->vc));

	/* Enable MIPI interrupts */
	rkisp_write(config->base, CIF_MIPI_ICR, ~0);

	/* TODO: why?
	 * Disable CIF_MIPI_ERR_DPHY interrupt here temporary for
	 * isp bus may be dead when switch isp.
	 */
	rkisp_write(config->base, CIF_MIPI_IMSC,
		CIF_MIPI_FRAME_END |
		CIF_MIPI_ERR_CSI |
		CIF_MIPI_ERR_DPHY |
		CIF_MIPI_SYNC_FIFO_OVFLW(3) |
		CIF_MIPI_ADD_DATA_OVFLW);

	return 0;
}

int rkisp_cfg_isp(struct isp_config *isp_conf)
{
	void __iomem *base = isp_conf->base;
	u32 yuv_seq = 0;
	u32 isp_input_sel = 0;
	u32 isp_bayer_pat = 0;
	u32 irq_mask = 0;
	u32 signal = 0;

	rkisp_writeOR(base, CIF_ICCL, CIF_ICCL_ISP_CLK);
	rkisp_write(base, CIF_ISP_DEMOSAIC, 0xc);
	rkisp_write(base, CIF_ISP_CTRL, CIF_ISP_CTRL_ISP_MODE_BAYER_ITU601);

	isp_input_sel = CIF_ISP_ACQ_PROP_IN_SEL_10B_MSB;
	signal = CIF_ISP_ACQ_PROP_NEG_EDGE | CIF_ISP_ACQ_PROP_HSYNC_HIGH |
		 CIF_ISP_ACQ_PROP_VSYNC_HIGH;
	isp_bayer_pat = CIF_ISP_ACQ_PROP_BAYER_PAT_RGGB;

	/* Set up input acquisition properties*/
	rkisp_write(base, CIF_ISP_ACQ_PROP,
		    signal | yuv_seq | CIF_ISP_ACQ_PROP_FIELD_SEL_ALL |
		    isp_input_sel | isp_bayer_pat);
	rkisp_write(base, CIF_ISP_ACQ_NR_FRAMES, 0);

	/* Acquisition Size */
	rkisp_write(base, CIF_ISP_ACQ_H_OFFS, 0);
	rkisp_write(base, CIF_ISP_ACQ_V_OFFS, 0);
	rkisp_write(base, CIF_ISP_ACQ_H_SIZE, 1024);
	rkisp_write(base, CIF_ISP_ACQ_V_SIZE, 768);

	/* Output size */
	rkisp_write(base, CIF_ISP_OUT_V_OFFS, 0);
	rkisp_write(base, CIF_ISP_OUT_H_OFFS, 0);
	rkisp_write(base, CIF_ISP_OUT_H_SIZE, 1024);
	rkisp_write(base, CIF_ISP_OUT_V_SIZE, 768);

	/* interrupt mask */
	irq_mask |= CIF_ISP_FRAME | CIF_ISP_PIC_SIZE_ERROR | CIF_ISP_FRAME_IN |
		    CIF_ISP_V_START;
	rkisp_write(base, CIF_ISP_IMSC, irq_mask);

	// TODO
	//cifisp_configure_isp(&dev->isp_dev, in_pix_fmt, output->quantization);

	return 0;
}

int rkisp_cfg_mi_sp(struct mi_config *mi_conf)
{
	u32 mi_ctrl;
	void __iomem *base = mi_conf->base;

	//TODO: size = width * length * bpp / 8, align with 4 bytes

	rkisp_write(base, CIF_MI_SP_Y_SIZE_INIT, mi_conf->y_size);
	rkisp_write(base, CIF_MI_SP_Y_PIC_SIZE, mi_conf->y_size);
	rkisp_write(base, CIF_MI_SP_CB_SIZE_INIT, mi_conf->cb_size);
	rkisp_write(base, CIF_MI_SP_CR_SIZE_INIT, mi_conf->cr_size);
	rkisp_write(base, CIF_MI_SP_Y_PIC_WIDTH, mi_conf->width);
	rkisp_write(base, CIF_MI_SP_Y_PIC_HEIGHT, mi_conf->height);
	rkisp_write(base, CIF_MI_SP_Y_LLENGTH, mi_conf->llength);
	rkisp_writeOR(base, CIF_MI_IMSC, CIF_MI_SP_FRAME);

	mi_ctrl = rkisp_read(base, CIF_MI_CTRL) |
		CIF_MI_CTRL_SP_WRITE_FMT(mi_conf->write_fmt) |
		mi_conf->in_fmt |
		mi_conf->out_fmt |
		CIF_MI_CTRL_BURST_LEN_LUM_64 |
		CIF_MI_CTRL_BURST_LEN_CHROM_64 |
		CIF_MI_CTRL_INIT_BASE_EN |
		CIF_MI_CTRL_INIT_OFFSET_EN |
		CIF_MI_SP_AUTOUPDATE_ENABLE;
	rkisp_write(base, CIF_MI_CTRL, mi_ctrl);

	return 0;
}

int rkisp_cfg_path(struct dp_config *dp_conf)
{
	u32 dpcl = 0;

	//TODO: config if_select, channel_mode(MP and/or SP) and mp_mux
	dpcl |= CIF_VI_DPCL_IF_SEL_MIPI;
	dpcl |= CIF_VI_DPCL_CHAN_MODE_SP;

	rkisp_write(dp_conf->base, CIF_VI_DPCL, dpcl);

	return 0;
}

int rkisp_mi_update_bufs(struct mi_config *mi_conf)
{
	void __iomem *base = mi_conf->base;

	// TODO: now only write SP addr
	rkisp_write(base, CIF_MI_SP_Y_BASE_AD_INIT, mi_conf->cur_buf_y);
	rkisp_write(base, CIF_MI_SP_CB_BASE_AD_INIT, mi_conf->cur_buf_cb);
	rkisp_write(base, CIF_MI_SP_CR_BASE_AD_INIT, mi_conf->cur_buf_cr);
	rkisp_write(base, CIF_MI_SP_Y_OFFS_CNT_INIT, 0);
	rkisp_write(base, CIF_MI_SP_CB_OFFS_CNT_INIT, 0);
	rkisp_write(base, CIF_MI_SP_CR_OFFS_CNT_INIT, 0);

	return 0;
}

int rkisp_start(void __iomem *base)
{
	//TODO start MIPI, isp, mi
	rkisp_writeOR(base, CIF_MIPI_CTRL, CIF_MIPI_CTRL_OUTPUT_ENA);
	rkisp_writeOR(base, CIF_ISP_CTRL, CIF_ISP_CTRL_ISP_CFG_UPD |
		CIF_ISP_CTRL_ISP_INFORM_ENABLE |
		CIF_ISP_CTRL_ISP_ENABLE);

	rkisp_writeOR(base, CIF_MI_INIT, CIF_MI_INIT_SOFT_UPD);

	rkisp_writeOR(base, CIF_ISP_CTRL, CIF_ISP_CTRL_ISP_GEN_CFG_UPD);

	return 0;
}

irqreturn_t rkisp_irq_handler(int irqno, void *dev_id)
{
	int mask_irq;
	struct rkisp_device *rkisp_dev = dev_id;
	void __iomem *base = rkisp_dev->base;

	//TODO: read mask irq from mipi/isp/mi
	mask_irq = rkisp_read(base, CIF_MIPI_MIS);
	dev_err(rkisp_dev->dev, "TODO: handler mipi irq 0x%08x\n", mask_irq);
	rkisp_write(base, CIF_MIPI_ICR, ~0);

	mask_irq = rkisp_read(base, CIF_ISP_MIS);
	dev_err(rkisp_dev->dev, "TODO: handler isp irq 0x%08x\n", mask_irq);
	rkisp_write(base, CIF_ISP_ICR, ~0);

	mask_irq = rkisp_read(base, CIF_MI_MIS);
	dev_err(rkisp_dev->dev, "TODO: handler mi irq 0x%08x\n", mask_irq);
	rkisp_write(base, CIF_MI_ICR, ~0);

	return IRQ_HANDLED;
}
