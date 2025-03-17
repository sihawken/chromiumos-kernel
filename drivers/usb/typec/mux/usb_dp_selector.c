// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */
#include <linux/gpio.h>
#include <linux/io.h>
#include <linux/platform_device.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of_platform.h>
#include <linux/usb/typec.h>
#include <linux/usb/typec_mux.h>
#include <linux/usb/typec_dp.h>

#include "../../../gpu/drm/mediatek/mtk_dp_v2.h"

#define EP_2C 1


/* MT6983 uds_V1 offset = [11]
 * MT6985 uds_V2 offset = [18] dp 4-lanes offset = [19]
 * MT8189 uds_V3 offset = [7]  dp 4-lanes offset = [8]
 * MT8189 uds_V4 offset = [24]
 * Reserved for future platform.
 */

enum usb_dp_sw_vers {
	uds_V1 = 1,
	uds_V2,
	uds_V3,
	uds_V4,
};

struct uds_port_data {
	bool dp_connected;
	struct typec_mux_dev *typec_mux;
	struct usb_dp_selector *uds;
	u8 port_num;
};

struct usb_dp_selector {
	struct device *dev;
	struct typec_switch_dev *sw;
	struct typec_mux_dev *mux;
	struct mutex lock;
	void __iomem *selector_reg_address;
	int uds_ver;
	bool is_dp;

	int hdp_state;
	bool dp_sw_connect;
	struct delayed_work check_wk;
	int num_typec_switches;

	struct uds_port_data *typec_ports;
};

static inline void uds_setbits(void __iomem *base, u32 bits)
{
	void __iomem *addr = base;
	u32 tmp = readl(addr);

	writel((tmp | (bits)), addr);
}

static inline void uds_clrbits(void __iomem *base, u32 bits)
{
	void __iomem *addr = base;
	u32 tmp = readl(addr);

	writel((tmp & ~(bits)), addr);
}

#if (!EP_2C)
static int usb_dp_selector_switch_set(struct typec_switch_dev *sw,
			      enum typec_orientation orientation)
{
	struct usb_dp_selector *uds = typec_switch_get_drvdata(sw);

	dev_info(uds->dev, "%s %d\n", __func__, orientation);

	switch (orientation) {
	case TYPEC_ORIENTATION_NORMAL:
		/* USB NORMAL TX1, DP TX2 */
		switch (uds->uds_ver) {
		case uds_V1:
			uds_clrbits(uds->selector_reg_address, (1 << 11));

//elvis mask wait dp owner support

			break;
		case uds_V2:
			uds_clrbits(uds->selector_reg_address, (1 << 18));

//elvis mask wait dp owner support

			break;
		case uds_V3:
			uds_clrbits(uds->selector_reg_address, (1 << 7));


//elvis mask wait dp owner support


			break;
		case uds_V4:
			uds_clrbits(uds->selector_reg_address, (1 << 24));

//elvis mask wait dp owner support


			break;
		default:
			break;
		}
		break;
	case TYPEC_ORIENTATION_REVERSE:
		/* USB FLIP TX2, DP TX1 */
		switch (uds->uds_ver) {
		case uds_V1:
			uds_setbits(uds->selector_reg_address, (1 << 11));

//elvis mask wait dp owner support

			break;
		case uds_V2:
			uds_setbits(uds->selector_reg_address, (1 << 18));

//elvis mask wait dp owner support

			break;
		case uds_V3:
			uds_setbits(uds->selector_reg_address, (1 << 7));


//elvis mask wait dp owner support

			break;
		case uds_V4:
			uds_setbits(uds->selector_reg_address, (1 << 24));
//elvis mask wait dp owner support


			break;
		default:
			break;
		}
		break;
	default:
		break;
	}

	return 0;
}

/*
 * case
 *  4 Pin Assignment C 4-lans
 * 16 Pin Assignment E 4-lans
 *  8 Pin Assignment D 2-lans
 * 32 Pin Assignment F 2-lans
 */

static int usb_dp_selector_mux_set(struct typec_mux_dev *mux,
				struct typec_mux_state *state)
{
	struct usb_dp_selector *uds = typec_mux_get_drvdata(mux);
	struct typec_displayport_data *dp_data = state->data;
	int ret = 0;

