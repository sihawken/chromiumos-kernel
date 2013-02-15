#define DEBUG
/*
 *  Copyright (C) 2013 Google, Inc
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 *
 * Expose the ChromeOS EC regulator information.
 */

#include <linux/module.h>
#include <linux/err.h>
#include <linux/mfd/chromeos_ec.h>
#include <linux/mfd/chromeos_ec_commands.h>
#include <linux/platform_device.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/machine.h>
#include <linux/regulator/of_regulator.h>

enum ec_tps65090_regulators {
	TPS65090_FET1 = 0,
	TPS65090_FET2 = 0,
	TPS65090_FET3 = 0,
	TPS65090_FET4 = 0,
	TPS65090_FET5 = 0,
	TPS65090_FET6 = 0,
	TPS65090_FET7 = 0,
};

struct ec_tps65090_data {
	struct device *dev;
	struct chromeos_ec_device *iodev;
	int num_regulators;
	struct regulator_dev **rdev;
};

static int ec_tps65090_fet_is_enabled(struct regulator_dev *rdev)
{
	struct ec_tps65090_data *data = rdev_get_drvdata(rdev);
	struct chromeos_ec_device *ec = data->iodev;
	struct ec_params_ldo_get ec_data;
	struct ec_response_ldo_get ec_info;
	int ret;

	ec_data.index = rdev_get_id(rdev);
	ret = ec->command_sendrecv(ec, EC_CMD_LDO_GET, &ec_data,
				   sizeof(struct ec_params_ldo_get), &ec_info,
				   sizeof(struct ec_response_ldo_get));
	if (ret < 0)
		return ret;

	return ec_info.state;
}

static int ec_tps65090_fet_enable(struct regulator_dev *rdev)
{
	return 0;
}

static int ec_tps65090_fet_disable(struct regulator_dev *rdev)
{
	return 0;
}

static struct regulator_ops ec_tps65090_fet_ops = {
	.is_enabled = ec_tps65090_fet_is_enabled,
	.enable = ec_tps65090_fet_enable,
	.disable = ec_tps65090_fet_disable,
};

#define regulator_desc_fet(num)		{	\
	.name		= "FET"#num,		\
	.id		= TPS65090_FET##num,	\
	.ops		= &ec_tps65090_fet_ops,	\
	.type		= REGULATOR_VOLTAGE,	\
	.owner		= THIS_MODULE,		\
}

static struct regulator_desc regulators[] = {
	regulator_desc_fet(1),
	regulator_desc_fet(2),
	regulator_desc_fet(3),
	regulator_desc_fet(4),
	regulator_desc_fet(5),
	regulator_desc_fet(6),
	regulator_desc_fet(7),
};

static int __devinit ec_regulator_probe(struct platform_device *pdev)
{
	struct chromeos_ec_device *ec = dev_get_drvdata(pdev->dev.parent);
	struct device *dev = ec->dev;
	struct regulator_dev **rdev;
	struct ec_tps65090_data *data;
	int ret, i, size;

	data = devm_kzalloc(dev, sizeof(struct ec_tps65090_data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	data->num_regulators = 7;
	data->iodev = ec;
	data->dev = dev;

	size = sizeof(struct regulator_dev *) * data->num_regulators;
	rdev = devm_kzalloc(dev, size, GFP_KERNEL);
	if (!rdev)
		return -ENOMEM;

	data->rdev = rdev;

	for (i = 0; i < data->num_regulators; i++) {
		rdev[i] = regulator_register(&regulators[i], dev,
					     NULL, data, NULL);
		if (IS_ERR(rdev[i])) {
			ret = PTR_ERR(rdev[i]);
			dev_err(data->dev,
				"regulator init failed for %d\n", i);
			rdev[i] = NULL;
			goto err;
		}
	}

	return 0;
err:
	for (i = 0; i < data->num_regulators; i++)
		if (rdev[i])
			regulator_unregister(rdev[i]);

	return ret;
}

static int __devexit ec_regulator_remove(struct platform_device *pdev)
{
	struct ec_tps65090_data *data = platform_get_drvdata(pdev);
	struct regulator_dev **rdev = data->rdev;
	int i;

	for (i = 0; i < data->num_regulators; i++)
		if (rdev[i])
			regulator_unregister(rdev[i]);

	return 0;
}

static struct platform_driver ec_regulator_driver = {
	.driver = {
		.name = "cros_ec-tps65090",
		.owner = THIS_MODULE,
	},
	.probe = ec_regulator_probe,
	.remove = __devexit_p(ec_regulator_remove),
};

module_platform_driver(ec_regulator_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("ChromeOS EC TPS65090");
MODULE_ALIAS("platform:cros_ec-tps65090");
