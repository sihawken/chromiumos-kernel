// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright 2020 Google LLC
 */

#include <linux/acpi.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_data/cros_ec_commands.h>
#include <linux/platform_data/cros_ec_proto.h>
#include <linux/platform_data/cros_usbpd_notify.h>
#include <linux/platform_device.h>
#include <linux/usb/pd.h>
#include <linux/usb/typec.h>
#include <linux/usb/typec_altmode.h>
#include <linux/usb/typec_dp.h>
#include <linux/usb/typec_mux.h>
#include <linux/usb/typec_tbt.h>
#include <linux/usb/role.h>

#define DRV_NAME "asurada-typec-switch"

/* TODO(pihsun): Naming of everything is semi-random now. */
/* TODO(pihsun): Error handling of everything. */

struct switch_data;

struct port_data {
	int id;
	struct switch_data *data;
};

struct switch_data {
	struct port_data ports[2];
	struct typec_switch *typec_sw[2];
	struct typec_mux *typec_mux[2];

	struct typec_switch *ori_sw;
	bool attached[2];
	bool has_dp[2];
};

static void asurada_typec_switch_update(struct switch_data *data)
{
	bool p0 = data->attached[0] && data->has_dp[0];
	bool p1 = data->attached[1] && data->has_dp[1];

	/*
	 * TODO(pihsun): What to do if both typec port can do DP? Which one to
	 * prefer?
	 */
	if (p0 && p1)
		// Both port available, do nothing to retain the current one?
		return;
	else if (p0)
		typec_switch_set(data->ori_sw, TYPEC_ORIENTATION_NORMAL);
	else if (p1)
		typec_switch_set(data->ori_sw, TYPEC_ORIENTATION_REVERSE);
	else
		typec_switch_set(data->ori_sw, TYPEC_ORIENTATION_NONE);
}

static int asurada_typec_switch_mux_set(struct typec_mux *mux,
					struct typec_mux_state *state)
{
	struct port_data *data = typec_mux_get_drvdata(mux);

	if (state->alt && state->alt->svid == USB_TYPEC_DP_SID &&
	    state->alt->mode == USB_TYPEC_DP_MODE) {
		data->data->has_dp[data->id] = true;
	} else {
		data->data->has_dp[data->id] = false;
	}
	asurada_typec_switch_update(data->data);

	return 0;
}

static int
asurada_typec_switch_set_orientation(struct typec_switch *sw,
				     enum typec_orientation orientation)
{
	struct port_data *data = typec_switch_get_drvdata(sw);

	data->data->attached[data->id] = orientation != TYPEC_ORIENTATION_NONE;

	asurada_typec_switch_update(data->data);

	return 0;
}

static int asurada_typec_switch_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct fwnode_handle *fwnode;
	u32 port_num;
	struct typec_switch_desc sw_desc = { };
	struct typec_mux_desc mux_desc = { };
	struct switch_data *data;
	int i;
	int ret;

	data = devm_kzalloc(dev, sizeof(*data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;
	platform_set_drvdata(pdev, data);

	for (i = 0; i < 2; i++) {
		data->ports[i].id = i;
		data->ports[i].data = data;
	}

	device_for_each_child_node(dev, fwnode) {
		if (fwnode_property_read_u32(fwnode, "reg", &port_num)) {
			continue;
		}

		if (port_num >= 2) {
			dev_err(dev, "port_num >= 2");
			continue;
		}
		sw_desc.fwnode = fwnode;
		sw_desc.drvdata = &data->ports[port_num];
		sw_desc.name = fwnode_get_name(fwnode);
		sw_desc.set = asurada_typec_switch_set_orientation;

		data->typec_sw[port_num] = typec_switch_register(dev, &sw_desc);
		if (IS_ERR(data->typec_sw)) {
			ret = PTR_ERR(data->typec_sw);
			goto remove_all_ports;
		}

		mux_desc.fwnode = fwnode;
		mux_desc.drvdata = &data->ports[port_num];
		mux_desc.name = fwnode_get_name(fwnode);
		mux_desc.set = asurada_typec_switch_mux_set;

		data->typec_mux[port_num] = typec_mux_register(dev, &mux_desc);
		if (IS_ERR(data->typec_mux)) {
			ret = PTR_ERR(data->typec_mux);
			goto remove_all_ports;
		}
	}

	data->ori_sw = fwnode_typec_switch_get(of_fwnode_handle(dev->of_node));
	if (IS_ERR(data->ori_sw)) {
		ret = PTR_ERR(data->ori_sw);
		goto remove_all_ports;
	}

	return 0;

remove_all_ports:
	for (i = 0; i < 2; i++) {
		typec_switch_unregister(data->typec_sw[i]);
		typec_mux_unregister(data->typec_mux[i]);
	}

	return ret;
}

static int asurada_typec_switch_remove(struct platform_device *pdev){
	int i;
	struct switch_data *data = platform_get_drvdata(pdev);

	typec_switch_put(data->ori_sw);

	for (i = 0; i < 2; i++) {
		typec_switch_unregister(data->typec_sw[i]);
		typec_mux_unregister(data->typec_mux[i]);
	}

	return 0;
}

#ifdef CONFIG_OF
static const struct of_device_id asurada_typec_switch_of_match[] = {
	{ .compatible = "google,asurada-typec-switch", },
	{}
};
MODULE_DEVICE_TABLE(of, asurada_typec_switch_of_match);
#endif

static struct platform_driver asurada_typec_switch_driver = {
	.driver	= {
		.name = DRV_NAME,
		.of_match_table = of_match_ptr(asurada_typec_switch_of_match),
	},
	.probe = asurada_typec_switch_probe,
	.remove = asurada_typec_switch_remove,
};

module_platform_driver(asurada_typec_switch_driver);
