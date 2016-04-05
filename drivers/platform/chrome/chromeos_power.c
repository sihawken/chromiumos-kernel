/*
 * Chrome SLP_S0 Signal Assertion Test Driver
 *
 * Copyright (C) 2016, Intel Corporation
 *
 * Authors: Subramony Sesha <subramony.sesha@intel.com>
 *          Archana Patni <archana.patni@intel.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#include <linux/delay.h>
#include <linux/irq.h>
#include <linux/device.h>
#include <linux/interrupt.h>
#include <linux/suspend.h>
#include <linux/reboot.h>
#include <linux/acpi.h>
#include <linux/platform_device.h>
#include <linux/module.h>
#include <linux/wakeup_reason.h>
#include <linux/rtc.h>

static int count = 0;
static unsigned long prev_pmc_counter = 0;
static struct rtc_device *rtc_dev;
#define TEST_FREEZE_SECONDS        5

#define MYNAME "chromeos_power"

static int chromeos_power_probe(struct platform_device *pdev)
{
	return 0;
}

static int chromeos_power_remove(struct platform_device *pdev)
{
	return 0;
}

#ifdef CONFIG_PM_SLEEP
static int check_and_clear_acpi_rtc_wake_status(void)
{
	acpi_status status = AE_OK;
	acpi_event_status rtc_status = ACPI_EVENT_FLAG_DISABLED;

	status = acpi_get_event_status(ACPI_EVENT_RTC, &rtc_status);

	if (ACPI_SUCCESS(status) && (rtc_status & ACPI_EVENT_FLAG_SET)) {
		status = acpi_clear_event(ACPI_EVENT_RTC);

		if (!ACPI_SUCCESS(status))
			printk(KERN_ERR "RTC: clear event failure");

		acpi_disable_event(ACPI_EVENT_RTC, 0);
		return 1;
	}

	return 0;
}

/*
 * FIXME: This should eventually call the new PMC driver which
 * exposes the SLP_S0 residency counters. Inlining here for now.
 */
static unsigned long read_PMC_counters(void) {
	void __iomem *regmap = ioremap_nocache(0xfe000000, 0x100);
	unsigned long counter = readl(regmap + 0x13c);

	return counter;
}

static void chromeos_power_freeze_enter(void)
{
	unsigned long		now;
	struct rtc_wkalrm	alm;
	int			status;
	prev_pmc_counter = read_PMC_counters();
	/*
	 * FIXME: This sets up a new RTC.
	 * It doesn't detect and preserve any existing timers
	*/
	if (rtc_dev) {
		/* this may fail if the RTC hasn't been initialized */
		status = rtc_read_time(rtc_dev, &alm.time);
		if (status < 0) {
			printk(KERN_ERR "rtc_read_time failed %d", status);
			return;
		}
		rtc_tm_to_time(&alm.time, &now);

		memset(&alm, 0, sizeof alm);
		rtc_time_to_tm(now + TEST_FREEZE_SECONDS, &alm.time);
		alm.enabled = true;

		status = rtc_set_alarm(rtc_dev, &alm);
		if (status < 0) {
			printk(KERN_ERR "rtc_set_alarm failed %d", status);
			return;
		}
	}

}

static int chromeos_power_freeze_again(void)
{
	unsigned long current_pmc_counter = read_PMC_counters();

	/*
	 * Clearing of the ACPI RTC WAKE status is not working properly.
	 * Hence using an additional counter to do the check only once.
	 */
	if (check_and_clear_acpi_rtc_wake_status() && count++ < 1) {
		if (current_pmc_counter != prev_pmc_counter ) {
			clear_pending_wakeup_interrupt(acpi_gbl_FADT.sci_interrupt);
			pm_wakeup_clear_last();

			return 1;       // go back to sleep.
		} else {
			log_suspend_abort_reason("slp_s0 residency count is not looking good; aborting!");
			return -1; 	// wake with error
		}
	}

	return 0;
}

static int chromeos_power_suspend(struct device *dev)
{
	count = 0;

	if (!rtc_dev) {
		rtc_dev = rtc_class_open("rtc0");
		if (IS_ERR_OR_NULL(rtc_dev)) {
			rtc_dev = NULL;
			printk(KERN_ERR "RTC may be not registered yet");
		}
	}

	return 0;
}

#endif

static const struct sysfreeze_ops chromeos_power_ops = {
	.enter = chromeos_power_freeze_enter,
	.again = chromeos_power_freeze_again,
};

#endif

const struct dev_pm_ops chromeos_power_pm_ops = {
	.suspend = chromeos_power_suspend,
};

static struct platform_driver chromeos_power_driver = {
	.driver = {
		.name = MYNAME,
		.owner = THIS_MODULE,
		.pm	= &chromeos_power_pm_ops,
	},
	.probe = chromeos_power_probe,
	.remove = chromeos_power_remove,
};

static void do_nothing(struct device *dev)
{
	/* not a physical device */
}

static struct platform_device chromeos_power_device = {
	.name = MYNAME,
	.dev = {
		.release = do_nothing,
	},
};

static int __init chromeos_power_init(void)
{
	int ret;

	/* Register the driver */
	ret = platform_driver_register(&chromeos_power_driver);
	if (ret < 0) {
		pr_warn(MYNAME ": can't register driver: %d\n", ret);
		return ret;
	}

	/* Register the device, and it'll get hooked up automaticaly */
	ret = platform_device_register(&chromeos_power_device);
	if (ret < 0) {
		pr_warn(MYNAME ": can't register device: %d\n", ret);
		platform_driver_unregister(&chromeos_power_driver);
		return ret;
	}
	sysfreeze_set_ops(&chromeos_power_ops);
	return 0;
}

static void __exit chromeos_power_exit(void)
{
	platform_device_unregister(&chromeos_power_device);
	platform_driver_unregister(&chromeos_power_driver);
}

module_init(chromeos_power_init);
module_exit(chromeos_power_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Subramony Sesha <subramony.sesha@intel.com");
MODULE_AUTHOR("Archana Patni <archana.patni@intel.com");
MODULE_DESCRIPTION("Chrome OS Power driver");
