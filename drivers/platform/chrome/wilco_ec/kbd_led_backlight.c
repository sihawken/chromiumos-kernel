// SPDX-License-Identifier: GPL-2.0
/*
 * Keyboard backlight LED driver for the Wilco Embedded Controller
 *
 * Copyright 2019 Google LLC
 *
 * The EC is in charge of controlling the keyboard backlight on
 * the Wilco platform. We expose a standard LED class device at
 * /sys/class/leds/wilco::kbd_backlight. Power Manager normally
 * controls the backlight by writing a percentage in range [0, 100]
 * to the brightness property. This driver is modeled after the
 * standard Chrome OS keyboard backlight driver at
 * drivers/platform/chrome/cros_kbd_led_backlight.c
 *
 * Some Wilco devices do not support a keyboard backlight. This
 * is checked via wilco_ec_keyboard_leds_exist() in the core driver,
 * and a platform_device will only be registered by the core if
 * a backlight is supported.
 *
 * After an EC reset the backlight could be in a non-PWM mode.
 * Earlier in the boot sequence the BIOS should send a command to
 * the EC to set the brightness, so things **should** be set up,
 * but we double check in probe() as we query the initial brightness.
 * If not set up, then we set the brightness to KBBL_DEFAULT_BRIGHTNESS.
 *
 * Since the EC will never change the backlight level of its own accord,
 * we don't need to implement a brightness_get() method.
 */

#include <linux/leds.h>
#include <linux/err.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/platform_data/wilco-ec.h>
#include <linux/platform_device.h>
#include <linux/slab.h>

#define DRV_NAME		"wilco-kbd-backlight"

#define EC_COMMAND_KB_BKLIGHT	0x75
#define KBBL_MODE_PWM		BIT(1)	/* Flag to set brightness by percent */
/* What action do we want the EC to perform? */
enum kbbl_subcommand {
	KBBL_SUBCMD_GET_FEATURES = 0x00,
	KBBL_SUBCMD_GET_STATE = 0x01,
	KBBL_SUBCMD_SET_STATE = 0x02,
};

#define KBBL_DEFAULT_BRIGHTNESS	0

/* The message sent to and received by the EC */
struct wilco_ec_kbbl_msg {
	u8 command;		/* Always EC_COMMAND_KB_BKLIGHT */
	u8 status;		/* Will be set to 0xFF by EC on failure */
	u8 subcmd;		/* One of enum kbbl_subcommand */
	u8 reserved3;
	u8 mode;		/* Always KBBL_MODE_PWM */
	u8 reserved5to8[4];
	u8 percent;
	u8 reserved10to15[6];
} __packed;

struct wilco_keyboard_led_data {
	struct wilco_ec_device *ec;
	struct led_classdev keyboard;
};

/**
 * wilco_ec_keyboard_leds_exist() - Is the keyboad backlight supported?
 * @ec: EC device to query.
 *
 * Return: true if backlight is supported, false if not or if error occurred.
 */
bool wilco_ec_keyboard_leds_exist(struct wilco_ec_device *ec)
{
	struct wilco_ec_kbbl_msg request;
	struct wilco_ec_kbbl_msg response;
	struct wilco_ec_message msg;
	int ret;

	memset(&request, 0, sizeof(request));
	request.command = EC_COMMAND_KB_BKLIGHT;
	request.subcmd = KBBL_SUBCMD_GET_FEATURES;

	memset(&msg, 0, sizeof(msg));
	msg.type = WILCO_EC_MSG_LEGACY;
	msg.request_data = &request;
	msg.request_size = sizeof(request);
	msg.response_data = &response;
	msg.response_size = sizeof(response);

	ret = wilco_ec_mailbox(ec, &msg);
	if (ret < 0) {
		dev_err(ec->dev,
			"Failed checking keyboard backlight support: %d", ret);
		return false;
	}

	return response.status != 0xFF;
}
EXPORT_SYMBOL_GPL(wilco_ec_keyboard_leds_exist);

