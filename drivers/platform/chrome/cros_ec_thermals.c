// SPDX-License-Identifier: GPL-2.0
/*
 * Thermal sensor driver for ChromeOS Embedded Controller
 *
 * Copyright 2024 Google LLC
 *
 * This driver exports the thermal sensor values reported by EC, and registers
 * that thermal sensor as a thermal zone sensor device. The read thermal data
 * is 1 byte, and the value is in Kelvin with -200 degrees shifted.
 */
#include <linux/list.h>
#include <linux/of.h>
#include <linux/platform_data/cros_ec_commands.h>
#include <linux/platform_data/cros_ec_proto.h>
#include <linux/platform_device.h>
#include <linux/thermal.h>

#define DRV_NAME		"cros-ec-thermals"
#define THERMAL_VAL_OFFSET	200

struct cros_ec_sensor_data {
	struct cros_ec_device *ec_dev;
	struct device *dev;
	uint8_t addr;
	struct thermal_zone_device *tz_dev;
	struct list_head node;
};

struct cros_ec_thermal_data {
	// The stack of thermal sensors created.
	struct list_head sensors;
};

static int ec_get_memmap8(struct cros_ec_device *ec_dev, uint8_t addr,
			  uint8_t *read_value)
{
#ifdef CONFIG_X86
	// TODO: Currently all EC with X86 platform read memmap data with LPC,
	// so we can implement with using LPC driver later.
	read_value = 0;
	return 0;
#else
	struct cros_ec_command *msg;
	struct ec_params_read_memmap *param;
	int ret;

	msg = kzalloc(sizeof(*msg) + sizeof(*param), GFP_KERNEL);
	if (!msg)
		return -ENOMEM;

	msg->command = EC_CMD_READ_MEMMAP;
	msg->insize = 1;
	msg->outsize = sizeof(*param);

	param = (struct ec_params_read_memmap *)msg->data;
	param->offset = addr;
	param->size = 1;

	ret = cros_ec_cmd_xfer_status(ec_dev, msg);
	if (ret < 0)
		goto exit_get_thermal;

	*read_value = msg->data[0];
	ret = 0;

exit_get_thermal:
	kfree(msg);
	return ret;
#endif /* CONFIG_X86 */
}

static int cros_ec_thermal_get_temp(void *tz, int *temp)
{
	struct cros_ec_sensor_data *data = (struct cros_ec_sensor_data *)tz;
	uint8_t raw_value;
	int ret;

	ret = ec_get_memmap8(data->ec_dev, data->addr, &raw_value);
	if (ret) {
		dev_err(data->dev,
			"failed to get temperature from addr 0x(%x): %d",
			data->addr, ret);
		return ret;
	}

	*temp = ((int)raw_value + THERMAL_VAL_OFFSET - 273) * 1000;
	return 0;
}

static const struct thermal_zone_of_device_ops thermal_ops = {
	.get_temp = cros_ec_thermal_get_temp,
};

static int register_thermal_sensor(struct device *dev,
				   struct cros_ec_device *ec_dev,
				   uint8_t thermal_version,
				   struct device_node *child,
				   struct list_head *head)
{
	struct cros_ec_sensor_data *data;
	int ret;
	u32 idx;

	ret = of_property_read_u32(child, "idx", &idx);
	if (ret) {
		dev_err(dev, "failed to get idx field: %d", ret);
		return ret;
	}
	data = devm_kzalloc(dev, sizeof(*data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	data->ec_dev = ec_dev;
	data->dev = dev;
	if (idx >= EC_TEMP_SENSOR_ENTRIES) {
		if (thermal_version < 2) {
			dev_err(dev,
				"sensor idx %d is greater than EC_TEMP_SENSOR_ENTRIES, but EC version (%d) shows it does not support it",
				idx, thermal_version);
			return -ENXIO;
		}

		data->addr = EC_MEMMAP_TEMP_SENSOR_B + idx - EC_TEMP_SENSOR_ENTRIES;
	} else {
		data->addr = idx;
	}

	data->tz_dev = devm_thermal_zone_of_sensor_register(dev, idx, data,
							    &thermal_ops);

	if (IS_ERR(data->tz_dev)) {
		ret = PTR_ERR(data->tz_dev);
		if (ret != -EPROBE_DEFER)
			dev_err(dev,
				"failed to register sensor as thermal sensor: %d",
				ret);
		return ret;
	}

	list_add(&data->node, head);

	return 0;
}

static int cros_ec_thermaldev_probe(struct platform_device *pdev)
{
	struct cros_ec_device *ec_dev = dev_get_drvdata(pdev->dev.parent);
	struct device_node *child;
	struct cros_ec_thermal_data *data;
	uint8_t thermal_version = 0;
	int ret;

	ret = ec_get_memmap8(ec_dev, EC_MEMMAP_THERMAL_VERSION, &thermal_version);
	if (ret)  {
		dev_err(&pdev->dev, "failed to get thermal version: %d", ret);
		return ret;
	}

	data = devm_kzalloc(&pdev->dev, sizeof(*data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;
	INIT_LIST_HEAD(&data->sensors);

	for_each_available_child_of_node(pdev->dev.of_node, child) {
		register_thermal_sensor(&pdev->dev, ec_dev, thermal_version,
					child, &data->sensors);
	}

	dev_set_drvdata(&pdev->dev, data);

	return 0;
}

static int cros_ec_thermaldev_remove(struct platform_device *pdev)
{
	struct cros_ec_thermal_data *data = dev_get_drvdata(&pdev->dev);
	struct cros_ec_sensor_data *iter;

	list_for_each_entry(iter, &data->sensors, node) {
		thermal_zone_of_sensor_unregister(&pdev->dev, iter->tz_dev);
	}

	return 0;
}

static struct platform_driver cros_ec_thermaldev_driver = {
	.driver = {
		.name = DRV_NAME,
	},
	.probe = cros_ec_thermaldev_probe,
	.remove = cros_ec_thermaldev_remove,
};

module_platform_driver(cros_ec_thermaldev_driver);

MODULE_ALIAS("platform:" DRV_NAME);
MODULE_AUTHOR("Sung-Chi, Li <lschyi@chromium.org>");
MODULE_DESCRIPTION("ChromeOS EC Thermal Sensor Driver");
MODULE_LICENSE("GPL");
