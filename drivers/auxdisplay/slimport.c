/*
 * Copyright(c) 2012, LG Electronics Inc. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */

#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/gpio.h>
#include <linux/i2c.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_data/slimport_device.h>
#include <linux/of_gpio.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>
#include <linux/types.h>
#include <linux/slimport.h>

#include "slimport_tx_drv.h"

struct i2c_client *anx7808_client;

struct anx7808_data {
	struct mutex    lock;

	int gpio_cbl_det;
	int gpio_int;
	int gpio_reset;
	int gpio_p_dwn;

	struct i2c_client *client;
	struct regulator *dvdd;
	int free_plat_data;
};

/*
#ifdef HDCP_EN
static bool hdcp_enable = 1;
#else
static bool hdcp_enable = 0;
#endif
*/

static int initialized = 0;
static unchar slimport_link_bw = 0;

int sp_read_reg(uint8_t slave_addr, uint8_t offset, uint8_t *buf)
{
	int ret = 0;

	anx7808_client->addr = (slave_addr >> 1);
	ret = i2c_smbus_read_byte_data(anx7808_client, offset);
	if (ret < 0) {
		pr_err("%s: failed to read i2c addr=%x\n",
				__func__, slave_addr);
		return ret;
	}
	*buf = (uint8_t) ret;

	pr_err("reading register %x %x = %x\n", slave_addr, offset, ret);

	return 0;
}

void anx7808_dumpregs(void)
{
	int i;
	int banks[5] = {0x70, 0x72, 0x7a, 0x7e, 0x80};
	int x[16];
	uint8_t c;
	for (i = 0; i < 0x500; i++) {
		sp_read_reg(banks[i>>8], i&0xff, &c);
		x[i&0xf] = c;
		if ((i&0xf) == 0xf) {
			printk(KERN_ERR"anxregs: %02x %02x: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n", banks[i>>8], i & 0xf0, x[0], x[1], x[2], x[3], x[4], x[5], x[6], x[7], x[8], x[9], x[10], x[11], x[12], x[13], x[14], x[15]);
		}
		if ((i&0xff) == 0xff) {
			printk(KERN_ERR"");
		}
	}
}

int sp_write_reg(uint8_t slave_addr, uint8_t offset, uint8_t value)
{
	int ret = 0;

	pr_err("writing register %x %x = %x\n", slave_addr, offset, value);

	anx7808_client->addr = (slave_addr >> 1);
	ret = i2c_smbus_write_byte_data(anx7808_client, offset, value);
	if (ret < 0) {
		pr_err("%s: failed to write i2c addr=%x\n",
				__func__, slave_addr);
	}
	return ret;
}

void sp_tx_hardware_poweron(void)
{
	struct anx7808_data *anx7808 = i2c_get_clientdata(anx7808_client);

	gpio_set_value(anx7808->gpio_reset, 0);
	msleep(1);
	gpio_set_value(anx7808->gpio_p_dwn, 0);
	msleep(2);
	regulator_enable(anx7808->dvdd);
	msleep(20);
	gpio_set_value(anx7808->gpio_reset, 1);

	pr_info("%s: anx7808 power on\n", __func__);
}

void sp_tx_hardware_powerdown(void)
{
	struct anx7808_data *anx7808 = i2c_get_clientdata(anx7808_client);

	gpio_set_value(anx7808->gpio_reset, 0);
	msleep(1);
	regulator_disable(anx7808->dvdd);
	msleep(5);
	gpio_set_value(anx7808->gpio_p_dwn, 1);
	msleep(1);

	pr_info("%s: anx7808 power down\n", __func__);
}

int slimport_read_edid_block(int block, uint8_t *edid_buf)
{
	char *xp;
	int i;

	if (!initialized)
		return -1;

	printk(KERN_ERR"Reading EDID block %d", block);
	if (block < 2) {
		memcpy(edid_buf, bedid_firstblock, sizeof(bedid_firstblock));
	} else if (block == 1) {
		memcpy(edid_buf, bedid_extblock, sizeof(bedid_extblock));
	} else {
		pr_err("%s: block number %d is invalid\n", __func__, block);
		return -EINVAL;
	}

	for (i = 0; i < 8; i++) {
		xp = edid_buf + 0x10 * i;
		printk(KERN_ERR"EDID: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n", xp[0], xp[1], xp[2], xp[3], xp[4], xp[5], xp[6], xp[7], xp[8], xp[9], xp[10], xp[11], xp[12], xp[13], xp[14], xp[15]);
	}

	return 0;
}
EXPORT_SYMBOL(slimport_read_edid_block);

