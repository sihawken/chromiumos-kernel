// SPDX-License-Identifier: GPL-2.0
// Copyright (c) 2020 MediaTek Inc.

#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <media/v4l2-async.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-fwnode.h>
#include <media/v4l2-subdev.h>

#define GT9768_NAME				"gt9768"
#define GT9768_MAX_FOCUS_POS			(1024 - 1)


#define GT9768_ID				0xE9
#define GT9768_IC_INFO_REG		0x00

/*
 * This sets the minimum granularity for the focus positions.
 * A value of 1 gives maximum accuracy for a desired focus position
 */
#define GT9768_FOCUS_STEPS			1

/*
 * Ring control and Power control register
 * Bit[1] RING_EN
 * 0: Direct mode
 * 1: AAC mode (ringing control mode)
 * Bit[0] PD
 * 0: Normal operation mode
 * 1: Power down mode
 * GT9768 requires waiting time of Topr after PD reset takes place.
 */
#define GT9768_RING_PD_CONTROL_REG		0x02
#define GT9768_PD_MODE_OFF			0x00
#define GT9768_PD_MODE_EN			BIT(0)
#define GT9768_AAC_MODE_EN			BIT(1)

/*
 * GT9768 separates two registers to control the VCM position.
 * One for MSB value, another is LSB value.
 * DAC_MSB: D[9:8] (ADD: 0x03)
 * DAC_LSB: D[7:0] (ADD: 0x04)
 * D[9:0] DAC data input: positive output current = D[9:0] / 1023 * 100[mA]
 */
#define GT9768_MSB_ADDR				0x03
#define GT9768_LSB_ADDR				0x04
#define GT9768_STATUS_ADDR			0x05

/*
 * AAC mode control & prescale register
 * Bit[7:5] Namely AC[2:0], decide the VCM mode and operation time.
 * 001 AAC2 0.48 x Tvib
 * 010 AAC3 0.70 x Tvib
 * 011 AAC4 0.75 x Tvib
 * 101 AAC8 1.13 x Tvib
 * Bit[2:0] Namely PRESC[2:0], set the internal clock dividing rate as follow.
 * 000 2
 * 001 1
 * 010 1/2
 * 011 1/4
 * 100 8
 * 101 4
 */
#define GT9768_AAC_PRESC_REG			0x06
#define GT9768_AAC_MODE_SEL_MASK		GENMASK(7, 5)
#define GT9768_CLOCK_PRE_SCALE_SEL_MASK		GENMASK(2, 0)

/*
 * VCM period of vibration register
 * Bit[5:0] Defined as VCM rising periodic time (Tvib) together with PRESC[2:0]
 * Tvib = (6.3ms + AACT[5:0] * 0.1ms) * Dividing Rate
 * Dividing Rate is the internal clock dividing rate that is defined at
 * PRESCALE register (ADD: 0x06)
 */
#define GT9768_AAC_TIME_REG			0x07

/*
 * GT9768 requires waiting time (delay time) of t_OPR after power-up,
 * or in the case of PD reset taking place.
 */
#define GT9768_T_OPR_US				1000
#define GT9768_TVIB_MS_BASE10			(64 - 1)
#define GT9768_AAC_MODE_DEFAULT			2
#define GT9768_AAC_TIME_DEFAULT			0x20
#define GT9768_CLOCK_PRE_SCALE_DEFAULT		1

/*
 * This acts as the minimum granularity of lens movement.
 * Keep this value power of 2, so the control steps can be
 * uniformly adjusted for gradual lens movement, with desired
 * number of control steps.
 */
#define GT9768_MOVE_STEPS			16

enum vcm_giantec_reg_desc {
	GT_IC_INFO_REG,
	GT_RING_PD_CONTROL_REG,
	GT_AAC_TIME_REG,
	GT_AAC_PRESC_REG,
	GT_MAX_REG,
};

struct vcm_giantec_of_data {
	unsigned int id;
    unsigned int regs[256];
};

static const char * const gt9768_supply_names[] = {
	"vin",	/* Digital I/O power */
	"vdd",	/* Digital core power */
};

/* gt9768 device structure */
struct gt9768 {
	struct v4l2_subdev sd;

