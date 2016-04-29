/*
 * ChromeOS EC general input device driver
 *
 * Copyright 2016 Google, Inc
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * This driver uses the Chrome OS EC byte-level message-based protocol for
 * sending simulated input event. An example usage is some newer board doesn't
 * have lid switch connected to AP, so we can't use the gpio-key driver to
 * convert it into a input event. Instead, we have the EC send the input event
 * to AP, then the cros_ec_input driver relay the input event.
 */

#include <linux/bitops.h>
#include <linux/input.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/notifier.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/mfd/cros_ec.h>
#include <linux/mfd/cros_ec_commands.h>
#include <linux/mfd/cros_ec_dev.h>

struct cros_ec_input_group {
	uint32_t type;
	uint32_t* codes;
	uint32_t length;
};

struct cros_ec_input {
	struct cros_ec_input_group* input_groups;

	struct device *dev;
	struct input_dev *input;
	struct cros_ec_device *ec;
	struct notifier_block notifier;
};

static int cros_ec_input_parse_of_params(struct device *dev,
			struct cros_ec_input *indev, struct input_dev *input)
{
	struct device_node *node, *child;
	struct cros_ec_input_group* group;
	int ngroups;
	int length;
	int i;

	node = dev->of_node;
	if (!node)
		return -ENODEV;

	ngroups = of_get_available_child_count(node);
	if (ngroups == 0)
		return -ENODEV;

	indev->input_groups = devm_kzalloc(dev,
			sizeof(struct cros_ec_input_group) * ngroups, GFP_KERNEL);
	if (!indev->input_groups) {
		dev_err(dev, "failed to allocate input_group\n");
		return -ENOMEM;
	}
	group = indev->input_groups;

	for_each_available_child_of_node(node, child) {
		if (of_property_read_u32(child, "linux,input-type", &group->type)) {
			dev_err(dev, "found group without input-type\n");
			continue;
		}

		if (!of_find_property(child, "linux,code", &length)) {
			dev_err(dev, "found group without key code\n");
			continue;
		}
		group->length = length / sizeof(u32);
		group->codes = devm_kzalloc(dev, group->length, GFP_KERNEL);

		if (!group->codes) {
			dev_err(dev, "failed to allocate group code\n");
			return -ENOMEM;
		}

		if (of_property_read_u32_array(child, "linux,code", group->codes,
					group->length)) {
			dev_err(dev, "unable to parse keycode for input-type %d\n", group->type);
			continue;
		}

		for (i = 0; i < group->length; ++i)
			input_set_capability(input, group->type, group->codes[i]);

		++group;
	};

	if (group == indev->input_groups)
		return -ENODEV;

	return 0;
}

static int cros_ec_input_open(struct input_dev *dev)
{
	struct cros_ec_input *indev = input_get_drvdata(dev);

	return blocking_notifier_chain_register(&indev->ec->event_notifier,
						&indev->notifier);
	return 0;
}

static void cros_ec_input_close(struct input_dev *dev)
{
	struct cros_ec_input *indev = input_get_drvdata(dev);

	blocking_notifier_chain_unregister(&indev->ec->event_notifier,
					   &indev->notifier);
}

static int cros_ec_input_work(struct notifier_block *nb,
			     unsigned long queued_during_suspend, void *_notify)
{
	struct cros_ec_input *indev = container_of(nb, struct cros_ec_input,
						  notifier);

	if (indev->ec->event_data.event_type != EC_MKBP_EVENT_INPUT_EVENT)
		return NOTIFY_DONE;

	input_event(indev->input,
			indev->ec->event_data.data.ec_input_info.input_type,
			indev->ec->event_data.data.ec_input_info.code,
			indev->ec->event_data.data.ec_input_info.value);
	input_sync(indev->input);

	return NOTIFY_OK;
}

static int cros_ec_input_probe(struct platform_device *pdev)
{
	struct cros_ec_device *ec = dev_get_drvdata(pdev->dev.parent);
	struct device *dev = ec->dev;
	struct cros_ec_input *indev;
	struct input_dev *input;
	int err;

	indev = devm_kzalloc(&pdev->dev, sizeof(*indev), GFP_KERNEL);
	if (!indev)
		return -ENOMEM;

	input = devm_input_allocate_device(&pdev->dev);
	if (!input)
		return -ENOMEM;

	err = cros_ec_input_parse_of_params(&pdev->dev, indev, input);
	if (err)
		return err;

	indev->ec = ec;
	indev->notifier.notifier_call = cros_ec_input_work;
	indev->dev = dev;
	dev_set_drvdata(&pdev->dev, indev);

	input->name = "cros_ec_input";
	input->phys = ec->phys_name;

	input->id.bustype = BUS_VIRTUAL;
	input->id.version = 1;
	input->id.product = 0;
	input->dev.parent = &pdev->dev;
	input->open = cros_ec_input_open;
	input->close = cros_ec_input_close;

	input_set_drvdata(input, indev);
	indev->input = input;

	err = input_register_device(indev->input);
	if (err) {
		dev_err(dev, "cannot register input device\n");
		return err;
	}

	return 0;
}

#ifdef CONFIG_OF
static const struct of_device_id cros_ec_input_of_match[] = {
	{ .compatible = "google,cros-ec-input" },
	{},
};
MODULE_DEVICE_TABLE(of, cros_ec_input_of_match);
#endif

static struct platform_driver cros_ec_input_driver = {
	.probe = cros_ec_input_probe,
	.driver = {
		.name = "cros-ec-input",
		.of_match_table = of_match_ptr(cros_ec_input_of_match),
	},
};

module_platform_driver(cros_ec_input_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("ChromeOS EC General Input driver");
MODULE_ALIAS("platform:cros-ec-input");
