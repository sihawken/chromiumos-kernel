/*
 *  Keyboard backlight LED driver for Chrome OS.
 *
 *  Copyright (C) 2012, 2019 Google, Inc.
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
#include <linux/platform_data/wilco-ec.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/string.h>

#include "wilco_ec/keyboard_leds.h"

/* Keyboard LED ACPI Device must be defined in firmware */
#define ACPI_KEYBOARD_BACKLIGHT_ID	"GOOG0002"
#define ACPI_KEYBOARD_BACKLIGHT_DEVICE	"\\_SB.KBLT"
#define ACPI_KEYBOARD_BACKLIGHT_READ	ACPI_KEYBOARD_BACKLIGHT_DEVICE ".KBQC"
#define ACPI_KEYBOARD_BACKLIGHT_WRITE	ACPI_KEYBOARD_BACKLIGHT_DEVICE ".KBCM"

static struct led_classdev cros_default_cdev = {
	.name = "chromeos::kbd_backlight",
	.max_brightness = 100,
	.flags = LED_CORE_SUSPENDRESUME,
};

static void cros_acpi_keyboard_leds_set(struct led_classdev *cdev,
					enum led_brightness brightness)
{
	union acpi_object param;
	struct acpi_object_list input;
	acpi_status status;

	param.type = ACPI_TYPE_INTEGER;
	param.integer.value = brightness;
	input.count = 1;
	input.pointer = &param;

	status = acpi_evaluate_object(NULL, ACPI_KEYBOARD_BACKLIGHT_WRITE,
				      &input, NULL);
	if (ACPI_FAILURE(status))
		dev_err(cdev->dev, "Error setting keyboard LED value: %d\n",
			status);
}

static enum led_brightness
cros_acpi_keyboard_leds_get(struct led_classdev *cdev)
{
	unsigned long long brightness;
	acpi_status status;

	status = acpi_evaluate_integer(NULL, ACPI_KEYBOARD_BACKLIGHT_READ,
				       NULL, &brightness);
	if (ACPI_FAILURE(status)) {
		dev_err(cdev->dev, "Error getting keyboard LED value: %d\n",
			status);
		return -EIO;
	}

	return brightness;
}

static int init_acpi_backend(struct platform_device *pdev,
			     struct led_classdev **cdev_out)
{
	struct led_classdev *cdev;
	acpi_handle handle;
	acpi_status status;

	/* Look for the keyboard LED ACPI Device */
	status = acpi_get_handle(ACPI_ROOT_OBJECT,
				 ACPI_KEYBOARD_BACKLIGHT_DEVICE,
				 &handle);
	if (ACPI_FAILURE(status)) {
		dev_err(&pdev->dev, "Unable to find ACPI device %s: %d\n",
			ACPI_KEYBOARD_BACKLIGHT_DEVICE, status);
		return -ENXIO;
	}

	cdev = kmemdup(&cros_default_cdev, sizeof(*cdev), GFP_KERNEL);
	if (!cdev)
		return -ENOMEM;

	cdev->brightness_set = cros_acpi_keyboard_leds_set;
	cdev->brightness_get = cros_acpi_keyboard_leds_get;
	*cdev_out = cdev;

	return 0;
}

static int init_wilco_ec_backend(struct platform_device *pdev,
				 struct led_classdev **cdev_out)
{
	struct wilco_ec_device *ec = dev_get_drvdata(pdev->dev.parent);
	struct wilco_keyboard_leds *wkl;
	int ret;

	ret = wilco_keyboard_init_brightness(ec);
	if (ret < 0)
		return ret;

	wkl = devm_kzalloc(&pdev->dev, sizeof(*wkl), GFP_KERNEL);
	if (!wkl)
		return -ENOMEM;

	wkl->ec = ec;
	memcpy(&wkl->keyboard, &cros_default_cdev, sizeof(wkl->keyboard));
	wkl->keyboard.brightness_set_blocking = wilco_keyboard_leds_set;
	wkl->keyboard.brightness = ret;
	*cdev_out = &wkl->keyboard;

	return 0;
}

static int keyboard_led_probe(struct platform_device *pdev)
{
	struct led_classdev *cdev;
	const char *parent_dev_name = "";
	int error = -ENODEV;

	if (pdev->dev.parent)
		parent_dev_name = dev_name(pdev->dev.parent);
	if (strstarts(pdev->name, ACPI_KEYBOARD_BACKLIGHT_ID))
		error = init_acpi_backend(pdev, &cdev);
	else if (strstarts(parent_dev_name, ACPI_WILCO_EC_ID))
		error = init_wilco_ec_backend(pdev, &cdev);
	else
		dev_err(&pdev->dev,
			"Could not find a backend: pdev->name=%s parent_dev_name=%s",
			pdev->name, parent_dev_name);
	if (error) {
		dev_err(&pdev->dev, "Failed to initialize keyboard LEDS: %d",
			error);
		return error;
	}

	return devm_led_classdev_register(&pdev->dev, cdev);
}

static const struct acpi_device_id keyboard_led_id[] = {
	{ ACPI_KEYBOARD_BACKLIGHT_ID, 0 },
	{ }
};
MODULE_DEVICE_TABLE(acpi, keyboard_led_id);

static struct platform_driver keyboard_led_driver = {
	.driver		= {
		.name	= "chromeos-keyboard-leds",
		.acpi_match_table = ACPI_PTR(keyboard_led_id),
	},
	.probe		= keyboard_led_probe,
};
module_platform_driver(keyboard_led_driver);

MODULE_AUTHOR("Simon Que <sque@chromium.org>");
MODULE_DESCRIPTION("ChromeOS Keyboard backlight LED Driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:chromeos-keyboard-leds");
