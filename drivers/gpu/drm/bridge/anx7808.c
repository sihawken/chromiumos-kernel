/*
 * Copyright (C) 2013 Google, Inc.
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
 * Based on code obtained from Analogix Inc.
 *
 */

#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of_gpio.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>
#include "drmP.h"
#include "anx7808regs.h"

#define ANX7808_DEVICE_ID 0x7808

struct anx7808_data {
	int pd_gpio;
	int reset_gpio;
	int intp_gpio;
	int cable_det_gpio;
	int cable_det_irq;
	struct regulator *vdd_mydp;
	struct i2c_client *client;
	struct i2c_client *tx_p1_dummy;
	struct i2c_client *tx_p2_dummy;
	struct i2c_client *rx_p0_dummy;
	struct i2c_client *rx_p1_dummy;
};

static struct anx7808_data *anx7808;

static int anx7808_read_reg(uint16_t addr, uint8_t *value)
{
	int ret = 0;

	anx7808->client->addr = (addr >> 9);
	ret = i2c_smbus_read_byte_data(anx7808->client, addr & 0xff);
	if (ret < 0) {
		DRM_ERROR("Failed to read i2c addr=%04x.\n", addr);
		return ret;
	}
	*value = ret;
	return 0;
}

static int anx7808_write_reg(uint16_t addr, uint8_t value)
{
	int ret = 0;

	anx7808->client->addr = (addr >> 9);
	ret = i2c_smbus_write_byte_data(anx7808->client, addr & 0xff, value);
	if (ret < 0) {
		DRM_ERROR("Failed to write i2c addr=%04x.\n", addr);
		return -EIO;
	}
	return 0;
}

static int anx7808_set_mask(uint16_t addr, uint8_t value, uint8_t mask)
{
	uint8_t c;
	int ret = 0;
	ret = anx7808_read_reg(addr, &c);
	if (ret < 0)
		return ret;
	return anx7808_write_reg(addr, (c & ~mask) | (value & mask));
}

static int anx7808_set_bits(uint16_t addr, uint8_t bits)
{
	uint8_t c;
	int ret = 0;
	ret = anx7808_read_reg(addr, &c);
	if (ret)
		return ret;
	return anx7808_write_reg(addr, c | bits);
}

static int anx7808_clear_bits(uint16_t addr, uint8_t bits)
{
	uint8_t c;
	int ret = 0;
	ret = anx7808_read_reg(addr, &c);
	if (ret)
		return ret;
	return anx7808_write_reg(addr, c & (~bits));
}

static int anx7808_power_on(void)
{
	int ret = 0;

	DRM_INFO("Powering on ANX7808.\n");

	gpio_set_value(anx7808->reset_gpio, 0);
	usleep_range(1000, 2000);
	gpio_set_value(anx7808->pd_gpio, 0);
	usleep_range(2000, 4000);
	ret = regulator_enable(anx7808->vdd_mydp);
	if (ret < 0) {
		DRM_ERROR("Failed to power on ANX7808: %d", ret);
		return ret;
	}
	msleep(20);
	gpio_set_value(anx7808->reset_gpio, 1);
	return 0;
}

static int anx7808_power_off(void)
{
	int ret = 0;

	DRM_INFO("Powering off ANX7808.\n");

	gpio_set_value(anx7808->reset_gpio, 0);
	usleep_range(1000, 2000);
	ret = regulator_disable(anx7808->vdd_mydp);
	if (ret < 0) {
		DRM_ERROR("Failed to power off ANX7808: %d", ret);
		return ret;
	}
	usleep_range(5000, 10000);
	gpio_set_value(anx7808->pd_gpio, 1);
	usleep_range(1000, 2000);
	return ret;
}

static int anx7808_chip_located(void)
{
	int ret = 0;
	uint16_t id;
	uint8_t idh = 0, idl = 0;
	ret |= anx7808_read_reg(SP_TX_DEV_IDL_REG, &idl);
	ret |= anx7808_read_reg(SP_TX_DEV_IDH_REG, &idh);
	if (ret)
		return ret;
	id = idl | (idh << 8);
	if (id != ANX7808_DEVICE_ID) {
		DRM_ERROR("ANX7808 not found.\n");
		return -ENODEV;
	}
	DRM_INFO("ANX7808 found.\n");
	return 0;
}

static void anx7808_aux_reset(void)
{
	DRM_INFO("Resetting AUX channel.\n");

	anx7808_clear_bits(SP_TX_DEBUG_REG1, HPD_POLLING_EN | POLLING_EN);
	anx7808_set_bits(SP_TX_RST_CTRL2_REG, AUX_RST);
	usleep_range(1000, 2000);
	anx7808_clear_bits(SP_TX_RST_CTRL2_REG, AUX_RST);
	anx7808_set_bits(SP_TX_DEBUG_REG1, HPD_POLLING_EN | POLLING_EN);
}

static int anx7808_aux_wait(void)
{
	int i;
	uint8_t status;

	for (i = 0; i < 100; i++) {
		anx7808_read_reg(SP_TX_AUX_STATUS, &status);
		if (!(status & AUX_BUSY))
			break;
	}

	if (status & 0x0F) {
		DRM_ERROR("Failed to read AUX channel: 0x%02x\n", status);
		anx7808_aux_reset();
		return -EIO;
	}
	return 0;
}

