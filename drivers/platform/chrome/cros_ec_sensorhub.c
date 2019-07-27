// SPDX-License-Identifier: GPL-2.0
/*
 * Miscellaneous character driver for ChromeOS Embedded Controller
 *
 * Copyright 2014 Google, Inc.
 * Copyright 2019 Google LLC
 *
 * This file is a rework and part of the code is ported from
 * drivers/mfd/cros_ec_dev.c that was originally written by
 * Bill Richardson.
 */

#include <linux/init.h>
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mfd/core.h>
#include <linux/mfd/cros_ec.h>
#include <linux/platform_data/cros_ec_commands.h>
#include <linux/platform_data/cros_ec_proto.h>
#include <linux/platform_device.h>
#include <linux/poll.h>
#include <linux/slab.h>
#include <linux/types.h>
#include <linux/uaccess.h>

#include <linux/platform_data/cros_ec_sensorhub.h>

#define DRV_NAME		"cros-ec-sensorhub"

static int cros_ec_sensors_register(struct device *dev,
		struct cros_ec_sensorhub *sensorhub)
{
	int ret, i, id, sensor_num;
	struct mfd_cell *sensor_cells;
	struct cros_ec_sensor_platform *sensor_platforms;
	int sensor_type[MOTIONSENSE_TYPE_MAX] = { 0 };
	struct cros_ec_command *msg = sensorhub->msg;
	struct cros_ec_dev *ec = sensorhub->ec;

	sensor_num = cros_ec_get_sensor_count(ec);
	if (sensor_num < 0)
		return sensor_num;

	if (sensor_num == 0) {
		dev_err(dev, "Zero sensors reported.\n");
		return -EINVAL;
	}

	msg->version = 1;
	msg->insize = sizeof(struct ec_response_motion_sense);
	msg->outsize = sizeof(struct ec_params_motion_sense);


#if IS_ENABLED(CONFIG_IIO_CROS_EC_SENSORS_RING)
	/*
	 * Allocate 2 extra sensors if lid angle sensor and/or FIFO are needed.
	 */
	sensor_cells = kcalloc(sensor_num + 2, sizeof(struct mfd_cell),
			       GFP_KERNEL);
#else
	/*
	 * Allocate 1 extra sensors if lid angle sensor is needed.
	 */
	sensor_cells = kcalloc(sensor_num + 1, sizeof(struct mfd_cell),
			       GFP_KERNEL);
#endif
	if (!sensor_cells)
		return -ENOMEM;

	sensor_platforms = kcalloc(sensor_num,
				   sizeof(struct cros_ec_sensor_platform),
				   GFP_KERNEL);
	if (!sensor_platforms) {
		ret = -ENOMEM;
		goto error_platforms;
	}

	id = 0;
	for (i = 0; i < sensor_num; i++) {
		sensorhub->params->cmd = MOTIONSENSE_CMD_INFO;
		sensorhub->params->info.sensor_num = i;
		ret = cros_ec_cmd_xfer_status(ec->ec_dev, msg);
		if (ret < 0) {
			dev_warn(dev, "no info for EC sensor %d : %d/%d\n",
				 i, ret, msg->result);
			continue;
		}
		dev_warn(dev, "info for EC sensor %d : %d\n",
				i, sensorhub->resp->info.type);
		switch (sensorhub->resp->info.type) {
		case MOTIONSENSE_TYPE_ACCEL:
			sensor_cells[id].name = "cros-ec-accel";
			break;
		case MOTIONSENSE_TYPE_BARO:
			sensor_cells[id].name = "cros-ec-baro";
			break;
		case MOTIONSENSE_TYPE_GYRO:
			sensor_cells[id].name = "cros-ec-gyro";
			break;
		case MOTIONSENSE_TYPE_MAG:
			sensor_cells[id].name = "cros-ec-mag";
			break;
		case MOTIONSENSE_TYPE_PROX:
			sensor_cells[id].name = "cros-ec-prox";
			break;
		case MOTIONSENSE_TYPE_LIGHT:
			sensor_cells[id].name = "cros-ec-light";
			break;
		case MOTIONSENSE_TYPE_ACTIVITY:
			sensor_cells[id].name = "cros-ec-activity";
			break;
		case MOTIONSENSE_TYPE_SYNC:
			sensor_cells[id].name = "cros-ec-sync";
			break;
		default:
			dev_warn(dev, "unknown type %d\n",
				 sensorhub->resp->info.type);
			continue;
		}
		sensor_platforms[id].sensor_num = i;
		sensor_cells[id].platform_data = &sensor_platforms[id];
		sensor_cells[id].pdata_size =
			sizeof(struct cros_ec_sensor_platform);

		sensor_type[sensorhub->resp->info.type]++;
		id++;
	}

	if (sensor_type[MOTIONSENSE_TYPE_ACCEL] >= 2)
		ec->has_kb_wake_angle = true;

#if IS_ENABLED(CONFIG_IIO_CROS_EC_SENSORS_RING)
	if (cros_ec_check_features(ec, EC_FEATURE_MOTION_SENSE_FIFO)) {
		sensor_cells[id].name = "cros-ec-ring";
		id++;
	}
#endif

