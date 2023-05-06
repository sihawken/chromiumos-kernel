/*
 * HID over I2C Open Firmware Subclass
 *
 * Copyright (c) 2012 Benjamin Tissoires <benjamin.tissoires@gmail.com>
 * Copyright (c) 2012 Ecole Nationale de l'Aviation Civile, France
 * Copyright (c) 2012 Red Hat, Inc
 *
 * This code was forked out of the core code, which was partly based on
 * "USB HID support for Linux":
 *
 *  Copyright (c) 1999 Andreas Gal
 *  Copyright (c) 2000-2005 Vojtech Pavlik <vojtech@suse.cz>
 *  Copyright (c) 2005 Michael Haboustak <mike-@cinci.rr.com> for Concept2, Inc
 *  Copyright (c) 2007-2008 Oliver Neukum
 *  Copyright (c) 2006-2010 Jiri Kosina
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License.  See the file COPYING in the main directory of this archive for
 * more details.
 */

#include <linux/delay.h>
#include <linux/device.h>
#include <linux/i2c.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/pm.h>
#include <linux/regulator/consumer.h>
#include <linux/hid.h>

#include "i2c-hid.h"
#include "ilitek_v3.h"

struct i2c_client *ilits_i2c;
struct i2c_hid_of *ilits_hid_of;
u16 ilits_hid_descriptor_addr = 0;

static int ili_i2c_hid_of_power_up(struct i2chid_ops *ops)
{
	struct i2c_hid_of *ihid_of = container_of(ops, struct i2c_hid_of, ops);
	struct device *dev = &ihid_of->client->dev;
	int ret;

	ret = regulator_bulk_enable(ARRAY_SIZE(ihid_of->supplies),
				    ihid_of->supplies);
	if (ret) {
		dev_warn(dev, "Failed to enable supplies: %d\n", ret);
		return ret;
	}

	if (ihid_of->post_power_delay_ms)
		msleep(ihid_of->post_power_delay_ms);

	return 0;
}

static void ili_i2c_hid_of_power_down(struct i2chid_ops *ops)
{
	struct i2c_hid_of *ihid_of = container_of(ops, struct i2c_hid_of, ops);

	regulator_bulk_disable(ARRAY_SIZE(ihid_of->supplies),
			       ihid_of->supplies);
}

int ili_i2c_hid_input_init(struct hid_device *hid)
{
	struct input_dev *input_dev = input_allocate_device();

	if (ERR_ALLOC_MEM(input_dev) || hid == NULL) {
		ILI_ERR("Failed to allocate touch input device\n");
		input_free_device(input_dev);
		return -EINVAL;
	}

	ILI_INFO("Register touch to input subsystem\n");
	input_set_drvdata(input_dev, hid);

	input_dev->name = HID_TOUCH_INPUT_DEVICE;
	input_dev->phys = hid->phys;
	input_dev->uniq = hid->uniq;
	input_dev->id.bustype = hid->bus;
	input_dev->id.vendor  = hid->vendor;
	input_dev->id.product = hid->product;
	input_dev->id.version = hid->version;
	input_dev->dev.parent = &hid->dev;

	/* Gesture keys register */
	__set_bit(KEY_GESTURE_POWER, input_dev->keybit);
	input_set_capability(input_dev, EV_KEY, KEY_POWER);

	ilits->hid_input = input_dev;

	/* register the input device to input sub-system */
	if (input_register_device(ilits->hid_input) < 0) {
		ILI_ERR("Failed to register touch input device\n");
		input_unregister_device(ilits->hid_input);
		input_free_device(ilits->hid_input);
	}

	ILI_INFO("---- %s ----\n", __func__);
	return 0;
}

struct hid_report *ili_hid_get_report(struct hid_report_enum *report_enum,
		const u8 *data)
{
	struct hid_report *report;
	unsigned int n = 0;	/* Normally report number is 0 */

	/* Device uses numbered reports, data[0] is report number */
	if (report_enum->numbered)
		n = *data;

	report = report_enum->report_id_hash[n];
	if (report == NULL)
		ILI_ERR("undefined report_id %u received\n", n);

	return report;
}

struct hid_report *ili_i2c_hid_get_report(struct hid_report_enum *report_enum, const u8 *data)
{
	struct hid_report *report;
	unsigned int n = 0;	/* Normally report number is 0 */

	/* Device uses numbered reports, data[0] is report number */
	if (report_enum->numbered)
		n = *data;

	report = report_enum->report_id_hash[n];
	if (report == NULL)
		ILI_ERR("undefined report_id %u received\n", n);

	return report;
}

