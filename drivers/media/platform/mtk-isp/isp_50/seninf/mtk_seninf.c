// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2016 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See http://www.gnu.org/licenses/gpl-2.0.html for more details.
 */

#include <linux/types.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/io.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/pm_runtime.h>
#include <linux/clk.h>
#include <linux/interrupt.h>
#include <linux/of_platform.h>
#include <linux/of.h>
#include <linux/of_graph.h>
#include <linux/of_irq.h>
#include <linux/of_address.h>
#include <linux/vmalloc.h>
#ifdef CONFIG_COMPAT
#include <linux/compat.h>
#endif
#include <linux/videodev2.h>
#include <media/v4l2-common.h>
#include <media/v4l2-dev.h>
#include <media/v4l2-device.h>
#include <media/v4l2-subdev.h>
#include <media/v4l2-fwnode.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-async.h>
#include <media/media-entity.h>
#include "seninf_reg.h"
#include "seninf_drv_def.h"

#define IS_4D1C (csi_info->port < CFG_CSI_PORT_0A)
#define IS_CDPHY_COMBO (csi_info->port == CFG_CSI_PORT_0A ||\
	csi_info->port == CFG_CSI_PORT_0B ||\
	csi_info->port == CFG_CSI_PORT_0)

static struct seninf_csi_info SENINF_CSI_INFO[CFG_CSI_PORT_MAX_NUM] = {
	{CFG_CSI_PORT_0,  SENINF_1},
	{CFG_CSI_PORT_1,  SENINF_3},
	{CFG_CSI_PORT_2,  SENINF_5},
	{CFG_CSI_PORT_0A, SENINF_1},
	{CFG_CSI_PORT_0B, SENINF_2},
};

static struct sensor_vc_info_struct SENSOR_VC_INFO[2] = {
	/* Preview mode setting */
	{
		0x02, 0x0A, 0x00, 0x08, 0x40, 0x00,
		0x00, 0x2B, 0x0500, 0x02D0, 0x00, 0x00, 0x0000, 0x0000,
		0x00, 0x00, 0x0000, 0x0000, 0x00, 0x00, 0x0000, 0x0000
	},
	/* Capture mode setting */
	{
		0x02, 0x0A, 0x00, 0x08, 0x40, 0x00,
		0x00, 0x2B, 0x1080, 0x0C40, 0x00, 0x00, 0x0000, 0x0000,
		0x01, 0x2B, 0x0100, 0x0300, 0x00, 0x00, 0x0000, 0x0000
	}
};

struct _seninf {
	struct v4l2_subdev subdev;
	struct device *dev;
	struct v4l2_fwnode_endpoint ep[2];
	struct v4l2_ctrl_handler ctrl_handler;
	struct v4l2_ctrl *test_pattern;
	struct media_pad pads[NUM_PADS];
	struct clk *cam_clk, *top_mux_clk;
	unsigned int port;
	int format;
	int dpcm;
	int mux_select;
	void __iomem *base_reg;
	void __iomem *rx_reg;
	unsigned char *seninf_hw;
	unsigned char *seninf_ctrl[SENINF_NUM];
	unsigned char *seninf_mux[SENINF_MUX_NUM];
	unsigned char *csi2_rx[CFG_CSI_PORT_MAX_NUM];
	unsigned char *csi_rx_conf[SENINF_NUM];
};

static int set_top_mux_ctrl(struct _seninf *priv,
			    unsigned int mux_idx, unsigned int seninf_src
)
{
	int ret = 0;
	void *pseninf = priv->seninf_hw;

	seninf_write_reg(pseninf, SENINF_TOP_MUX_CTRL,
			 ((seninf_read_reg(pseninf, SENINF_TOP_MUX_CTRL) &
			 (~(0xF << (mux_idx * 4)))) | ((seninf_src & 0xF)
			 << (mux_idx * 4))));
	return ret;
}

static int __attribute__((unused))
	set_tg_mux_ctrl(struct _seninf *priv,
			unsigned int target_tg, unsigned int mux_src
)
{
	int ret = 0;
	void *pseninf = priv->seninf_hw;

	seninf_write_reg(pseninf, SENINF_TOP_CAM_MUX_CTRL,
			 ((seninf_read_reg(pseninf,
			 SENINF_TOP_CAM_MUX_CTRL) &
			 (~(0xF << (target_tg * 4)))) | ((mux_src & 0xF)
			 << (target_tg * 4))));
	return ret;
}

static int set_virtual_channel(struct _seninf *priv, unsigned int seninf_sel,
			       unsigned int vc0_id, unsigned int vc1_id,
			       unsigned int vc2_id, unsigned int vc3_id,
			       unsigned int vc4_id, unsigned int vc5_id)
{
	int ret = 0;
	void *pseninf =  NULL;

	return 0; /* todo: support virtual channel */

	pseninf = priv->seninf_ctrl[seninf_sel];

	/* General Long Packet Data Types: 0x10-0x17 */
	if ((0x10 <= (vc0_id >> 2) && (vc0_id >> 2) <= 0x17) ||
	    (0x10 <= (vc1_id >> 2) && (vc1_id >> 2) <= 0x17) ||
	    (0x10 <= (vc2_id >> 2) && (vc2_id >> 2) <= 0x17) ||
	    (0x10 <= (vc3_id >> 2) && (vc3_id >> 2) <= 0x17) ||
	    (0x10 <= (vc4_id >> 2) && (vc4_id >> 2) <= 0x17) ||
	    (0x10 <= (vc5_id >> 2) && (vc5_id >> 2) <= 0x17))
		write_master(pseninf, SENINF1_CSI2_CTL,
			     (1 << 12), 0x00001000);

	pr_debug("VC Data set :0x%x 0x%x\n", ((vc3_id) << 24) | ((vc2_id) << 16)
		 | ((vc1_id) << 8) | (vc0_id), (vc5_id << 8) | (vc4_id));

	/* 0x1a04_0a3c for VC0~VC3 */
	seninf_write_reg(pseninf, SENINF1_CSI2_DI, ((vc3_id) << 24) |
			 ((vc2_id) << 16) | ((vc1_id) << 8) | (vc0_id));
	/* 0x1a04_0af0 for VC4~VC5 */
	seninf_write_reg(pseninf, SENINF1_CSI2_DI_EXT,
			 (vc5_id << 8) | (vc4_id));
	/* Clear */
	seninf_write_reg(pseninf, SENINF1_CSI2_DI_CTRL, 0x00);
	seninf_write_reg(pseninf, SENINF1_CSI2_DI_CTRL_EXT, 0x00);
	if (vc0_id == 0 && vc1_id == 0 && vc2_id == 0 &&
	    vc3_id == 0  && vc4_id == 0 && vc5_id == 0)
		return ret;

	if ((vc0_id & 0xfc) != 0)
		write_master(pseninf, SENINF1_CSI2_DI_CTRL,
			     ((1 << 0) | (1 << 1)), 0x00000007);
	if ((vc1_id & 0xfc) != 0)
		write_master(pseninf, SENINF1_CSI2_DI_CTRL,
			     ((1 << 8) | (1 << 9)), 0x00000700);
	if ((vc2_id & 0xfc) != 0)
		write_master(pseninf, SENINF1_CSI2_DI_CTRL,
			     ((1 << 16) | (1 << 17)), 0x00070000);
	if ((vc3_id & 0xfc) != 0)
		write_master(pseninf, SENINF1_CSI2_DI_CTRL,
			     ((1 << 24) | (1 << 25)), 0x07000000);
	if ((vc4_id & 0xfc) != 0)
		write_master(pseninf, SENINF1_CSI2_DI_CTRL_EXT,
			     ((1 << 0) | (1 << 1)), 0x00000007);
	if ((vc5_id & 0xfc) != 0)
		write_master(pseninf, SENINF1_CSI2_DI_CTRL_EXT,
			     ((1 << 8) | (1 << 9)), 0x00000700);

	pr_debug("VC Data(0x%x,0x%x), VC Ctrl(0x%x,0x%x)",
		 seninf_read_reg(pseninf, SENINF1_CSI2_DI),
		 seninf_read_reg(pseninf, SENINF1_CSI2_DI_EXT),
		 seninf_read_reg(pseninf, SENINF1_CSI2_DI_CTRL),
		 seninf_read_reg(pseninf, SENINF1_CSI2_DI_CTRL_EXT));
	return ret;
}