static int anx7808_aux_read(uint8_t addrh, uint8_t addrm,
	uint8_t addrl, uint8_t cmd, uint8_t count, uint8_t *pBuf)
{
	int i;
	int err;

	DRM_INFO("Reading AUX channel.\n");

	anx7808_write_reg(SP_TX_BUF_DATA_COUNT_REG, 0x80);
	anx7808_write_reg(SP_TX_AUX_CTRL_REG, ((count - 1) << 4) | cmd);
	anx7808_write_reg(SP_TX_AUX_ADDR_7_0_REG, addrl);
	anx7808_write_reg(SP_TX_AUX_ADDR_15_8_REG, addrm);
	anx7808_set_mask(SP_TX_AUX_ADDR_19_16_REG, addrh, 0x0f);
	anx7808_set_bits(SP_TX_AUX_CTRL_REG2, AUX_OP_EN);
	usleep_range(2000, 4000);

	for (i = 0; i < 4; i++) {
		err = anx7808_aux_wait();
		if (err == 0)
			break;
	}
	if (err)
		return err;

	for (i = 0; i < count; i++)
		anx7808_read_reg(SP_TX_BUF_DATA_0_REG + i, pBuf + i);

	return 0;
}

static int anx7808_aux_dpcd_read(uint8_t addrh, uint8_t addrm,
	uint8_t addrl, uint8_t count, uint8_t *pBuf)
{
	return anx7808_aux_read(addrh, addrm, addrl, 0x09, count, pBuf);
}

static irqreturn_t anx7808_cable_det_isr(int irq, void *data)
{
	uint8_t version;

	if (gpio_get_value(anx7808->cable_det_gpio))
		DRM_INFO("Detected cable insertion.\n");
	else
		DRM_INFO("Detected cable removal.\n");

	anx7808_power_on();
	anx7808_clear_bits(SP_POWERD_CTRL_REG, REGISTER_PD);
	anx7808_clear_bits(SP_POWERD_CTRL_REG, TOTAL_PD);

	anx7808_aux_dpcd_read(0x00, 0x05, 0x23, 1, &version);
	DRM_DEBUG("ANX7730 Firmware version 0x%02x.\n", (version & 0x7f));

	return IRQ_HANDLED;
}

static void anx7808_free_gpios(void)
{
	gpio_free(anx7808->cable_det_gpio);
	gpio_free(anx7808->intp_gpio);
	gpio_free(anx7808->reset_gpio);
	gpio_free(anx7808->pd_gpio);
}

static void unregister_i2c_clients(void)
{
	if (anx7808->rx_p1_dummy)
		i2c_unregister_device(anx7808->rx_p1_dummy);
	if (anx7808->rx_p0_dummy)
		i2c_unregister_device(anx7808->rx_p0_dummy);
	if (anx7808->tx_p2_dummy)
		i2c_unregister_device(anx7808->tx_p2_dummy);
	if (anx7808->tx_p1_dummy)
		i2c_unregister_device(anx7808->tx_p1_dummy);
}

