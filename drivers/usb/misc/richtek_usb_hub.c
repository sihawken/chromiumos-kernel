// SPDX-License-Identifier: GPL-2.0+
/*
 * Onboard richtek hub control
 *
 * Copyright (C) 2020 Ravi Chandra Sadineni <ravisadineni@chromium.org>
 */

/* Standard include files */
#include <linux/module.h>
#include <linux/power_supply.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>
#include <linux/usb.h>

MODULE_AUTHOR("Ravi Chandra Sadineni <ravisadineni@chromium.org>");
MODULE_DESCRIPTION("Onboard Richtek Hub Control");
MODULE_LICENSE("GPL");

#define RICHTEK_VENDOR_ID			0x0bda	/* Richtek */

static const struct usb_device_id rk_hub_id_table[] = {
	{ .idVendor = RICHTEK_VENDOR_ID,
	  .match_flags = USB_DEVICE_ID_MATCH_VENDOR },
	{},
};

MODULE_DEVICE_TABLE(usb, rk_hub_id_table);

struct hub_data {
	struct regulator *vcc;
};

static int hub_probe(struct usb_device *udev)
{
    struct device *dev = &udev->dev;
    struct hub_data *data;

    data = devm_kzalloc(dev, sizeof(*data), GFP_KERNEL);
    if (data == NULL)
		return -ENOMEM;

    data->vcc = devm_regulator_get(dev, "vcc");
    if (IS_ERR(data->vcc))
		return PTR_ERR(data->vcc);

	dev_set_drvdata(&udev->dev, data);
    return 0;
}

static struct usb_device_driver rk_hub_driver = {

	.name	= "richtek-hub-controller",
	.probe		= hub_probe,
    .id_table =	rk_hub_id_table,
	.generic_subclass = 1,
};

static int __init rk_hub_driver_init(void)
{
	return usb_register_device_driver(&rk_hub_driver, THIS_MODULE);
}

static void __exit rk_hub_driver_exit(void)
{
	usb_deregister_device_driver(&rk_hub_driver);
}

module_init(rk_hub_driver_init);
module_exit(rk_hub_driver_exit);