	if (dp_data == NULL) {
		dev_info(uds->dev, "%s data is NULL, reject.\n", __func__);
		return 0;
	}

	dev_info(uds->dev, "dp_data->config = %d\n", dp_data->conf);
	dev_info(uds->dev, "dp_data->status = %d\n", dp_data->status);
	dev_info(uds->dev, "state->mode = %lu\n", state->mode);


	if (dp_data->conf) {
		uds->is_dp = true;

		/*if (!data->ama_dp_state.active) {
		 *	dev_info(uds->dev, "%s Not active\n", __func__);
		 *	return ret;
		 *}
		 */

		switch (dp_data->conf) {
		/* 4-lanes */
		case 4:
		case 16:
			switch (uds->uds_ver) {
			case uds_V1:
			case uds_V4:
				break;
			case uds_V2:
				uds_setbits(uds->selector_reg_address, (1 << 19));
//elvis mask wait dp owner support

				break;
			case uds_V3:
				uds_setbits(uds->selector_reg_address, (1 << 8));

//elvis mask wait dp owner support

				break;
			default:
				break;
			}
			break;
		/* 2-lanes */
		case 8:
		case 32:
			switch (uds->uds_ver) {
			case uds_V1:
			case uds_V4:
				break;
			case uds_V2:
				uds_clrbits(uds->selector_reg_address, (1 << 19));
//elvis mask wait dp owner support

				break;
			case uds_V3:
				uds_clrbits(uds->selector_reg_address, (1 << 8));

//elvis mask wait dp owner support

				break;
			default:
				break;
			}
			break;
		default:
			dev_info(uds->dev, "%s Pin Assignment not support\n", __func__);
			break;
		}

	}
	return ret;
}
#endif

static void uds_unregister_typec_switches(struct usb_dp_selector *uds)
{
	int i;

	for (i = 0; i < uds->num_typec_switches; i++)
		typec_mux_unregister(uds->typec_ports[i].typec_mux);
}

static int uds_mux_set(struct typec_mux_dev *mux,
				struct typec_mux_state *state)
{
	struct uds_port_data *data = typec_mux_get_drvdata(mux);
	struct usb_dp_selector *uds = data->uds;

	if (uds->num_typec_switches == 1)
		return 0;

	if(data->port_num > uds->num_typec_switches)
		return 0;

	dev_info(uds->dev, "switch to port_num: %d\n", data->port_num);

	if (data->port_num == 0) { //C0
		uds_clrbits(uds->selector_reg_address, (1 << 7));
	} else if(data->port_num == 1) { //C1
		uds_setbits(uds->selector_reg_address, (1 << 7));
	} else
		dev_info(uds->dev, " %s Invalid port number specified: %d\n", __func__, data->port_num);

	return 0;
}

static int uds_register_mode_switch(struct device *dev, struct device_node *node,
	struct usb_dp_selector *uds)
{
	struct uds_port_data *port_data;
	struct typec_mux_desc mux_desc = {};
	char name[32];
	u32 port_num;
	int ret;

	ret = of_property_read_u32(node, "reg", &port_num);
	dev_info(dev, "port_num: %d\n", port_num);
	if (ret)
		return ret;

	if (port_num >= uds->num_typec_switches) {
		dev_info(dev, " %s Invalid port number specified: %d\n", __func__, port_num);
		return -EINVAL;
	}

	port_data = &uds->typec_ports[port_num];
	port_data->uds = uds;
	port_data->port_num = port_num;
	mux_desc.fwnode = &node->fwnode;
	mux_desc.drvdata = port_data;
	snprintf(name, sizeof(name), "%s-%u", node->name, port_num);
	mux_desc.name = name;
	mux_desc.set = uds_mux_set;//uds_typec_mux_set; //tucker

	port_data->typec_mux = typec_mux_register(dev, &mux_desc);
	if (IS_ERR(port_data->typec_mux)) {
		ret = PTR_ERR(port_data->typec_mux);
		dev_info(dev, "Mode switch register for port %d failed: %d\n", port_num, ret);
	}

	return ret;
}