	struct regulator_bulk_data supplies[ARRAY_SIZE(gt9768_supply_names)];

	struct v4l2_ctrl_handler ctrls;
	struct v4l2_ctrl *focus;

	u32 aac_mode;
	u32 aac_timing;
	u32 clock_presc;
	u32 move_delay_us;

	const struct vcm_giantec_of_data *chip;
};

static inline struct gt9768 *sd_to_gt9768(struct v4l2_subdev *subdev)
{
	return container_of(subdev, struct gt9768, sd);
}

struct regval_list {
	u8 reg_num;
	u8 value;
};

struct gt9768_aac_mode_ot_multi {
	u32 aac_mode_enum;
	u32 ot_multi_base100;
};

struct gt9768_clk_presc_dividing_rate {
	u32 clk_presc_enum;
	u32 dividing_rate_base100;
};

static const struct gt9768_aac_mode_ot_multi aac_mode_ot_multi[] = {
	{1,  48},
	{2,  70},
	{3,  75},
	{5, 113},
};

static const struct gt9768_clk_presc_dividing_rate presc_dividing_rate[] = {
	{0, 200},
	{1, 100},
	{2,  50},
	{3,  25},
	{4, 800},
	{5, 400},
};

static u32 gt9768_find_ot_multi(u32 aac_mode_param)
{
	u32 cur_ot_multi_base100 = 70;
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(aac_mode_ot_multi); i++) {
		if (aac_mode_ot_multi[i].aac_mode_enum == aac_mode_param) {
			cur_ot_multi_base100 =
				aac_mode_ot_multi[i].ot_multi_base100;
		}
	}

	return cur_ot_multi_base100;
}

static u32 gt9768_find_dividing_rate(u32 presc_param)
{
	u32 cur_clk_dividing_rate_base100 = 100;
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(presc_dividing_rate); i++) {
		if (presc_dividing_rate[i].clk_presc_enum == presc_param) {
			cur_clk_dividing_rate_base100 =
				presc_dividing_rate[i].dividing_rate_base100;
		}
	}

	return cur_clk_dividing_rate_base100;
}

/*
 * GT9768_AAC_PRESC_REG & GT9768_AAC_TIME_REG determine VCM operation time.
 * For current VCM mode: AAC3, Operation Time would be 0.70 x Tvib.
 * Tvib = (6.3ms + AACT[5:0] * 0.1MS) * Dividing Rate.
 * Below is calculation of the operation delay for each step.
 */
static inline u32 gt9768_cal_move_delay(u32 aac_mode_param, u32 presc_param,
					u32 aac_timing_param)
{
	u32 Tvib_us;
	u32 ot_multi_base100;
	u32 clk_dividing_rate_base100;

	ot_multi_base100 = gt9768_find_ot_multi(aac_mode_param);

	clk_dividing_rate_base100 = gt9768_find_dividing_rate(presc_param);

	Tvib_us = (GT9768_TVIB_MS_BASE10 + aac_timing_param) *
		  clk_dividing_rate_base100;

	return Tvib_us * ot_multi_base100 / 100;
}

static int gt9768_mod_reg(struct gt9768 *gt9768, u8 reg, u8 mask, u8 val)
{
	struct i2c_client *client = v4l2_get_subdevdata(&gt9768->sd);
	int ret;

	ret = i2c_smbus_read_byte_data(client, reg);
	if (ret < 0)
		return ret;

	val = ((unsigned char)ret & ~mask) | (val & mask);

	return i2c_smbus_write_byte_data(client, reg, val);
}

static int gt9768_set_dac(struct gt9768 *gt9768, u16 val)
{
	struct i2c_client *client = v4l2_get_subdevdata(&gt9768->sd);

	/* Write VCM position to registers */
	return i2c_smbus_write_word_swapped(client, GT9768_MSB_ADDR, val);
}

static int gt9768_identify_module(struct gt9768 *gt9768)
{
    int ic_id = 0xff;
	struct i2c_client *client = v4l2_get_subdevdata(&gt9768->sd);

    ic_id = i2c_smbus_read_byte_data(client,
                gt9768->chip->regs[GT_IC_INFO_REG]);
    dev_info(&client->dev, "chip_id: 0x%x", ic_id);
    if (ic_id == gt9768->chip->id)
        dev_info(&client->dev, "gt9768_id OK!");
    else {
        dev_info(&client->dev, "gt9768_id fail!!!");
        return -1;
    }
    return 0;
}

