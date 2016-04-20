/*
 * Atmel Atmegaxx Capacitive Touch Driver
 *
 * Copyright (C) 2016 Google, inc.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/i2c.h>
#include <linux/interrupt.h>
#include <linux/slab.h>
#include <linux/input.h>
#include <linux/gpio.h>
#include <linux/of_gpio.h>
#include <linux/debugfs.h>
#include <linux/uaccess.h>

/* Maximum number of buttons supported */
#define MAX_NUM_OF_BUTTONS		8

/* Registers */
#define REG_KEY1_THRESHOLD		0x02
#define REG_KEY2_THRESHOLD		0x03
#define REG_KEY3_THRESHOLD		0x04
#define REG_KEY4_THRESHOLD		0x05
#define REG_KEY1_REF_H				0x20
#define REG_KEY1_REF_L				0x21
#define REG_KEY2_REF_H				0x22
#define REG_KEY2_REF_L				0x23
#define REG_KEY3_REF_H				0x24
#define REG_KEY3_REF_L				0x25
#define REG_KEY4_REF_H				0x26
#define REG_KEY4_REF_L				0x27
#define REG_KEY1_DLT_H				0x30
#define REG_KEY1_DLT_L				0x31
#define REG_KEY2_DLT_H				0x32
#define REG_KEY2_DLT_L				0x33
#define REG_KEY3_DLT_H				0x34
#define REG_KEY3_DLT_L				0x35
#define REG_KEY4_DLT_H				0x36
#define REG_KEY4_DLT_L				0x37
#define REG_KEY_STATE				 0x3C