/*
static void slimport_cable_plug_proc(struct anx7808_data *anx7808)
{
	if (gpio_get_value_cansleep(anx7808->gpio_cbl_det)) {
		msleep(50);
		if (gpio_get_value_cansleep(anx7808->gpio_cbl_det)) {
			if (sp_tx_pd_mode) {
				sp_tx_pd_mode = 0;
				sp_tx_hardware_poweron();
				sp_tx_power_on(SP_TX_PWR_REG);
				sp_tx_power_on(SP_TX_PWR_TOTAL);
				hdmi_rx_initialization();
				sp_tx_initialization();
				sp_tx_vbus_poweron();
				msleep(200);
				if (!sp_tx_get_cable_type()) {
					pr_err("%s:AUX ERR\n", __func__);
					pr_err("%s:Continuing anyway.\n", __func__);
				}
			}
			if (sp_tx_rx_anx7730) {
				if (sp_tx_get_hdmi_connection())
					sp_tx_set_sys_state(STATE_PARSE_EDID);
			} else if (sp_tx_rx_mydp) {
				if (sp_tx_get_dp_connection())
					sp_tx_set_sys_state(STATE_PARSE_EDID);
			} else {
				if (sp_tx_get_vga_connection()) {
					sp_tx_send_message(MSG_CLEAR_IRQ);
					sp_tx_set_sys_state(STATE_PARSE_EDID);
				}
			}
		}
	} else if (sp_tx_pd_mode == 0) {
		sp_tx_vbus_powerdown();
		sp_tx_power_down(SP_TX_PWR_REG);
		sp_tx_power_down(SP_TX_PWR_TOTAL);
		sp_tx_hardware_powerdown();
		sp_tx_pd_mode = 1;
		sp_tx_link_config_done = 0;
		sp_tx_hw_lt_enable = 0;
		sp_tx_hw_lt_done = 0;
		sp_tx_rx_anx7730 = 0;
		sp_tx_rx_mydp = 0;
		sp_tx_set_sys_state(STATE_CABLE_PLUG);
	}
}

static void slimport_edid_proc(void)
{
	sp_tx_edid_read();

	if (bedid_break)
		pr_err("%s: EDID corruption!\n", __func__);
	hdmi_rx_set_hpd(1);
	hdmi_rx_set_termination(1);
	sp_tx_set_sys_state(STATE_CONFIG_HDMI);
}
*/

static void slimport_config_output(void)
{
		sp_tx_clean_hdcp();
		sp_tx_set_colorspace();
		sp_tx_avi_setup();
		sp_tx_config_packets(AVI_PACKETS);
		sp_tx_enable_video_input(1);
		sp_tx_set_sys_state(STATE_HDCP_AUTH);
}

static void slimport_playback_proc(void)
{
	if (!anx7808_ver_ba)
		sp_tx_set_3d_packets();
}

/*
static void slimport_main_proc(struct anx7808_data *anx7808)
{
	mutex_lock(&anx7808->lock);

	if (!sp_tx_pd_mode) {
		sp_tx_int_irq_handler();
		hdmi_rx_int_irq_handler();
	}

	if (sp_tx_system_state == STATE_CABLE_PLUG)
		slimport_cable_plug_proc(anx7808);

	if (sp_tx_system_state == STATE_PARSE_EDID)
		slimport_edid_proc();

	if (sp_tx_system_state == STATE_CONFIG_HDMI)
		sp_tx_config_hdmi_input();

	if (sp_tx_system_state == STATE_LINK_TRAINING) {
		if (!sp_tx_lt_pre_config())
			sp_tx_hw_link_training();
	}

	if (sp_tx_system_state == STATE_CONFIG_OUTPUT)
		slimport_config_output();

	if (sp_tx_system_state == STATE_HDCP_AUTH) {
		if (hdcp_enable && (sp_tx_rx_anx7730
			|| sp_tx_rx_mydp)) {
			sp_tx_hdcp_process();
		} else {
			sp_tx_power_down(SP_TX_PWR_HDCP);
			sp_tx_video_mute(0);
			sp_tx_show_infomation();
			sp_tx_set_sys_state(STATE_PLAY_BACK);
		}
	}

	if (sp_tx_system_state == STATE_PLAY_BACK)
		slimport_playback_proc();

	mutex_unlock(&anx7808->lock);
}
*/

static uint8_t anx7808_chip_detect(void)
{
	return sp_tx_chip_located();
}

static void anx7808_chip_initial(void)
{
	sp_tx_variable_init();
	sp_tx_vbus_powerdown();
	sp_tx_hardware_powerdown();
	sp_tx_set_sys_state(STATE_CABLE_PLUG);
}