static int gt9768_init(struct gt9768 *gt9768)
{
	struct i2c_client *client = v4l2_get_subdevdata(&gt9768->sd);
	int ret, val;

	ret = gt9768_identify_module(gt9768);
	if (ret < 0)
		return ret;

	/* Reset GT9768_RING_PD_CONTROL_REG to default status 0x00 */
	ret = i2c_smbus_write_byte_data(client,
                	gt9768->chip->regs[GT_RING_PD_CONTROL_REG],
					GT9768_PD_MODE_OFF);
	if (ret < 0)
		return ret;

	/*
	 * DW9769 requires waiting delay time of t_OPR
	 * after PD reset takes place.
	 */
	usleep_range(GT9768_T_OPR_US, GT9768_T_OPR_US + 100);

	/* Set GT9768_RING_PD_CONTROL_REG to GT9768_AAC_MODE_EN(0x01) */
	ret = i2c_smbus_write_byte_data(client,
                	gt9768->chip->regs[GT_RING_PD_CONTROL_REG],
					GT9768_AAC_MODE_EN);
	if (ret < 0)
		return ret;

	/* Set AAC mode */
	ret = gt9768_mod_reg(gt9768, gt9768->chip->regs[GT_AAC_PRESC_REG],
			     GT9768_AAC_MODE_SEL_MASK,
			     gt9768->aac_mode << 5);
	if (ret < 0)
		return ret;

	/* Set clock presc */
	if (gt9768->clock_presc != GT9768_CLOCK_PRE_SCALE_DEFAULT) {
		ret = gt9768_mod_reg(gt9768, gt9768->chip->regs[GT_AAC_PRESC_REG],
				     GT9768_CLOCK_PRE_SCALE_SEL_MASK,
				     gt9768->clock_presc);
		if (ret < 0)
			return ret;
	}

	/* Set AAC Timing */
	if (gt9768->aac_timing != GT9768_AAC_TIME_DEFAULT) {
		ret = i2c_smbus_write_byte_data(client,
                        gt9768->chip->regs[GT_AAC_TIME_REG],
						gt9768->aac_timing);
		if (ret < 0)
			return ret;
	}

	for (val = gt9768->focus->val % GT9768_MOVE_STEPS;
	     val <= gt9768->focus->val;
	     val += GT9768_MOVE_STEPS) {
		ret = gt9768_set_dac(gt9768, val);
		if (ret) {
			dev_err(&client->dev, "I2C failure: %d", ret);
			return ret;
		}
		usleep_range(gt9768->move_delay_us,
			     gt9768->move_delay_us + 1000);
	}

	return 0;
}

static int __maybe_unused gt9768_release(struct gt9768 *gt9768)
{
	struct i2c_client *client = v4l2_get_subdevdata(&gt9768->sd);
	int ret, val;

	val = round_down(gt9768->focus->val, GT9768_MOVE_STEPS);
	for ( ; val >= 0; val -= GT9768_MOVE_STEPS) {
		ret = gt9768_set_dac(gt9768, val);
		if (ret) {
			dev_err(&client->dev, "I2C write fail: %d", ret);
			return ret;
		}
		usleep_range(gt9768->move_delay_us,
			     gt9768->move_delay_us + 1000);
	}

	return 0;
}

static int gt9768_runtime_suspend(struct device *dev)
{
	struct v4l2_subdev *sd = dev_get_drvdata(dev);
	struct gt9768 *gt9768 = sd_to_gt9768(sd);

	dev_info(dev, "--- %s +", __func__);

	gt9768_release(gt9768);
	regulator_bulk_disable(ARRAY_SIZE(gt9768_supply_names),
			       gt9768->supplies);

	dev_info(dev, "--- %s -", __func__);

	return 0;
}

