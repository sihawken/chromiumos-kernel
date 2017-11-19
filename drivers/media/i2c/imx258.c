/*
 * Copyright (c) 2017 Intel Corporation.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License version
 * 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 */

#include <linux/acpi.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/pm_runtime.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>

#ifndef V4L2_CID_DIGITAL_GAIN
#define V4L2_CID_DIGITAL_GAIN V4L2_CID_GAIN
#endif

/* Chip ID */
#define IMX258_REG_CHIP_ID		0x0016
#define IMX258_CHIP_ID			0x0258

#define IMX_REG_VALUE_08BIT		1
#define IMX_REG_VALUE_16BIT		2
#define IMX_REG_VALUE_24BIT		3
/* imx device structure */
struct imx_device {
	struct v4l2_subdev sd;
	struct media_pad pad;
	struct v4l2_mbus_framefmt format;
	struct camera_sensor_platform_data *platform_data;
	struct mutex mutex; /* serialize sensor's ioctl */
	int fmt_idx;
	int status;
	int streaming;
	int power;
	int run_mode;
	int vt_pix_clk_freq_mhz;
	int fps_index;
	u32 focus;
	u16 sensor_id;			/* Sensor id from registers */
	u16 i2c_id;			/* Sensor id from i2c_device_id */
	u16 coarse_itg;
	u16 fine_itg;
	u16 digital_gain;
	u16 gain;
	u16 pixels_per_line;
	u16 lines_per_frame;
	u8 targetfps;
	u8 fps;
	const struct imx_reg *regs;
	u8 res;
	u8 type;
	u8 sensor_revision;
	u8 *otp_data;
	struct imx_settings *mode_tables;
	struct imx_vcm *vcm_driver;
	struct imx_otp *otp_driver;
	const struct imx_resolution *curr_res_table;
	int entries_curr_table;
	const struct firmware *fw;
	struct imx_reg_addr *reg_addr;
	const struct imx_reg *param_hold;
	const struct imx_reg *param_update;

	/* used for h/b blank tuning */
	struct v4l2_ctrl_handler ctrl_handler;
	struct v4l2_ctrl *pixel_rate;
	struct v4l2_ctrl *h_blank;
	struct v4l2_ctrl *v_blank;
	struct v4l2_ctrl *link_freq;
	struct v4l2_ctrl *h_flip;
	struct v4l2_ctrl *v_flip;

	/* Test pattern control */
	struct v4l2_ctrl *tp_mode;
	struct v4l2_ctrl *tp_r;
	struct v4l2_ctrl *tp_gr;
	struct v4l2_ctrl *tp_gb;
	struct v4l2_ctrl *tp_b;
};

#define to_imx(_sd)	container_of(_sd, struct imx_device, sd)

/* Read registers up to 4 at a time */
static int imx_read_reg(struct imx_device *imx, u16 reg, u32 len, u32 *val)
{
	struct i2c_client *client = v4l2_get_subdevdata(&imx->sd);
	struct i2c_msg msgs[2];
	u8 *data_be_p;
	int ret;
	u32 data_be = 0;
	u16 reg_addr_be = cpu_to_be16(reg);

	if (len > 4)
		return -EINVAL;

	data_be_p = (u8 *)&data_be;
	/* Write register address */
	msgs[0].addr = client->addr;
	msgs[0].flags = 0;
	msgs[0].len = 2;
	msgs[0].buf = (u8 *)&reg_addr_be;

	/* Read data from register */
	msgs[1].addr = client->addr;
	msgs[1].flags = I2C_M_RD;
	msgs[1].len = len;
	msgs[1].buf = &data_be_p[4 - len];

	ret = i2c_transfer(client->adapter, msgs, ARRAY_SIZE(msgs));
	if (ret != ARRAY_SIZE(msgs))
		return -EIO;

	*val = be32_to_cpu(data_be);

	return 0;
}
static int __maybe_unused imx_suspend(struct device *dev)
{
	return 0;
}

static int __maybe_unused imx_resume(struct device *dev)
{
	return 0;
}

/* Verify chip ID */
static int imx_identify_module(struct imx_device *imx)
{
	struct i2c_client *client = v4l2_get_subdevdata(&imx->sd);
	int ret;
	u32 val;

	ret = imx_read_reg(imx, IMX258_REG_CHIP_ID,
			       IMX_REG_VALUE_16BIT, &val);
	if (ret)
		return ret;

	if (val != IMX258_CHIP_ID) {
		dev_err(&client->dev, "chip id mismatch: %x!=%x\n",
			IMX258_CHIP_ID, val);
		return -EIO;
	}

	return 0;
}

static int imx_probe(struct i2c_client *client,
			 const struct i2c_device_id *devid)
{
	struct imx_device *imx258;
	int ret;
	u32 val = 0;

	device_property_read_u32(&client->dev, "clock-frequency", &val);
	if (val != 19200000)
		return -EINVAL;

	imx258 = devm_kzalloc(&client->dev, sizeof(*imx258), GFP_KERNEL);
	if (!imx258)
		return -ENOMEM;

	/* Check module identity */
	ret = imx_identify_module(imx258);
	if (ret) {
		dev_err(&client->dev, "failed to find sensor: %d\n", ret);
		return ret;
	}

	/* Initialize source pad */
	imx258->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_init(&imx258->sd.entity, 1, &imx258->pad, 0);
	if (ret) {
		dev_err(&client->dev, "%s failed:%d\n", __func__, ret);
		goto error_handler_free;
	}

	ret = v4l2_async_register_subdev_sensor_common(&imx258->sd);
	if (ret < 0)
		goto error_media_entity;

	/*
	 * Device is already turned on by i2c-core with ACPI domain PM.
	 * Enable runtime PM and turn off the device.
	 */
	pm_runtime_get_noresume(&client->dev);
	pm_runtime_set_active(&client->dev);
	pm_runtime_enable(&client->dev);
	pm_runtime_put(&client->dev);

	return 0;

error_media_entity:
	media_entity_cleanup(&imx258->sd.entity);

error_handler_free:
	dev_err(&client->dev, "%s failed:%d\n", __func__, ret);

	return ret;
}

static int imx_remove(struct i2c_client *client)
{
	return 0;
}

static const struct i2c_device_id imx_id_table[] = {
	{"imx258", 0},
	{},
};

MODULE_DEVICE_TABLE(i2c, imx_id_table);

static const struct dev_pm_ops imx_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(imx_suspend, imx_resume)
};

#ifdef CONFIG_ACPI
static const struct acpi_device_id imx_acpi_ids[] = {
	{"SONY258A"},
	{ /* sentinel */ }
};

MODULE_DEVICE_TABLE(acpi, imx_acpi_ids);
#endif

static struct i2c_driver imx_i2c_driver = {
	.driver = {
		.name = "imx258",
		.owner = THIS_MODULE,
		.pm = &imx_pm_ops,
		.acpi_match_table = ACPI_PTR(imx_acpi_ids),
	},
	.probe = imx_probe,
	.remove = imx_remove,
	.id_table = imx_id_table,
};

module_i2c_driver(imx_i2c_driver);

MODULE_DESCRIPTION("Sony IMX258 sensor driver");
MODULE_LICENSE("GPL v2");