static int uds_register_typec_switchs(struct device *device, struct usb_dp_selector *uds)
{
	struct device_node *of, *sw;
	int ret = 0;

	dev_info(device, "%s +++\n", __func__);

	of = of_get_child_by_name(device->of_node, "switches");
	if (!of)
		return -ENODEV;

	uds->num_typec_switches = of_get_child_count(of);
	dev_info(device, "uds->num_typec_switches: %d\n", uds->num_typec_switches);
	if (uds->num_typec_switches <= 0)
		return -ENODEV;

	uds->typec_ports = devm_kzalloc(device,
		uds->num_typec_switches *
		sizeof(struct uds_port_data),
		GFP_KERNEL);

	if (!uds->typec_ports)
		return -ENOMEM;

	/* register for C0 and C1 */
	for_each_available_child_of_node(of, sw) {
		if (!of_property_read_bool(sw, "mode-switch"))
			continue;
		ret = uds_register_mode_switch(device, sw, uds);
		if (ret) {
			dev_info(device, "Failed to register node switch: %d", ret);
			of_node_put(sw);
			break;
		}
	}

	if (ret)
		uds_unregister_typec_switches(uds);

	dev_info(device, "%s ---\n", __func__);
	return ret;
}

static int usb_dp_selector_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct usb_dp_selector *uds;
#if (!EP_2C)
	struct typec_switch_desc sw_desc = { };
	struct typec_mux_desc mux_desc = { };
#endif
	int ret;

	uds = devm_kzalloc(&pdev->dev, sizeof(*uds), GFP_KERNEL);
	if (!uds)
		return -ENOMEM;

	uds->dev = dev;

	uds->selector_reg_address = devm_platform_ioremap_resource_byname(pdev, "usb_dp_reg");
	if (IS_ERR(uds->selector_reg_address))
		return PTR_ERR(uds->selector_reg_address);

	ret = device_property_read_u32(dev, "mediatek,uds-ver",
			&uds->uds_ver);

	if (ret) {
		uds->uds_ver = 1;
		dev_err(dev, "used default usb_dp selector reg version = %d\n", uds->uds_ver);
	} else {
		dev_info(dev, "uds-ver = %d\n", uds->uds_ver);
	}

	uds->is_dp = false;
	uds->dp_sw_connect = false;

#if (!EP_2C)
	/* Setting Switch callback */
	sw_desc.drvdata = uds;
	sw_desc.fwnode = dev->fwnode;
	sw_desc.set = usb_dp_selector_switch_set;

	uds->sw = typec_switch_register(dev, &sw_desc);

	if (IS_ERR(uds->sw)) {
		dev_err(dev, "error registering typec switch: %ld\n",
			PTR_ERR(uds->sw));
		return PTR_ERR(uds->sw);
	}

	/* Setting MUX callback */
	mux_desc.drvdata = uds;
	mux_desc.fwnode = dev->fwnode;
	mux_desc.set = usb_dp_selector_mux_set;

	uds->mux = typec_mux_register(dev, &mux_desc);

	if (IS_ERR(uds->mux)) {
		dev_err(dev, "error registering typec mux: %ld\n",
			PTR_ERR(uds->mux));
		return PTR_ERR(uds->mux);
	}
#endif

	//tucker
	ret = uds_register_typec_switchs(dev, uds);
	if (ret) {
		if (ret != -ENODEV)
			dev_info(dev, "Didn't register Type C switches, err: %d\n", ret);
	}

	platform_set_drvdata(pdev, uds);
	dev_info(dev, " usb_dp_selector probe done\n");
	return 0;
}

static int usb_dp_selector_remove(struct platform_device *pdev)
{
	struct usb_dp_selector *uds = platform_get_drvdata(pdev);

		typec_mux_unregister(uds->mux);
		typec_switch_unregister(uds->sw);
	return 0;
}

static const struct of_device_id usb_dp_selector_ids[] = {
	{.compatible = "mediatek,usb_dp_selector",},
	{},
};

static struct platform_driver usb_dp_selector_driver = {
	.driver = {
		.name = "usb_dp_selector",
		.of_match_table = usb_dp_selector_ids,
	},
	.probe = usb_dp_selector_probe,
	.remove = usb_dp_selector_remove,
};

module_platform_driver(usb_dp_selector_driver);

MODULE_DESCRIPTION("Type-C DP/USB selector");
MODULE_LICENSE("GPL");