static void anx7808_free_gpio(struct anx7808_data *anx7808)
{
	gpio_free(anx7808->gpio_cbl_det);
	gpio_free(anx7808->gpio_int);
	gpio_free(anx7808->gpio_reset);
	gpio_free(anx7808->gpio_p_dwn);
}

static int  anx7808_system_init(void)
{
	int ret = 0;

	ret = anx7808_chip_detect();
	if (ret == 0) {
		pr_err("%s : failed to detect anx7808\n", __func__);
		return -ENODEV;
	}

	anx7808_chip_initial();
	return 0;
}

static irqreturn_t anx7808_cbl_det_isr(int irq, void *data)
{
	struct anx7808_data *anx7808 = data;

	if (gpio_get_value(anx7808->gpio_cbl_det)) {
		pr_info("%s : detect cable insertion\n", __func__);
	} else {
		pr_info("%s : detect cable removal\n", __func__);
	}
	return IRQ_HANDLED;
}

static void hack_init(const char* control) {
	int i;
	uint8_t settings[27] = {
	0x72, 0x08, 0x83,
	0x72, 0xf1, 0x40,
	0x7e, 0xe3, 0xe9,
	0x70, 0xa0, 0x0a,
	0x70, 0xa3, 0x01,
	0x70, 0xd9, 0x01,
	0x72, 0xe5, 0xc5,
	0x7e, 0x56, 0x70,
	0x7e, 0x59, 0x4a};
	for (i = 0; i < 9; i++) {
		if (control[i] == '1') {
			sp_write_reg(settings[i*3], settings[i*3+1], settings[i*3+2]);
		}
	}
}

static int anx7808_init(void);

static ssize_t anx7808_debugfs_write (struct file *f, const char __user *u, size_t size, loff_t *l) {
	char x[0x100];
	char *unext;
	int bank, reg, value, control;

	switch (u[0]) {
	case 'A':
		if (initialized == 0) {
			anx7808_init();
		}
		break;
	case 'a':
		hack_init(&u[1]);
		break;
	case 'b':
		control = simple_strtol(&u[1], &unext, 16);
		hdmi_rx_initialization(control);
		break;
	case 'c':
		printk(KERN_ERR"slimport_is_connected() returns %x\n", slimport_is_connected());
		break;
	case 'd':
		sp_tx_hardware_powerdown();
		break;
	case 'e':
		sp_tx_edid_read();
		slimport_read_edid_block(0, x);
		slimport_read_edid_block(0x80, x);
		break;
	case 'f':
		sp_tx_initialization();
		break;
	case 'g':
		sp_tx_vbus_poweron();
		break;
	case 'h':
		sp_tx_config_hdmi_input();
		break;
	case 'i':
		sp_tx_int_irq_handler();
		break;
	case 'j':
		hdmi_rx_int_irq_handler();
		break;
	case 'k':
		initialized = 1;
		break;
	case 'l':
		sp_tx_hw_link_training();
		break;
	case 'm':
		sp_tx_set_link_bw();
		break;
	case 'o':
		slimport_config_output();
		break;
	case 'p':
		sp_tx_power_on(SP_TX_PWR_REG);
		sp_tx_power_on(SP_TX_PWR_TOTAL);
		break;
	case 'q':
		bank = simple_strtol(&u[1], &unext, 16);
		reg = simple_strtol(&unext[1], &unext, 16);
		sp_read_reg(bank, reg, x);
		break;
	case 'r':
		anx7808_dumpregs();
		break;
	case 's':
		sp_tx_power_down(SP_TX_PWR_REG);
		sp_tx_power_down(SP_TX_PWR_TOTAL);
		break;
	case 't':
		sp_tx_get_cable_type();
		break;
	case 'u':
		sp_tx_hardware_poweron();
		break;
	case 'w':
		bank = simple_strtol(&u[1], &unext, 16);
		reg = simple_strtol(&unext[1], &unext, 16);
		value = simple_strtol(&unext[1], NULL, 16);
		sp_write_reg(bank, reg, value);
		break;
	case 'x':
		sp_tx_power_down(SP_TX_PWR_AUDIO);
		break;
	case 'y':
		sp_tx_power_down(SP_TX_PWR_HDCP);
		break;
	case 'z':
		slimport_playback_proc();
		break;
	default:
		printk(KERN_ERR"anx7808_debugfs_write no-op\n.");
	}
	return size;
}

static struct file_operations anx7808_debugfs_file_operations = {
	.write = anx7808_debugfs_write,
};