static int set_mux_ctrl(struct _seninf *priv,
			unsigned int mux, unsigned int hs_pol,
			unsigned int vs_pol, unsigned int src_type_sel,
			unsigned int input_data_type, unsigned int pixel_mode
)
{
	int ret = 0;
	void *pseninf = priv->seninf_mux[mux];

	unsigned int temp = 0;

	write_master(pseninf, SENINF1_MUX_CTRL,
		     (src_type_sel << 12), 0x0000F000);
	temp = (src_type_sel == TEST_MODEL) ? 0 : 1;
	write_master(pseninf, SENINF1_MUX_CTRL_EXT,
		     (temp << 0), 0x00000003);
	if (pixel_mode == 1) { /*2 Pixel*/
		write_master(pseninf, SENINF1_MUX_CTRL_EXT,
			     (0 << 4), 0x00000010);
		write_master(pseninf, SENINF1_MUX_CTRL,
			     (1 << 8), 0x00000100);

	} else if (pixel_mode == 2) { /* 4 Pixel*/
		write_master(pseninf, SENINF1_MUX_CTRL_EXT,
			     (1 << 4), 0x00000010);
		write_master(pseninf, SENINF1_MUX_CTRL,
			     (0 << 8), 0x00000100);
	} else { /* 1 pixel*/
		write_master(pseninf, SENINF1_MUX_CTRL_EXT,
			     (0 << 4), 0x00000010);
		write_master(pseninf, SENINF1_MUX_CTRL,
			     (0 << 8), 0x00000100);
	}

	if (input_data_type != JPEG_FMT)
		write_master(pseninf, SENINF1_MUX_CTRL,
			     (2 << 28), 0x30000000);
	else
		write_master(pseninf, SENINF1_MUX_CTRL,
			     (0 << 28), 0x30000000);

	if (src_type_sel == CSI2 || src_type_sel >= MIPI_SENSOR) {
		/*Need to use Default for New design*/
		if (input_data_type != JPEG_FMT)
			write_master(pseninf, SENINF1_MUX_CTRL,
				     ((0x1B << 22) | (0x1F << 16)),
				     0x0FFF0000);
		else
			write_master(pseninf, SENINF1_MUX_CTRL,
				     ((0x18 << 22) | (0x1E << 16)),
				     0x0FFF0000);
	}

	write_master(pseninf, SENINF1_MUX_CTRL,
		     ((hs_pol << 10) | (vs_pol << 9)), 0x00000600);

	temp = seninf_read_reg(pseninf, SENINF1_MUX_CTRL);
	seninf_write_reg(pseninf, SENINF1_MUX_CTRL, temp | 0x3);
	seninf_write_reg(pseninf, SENINF1_MUX_CTRL, temp & 0xFFFFFFFC);

	return ret;
}

static int enable_mux(struct _seninf *priv, unsigned int mux)
{
	void *pseninf = priv->seninf_mux[mux];

	write_master(pseninf, SENINF1_MUX_CTRL, (1 << 31), 0x80000000);
	return 0;
}

static struct seninf_csi_info *get_csi_info(struct _seninf *priv,
					    unsigned int mipi_port)
{
	int i;

	for (i = 0; i < CFG_CSI_PORT_MAX_NUM; i++) {
		if (SENINF_CSI_INFO[i].port == mipi_port)
			return &SENINF_CSI_INFO[i];
	}

	return NULL;
}

static int set_csi_mipi(struct _seninf *priv,
			struct seninf_csi_mipi *pcsi_mipi)
{
	int ret = 0;
	void *pseninf = NULL;
	void *seninf_base = priv->seninf_hw;
	void *pmipi_rx = NULL;
	void *pmipi_rx_base = priv->csi2_rx[CFG_CSI_PORT_0];
	void *pmipi_rx_conf = NULL;
	struct seninf_csi_info *csi_info = pcsi_mipi->csi_info;
	unsigned int cal_sel;
	unsigned int temp = 0;

	pr_debug("IS_4D1C %d csi_type %d port %d enable %d\n",
		 IS_4D1C, pcsi_mipi->csi_type, csi_info->port,
		 pcsi_mipi->enable);

	pmipi_rx = priv->csi2_rx[csi_info->port];
	pseninf = priv->seninf_ctrl[csi_info->seninf];
	pmipi_rx_conf = priv->csi_rx_conf[csi_info->seninf];

	if (csi_info->port == CFG_CSI_PORT_1) {
		write_master(seninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI1,
			     ((0 << 0) | (2 << 8) |
			     (pcsi_mipi->enable << 31)), 0x80000701);
		cal_sel = 1;
	} else if (csi_info->port == CFG_CSI_PORT_2) {
		write_master(seninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI2,
			     ((0 << 0) | (2 << 8) |
			     (pcsi_mipi->enable << 31)), 0x80000701);
		cal_sel = 2;
	} else if (csi_info->port == CFG_CSI_PORT_0) {
		cal_sel = 0;
		write_master(seninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0,
			     ((0 << 0) | (2 << 8) |
			     (pcsi_mipi->enable << 31)), 0x80000701);
	} else if (csi_info->port == CFG_CSI_PORT_0A) {
		cal_sel = 0;
		write_master(seninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0,
			     ((0 << 1) | (1 << 8) | (1 << 12) |
			     (pcsi_mipi->enable << 31)), 0x80003701);
	} else if (csi_info->port == CFG_CSI_PORT_0B) {
		cal_sel = 0;
		write_master(seninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0,
			     ((0 << 1) | (1 << 8) | (1 << 12) |
			     (pcsi_mipi->enable << 31)), 0x80003701);
	} else {
		pr_err("unsupported CSI configuration\n");
		cal_sel = 0;
		write_master(seninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0,
			     ((0 << 0) | (2 << 8) |
			     (pcsi_mipi->enable << 31)), 0x80000701);
	}

	/*First Enable Sensor interface and select pad (0x1a04_0200)*/
	write_master(pseninf, SENINF1_CTRL,
		     pcsi_mipi->enable << 0, 0x00000001);
	write_master(pseninf, SENINF1_CTRL,
		     pcsi_mipi->pad_sel << 28, 0x70000000);

