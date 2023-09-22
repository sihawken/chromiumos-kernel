// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright 2022 Google LLC
 *
 * This driver provides the ability to configure Type-C muxes and retimers which are controlled by
 * the ChromeOS EC.
 */

#include <linux/acpi.h>
#include <linux/delay.h>
#include <linux/iopoll.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_data/cros_ec_commands.h>
#include <linux/platform_data/cros_ec_proto.h>
#include <linux/platform_device.h>
#include <linux/usb/typec_altmode.h>
#include <linux/usb/typec_dp.h>
#include <linux/usb/typec_mux.h>
#include <linux/usb/typec_retimer.h>

#include <drm/drm_atomic_state_helper.h>
#include <drm/drm_bridge.h>
#include <drm/drm_print.h>

struct cros_typec_dp_bridge {
	struct drm_bridge bridge;
	bool hpd_enabled;
	struct cros_typec_port *active_port;
	size_t num_lanes;
	//DECLARE_BITMAP(possible_ports, EC_USB_PD_MAX_PORTS);
};

#define USBC_LANES_COUNT 4

/* Handles and other relevant data required for each port's switches. */
struct cros_typec_port {
	int port_num;
	struct typec_mux_dev *mode_switch;
	struct typec_retimer *retimer;
	struct cros_typec_dp_bridge *typec_dp_bridge;
	u32 lane_mapping[USBC_LANES_COUNT];
	struct cros_typec_switch_data *sdata;
};

/* Driver-specific data. */
struct cros_typec_switch_data {
	struct device *dev;
	struct cros_ec_device *ec;
	bool typec_cmd_supported;
	struct cros_typec_port *ports[EC_USB_PD_MAX_PORTS];
};

static int cros_typec_cmd_mux_set(struct cros_typec_switch_data *sdata, int port_num, u8 index,
				  u8 state)
{
	struct ec_params_typec_control req = {
		.port = port_num,
		.command = TYPEC_CONTROL_COMMAND_USB_MUX_SET,
		.mux_params = {
			.mux_index = index,
			.mux_flags = state,
		},
	};

	return cros_ec_cmd(sdata->ec, 0, EC_CMD_TYPEC_CONTROL, &req, sizeof(req), NULL, 0);
}

static int cros_typec_get_mux_state(unsigned long mode, struct typec_altmode *alt)
{
	int ret = -EOPNOTSUPP;
	u8 pin_assign;

	if (mode == TYPEC_STATE_SAFE) {
		ret = USB_PD_MUX_SAFE_MODE;
	} else if (mode == TYPEC_STATE_USB) {
		ret = USB_PD_MUX_USB_ENABLED;
	} else if (alt && alt->svid == USB_TYPEC_DP_SID) {
		ret = USB_PD_MUX_DP_ENABLED;
		pin_assign = mode - TYPEC_STATE_MODAL;
		if (pin_assign & DP_PIN_ASSIGN_D)
			ret |= USB_PD_MUX_USB_ENABLED;
	}

	return ret;
}

static int cros_typec_send_clear_event(struct cros_typec_switch_data *sdata, int port_num,
				       u32 events_mask)
{
	struct ec_params_typec_control req = {
		.port = port_num,
		.command = TYPEC_CONTROL_COMMAND_CLEAR_EVENTS,
		.clear_events_mask = events_mask,
	};

	return cros_ec_cmd(sdata->ec, 0, EC_CMD_TYPEC_CONTROL, &req, sizeof(req), NULL, 0);
}

static bool cros_typec_check_event(struct cros_typec_switch_data *sdata, int port_num, u32 mask)
{
	struct ec_response_typec_status resp;
	struct ec_params_typec_status req = {
		.port = port_num,
	};
	int ret;

	ret = cros_ec_cmd(sdata->ec, 0, EC_CMD_TYPEC_STATUS, &req, sizeof(req),
			  &resp, sizeof(resp));
	if (ret < 0) {
		dev_warn(sdata->dev, "EC_CMD_TYPEC_STATUS failed for port: %d\n", port_num);
		return false;
	}

	if (resp.events & mask)
		return true;

	return false;
}

/*
 * The ChromeOS EC treats both mode-switches and retimers as "muxes" for the purposes of the
 * host command API. This common function configures and verifies the retimer/mode-switch
 * according to the provided setting.
 */
