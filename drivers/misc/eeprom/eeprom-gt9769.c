// SPDX-License-Identifier: GPL-2.0
// Copyright (c) 2020 Intel Corporation.

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/property.h>
#include <linux/nvmem-provider.h>
#include <linux/regmap.h>
#include <linux/i2c.h>

/* USER EEPROM addresses: 0x0000 - 0x27FF */
#define USER_EEPROM_SIZE		0x2800

struct nvm_data {
	u32 byte_len;
	struct nvmem_device *nvmem;
	struct regmap *regmap;
	struct i2c_client *client;
};

static int gt9769_eeprom_write(void *priv, unsigned int off, void *val,
			       size_t count)
{
	struct nvm_data *nvm = priv;
	struct device *dev = &nvm->client->dev;
	char *buf = val;
	int rval;

	if (off + count > nvm->byte_len)
		return -EINVAL;

	rval = regmap_bulk_write(nvm->regmap, off, buf, count);
	dev_dbg(dev, "%s, rval %d, off %u, count %lu\n", __func__, rval,
		off, count);

	return rval;
}

static int gt9769_eeprom_read(void *priv, unsigned int off, void *val,
			      size_t count)
{
	struct nvm_data *nvm = priv;
	struct device *dev = &nvm->client->dev;
	char *buf = val;
	int rval;

	if (off + count > nvm->byte_len)
		return -EINVAL;

	rval = regmap_bulk_read(nvm->regmap, off, buf, count);
	dev_dbg(dev, "%s, rval %d, off %u, count %lu\n", __func__, rval,
		off, count);

	return rval;
}

static int gt9769_eeprom_probe(struct i2c_client *client)
{
	struct nvm_data *nvm;
	struct regmap_config regmap_config = { };
	struct nvmem_config nvmem_config = { };
	struct regmap *regmap;
	struct device *dev = &client->dev;
	bool writable = true;
	u32 byte_len;
	int rval;

	nvm = devm_kzalloc(dev, sizeof(*nvm), GFP_KERNEL);
	if (!nvm)
		return -ENOMEM;

	nvm->client = client;

	regmap_config.val_bits = 8;
	regmap_config.reg_bits = 16;
	regmap_config.disable_locking = true;
	regmap = devm_regmap_init_i2c(client, &regmap_config);
	if (IS_ERR(regmap))
		return PTR_ERR(regmap);

	nvm->regmap = regmap;

	if (device_property_present(dev, "read-only"))
		writable = false;

	rval = device_property_read_u32(dev, "size", &byte_len);
	if (rval)
		byte_len = USER_EEPROM_SIZE;

	nvmem_config.name = dev_name(dev);
	nvmem_config.dev = dev;
	nvmem_config.read_only = !writable;
	nvmem_config.root_only = false;
	nvmem_config.owner = THIS_MODULE;
	nvmem_config.compat = true;
	nvmem_config.base_dev = dev;
	nvmem_config.reg_read = gt9769_eeprom_read;
	nvmem_config.reg_write = gt9769_eeprom_write;
	nvmem_config.priv = nvm;
	nvmem_config.stride = 1;
	nvmem_config.word_size = 1;
	nvmem_config.size = byte_len > USER_EEPROM_SIZE ?
				USER_EEPROM_SIZE : byte_len;

	nvm->nvmem = devm_nvmem_register(dev, &nvmem_config);
	if (IS_ERR(nvm->nvmem))
		return PTR_ERR(nvm->nvmem);

	nvm->byte_len = nvmem_config.size;
	dev_dbg(dev, "gt9769 eeprom probe successfully\n");

	return 0;
}

static const struct i2c_device_id gt9769_eeprom_id_table[] = {
	{ "gt9769-eeprom", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, gt9769_eeprom_id_table);

static const struct of_device_id gt9769_eeprom_of_table[] = {
	{ .compatible = "giantec,gt9769-eeprom" },
	{ { 0 } }
};
MODULE_DEVICE_TABLE(of, gt9769_eeprom_of_table);

static struct i2c_driver gt9769_eeprom_i2c_driver = {
	.driver = {
		.name	= "gt9769-eeprom",
		.of_match_table = gt9769_eeprom_of_table,
	},
	.probe_new	= gt9769_eeprom_probe,
	.id_table	= gt9769_eeprom_id_table,
};

module_i2c_driver(gt9769_eeprom_i2c_driver);

MODULE_AUTHOR("Qingwu Zhang <qingwu.zhang@intel.com>");
MODULE_AUTHOR("Tianshu Qiu <tian.shu.qiu@intel.com>");
MODULE_DESCRIPTION("GT9679 EEPROM driver");
MODULE_LICENSE("GPL");
