/*
 * Copyright (c) 2014 Google, Inc
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 * Power supply driver for ChromeOS EC based USB PD Charger.
 */

#include <linux/module.h>
#include <linux/mfd/cros_ec.h>
#include <linux/mfd/cros_ec_commands.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>

/* TODO (snanda): undef this! */
#define dev_dbg dev_info

#define CHARGER_DIR_NAME		"CROS_USB_PD_CHARGER%d"
#define CHARGER_DIR_NAME_LENGTH		sizeof(CHARGER_DIR_NAME)

#define CROS_USB_PD_MAX_PORTS		8

struct port_data {
	int port_number;
	char name[CHARGER_DIR_NAME_LENGTH];
	struct power_supply psy;
	struct charger_data *charger;
};

struct charger_data {
	struct device *dev;
	int num_charger_ports;
	int num_registered_psy;
	struct port_data *ports[CROS_USB_PD_MAX_PORTS];
};

#define EC_MAX_IN_SIZE EC_PROTO2_MAX_REQUEST_SIZE
#define EC_MAX_OUT_SIZE EC_PROTO2_MAX_RESPONSE_SIZE
uint8_t ec_inbuf[EC_MAX_IN_SIZE];
uint8_t ec_outbuf[EC_MAX_OUT_SIZE];

static enum power_supply_property cros_usb_pd_charger_props[] = {
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_CURRENT_MAX,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_VOLTAGE_MAX_DESIGN,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_POWER_NOW,
	POWER_SUPPLY_PROP_CHARGE_CONTROL_LIMIT_MAX,
};

static void update_psu_type(struct power_supply *psy,
			    struct ec_response_power_info *ec_data)
{
	/* TODO (snanda): parse and update the power supply type here. */
	psy->type = POWER_SUPPLY_TYPE_UNKNOWN;
}

int ec_command(struct charger_data *charger, int command,
	       uint8_t *outdata, int outsize, uint8_t *indata, int insize)
{
	struct device *dev = charger->dev;
	struct cros_ec_device *ec = dev_get_drvdata(dev->parent);
	struct cros_ec_command msg = {0};
	int ret;

	/* TODO (snanda): figure out the right way to get the command offset. */
	msg.command = EC_CMD_PASSTHRU_OFFSET(1) | command;
	msg.outdata = outdata;
	msg.outsize = outsize;
	msg.indata = indata;
	msg.insize = insize;
	dev_dbg(dev, "Sending command 0x%x to the EC\n", msg.command);
	ret = cros_ec_cmd_xfer(ec, &msg);

	return ret;
}

static int get_ec_num_ports(struct power_supply *psy, int *num_ports)
{
	struct port_data *port = container_of(psy, struct port_data, psy);
	struct charger_data *charger = port->charger;
	struct device *dev = charger->dev;
	struct ec_response_usb_pd_ports *resp =
	    (struct ec_response_usb_pd_ports *)ec_inbuf;
	int ret;

	ret = ec_command(charger, EC_CMD_USB_PD_PORTS,
			 NULL, 0, ec_inbuf, EC_MAX_IN_SIZE);
	if (ret < 0) {
		dev_err(dev, "Unable to query PD ports (err:%d)\n", ret);
		return ret;
	}
	*num_ports = resp->num_ports;
	dev_dbg(dev, "Port count = %d\n", *num_ports);

	return 0;
}