static int cros_typec_configure_mux(struct cros_typec_switch_data *sdata, int port_num, int index,
				    unsigned long mode, struct typec_altmode *alt)
{
	u32 event_mask;
	u8 mux_state;
	int ret;

	ret = cros_typec_get_mux_state(mode, alt);
	if (ret < 0)
		return ret;
	mux_state = (u8)ret;

	/* Clear any old mux set done event. */
	if (index == 0)
		event_mask = PD_STATUS_EVENT_MUX_0_SET_DONE;
	else
		event_mask = PD_STATUS_EVENT_MUX_1_SET_DONE;

	ret = cros_typec_send_clear_event(sdata, port_num, event_mask);
	if (ret < 0)
		return ret;

	/* Send the set command. */
	ret = cros_typec_cmd_mux_set(sdata, port_num, index, mux_state);
	if (ret < 0)
		return ret;

	/* Check for the mux set done event. */
	if (read_poll_timeout(cros_typec_check_event, ret, ret == 0, 1000,
			      1000 * 1000UL, false, sdata, port_num, event_mask)) {
		dev_err(sdata->dev, "Timed out waiting for mux set done on index: %d, state: %d\n",
			index, mux_state);
		return -ETIMEDOUT;
	}

	return 0;
}

static int cros_typec_dp_port_switch_set(struct typec_mux_dev *mode_switch,
					 struct typec_mux_state *state)
{
	struct cros_typec_port *port;
	const struct typec_displayport_data *dp_data;
	struct cros_typec_dp_bridge *typec_dp_bridge;
	struct drm_bridge *bridge;
	bool hpd_high;

	port = typec_mux_get_drvdata(mode_switch);
	typec_dp_bridge = port->typec_dp_bridge;
	dev_info(port->sdata->dev, "got called %d %p %ld\n", port->port_num, typec_dp_bridge, state->mode);

	if (!typec_dp_bridge)
		return 0;

	bridge = &typec_dp_bridge->bridge;

	if (state->mode == TYPEC_STATE_SAFE || state->mode == TYPEC_STATE_USB) {
		if (typec_dp_bridge->active_port == port) {
			typec_dp_bridge->active_port = NULL;
			dev_info(port->sdata->dev, "disconnected safe/usb mode\n");
			//if (typec_dp_bridge->hpd_enabled)
			//drm_bridge_hpd_notify(bridge, connector_status_disconnected)
		}

		return 0;
	}

	dev_info(port->sdata->dev, "checking alt\n");
	if (state->alt)
		dev_info(port->sdata->dev, "svid %#hx\n", state->alt->svid);
	if (state->alt && state->alt->svid == USB_TYPEC_DP_SID) {
		typec_dp_bridge->active_port = port;

		dev_info(port->sdata->dev, "set port %d\n", typec_dp_bridge->hpd_enabled);
		if (typec_dp_bridge->hpd_enabled) {
			dp_data = state->data;
			hpd_high = dp_data->status & DP_STATUS_HPD_STATE;
			if (hpd_high) {
				dev_info(port->sdata->dev, "hpd high\n");
				drm_bridge_hpd_notify(bridge, connector_status_connected);
			} else {
				dev_info(port->sdata->dev, "hpd low\n");
				drm_bridge_hpd_notify(bridge, connector_status_disconnected);
			}
		}
		//TODO: When do we control EC muxes? Before HPD?
	}

	return 0;
}

static int cros_typec_mode_switch_set(struct typec_mux_dev *mode_switch,
				      struct typec_mux_state *state)
{
	struct cros_typec_port *port = typec_mux_get_drvdata(mode_switch);
	struct cros_typec_switch_data *sdata = port->sdata;
	int ret;

	ret = cros_typec_dp_port_switch_set(mode_switch, state);
	if (ret)
		return ret;

	/* Mode switches have index 0. */
	if (sdata->typec_cmd_supported)
		return cros_typec_configure_mux(port->sdata, port->port_num, 0, state->mode, state->alt);

	return 0;
}

static int cros_typec_retimer_set(struct typec_retimer *retimer, struct typec_retimer_state *state)
{
	struct cros_typec_port *port = typec_retimer_get_drvdata(retimer);

	/* Retimers have index 1. */
	return cros_typec_configure_mux(port->sdata, port->port_num, 1, state->mode, state->alt);
}

static void cros_typec_unregister_switches(struct cros_typec_switch_data *sdata)
{
	int i;

	for (i = 0; i < EC_USB_PD_MAX_PORTS; i++) {
		if (!sdata->ports[i])
			continue;
		typec_retimer_unregister(sdata->ports[i]->retimer);
		typec_mux_unregister(sdata->ports[i]->mode_switch);
	}
}

