/*
 *  Onboard hub controller for chromebooks.
 *
 *  Copyright (C) 2020 Google, Inc.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 */

#include <linux/acpi.h>
#include <linux/leds.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/slab.h>

static int hub_probe(struct platform_device *pdev)
{
    pr_err("RAVI::Reached Here")
}

static struct platform_driver hub_driver = {
	.driver		= {
		.name	= "chromeos-usb-hub-controller",
	},
	.probe		= hub_probe,
};
module_platform_driver(hub_driver);

MODULE_DESCRIPTION("Onboard USB hub controller for chromebooks");
MODULE_LICENSE("GPL");
