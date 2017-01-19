/*
 * cros_ec_tbmc - LPC access to the Chrome OS Embedded Controller
 *
 * Copyright (C) 2012-2015 Google, Inc
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * This driver uses the Chrome OS EC byte-level message-based protocol for
 * communicating the keyboard state (which keys are pressed) from a keyboard EC
 * to the AP over some bus (such as i2c, lpc, spi).  The EC does debouncing,
 * but everything else (including deghosting) is done here.  The main
 * motivation for this is to keep the EC firmware as simple as possible, since
 * it cannot be easily upgraded and EC flash/IRAM space is relatively
 * expensive.
 */

#include <linux/acpi.h>
#include <linux/dmi.h>
#include <linux/input.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/printk.h>

#define DRV_NAME "cros_ec_tbmc"
#define ACPI_DRV_NAME "GOOG0006"

static int cros_ec_tbmc_query_switch(struct acpi_device *adev,
				     struct input_dev *idev)
{
	unsigned long long state;
	acpi_status status;

	status = acpi_evaluate_integer(adev->handle, "TBSL", NULL, &state);
	if (ACPI_FAILURE(status))
		return -ENODEV;

	/* input layer checks if event is redundant */
	input_report_switch(idev, SW_TABLET_MODE, state);
	input_sync(idev);

	return 0;
}

static void cros_ec_tbmc_notify(struct acpi_device *adev, u32 event)
{
	cros_ec_tbmc_query_switch(adev, adev->driver_data);
}

static int cros_ec_tbmc_add(struct acpi_device *adev)
{
	struct input_dev *idev;
	struct device *dev = &adev->dev;
	int ret;

	idev = devm_input_allocate_device(dev);
	if (!idev)
		return -ENOMEM;

	idev->name = "Tablet Mode Switch";
	idev->phys = acpi_device_hid(adev);
	__set_bit(EV_REP, idev->evbit);

	idev->id.bustype = BUS_VIRTUAL;
	idev->id.version = 1;
	idev->id.product = 0;
	idev->dev.parent = dev;
	adev->driver_data = idev;

	input_set_capability(idev, EV_SW, SW_TABLET_MODE);
	ret = cros_ec_tbmc_query_switch(adev, idev);
	if (ret) {
		dev_err(dev, "cannot query switches\n");
		return ret;
	}

	ret = input_register_device(idev);
	if (ret) {
		dev_err(dev, "cannot register input device\n");
		return ret;
	}
	cros_ec_tbmc_query_switch(adev, idev);
	return 0;
}

static const struct acpi_device_id cros_ec_tbmc_acpi_device_ids[] = {
	{ ACPI_DRV_NAME, 0 },
	{ }
};
MODULE_DEVICE_TABLE(acpi, cros_ec_tbmc_acpi_device_ids);

static struct dmi_system_id cros_ec_tbmc_dmi_table[] __initdata = {
	{
		.matches = {
			DMI_MATCH(DMI_BIOS_VENDOR, "coreboot"),
			DMI_MATCH(DMI_BIOS_VERSION, "Google_"),
		},
	},
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(dmi, cros_ec_tbmc_dmi_table);

static struct acpi_driver cros_ec_tbmc_driver = {
	.name = DRV_NAME,
	.class = DRV_NAME,
	.ids = cros_ec_tbmc_acpi_device_ids,
	.ops = {
		.add = cros_ec_tbmc_add,
		.notify = cros_ec_tbmc_notify,
	},
};

static int __init cros_ec_tbmc_init(void)
{
	int ret;

	if (!dmi_check_system(cros_ec_tbmc_dmi_table)) {
		pr_err(DRV_NAME ": unsupported system.\n");
		return -ENODEV;
	}

	/* Register the driver */
	ret = acpi_bus_register_driver(&cros_ec_tbmc_driver);
	if (ret) {
		pr_err(DRV_NAME ": can't register driver: %d\n", ret);
		return ret;
	}
	return 0;
}

static void __exit cros_ec_tbmc_exit(void)
{
	acpi_bus_unregister_driver(&cros_ec_tbmc_driver);
}

module_init(cros_ec_tbmc_init);
module_exit(cros_ec_tbmc_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("ChromeOS ACPI tablet switch driver");
