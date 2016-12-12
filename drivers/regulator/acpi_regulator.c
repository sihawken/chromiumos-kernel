/*
 * ACPI helpers for regulator framework
 *
 * Copyright (C) 2011 Texas Instruments, Inc
 * Copyright (C) 2016 Google Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include <linux/device.h>
#include <linux/export.h>
#include <linux/property.h>
#include <linux/regulator/acpi_regulator.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/machine.h>

static void acpi_get_regulation_constraints(struct device *dev,
				struct regulator_init_data *init_data,
				const struct regulator_desc *desc)
{
	struct regulation_constraints *constraints = &init_data->constraints;

	device_property_read_string(dev, "supply-name", &constraints->name);
	constraints->boot_on = device_property_read_bool(dev,
							 "regulator-boot-on");
	constraints->always_on = device_property_read_bool(dev,
							   "regulator-always-on");
	/*
	 * If regulator is not always on, it should be possible to
	 * change status of regulator.
	 */
	if (!constraints->always_on)
		constraints->valid_ops_mask |= REGULATOR_CHANGE_STATUS;
}

/**
 * acpi_get_regulator_init_data - extract regulator_init_data structure info
 * @dev: device requesting for regulator_init_data
 * @desc: regulator description
 *
 * Populates regulator_init_data structure by extracting data from
 * ACPI device node, returns a pointer to the populated structure or
 * NULL if memory alloc fails.
 */
struct regulator_init_data *acpi_get_regulator_init_data(struct device *dev,
					const struct regulator_desc *desc)
{
	struct regulator_init_data *init_data;

	init_data = devm_kzalloc(dev, sizeof(*init_data), GFP_KERNEL);
	if (!init_data)
		return NULL;

	acpi_get_regulation_constraints(dev, init_data, desc);

	return init_data;
}
EXPORT_SYMBOL_GPL(acpi_get_regulator_init_data);
