// SPDX-License-Identifier: GPL-2 WITH Linux-syscall-note
/*
 * Driver for Chrome OS Recovery via Android Open Accessory
 *
 * (c) 2019 Google LLC (Julius Werner <jwerner@chromium.org>)
 *
 * This driver connects to an Android device via the Android Open Accessory
 * protocol to use it as a USB storage back-end. It is used for system recovery
 * on Chrome OS. The descriptors sent are specific to the Chrome OS Recovery app
 * for Android. The driver is inert unless activated by boot firmware with an
 * explicit kernel command line parameter.
 */

#include <linux/module.h>
#include <linux/printk.h>
#include <linux/usb.h>

#include "initializers.h"

#define DRV_NAME "ums-cros-aoa"

MODULE_DESCRIPTION("Driver for Chrome OS Recovery via Android Open Accessory");
MODULE_AUTHOR("Julius Werner <jwerner@chromium.org>");
MODULE_LICENSE("GPL");

#define AOA_GET_PROTOCOL	51
#define AOA_SET_STRING		52
#define AOA_START		53

#define AOA_STR_MANUFACTURER	0
#define AOA_STR_MODEL		1
#define AOA_STR_DESCRIPTION	2
#define AOA_STR_VERSION		3
#define AOA_STR_URI		4
#define AOA_STR_SERIAL		5

#define CROS_MANUF		"Google"
#define CROS_MODEL		"Chrome OS Recovery"
#define CROS_DESC		"Chrome OS device in Recovery Mode"
#define CROS_VERSION		"1.0"
#define CROS_URI		"https://google.com/chromeos/recovery_android"

static char *bind;
module_param(bind, charp, 0);

static struct usb_device_id cros_aoa_ids[] = {
	{ USB_DEVICE(0, 0) },	/* to be filled out by cros_aoa_init() */
	{ }
};
/* No MODULE_DEVICE_TABLE(). Autoloading doesn't make sense for this module. */

static int set_string(struct usb_device *udev, u16 type, const char *string)
{
	return usb_control_msg(udev, usb_sndctrlpipe(udev, 0), AOA_SET_STRING,
			       USB_DIR_OUT | USB_TYPE_VENDOR | USB_RECIP_DEVICE,
			       0, type, (char *)string, strlen(string) + 1,
			       USB_CTRL_SET_TIMEOUT);
}

static int cros_aoa_probe(struct usb_interface *intf,
			  const struct usb_device_id *id)
{
	int rv;
	u16 aoa_protocol;
	struct usb_device *udev = interface_to_usbdev(intf);

	rv = usb_control_msg(udev, usb_rcvctrlpipe(udev, 0), AOA_GET_PROTOCOL,
			     USB_DIR_IN | USB_TYPE_VENDOR | USB_RECIP_DEVICE,
			     0, 0, &aoa_protocol, sizeof(aoa_protocol),
			     USB_CTRL_GET_TIMEOUT);
	if (rv < 0 && rv != -EPROTO)
		goto fail;
	if (rv != sizeof(aoa_protocol) || aoa_protocol < 1) {
		dev_err(&intf->dev, "bound device does not support AOA?\n");
		rv = -ENODEV;
		goto fail;
	}

	if ((rv = set_string(udev, AOA_STR_MANUFACTURER, CROS_MANUF)) < 0 ||
	    (rv = set_string(udev, AOA_STR_MODEL, CROS_MODEL)) < 0 ||
	    (rv = set_string(udev, AOA_STR_DESCRIPTION, CROS_DESC)) < 0 ||
	    (rv = set_string(udev, AOA_STR_VERSION, CROS_VERSION)) < 0 ||
	    (rv = set_string(udev, AOA_STR_URI, CROS_URI)) < 0)
		goto fail;

	rv = usb_control_msg(udev, usb_sndctrlpipe(udev, 0), AOA_START,
			     USB_DIR_OUT | USB_TYPE_VENDOR | USB_RECIP_DEVICE,
			     0, 0, NULL, 0, USB_CTRL_SET_TIMEOUT);

	if (!rv) {
		dev_info(&intf->dev, "switching to AOA mode\n");
		usb_stor_cros_aoa_bind_busnum = udev->bus->busnum;
		usb_stor_cros_aoa_bind_route = udev->route;
		return 0;
	}

fail:	dev_err(&intf->dev, "probe error %d\n", rv);
	return rv;
}

static void cros_aoa_disconnect(struct usb_interface *intf)
{
	/* nothing to do -- we expect this to happen right after probe() */
}

static struct usb_driver cros_aoa_stub_driver = {
	.name =		DRV_NAME,
	.probe =	cros_aoa_probe,
	.disconnect =	cros_aoa_disconnect,
	.id_table =	cros_aoa_ids,
};

static int __init cros_aoa_init(void)
{
	if (!bind || sscanf(bind, "%hx:%hx", &cros_aoa_ids[0].idVendor,
					     &cros_aoa_ids[0].idProduct) != 2)
		return -ENODEV;
	pr_info(DRV_NAME ": bound to USB device %4x:%4x\n",
		cros_aoa_ids[0].idVendor, cros_aoa_ids[0].idProduct);
	return usb_register(&cros_aoa_stub_driver);
}

static void __exit cros_aoa_exit(void)
{
	usb_deregister(&cros_aoa_stub_driver);
}

module_init(cros_aoa_init);
module_exit(cros_aoa_exit);