	if (pcsi_mipi->csi_type == CSI2_1_5G ||
	    pcsi_mipi->csi_type == CSI2_2_5G) {
		write_master(pseninf, SENINF1_CTRL, 0 << 12, 0x0000F000);
		write_master(pseninf, SENINF1_CTRL_EXT,
			     (pcsi_mipi->enable << 6) | (0 << 5), 0x00000060);
	}
	if (!pcsi_mipi->enable) {
		seninf_write_reg(pseninf, SENINF1_CSI2_CTL,
				 seninf_read_reg(pseninf, SENINF1_CSI2_CTL) &
				 0xFFFFFFE0);
		/* disable mipi BG */
		write_master(pmipi_rx, MIPI_RX_ANA00_CSI0A,
			     (0 << 3) | (0 << 2), 0x0000000C);
		write_master(pmipi_rx, MIPI_RX_ANA00_CSI0B,
			     (0 << 3) | (0 << 2), 0x0000000C);
		return ret;
	}

	if (pcsi_mipi->csi_type != CSI2_2_5G_CPHY) { /* Dphy */
		/* set analog phy mode to DPHY */
		if (IS_CDPHY_COMBO)
			write_master(pmipi_rx, MIPI_RX_ANA00_CSI0A,
				     (0 << 0), 0x00000001);

		if (IS_4D1C) /* 4D1C (MIPIRX_ANALOG_A_BASE) = 0x00001A42 */
			write_master(pmipi_rx, MIPI_RX_ANA00_CSI0A,
				     (0 << 5) | (1 << 6) | (0 << 8) |
				     (1 << 9) | (1 << 11) | (1 << 12),
				     0x00001B60);
		else /*(MIPIRX_ANALOG_BASE) = 0x102;*/
			write_master(pmipi_rx, MIPI_RX_ANA00_CSI0A,
				     (0 << 5) | (0 << 6) | (1 << 8) |
				     (0 << 9) | (0 << 11) | (0 << 12),
				     0x00001B60);

		if (IS_CDPHY_COMBO)
			write_master(pmipi_rx, MIPI_RX_ANA00_CSI0B,
				     (0 << 0), 0x00000001);

		/*only 4d1c need set CSIB (MIPIRX_ANALOG_B_BASE) = 0x00001242*/
		if (IS_4D1C)
			write_master(pmipi_rx, MIPI_RX_ANA00_CSI0B,
				     (0 << 5) | (1 << 6) | (0 << 8) |
				     (1 << 9) | (0 << 11) | (1 << 12),
				     0x00001B60);
		else /*(MIPIRX_ANALOG_BASE) = 0x102;*/
			write_master(pmipi_rx, MIPI_RX_ANA00_CSI0B,
				     (0 << 6) | (1 << 8) | (1 << 9) |
				     (0 << 11) | (0 << 12),
				     0x00001B40);

		/* byte clock invert*/
		write_master(pmipi_rx, MIPI_RX_ANAA8_CSI0A,
			     (1 << 0) | (1 << 1) | (1 << 2), 0x00000007);
		if (IS_4D1C)
			write_master(pmipi_rx, MIPI_RX_ANAA8_CSI0B,
				     (1 << 0) | (1 << 1) | (1 << 2),
				     0x00000007);

		/*start ANA EQ tuning*/
		if (IS_CDPHY_COMBO) {
			write_master(pmipi_rx, MIPI_RX_ANA18_CSI0A,
				     (1 << 4) | (1 << 6), 0x000000F0);
			write_master(pmipi_rx, MIPI_RX_ANA1C_CSI0A,
				     (1 << 20) | (1 << 22), 0x00F00000);
			write_master(pmipi_rx, MIPI_RX_ANA20_CSI0A,
				     (1 << 20) | (1 << 22), 0x00F00000);

			if (IS_4D1C) { /* 4d1c */
				write_master(pmipi_rx, MIPI_RX_ANA18_CSI0B,
					     (1 << 4) | (1 << 6), 0x000000F0);
				write_master(pmipi_rx, MIPI_RX_ANA1C_CSI0B,
					     (1 << 20) | (1 << 22),
					     0x00F00000);
				write_master(pmipi_rx, MIPI_RX_ANA20_CSI0B,
					     (1 << 20) | (1 << 22),
					     0x00F00000);
			}
		} else {
			void *pdhy_ana_base = pmipi_rx;

			write_master(pdhy_ana_base, MIPI_RX_ANA18_CSI1A,
				     (1 << 4) | (1 << 6) | (1 << 20) |
				     (1 << 22), 0x00F000F0);
			write_master(pdhy_ana_base, MIPI_RX_ANA1C_CSI1A,
				     (1 << 4) | (1 << 6), 0x000000F0);

			if (IS_4D1C) { /* 4d1c */
				write_master(pdhy_ana_base,
					     MIPI_RX_ANA18_CSI1B, (1 << 4) |
					     (1 << 6) | (1 << 20) |
					     (1 << 22), 0x00F000F0);
				write_master(pdhy_ana_base,
					     MIPI_RX_ANA1C_CSI1B, (1 << 4) |
					     (1 << 6), 0x000000F0);
			}
		}
		/*end ANA EQ tuning*/
		seninf_write_reg(pmipi_rx_base, MIPI_RX_ANA40_CSI0A, 0x90);
		write_master(pmipi_rx, MIPI_RX_ANA24_CSI0A,
			     (0x40 << 24), 0xFF000000);
		if (IS_4D1C)
			write_master(pmipi_rx, MIPI_RX_ANA24_CSI0B,
				     (0x40 << 24), 0xFF000000);
		write_master(pmipi_rx, MIPI_RX_WRAPPER80_CSI0A,
			     (0 << 16), 0x00030000);
		if (IS_4D1C)
			write_master(pmipi_rx, MIPI_RX_WRAPPER80_CSI0B,
				     (0 << 16), 0x00030000);
		/*ANA power on*/
		write_master(pmipi_rx, MIPI_RX_ANA00_CSI0A,
			     (1 << 3), 0x00000008);
		if (IS_4D1C)
			write_master(pmipi_rx, MIPI_RX_ANA00_CSI0B,
				     (1 << 3), 0x00000008);
		usleep_range(20, 40);
		write_master(pmipi_rx, MIPI_RX_ANA00_CSI0A,
			     (1 << 3), 0x00000008);
		if (IS_4D1C)
			write_master(pmipi_rx, MIPI_RX_ANA00_CSI0B,
				     (1 << 2), 0x00000004);
		udelay(1);
#ifdef CSI2_SW_OFFSET_CAL
		pr_debug("CSI offset calibration start");
		if (IS_CDPHY_COMBO) {
			write_master(pmipi_rx, MIPI_RX_ANA18_CSI0A,
				     (1 << 0), 0x00000001);
			write_master(pmipi_rx, MIPI_RX_ANA1C_CSI0A,
				     (1 << 0), 0x00000001);
			write_master(pmipi_rx, MIPI_RX_ANA20_CSI0A,
				     (1 << 0), 0x00000001);

			if (IS_4D1C) {
				write_master(pmipi_rx, MIPI_RX_ANA18_CSI0B,
					     (1 << 0), 0x00000001);
				write_master(pmipi_rx, MIPI_RX_ANA1C_CSI0B,
					     (1 << 0), 0x00000001);
				write_master(pmipi_rx, MIPI_RX_ANA20_CSI0B,
					     (1 << 0), 0x00000001);
			}
		} else {
			void *pdhy_ana_base = pmipi_rx;

			write_master(pdhy_ana_base, MIPI_RX_ANA18_CSI1A,
				     (1 << 0) | (1 << 16), 0x00010001);
			write_master(pdhy_ana_base, MIPI_RX_ANA1C_CSI1A,
				     (1 << 0), 0x00000001);
			if (IS_4D1C) {
				write_master(pdhy_ana_base, MIPI_RX_ANA18_CSI1B,
					     (1 << 0) | (1 << 16), 0x00010001);
				write_master(pdhy_ana_base, MIPI_RX_ANA1C_CSI1B,
					     (1 << 0), 0x00000001);
			}
		}
		udelay(1);
		int status = 0;
		int i = 0;

		while (1) {
			status = seninf_read_reg(pmipi_rx, MIPI_RX_ANA48_CSI0A);
			if ((IS_CDPHY_COMBO) && (status & (1 << 0)) &&
			    (status & (1 << 3)) && (status & (1 << 5)))
				break;
			else if ((status & (1 << 3)) && (status & (1 << 4)) &&
				 (status & (1 << 5)))
				break;

			pr_debug("CSIA offset calibration ongoing");
			i++;
			if (i > 100) {
				pr_debug("CSIA offset calibration timeout");
				break;
			}
			usleep_range(20, 40);
		}
		if (IS_4D1C) {
			i = 0;
			status = 0;

			while (1) {
				status = seninf_read_reg(pmipi_rx,
							 MIPI_RX_ANA48_CSI0B);
				if ((IS_CDPHY_COMBO) && (status & (1 << 0)) &&
				    (status & (1 << 3)) && (status & (1 << 5)))
					break;
				else if ((status & (1 << 3)) && (status &
					 (1 << 4)) && (status & (1 << 5)))
					break;

				pr_debug("CSIB offset calibration ongoing");
				i++;
				if (i > 100) {
					pr_debug("offset calibration timeout");
					break;
				}
				usleep_range(20, 40);
			}
		}
		pr_debug("CSI offset calibration end 0x%x, 0x%x",
			 seninf_read_reg(pmipi_rx, MIPI_RX_ANA48_CSI0A),
			 seninf_read_reg(pmipi_rx, MIPI_RX_ANA48_CSI0B));
#endif
		if (IS_4D1C) { /* 4d1c (MIPIRX_CONFIG_CSI_BASE) =0xC9000000; */
			write_master(pmipi_rx_conf, MIPI_RX_CON24_CSI0,
				     (1 << 24) | (2 << 26) | (0 << 28) |
				     (3 << 30), 0xFF000000);
		} else { /* 2d1c (MIPIRX_CONFIG_CSI_BASE) =0xE4000000; */
			write_master(pmipi_rx_conf, MIPI_RX_CON24_CSI0,
				     (0 << 24) | (1 << 26) | (2 << 28) |
				     (3 << 30), 0xFF000000);
		}
		pr_debug("pcsi_mipi->CSI2_IP %d, MIPI_RX_CON24_CSI0 0x%x",
			 csi_info->port,
			 seninf_read_reg(pmipi_rx_conf, MIPI_RX_CON24_CSI0));
		usleep_range(20, 40);
		/*D-PHY SW Delay Line calibration*/
	} else { /*Cphy  setting for CSI0 */
		/* byte clock invert*/
		int status = 0;
		int i = 0;

		write_master(pmipi_rx, MIPI_RX_ANAA8_CSI0A,
			     (1 << 0) | (1 << 2), 0x00000005);
		write_master(pmipi_rx, MIPI_RX_ANAA8_CSI0B,
			     (1 << 0) | (1 << 2), 0x00000005);
		/*EQ Power to Enhance Speed*/
		write_master(pmipi_rx, MIPI_RX_ANA18_CSI0A,
			     (1 << 6) | (1 << 22), 0x00C000C0);
		write_master(pmipi_rx, MIPI_RX_ANA1C_CSI0A,
			     (1 << 6) | (1 << 22), 0x00C000C0);
		write_master(pmipi_rx, MIPI_RX_ANA20_CSI0A,
			     (1 << 6) | (1 << 22), 0x00C000C0);
		write_master(pmipi_rx, MIPI_RX_ANA18_CSI0B,
			     (1 << 6) | (1 << 22), 0x00C000C0);
		write_master(pmipi_rx, MIPI_RX_ANA1C_CSI0B,
			     (1 << 6) | (1 << 22), 0x00C000C0);
		write_master(pmipi_rx, MIPI_RX_ANA20_CSI0B,
			     (1 << 6) | (1 << 22), 0x00C000C0);

		/*CDR register setting*/

		*((int *)(priv->csi2_rx[csi_info->port] + 0x30)) = 0x06040404;
		*((int *)(priv->csi2_rx[csi_info->port] + 0x3c)) = 0x06040404;
		*((int *)(priv->csi2_rx[csi_info->port] + 0x34)) = 0x1;
		*((int *)(priv->csi2_rx[csi_info->port] + 0x28)) = 0x1;

		*((int *)(priv->csi2_rx[csi_info->port] + 0x1030)) =
			0x06040404;
		*((int *)(priv->csi2_rx[csi_info->port] + 0x103c)) =
			0x06040404;
		*((int *)(priv->csi2_rx[csi_info->port] + 0x1034)) = 0x1;
		*((int *)(priv->csi2_rx[csi_info->port] + 0x1028)) = 0x1;

		write_master(pmipi_rx, MIPI_RX_ANA00_CSI0A,
			     (1 << 0) | (0 << 5) | (0 << 6) | (0 << 8) |
			     (0 << 9) | (0 < 11) | (0 < 12), 0x00001B61);
		write_master(pmipi_rx, MIPI_RX_ANA00_CSI0B,
			     (1 << 0) | (0 << 5) | (0 << 6) | (0 << 8) |
			     (0 << 9) | (0 < 11) | (0 < 12), 0x00001B61);
		/*Power on DPHY*/
		write_master(pmipi_rx, MIPI_RX_ANA00_CSI0A,
			     (1 << 3), 0x00000008);
		write_master(pmipi_rx, MIPI_RX_ANA00_CSI0B,
			     (1 << 3), 0x00000008);
		usleep_range(20, 40);
		/*Enable LPF*/
		write_master(pmipi_rx, MIPI_RX_ANA00_CSI0A,
			     (1 << 2), 0x00000004);
		write_master(pmipi_rx, MIPI_RX_ANA00_CSI0B,
			     (1 << 2), 0x00000004);
		udelay(1);
		/*offset calibration*/
		write_master(pmipi_rx, MIPI_RX_ANA18_CSI0A,
			     (1 << 0) | (1 << 16), 0x00010001);
		write_master(pmipi_rx, MIPI_RX_ANA1C_CSI0A,
			     (1 << 0) | (1 << 16), 0x00010001);
		write_master(pmipi_rx, MIPI_RX_ANA20_CSI0A,
			     (1 << 0) | (1 << 16), 0x00010001);
		write_master(pmipi_rx, MIPI_RX_ANA18_CSI0B,
			     (1 << 0) | (1 << 16), 0x00010001);
		write_master(pmipi_rx, MIPI_RX_ANA1C_CSI0B,
			     (1 << 0) | (1 << 16), 0x00010001);
		write_master(pmipi_rx, MIPI_RX_ANA20_CSI0B,
			     (1 << 0) | (1 << 16), 0x00010001);
		udelay(1);
		while (1) {
			status = seninf_read_reg(pmipi_rx,
						 MIPI_RX_ANA48_CSI0A);
			if ((status & 0x3f) == 0x3f)
				break;
			i++;
			if (i > 100) {
				pr_debug("CSIA offset calibration timeout");
				break;
			}
			usleep_range(20, 40);
		}

		i = 0;
		status = 0;
		while (1) {
			status = seninf_read_reg(pmipi_rx,
						 MIPI_RX_ANA48_CSI0B);
			if ((status & 0x3f) == 0x3f)
				break;
			i++;
			if (i > 100) {
				pr_debug("CSIB offset calibration timeout");
				break;
			}
			usleep_range(20, 40);
		}
	}
	/* End of CSI MIPI */
	/* DPCM Enable */
	seninf_write_reg(pseninf, SENINF1_CSI2_DPCM,
			 1 << ((pcsi_mipi->dpcm == 0x2a)
			 ? 15 : ((pcsi_mipi->dpcm & 0xF) + 7)));