static int anx7808_i2c_probe(struct i2c_client *client,
			const struct i2c_device_id *id)
{
	printk(KERN_ERR"anx7808_i2c_probe called.\n");

	anx7808_client = client;

	debugfs_create_file("anx", 0222, NULL, NULL, &anx7808_debugfs_file_operations);

	return 0;
}

static int anx7808_init(void) {

	struct device *dev = &anx7808_client->dev;
	struct anx7808_data *anx7808;
	int ret = 0;

	if (!i2c_check_functionality(anx7808_client->adapter,
			I2C_FUNC_SMBUS_I2C_BLOCK)) {
		pr_err("%s: i2c bus does not support the anx7808\n", __func__);
		ret = -ENODEV;
		goto exit;
	}

	anx7808 = kzalloc(sizeof(struct anx7808_data), GFP_KERNEL);
	if (!anx7808) {
		pr_err("%s: failed to allocate driver data\n", __func__);
		ret = -ENOMEM;
		goto exit;
	}

	i2c_set_clientdata(anx7808_client, anx7808);

	mutex_init(&anx7808->lock);

	/* Fill platform data with device tree data */
	anx7808->dvdd = regulator_get(dev, "dvdd_mydp");
	anx7808->gpio_p_dwn = of_get_named_gpio(dev->of_node, "pd-gpio", 0);
	anx7808->gpio_reset = of_get_named_gpio(dev->of_node, "reset-gpio", 0);
	anx7808->gpio_cbl_det = of_get_named_gpio(dev->of_node, "cable-det-gpio", 0);

	sp_tx_hardware_poweron();
	sp_tx_power_on(SP_TX_PWR_REG);
	sp_tx_power_on(SP_TX_PWR_TOTAL);

	msleep(10);

	sp_tx_edid_read();

	msleep(10);

	ret = anx7808_system_init();
	if (ret) {
		pr_err("%s: failed to initialize anx7808\n", __func__);
		goto err1;
	}

	anx7808_client->irq = gpio_to_irq(anx7808->gpio_cbl_det);
	if (anx7808_client->irq < 0) {
		pr_err("%s : failed to get gpio irq\n", __func__);
		goto err2;
	}

	ret = request_threaded_irq(anx7808_client->irq, NULL, anx7808_cbl_det_isr,
					IRQF_TRIGGER_RISING | IRQF_TRIGGER_FALLING,
					"anx7808", anx7808);
	if (ret  < 0) {
		pr_err("%s : failed to request irq \n", __func__);
		goto err2;
	}

	goto exit;

err2:
	free_irq(anx7808_client->irq, anx7808);
err1:
	anx7808_free_gpio(anx7808);
	anx7808_client = NULL;
	kfree(anx7808);
exit:
	return ret;
}

bool slimport_is_connected(void)
{
	bool result = false;

	struct anx7808_data *anx7808 = i2c_get_clientdata(anx7808_client);

	if (!initialized)
		return false;

	if (!anx7808_client)
		return false;

	mutex_lock(&anx7808->lock);

	if (gpio_get_value_cansleep(anx7808->gpio_cbl_det)) {
		mdelay(10);
		if (gpio_get_value_cansleep(anx7808->gpio_cbl_det)) {
			pr_info("%s : Slimport Dongle is detected\n", __func__);
			result = true;
		}
	}

	mutex_unlock(&anx7808->lock);

	return result;
}
EXPORT_SYMBOL(slimport_is_connected);

unchar sp_get_link_bw(void)
{
	return slimport_link_bw;
}
EXPORT_SYMBOL(sp_get_link_bw);

void sp_set_link_bw(unchar link_bw)
{
	slimport_link_bw = link_bw;
}
EXPORT_SYMBOL(sp_set_link_bw);

static int anx7808_i2c_remove(struct i2c_client *client)
{
	struct anx7808_data *anx7808 = i2c_get_clientdata(client);

	free_irq(client->irq, anx7808);
	anx7808_free_gpio(anx7808);
	kfree(anx7808);
	return 0;
}

static const struct i2c_device_id anx7808_id[] = {
	{ "anx7808", 0 },
	{ }
};

MODULE_DEVICE_TABLE(i2c, anx7808_id);

static struct i2c_driver anx7808_driver = {
	.driver  = {
		.name  = "anx7808",
		.owner  = THIS_MODULE,
	},
	.probe  = anx7808_i2c_probe,
	.remove  = anx7808_i2c_remove,
	.id_table  = anx7808_id,
};

module_i2c_driver(anx7808_driver);

MODULE_DESCRIPTION("Slimport  transmitter ANX7808 driver");
MODULE_AUTHOR("ChoongRyeol Lee <choongryeol.lee@lge.com>");
MODULE_LICENSE("GPL");
