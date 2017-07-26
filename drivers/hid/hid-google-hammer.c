/*
 *  HID driver for Google Hammer device.
 *
 *  Copyright (c) 2017 Google Inc.
 *  Author: Wei-Ning Huang <wnhuang@google.com>
 */

/*
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the Free
 * Software Foundation; either version 2 of the License, or (at your option)
 * any later version.
 */

#include <linux/hid.h>
#include <linux/leds.h>
#include <linux/module.h>
#include <linux/usb.h>

#include "hid-ids.h"

#define MAX_BRIGHTNESS 100

enum hammer_dev_type {
	HAMMER_KEYBOARD = 0,
	HAMMER_TOUCHPAD,
};

struct hammer_kbd_leds {
	struct led_classdev cdev;
	struct hid_device *hdev;
	struct work_struct work;
	unsigned int brightness;
};

struct hammer_drvdata {
	struct input_dev *input;
	struct hammer_kbd_leds *kbd_backlight;
	enum hammer_dev_type type;
};

static void hammer_kbd_backlight_set(struct led_classdev *led_cdev,
				     enum led_brightness brightness)
{
	struct hammer_kbd_leds *led = container_of(led_cdev,
						   struct hammer_kbd_leds,
						   cdev);
	led->brightness = brightness;
	schedule_work(&led->work);
}

static enum led_brightness hammer_kbd_backlight_get(
	struct led_classdev *led_cdev)
{
	struct hammer_kbd_leds *led = container_of(led_cdev,
						   struct hammer_kbd_leds,
						   cdev);
	return led->brightness;
}

static void hammer_kbd_backlight_work(struct work_struct *work)
{
	struct hammer_kbd_leds *led = container_of(work,
						   struct hammer_kbd_leds,
						   work);
	char buf[2] = { 0, led->brightness };
	int ret;

	ret = hid_hw_output_report(led->hdev, buf, sizeof(buf));
	if (ret < 0)
		hid_err(led->hdev, "failed to set keyboard backlight: %d\n",
			ret);
}

static int hammer_register_leds(struct hid_device *hdev)
{
	int ret;
	struct hammer_drvdata *drvdata = hid_get_drvdata(hdev);

	drvdata->kbd_backlight = devm_kzalloc(&hdev->dev,
					      sizeof(struct hammer_kbd_leds),
					      GFP_KERNEL);
	if (!drvdata->kbd_backlight)
		return -ENOMEM;

	drvdata->kbd_backlight->brightness = 0;
	drvdata->kbd_backlight->hdev = hdev;
	drvdata->kbd_backlight->cdev.name = "hammer::kbd_backlight";
	drvdata->kbd_backlight->cdev.max_brightness = MAX_BRIGHTNESS;
	drvdata->kbd_backlight->cdev.brightness_set = hammer_kbd_backlight_set;
	drvdata->kbd_backlight->cdev.brightness_get = hammer_kbd_backlight_get;
	drvdata->kbd_backlight->cdev.flags = LED_HW_PLUGGABLE;
	INIT_WORK(&drvdata->kbd_backlight->work, hammer_kbd_backlight_work);

	 ret = devm_led_classdev_register(&hdev->dev,
		&drvdata->kbd_backlight->cdev);
	 if (ret < 0)
		 devm_kfree(&hdev->dev, drvdata->kbd_backlight);

	 return ret;
}

static int hammer_input_configured(struct hid_device *hdev,
				   struct hid_input *hi)
{
	struct input_dev *input = hi->input;
	struct hammer_drvdata *drvdata = hid_get_drvdata(hdev);

	if (drvdata->type == HAMMER_KEYBOARD && hammer_register_leds(hdev))
		hid_warn(hdev, "Failed to initialize keyboard backlight.\n");

	drvdata->input = input;

	return 0;
}

static int hammer_probe(struct hid_device *hdev,
		const struct hid_device_id *id)
{
	int ret;
	struct hammer_drvdata *drvdata;
	struct usb_interface *intf = to_usb_interface(hdev->dev.parent);

	drvdata = devm_kzalloc(&hdev->dev, sizeof(*drvdata), GFP_KERNEL);
	if (drvdata == NULL) {
		hid_err(hdev, "Can't alloc hammer driver data.\n");
		return -ENOMEM;
	}

	hid_set_drvdata(hdev, drvdata);

	if (intf->cur_altsetting->desc.bInterfaceProtocol ==
			USB_INTERFACE_PROTOCOL_KEYBOARD) {
		drvdata->type = HAMMER_KEYBOARD;
	} else {
		drvdata->type = HAMMER_TOUCHPAD;
	}

	ret = hid_parse(hdev);
	if (ret) {
		hid_err(hdev, "hammer hid parse failed: %d\n", ret);
		return ret;
	}

	ret = hid_hw_start(hdev, HID_CONNECT_DEFAULT);
	if (ret) {
		hid_err(hdev, "hammer hw start failed: %d\n", ret);
		return ret;
	}

	if (!drvdata->input) {
		hid_err(hdev, "input not registered\n");
		ret = -ENOMEM;
		goto error;
	}

	if (drvdata->type == HAMMER_KEYBOARD) {
		drvdata->input->name = "Hammer Keyboard";
	} else if (drvdata->type == HAMMER_TOUCHPAD) {
		drvdata->input->name = "Hammer Touchpad";
	}

	return 0;

error:
	hid_hw_stop(hdev);
	return ret;
}

static const struct hid_device_id hammer_devices[] = {
	{ HID_USB_DEVICE(USB_VENDOR_ID_GOOGLE, USB_DEVICE_ID_GOOGLE_HAMMER) },
	{ }
};
MODULE_DEVICE_TABLE(hid, hammer_devices);

static struct hid_driver hammer_driver = {
	.name = "hammer",
	.id_table = hammer_devices,
	.probe = hammer_probe,
	.input_configured = hammer_input_configured,
};
module_hid_driver(hammer_driver);

MODULE_LICENSE("GPL");