static int get_ec_port_status(struct power_supply *psy, int *psy_status,
			      int *psy_online, int *psy_type)
{
	struct port_data *port = container_of(psy, struct port_data, psy);
	struct charger_data *charger = port->charger;
	struct device *dev = charger->dev;
	struct ec_params_usb_pd_power_info power_info;
	struct ec_response_usb_pd_power_info *resp =
	    (struct ec_response_usb_pd_power_info *)ec_inbuf;
	int ret;

	*psy_status = POWER_SUPPLY_STATUS_UNKNOWN;
	*psy_online = 0;
	*psy_type = POWER_SUPPLY_TYPE_UNKNOWN;

	power_info.port = port->port_number;
	ret = ec_command(charger, EC_CMD_USB_PD_POWER_INFO, &power_info,
			 sizeof(power_info), ec_inbuf, EC_MAX_IN_SIZE);
	if (ret < 0) {
		dev_err(dev, "Unable to query PD power info (err:%d)\n", ret);
		return ret;
	}

	switch (resp->role) {
	case USB_PD_PORT_POWER_DISCONNECTED:
		dev_dbg(dev, "Port %d: DISCONNECTED", port->port_number);
		*psy_status = POWER_SUPPLY_STATUS_NOT_CHARGING;
		*psy_online = 0;
		break;
	case USB_PD_PORT_POWER_SOURCE:
		dev_dbg(dev, "Port %d: SOURCE", port->port_number);
		*psy_status = POWER_SUPPLY_STATUS_DISCHARGING;
		*psy_online = 1;
		break;
	case USB_PD_PORT_POWER_SINK:
		dev_dbg(dev, "Port %d: SINK", port->port_number);
		*psy_status = POWER_SUPPLY_STATUS_CHARGING;
		*psy_online = 1;
		break;
	case USB_PD_PORT_POWER_SINK_NOT_CHARGING:
		dev_dbg(dev, "Port %d: NOT_CHARGING", port->port_number);
		*psy_status = POWER_SUPPLY_STATUS_NOT_CHARGING;
		*psy_online = 0;
		break;
	default:
		dev_err(dev, "Unknown role %d\n", resp->role);
	}

	switch (resp->type) {
	case USB_CHG_TYPE_PD:
		dev_dbg(dev, "Port %d: Charger type: PD\n",
			port->port_number);
		*psy_type = POWER_SUPPLY_TYPE_MAINS;
		break;
	case USB_CHG_TYPE_C:
		dev_dbg(dev, "Port %d: Charger type: Type-c\n",
			port->port_number);
		*psy_type = POWER_SUPPLY_TYPE_USB;
		break;
	case USB_CHG_TYPE_BC12_DCP:
		dev_dbg(dev, "Port %d: Charger type: BC1.2 DCP\n",
			port->port_number);
		*psy_type = POWER_SUPPLY_TYPE_USB_DCP;
		break;
	case USB_CHG_TYPE_BC12_CDP:
		dev_dbg(dev, "Port %d: Charger type: BC1.2 CDP\n",
			port->port_number);
		*psy_type = POWER_SUPPLY_TYPE_USB_CDP;
		break;
	case USB_CHG_TYPE_BC12_SDP:
		dev_dbg(dev, "Port %d: Charger type: BC1.2 SDP\n",
			port->port_number);
		*psy_type = POWER_SUPPLY_TYPE_USB;
		break;
	case USB_CHG_TYPE_BC12_OTHER:
		dev_dbg(dev, "Port %d: Charger type: BC1.2 other\n",
			port->port_number);
		*psy_type = POWER_SUPPLY_TYPE_USB;
		break;
	default:
		dev_dbg(dev, "Port %d: Charger type: None\n",
			port->port_number);
		*psy_type = POWER_SUPPLY_TYPE_MAINS;
	}
	psy->type = *psy_type;

	dev_dbg(dev, "Port %d: Charging voltage: %dmV\n",
		port->port_number, resp->voltage_ac);
	dev_dbg(dev, "Port %d: Max input current: %dmA\n",
		port->port_number, resp->current_limit);
	dev_dbg(dev, "Port %d: Max input power: %dmW\n",
		port->port_number, resp->max_power);

	return 0;
}

static void cros_usb_pd_charger_power_changed(struct power_supply *psy)
{
	/* TODO (snanda): refresh status for all power supplies here.*/
	/* update_psu_type(psy, &ec_info); */
	pr_info("cros_usb_pd_charger_power_changed\n");
}

static int cros_usb_pd_charger_get_prop(struct power_supply *psy,
				    enum power_supply_property psp,
				    union power_supply_propval *val)
{
	int status, online, type;