	pr_err("CSI2-%d cnt:%d LaneNum:%d CSI2_EN:%d HeadOrder:%d dpcm:%d\n",
		 cal_sel, SENINF_SETTLE_DELAY,
		 (int)(pcsi_mipi->data_lane_num + 1), (int)pcsi_mipi->enable,
		 (int)pcsi_mipi->data_header_order, (int)pcsi_mipi->dpcm);

	/*Settle delay*/
	write_master(pseninf, SENINF1_CSI2_LNRD_TIMING,
		     (SENINF_SETTLE_DELAY << 8), 0x0000FF00);
	/*CSI2 control*/
	if (pcsi_mipi->csi_type != CSI2_2_5G_CPHY) { /*DPhy*/
		seninf_write_reg(pseninf, SENINF1_CSI2_CTL,
				 (seninf_read_reg(pseninf, SENINF1_CSI2_CTL) |
				 (pcsi_mipi->data_header_order << 16) |
				 (pcsi_mipi->enable << 4) |
				 (((1 << (pcsi_mipi->data_lane_num + 1)) - 1)
				 )));
		write_master(pseninf, SENINF1_CSI2_RESYNC_MERGE_CTL,
			     (0 << 10) | (0 << 11) | (3 << 0), 0x00000C07);
		write_master(pseninf, SENINF1_CSI2_MODE,
			     (0 << 0) | (0 << 8), 0x000007FF);
		write_master(pseninf, SENINF1_CSI2_DPHY_SYNC,
			     (0xff00 << 0) | (0x001d << 16), 0xFFFFFFFF);
		seninf_write_reg(pseninf, SENINF1_CSI2_SPARE0,
				 seninf_read_reg(pseninf, SENINF1_CSI2_SPARE0)
				 & 0xFFFFFFFE);
	} else { /*CPhy*/
		write_master(pseninf, SENINF1_CSI2_LNRD_TIMING,
			     (0 << 0), 0x000000FF);
		seninf_write_reg(pseninf, SENINF1_CSI2_CTL,
				 (seninf_read_reg(pseninf, SENINF1_CSI2_CTL) |
				 pcsi_mipi->data_header_order << 16));
		temp = (pcsi_mipi->data_lane_num == SENSOR_MIPI_1_LANE) ? 1 :
			(pcsi_mipi->data_lane_num == SENSOR_MIPI_2_LANE) ? 2 :
			(pcsi_mipi->data_lane_num == SENSOR_MIPI_3_LANE) ?
			4 : 5;
		write_master(pseninf, SENINF1_CSI2_MODE,
			     (temp << 8), 0x00000700);
		temp = pcsi_mipi->data_lane_num >= SENSOR_MIPI_1_LANE;
		write_master(pseninf, SENINF1_CSI2_CTRL_TRIO_CON,
			     (temp << 0), 0x00000001);
		temp = pcsi_mipi->data_lane_num >= SENSOR_MIPI_2_LANE;
		write_master(pseninf, SENINF1_CSI2_CTRL_TRIO_CON,
			     (temp << 2), 0x00000004);
		temp = pcsi_mipi->data_lane_num >= SENSOR_MIPI_3_LANE;
		write_master(pseninf, SENINF1_CSI2_CTRL_TRIO_CON,
			     (temp << 4), 0x00000010);
		temp = pcsi_mipi->data_lane_num >= SENSOR_MIPI_4_LANE;
		write_master(pseninf, SENINF1_CSI2_CTRL_TRIO_CON,
			     (temp << 6), 0x00000040);
		write_master(pseninf, SENINF1_CSI2_MODE,
			     (0x2 << 0), 0x000000FF);
		write_master(pseninf, SENINF1_CSI2_RESYNC_MERGE_CTL,
			     (3 << 0) | (0 << 10) | (1 << 11), 0x00000C07);
		write_master(pseninf, SENINF1_SYNC_RESYNC_CTL,
			     (1 << 0), 0x00000007);
		write_master(pseninf, SENINF1_POST_DETECT_CTL,
			     (1 << 1), 0x00000002);

		seninf_write_reg(pseninf, SENINF1_CSI2_SPARE0,
				 seninf_read_reg(pseninf, SENINF1_CSI2_SPARE0)
				 | 0x1);
	}

