/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Keyboard backlight LED driver for the Wilco Embedded Controller
 *
 * Copyright 2019 Google LLC
 *
 * Backend for controlling (via the EC) the keyboard backlight LEDs on the Wilco
 * platform.
 *
 * Since the EC will never change the backlight level of its own accord,
 * we don't need to implement a brightness_get() method.
 */

#ifndef WILCO_EC_KEYBOARD_LEDS_H
#define WILCO_EC_KEYBOARD_LEDS_H

#include <linux/leds.h>
#include <linux/platform_data/wilco-ec.h>

#define KBBL_DEFAULT_BRIGHTNESS	0

struct wilco_keyboard_leds {
	struct wilco_ec_device *ec;
	struct led_classdev keyboard;
};

#ifdef CONFIG_WILCO_EC_KBD_BACKLIGHT

/**
 * wilco_ec_keyboard_leds_exist() - Is the keyboard backlight supported?
 * @ec: EC device to query.
 * @exists: Return value to fill in.
 *
 * This may sleep because it uses wilco_ec_mailbox().
 *
 * Return: 0 on success, negative error code on failure.
 */
extern int wilco_keyboard_leds_exist(struct wilco_ec_device *ec, bool *exists);

/**
 * wilco_keyboard_leds_set description() - Sets the keyboard backlight level.
 * @cdev: LED device contained within a valid wilco_keyboard_leds.
 * @brightness: Value in [0,100].
 *
 * This may sleep because it uses wilco_ec_mailbox().
 *
 * Return: 0 on success, negative error code on failure.
 */
extern int wilco_keyboard_leds_set(struct led_classdev *cdev,
				   enum led_brightness brightness);

/**
 * wilco_keyboard_init_brightness() - Initialize the state of the keyboard.
 * @ec: EC device to talk to.
 *
 * Gets the current brightness, ensuring that the BIOS already initialized the
 * backlight to PWM mode. If not in PWM mode, then the current brightness is
 * meaningless, so set the brightness to KBBL_DEFAULT_BRIGHTNESS.
 *
 * This may sleep because it uses wilco_ec_mailbox().
 *
 * Return: Final brightness of the keyboard, or negative error code on failure.
 */
extern int wilco_keyboard_init_brightness(struct wilco_ec_device *ec);

#else
static inline int wilco_keyboard_leds_exist(struct wilco_ec_device *ec,
					    bool *exists)
{
	*exists = false;
	return 0;
}
static inline int
wilco_keyboard_leds_set(struct led_classdev *cdev,
			enum led_brightness brightness) { return -ENODEV; }
static inline int
wilco_keyboard_init_brightness(struct wilco_ec_device *ec) { return -ENODEV; }
#endif

#endif /* WILCO_EC_KEYBOARD_LEDS_H */