static int cros_typec_register_mode_switch(struct cros_typec_port *port,
					   struct fwnode_handle *fwnode,
					   const char *name)
{
	struct typec_mux_desc mode_switch_desc = {
		.fwnode = fwnode,
		.drvdata = port,
		.name = name,
		.set = cros_typec_mode_switch_set,
	};

	port->mode_switch = typec_mux_register(port->sdata->dev, &mode_switch_desc);

	return PTR_ERR_OR_ZERO(port->mode_switch);
}

static int cros_typec_register_retimer(struct cros_typec_port *port, struct fwnode_handle *fwnode)
{
	struct typec_retimer_desc retimer_desc = {
		.fwnode = fwnode,
		.drvdata = port,
		.name = fwnode_get_name(fwnode),
		.set = cros_typec_retimer_set,
	};

	port->retimer = typec_retimer_register(port->sdata->dev, &retimer_desc);

	return PTR_ERR_OR_ZERO(port->retimer);
}

static int
cros_typec_dp_bridge_attach(struct drm_bridge *bridge,
			    enum drm_bridge_attach_flags flags)
{
	pr_info("attached drm_bridge\n");
	if (!(flags & DRM_BRIDGE_ATTACH_NO_CONNECTOR)) {
		DRM_ERROR("Fix bridge driver to make connector optional!\n");
		return -EINVAL;
	}

	return 0;
}

static struct cros_typec_dp_bridge *
bridge_to_cros_typec_dp_bridge(struct drm_bridge *bridge)
{
	return container_of(bridge, struct cros_typec_dp_bridge, bridge);
}

static int dp_lane_to_typec_lane(unsigned int dp_lane)
{
	switch (dp_lane) {
	case 0:
		return 2;
	case 1:
		return 3;
	case 2:
		return 1;
	case 3:
		return 0;
	}

	return -EINVAL;
}

static int cros_typec_dp_bridge_atomic_check(struct drm_bridge *bridge,
			    struct drm_bridge_state *bridge_state,
			    struct drm_crtc_state *crtc_state,
			    struct drm_connector_state *conn_state)
{
	struct cros_typec_dp_bridge *typec_dp_bridge;
	struct drm_lane_cfg *in_lanes;
	size_t num_lanes;
	struct cros_typec_port *port;
	int i, typec_lane;

	pr_info("atomic check\n");

	typec_dp_bridge = bridge_to_cros_typec_dp_bridge(bridge);
	if (!typec_dp_bridge->active_port)
		return -ENODEV;

	port = typec_dp_bridge->active_port;

	num_lanes = typec_dp_bridge->num_lanes;
	in_lanes = kcalloc(num_lanes, sizeof(*in_lanes), GFP_KERNEL);
	if (!in_lanes)
		return -ENOMEM;

	bridge_state->input_bus_cfg.lanes = in_lanes;
	bridge_state->input_bus_cfg.num_lanes = num_lanes;

	for (i = 0; i < num_lanes; i++) {
		typec_lane = dp_lane_to_typec_lane(i);
		if (typec_lane < 0) {
			DRM_ERROR("Invalid type-c lane configuration\n");
			return -EINVAL;
		}

		in_lanes[i].physical = port->lane_mapping[typec_lane];
		pr_info("lane %d -> %d\n", i, in_lanes[i].physical);
	}

	return 0;
}

static void
cros_typec_dp_bridge_atomic_enable(struct drm_bridge *bridge,
				   struct drm_bridge_state *old_bridge_state)
{

}

static void
cros_typec_dp_bridge_atomic_disable(struct drm_bridge *bridge,
				    struct drm_bridge_state *old_bridge_state)
{

}

/*
static struct drm_bridge_state *cros_typec_dp_bridge_atomic_reset(struct drm_bridge *bridge)
{
	struct cros_typec_port *port;
	struct cros_typec_dp_bridge *typec_dp_bridge;
	struct drm_lane_cfg *in_lanes;
	size_t num_lanes;
	struct drm_bridge_state *bridge_state;
	int i, typec_lane;

	bridge_state = drm_atomic_helper_bridge_reset(bridge);
	if (!bridge_state)
		return NULL;

	typec_dp_bridge = bridge_to_cros_typec_dp_bridge(bridge);
	num_lanes = typec_dp_bridge->num_lanes;
	in_lanes = kcalloc(num_lanes, sizeof(*in_lanes), GFP_KERNEL);
	if (!in_lanes)
		goto err;

	bridge_state->input_bus_cfg.lanes = in_lanes;
	bridge_state->input_bus_cfg.num_lanes = num_lanes;
	for (i = 0; i < num_lanes; i++) {
		typec_lane = dp_lane_to_typec_lane(i);
		if (typec_lane < 0) {
			DRM_ERROR("Invalid type-c lane configuration\n");
			goto err;
		}

		in_lanes[i].physical = port->lane_mapping[typec_lane];
	}


	return bridge_state;
err:
	kfree(in_lanes);
	kfree(bridge_state);
	return NULL;
}
*/

