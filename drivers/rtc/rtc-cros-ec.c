/*
 * RTC driver for Chromium OS EC
 *
 * Copyright (c) 2016, Google, Inc
 *
 * Author: Stephen Barber <smbarber@chromium.org>
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 */

#define DEBUG 1

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/of.h>
#include <linux/rtc.h>
#include <linux/slab.h>
#include <linux/mfd/cros_ec.h>
#include <linux/mfd/cros_ec_commands.h>
#include <linux/platform_device.h>

struct cros_ec_rtc {
	struct cros_ec_device *cros_ec;
	struct rtc_device *rtc;
	struct notifier_block notifier;
	bool interrupts_enabled;
};

/* Read the current time from the EC. */
static int cros_ec_rtc_readtime(struct device *dev, struct rtc_time *tm)
{
	struct cros_ec_rtc *cros_ec_rtc = dev_get_drvdata(dev);
	struct cros_ec_device *cros_ec = cros_ec_rtc->cros_ec;
	int ret = 0;
	struct cros_ec_command *msg;
	struct ec_response_rtc *data;

	msg = kzalloc(sizeof(*msg) + sizeof(*data), GFP_KERNEL);
	if (!msg)
		return -ENOMEM;

	msg->version = 0;
	msg->command = EC_CMD_RTC_GET_VALUE;
	msg->insize = sizeof(*data);

	ret = cros_ec_cmd_xfer_status(cros_ec, msg);

	if (ret < 0) {
		dev_warn(dev, "error getting time: %d\n", ret);
		goto cleanup;
	}

	data = (struct ec_response_rtc *)msg->data;

	rtc_time64_to_tm(data->time, tm);
	dev_dbg(dev, "EC current time: %u\n", data->time);

	ret = 0;
cleanup:
	kfree(msg);
	return ret;
}

/* Set the current EC time. */
static int cros_ec_rtc_set_time(struct device *dev, struct rtc_time *tm)
{
	struct cros_ec_rtc *cros_ec_rtc = dev_get_drvdata(dev);
	struct cros_ec_device *cros_ec = cros_ec_rtc->cros_ec;
	int ret = 0;
	struct cros_ec_command *msg;
	struct ec_params_rtc *data;

	msg = kzalloc(sizeof(*msg) + sizeof(*data), GFP_KERNEL);
	if (!msg)
		return -ENOMEM;

	msg->version = 0;
	msg->command = EC_CMD_RTC_SET_VALUE;
	msg->outsize = sizeof(*data);
	data = (struct ec_params_rtc *)msg->data;
	data->time = (u32)rtc_tm_to_time64(tm);

	ret = cros_ec_cmd_xfer_status(cros_ec, msg);

	if (ret < 0) {
		dev_warn(dev, "error setting time: %d\n", ret);
		goto cleanup;
	}

	dev_dbg(dev, "EC time set to %u\n", data->time);

	ret = 0;
cleanup:
	kfree(msg);
	return ret;
}

// TODO(smbarber): uncomment once we have an EC API for this

/* Read alarm time from RTC. */
//static int cros_ec_rtc_readalarm(struct device *dev, struct rtc_wkalrm *alrm)
//{
//	struct cros_ec_rtc *cros_ec_rtc = dev_get_drvdata(dev);
//	struct cros_ec_device *cros_ec = cros_ec_rtc->cros_ec;
//	int ret = 0;
//	struct cros_ec_command *msg;
//	struct ec_response_rtc *data;
//
//	msg = kzalloc(sizeof(*msg) + sizeof(*data), GFP_KERNEL);
//	if (!msg)
//		return -ENOMEM;
//
//	msg->version = 0;
//	msg->command = EC_CMD_RTC_GET_ALARM;
//	msg->insize = sizeof(*data);
//
//	ret = cros_ec_cmd_xfer_status(cros_ec, msg);
//
//	if (ret < 0) {
//		dev_warn(dev, "error getting alarm: %d\n", ret);
//		goto cleanup;
//	}
//
//	data = (struct ec_response_rtc *)msg->data;
//	rtc_time64_to_tm(data->time, &alrm->time);
//
//	dev_dbg(dev, "EC current alarm: %u\n", data->time);
//
//	ret = 0;
//cleanup:
//	kfree(msg);
//	return ret;
//}