static int gt9768_runtime_resume(struct device *dev)
{
	struct v4l2_subdev *sd = dev_get_drvdata(dev);
	struct gt9768 *gt9768 = sd_to_gt9768(sd);
	int ret;

	dev_info(dev, "--- %s +", __func__);

	ret = regulator_bulk_enable(ARRAY_SIZE(gt9768_supply_names),
				    gt9768->supplies);
	if (ret < 0) {
		dev_err(dev, "failed to enable regulators\n");
		return ret;
	}

	/*
	 * The datasheet refers to t_OPR that needs to be waited before sending
	 * I2C commands after power-up.
	 */
	usleep_range(GT9768_T_OPR_US, GT9768_T_OPR_US + 100);

	ret = gt9768_init(gt9768);
	if (ret < 0)
		goto disable_regulator;

	dev_info(dev, "--- %s -", __func__);

	return 0;

disable_regulator:
	regulator_bulk_disable(ARRAY_SIZE(gt9768_supply_names),
			       gt9768->supplies);

	return ret;
}

static int gt9768_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct gt9768 *gt9768 = container_of(ctrl->handler,
					     struct gt9768, ctrls);
//	struct i2c_client *client = v4l2_get_subdevdata(&gt9768->sd);

	if (ctrl->id == V4L2_CID_FOCUS_ABSOLUTE) {
//		dev_info(&client->dev, "V4L2_CID_FOCUS_ABSOLUTE:%d\n", ctrl->val);
		return gt9768_set_dac(gt9768, ctrl->val);
	}
	return 0;
}

static const struct v4l2_ctrl_ops gt9768_ctrl_ops = {
	.s_ctrl = gt9768_set_ctrl,
};

static int gt9768_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	return pm_runtime_resume_and_get(sd->dev);
}

static int gt9768_close(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	pm_runtime_put(sd->dev);

	return 0;
}

static const struct v4l2_subdev_internal_ops gt9768_int_ops = {
	.open = gt9768_open,
	.close = gt9768_close,
};

static const struct v4l2_subdev_ops gt9768_ops = { };

static int gt9768_init_controls(struct gt9768 *gt9768)
{
	struct v4l2_ctrl_handler *hdl = &gt9768->ctrls;
	const struct v4l2_ctrl_ops *ops = &gt9768_ctrl_ops;

	v4l2_ctrl_handler_init(hdl, 1);

	gt9768->focus = v4l2_ctrl_new_std(hdl, ops, V4L2_CID_FOCUS_ABSOLUTE, 0,
					  GT9768_MAX_FOCUS_POS,
					  GT9768_FOCUS_STEPS, 0);

	if (hdl->error)
		return hdl->error;

	gt9768->sd.ctrl_handler = hdl;

	return 0;
}

