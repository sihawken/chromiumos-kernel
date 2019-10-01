// SPDX-License-Identifier: GPL-2.0
/*
 * Keyboard backlight LED driver for the Wilco Embedded Controller
 *
 * Copyright 2019 Google LLC
 */

#include "keyboard_leds.h"

#include <linux/device.h>
#include <linux/err.h>
#include <linux/kernel.h>
#include <linux/leds.h>
#include <linux/module.h>
#include <linux/platform_data/wilco-ec.h>
#include <linux/platform_device.h>
#include <linux/slab.h>

#define WILCO_EC_COMMAND_KBBL		0x75
#define WILCO_KBBL_MODE_FLAG_PWM	BIT(1)	/* Set brightness by percent. */

enum kbbl_subcommand {
	WILCO_KBBL_SUBCMD_GET_FEATURES = 0x00,
	WILCO_KBBL_SUBCMD_GET_STATE = 0x01,
	WILCO_KBBL_SUBCMD_SET_STATE = 0x02,
};

/**
 * struct wilco_ec_kbbl_msg - Message to/from EC for keyboard backlight control.
 * @command: Always WILCO_EC_COMMAND_KBBL.
 * @status: Set by EC to 0 on success, 0xFF on failure.
 * @subcmd: One of enum kbbl_subcommand.
 * @mode: Bit flags for used mode, we want to use WILCO_KBBL_MODE_FLAG_PWM.
 * @percent: Brightness in 0-100. Only meaningful in PWM mode.
 */
struct wilco_ec_kbbl_msg {
	u8 command;
	u8 status;
	u8 subcmd;
	u8 reserved3;
	u8 mode;
	u8 reserved5to8[4];
	u8 percent;
	u8 reserved10to15[6];
} __packed;

/* Send a request, get a response, and check that the response is good. */
static int send_kbbl_msg(struct wilco_ec_device *ec,
			 struct wilco_ec_kbbl_msg *request,
			 struct wilco_ec_kbbl_msg *response)
{
	struct wilco_ec_message msg;
	int ret;

	memset(&msg, 0, sizeof(msg));
	msg.type = WILCO_EC_MSG_LEGACY;
	msg.request_data = request;
	msg.request_size = sizeof(*request);
	msg.response_data = response;
	msg.response_size = sizeof(*response);

	ret = wilco_ec_mailbox(ec, &msg);
	if (ret < 0) {
		dev_err(ec->dev, "Failed sending brightness command: %d", ret);
		return ret;
	}

	if (response->status) {
		dev_err(ec->dev,
			"EC reported failure sending brightness command: %d",
			response->status);
		return -EIO;
	}

	return 0;
}

static int set_kbbl(struct wilco_ec_device *ec, enum led_brightness brightness)
{
	struct wilco_ec_kbbl_msg request;
	struct wilco_ec_kbbl_msg response;

	memset(&request, 0, sizeof(request));
	request.command = WILCO_EC_COMMAND_KBBL;
	request.subcmd = WILCO_KBBL_SUBCMD_SET_STATE;
	request.mode = WILCO_KBBL_MODE_FLAG_PWM;
	request.percent = brightness;

	return send_kbbl_msg(ec, &request, &response);
}

int wilco_keyboard_leds_exist(struct wilco_ec_device *ec, bool *exists)
{
	struct wilco_ec_kbbl_msg request;
	struct wilco_ec_kbbl_msg response;
	int err;

	memset(&request, 0, sizeof(request));
	request.command = WILCO_EC_COMMAND_KBBL;
	request.subcmd = WILCO_KBBL_SUBCMD_GET_FEATURES;

	err = send_kbbl_msg(ec, &request, &response);
	if (err)
		return err;

	*exists = response.status != 0xFF;

	return 0;
}
EXPORT_SYMBOL_GPL(wilco_keyboard_leds_exist);

int wilco_keyboard_leds_set(struct led_classdev *cdev,
			    enum led_brightness brightness)
{
	struct wilco_keyboard_leds *wkl =
		container_of(cdev, struct wilco_keyboard_leds, keyboard);
	return set_kbbl(wkl->ec, brightness);
}
EXPORT_SYMBOL_GPL(wilco_keyboard_leds_set);

int wilco_keyboard_init_brightness(struct wilco_ec_device *ec)
{
	struct wilco_ec_kbbl_msg request;
	struct wilco_ec_kbbl_msg response;
	int ret;

	memset(&request, 0, sizeof(request));
	request.command = WILCO_EC_COMMAND_KBBL;
	request.subcmd = WILCO_KBBL_SUBCMD_GET_STATE;

	ret = send_kbbl_msg(ec, &request, &response);
	if (ret < 0)
		return ret;

	if (response.mode & WILCO_KBBL_MODE_FLAG_PWM)
		return response.percent;

	dev_warn(ec->dev, "Keyboard brightness not initialized by BIOS");
	ret = set_kbbl(ec, KBBL_DEFAULT_BRIGHTNESS);
	if (ret < 0)
		return ret;

	return KBBL_DEFAULT_BRIGHTNESS;
}
EXPORT_SYMBOL_GPL(wilco_keyboard_init_brightness);

MODULE_AUTHOR("Nick Crews <ncrews@chromium.org>");
MODULE_DESCRIPTION("Wilco keyboard backlight LED driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:wilco-keyboard-leds");