static void cros_typec_dp_bridge_hpd_enable(struct drm_bridge *bridge)
{
	struct cros_typec_dp_bridge *typec_dp_bridge;

	typec_dp_bridge = bridge_to_cros_typec_dp_bridge(bridge);
	typec_dp_bridge->hpd_enabled = true;
}

static void cros_typec_dp_bridge_hpd_disable(struct drm_bridge *bridge)
{
	struct cros_typec_dp_bridge *typec_dp_bridge;

	typec_dp_bridge = bridge_to_cros_typec_dp_bridge(bridge);
	typec_dp_bridge->hpd_enabled = false;
}

static const struct drm_bridge_funcs cros_typec_dp_bridge_funcs = {
	.attach = cros_typec_dp_bridge_attach,
	.atomic_check = cros_typec_dp_bridge_atomic_check,
	.atomic_enable = cros_typec_dp_bridge_atomic_enable,
	.atomic_disable = cros_typec_dp_bridge_atomic_disable,
	.atomic_reset = drm_atomic_helper_bridge_reset,
	.atomic_duplicate_state = drm_atomic_helper_bridge_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_bridge_destroy_state,
	.hpd_enable = cros_typec_dp_bridge_hpd_enable,
	.hpd_disable = cros_typec_dp_bridge_hpd_disable,
};

static int cros_typec_register_dp_bridge(struct cros_typec_port *port, struct fwnode_handle *fwnode)
{
	struct device *dev;
	struct cros_typec_switch_data *sdata;
	struct cros_typec_dp_bridge *typec_dp_bridge;
	struct drm_bridge *bridge;
	int num_lanes;

	sdata = port->sdata;
	dev = sdata->dev;

	typec_dp_bridge = devm_kzalloc(dev, sizeof(*typec_dp_bridge), GFP_KERNEL);
	if (!typec_dp_bridge)
		return -ENOMEM;

	num_lanes = fwnode_property_count_u32(fwnode, "data-lanes");
	if (num_lanes < 0)
		num_lanes = 4;
	typec_dp_bridge->num_lanes = num_lanes;

	port->typec_dp_bridge = typec_dp_bridge;
	bridge = &typec_dp_bridge->bridge;

	bridge->funcs = &cros_typec_dp_bridge_funcs;
	bridge->of_node = dev->of_node;
	//bridge->ops = DRM_BRIDGE_OP_HPD;
	bridge->type = DRM_MODE_CONNECTOR_DisplayPort;

	return devm_drm_bridge_add(dev, bridge);
}

static int cros_typec_register_port(struct cros_typec_switch_data *sdata,
				    struct fwnode_handle *fwnode)
{
	struct cros_typec_port *port;
	struct device *dev = sdata->dev;
	struct acpi_device *adev;
	struct device_node *np;
	struct fwnode_handle *port_node;
	struct fwnode_handle *dp_fwnode;
	u32 index;
	int ret, i;
	const u32 default_lane_mapping[] = { 0, 1, 2, 3 };
	const char *prop_name;

	port_node = fwnode;

	port = devm_kzalloc(dev, sizeof(*port), GFP_KERNEL);
	if (!port)
		return -ENOMEM;

	adev = to_acpi_device_node(fwnode);
	if (adev)
		prop_name = "_ADR";
	np = to_of_node(fwnode);
	if (np)
		prop_name = "reg";

	if (!adev && !np) {
		dev_err(fwnode->dev, "Couldn't get ACPI/OF device handle\n");
		return -ENODEV;
	}

	ret = fwnode_property_read_u32(fwnode, prop_name, &index);
	if (ret) {
		dev_err(fwnode->dev, "_ADR/reg wasn't evaluated\n");
		return ret;
	}

	if (index >= EC_USB_PD_MAX_PORTS) {
		dev_err(fwnode->dev, "Invalid port index number: %u\n", index);
		return -EINVAL;
	}
	port->sdata = sdata;
	port->port_num = index;
	sdata->ports[index] = port;

	if (fwnode_property_read_u32_array(fwnode, "data-lanes",
					   port->lane_mapping,
					   ARRAY_SIZE(port->lane_mapping)))
		memcpy(port->lane_mapping, default_lane_mapping, sizeof(default_lane_mapping));

	/*
	if (np)
		fwnode = fwnode_graph_get_port_parent(fwnode);
		*/

