// SPDX-License-Identifier: GPL-2.0
/*
 * HID driver for the ChromeOS anti-snooping sensor (HPS).
 *
 * The driver exposes HPS as a HID device, although currently no input or output
 * reports are supported. Instead, the driver only controls the power state of
 * the sensor, keeping it on only while userspace holds a reference to the HPS
 * HID device.
 *
 * Copyright 2022 Google LLC.
 */

#include <linux/acpi.h>
#include <linux/gpio/consumer.h>
#include <linux/hid.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/pm_runtime.h>

#include "hid-ids.h"

#define HPS_ACPI_ID	"GOOG0020"
#define HPS_PRODUCT_ID	0x20
#define HPS_VERSION	0x100

struct hps_drvdata {
	struct i2c_client *client;
	struct hid_device *hdev;

	struct gpio_desc *enable_gpio;
};

static const char hps_hid_desc[] = {
	0x06, 0x20, 0x00,	/* Usage Page (Biometric) */
	0x09, 0x11,		/* Usage (BiometricHumanPresence) */
	/* Note: no input or output reports currently defined. */
};

static void hps_power_on(struct hps_drvdata *hps)
{
	if (!IS_ERR_OR_NULL(hps->enable_gpio))
		gpiod_set_value_cansleep(hps->enable_gpio, 1);
}

static void hps_power_off(struct hps_drvdata *hps)
{
	if (!IS_ERR_OR_NULL(hps->enable_gpio))
		gpiod_set_value_cansleep(hps->enable_gpio, 0);
}

static int hps_ll_start(struct hid_device *hdev)
{
	/* No-op. */
	return 0;
}

static void hps_ll_stop(struct hid_device *hdev)
{
	/* No-op. */
}

static int hps_ll_open(struct hid_device *hdev)
{
	struct hps_drvdata *hps = hdev->driver_data;
	struct device *dev = &hps->client->dev;
	int ret;

	ret = pm_runtime_get_sync(dev);
	if (ret < 0)
		goto pm_get_fail;
	return 0;

pm_get_fail:
	pm_runtime_put(dev);
	pm_runtime_disable(dev);
	return ret;
}

static void hps_ll_close(struct hid_device *hdev)
{
	struct hps_drvdata *hps = hdev->driver_data;
	struct device *dev = &hps->client->dev;
	int ret;

	ret = pm_runtime_put(dev);
	if (ret < 0)
		goto pm_put_fail;
	return;

pm_put_fail:
	pm_runtime_disable(dev);
}

static int hps_ll_parse(struct hid_device *hdev)
{
	return hid_parse_report(hdev, hps_hid_desc, sizeof(hps_hid_desc));
}

static int hps_ll_raw_request(struct hid_device *hdev,
			      unsigned char reportnum, u8 *buf,
			      size_t count, unsigned char report_type,
			      int reqtype)
{
	/* No operations are currently supported. */
	return -ENODEV;
}

static struct hid_ll_driver hps_ll_driver = {
	.parse = hps_ll_parse,
	.start = hps_ll_start,
	.stop = hps_ll_stop,
	.open = hps_ll_open,
	.close = hps_ll_close,
	.raw_request = hps_ll_raw_request,
};

static void hps_unload(void *drv_data)
{
	struct hps_drvdata *hps = drv_data;

	hps_power_on(hps);
}

static int hps_init_hid_device(struct hps_drvdata *hps)
{
	struct hid_device *hdev;
	int ret = 0;

	hdev = hid_allocate_device();
	if (IS_ERR(hdev))
		return PTR_ERR(hdev);

	strncpy(hdev->name, "HPS", sizeof(hdev->name));
	snprintf(hdev->phys, sizeof(hdev->phys), "%s:%d",
		 hps->client->adapter->name, hps->client->addr);
	hdev->ll_driver = &hps_ll_driver;
	hdev->bus = BUS_I2C;
	hdev->vendor = USB_VENDOR_ID_GOOGLE;
	hdev->product = HPS_PRODUCT_ID;
	hdev->version = HPS_VERSION;
	hdev->driver_data = hps;
	/* TODO: Read serial number */

	ret = hid_add_device(hdev);
	if (ret) {
		hid_err(hdev, "%s: failed adding hid device\n", __func__);
		goto hid_add_device_fail;
	}
	hps->hdev = hdev;
	return ret;

hid_add_device_fail:
	hid_destroy_device(hdev);
	return ret;
}

static int hps_i2c_probe(struct i2c_client *client)
{
	struct hps_drvdata *hps;
	int ret = 0;

	hps = devm_kzalloc(&client->dev, sizeof(struct hps_drvdata), GFP_KERNEL);
	if (!hps)
		return -ENOMEM;

	i2c_set_clientdata(client, hps);
	hps->client = client;
	hps->enable_gpio = devm_gpiod_get(&client->dev, "enable", GPIOD_OUT_HIGH);
	if (IS_ERR(hps->enable_gpio)) {
		ret = PTR_ERR(hps->enable_gpio);
		dev_err(&client->dev, "failed to get enable gpio: %d\n", ret);
		return ret;
	}

	ret = devm_add_action(&client->dev, &hps_unload, hps);
	if (ret) {
		dev_err(&client->dev,
			"failed to install unload action: %d\n", ret);
		return ret;
	}

	ret = hps_init_hid_device(hps);
	if (ret)
		return ret;

	hps_power_off(hps);
	pm_runtime_enable(&client->dev);
	return ret;
}

static int hps_i2c_remove(struct i2c_client *client)
{
	struct hps_drvdata *hps = i2c_get_clientdata(client);

	pm_runtime_disable(&client->dev);
	if (hps->hdev) {
		hid_destroy_device(hps->hdev);
		hps->hdev = NULL;
	}
	return 0;
}

static int hps_suspend(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct hps_drvdata *hps = i2c_get_clientdata(client);

	hps_power_off(hps);
	return 0;
}

static int hps_resume(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct hps_drvdata *hps = i2c_get_clientdata(client);

	hps_power_on(hps);
	return 0;
}

static UNIVERSAL_DEV_PM_OPS(hps_pm_ops, hps_suspend, hps_resume, NULL);

static const struct i2c_device_id hps_i2c_id[] = {
	{ "hps", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, hps_i2c_id);

#ifdef CONFIG_ACPI
static const struct acpi_device_id hps_acpi_id[] = {
	{ HPS_ACPI_ID, 0 },
	{ }
};
MODULE_DEVICE_TABLE(acpi, hps_acpi_id);
#endif /* CONFIG_ACPI */

static struct i2c_driver hps_i2c_driver = {
	.probe_new = hps_i2c_probe,
	.remove = hps_i2c_remove,
	.id_table = hps_i2c_id,
	.driver = {
		.name = "hps",
		.pm = &hps_pm_ops,
#ifdef CONFIG_ACPI
		.acpi_match_table = ACPI_PTR(hps_acpi_id),
#endif
	},
};
module_i2c_driver(hps_i2c_driver);

MODULE_ALIAS("acpi:" HPS_ACPI_ID);
MODULE_AUTHOR("Sami Kyöstilä");
MODULE_DESCRIPTION("Driver for ChromeOS HPS");
MODULE_LICENSE("GPL");