static int anx7808_probe(struct i2c_client *client,
			const struct i2c_device_id *id)
{
	int ret = 0;
	struct device_node *node = client->dev.of_node;

	DRM_INFO("Allocating platform data.\n");
	anx7808 = devm_kzalloc(&client->dev, sizeof(struct anx7808_data),
			       GFP_KERNEL);
	if (!anx7808) {
		DRM_ERROR("Failed to allocate platform_data.\n");
		return -ENOMEM;
	}

	DRM_INFO("Looking up GPIOs and regulator.\n");
	anx7808->vdd_mydp = regulator_get(&client->dev, "vdd_mydp");
	if (IS_ERR(anx7808->vdd_mydp)) {
		DRM_ERROR("Failed to find regulator vdd_mydp.\n");
		return PTR_ERR(anx7808->vdd_mydp);
	}

	anx7808->pd_gpio = of_get_named_gpio(node, "pd-gpio", 0);
	if (!gpio_is_valid(anx7808->pd_gpio)) {
		DRM_ERROR("Failed to locate pd-gpio.\n");
		ret = anx7808->pd_gpio;
		goto err_reg;
	}

	anx7808->reset_gpio = of_get_named_gpio(node, "reset-gpio", 0);
	if (!gpio_is_valid(anx7808->reset_gpio)) {
		DRM_ERROR("Failed to locate reset-gpio.\n");
		ret = anx7808->reset_gpio;
		goto err_reg;
	}

	anx7808->intp_gpio = of_get_named_gpio(node, "intp-gpio", 0);
	if (!gpio_is_valid(anx7808->intp_gpio)) {
		DRM_ERROR("Failed to locate intp-gpio.\n");
		ret = anx7808->intp_gpio;
		goto err_reg;
	}

	anx7808->cable_det_gpio = of_get_named_gpio(node, "cable-det-gpio", 0);
	if (!gpio_is_valid(anx7808->cable_det_gpio)) {
		DRM_ERROR("Failed to locate cable-det-gpio.\n");
		ret = anx7808->cable_det_gpio;
		goto err_reg;
	}

	DRM_INFO("Initializing GPIOs.\n");
	ret = gpio_request_one(anx7808->pd_gpio, GPIOF_OUT_INIT_HIGH,
			       "anx7808_pd_gpio");
	if (ret) {
		DRM_ERROR("Failed to request pd_gpio.\n");
		goto err_gpio;
	}

	ret = gpio_request_one(anx7808->reset_gpio, GPIOF_OUT_INIT_LOW,
			       "anx7808_reset_gpio");
	if (ret) {
		DRM_ERROR("Failed to request reset_gpio.\n");
		goto err_gpio;
	}

	ret = gpio_request_one(anx7808->intp_gpio, GPIOF_DIR_IN,
			       "anx7808_intp_gpio");
	if (ret) {
		DRM_ERROR("Failed to request intp_gpio.\n");
		goto err_gpio;
	}

	ret = gpio_request_one(anx7808->cable_det_gpio, GPIOF_DIR_IN,
			       "anx7808_cable_det_gpio");
	if (ret) {
		DRM_ERROR("Failed to request cable_det_gpio.\n");
		goto err_gpio;
	}

	anx7808->client = client;
	if (!((anx7808->client->addr) == TX_P0 >> 1)) {
		DRM_ERROR("I2C client address %02x != expected value %02x.\n",
			  anx7808->client->addr, TX_P0 >> 1);
		goto err_i2c;
	}
	anx7808->tx_p1_dummy = i2c_new_dummy(client->adapter, TX_P1 >> 1);
	if (!anx7808->tx_p1_dummy) {
		DRM_ERROR("Failed to reserve i2c bus %02x.\n", TX_P1 >> 1);
		ret = -EINVAL;
		goto err_i2c;
	}
	anx7808->tx_p2_dummy = i2c_new_dummy(client->adapter, TX_P2 >> 1);
	if (!anx7808->tx_p2_dummy) {
		DRM_ERROR("Failed to reserve i2c bus %02x.\n", TX_P2 >> 1);
		ret = -EINVAL;
		goto err_i2c;
	}
	anx7808->rx_p0_dummy = i2c_new_dummy(client->adapter, RX_P0 >> 1);
	if (!anx7808->rx_p0_dummy) {
		DRM_ERROR("Failed to reserve i2c bus %02x.\n", RX_P0 >> 1);
		ret = -EINVAL;
		goto err_i2c;
	}
	anx7808->rx_p1_dummy = i2c_new_dummy(client->adapter, RX_P1 >> 1);
	if (!anx7808->rx_p1_dummy) {
		DRM_ERROR("Failed to reserve i2c bus %02x.\n", RX_P1 >> 1);
		ret = -EINVAL;
		goto err_i2c;
	}

	DRM_INFO("Probing ANX7808.\n");
	anx7808_power_on();
	ret = anx7808_chip_located();
	anx7808_power_off();
	if (ret)
		goto err_i2c;

	anx7808->cable_det_irq = gpio_to_irq(anx7808->cable_det_gpio);
	if (anx7808->cable_det_irq < 0) {
		DRM_ERROR("Failed to get gpio irq.\n");
		goto err_i2c;
	}

	ret = request_threaded_irq(anx7808->cable_det_irq,
				   NULL,
				   anx7808_cable_det_isr,
				   IRQF_TRIGGER_RISING | IRQF_TRIGGER_FALLING,
				   "anx7808_cable_det",
				   anx7808);
	if (ret < 0) {
		DRM_ERROR("Failed to request irq.\n");
		goto err_i2c;
	}

	DRM_INFO("ANX7808 initialization successful.\n");

	return 0;

err_i2c:
	unregister_i2c_clients();
err_gpio:
	anx7808_free_gpios();
err_reg:
	regulator_put(anx7808->vdd_mydp);
	return ret;
}

static int anx7808_remove(struct i2c_client *client)
{
	anx7808_free_gpios();
	unregister_i2c_clients();
	regulator_put(anx7808->vdd_mydp);
	return 0;
}

static const struct i2c_device_id anx7808_id[] = {
	{ "anx7808", 0 },
	{ }
};

MODULE_DEVICE_TABLE(i2c, anx7808_id);

static struct i2c_driver anx7808_driver = {
	.driver = {
		.name = "anx7808",
		.owner = THIS_MODULE,
	},
	.probe = anx7808_probe,
	.remove = anx7808_remove,
	.id_table = anx7808_id,
};

static int __init anx7808_init(void)
{
	int ret = 0;

	ret = i2c_add_driver(&anx7808_driver);
	if (ret < 0)
		DRM_ERROR("Failed to register anx7808 i2c driver.\n");
	return ret;
}

static void __exit anx7808_exit(void)
{
	i2c_del_driver(&anx7808_driver);
}

module_init(anx7808_init);
module_exit(anx7808_exit);

MODULE_DESCRIPTION("ANX7808 driver");
MODULE_AUTHOR("Jeremy Thorpe <jeremyt@google.com>");
MODULE_LICENSE("GPL");