	write_master(pseninf, SENINF1_CSI2_CTL, (0 << 27) | (0 << 7) |
		     (1 << 25), 0x0A000080);

	printk("SENINF_HS_TRAIL_PARAMETER = %02x\n", SENINF_HS_TRAIL_PARAMETER);
	write_master(pseninf, SENINF1_CSI2_HS_TRAIL,
		     (SENINF_HS_TRAIL_PARAMETER << 0), 0x000000FF);

	/* set debug port to output packet number */
	seninf_write_reg(pseninf, SENINF1_CSI2_DGB_SEL, 0x8000001A);
	/*Enable CSI2 IRQ mask*/
	/* turn on all interrupt */
	seninf_write_reg(pseninf, SENINF1_CSI2_INT_EN, 0xFFFFFFFF);
	/*write clear CSI2 IRQ*/
	seninf_write_reg(pseninf, SENINF1_CSI2_INT_STATUS, 0xFFFFFFFF);
	/*Enable CSI2 Extend IRQ mask*/
	/* turn on all interrupt */
	seninf_write_reg(pseninf, SENINF1_CSI2_INT_EN_EXT, 0x0000001f);

	write_master(pseninf, SENINF1_CTRL, (1 << 7), 0x00000080);
	udelay(1);
	write_master(pseninf, SENINF1_CTRL, (0 << 7), 0x00000080);

	return ret;
}

static int power_off(struct _seninf *priv, void *pcsi)
{
	int ret = 0;
	struct seninf_csi_mipi *pcsi_mipi = (struct seninf_csi_mipi *)pcsi;
	struct seninf_csi_info *csi_info = pcsi_mipi->csi_info;
	void *pmipi_rx = priv->csi2_rx[csi_info->port];
	void *pseninf = priv->seninf_ctrl[csi_info->seninf];

	/* disable CSI2(2.5G) first*/
	seninf_write_reg(pseninf, SENINF1_CSI2_CTL,
			 seninf_read_reg(pseninf, SENINF1_CSI2_CTL)
			 & 0xFFFFFFE0);
	/* disable mipi BG */
	switch (csi_info->port) {
	case CFG_CSI_PORT_0A:
		write_master(pmipi_rx, MIPI_RX_ANA00_CSI0A,
			     (0 << 3) | (0 << 2), 0x0000000C);
		break;
	case CFG_CSI_PORT_0B:
		write_master(pmipi_rx, MIPI_RX_ANA00_CSI0B,
			     (0 << 3) | (0 << 2), 0x0000000C);
		break;
	default:
		write_master(pmipi_rx, MIPI_RX_ANA00_CSI0A,
			     (0 << 3) | (0 << 2), 0x0000000C);
		write_master(pmipi_rx, MIPI_RX_ANA00_CSI0B,
			     (0 << 3) | (0 << 2), 0x0000000C);
		break;
	}

	return ret;
}