static int ili_i2c_hid_report(u8 *raw_data, int size, struct hid_report *report)
{
	u32 timestamp = 0;
	struct hid_field *field = report->field[0];
	//struct ilitek_pen_info report_pen_info;

	int packet_size = 0;
	int i = 0, ret = 0;
	u8 check_sum = 0;

	packet_size = size - 1;
	
	for( i = I2C_HID_PACKET_ID_IDX ; i < packet_size ; i++ )
	{
		check_sum += raw_data[i];
	}

	check_sum = ((-check_sum) & 0xFF);

	if( raw_data[packet_size] != check_sum )
	{
		ILI_ERR("ILITEK check sum error (%d), packet checksum (%d) !!\n ",check_sum, raw_data[packet_size]);

		ili_hid_ic_cascade_get_pc_latch(DO_I2C_RECOVER);

		return -I2C_HID_REPORT_CHECKSUM_ERROR;
	}

	if (raw_data[I2C_HID_RID_IDX] == I2C_HID_RID && raw_data[I2C_HID_GESTURE_LEN_IDX] == I2C_HID_GESTURE_LEN && 
	    raw_data[I2C_HID_GESTURE_PACKET_ID_IDX] == P5_X_GESTURE_PACKET_ID && raw_data[I2C_HID_GESTURE_TYPE_IDX] == GESTURE_DOUBLECLICK) {
		ILI_INFO("Double Click key event\n");
		input_report_key(ilits->input, KEY_GESTURE_POWER, 1);
		input_sync(ilits->input);
		input_report_key(ilits->input, KEY_GESTURE_POWER, 0);
		input_sync(ilits->input);
		ilits->gcoord->type  = GESTURE_DOUBLECLICK;
		ilits->gcoord->clockwise = 1;
		ILI_INFO("Type = %d, clockwise = %d\n", ilits->gcoord->type, ilits->gcoord->clockwise);
	} else if (raw_data[I2C_HID_CHECK_MP_INT_IDX] == 0xAD) {
		ilits->hid_report_irq = true;
	} else if (raw_data[I2C_HID_RID_IDX] == I2C_HID_PEN_RID) {
		timestamp = (raw_data[I2C_HID_TIME_STAMP_H_IDX] << 8) | raw_data[I2C_HID_TIME_STAMP_L_IDX];
		if (!test_bit(MSC_TIMESTAMP, field->hidinput->input->mscbit)) {
			set_bit(MSC_TIMESTAMP, field->hidinput->input->mscbit);
		}
		input_event(field->hidinput->input, EV_MSC, MSC_TIMESTAMP, timestamp);
	}

	return ret;
}

int ili_i2c_hid_report_handle(struct hid_device *hid, int type, u8 *data, u32 size)
{
	struct hid_report_enum *report_enum;
	struct hid_report *report;
	int ret = 0;

	if (!hid)
		return -HID_NOT_FOUND;

	if (down_trylock(&hid->driver_input_lock))
		return -EBUSY;

	if (!hid->driver) {
		ret = -HID_DEV_NOT_FOUND;
		goto out;
	}
	report_enum = hid->report_enum + type;

	if (!size) {
		ILI_ERR("check sum error, size is 0.\n ");
		ili_hid_ic_cascade_get_pc_latch(DO_I2C_RECOVER);

		ret = -I2C_HID_REPORT_SIZE_ZERO;
		goto out;
	}

	report = ili_i2c_hid_get_report(report_enum, data + 2);

	if (!report) {
		ret = -I2C_HID_REPORT_ERROR;
		goto out;
	}

	ret = ili_i2c_hid_report(data, size, report);
	if (ret < 0) {
		ILI_ERR("ilitek report error.\n");
	}

out:
	up(&hid->driver_input_lock);
	return ret;
}

static int ili_i2c_hid_of_probe(struct i2c_client *client,
			    const struct i2c_device_id *dev_id)
{
	struct device *dev = &client->dev;
	struct i2c_hid_of *ihid_of;
	u16 hid_descriptor_address;
	int ret;
	u32 val;

	ILI_INFO("++++ ili_i2c_hid_of_probe ++++\n");

	ihid_of = devm_kzalloc(&client->dev, sizeof(*ihid_of), GFP_KERNEL);
	if (!ihid_of)
		return -ENOMEM;

	ihid_of->ops.power_up = ili_i2c_hid_of_power_up;
	ihid_of->ops.power_down = ili_i2c_hid_of_power_down;

	ret = of_property_read_u32(dev->of_node, "hid-descr-addr", &val);
	if (ret) {
		dev_err(&client->dev, "HID register address not provided\n");
		return -ENODEV;
	}
	if (val >> 16) {
		dev_err(&client->dev, "Bad HID register address: 0x%08x\n",
			val);
		return -EINVAL;
	}
	hid_descriptor_address = val;

	if (!device_property_read_u32(&client->dev, "post-power-on-delay-ms",
				      &val))
		ihid_of->post_power_delay_ms = val;

	ihid_of->supplies[0].supply = "vdd";
	ihid_of->supplies[1].supply = "vddl";
	ret = devm_regulator_bulk_get(&client->dev,
				      ARRAY_SIZE(ihid_of->supplies),
				      ihid_of->supplies);
	if (ret)
		return ret;

	ilits_i2c = client;
	ilits_hid_of = ihid_of;
	ilits_hid_descriptor_addr = hid_descriptor_address;

	return ilitek_hid_plat_dev_init(client);
}

static const struct of_device_id i2c_hid_of_match[] = {
	{ .compatible = "hid-over-i2c" },
	{},
};
MODULE_DEVICE_TABLE(of, i2c_hid_of_match);

static const struct i2c_device_id i2c_hid_of_id_table[] = {
	{ "hid", 0 },
	{ "hid-over-i2c", 0 },
	{ },
};
MODULE_DEVICE_TABLE(i2c, i2c_hid_of_id_table);

static struct i2c_driver i2c_hid_of_driver = {
	.driver = {
		.name	= "i2c_hid_of_ilitek",
		.pm	= &i2c_hid_core_pm,
		.probe_type = PROBE_PREFER_ASYNCHRONOUS,
		.of_match_table = of_match_ptr(i2c_hid_of_match),
	},

	.probe		= ili_i2c_hid_of_probe,
	.remove		= i2c_hid_core_remove,
	.shutdown	= i2c_hid_core_shutdown,
	.id_table	= i2c_hid_of_id_table,
};

module_i2c_driver(i2c_hid_of_driver);

MODULE_DESCRIPTION("HID over I2C OF driver");
MODULE_AUTHOR("Benjamin Tissoires <benjamin.tissoires@gmail.com>");
MODULE_LICENSE("GPL");
