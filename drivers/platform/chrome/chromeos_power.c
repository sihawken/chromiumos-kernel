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

extern bool tk_freeze;
extern bool freeze_path;
extern bool freeze_wake_type;
extern unsigned int freeze_timeout_interval;
static unsigned long prev_pmc_counter = 0;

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
/*
 * FIXME: This should eventually call the new PMC driver which
 * exposes the SLP_S0 residency counters. Inlining here for now.
 */
static unsigned long read_PMC_counters(void) {
	void __iomem *regmap = ioremap_nocache(0xfe000000, 0x100);
	unsigned long counter = readl(regmap + 0x13c);
	printk(KERN_ERR "freeze_wake slp_s0_resdency %lu", counter);
	return counter;
}

static int chromeos_power_freeze_enter(struct device *dev)
{
	prev_pmc_counter = read_PMC_counters();
	tk_freeze = 0;
	freeze_path = 1;
	freeze_timeout_interval = 1000;
	return 0;
}

static int chromeos_power_freeze_again(struct device *dev)
{
	unsigned long current_pmc_counter = read_PMC_counters();
	if (!freeze_wake_type) {
		tk_freeze = 0; 		 // remove timer

		if (current_pmc_counter > prev_pmc_counter)
			return 1;       // go back to sleep.
		else {
			log_suspend_abort_reason("slp_s0 residency count is not looking good; aborting!");
			return -1; 	// wake with error
		}
	} else
		tk_freeze = 1;

	return 0; //wake with no error.
}

static int chromeos_power_suspend(struct device *dev)
{
	return 0;
}

static int chromeos_power_resume(struct device *dev)
{
	return 0;
}

#endif
/*
 * FIXME: The new dpm_freeze* callbacks are using the suspend_noirq_list
 * Adding a dummy suspend_noirq in pm_ops to get the device added
 * in the list
 */
const struct dev_pm_ops chromeos_power_pm_ops = {
	.freeze_enter = chromeos_power_freeze_enter,
	.freeze_again = chromeos_power_freeze_again,
	.suspend = chromeos_power_suspend,
	.suspend_noirq = chromeos_power_suspend,
	.resume = chromeos_power_resume,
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