static int map_fmt(struct _seninf *priv)
{
	int fmtidx = 0;

	switch (priv->format) {
	case MEDIA_BUS_FMT_SBGGR8_1X8:
	case MEDIA_BUS_FMT_SGBRG8_1X8:
	case MEDIA_BUS_FMT_SGRBG8_1X8:
	case MEDIA_BUS_FMT_SRGGB8_1X8:
		fmtidx = 0;
		priv->dpcm = 0;
		break;
	case MEDIA_BUS_FMT_SGRBG10_1X10:
	case MEDIA_BUS_FMT_SRGGB10_1X10:
	case MEDIA_BUS_FMT_SBGGR10_1X10:
	case MEDIA_BUS_FMT_SGBRG10_1X10:
		fmtidx = 1;
		priv->dpcm = 0;
		break;
	case MEDIA_BUS_FMT_SGRBG10_DPCM8_1X8:
	case MEDIA_BUS_FMT_SRGGB10_DPCM8_1X8:
	case MEDIA_BUS_FMT_SBGGR10_DPCM8_1X8:
	case MEDIA_BUS_FMT_SGBRG10_DPCM8_1X8:
		fmtidx = 1;
		priv->dpcm = 1;
		break;
	case MEDIA_BUS_FMT_SBGGR12_1X12:
	case MEDIA_BUS_FMT_SGBRG12_1X12:
	case MEDIA_BUS_FMT_SGRBG12_1X12:
	case MEDIA_BUS_FMT_SRGGB12_1X12:
		fmtidx = 2;
		priv->dpcm = 0;
		break;
	case MEDIA_BUS_FMT_UYVY8_1X16:
	case MEDIA_BUS_FMT_VYUY8_1X16:
	case MEDIA_BUS_FMT_YUYV8_1X16:
	case MEDIA_BUS_FMT_YVYU8_1X16:
		fmtidx = 3;
		priv->dpcm = 0;
		break;
	default:
		WARN(1, "CSI2: pixel format %08x unsupported!\n",
		     priv->format);
	}
	return fmtidx;
}

static int seninf_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
{
	struct _seninf *priv = container_of(sd, struct _seninf, subdev);

	priv->format = fmt->format.code;
	pr_debug("priv->format 0x%x", priv->format);
	return 0;
}

static int seninf_s_stream(struct v4l2_subdev *sd, int on)
{
	struct _seninf *priv = container_of(sd, struct _seninf, subdev);
	int ret = 0;
	struct seninf_csi_mipi csi_mipi;
	unsigned int input_data_type = RAW_10BIT_FMT;
	struct sensor_vc_info_struct vc_info;
	unsigned int mux_select = 0;
	unsigned int pixel_mode = ONE_PIXEL_MODE;
	struct seninf_csi_info *csi_info;
	unsigned int port;
	unsigned int seninf_src;

	unsigned char sensor_hsync_polarity = SENSOR_CLOCK_POLARITY_LOW;
	unsigned char sensor_vsync_polarity = SENSOR_CLOCK_POLARITY_LOW;
	unsigned char sensor_packet_ecc_order = 1;
	unsigned char sensor_mipi_lane_num =
		priv->ep[priv->port].bus.mipi_csi2.num_data_lanes;
	unsigned int mipi_sensor_type = MIPI_OPHY_NCSI2;
	void *pseninf = priv->seninf_hw;

	priv->mux_select = mux_select; /* seninfMUXArbitration */
	port = priv->port;
	csi_info = get_csi_info(priv, port);
	seninf_src = csi_info->seninf;

	pr_debug("seninf csi_info->seninf(%d) port(%d)\n",
		 csi_info->seninf, csi_info->port);

	/*configureMipi*/
	csi_mipi.enable = 1;
	csi_mipi.data_header_order = sensor_packet_ecc_order;
	csi_mipi.data_lane_num = sensor_mipi_lane_num - 1;
	csi_mipi.csi_type = (mipi_sensor_type == MIPI_CPHY)
		? CSI2_2_5G_CPHY : CSI2_2_5G;
	csi_mipi.csi_info = csi_info;

	csi_mipi.pad_sel = PAD_10BIT;
	csi_mipi.dpcm = 0;
	input_data_type = (unsigned int)map_fmt(priv);
	csi_mipi.dpcm = priv->dpcm;

	if (on) {
		/* Configure timestamp */
		write_master(pseninf, SENINF1_CTRL, (1 << 0), 0x00000001);
		write_master(pseninf, SENINF1_CTRL_EXT, (1 << 6), 0x00000040);
		seninf_write_reg(pseninf, SENINF_TG1_TM_STP,
				 SENINF_TIMESTAMP_STEP);
		memcpy((void *)&vc_info, (void *)&SENSOR_VC_INFO[0],
		       sizeof(struct sensor_vc_info_struct));

		ret = set_virtual_channel(priv, csi_info->seninf,
					  (vc_info.vc0_data_type << 2) |
					  (vc_info.VC0_ID & 0x03),
					  (vc_info.vc1_data_type << 2) |
					  (vc_info.VC1_ID & 0x03),
					  (vc_info.vc2_data_type << 2) |
					  (vc_info.VC2_ID & 0x03),
					  (vc_info.vc3_data_type << 2) |
					  (vc_info.VC3_ID & 0x03),
					  (vc_info.vc4_data_type << 2) |
					  (vc_info.VC4_ID & 0x03),
					  (vc_info.vc5_data_type << 2) |
					  (vc_info.VC5_ID & 0x03));

		set_csi_mipi(priv, (struct seninf_csi_mipi *)&csi_mipi);

		enable_mux(priv, mux_select);
		set_mux_ctrl(priv, mux_select, sensor_hsync_polarity ? 0 : 1,
			     sensor_vsync_polarity ? 0 : 1,
			     MIPI_SENSOR, input_data_type, pixel_mode);

		set_top_mux_ctrl(priv, mux_select, seninf_src);
		seninf_write_reg(pseninf, SENINF_TOP_CAM_MUX_CTRL, 0x0);
	} else {
		power_off(priv, &csi_mipi);
	}
	return 0;
};

static const struct v4l2_subdev_pad_ops seninf_subdev_pad_ops = {
	.set_fmt = seninf_set_fmt,
};

static const struct v4l2_subdev_video_ops seninf_subdev_video_ops = {
	.s_stream = seninf_s_stream,
};

static struct v4l2_subdev_ops seninf_subdev_ops = {
	.video	= &seninf_subdev_video_ops,
	.pad	= &seninf_subdev_pad_ops,
};