static int gt9768_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct gt9768 *gt9768;
	unsigned int i;
	int ret;

	dev_info(dev, "--- %s +", __func__);


	gt9768 = devm_kzalloc(dev, sizeof(*gt9768), GFP_KERNEL);
	if (!gt9768)
		return -ENOMEM;

	/* Initialize subdev */
	v4l2_i2c_subdev_init(&gt9768->sd, client, &gt9768_ops);

	gt9768->chip = of_device_get_match_data(dev);

	gt9768->aac_mode = GT9768_AAC_MODE_DEFAULT;
	gt9768->aac_timing = GT9768_AAC_TIME_DEFAULT;
	gt9768->clock_presc = GT9768_CLOCK_PRE_SCALE_DEFAULT;

	/* Optional indication of AAC mode select */
	fwnode_property_read_u32(dev_fwnode(dev), "giantec,aac-mode",
				 &gt9768->aac_mode);

	/* Optional indication of clock pre-scale select */
	fwnode_property_read_u32(dev_fwnode(dev), "giantec,clock-presc",
				 &gt9768->clock_presc);

	/* Optional indication of AAC Timing */
	fwnode_property_read_u32(dev_fwnode(dev), "giantec,aac-timing",
				 &gt9768->aac_timing);

	gt9768->move_delay_us = gt9768_cal_move_delay(gt9768->aac_mode,
						      gt9768->clock_presc,
						      gt9768->aac_timing);

	for (i = 0; i < ARRAY_SIZE(gt9768_supply_names); i++)
		gt9768->supplies[i].supply = gt9768_supply_names[i];

	ret = devm_regulator_bulk_get(dev, ARRAY_SIZE(gt9768_supply_names),
				      gt9768->supplies);
	if (ret) {
		dev_err(dev, "failed to get regulators\n");
		return ret;
	}

	/* Initialize controls */
	ret = gt9768_init_controls(gt9768);
	if (ret)
		goto err_free_handler;

	/* Initialize subdev */
	gt9768->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	gt9768->sd.internal_ops = &gt9768_int_ops;
	gt9768->sd.entity.function = MEDIA_ENT_F_LENS;

	dev_dbg(&client->dev, "gt9768->sd.name: %s, dev->of_node->name: %s\n",
	        gt9768->sd.name, dev->of_node->name);
	if (V4L2_SUBDEV_NAME_SIZE - strlen(gt9768->sd.name) - 2
	    < strlen(dev->of_node->name)) {
		dev_err(&client->dev,
		        "the string length of (sd.name + of_node->name) is too long.\n");
		return -EINVAL;
	}
	strncat(gt9768->sd.name, " ", 1);
	strncat(gt9768->sd.name, dev->of_node->name,
	        V4L2_SUBDEV_NAME_SIZE - strlen(gt9768->sd.name) - 2);
	dev_dbg(&client->dev, "after: gt9768->sd.name: %s\n", gt9768->sd.name);

	ret = media_entity_pads_init(&gt9768->sd.entity, 0, NULL);
	if (ret < 0)
		goto err_free_handler;

    /*power on and Initialize hw*/
	ret = gt9768_runtime_resume(dev);
	if (ret < 0) {
		dev_err(dev, "failed to power on: %d\n", ret);
		goto err_clean_entity;
	}

    pm_runtime_enable(dev);

	ret = v4l2_async_register_subdev(&gt9768->sd);
	if (ret < 0) {
		dev_err(dev, "failed to register V4L2 subdev: %d", ret);
		goto err_power_off;
	}

	dev_info(dev, "--- %s -", __func__);

	return 0;

err_power_off:
	if (pm_runtime_enabled(dev))
		pm_runtime_disable(dev);
	else
		gt9768_runtime_suspend(dev);
err_clean_entity:
	media_entity_cleanup(&gt9768->sd.entity);
err_free_handler:
	v4l2_ctrl_handler_free(&gt9768->ctrls);

	return ret;
}

static void gt9768_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct gt9768 *gt9768 = sd_to_gt9768(sd);

	v4l2_async_unregister_subdev(&gt9768->sd);
	v4l2_ctrl_handler_free(&gt9768->ctrls);
	media_entity_cleanup(&gt9768->sd.entity);
	pm_runtime_disable(&client->dev);
	if (!pm_runtime_status_suspended(&client->dev))
		gt9768_runtime_suspend(&client->dev);
	pm_runtime_set_suspended(&client->dev);

	return;
}

static const struct vcm_giantec_of_data gt9768_data = {
	.id = GT9768_ID,
    .regs[GT_IC_INFO_REG] = GT9768_IC_INFO_REG,
    .regs[GT_RING_PD_CONTROL_REG] = GT9768_RING_PD_CONTROL_REG,
    .regs[GT_AAC_TIME_REG] = GT9768_AAC_TIME_REG,
    .regs[GT_AAC_PRESC_REG] = GT9768_AAC_PRESC_REG,
};

static const struct of_device_id gt9768_of_table[] = {
    { .compatible = "giantec,gt9768", .data = &gt9768_data},
	{}
};
MODULE_DEVICE_TABLE(of, gt9768_of_table);

static const struct dev_pm_ops gt9768_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(pm_runtime_force_suspend,
				pm_runtime_force_resume)
	SET_RUNTIME_PM_OPS(gt9768_runtime_suspend, gt9768_runtime_resume, NULL)
};

static struct i2c_driver gt9768_i2c_driver = {
	.driver = {
		.name = GT9768_NAME,
		.pm = &gt9768_pm_ops,
		.of_match_table = gt9768_of_table,
	},
	.probe_new  = gt9768_probe,
	.remove = gt9768_remove,
};
module_i2c_driver(gt9768_i2c_driver);

MODULE_AUTHOR("Zhi Mao <zhi.mao@mediatek.com>");
MODULE_DESCRIPTION("GT9768 VCM driver");
MODULE_LICENSE("GPL v2");
