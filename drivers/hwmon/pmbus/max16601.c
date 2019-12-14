// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Hardware monitoring driver for Maxim MAX16601
 *
 * Implementation notes:
 *
 * The datasheet describes monitoring for VCORE and VSA as separate entities.
 * Unfortunately, there is little information how to select VCORE vs. VSA.
 * It appears that the chip may report those on separate I2C addresses
 * (I2C_Addr[VSA] = I2C_Addr[VCORE]+1), but that is just a guess. If so,
 * it would be desirable to report both VCORE and VSA parameters with
 * a single instance of the driver.
 *
 * The chip supports reading per-phase temperatures and per-phase input/output
 * currents. Reporting those values is not currently implemented.
 *
 * The chip reports input current using two separate methods. The input current
 * reported with the standard READ_IIN command is derived from the output
 * current. This method is currently used to report the input current. The chip
 * also supports reading the input current using an input current sense element.
 * Reporting this measurement is not currently implemented.
 *
 * Copyright 2019 Google LLC.
 */

#include <linux/i2c.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>

#include "pmbus.h"

static struct pmbus_driver_info max16601_info = {
	.pages = 1,
	.format[PSC_VOLTAGE_IN] = linear,
	.format[PSC_VOLTAGE_OUT] = vid,
	.vrm_version = vr13,
	.format[PSC_CURRENT_IN] = linear,
	.format[PSC_CURRENT_OUT] = linear,
	.format[PSC_TEMPERATURE] = linear,
	.format[PSC_POWER] = linear,
	.func[0] = PMBUS_HAVE_VIN | PMBUS_HAVE_IIN | PMBUS_HAVE_PIN |
		PMBUS_HAVE_STATUS_INPUT |
		PMBUS_HAVE_VOUT | PMBUS_HAVE_STATUS_VOUT |
		PMBUS_HAVE_IOUT | PMBUS_HAVE_STATUS_IOUT |
		PMBUS_HAVE_TEMP | PMBUS_HAVE_STATUS_TEMP |
		PMBUS_HAVE_POUT,
};

static int max16601_probe(struct i2c_client *client,
			  const struct i2c_device_id *id)
{
	u8 buf[I2C_SMBUS_BLOCK_MAX + 1];
	int ret;

	if (!i2c_check_functionality(client->adapter,
				     I2C_FUNC_SMBUS_READ_BLOCK_DATA))
		return -ENODEV;

	ret = i2c_smbus_read_block_data(client, PMBUS_IC_DEVICE_ID, buf);
	if (ret < 0)
		return -ENODEV;

	/* PMBUS_IC_DEVICE_ID is expected to return "MAX16601y.xx" */
	if (ret < 12 || strncmp(buf, "MAX16601", 8)) {
		buf[ret] = '\0';
		dev_err(&client->dev, "Unsupported chip '%s'\n",
			buf);
		return -ENODEV;
	}

	return pmbus_do_probe(client, id, &max16601_info);
}

static const struct i2c_device_id max16601_id[] = {
	{"max16601", 0},
	{}
};

MODULE_DEVICE_TABLE(i2c, max16601_id);

static struct i2c_driver max16601_driver = {
	.driver = {
		   .name = "max16601",
		   },
	.probe = max16601_probe,
	.remove = pmbus_do_remove,
	.id_table = max16601_id,
};

module_i2c_driver(max16601_driver);

MODULE_AUTHOR("Guenter Roeck <linux@roeck-us.net>");
MODULE_DESCRIPTION("PMBus driver for Maxim MAX16601");
MODULE_LICENSE("GPL");
