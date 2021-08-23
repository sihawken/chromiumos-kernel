// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) 2014-2020, The Linux Foundation. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/init.h>
#include <linux/module.h>
#include <linux/mod_devicetable.h>
#include <linux/platform_device.h>
#include <linux/dma-mapping.h>
#include "cam_debug_util.h"

struct device *cam_pseudo_dev;

static int cam_pseudo_probe(struct platform_device *pdev)
{
	int rc = 0;

	cam_pseudo_dev = &pdev->dev;
	set_dma_ops(cam_pseudo_dev, NULL);
	rc = dma_set_mask(cam_pseudo_dev, DMA_BIT_MASK(64));
	if (rc) {
		CAM_INFO(CAM_SMMU,
			 "Failed set_dma_mask for pseudo-dev %d", rc);
		return rc;
	}
	return 0;
}

static int cam_pseudo_remove(struct platform_device *pdev)
{
	cam_pseudo_dev = NULL;
	return 0;
}

static const struct of_device_id cam_pseudo_dt_match[] = {
	{ .compatible = "qcom,cam-pseudo-dev" },
	{ }
};

MODULE_DEVICE_TABLE(of, cam_pseudo_dt_match);

static struct platform_driver cam_pseudo_driver = {
	.probe = cam_pseudo_probe,
	.remove = cam_pseudo_remove,
	.driver = {
		.name = "cam_pseudo",
		.owner = THIS_MODULE,
		.of_match_table = cam_pseudo_dt_match,
		.suppress_bind_attrs = true,
	},
};
module_platform_driver(cam_pseudo_driver);

MODULE_DESCRIPTION("Camera pseudo driver");
MODULE_LICENSE("GPL v2");
