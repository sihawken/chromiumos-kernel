/*
 * coreboot_table-acpi.c
 *
 * Using ACPI to locate Coreboot table and provide coreboot table access.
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

#include <linux/acpi.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>

#include "coreboot_table.h"

#define COREBOOT_TABLE_ACPI_NAME  "\\CTBL"

static phys_addr_t get_address_from_acpi(acpi_string pathname)
{
	acpi_handle handle;
	unsigned long long addr;

	if (!ACPI_SUCCESS(acpi_get_handle(NULL, pathname, &handle)))
		return 0;

	if (!ACPI_SUCCESS(acpi_evaluate_integer(handle, pathname, NULL, &addr)))
		return 0;

	return addr;
}

static int __init coreboot_table_acpi_init(void)
{
	phys_addr_t phyaddr;
	struct coreboot_table_header __iomem *header = NULL;
	void __iomem *ptr = NULL;

	phyaddr = get_address_from_acpi(COREBOOT_TABLE_ACPI_NAME);
	if (!phyaddr)
		return -ENODEV;

	header = ioremap_cache(phyaddr, sizeof(*header));
	if (header == NULL)
		return -ENOMEM;

	ptr = ioremap_cache(phyaddr,
			header->header_bytes + header->table_bytes);
	iounmap(header);

	if (!ptr)
		return -ENOMEM;

	return coreboot_table_init(ptr);
}

static void __exit coreboot_table_acpi_exit(void)
{
	coreboot_table_exit();
}

module_init(coreboot_table_acpi_init);
module_exit(coreboot_table_acpi_exit);

MODULE_AUTHOR("Google, Inc.");
MODULE_LICENSE("GPL");