/* This may sleep because it uses wilco_ec_mailbox() */
static int keyboard_led_set_brightness(struct led_classdev *cdev,
				       enum led_brightness brightness)
{
	struct wilco_ec_kbbl_msg request;
	struct wilco_ec_message msg;
	struct wilco_keyboard_led_data *data;
	int ret;

	memset(&request, 0, sizeof(request));
	request.command = EC_COMMAND_KB_BKLIGHT;
	request.subcmd = KBBL_SUBCMD_SET_STATE;
	request.mode = KBBL_MODE_PWM;
	request.percent = brightness;

	memset(&msg, 0, sizeof(msg));
	msg.type = WILCO_EC_MSG_LEGACY;
	msg.request_data = &request;
	msg.request_size = sizeof(request);
	msg.response_size = 0;

	data = container_of(cdev, struct wilco_keyboard_led_data, keyboard);
	ret = wilco_ec_mailbox(data->ec, &msg);
	if (ret < 0)
		dev_err(cdev->dev, "Failed setting brightness: %d", ret);

	return 0;
}

/*
 * Get the current brightness, ensuring that we are in PWM mode. If not
 * in PWM mode, then the current brightness is meaningless, so set the
 * brightness to KBBL_DEFAULT_BRIGHTNESS.
 *
 * Return: Final brightness of the keyboard, or negative error code on failure.
 */
static int initialize_brightness(struct wilco_keyboard_led_data *data)
{
	struct wilco_ec_kbbl_msg request;
	struct wilco_ec_kbbl_msg response;
	struct wilco_ec_message msg;
	int ret;

	memset(&request, 0, sizeof(request));
	request.command = EC_COMMAND_KB_BKLIGHT;
	request.subcmd = KBBL_SUBCMD_GET_STATE;

	memset(&msg, 0, sizeof(msg));
	msg.type = WILCO_EC_MSG_LEGACY;
	msg.request_data = &request;
	msg.request_size = sizeof(request);
	msg.response_data = &response;
	msg.response_size = sizeof(response);

	ret = wilco_ec_mailbox(data->ec, &msg);
	if (ret < 0) {
		dev_err(data->ec->dev, "Failed getting brightness: %d", ret);
		return ret;
	}

	if (response.mode & KBBL_MODE_PWM)
		return response.percent;

	ret = led_set_brightness_sync(&data->keyboard, KBBL_DEFAULT_BRIGHTNESS);
	if (ret < 0)
		return ret;

	return KBBL_DEFAULT_BRIGHTNESS;
}

static int keyboard_led_probe(struct platform_device *pdev)
{
	struct wilco_ec_device *ec = dev_get_drvdata(pdev->dev.parent);
	struct wilco_keyboard_led_data *data;
	int ret;

	if (!wilco_ec_keyboard_leds_exist(ec))
		return -ENXIO;

	data = devm_kzalloc(&pdev->dev, sizeof(*data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	data->ec = ec;
	/* To be found by Power Manager needs to end in ":kbd_backlight" */
	data->keyboard.name = "wilco::kbd_backlight";
	data->keyboard.max_brightness = 100;
	data->keyboard.flags = LED_CORE_SUSPENDRESUME;
	data->keyboard.brightness_set_blocking = keyboard_led_set_brightness;
	ret = initialize_brightness(data);
	if (ret < 0)
		return ret;
	data->keyboard.brightness = ret;

	ret = devm_led_classdev_register(&pdev->dev, &data->keyboard);
	if (ret)
		return ret;

	return 0;
}

static struct platform_driver keyboard_led_driver = {
	.driver = {
		.name = DRV_NAME,
	},
	.probe = keyboard_led_probe,
};
module_platform_driver(keyboard_led_driver);

MODULE_AUTHOR("Nick Crews <ncrews@chromium.org>");
MODULE_DESCRIPTION("Wilco keyboard backlight LED driver");
MODULE_LICENSE("GPL v2");
MODULE_ALIAS("platform:" DRV_NAME);