/* Set the EC's RTC alarm. */
static int cros_ec_rtc_setalarm(struct device *dev, struct rtc_wkalrm *alrm)
{
	struct cros_ec_rtc *cros_ec_rtc = dev_get_drvdata(dev);
	struct cros_ec_device *cros_ec = cros_ec_rtc->cros_ec;
	int ret = 0;
	struct cros_ec_command *msg;
	struct ec_params_rtc *data_alarm;
	struct ec_response_rtc *data_time;
	time64_t alarm_time;

	msg = kzalloc(sizeof(*msg) + sizeof(*data_alarm), GFP_KERNEL);
	if (!msg)
		return -ENOMEM;

	/* The EC host command for setting the alarm is relative (i.e. 5 seconds
	 * from now) whereas rtc_wkalrm is absolute. Get the current RTC time
	 * first so we can calculate the relative time. */
	msg->version = 0;
	msg->command = EC_CMD_RTC_GET_VALUE;
	msg->insize = sizeof(*data_time);

	ret = cros_ec_cmd_xfer_status(cros_ec, msg);
	data_time = (struct ec_response_rtc *)msg->data;

	if (ret < 0) {
		dev_warn(dev, "error getting time: %d\n", ret);
		goto cleanup;
	}

	msg->version = 0;
	msg->command = EC_CMD_RTC_SET_ALARM;
	msg->outsize = sizeof(*data_alarm);
	msg->insize = 0;
	data_alarm = (struct ec_params_rtc *)msg->data;
	alarm_time = (u32)rtc_tm_to_time64(&alrm->time);

	data_alarm->time = alarm_time - data_time->time;

	cros_ec_rtc->interrupts_enabled = alrm->enabled;

	ret = cros_ec_cmd_xfer_status(cros_ec, msg);

	if (ret < 0) {
		dev_warn(dev, "error setting alarm: %d\n", ret);
		goto cleanup;
	}

	dev_dbg(dev, "alarm time: %u enabled: %u\n", data_alarm->time,
			alrm->enabled);

	ret = 0;
cleanup:
	kfree(msg);
	return ret;
}

static int cros_ec_rtc_alarm_irq_enable(struct device *dev,
				      unsigned int enabled)
{
	struct cros_ec_rtc *cros_ec_rtc = dev_get_drvdata(dev);

	cros_ec_rtc->interrupts_enabled = enabled;

	return 0;
}

static int rtc_cros_ec_event(struct notifier_block *nb,
	unsigned long queued_during_suspend, void *_notify)
{
	struct cros_ec_rtc *cros_ec_rtc;
	struct rtc_device *rtc;
	struct cros_ec_device *cros_ec;
	u32 host_event;

	cros_ec_rtc = container_of(nb, struct cros_ec_rtc, notifier);
	rtc = cros_ec_rtc->rtc;
	cros_ec = cros_ec_rtc->cros_ec;

	host_event = cros_ec_get_host_event(cros_ec);
	if (host_event & EC_HOST_EVENT_MASK(EC_HOST_EVENT_RTC)) {
		if (cros_ec_rtc->interrupts_enabled)
			rtc_update_irq(rtc, 1, RTC_IRQF | RTC_AF);
		return NOTIFY_OK;
	} else {
		return NOTIFY_DONE;
	}
}

static const struct rtc_class_ops cros_ec_rtc_ops = {
	.read_time = cros_ec_rtc_readtime,
	.set_time = cros_ec_rtc_set_time,
	.set_alarm = cros_ec_rtc_setalarm,
	.alarm_irq_enable = cros_ec_rtc_alarm_irq_enable,
};

