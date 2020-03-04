// SPDX-License-Identifier: GPL-2.0
// Copyright (c) 2019 Intel Corporation.

#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/pm_runtime.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>

#define GT9769_VCM_NAME		"gt9769-vcm"
#define GT9769_MAX_FOCUS_POS	1023
/*
 * This sets the minimum granularity for the focus positions.
 * A value of 1 gives maximum accuracy for a desired focus position
 */
#define GT9769_FOCUS_STEPS	1
/*
 * This acts as the minimum granularity of lens movement.
 * Keep this value power of 2, so the control steps can be
 * uniformly adjusted for gradual lens movement, with desired
 * number of control steps.
 */
#define GT9769_CTRL_STEPS	16
#define GT9769_CTRL_DELAY_US	1000

#define GT9769_DAC_MSB	0x03

struct gt9769_reg {
	u8 address;
	u8 val;
};

static const struct gt9769_reg vcm_modes[] = {
	{0x02, 0x02},	/* control mode */
	{0x03, 0x00},	/* DAC_MSB */
	{0x04, 0x00},	/* DAC_LSB */
	{0x06, 0x20},	/* AC0 mode */
	{0x07, 0x10}	/* AAC time */
};

/* gt9769 device structure */
struct gt9769_device {
	struct v4l2_ctrl_handler vcm_hdl;
	struct v4l2_subdev sd;
	u16 current_val;
};

static inline struct gt9769_device *to_gt9769_vcm(struct v4l2_ctrl *ctrl)
{
	return container_of(ctrl->handler, struct gt9769_device, vcm_hdl);
}

static inline struct gt9769_device *sd_to_gt9769_vcm(struct v4l2_subdev *subdev)
{
	return container_of(subdev, struct gt9769_device, sd);
}

static int __gt9769_i2c_write(struct i2c_client *client,
			      const char *buf, u8 count)
{
	int ret;

	ret = i2c_master_send(client, buf, count);
	if (ret < 0)
		return ret;
	if (ret != count)
		return -EIO;

	return 0;
}

static int gt9769_i2c_write8(struct i2c_client *client, u8 reg, u8 val)
{
	u8 buf[2];

	buf[0] = reg;
	buf[1] = val;

	return __gt9769_i2c_write(client, buf, 2);
}

static int gt9769_i2c_write16(struct i2c_client *client, u8 reg, u16 val)
{
	u8 buf[3];

	buf[0] = reg;
	buf[1] = (u8)(val >> 8) & 0xff;
	buf[2] = (u8)(val & 0xff);

	return __gt9769_i2c_write(client, buf, 3);
}

static int gt9769_t_focus_vcm(struct gt9769_device *gt9769_dev, u16 val)
{
	struct i2c_client *client = v4l2_get_subdevdata(&gt9769_dev->sd);

	dev_dbg(&client->dev, "Set new VCM value: %d\n", val);
	gt9769_dev->current_val = val;

	return gt9769_i2c_write16(client, GT9769_DAC_MSB, val);
}

static int gt9769_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct gt9769_device *dev_vcm = to_gt9769_vcm(ctrl);

	if (ctrl->id == V4L2_CID_FOCUS_ABSOLUTE)
		return gt9769_t_focus_vcm(dev_vcm, ctrl->val);

	return -EINVAL;
}

static const struct v4l2_ctrl_ops gt9769_vcm_ctrl_ops = {
	.s_ctrl = gt9769_set_ctrl,
};

static int gt9769_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	int rval;

	rval = pm_runtime_get_sync(sd->dev);
	if (rval < 0) {
		pm_runtime_put_noidle(sd->dev);
		return rval;
	}

	return 0;
}

static int gt9769_close(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	pm_runtime_put(sd->dev);

	return 0;
}

static const struct v4l2_subdev_internal_ops gt9769_int_ops = {
	.open = gt9769_open,
	.close = gt9769_close,
};

static const struct v4l2_subdev_ops gt9769_ops = { };

static void gt9769_subdev_cleanup(struct gt9769_device *gt9769_dev)
{
	v4l2_async_unregister_subdev(&gt9769_dev->sd);
	v4l2_ctrl_handler_free(&gt9769_dev->vcm_hdl);
	media_entity_cleanup(&gt9769_dev->sd.entity);
}

static int gt9769_init_controls(struct gt9769_device *dev_vcm)
{
	struct v4l2_ctrl_handler *hdl = &dev_vcm->vcm_hdl;
	const struct v4l2_ctrl_ops *ops = &gt9769_vcm_ctrl_ops;

	v4l2_ctrl_handler_init(hdl, 1);

	v4l2_ctrl_new_std(hdl, ops, V4L2_CID_FOCUS_ABSOLUTE,
			  0, GT9769_MAX_FOCUS_POS, GT9769_FOCUS_STEPS, 0);

	if (hdl->error)
		dev_err(dev_vcm->sd.dev, "init ctrl error: 0x%x\n",
			hdl->error);
	dev_vcm->sd.ctrl_handler = hdl;

	return hdl->error;
}

