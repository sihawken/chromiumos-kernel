// SPDX-License-Identifier: GPL-2.0-only
/*
 * ACPI support for int340x thermal drivers
 *
 * Copyright (C) 2014, Intel Corporation
 * Authors: Zhang Rui <rui.zhang@intel.com>
 */
#include <linux/acpi.h>
#include <linux/module.h>
#include "../internal.h"
#define INT3401_DEVICE 0X01
static const struct acpi_device_id elan9050_device_ids[] = {
	{"ELAN9050",0},
	{ },
};
static int elan9050_handler_attach(struct acpi_device *adev,
					const struct acpi_device_id *id)
{
	
	acpi_create_platform_device(adev, NULL);
	return 1;
}
static struct acpi_scan_handler elan9050_handler = {
	.ids = elan9050_device_ids,
	.attach = elan9050_handler_attach,
};
void __init acpi_elan9050_init(void)
{
	acpi_scan_add_handler(&elan9050_handler);
}
