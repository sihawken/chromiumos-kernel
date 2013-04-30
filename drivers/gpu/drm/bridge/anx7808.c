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
#include <linux/workqueue.h>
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
	struct work_struct work;

	int working;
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

static int anx7808_vbus_power_on(void)
{
	uint8_t status;

	anx7808_set_bits(SP_TX_PLL_FILTER_CTRL6,
			 P5V_PROTECT_PD | SHORT_PROTECT_PD);
	anx7808_clear_bits(SP_TX_PLL_FILTER_CTRL11, V33_SWITCH_ON);
	anx7808_set_bits(SP_TX_PLL_FILTER_CTRL11, V33_SWITCH_ON);

	anx7808_read_reg(SP_TX_PLL_FILTER_CTRL6, &status);
	if (status & 0xc0) {
		DRM_ERROR("Failed to enable VBUS: 0x%02x.\n", status);
		return -EIO;
	}
	DRM_INFO("Enabled VBUS.\n");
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

void anx7808_rx_initialization(void)
{
	DRM_INFO("Initializing ANX7808 receiver.\n");

	anx7808_write_reg(HDMI_RX_HDMI_MUTE_CTRL_REG, AUD_MUTE | VID_MUTE);
	anx7808_set_bits(HDMI_RX_CHIP_CTRL_REG,
			 MAN_HDMI5V_DET | PLLLOCK_CKDT_EN | DIGITAL_CKDT_EN);
	anx7808_set_bits(HDMI_RX_AEC_CTRL_REG, AVC_OE);
	anx7808_set_bits(HDMI_RX_SRST_REG, HDCP_MAN_RST);
	usleep_range(1000, 2000);
	anx7808_clear_bits(HDMI_RX_SRST_REG, HDCP_MAN_RST);
	anx7808_set_bits(HDMI_RX_SRST_REG, SW_MAN_RST);
	usleep_range(1000, 2000);
	anx7808_clear_bits(HDMI_RX_SRST_REG, SW_MAN_RST);
	anx7808_set_bits(HDMI_RX_SRST_REG, TMDS_RST);
	anx7808_write_reg(HDMI_RX_AEC_EN0_REG,
			  AEC_EN07 | AEC_EN06 | AEC_EN05 | AEC_EN02);
	anx7808_write_reg(HDMI_RX_AEC_EN1_REG,
			  AEC_EN12 | AEC_EN10 | AEC_EN09 | AEC_EN08);
	anx7808_write_reg(HDMI_RX_AEC_EN2_REG,
			  AEC_EN23 | AEC_EN22 | AEC_EN21 | AEC_EN20);
	anx7808_set_bits(HDMI_RX_AEC_CTRL_REG, AVC_EN);
	anx7808_clear_bits(HDMI_RX_SYS_PWDN1_REG, PWDN_CTRL);

	anx7808_write_reg(HDMI_RX_INT_MASK1_REG, 0x00);
	anx7808_write_reg(HDMI_RX_INT_MASK2_REG, 0x00);
	anx7808_write_reg(HDMI_RX_INT_MASK3_REG, 0x00);
	anx7808_write_reg(HDMI_RX_INT_MASK4_REG, 0x00);
	anx7808_write_reg(HDMI_RX_INT_MASK5_REG, 0x00);
	anx7808_write_reg(HDMI_RX_INT_MASK6_REG, 0x00);
	anx7808_write_reg(HDMI_RX_INT_MASK7_REG, 0x00);

	DRM_INFO("Setting ange limitation for RGB input.\n");
	anx7808_set_bits(HDMI_RX_VID_DATA_RNG_CTRL_REG, R2Y_INPUT_LIMIT);
	anx7808_write_reg(HDMI_RX_CEC_CTRL_REG, CEC_RST);
	anx7808_write_reg(HDMI_RX_CEC_SPEED_CTRL_REG, CEC_SPEED_27M);
	anx7808_write_reg(HDMI_RX_CEC_CTRL_REG, CEC_RX_EN);

	DRM_INFO("Initializaing TMDS Phy.\n");
	anx7808_write_reg(HDMI_RX_TMDS_CTRL_REG2, 0x00);
	anx7808_write_reg(HDMI_RX_TMDS_CTRL_REG4, 0x28);
	anx7808_write_reg(HDMI_RX_TMDS_CTRL_REG5, 0xe3);
	anx7808_write_reg(HDMI_RX_TMDS_CTRL_REG7, 0x70);
	anx7808_write_reg(HDMI_RX_TMDS_CTRL_REG19, 0x00);
	anx7808_write_reg(HDMI_RX_TMDS_CTRL_REG21, 0x04);
	anx7808_write_reg(HDMI_RX_TMDS_CTRL_REG22, 0x38);

	DRM_INFO("Issuing HPD low.\n");
	anx7808_clear_bits(SP_TX_VID_CTRL3_REG, HPD_OUT);

	DRM_INFO("Issuing termination low.\n");
	anx7808_set_bits(HDMI_RX_TMDS_CTRL_REG6, TERM_PD);
}

void anx7808_tx_initialization(void)
{
	DRM_INFO("Initializing ANX7808 transmitter.\n");

	anx7808_set_bits(SP_TX_EXTRA_ADDR_REG, I2C_EXTRA_ADDR);
	anx7808_clear_bits(SP_TX_EXTRA_ADDR_REG, I2C_STRETCH_DISABLE);
	anx7808_set_bits(SP_TX_HDCP_CTRL, LINK_POLLING);
	anx7808_clear_bits(SP_TX_HDCP_CTRL, AUTO_START | AUTO_EN);
	anx7808_set_bits(SP_TX_LINK_DEBUG_REG, M_VID_DEBUG);
	anx7808_set_bits(SP_TX_DEBUG_REG1,
			 FORCE_HPD | FORCE_PLL_LOCK | POLLING_EN);
	anx7808_set_bits(SP_TX_PLL_FILTER_CTRL11, AUX_TERM_50OHM);
	anx7808_clear_bits(SP_TX_PLL_FILTER_CTRL6,
			   P5V_PROTECT_PD | SHORT_PROTECT_PD);
	anx7808_set_bits(SP_TX_ANALOG_DEBUG_REG2, POWERON_TIME_1P5MS);
	anx7808_set_bits(SP_TX_HDCP_CTRL0_REG, BKSV_SRM_PASS | KSVLIST_VLD);

	anx7808_write_reg(SP_TX_ANALOG_CTRL, 0xC5);
	anx7808_write_reg(I2C_GEN_10US_TIMER0, 0x0e);
	anx7808_write_reg(I2C_GEN_10US_TIMER1, 0x01);

	anx7808_write_reg(SP_TX_DP_POLLING_CTRL_REG, AUTO_POLLING_DISABLE);
	anx7808_write_reg(SP_TX_LINK_CHK_TIMER, 0x1D);

	anx7808_set_bits(SP_TX_MISC_CTRL_REG, EQ_TRAINING_LOOP);

	anx7808_write_reg(SP_COMMON_INT_MASK1, 0x00);
	anx7808_write_reg(SP_COMMON_INT_MASK2, 0x00);
	anx7808_write_reg(SP_COMMON_INT_MASK3, 0x00);
	anx7808_write_reg(SP_COMMON_INT_MASK4, 0x00);
	anx7808_write_reg(SP_INT_MASK, 0x90);
	anx7808_write_reg(SP_TX_INT_CTRL_REG, 0x01);
	anx7808_write_reg(0x7020, 0xa2);
	anx7808_write_reg(0x7021, 0x7e);
	anx7808_write_reg(0x701f, 0x04);

	anx7808_write_reg(SP_TX_LT_CTRL_REG0, 0x19);
	anx7808_write_reg(SP_TX_LT_CTRL_REG4, 0x1b);
	anx7808_write_reg(SP_TX_LT_CTRL_REG7, 0x22);
	anx7808_write_reg(SP_TX_LT_CTRL_REG9, 0x23);
	anx7808_write_reg(SP_TX_LT_CTRL_REG14, 0x09);
	anx7808_write_reg(SP_TX_LT_CTRL_REG17, 0x16);
	anx7808_write_reg(SP_TX_LT_CTRL_REG19, 0x1F);
	anx7808_write_reg(SP_TX_LT_CTRL_REG1, 0x26);
	anx7808_write_reg(SP_TX_LT_CTRL_REG5, 0x28);
	anx7808_write_reg(SP_TX_LT_CTRL_REG8, 0x2F);
	anx7808_write_reg(SP_TX_LT_CTRL_REG15, 0x10);
	anx7808_write_reg(SP_TX_LT_CTRL_REG18, 0x1F);
	anx7808_write_reg(SP_TX_LT_CTRL_REG2, 0x36);
	anx7808_write_reg(SP_TX_LT_CTRL_REG6, 0x3c);
	anx7808_write_reg(SP_TX_LT_CTRL_REG16, 0x18);
	anx7808_write_reg(SP_TX_LT_CTRL_REG3, 0x3F);
}

static void anx7808_set_hpd(void)
{
	DRM_INFO("Issuing HPD high.\n");
	anx7808_set_bits(SP_TX_VID_CTRL3_REG, HPD_OUT);

	DRM_INFO("Issuing termination high.\n");
	anx7808_clear_bits(HDMI_RX_TMDS_CTRL_REG6, TERM_PD);
}

static int anx7808_config_hdmi_input(void)
{
	int i;
	uint8_t sys_status, hresl, hresh, vresl, vresh;
	uint16_t hres, vres;

	for (i = 0; i < 16; i++) {
		anx7808_read_reg(HDMI_RX_SYS_STATUS_REG, &sys_status);
		if (sys_status & TMDS_CLOCK_DET)
			break;
		DRM_ERROR("Waiting for HDMI clock.\n");
		msleep(500);
	}
	if (i == 16) {
		DRM_ERROR("Failed to detect HDMI clock.\n");
		return -EFAULT;
	}

	for (i = 0; i < 16; i++) {
		anx7808_read_reg(HDMI_RX_SYS_STATUS_REG, &sys_status);

		if (sys_status & TMDS_DE_DET)
			break;
		DRM_ERROR("Waiting for HDMI signal.\n");
		msleep(500);
	}
	if (i == 16) {
		DRM_ERROR("Failed to detect HDMI signal.\n");
		return -EFAULT;
	}

	anx7808_read_reg(HDMI_RX_HTOTAL_LOW, &hresl);
	anx7808_read_reg(HDMI_RX_HTOTAL_HIGH, &hresh);
	anx7808_read_reg(HDMI_RX_VTOTAL_LOW, &vresl);
	anx7808_read_reg(HDMI_RX_VTOTAL_HIGH, &vresh);
	hres = hresl | (hresh << 8);
	vres = vresl | (vresh << 8);
	DRM_INFO("Video resolution: %dx%d\n", hres, vres);

	anx7808_write_reg(HDMI_RX_HDMI_MUTE_CTRL_REG, 0x00);

	return 0;
}

static void anx7808_work_func(struct work_struct *work)
{
	uint8_t hdmi_connection = 0;
	int err;

	if (anx7808->working)
		return;
	anx7808->working = 1;

	anx7808_power_on();
	anx7808_clear_bits(SP_POWERD_CTRL_REG, REGISTER_PD);
	anx7808_clear_bits(SP_POWERD_CTRL_REG, TOTAL_PD);

	anx7808_aux_reset();

	anx7808_rx_initialization();
	anx7808_tx_initialization();

	anx7808_vbus_power_on();
	msleep(200);

	err = anx7808_aux_dpcd_read(0x00, 0x05, 0x18, 1, &hdmi_connection);
	if (err)
		goto err;
	if ((hdmi_connection & 0x41) != 0x41) {
		DRM_ERROR("HDMI connection not found: 0x%02x\n",
			  hdmi_connection);
		goto err;
	}

	anx7808_set_hpd();

	msleep(100);
	err = anx7808_config_hdmi_input();
	if (err)
		goto err;

	anx7808->working = 0;
	return;
err:
	DRM_ERROR("Error configuring anx7808 chip: %d", err);
	DRM_ERROR("Powering off");
	anx7808_power_off();
	anx7808->working = 0;
}

static irqreturn_t anx7808_cable_det_isr(int irq, void *data)
{
	if (gpio_get_value(anx7808->cable_det_gpio)) {
		DRM_INFO("Detected cable insertion.\n");
		schedule_work(&anx7808->work);
	} else {
		DRM_INFO("Detected cable removal.\n");
	}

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

	INIT_WORK(&anx7808->work, anx7808_work_func);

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