static int seninf_link_setup(struct media_entity *entity,
			     const struct media_pad *local,
			     const struct media_pad *remote, u32 flags)
{
	struct v4l2_subdev *sd;
	struct _seninf *priv;

	sd = media_entity_to_v4l2_subdev(entity);
	priv = v4l2_get_subdevdata(sd);
	pr_debug("mtk_seninf: remote %d-%d, local %d-%d",
		 remote->entity->graph_obj.id, remote->index,
		 local->entity->graph_obj.id, local->index);
	pr_debug("local->flags %d flags %d", local->flags, flags);
	//link seninf-p1
	if ((local->flags & MEDIA_PAD_FL_SOURCE) &&
	    (flags & MEDIA_LNK_FL_ENABLED)) {
		pr_debug("set seninf port %d", local->index);
		priv->mux_select = local->index;
		//switch(local->index)	//select TG Mux
	}

	if ((local->flags & MEDIA_PAD_FL_SINK) &&
	    (flags & MEDIA_LNK_FL_ENABLED)) {
		pr_debug("link sensor-seninf");
		priv->port = local->index;
	}
	//seninf internal use force enable create link

	return 0;
}

static const struct media_entity_operations seninf_media_ops = {
	.link_setup = seninf_link_setup,
	.link_validate = v4l2_subdev_link_validate,
};

#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
static int seninf_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct _seninf *priv = container_of(sd, struct _seninf, subdev);
	int ret = 0;

	ret = pm_runtime_get_sync(priv->dev);
	if (ret < 0)
		dev_err(priv->dev, "Failed to pm_runtime_get_sync: %d\n", ret);

	clk_prepare_enable(priv->cam_clk);
	clk_prepare_enable(priv->top_mux_clk);
	return 0;
}

static int seninf_close(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct _seninf *priv = container_of(sd, struct _seninf, subdev);

	clk_disable_unprepare(priv->top_mux_clk);
	clk_disable_unprepare(priv->cam_clk);
	pm_runtime_put(priv->dev);
	return 0;
}
#endif

#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
static const struct v4l2_subdev_internal_ops seninf_internal_ops = {
	.open = seninf_open,
	.close = seninf_close,
};
#endif

static irqreturn_t seninf_irq(int irq, void *device_id)
{
	return IRQ_HANDLED;
}

static int seninf_enable_test_pattern(struct _seninf *priv, u32 pattern)
{
	void *pseninf = priv->seninf_hw;

	switch (pattern) {
	case TEST_DISABLED:
	case TEST_PATTERN_MODE:
		break;
	case TEST_DEBUG_MODE:
		/*Sensor Interface Control */
		pr_err("SENINF_CSI2_CTL SENINF1:0x%x, 2:0x%x, 3:0x%x, 5:0x%x\n",
			 seninf_read_reg(pseninf, SENINF1_CSI2_CTL),
			 seninf_read_reg(pseninf, SENINF2_CSI2_CTL),
			 seninf_read_reg(pseninf, SENINF3_CSI2_CTL),
			 seninf_read_reg(pseninf, SENINF5_CSI2_CTL));
		/*read width/height*/
		/*read interrupt status*/
		pr_err("SENINF1_IRQ:0x%x, 2:0x%x, 3:0x%x, 5:0x%x\n",
			 seninf_read_reg(pseninf, SENINF1_CSI2_INT_STATUS),
			 seninf_read_reg(pseninf, SENINF2_CSI2_INT_STATUS),
			 seninf_read_reg(pseninf, SENINF3_CSI2_INT_STATUS),
			 seninf_read_reg(pseninf, SENINF5_CSI2_INT_STATUS));
		/*Mux1 */
		pr_err("SENINF1_MUX_CTRL:0x%x, INTSTA:0x%x, DEBUG_2(0x%x)\n",
			 seninf_read_reg(pseninf, SENINF1_MUX_CTRL),
			 seninf_read_reg(pseninf, SENINF1_MUX_INTSTA),
			 seninf_read_reg(pseninf, SENINF1_MUX_DEBUG_2));
		if (seninf_read_reg(pseninf, SENINF1_MUX_INTSTA) & 0x1) {
			seninf_write_reg(pseninf, SENINF1_MUX_INTSTA,
					 0xffffffff);
			udelay(SENINF_DRV_DEBUG_DELAY);
			pr_err("overrun CTRL:%x INTSTA:%x DEBUG_2:%x\n",
				 seninf_read_reg(pseninf, SENINF1_MUX_CTRL),
				 seninf_read_reg(pseninf, SENINF1_MUX_INTSTA),
				 seninf_read_reg(pseninf, SENINF1_MUX_DEBUG_2));
		}
		break;
	default:
		dev_warn(priv->dev, "%s Unhandled testcase:%d\n",
			 __func__, pattern);
		break;
	}

	return 0;
}

static int seninf_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct _seninf *priv = container_of(ctrl->handler,
					     struct _seninf, ctrl_handler);
	int ret = 0;
	int i = 0;

	switch (ctrl->id) {
	case V4L2_CID_TEST_PATTERN:
		//debug dynamic frame size
		#if 1
		while(1)
		{
			printk("i=%d\n", i++);
			ret = seninf_enable_test_pattern(priv, ctrl->val);
			usleep_range(6*1000, 7*1000);
		}
		#else
		ret = seninf_enable_test_pattern(priv, ctrl->val);
		#endif
		break;
	default:
		dev_warn(priv->dev, "%s Unhandled id:0x%x, val:0x%x\n",
			 __func__, ctrl->id, ctrl->val);
		break;
	}
	return ret;
}

static const struct v4l2_ctrl_ops seninf_ctrl_ops = {
	.s_ctrl = seninf_set_ctrl,
};

static const char * const seninf_test_pattern_menu[] = {
	"Disabled",
	"test_pattern_mode",
	"test_debug_mode",
};

static int seninf_initialize_controls(struct _seninf *priv)
{
	struct v4l2_ctrl_handler *handler;
	int ret = 0;

	handler = &priv->ctrl_handler;
	ret = v4l2_ctrl_handler_init(handler, 2);
	if (ret)
		return ret;
	priv->test_pattern =
	v4l2_ctrl_new_std_menu_items(handler, &seninf_ctrl_ops,
				     V4L2_CID_TEST_PATTERN,
				     ARRAY_SIZE(seninf_test_pattern_menu) - 1,
				     0, 0, seninf_test_pattern_menu);

	if (handler->error) {
		ret = handler->error;
		dev_err(priv->dev,
			"Failed to init controls(%d)\n", ret);
		goto err_free_handler;
	}

	priv->subdev.ctrl_handler = handler;

	return 0;

err_free_handler:
	v4l2_ctrl_handler_free(handler);

	return ret;
}