	if (cros_ec_check_features(ec,
				EC_FEATURE_REFINED_TABLET_MODE_HYSTERESIS)) {
		sensor_cells[id].name = "cros-ec-lid-angle";
		id++;
	}

	ret = mfd_add_hotplug_devices(dev, sensor_cells, id);
	kfree(sensor_platforms);
error_platforms:
	kfree(sensor_cells);
	return ret;
}

static struct cros_ec_sensor_platform sensor_platforms[] = {
  { .sensor_num = 0 },
  { .sensor_num = 1 },
};

static struct mfd_cell cros_ec_accel_legacy_cells[] = {
	{
		.name = "cros-ec-accel-legacy",
		.platform_data = &sensor_platforms[0],
		.pdata_size = sizeof(struct cros_ec_sensor_platform),
	},
	{
		.name = "cros-ec-accel-legacy",
		.platform_data = &sensor_platforms[1],
		.pdata_size = sizeof(struct cros_ec_sensor_platform),
	},
};

static int cros_ec_sensorhub_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct cros_ec_dev *ec = dev_get_drvdata(dev->parent);
	int ret;
	struct cros_ec_sensorhub *data;
	struct cros_ec_command *msg;

	msg = devm_kzalloc(dev, sizeof(struct cros_ec_command) +
			max((u16)sizeof(struct ec_params_motion_sense),
			    ec->ec_dev->max_response), GFP_KERNEL);
	if (!msg)
		return -ENOMEM;
	msg->command = EC_CMD_MOTION_SENSE_CMD + ec->cmd_offset;

	data = devm_kzalloc(dev, sizeof(struct cros_ec_sensorhub), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	data->dev = dev;
	data->ec = ec;

	mutex_init(&data->cmd_lock);
	data->msg = msg;
	data->params = (struct ec_params_motion_sense *)msg->data;
	data->resp = (struct ec_response_motion_sense *)msg->data;

	dev_set_drvdata(dev, data);

	/* Check whether this EC is a sensor hub. */
	if (cros_ec_check_features(ec, EC_FEATURE_MOTION_SENSE)) {
		ret = cros_ec_sensors_register(dev, data);
	} else {
		/* Workaroud for older EC firmware */
		ec->has_kb_wake_angle = true;
		ret = mfd_add_hotplug_devices(dev,
				cros_ec_accel_legacy_cells,
				ARRAY_SIZE(cros_ec_accel_legacy_cells));
	}
	if (ret) {
		dev_err(dev, "failed to add EC sensors: error %d\n", ret);
		return ret;
	}

	/*
	 * If the EC does not have a FIFO, the sensors will query their data
	 * themselves via sysfs or a software trigger.
	 */
	if (cros_ec_check_features(ec, EC_FEATURE_MOTION_SENSE_FIFO)) {
		ret = cros_ec_sensorhub_ring_add(data);
		/*
		 * The msg and its data is not under the control of the ring handler.
		 */
	}
	return ret;
}

static int cros_ec_sensorhub_remove(struct platform_device *pdev)
{
	struct cros_ec_sensorhub *sensorhub = platform_get_drvdata(pdev);
	struct cros_ec_dev *ec = sensorhub->ec;

	if (cros_ec_check_features(ec, EC_FEATURE_MOTION_SENSE_FIFO))
		cros_ec_sensorhub_ring_remove(sensorhub);
	return 0;
}

/*
 * When the EC is suspending, we must stop sending interrupt,
 * we may use the same interrupt line for waking up the device.
 * Tell the EC to stop sending non-interrupt event on the iio ring.
 */
static int __maybe_unused cros_ec_ring_prepare(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct cros_ec_sensorhub *sensorhub = platform_get_drvdata(pdev);
	struct cros_ec_dev *ec = sensorhub->ec;

	if (cros_ec_check_features(ec, EC_FEATURE_MOTION_SENSE_FIFO))
		return cros_ec_sensorhub_ring_fifo_toggle(sensorhub, false);
	return 0;
}

static void __maybe_unused cros_ec_ring_complete(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct cros_ec_sensorhub *sensorhub = platform_get_drvdata(pdev);
	struct cros_ec_dev *ec = sensorhub->ec;

	if (cros_ec_check_features(ec, EC_FEATURE_MOTION_SENSE_FIFO))
		cros_ec_sensorhub_ring_fifo_toggle(sensorhub, true);
}

#if CONFIG_PM_SLEEP
static const struct dev_pm_ops cros_ec_sensorhub_ring_pm_ops = {
	.prepare = cros_ec_ring_prepare,
	.complete = cros_ec_ring_complete
};
#else
static const struct dev_pm_ops cros_ec_sensorhub_ring_pm_ops = { };
#endif

static struct platform_driver cros_ec_sensorhub_driver = {
	.driver = {
		.name = DRV_NAME,
		.pm = &cros_ec_sensorhub_ring_pm_ops,
	},
	.probe = cros_ec_sensorhub_probe,
	.remove = cros_ec_sensorhub_remove,
};

module_platform_driver(cros_ec_sensorhub_driver);

MODULE_ALIAS("platform:" DRV_NAME);
MODULE_AUTHOR("Gwendal Grignou <gwendal@chromium.org>");
MODULE_DESCRIPTION("ChromeOS EC MEMS Sensor Hub Driver");
MODULE_LICENSE("GPL");

