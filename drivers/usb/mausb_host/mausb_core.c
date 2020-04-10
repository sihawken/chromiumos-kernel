// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 - 2020 DisplayLink (UK) Ltd.
 */
#include <linux/in.h>
#include <linux/inet.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/net.h>

#include "hcd.h"
#include "hpal.h"
#include "utils.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("DisplayLink (UK) Ltd.");
MODULE_VERSION(MAUSB_DRIVER_VERSION);

static int mausb_client_connect(const char *value,
				const struct kernel_param *kp)
{
	mausb_pr_info("Version=%s", MAUSB_DRIVER_VERSION);

	return 0;
}

static int mausb_client_disconnect(const char *value,
				   const struct kernel_param *kp)
{
	mausb_pr_info("Version=%s", MAUSB_DRIVER_VERSION);

	return 0;
}

static int mausb_device_connect(const char *value,
				const struct kernel_param *kp)
{
	mausb_pr_info("Version=%s", MAUSB_DRIVER_VERSION);

	return 0;
}

static int mausb_device_disconnect(const char *value,
				   const struct kernel_param *kp)
{
	mausb_pr_info("Version=%s", MAUSB_DRIVER_VERSION);

	return 0;
}

static const struct kernel_param_ops mausb_device_connect_ops = {
	.set = mausb_device_connect
};

static const struct kernel_param_ops mausb_device_disconnect_ops = {
	.set = mausb_device_disconnect
};

static const struct kernel_param_ops mausb_client_connect_ops = {
	.set = mausb_client_connect
};

static const struct kernel_param_ops mausb_client_disconnect_ops = {
	.set = mausb_client_disconnect
};

static int mausb_host_init(void)
{
	int status;

	mausb_pr_info("Module load. Version=%s", MAUSB_DRIVER_VERSION);
	status = mausb_init_hcd();
	if (status < 0)
		goto cleanup;

	status = mausb_register_power_state_listener();
	if (status < 0)
		goto cleanup_hcd;

	status = mausb_create_dev();
	if (status < 0)
		goto unregister_power_state_listener;

	mausb_initialize_mss();

	return 0;

unregister_power_state_listener:
	mausb_unregister_power_state_listener();
cleanup_hcd:
	mausb_deinit_hcd();
cleanup:
	mausb_pr_alert("Failed to load MAUSB module!");
	return status;
}

static void mausb_host_exit(void)
{
	mausb_pr_info("Module unloading started...");
	mausb_unregister_power_state_listener();
	mausb_deinitialize_mss();
	mausb_deinit_hcd();
	mausb_cleanup_dev(1);
	mausb_pr_info("Module unloaded. Version=%s", MAUSB_DRIVER_VERSION);
}

module_init(mausb_host_init);
module_exit(mausb_host_exit);