static int seninf_probe(struct platform_device *pdev)
{
	struct resource *res;
	unsigned int irq;
	int i = 0;
	int ret = 0;
	struct _seninf *priv;
	struct v4l2_subdev *sd;
	struct device_node *endpoint = NULL;
	struct device *dev = &pdev->dev;
	struct media_pad *pads;
	unsigned int irq_info[3];

	dev_dbg(dev, "seninf probe +\n");
	priv = devm_kzalloc(&pdev->dev, sizeof(struct _seninf), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;
	memset(priv, 0, sizeof(struct _seninf));
	priv->dev = &pdev->dev;
	sd = &priv->subdev;
	pads = priv->pads;
	/* cam0 <reg 0> */
	/* cam1 <reg 1> */
	for (i = 0; i < 2; i++) { /* support upto 2 senosrs */
		endpoint = of_graph_get_endpoint_by_regs(dev->of_node, i, i);
		if (!endpoint) {
			dev_err(dev, "endpoint node not found\n");
			return -EINVAL;
		}
		ret = v4l2_fwnode_endpoint_parse(of_fwnode_handle(endpoint),
						 &priv->ep[i]);
		of_node_put(endpoint);

		if (ret < 0) {
			pr_err("parsing endpoint node failed\n");
			return ret;
		}
		if (priv->ep[i].bus_type != V4L2_MBUS_CSI2) {
			pr_err("invalid bus type, must be CSI2\n");
			return -EINVAL;
		}
		pr_debug("bus.mipi_csi2.num_data_lanes %d\n",
			 priv->ep[i].bus.mipi_csi2.num_data_lanes);
	}
	/* get IRQ ID and request IRQ */
	irq = irq_of_parse_and_map(pdev->dev.of_node, 0);

	if (irq > 0) {
		/* Get IRQ Flag from device node */
		if (of_property_read_u32_array(pdev->dev.of_node,
					       "interrupts", irq_info,
					       ARRAY_SIZE(irq_info))) {
			dev_err(dev, "get irq flags from DTS fail!!\n");
			return -ENODEV;
		}
		ret = request_irq(irq, (irq_handler_t)seninf_irq,
				  irq_info[2], "SENINF", NULL);
		if (ret) {
			dev_err(dev, "request_irq fail\n");
			return ret;
		}
		pr_debug("seninf devnode:%s, irq=%d\n",
			 pdev->dev.of_node->name, irq);
	} else {
		pr_debug("No IRQ!!\n");
	}

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "base_reg");
	priv->base_reg = devm_ioremap_resource(dev, res);
	if (IS_ERR(priv->base_reg))
		return PTR_ERR(priv->base_reg);
	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "rx_reg");
	priv->rx_reg = devm_ioremap_resource(dev, res);
	if (IS_ERR(priv->rx_reg))
		return PTR_ERR(priv->rx_reg);

	priv->csi2_rx[CFG_CSI_PORT_0]  = priv->rx_reg;
	priv->csi2_rx[CFG_CSI_PORT_0A] = priv->rx_reg;
	priv->csi2_rx[CFG_CSI_PORT_0B] = priv->rx_reg + 0x1000;
	priv->csi2_rx[CFG_CSI_PORT_1]  = priv->rx_reg + 0x2000;
	priv->csi2_rx[CFG_CSI_PORT_2]  = priv->rx_reg + 0x4000;

	priv->seninf_hw = priv->base_reg;
	for (i = 0; i < SENINF_NUM; i++)
		priv->seninf_ctrl[i] =  priv->base_reg + 0x1000 * i;
	for (i = 0; i < SENINF_MUX_NUM; i++)
		priv->seninf_mux[i] =  priv->base_reg + 0x1000 * i;
	for (i = 0; i < SENINF_NUM; i++)
		priv->csi_rx_conf[i] =  priv->base_reg + 0x1000 * i;

	priv->cam_clk = devm_clk_get(dev, "CLK_CAM_SENINF");
	if (IS_ERR(priv->cam_clk)) {
		dev_err(dev, "Failed to get cam_clk\n");
		return -EINVAL;
	}

	priv->top_mux_clk = devm_clk_get(dev, "CLK_TOP_MUX_SENINF");
	if (IS_ERR(priv->top_mux_clk)) {
		dev_err(dev, "Failed to get top_mux_clk\n");
		return -EINVAL;
	}

	v4l2_subdev_init(sd, &seninf_subdev_ops);

	ret = seninf_initialize_controls(priv);
	if (ret) {
		dev_err(dev, "Failed to initialize controls\n");
		return ret;
	}
#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
	sd->internal_ops = &seninf_internal_ops;
	sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
#endif
	priv->subdev.dev = &pdev->dev;
	snprintf(sd->name, V4L2_SUBDEV_NAME_SIZE, "%s.mipi-csi",
		 dev_name(&pdev->dev));
	v4l2_set_subdevdata(sd, priv);
#if defined(CONFIG_MEDIA_CONTROLLER)
	sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;
	sd->entity.ops = &seninf_media_ops;
	for (i = 0; i < 4; i++)
		pads[i].flags = MEDIA_PAD_FL_SINK;
	for (i = 4; i < NUM_PADS; i++)
		pads[i].flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&sd->entity, NUM_PADS, pads);
	if (ret < 0)
		goto err_free_handler;
#endif
	ret = v4l2_async_register_subdev(sd);
	if (ret < 0) {
		dev_err(dev, "v4l2 async register subdev failed\n");
		goto err_clean_entity;
	}
	pm_runtime_set_active(dev);
	pm_runtime_enable(dev);
	pm_runtime_idle(dev);
	dev_dbg(dev, "seninf probe -\n");
	return 0;

err_clean_entity:
#if defined(CONFIG_MEDIA_CONTROLLER)
	media_entity_cleanup(&sd->entity);
#endif
err_free_handler:
	v4l2_ctrl_handler_free(&priv->ctrl_handler);

	return ret;
}

static int seninf_pm_suspend(struct device *dev)
{
	pr_debug("seninf_runtime_suspend\n");
	return 0;
}

static int seninf_pm_resume(struct device *dev)
{
	pr_debug("seninf_runtime_resume\n");
	return 0;
}

static const struct dev_pm_ops runtime_pm_ops = {
	SET_RUNTIME_PM_OPS(seninf_pm_suspend,
			   seninf_pm_resume,
			   NULL)
};

static int seninf_remove(struct platform_device *pdev)
{
	struct v4l2_subdev *subdev = platform_get_drvdata(pdev);
	struct _seninf *priv = container_of(subdev, struct _seninf, subdev);

	v4l2_async_unregister_subdev(&priv->subdev);
	pm_runtime_disable(priv->dev);
	return 0;
}

#ifdef CONFIG_OF
static const struct of_device_id mtk_seninf_of_match[] = {
	{.compatible = "mediatek,mt8183-seninf"},
	{},
};
MODULE_DEVICE_TABLE(of, mtk_seninf_of_match);
#endif

static int seninf_suspend(struct platform_device *pdev, pm_message_t mesg)
{
	return 0;
}

static int seninf_resume(struct platform_device *pdev)
{
	return 0;
}

static struct platform_driver seninf_pdrv = {
	.probe	= seninf_probe,
	.remove	= seninf_remove,
	.suspend = seninf_suspend,
	.resume = seninf_resume,
	.driver	= {
		.name	= "seninf_0",
		.owner  = THIS_MODULE,
#ifdef CONFIG_OF
		.of_match_table = mtk_seninf_of_match,
#endif
		.pm  = &runtime_pm_ops,
	},
};

static int __init mtk_seninf_init(void)
{
	int ret;

	pr_debug("seninf Init\n");
	ret = platform_driver_register(&seninf_pdrv);
	if (ret) {
		pr_err("Failed to register platform driver\n");
		return ret;
	}
	return 0;
}

static void __exit mtk_seninf_exit(void)
{
	pr_debug("seninf Exit\n");
	platform_driver_unregister(&seninf_pdrv);
}

late_initcall(mtk_seninf_init);
module_exit(mtk_seninf_exit);

MODULE_DESCRIPTION("MTK seninf driver");
MODULE_AUTHOR("Louis Kuo <louis.kuo@mediatek.com>");
MODULE_LICENSE("GPL v2");
MODULE_ALIAS("MTK:mtk_seninf");
