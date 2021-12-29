// SPDX-License-Identifier: GPL-2.0
// USB interface for ChromeOS Embedded Controller
//
// Copyright (C) 2021 Google, Inc

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/platform_data/cros_ec_commands.h>
#include <linux/platform_data/cros_ec_proto.h>
#include <linux/platform_device.h>
#include <linux/usb.h>

#include "cros_ec.h"

static int cros_ec_pkt_xfer_usb(struct cros_ec_device *ec_dev,
				struct cros_ec_command *ec_msg)
{
}

static int cros_ec_cmd_xfer_usb(struct cros_ec_device *ec_dev,
				struct cros_ec_command *ec_msg)
{
	int len;
	int ret;
	int sndpipe;
	int rcvpipe;
	int actual;
	struct usb_device *usb_dev;

	usb_dev = ec_dev->priv;

	len = cros_ec_prepare_tx(ec_dev, ec_msg);
	dev_dbg(ec_dev->dev, "prepared, len=%d\n", len);

	sndpipe = usb_sndbulkpipe(usb_dev, 0x0);
	rcvpipe = usb_rcvbulkpipe(usb_dev, 0x80);

	/* Transmit phase - send our message */
	ret = usb_bulk_msg(usb_dev, sndpipe, ec_dev->dout, len, &actual, 0);

	/* Get the response */
	if (!ret) {
		ret = usb_bulk_msg(usb_dev, rcvpipe, ec_dev->din, len, &actual, 0);
	} else {
		dev_err(&usb_dev, "%s returned %d\n",
			__func__, ret);
		return ret;
	}

	return ret;
}

static int cros_ec_usb_probe(struct usb_interface *intf, const struct usb_device_id *id)
{
	struct device *dev = &intf->dev;
	struct cros_ec_device *ec_dev;
	struct usb_device *usb_dev = interface_to_usbdev(intf);
	int err;

	ec_dev = devm_kzalloc(dev, sizeof(*ec_dev), GFP_KERNEL);
	if (!ec_dev)
		return -ENOMEM;

	dev_set_drvdata(&intf->dev, ec_dev);
	ec_dev->dev = dev;
	ec_dev->priv = usb_dev;
//	ec_dev->irq = 
	ec_dev->cmd_xfer = cros_ec_cmd_xfer_usb;
	ec_dev->pkt_xfr = cros_ec_pkt_xfer_usb;
	ec_dev->din_size = sizeof(struct ec_host_response) +
			   sizeof(struct ec_response_get_protocol_info);
	ec_dev->dout_size = sizeof(struct ec_host_request);

	err = cros_ec_register(ec_dev);
	if (err) {
		dev_err(dev, "cannot register EC\n");
		return err;
	}

	return 0;
}

static int cros_ec_usb_disconnect(struct usb_interface *intf)
{
	struct cros_ec_device *ec_dev = dev_get_drvdata(&intf->dev);

	return cros_ec_unregister(ec_dev);
}

static const struct usb_device_id cros_ec_usb_id[] = {
	{ USB_DEVIE("cros-ec-usb", 0) },
	{ }
};
MODULE_DEVICE_TABLE(usb, cros_ec_usb_id);

static struct usb_driver cros_ec_driver_usb = {
	.name		= "cros-ec-usb",
	.probe		= cros_ec_usb_probe,
	.disconnect	= cros_ec_usb_disconnect,
	.id_table	= cros_ec_usb_id,
};

module_usb_driver(cros_ec_driver_usb);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("USB interface for ChromeOS Embedded Controller");