	if (fwnode_property_present(fwnode, "retimer-switch")) {
		ret = cros_typec_register_retimer(port, fwnode);
		if (ret) {
			dev_err(dev, "Retimer switch register failed\n");
			return ret;
		}

		dev_dbg(dev, "Retimer switch registered for index %u\n", index);
	}

	if (!fwnode_property_present(fwnode, "mode-switch"))
		return 0;

	ret = cros_typec_register_mode_switch(port, fwnode, fwnode_get_name(port_node));
	if (ret) {
		dev_err(dev, "Mode switch register failed\n");
		return ret;
	}

	dev_info(dev, "Mode switch registered for index %u\n", index);

	dp_fwnode = fwnode_graph_get_endpoint_by_id(dev_fwnode(dev), 0, index, 0);
	if (dp_fwnode) {
		ret = cros_typec_register_dp_bridge(port, dp_fwnode);
	} else {
		for (i = index - 1; i >= 0; i--) {
			if (sdata->ports[i]->typec_dp_bridge) {
				port->typec_dp_bridge = sdata->ports[i]->typec_dp_bridge;
				break;
			}
		}
	}
	fwnode_handle_put(dp_fwnode);
	if (port_node != fwnode)
		fwnode_handle_put(fwnode);

	return ret;
}

static int cros_typec_register_switches(struct cros_typec_switch_data *sdata)
{
	struct device *dev = sdata->dev;
	struct fwnode_handle *devnode;
	struct fwnode_handle *fwnode;
	int nports, ret, index;

	nports = device_get_child_node_count(dev);
	if (nports == 0) {
		dev_err(dev, "No switch devices found.\n");
		return -ENODEV;
	}

	devnode = dev_fwnode(dev);
	index = 0;
	fwnode = fwnode_graph_get_endpoint_by_id(devnode, 2, index, 0);
	if (fwnode) {
		do {
			ret = cros_typec_register_port(sdata, fwnode);
			fwnode_handle_put(fwnode);
			if (ret)
				goto err;
		} while ((fwnode = fwnode_graph_get_endpoint_by_id(devnode, 2, ++index, 0)));
	} else {
		device_for_each_child_node(dev, fwnode) {
			ret = cros_typec_register_port(sdata, fwnode);
			if (ret) {
				fwnode_handle_put(fwnode);
				goto err;
			}
		}
	}

	return 0;
err:
	cros_typec_unregister_switches(sdata);
	return ret;
}

static int cros_typec_switch_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct cros_typec_switch_data *sdata;
	struct cros_ec_dev *ec_dev;

	sdata = devm_kzalloc(dev, sizeof(*sdata), GFP_KERNEL);
	if (!sdata)
		return -ENOMEM;

	sdata->dev = dev;
	sdata->ec = dev_get_drvdata(pdev->dev.parent);

	ec_dev = dev_get_drvdata(&sdata->ec->ec->dev);
	if (!ec_dev)
		return -EPROBE_DEFER;

	sdata->typec_cmd_supported = cros_ec_check_features(ec_dev, EC_FEATURE_TYPEC_AP_MUX_SET);
	dev_info(dev, "typec cmd supported %d\n", sdata->typec_cmd_supported);

	platform_set_drvdata(pdev, sdata);

	return cros_typec_register_switches(sdata);
}

static int cros_typec_switch_remove(struct platform_device *pdev)
{
	struct cros_typec_switch_data *sdata = platform_get_drvdata(pdev);

	cros_typec_unregister_switches(sdata);
	return 0;
}

#ifdef CONFIG_ACPI
static const struct acpi_device_id cros_typec_switch_acpi_id[] = {
	{ "GOOG001A", 0 },
	{}
};
MODULE_DEVICE_TABLE(acpi, cros_typec_switch_acpi_id);
#endif

#ifdef CONFIG_OF
static const struct of_device_id cros_typec_switch_of_match_table[] = {
	{ .compatible = "google,cros-ec-typec-switch" },
	{}
};
MODULE_DEVICE_TABLE(of, cros_typec_switch_of_match_table);
#endif

static struct platform_driver cros_typec_switch_driver = {
	.driver	= {
		.name = "cros-typec-switch",
		.acpi_match_table = ACPI_PTR(cros_typec_switch_acpi_id),
		.of_match_table = of_match_ptr(cros_typec_switch_of_match_table),
	},
	.probe = cros_typec_switch_probe,
	.remove = cros_typec_switch_remove,
};

module_platform_driver(cros_typec_switch_driver);

MODULE_AUTHOR("Prashant Malani <pmalani@chromium.org>");
MODULE_DESCRIPTION("ChromeOS EC Type-C Switch control");
MODULE_LICENSE("GPL");