	switch (psp) {
	case POWER_SUPPLY_PROP_ONLINE:
		get_ec_port_status(psy, &status, &online, &type);
		val->intval = online;
		break;
	case POWER_SUPPLY_PROP_STATUS:
		get_ec_port_status(psy, &status, &online, &type);
		val->intval = status;
		break;
	case POWER_SUPPLY_PROP_CURRENT_MAX:
		val->intval = 3 * 1000 * 1000;
		break;
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		val->intval = 5 * 1000 * 1000;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_MAX_DESIGN:
		val->intval = 20 * 1000 * 1000;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		val->intval = 20 * 1000 * 1000;
		break;
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_LIMIT_MAX:
		val->intval = 0;
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static int cros_usb_pd_charger_set_prop(struct power_supply *psy,
				enum power_supply_property psp,
				union power_supply_propval *val)
{
	return 0;
}

static int cros_usb_pd_charger_is_writeable(struct power_supply *psy,
		enum power_supply_property psp)
{
	int ret;

	switch (psp) {
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_LIMIT_MAX:
		ret = 1;
		break;
	default:
		ret = 0;
	}

	return ret;
}

static char *charger_supplied_to[] = {"cros-usb_pd-charger"};

static int cros_usb_pd_charger_probe(struct platform_device *pd)
{
	struct cros_ec_device *ec = dev_get_drvdata(pd->dev.parent);
	struct charger_data *charger_data;
	struct port_data *port_data;
	struct power_supply *psy;
	struct device *dev = &pd->dev;
	int i;
	int ret = 0;

	dev_dbg(dev, "cros_usb_pd_charger_probe\n");
	if (!ec) {
		dev_err(dev, "no EC device found\n");
		return -EINVAL;
	}

	charger_data = devm_kzalloc(dev, sizeof(struct charger_data),
				    GFP_KERNEL);
	if (!charger_data) {
		dev_err(dev, "Failed to alloc driver structure\n");
		return -ENOMEM;
	}

	charger_data->dev = dev;
	platform_set_drvdata(pd, charger_data);

	/* TODO (snanda): get the number of charger ports from the EC. */
	charger_data->num_charger_ports = 2;
	for (i = 0; i < charger_data->num_charger_ports; i++) {
		port_data = devm_kzalloc(dev, sizeof(struct port_data),
				    GFP_KERNEL);
		if (!port_data) {
			dev_err(dev, "Failed to alloc driver structure\n");
			return -ENOMEM;
		}

		port_data->charger = charger_data;
		port_data->port_number = i;
		sprintf(port_data->name, CHARGER_DIR_NAME, i);

		psy = &port_data->psy;
		psy->name = port_data->name;
		psy->supplied_to = charger_supplied_to;
		psy->num_supplicants = ARRAY_SIZE(charger_supplied_to);
		psy->type = POWER_SUPPLY_TYPE_UNKNOWN;
		psy->get_property = cros_usb_pd_charger_get_prop;
		psy->set_property = cros_usb_pd_charger_set_prop;
		psy->property_is_writeable = cros_usb_pd_charger_is_writeable;
		psy->external_power_changed = cros_usb_pd_charger_power_changed;
		psy->properties = cros_usb_pd_charger_props;
		psy->num_properties = ARRAY_SIZE(cros_usb_pd_charger_props);


		ret = power_supply_register(dev, psy);
		if (ret) {
			dev_err(dev, "failed: power supply register\n");
			continue;
		}
		charger_data->num_registered_psy++;

		/* Save a pointer to the first power supply. */
		if (i == 0)
			ec->charger = psy;
	}

	if (!charger_data->num_registered_psy) {
		/* TODO (snanda): free up charger_data? unset platforma data. */
		dev_err(dev, "no power supplies registered\n");
		return -EINVAL;
	}

	return 0;
}

static int cros_usb_pd_charger_remove(struct platform_device *pd)
{
	/* struct charger_data *charger_data = platform_get_drvdata(pd); */

	/* TODO (snanda): unregister all power supplies. */
	/* power_supply_unregister(&charger_data->charger); */
	platform_set_drvdata(pd, NULL);

	return 0;
}

#ifdef CONFIG_PM_SLEEP
static int cros_usb_pd_charger_resume(struct device *dev)
{
	/* struct charger_data *charger_data = dev_get_drvdata(dev); */
	/* TODO (snanda): update all power supplies. */

	/* power_supply_changed(&charger_data->charger); */

	return 0;
}
#endif

static SIMPLE_DEV_PM_OPS(cros_usb_pd_charger_pm_ops, NULL,
			 cros_usb_pd_charger_resume);

static struct platform_driver cros_usb_pd_charger_driver = {
	.driver = {
		.name = "cros-usb-pd-charger",
		.owner = THIS_MODULE,
		.pm = &cros_usb_pd_charger_pm_ops,
	},
	.probe = cros_usb_pd_charger_probe,
	.remove = cros_usb_pd_charger_remove,
};

module_platform_driver(cros_usb_pd_charger_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Chrome USB PD charger");
MODULE_ALIAS("power_supply:cros-usb-pd-charger");