static int gt9769_probe(struct i2c_client *client)
{
	struct gt9769_device *gt9769_dev;
	int rval;

	gt9769_dev = devm_kzalloc(&client->dev, sizeof(*gt9769_dev),
				  GFP_KERNEL);
	if (!gt9769_dev)
		return -ENOMEM;

	v4l2_i2c_subdev_init(&gt9769_dev->sd, client, &gt9769_ops);
	gt9769_dev->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	gt9769_dev->sd.internal_ops = &gt9769_int_ops;

	rval = gt9769_init_controls(gt9769_dev);
	if (rval)
		goto err_cleanup;

	rval = media_entity_pads_init(&gt9769_dev->sd.entity, 0, NULL);
	if (rval < 0)
		goto err_cleanup;

	gt9769_dev->sd.entity.function = MEDIA_ENT_F_LENS;

	rval = v4l2_async_register_subdev(&gt9769_dev->sd);
	if (rval < 0)
		goto err_cleanup;

	pm_runtime_set_active(&client->dev);
	pm_runtime_enable(&client->dev);
	pm_runtime_idle(&client->dev);

	dev_dbg(&client->dev, "gt9769 probe successfully\n");

	return 0;

err_cleanup:
	v4l2_ctrl_handler_free(&gt9769_dev->vcm_hdl);
	media_entity_cleanup(&gt9769_dev->sd.entity);

	return rval;
}

static int gt9769_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct gt9769_device *gt9769_dev = sd_to_gt9769_vcm(sd);

	pm_runtime_disable(&client->dev);
	gt9769_subdev_cleanup(gt9769_dev);

	return 0;
}

/*
 * This function sets the vcm position, so it consumes least current
 * The lens position is gradually moved in units of GT9769_CTRL_STEPS,
 * to make the movements smoothly.
 */
static int __maybe_unused gt9769_vcm_suspend(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct gt9769_device *gt9769_dev = sd_to_gt9769_vcm(sd);
	int ret, val;

	for (val = gt9769_dev->current_val & ~(GT9769_CTRL_STEPS - 1);
	     val >= 0; val -= GT9769_CTRL_STEPS) {
		ret = gt9769_i2c_write16(client, GT9769_DAC_MSB, val);
		if (ret)
			dev_err_once(dev, "I2C failure: %d", ret);
		usleep_range(GT9769_CTRL_DELAY_US, GT9769_CTRL_DELAY_US + 10);
	}
	return 0;
}

/*
 * This function sets the vcm position to the value set by the user
 * through v4l2_ctrl_ops s_ctrl handler
 * The lens position is gradually moved in units of GT9769_CTRL_STEPS,
 * to make the movements smoothly.
 */
static int  __maybe_unused gt9769_vcm_resume(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct gt9769_device *gt9769_dev = sd_to_gt9769_vcm(sd);
	int ret, val, i;

	// initialize VCM registers
	for (i = 0; i < ARRAY_SIZE(vcm_modes); i++) {
		ret = gt9769_i2c_write8(client, vcm_modes[i].address,
					vcm_modes[i].val);
		if (ret)
			dev_err(dev, "write reg %d with val %d failed\n",
				vcm_modes[i].address, vcm_modes[i].val);
	}

	for (val = gt9769_dev->current_val % GT9769_CTRL_STEPS;
	     val < gt9769_dev->current_val + GT9769_CTRL_STEPS - 1;
	     val += GT9769_CTRL_STEPS) {
		ret = gt9769_i2c_write16(client, GT9769_DAC_MSB, val);
		if (ret)
			dev_err_ratelimited(dev, "I2C failure: %d", ret);
		usleep_range(GT9769_CTRL_DELAY_US, GT9769_CTRL_DELAY_US + 10);
	}

	return 0;
}

static const struct i2c_device_id gt9769_id_table[] = {
	{ GT9769_VCM_NAME, 0 },
	{ { 0 } }
};
MODULE_DEVICE_TABLE(i2c, gt9769_id_table);

static const struct of_device_id gt9769_of_table[] = {
	{ .compatible = "giantec,gt9769-vcm" },
	{ { 0 } }
};
MODULE_DEVICE_TABLE(of, gt9769_of_table);

static const struct dev_pm_ops gt9769_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(gt9769_vcm_suspend, gt9769_vcm_resume)
	SET_RUNTIME_PM_OPS(gt9769_vcm_suspend, gt9769_vcm_resume, NULL)
};

static struct i2c_driver gt9769_i2c_driver = {
	.driver = {
		.name = GT9769_VCM_NAME,
		.pm = &gt9769_pm_ops,
		.of_match_table = gt9769_of_table,
	},
	.probe_new = gt9769_probe,
	.remove = gt9769_remove,
	.id_table = gt9769_id_table,
};

module_i2c_driver(gt9769_i2c_driver);

MODULE_AUTHOR("Qingwu Zhang <qingwu.zhang@intel.com>");
MODULE_AUTHOR("Tianshu Qiu <tian.shu.qiu@intel.com>");
MODULE_DESCRIPTION("GT9769 VCM driver");
MODULE_LICENSE("GPL v2");