/* Debug message levels and macros */
enum _dbg_level {
	_DBG_LEVEL_ERR,
	_DBG_LEVEL_WARN,
	_DBG_LEVEL_INFO,
};
#define DBG_INFO(fmt, ...) \
	do { \
		if (atmegaxx->dbg_level >= _DBG_LEVEL_INFO) \
			dev_info(dev, pr_fmt(fmt), ##__VA_ARGS__); \
	} while (0)
#define DBG_WARN(fmt, ...) \
	do { \
		if (atmegaxx->dbg_level >= _DBG_LEVEL_WARN) \
			dev_warn(dev, pr_fmt(fmt), ##__VA_ARGS__); \
	} while (0)
#define DBG_ERR(fmt, ...) \
	do { \
		if (atmegaxx->dbg_level >= _DBG_LEVEL_ERR) \
			dev_err(dev, pr_fmt(fmt), ##__VA_ARGS__); \
	} while (0)

/*
 * @i2c_client: I2C slave device client pointer
 * @input: Input device pointer
 * @irq: Interrupt number
 * @num_of_buttons: Number of buttons
 * @button_codes: Code of buttons
 * @prev_key_state: Previous key state to detect button up
 * @dbgfs_root: Debugfs root
 * @dbg_level: Debug message level
 * @reg_addr: Register address for debug read/write
 * @xfer_buf: I2C transfer buffer
 */
struct atmegaxx_captouch_device {
	struct i2c_client *client;
	struct input_dev *input;
	int irq;
	u32 num_of_buttons;
	u32 button_codes[MAX_NUM_OF_BUTTONS];
	u8 prev_key_state;
	u8 xfer_buf[8] ____cacheline_aligned;

	struct dentry *dbgfs_root;
	enum _dbg_level dbg_level;
	u8 reg_addr;
};

/*
 * Read from I2C slave device
 * The protocol is that the client has to provide both the register address
 * and the length, and while reading back the device would prepend the data
 * with address and length for verification
 */
static int _i2c_read(struct atmegaxx_captouch_device *atmegaxx,
		unsigned short reg, u8 *data, size_t len)
{
	struct i2c_client *client = atmegaxx->client;
	struct device *dev = &(client->dev);
	int i;
	int error;

	if (len > sizeof(atmegaxx->xfer_buf) - 2)
		return -EINVAL;

	atmegaxx->xfer_buf[0] = reg;
	atmegaxx->xfer_buf[1] = len;

	error = i2c_master_send(client, atmegaxx->xfer_buf,
			2 * sizeof(*atmegaxx->xfer_buf));
	if (error >= 0)
		error = i2c_master_recv(client, atmegaxx->xfer_buf,
				(len + 2) * sizeof(*atmegaxx->xfer_buf));

	if (unlikely(error < 0)) {
		DBG_ERR("I2C read error: %d\n", error);
		return error;
	}

	if (atmegaxx->xfer_buf[0] != reg) {
		DBG_ERR("I2C read error: register address does not match\n");
		return -ECOMM;
	}

	for (i = 0; i < len; i++)
		data[i] = atmegaxx->xfer_buf[i + 2];

	return 0;
}

/*
 * Write to I2C slave device
 * The protocol is that the client has to provide both the register address
 * and the length
 */
static int _i2c_write(struct atmegaxx_captouch_device *atmegaxx,
		unsigned short reg, u8 data)
{
	struct i2c_client *client = atmegaxx->client;
	struct device *dev = &(client->dev);
	int error;

	atmegaxx->xfer_buf[0] = reg;
	atmegaxx->xfer_buf[1] = 1;
	atmegaxx->xfer_buf[2] = data;

	error = i2c_master_send(client, atmegaxx->xfer_buf,
			3 * sizeof(*atmegaxx->xfer_buf));
	if (unlikely(error < 0)) {
		DBG_ERR("I2C write error: %d\n", error);
		return error;
	}

	return 0;
}

/*
 * Debugfs read from register
 */
static ssize_t _dbgfs_reg_read(struct file *file, char __user *userbuf,
		size_t count, loff_t *ppos)
{
	struct atmegaxx_captouch_device *atmegaxx = file->private_data;
	u8 buf[48] = { 0 };
	u16 len;
	u8 reg_val;

	if (_i2c_read(atmegaxx, atmegaxx->reg_addr, &reg_val, 1))
		return -EFAULT;
	len = scnprintf(buf, sizeof(buf), "0x%02X:0x%02X\n",
			atmegaxx->reg_addr, reg_val);

	return simple_read_from_buffer(userbuf, count, ppos, buf, len);
}

/*
 * Debugfs write to register
 */
static ssize_t _dbgfs_reg_write(struct file *file, const char __user *userbuf,
		size_t count, loff_t *ppos)
{
	struct atmegaxx_captouch_device *atmegaxx = file->private_data;
	u8 reg_val;
	int ret;

	ret = kstrtou8_from_user(userbuf, count, 0, &reg_val);
	if (ret)
		return ret;

	if (_i2c_write(atmegaxx, atmegaxx->reg_addr, reg_val))
		return -EFAULT;

	return count;
}

static int _dbgfs_reg_open(struct inode *inode, struct file *file)
{
	file->private_data = inode->i_private;
	return 0;
}

static const struct file_operations reg_val_ios_fops = {
	.read = _dbgfs_reg_read,
	.write = _dbgfs_reg_write,
	.open = _dbgfs_reg_open,
};

/*
 * Create Debugfs directory with the following nodes
 * dbg_lvl: Debug message level
 * reg_addr: Register address to read or write
 * reg_val: Read or write the register given by reg_addr
 */
static void _dbgfs_init(struct atmegaxx_captouch_device *atmegaxx)
{
	struct device *dev = &(atmegaxx->client->dev);
	struct dentry *file;

	atmegaxx->dbgfs_root = debugfs_create_dir(atmegaxx->client->name, NULL);
	if (!atmegaxx->dbgfs_root)
		DBG_ERR("error on creating debugfs root\n");

	file = debugfs_create_u8("dbg_lvl",
			S_IRUSR | S_IRGRP | S_IWUSR | S_IWGRP,
			atmegaxx->dbgfs_root,
			(u8 *) &(atmegaxx->dbg_level));
	if (!file)
		DBG_ERR("error on creating debugfs entry: dbg_lvl\n");

	file = debugfs_create_u8("reg_addr",
			S_IRUSR | S_IRGRP | S_IWUSR | S_IWGRP,
			atmegaxx->dbgfs_root,
			(u8 *) &(atmegaxx->reg_addr));
	if (!file)
		DBG_ERR("error on creating debugfs entry: reg_addr\n");

	file = debugfs_create_file("reg_val",
			S_IRUSR | S_IRGRP | S_IWUSR | S_IWGRP,
			atmegaxx->dbgfs_root,
			atmegaxx,
			&reg_val_ios_fops);
	if (!file)
		DBG_ERR("error on creating debugfs entry: reg_val\n");
}

/*
 * Remove Debugfs directory
 */
static void _dbgfs_teardown(struct atmegaxx_captouch_device *atmegaxx)
{
	debugfs_remove_recursive(atmegaxx->dbgfs_root);
}

/*
 * Handle interrupt and report the key changes to the input system.
 * Multi-touch can be supported; however, it really depends on whether
 * the device can multi-touch.
 */
static irqreturn_t atmegaxx_captouch_interrupt_thread(int irq, void *data)
{
	struct atmegaxx_captouch_device *atmegaxx = data;
	struct device *dev = &(atmegaxx->client->dev);
	u8 key_state;
	int i;

	_i2c_read(atmegaxx, REG_KEY_STATE, &key_state, 1);
	DBG_INFO("%s: key state %x\n", __func__, key_state);

	for (i = 0; i < atmegaxx->num_of_buttons; i++) {
		if (key_state & (1u << i))
			input_report_key(atmegaxx->input,
					atmegaxx->button_codes[i], 1);
		if ((atmegaxx->prev_key_state & (1u << i)) &&
				!(key_state & (1u << i)))
			input_report_key(atmegaxx->input,
					atmegaxx->button_codes[i], 0);
	}
	atmegaxx->prev_key_state = key_state;
	input_sync(atmegaxx->input);

	return IRQ_HANDLED;
}

/*
 * Probe function to setup the device, input system and interrupt
 */
static int atmegaxx_captouch_probe(struct i2c_client *client,
		const struct i2c_device_id *id)
{
	struct atmegaxx_captouch_device *atmegaxx = NULL;
	struct device *dev = &(client->dev);
	struct device_node *node;
	int error;
	int i;

	if (!i2c_check_functionality(client->adapter,
		I2C_FUNC_SMBUS_BYTE_DATA | I2C_FUNC_SMBUS_WORD_DATA |
		I2C_FUNC_SMBUS_I2C_BLOCK)) {
		dev_err(dev, "%s: needed i2c functionality is not supported\n",
				__func__);
		error = -ENODEV;
		goto _exit;
	}

	atmegaxx = kzalloc(sizeof(struct atmegaxx_captouch_device), GFP_KERNEL);
	if (atmegaxx == NULL) {
		error = -ENOMEM;
		goto _exit;
	}

	atmegaxx->client = client;
	i2c_set_clientdata(client, atmegaxx);

	atmegaxx->num_of_buttons = 0;
	atmegaxx->irq = -1;
	atmegaxx->dbg_level = _DBG_LEVEL_WARN;
	atmegaxx->reg_addr = REG_KEY_STATE;
	atmegaxx->prev_key_state = 0;

	atmegaxx->input = input_allocate_device();
	if (!atmegaxx->input) {
		DBG_ERR("%s: failed to allocate input device\n", __func__);
		error = -ENOMEM;
		goto _exit;
	}

	atmegaxx->input->id.bustype = BUS_I2C;
	atmegaxx->input->id.product = 0x880A;
	atmegaxx->input->id.version = 0;
	atmegaxx->input->name = "atmegaxx_captouch";
	__set_bit(EV_KEY, atmegaxx->input->evbit);

	node = dev->of_node;
	if (!node)
		dev_warn(dev,
			"%s: failed to find matching node in device tree\n",
			__func__);
	else {
		int gpio;
		enum of_gpio_flags flags;

		if (!!of_get_property(node, "autorepeat", NULL))
			__set_bit(EV_REP, atmegaxx->input->evbit);

		of_property_read_u32(node, "num-of-buttons",
				&atmegaxx->num_of_buttons);
		if (atmegaxx->num_of_buttons > MAX_NUM_OF_BUTTONS)
			atmegaxx->num_of_buttons = MAX_NUM_OF_BUTTONS;

		if (of_property_read_u32_array(node, "button-codes",
					atmegaxx->button_codes,
					atmegaxx->num_of_buttons))
			atmegaxx->num_of_buttons = 0;
		else {
			for (i = 0; i < atmegaxx->num_of_buttons; i++)
				__set_bit(atmegaxx->button_codes[i],
						atmegaxx->input->keybit);
		}

		gpio = of_get_gpio_flags(node, 0, &flags);
		if (gpio < 0) {
			error = gpio;
			if (error != -EPROBE_DEFER)
				DBG_ERR(
						"%s: unable to get gpio flags, error:%d\n",
						__func__, error);
			goto _exit;
		}

		atmegaxx->irq = gpio_to_irq(gpio);
		if (atmegaxx->irq < 0) {
			error = atmegaxx->irq;
			DBG_ERR(
				"%s: unable to get irq number for GPIO %d, error:%d\n",
				__func__, gpio, error);
			goto _exit;
		}
	}

	error = input_register_device(atmegaxx->input);
	if (error) {
		input_free_device(atmegaxx->input);
		atmegaxx->input = NULL;
		goto _exit;
	}

	if (atmegaxx->irq >= 0) {
		error = request_threaded_irq(atmegaxx->irq, NULL,
				atmegaxx_captouch_interrupt_thread,
				IRQF_TRIGGER_FALLING | IRQF_ONESHOT,
				"atmegaxx_captouch", atmegaxx);
		if (error) {
			DBG_ERR(
				"%s: failed to allocate irq %d, error:%d\n",
				__func__, atmegaxx->irq, error);
			goto _exit;
		}
	}

	_dbgfs_init(atmegaxx);
	return 0;

_exit:
	if (atmegaxx && atmegaxx->input)
			input_unregister_device(atmegaxx->input);

	kfree(atmegaxx);

	return error;
}

/*
 * Remove function to clear up the device, input system and interrupt
 */
static int atmegaxx_captouch_remove(struct i2c_client *client)
{
	struct atmegaxx_captouch_device *atmegaxx = i2c_get_clientdata(client);

	_dbgfs_teardown(atmegaxx);

	if (atmegaxx->irq >= 0)
		free_irq(atmegaxx->irq, atmegaxx);

	input_unregister_device(atmegaxx->input);

	kfree(atmegaxx);

	return 0;
}

static const struct i2c_device_id atmegaxx_captouch_id[] = {
	{ "atmegaxx_captouch", 0 },
	{ }
};

static struct i2c_driver atmegaxx_captouch_driver = {
	.probe		= atmegaxx_captouch_probe,
	.remove	 = atmegaxx_captouch_remove,
	.id_table = atmegaxx_captouch_id,
	.driver	 = {
		.name = "atmegaxx_captouch",
		.owner	= THIS_MODULE,
	},
};

module_i2c_driver(atmegaxx_captouch_driver);

/* Module information */
MODULE_AUTHOR("Hung-yu Wu <hywu@google.com>");
MODULE_DESCRIPTION("Atmel ATmegaXX Capacitance Touch Sensor I2C Bus Driver");
MODULE_LICENSE("GPL");