#ifdef CONFIG_PM_SLEEP
static int cros_ec_rtc_suspend(struct device *dev)
{
	// TODO(smbarber): add implementation once EC has API for resetting
	// alarm
//	struct platform_device *pdev = to_platform_device(dev);
//	struct cros_ec_rtc *cros_ec_rtc = dev_get_drvdata(&pdev->dev);
//
//	if (device_may_wakeup(dev))
//		enable_irq_wake(cros_ec_rtc->irq);

	return 0;
}

static int cros_ec_rtc_resume(struct device *dev)
{
	// TODO(smbarber): add implementation once EC has API for resetting
	// alarm
//	struct platform_device *pdev = to_platform_device(dev);
//	struct cros_ec_rtc *cros_ec_rtc = dev_get_drvdata(&pdev->dev);
//
//	if (device_may_wakeup(dev))
//		disable_irq_wake(cros_ec_rtc->irq);

	return 0;
}
#endif

static SIMPLE_DEV_PM_OPS(cros_ec_rtc_pm_ops,
	cros_ec_rtc_suspend, cros_ec_rtc_resume);

static int cros_ec_rtc_probe(struct platform_device *pdev)
{
	struct cros_ec_device *cros_ec = dev_get_drvdata(pdev->dev.parent);
	struct cros_ec_rtc *cros_ec_rtc;
	struct rtc_time tm;
	int ret;

	cros_ec_rtc = devm_kzalloc(&pdev->dev, sizeof(*cros_ec_rtc), GFP_KERNEL);
	if (cros_ec_rtc == NULL)
		return -ENOMEM;

	platform_set_drvdata(pdev, cros_ec_rtc);
	cros_ec_rtc->cros_ec = cros_ec;

	/* Get initial time and check that it's sane. */
	ret = cros_ec_rtc_readtime(&pdev->dev, &tm);
	if (ret) {
		dev_warn(&pdev->dev, "failed to read RTC time\n");
		goto cleanup;
	}
	ret = rtc_valid_tm(&tm);
	if (ret)
		dev_warn(&pdev->dev, "invalid date/time\n");

	device_init_wakeup(&pdev->dev, 1);

	cros_ec_rtc->rtc = devm_rtc_device_register(&pdev->dev, "cros-ec-rtc",
						  &cros_ec_rtc_ops, THIS_MODULE);
	if (IS_ERR(cros_ec_rtc->rtc)) {
		ret = PTR_ERR(cros_ec_rtc->rtc);
		dev_warn(&pdev->dev, "failed to register rtc device\n");
		goto cleanup;
	}

	/* Get RTC events from the EC. */
	cros_ec_rtc->notifier.notifier_call = rtc_cros_ec_event;
	ret = blocking_notifier_chain_register(&cros_ec->event_notifier,
					       &cros_ec_rtc->notifier);
	if (ret < 0) {
		dev_warn(&pdev->dev, "failed to register notifier\n");
		goto cleanup;
	}

	goto success;
cleanup:
	kfree(cros_ec_rtc);
success:
	return ret;
}

static const struct of_device_id cros_ec_rtc_of_match[] = {
	{ .compatible = "google,cros-ec-rtc", },
	{ /* sentinel */ },
};
MODULE_DEVICE_TABLE(of, cros_ec_spi_of_match);

static struct platform_driver cros_ec_rtc_driver = {
	.probe = cros_ec_rtc_probe,
	.driver = {
		.name = "cros-ec-rtc",
		.of_match_table = of_match_ptr(cros_ec_rtc_of_match),
		.pm = &cros_ec_rtc_pm_ops,
	},
};

module_platform_driver(cros_ec_rtc_driver);

MODULE_DESCRIPTION("RTC driver for Chromium OS ECs");
MODULE_AUTHOR("Stephen Barber <smbarber@chromium.org>");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:cros-ec-rtc");
