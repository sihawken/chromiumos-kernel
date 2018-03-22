/*
 * Copyright (c) 2018 Intel Corporation.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License version
 * 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */
#include <linux/clk.h>
#include <linux/clkdev.h>
#include <linux/kernel.h>
#include <linux/pci.h>
#include <linux/module.h>

#include <media/ipu-isys.h>

#include "ipu.h"

#define IMX355_LANES		4
#define IMX355_I2C_ADDRESS	0x10
#define IMX319_LANES		4
#define IMX319_I2C_ADDRESS	0x10
#define AK7375_I2C_ADDRESS	0xc

static struct ipu_isys_csi2_config imx355_csi2_cfg = {
	.nlanes = IMX355_LANES,
	.port = 4, /* WF camera */
};

static struct ipu_isys_subdev_info imx355_sd = {
	.csi2 = &imx355_csi2_cfg,
	.i2c = {
		.board_info = {
			 I2C_BOARD_INFO("imx355", IMX355_I2C_ADDRESS),
		},
		.i2c_adapter_id = 9,
	}
};

static struct ipu_isys_subdev_info ak7375_sd = {
	.i2c = {
		.board_info = {
			 I2C_BOARD_INFO("ak7375", AK7375_I2C_ADDRESS),
		},
		.i2c_adapter_id = 9,
	}
};

static struct ipu_isys_csi2_config imx319_csi2_cfg = {
	.nlanes = IMX319_LANES,
	.port = 0, /* UF camera */
};

static struct ipu_isys_subdev_info imx319_sd = {
	.csi2 = &imx319_csi2_cfg,
	.i2c = {
		.board_info = {
			 I2C_BOARD_INFO("imx319", IMX319_I2C_ADDRESS),
		},
		.i2c_adapter_id = 8,
	}
};

static struct ipu_isys_clk_mapping clk_mapping[] = {
	{ CLKDEV_INIT(NULL, NULL, NULL), NULL }
};

static struct ipu_isys_subdev_pdata pdata = {
	.subdevs = (struct ipu_isys_subdev_info *[]) {
		&imx355_sd,
		&imx319_sd,
		&ak7375_sd,
		NULL,
	},
	.clk_map = clk_mapping,
};

static void ipu4p_quirk(struct pci_dev *pci_dev)
{
	pr_info("Intel platform data PCI quirk for IPU4P CNL\n");
	pci_dev->dev.platform_data = &pdata;
}
DECLARE_PCI_FIXUP_EARLY(PCI_VENDOR_ID_INTEL, IPU_PCI_ID, ipu4p_quirk);

MODULE_AUTHOR("Bingbu Cao <bingbu.cao@intel.com>");
MODULE_AUTHOR("Qiu, Tianshu <tian.shu.qiu@intel.com>");
MODULE_LICENSE("GPL");
