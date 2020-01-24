// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright 2020 Google LLC
 *
 * This driver provides the ability to view and manage Type C ports through the
 * Chrome OS EC.
 */

#include <linux/acpi.h>
#include <linux/mfd/cros_ec.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/platform_data/cros_ec_commands.h>
#include <linux/platform_data/cros_ec_proto.h>
#include <linux/usb/typec.h>

#define DRV_NAME "cros-ec-typec"

/* Platform-specific data for the Chrome OS EC Type C controller. */
struct cros_typec_data {
	struct device *dev;
	struct cros_ec_device *ec;
	int num_ports;
	unsigned int cmd_ver;
	/* Array of ports, indexed by port number. */
	struct typec_port *ports[EC_USB_PD_MAX_PORTS];
};

void cros_typec_parse_port_props(struct typec_capability *cap,
				 const struct fwnode_handle *fwnode,
				 struct device *dev)
{
	const char *buf;
	int ret;

	memset(cap, 0, sizeof(*cap));
	ret = fwnode_property_read_string(fwnode, "power-role", &buf);
	if (ret) {
		dev_warn(dev, "power-role not found: %d\n", ret);
	} else {
		if (!strcmp(buf, "source"))
			cap->type = TYPEC_PORT_SRC;
		else if (!strcmp(buf, "sink"))
			cap->type = TYPEC_PORT_SNK;
		else if (!strcmp(buf, "dual"))
			cap->type = TYPEC_PORT_DRP;
		else
			dev_warn(dev, "Unknown power-role: %s\n", buf);
	}

	ret = fwnode_property_read_string(fwnode, "data-role", &buf);
	if (ret) {
		dev_warn(dev, "data-role not found: %d\n", ret);
	} else {
		if (!strcmp(buf, "dfp"))
			cap->data = TYPEC_PORT_UFP;
		else if (!strcmp(buf, "ufp"))
			cap->data = TYPEC_PORT_DFP;
		else if (!strcmp(buf, "dual"))
			cap->data = TYPEC_PORT_DRD;
		else
			dev_warn(dev, "Unknown data-role: %s\n", buf);
	}

	ret = fwnode_property_read_string(fwnode, "try-power-role", &buf);
	if (ret) {
		dev_warn(dev, "try-power-role not found: %d\n", ret);
	} else {
		if (!strcmp(buf, "source"))
			cap->prefer_role = TYPEC_SOURCE;
		else if (!strcmp(buf, "sink"))
			cap->prefer_role = TYPEC_SINK;
		else
			dev_warn(dev, "Unknown try-power-role: %s\n", buf);
	}
}

static int cros_typec_init_ports(struct cros_typec_data *typec)
{
	struct device *dev = typec->dev;
	struct typec_capability cap;
	struct fwnode_handle *fwnode;
	int ret;
	int i;
	int nports;
	u32 port_num;

	nports = device_get_child_node_count(dev);
	if (nports == 0) {
		dev_err(dev, "No port entries found.\n");
		return -ENODEV;
	}

	device_for_each_child_node(dev, fwnode) {
		if (fwnode_property_read_u32(fwnode, "port-number",
					     &port_num)) {
			dev_warn(dev, "No port-number for port, skipping.\n");
			continue;
		}

		dev_dbg(dev, "Registering port %d\n", port_num);
		cros_typec_parse_port_props(&cap, fwnode, dev);
		typec->ports[port_num] = typec_register_port(dev, &cap);
		if (IS_ERR_OR_NULL(typec->ports[port_num])) {
			dev_err(dev, "Failed to register port %d\n", port_num);
			ret = PTR_ERR(typec->ports[port_num]);
			goto unregister_ports;
		}
	}

	return 0;

unregister_ports:
	for (i = 0; i < typec->num_ports; i++)
		typec_unregister_port(typec->ports[i]);
	return ret;
}

static int cros_typec_get_num_ports(struct cros_typec_data *typec)
{
	struct ec_response_usb_pd_ports resp;
	int ret;

	ret = cros_ec_send_cmd_msg(typec->ec, 0,
				   /* FIXME: how to incorporate cmd_offset ?*/
				   EC_CMD_USB_PD_PORTS, NULL,
				   0, &resp, sizeof(resp));
	if (ret < 0)
		return ret;

	typec->num_ports = resp.num_ports;

	return 0;
}

static int cros_typec_get_cmd_version(struct cros_typec_data *typec)
{
	struct ec_params_get_cmd_versions req;
	struct ec_params_get_cmd_versions_v1 req_v1;
	struct ec_response_get_cmd_versions resp;
	int ret;

	/* We're interested in the PD control command version. */
	req_v1.cmd = EC_CMD_USB_PD_CONTROL;
	ret = cros_ec_send_cmd_msg(typec->ec, 1, EC_CMD_GET_CMD_VERSIONS,
				   &req_v1, sizeof(req_v1), &resp,
				   sizeof(resp));
	if (ret < 0) {
		req.cmd = EC_CMD_USB_PD_CONTROL;
		ret = cros_ec_send_cmd_msg(typec->ec, 0,
				   /* FIXME: how to incorporate cmd_offset ?*/
				   EC_CMD_GET_CMD_VERSIONS, &req, sizeof(req),
				   &resp, sizeof(resp));
		if (ret < 0)
			return ret;
	}

	if (resp.version_mask & EC_VER_MASK(1))
		typec->cmd_ver = 1;
	else
		typec->cmd_ver = 0;

	dev_dbg(typec->dev, "PD Control has version mask 0x%hhx\n",
		typec->cmd_ver);

	return 0;
}

#ifdef CONFIG_ACPI
static const struct acpi_device_id cros_typec_acpi_id[] = {
	{ "GOOG0014", 0 },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(acpi, cros_typec_acpi_id);
#endif

#ifdef CONFIG_OF
static const struct of_device_id cros_typec_of_match[] = {
	{ .compatible = "google,cros-ec-typec", },
	{ /* sentinel */ },
};
MODULE_DEVICE_TABLE(of, cros_typec_of_match);
#endif

static int cros_typec_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct cros_typec_data *typec;
	int ret;

	typec = devm_kzalloc(dev, sizeof(*typec), GFP_KERNEL);
	if (!typec)
		return -ENOMEM;
	typec->dev = dev;
	typec->ec = dev_get_drvdata(pdev->dev.parent);
	platform_set_drvdata(pdev, typec);

	ret = cros_typec_get_num_ports(typec);
	if (ret < 0)
		return ret;

	if (typec->num_ports > EC_USB_PD_MAX_PORTS) {
		dev_err(dev, "EC reported too many ports. got: %d, max: %d\n",
			typec->num_ports, EC_USB_PD_MAX_PORTS);
		return -EOVERFLOW;
	}

	ret = cros_typec_get_cmd_version(typec);
	if (ret < 0) {
		dev_err(dev, "failed to get PD command version info\n");
		return ret;
	}

	ret = cros_typec_init_ports(typec);
	if (ret < 0)
		return ret;

	return 0;
}

static struct platform_driver cros_typec_driver = {
	.driver	= {
		.name	= DRV_NAME,
		.acpi_match_table = ACPI_PTR(cros_typec_acpi_id),
		.of_match_table = of_match_ptr(cros_typec_of_match),
	},
	.probe		= cros_typec_probe,
};

module_platform_driver(cros_typec_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Chrome OS EC Type C control");
