/*
 * Coreboot table access through open firmware.
 *
 * Copyright 2016 Google Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License v2.0 as published by
 * the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/device.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of_address.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>

#include "coreboot_table.h"

static int coreboot_table_of_probe(struct platform_device *pdev)
{
	struct device_node *fw_dn = pdev->dev.of_node;
	void __iomem *ptr;

	ptr = of_iomap(fw_dn, 0);
	of_node_put(fw_dn);
	if (!ptr)
		return -ENOMEM;
	return coreboot_table_init(ptr);
}

static int coreboot_table_of_remove(struct platform_device *pdev)
{
	return coreboot_table_exit();
}

static const struct of_device_id coreboot_of_table[] = {
	{ .compatible = "coreboot" },
	{},
};
MODULE_DEVICE_TABLE(of, coreboot_of_table);

static struct platform_driver coreboot_table_of_driver = {
	.probe = coreboot_table_of_probe,
	.remove = coreboot_table_of_remove,
	.driver = {
		.name = "coreboot_table_of",
		.of_match_table = coreboot_of_table,
	},
};

static int __init platform_coreboot_table_of_init(void)
{
	struct device_node *fw_node;

	fw_node = of_find_node_by_path("/firmware");
	if (fw_node)
		of_platform_populate(fw_node, coreboot_of_table, NULL, NULL);

	platform_driver_register(&coreboot_table_of_driver);

	return 0;
}

module_init(platform_coreboot_table_of_init);

MODULE_AUTHOR("Google, Inc.");
MODULE_LICENSE("GPL");
