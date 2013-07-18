/*
 * Elan I2C Touchpad diver
 *
 * Copyright (c) 2013 ELAN Microelectronics Corp.
 *
 * Author: 林政維 (Cheng Wei Lin) <dusonlin@emc.com.tw>
 * Version: 1.4 (2013.07.04)
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 as published
 * by the Free Software Foundation.
 *
 * Trademarks are the property of their respective owners.
 */

#include <linux/delay.h>
#include <linux/device.h>
#include <linux/firmware.h>
#include <linux/i2c.h>
#include <linux/init.h>
#include <linux/input/mt.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/debugfs.h>
#include <linux/cdev.h>
#include <linux/kernel.h>
#include <linux/major.h>
#include <linux/sched.h>
#include <linux/input.h>
#include <linux/uaccess.h>
#include <linux/jiffies.h>

#define DRIVER_NAME		"elan_i2c"
#define HID_DESC_LENGTH		30
#define HID_REPORT_ID_OFFSET	2
#define ETP_PALM_SIZE		80
#define ETP_MIN_TAP_PRESSURE	25
#define ELAN_DRIVER_VERSION	"1.4"
#define ETP_DEF_MAX_X		2690
#define ETP_DEF_MAX_Y		1628
#define ETP_DEF_TRACENUM_X	21
#define ETP_DEF_TRACENUM_Y	12
#define ETP_DEF_RES_X		3
#define	ETP_DEF_RES_Y		6

/* Length of Elan touchpad information */
#define ETP_INF_LENGTH		2
#define ETP_MAX_FINGERS		5
#define ETP_REPORT_DESC_LENGTH	158
#define ETP_REPORT_LENGTH	34
#define ETP_FINGER_DATA_OFFSET	4
#define ETP_FINGER_DATA_LEN	5

#define ETP_REPORT_ID		0x5d

#define HID_CMD_REGISTER	0x0005
#define ETP_CMD_REGISTER	0x0300
#define ETP_CTRL_REGISTER	0x0301
#define ETP_IAP_CTRL_REGISTER	0x0310
#define ETP_IAP_REGISTER	0x0311
#define ETP_PROG_INDEX_REGISTER	0x0312
#define ETF_IAP_RESET_REGISTER	0x0314
#define ETP_IAP_CHECKSUM_REGISTER 0x0315
#define ETP_FW_CHECKSUM_REGISTER  0x030F

#define CMD_RESET		0x0100
#define CMD_WAKE_UP		0x0800
#define CMD_SLEEP		0x0801
#define CMD_ENABLE_ABS		0x0001
#define CMD_ENABLE_FW_UPDATE	0x1EA5
#define CMD_IAP_RESET		0xF0F0

#define REG_DESC		0x0001
#define REG_REPORT_DESC		0x0002
#define REG_UNIQUE_ID		0x0101
#define REG_FW_VERSION		0x0102
#define REG_SM_VERSION		0x0103
#define REG_XY_TRACE_NUM	0x0105
#define REG_X_AXIS_MAX		0x0106
#define REG_Y_AXIS_MAX		0x0107
#define REG_RESOLUTION		0x0108
#define REG_IAP_VERSION		0x0110

/* below: IAP F/W updater related #define's */
#define ETP_FW_NAME		"elan_i2c.bin"
#define ETP_FW_IAP_REG_L	0x01
#define ETP_FW_IAP_REG_H	0x06
#define ETP_IAP_VERSION_ADDR	0x0082
#define ETP_IAP_START_ADDR	0x0083
#define ETP_FW_IAP_MODE_ON	(1<<9)
#define ETP_FW_IAP_PAGE_ERR	(1<<5)
#define ETP_FW_IAP_INTERFACE_ERR (1<<4)
#define ETP_FW_PAGE_SIZE	64
#define ETP_FW_PAGE_COUNT	768
#define ETP_FW_SIZE		(ETP_FW_PAGE_SIZE * ETP_FW_PAGE_COUNT)

enum {IAP_MODE = 0, MAIN_MODE};
/* The main device structure */
struct debugfs_data {
	bool	bfetch;
	u8	buffer[ETP_REPORT_LENGTH - 2];
};

struct elan_i2c_data {
	struct i2c_client	*client;
	struct input_dev	*input;
	unsigned int		max_x;
	unsigned int		max_y;
	unsigned int		width_x;
	unsigned int		width_y;
	unsigned int		irq;
	bool			enable_detail_info;

	/* fields required for IAP firmware updater */
	u16			unique_id;
	u16			fw_version;
	u16			iap_version;
	bool			updated_fw;
	u16			iap_start_addr;
	/* irq wake is enabled */
	bool			irq_wake;

	/* fields required for debug fs */
	struct mutex debugfs_mutex;
	struct dentry *debugfs_root;
	struct debugfs_data debugfs_buffer;
};

static int __elan_i2c_read_reg(struct i2c_client *client,
				 u16 reg, u8 *val, u16 len)
{
	struct i2c_msg msgs[2];
	u8 buf[2];
	int ret;

	buf[0] = reg & 0xff;
	buf[1] = (reg >> 8) & 0xff;

	msgs[0].addr = client->addr;
	msgs[0].flags = client->flags & I2C_M_TEN;
	msgs[0].len = 2;
	msgs[0].buf = buf;

	msgs[1].addr = client->addr;
	msgs[1].flags = client->flags & I2C_M_TEN;
	msgs[1].flags |= I2C_M_RD;
	msgs[1].len = len;
	msgs[1].buf = val;

	ret = i2c_transfer(client->adapter, msgs, 2);
	if (ret < 0)
		return ret;

	return ret != 2 ? -EIO : 0;
}

static int elan_i2c_read_reg(struct i2c_client *client, u16 reg, u8 *val)
{
	int retval;

	retval = __elan_i2c_read_reg(client, reg, val, ETP_INF_LENGTH);
	if (retval < 0) {
		dev_err(&client->dev, "reading register (0x%04x) failed!\n",
								 reg);
		return retval;
	}

	return 0;
}

static int elan_i2c_write_reg_cmd(struct i2c_client *client, u16 reg, u16 cmd)
{
	struct i2c_msg msg;
	u8 buf[4];
	int ret;

	buf[0] = reg & 0xff;
	buf[1] = (reg >> 8) & 0xff;
	buf[2] = cmd & 0xff;
	buf[3] = (cmd >> 8) & 0xff;

	msg.addr = client->addr;
	msg.flags = client->flags & I2C_M_TEN;
	msg.len = 4;
	msg.buf = buf;

	ret = i2c_transfer(client->adapter, &msg, 1);

	if (ret < 0)
		return ret;

	return ret != 1 ? -EIO : 0;
}

static int elan_i2c_reset(struct i2c_client *client)
{
	return elan_i2c_write_reg_cmd(client, HID_CMD_REGISTER,	CMD_RESET);
}

static int elan_i2c_wake_up(struct i2c_client *client)
{
	return elan_i2c_write_reg_cmd(client, HID_CMD_REGISTER,	CMD_WAKE_UP);
}

static int elan_i2c_sleep(struct i2c_client *client)
{
	return elan_i2c_write_reg_cmd(client, HID_CMD_REGISTER,	CMD_SLEEP);
}

static int elan_i2c_enable_absolute_mode(struct i2c_client *client)
{
	return elan_i2c_write_reg_cmd(client, ETP_CMD_REGISTER,	CMD_ENABLE_ABS);
}

static int elan_i2c_get_desc(struct i2c_client *client, u8 *val)
{
	return __elan_i2c_read_reg(client, REG_DESC, val,  HID_DESC_LENGTH);
}

static int elan_i2c_get_report_desc(struct i2c_client *client, u8 *val)
{
	return __elan_i2c_read_reg(client, REG_REPORT_DESC,
				 val, ETP_REPORT_DESC_LENGTH);
}

/*
 * This is the only "get" command which returns 3-byte data.
 */
static int elan_i2c_get_iap_version(struct i2c_client *client, u8 *val)
{
	return __elan_i2c_read_reg(client, REG_IAP_VERSION, val, 3);
}

static int elan_i2c_get_x_max(struct i2c_client *client, u8 *val)
{
	return elan_i2c_read_reg(client, REG_X_AXIS_MAX, val);
}

static int elan_i2c_get_y_max(struct i2c_client *client, u8 *val)
{
	return elan_i2c_read_reg(client, REG_Y_AXIS_MAX, val);
}

static int elan_i2c_get_trace_num(struct i2c_client *client, u8 *val)
{
	return elan_i2c_read_reg(client, REG_XY_TRACE_NUM, val);
}

static int elan_i2c_get_fw_version(struct i2c_client *client, u8 *val)
{
	return elan_i2c_read_reg(client, REG_FW_VERSION, val);
}

static int elan_i2c_get_unique_id(struct i2c_client *client, u8 *val)
{
	return elan_i2c_read_reg(client, REG_UNIQUE_ID, val);
}

static int elan_i2c_get_resolution(struct i2c_client *client, u8 *val)
{
	return elan_i2c_read_reg(client, REG_RESOLUTION, val);
}

static int elan_i2c_get_fw_checksum(struct i2c_client *client, u8 *val)
{
	return elan_i2c_read_reg(client, ETP_FW_CHECKSUM_REGISTER, val);
}

/*
 **************************************************************
 * debugfs interface
 **************************************************************
*/
static int elan_debugfs_open(struct inode *inode, struct file *file)
{
	int retval;
	struct elan_i2c_data *data = inode->i_private;

	if (!data)
		return -ENODEV;

	retval = mutex_lock_interruptible(&data->debugfs_mutex);
	if (retval)
		return retval;

	if (!kobject_get(&data->client->dev.kobj)) {
		retval = -ENODEV;
		goto out;
	}

	file->private_data = data;
	dev_info(&data->client->dev, "now you open elantp debugfs success.\n");
out:
	mutex_unlock(&data->debugfs_mutex);
	return 0;
}

static int elan_debugfs_release(struct inode *inode, struct file *file)
{
	struct elan_i2c_data *data = file->private_data;
	int retval;
	if (!data)
		return -ENODEV;

	retval = mutex_lock_interruptible(&data->debugfs_mutex);
	if (retval)
		return retval;
	file->private_data = NULL;
	kobject_put(&data->client->dev.kobj);
	mutex_unlock(&data->debugfs_mutex);
	dev_info(&data->client->dev, "now you close elantp debugfs success.\n");
	return 0;
}


static ssize_t elan_debugfs_read(struct file *file,
		char __user *buffer, size_t count, loff_t *ppos)
{
	struct elan_i2c_data *data = file->private_data;
	int retval;
	if (!data)
		return -ENODEV;

	retval = mutex_lock_interruptible(&data->debugfs_mutex);
	if (retval)
		return -EFAULT;
	if (data->debugfs_buffer.bfetch == false) {
		if (!copy_to_user(buffer, data->debugfs_buffer.buffer, count)) {
			data->debugfs_buffer.bfetch = true;
			retval = count;
		} else {
			retval = -2;
		}
	} else {
		retval = -4;
	}
	mutex_unlock(&data->debugfs_mutex);
	return retval;
}

static ssize_t elan_debugfs_write(struct file *file,
		const char __user *buffer, size_t count, loff_t *ppos)
{
	struct elan_i2c_data *data = file->private_data;
	int retval;
	if (!data)
		return -ENODEV;

	retval = mutex_lock_interruptible(&data->debugfs_mutex);
	if (retval)
		return -EFAULT;
	retval = count;
	mutex_unlock(&data->debugfs_mutex);
	return retval;
}

static long elan_debugfs_ioctrl(struct file *file,
		unsigned int cmd, unsigned long arg)
{
	int retval = 0;
	struct elan_i2c_data *data = file->private_data;

	retval = mutex_lock_interruptible(&data->debugfs_mutex);
	if (retval)
		return retval;
	mutex_unlock(&data->debugfs_mutex);
	return retval;
}

static const struct file_operations elan_debug_fops = {
	.open = elan_debugfs_open,
	.release = elan_debugfs_release,
	.read = elan_debugfs_read,
	.write = elan_debugfs_write,
	.unlocked_ioctl = elan_debugfs_ioctrl
};

static int elan_debugfs_init(struct elan_i2c_data *data)
{
	/* Create a global debugfs root for all elan devices */
	/* sys/kernel/debug/elan */
	data->debugfs_root = debugfs_create_dir("elan", NULL);
	if (!data->debugfs_root) {
		dev_info(&data->client->dev, "cannot create debugfs_root.\n");
		return -ENODEV;
	}
	mutex_init(&data->debugfs_mutex);

	debugfs_create_file(DRIVER_NAME, 0777,
				data->debugfs_root, data, &elan_debug_fops);
	data->debugfs_buffer.bfetch = false;
	return 0;
}

/**********************************************************
 * IAP firmware updater related routines                  *
 **********************************************************/

static int elan_i2c_iap_getmode(struct i2c_client *client)
{
	u8 val[2];
	u16 constant;
	int retval;

	retval = elan_i2c_read_reg(client, ETP_IAP_CTRL_REGISTER, val);
	if (retval < 0)
		return false;

	constant = le16_to_cpup((__le16 *)val);
	dev_dbg(&client->dev, "control reg: 0x%04x.\n", constant);

	if (constant & ETP_FW_IAP_MODE_ON)
		return MAIN_MODE;

	return IAP_MODE;
}

static int elan_i2c_iap_checksum(struct i2c_client *client)
{
	u8 val[2];
	int retval;
	u16 checksum = -1;

	retval = elan_i2c_read_reg(client, ETP_IAP_CHECKSUM_REGISTER, val);
	if (retval < 0) {
		dev_info(&client->dev, "Read check sum fail, %d\n", retval);
		return -1;
	}
	checksum = le16_to_cpup((__le16 *)val);
	return checksum;
}

static bool elan_i2c_iap_reset(struct i2c_client *client)
{
	int retval;
	retval = elan_i2c_write_reg_cmd(client, ETF_IAP_RESET_REGISTER,
					CMD_IAP_RESET);
	if (retval < 0) {
		dev_err(&client->dev, "Could not reset IC, %d\n", retval);
		return false;
	}
	return true;
}

static bool elan_i2c_iap_setflashkey(struct i2c_client *client, int mode)
{
	int retval;
	retval = elan_i2c_write_reg_cmd(client, ETP_IAP_REGISTER,
					CMD_ENABLE_FW_UPDATE);
	if (retval < 0) {
		dev_err(&client->dev, "Could not set flash key, %d\n", retval);
		return false;
	}

	/* Wait for F/W IAP initialization */
	if (mode == MAIN_MODE)
		msleep(100);
	else
		msleep(30);

	return true;
}

static bool elan_i2c_iap_page_write_ok(struct i2c_client *client)
{
	u8 val[2];
	u16 constant;
	int retval;

	retval = elan_i2c_read_reg(client, ETP_IAP_CTRL_REGISTER, val);
	if (retval < 0)
		return false;

	constant = le16_to_cpup((__le16 *)val);

	if (constant & ETP_FW_IAP_PAGE_ERR)
		return false;

	if (constant & ETP_FW_IAP_INTERFACE_ERR)
		return false;

	return true;
}

static int elan_i2c_check_fw(struct elan_i2c_data *data,
				const struct firmware *fw)
{
	u16 uniqueid_addr, uniqueid;
	struct device *dev = &data->client->dev;

	/* Firmware must match exact PAGE_NUM * PAGE_SIZE bytes */
	if (fw->size != ETP_FW_SIZE) {
		dev_err(dev, "invalid firmware size = %zu, expected %d.\n",
					fw->size, ETP_FW_SIZE);
		return -EBADF;
	}

	/* Check IAP Version */
	if (!memcmp(&fw->data[ETP_IAP_VERSION_ADDR * 2],
				&data->iap_version, 2)) {
		dev_err(dev, "IAP F/W updating version does not match.");
		return -EEXIST;
	}

	/* Get IAP Start Address*/
	memcpy(&data->iap_start_addr, &fw->data[ETP_IAP_START_ADDR * 2], 2);
	/* Get Unique ID Address */
	memcpy(&uniqueid_addr, &fw->data[data->iap_start_addr * 2], 2);
	/* Get Unique ID */
	memcpy(&uniqueid, &fw->data[uniqueid_addr * 2], 2);

	/* Check between FW and Touchpad, whether FW mateches the Touch pad */
	/*if (uniqueid != data->unique_id) {
		dev_err(dev, "Unique ID does not match. Aborting.\n");
		return -EBADF;
	}*/

	return 0;
}

static int elan_i2c_prepare_fw_update(struct elan_i2c_data *data)
{
	u8 val[2];
	struct i2c_client *client = data->client;
	struct device *dev = &data->client->dev;

	/* Get FW in which mode	(IAP_MODE/MAIN_MODE)  */
	int mode = elan_i2c_iap_getmode(client);

	if (mode == IAP_MODE) {
		/* Reset IC */
		if (elan_i2c_iap_reset(client) == false)
			return -1;
		msleep(30);
	}

	/* set flash key*/
	if (elan_i2c_iap_setflashkey(client, mode) == false) {
		dev_err(dev, "cannot set flash key\n");
		return -1;
	}

	/* check is in iap mode or not*/
	if (elan_i2c_iap_getmode(client) == MAIN_MODE) {
		dev_err(dev, "status wrong.\n");
		return -1;
	}

	/* set flash key again */
	if (elan_i2c_iap_setflashkey(client, mode) == false) {
		dev_err(dev, "cannot set flash key\n");
		return -1;
	}

	/* read back to check we actually enabled successfully. */
	if (elan_i2c_read_reg(client, ETP_IAP_REGISTER, val) < 0) {
		dev_err(dev, "cannot get iap register\n");
		return -1;
	}

	if (le16_to_cpup((__le16 *)val) != CMD_ENABLE_FW_UPDATE) {
		dev_err(dev, "wrong iap password = 0x%X\n",
				le16_to_cpup((__le16 *)val));
		return -1;
	}
	return 0;
}

static int elan_i2c_write_fw_block(struct elan_i2c_data *data,
				const u8 *page, u16 checksum)
{
	struct device *dev = &data->client->dev;
	int ret;
	int repeat = 3;
	u8 page_store[ETP_FW_PAGE_SIZE + 4];

	page_store[0] = ETP_FW_IAP_REG_L;
	page_store[1] = ETP_FW_IAP_REG_H;
	memcpy(&page_store[2], page, ETP_FW_PAGE_SIZE);

	/* recode checksum at last two bytes */
	page_store[ETP_FW_PAGE_SIZE+2] = (u8)(checksum & 0xFF);
	page_store[ETP_FW_PAGE_SIZE+3] = (u8)((checksum >> 8)&0xFF);

	do {
		ret = i2c_master_send(data->client, page_store,
					 ETP_FW_PAGE_SIZE + 4);

		/* Wait for F/W to update one page ROM data. */
		msleep(20);

		if (ret == (ETP_FW_PAGE_SIZE + 4)) {
			if (elan_i2c_iap_page_write_ok(data->client))
				break;
		}
		dev_err(dev, "IAP retry this page!\n");

		repeat--;
	} while (repeat == 0);

	if (repeat > 0)
		return 0;
	return -1;
}

static int elan_i2c_firmware(struct elan_i2c_data *data)
{
	struct device *dev = &data->client->dev;
	const struct firmware *fw;
	const char *fw_name = ETP_FW_NAME;
	int i, j, ret;
	u16 boot_page_count;
	u16 sw_checksum, fw_checksum;

	ret = request_firmware(&fw, ETP_FW_NAME, dev);
	if (ret) {
		dev_err(dev, "Could not load firmware from %s, %d\n",
							fw_name, ret);
		goto done;
	}
	ret = elan_i2c_check_fw(data, fw);
	if (ret) {
		dev_err(dev, "Invalid Elan firmware from %s, %d\n",
							fw_name, ret);
		goto done;
	}

	/* set flash key and into IAP mode */
	ret = elan_i2c_prepare_fw_update(data);
	if (ret)
		goto done;

	sw_checksum = 0;
	fw_checksum = 0;
	boot_page_count = (data->iap_start_addr * 2) / ETP_FW_PAGE_SIZE;
	for (i = boot_page_count ; i < ETP_FW_PAGE_COUNT ; i++) {
		u16 checksum = 0;
		const u8 *page = &fw->data[i * ETP_FW_PAGE_SIZE];

		for (j = 0; j < ETP_FW_PAGE_SIZE ; j += 2)
			checksum += ((page[j + 1] << 8) | page[j]);

		ret = elan_i2c_write_fw_block(data, page, checksum);
		if (ret)
			goto done;
		sw_checksum += checksum;
	}
	/* Wait WDT rest and power on reset*/
	msleep(600);

	/* check checksum */
	fw_checksum = elan_i2c_iap_checksum(data->client);
	if (sw_checksum != fw_checksum) {
		dev_err(dev, "checksum mismatch sw=[%04X], fw=[%04X]\n",
					sw_checksum, fw_checksum);
		ret = -1;
		goto done;
	}
	ret = 0;
done:
	if (ret != 0)
		elan_i2c_iap_reset(data->client);
	release_firmware(fw);
	return ret;
}

/********************************************************************
 * below routines export interfaces to sysfs file system.
 * so user can get firmware/driver/hardware information using cat command.
 * e.g.: use below command to get firmware version
 *      cat /sys/bus/i2c/drivers/elan_i2c/1-0015/firmware_version
 *******************************************************************
 */
static ssize_t elan_i2c_enable_detailinfo(struct device *dev,
					struct device_attribute *attr,
					char *buf)
{
	struct elan_i2c_data *data = dev_get_drvdata(dev);
	data->enable_detail_info = true;
	return sprintf(buf, "open\n");
}

static ssize_t elan_i2c_read_fw_checksum(struct device *dev,
					struct device_attribute *attr,
					char *buf)
{
	u8 val[2];
	unsigned int checksum = 0;
	struct elan_i2c_data *data = dev_get_drvdata(dev);
	if (data->enable_detail_info == true) {
		elan_i2c_get_fw_checksum(data->client, val);
		checksum = le16_to_cpup((__le16 *)val);
		data->enable_detail_info = false;
	}
	return sprintf(buf, "0x%04x\n", checksum);
}

static ssize_t elan_i2c_read_unique_id(struct device *dev,
					struct device_attribute *attr,
					char *buf)
{
	u8 val[2];
	struct elan_i2c_data *data = dev_get_drvdata(dev);
	elan_i2c_get_unique_id(data->client, val);
	data->unique_id = le16_to_cpup((__le16 *)val);
	return sprintf(buf, "0x%04x\n", data->unique_id);
}

static ssize_t elan_i2c_read_driver_ver(struct device *dev,
					struct device_attribute *attr,
					char *buf)
{
	return sprintf(buf, "%s\n", ELAN_DRIVER_VERSION);
}

static ssize_t elan_i2c_read_fw_ver(struct device *dev,
				    struct device_attribute *attr,
				    char *buf)
{
	u8 val[2];
	struct elan_i2c_data *data = dev_get_drvdata(dev);
	elan_i2c_get_fw_version(data->client, val);
	data->fw_version = le16_to_cpup((__le16 *)val);
	return sprintf(buf, "0x%04x\n", data->fw_version);
}

static ssize_t elan_i2c_read_iap_ver(struct device *dev,
				     struct device_attribute *attr,
				     char *buf)
{
	u8 val[3];
	struct elan_i2c_data *data = dev_get_drvdata(dev);
	elan_i2c_get_iap_version(data->client, val);
	data->iap_version = le16_to_cpup((__le16 *)val);
	return sprintf(buf, "0x%04x\n", data->iap_version);
}

static ssize_t elan_i2c_update_fw(struct device *dev,
				  struct device_attribute *attr,
				  const char *buf, size_t count)
{
	struct elan_i2c_data *data = dev_get_drvdata(dev);
	int ret;
	data->updated_fw = true;
	ret = elan_i2c_firmware(data);
	if (ret)
		dev_info(dev, "firmware update failed.\n");
	else
		dev_info(dev, "firmware update succeeded.\n");
	return ret ? ret : count;
}

static DEVICE_ATTR(unique_id, S_IRUGO, elan_i2c_read_unique_id, NULL);
static DEVICE_ATTR(firmware_version, S_IRUGO, elan_i2c_read_fw_ver, NULL);
static DEVICE_ATTR(driver_version, S_IRUGO, elan_i2c_read_driver_ver, NULL);
static DEVICE_ATTR(iap_version, S_IRUGO, elan_i2c_read_iap_ver, NULL);
static DEVICE_ATTR(update_fw, S_IWUSR, NULL, elan_i2c_update_fw);
static DEVICE_ATTR(fw_checksum, S_IRUGO, elan_i2c_read_fw_checksum, NULL);
static DEVICE_ATTR(open_info, S_IRUGO, elan_i2c_enable_detailinfo, NULL);

static struct attribute *elan_i2c_sysfs_entries[] = {
	&dev_attr_unique_id.attr,
	&dev_attr_firmware_version.attr,
	&dev_attr_driver_version.attr,
	&dev_attr_iap_version.attr,
	&dev_attr_update_fw.attr,
	&dev_attr_fw_checksum.attr,
	&dev_attr_open_info.attr,
	NULL,
};

static const struct attribute_group elan_i2c_sysfs_group = {
	.attrs = elan_i2c_sysfs_entries,
};

/*
*******************************************************************************
* Elan HID over i2c trackpad input device driver
*******************************************************************************
*/

static int elan_i2c_initialize(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	u8 val[ETP_REPORT_DESC_LENGTH];
	int rc;

	rc = elan_i2c_reset(client);
	if (rc < 0) {
		dev_err(dev, "device reset failed.\n");
		return -1;
	}

	/* wait for get reset return flag */
	msleep(100);
	/* get reset return flag 0000 */
	rc = i2c_master_recv(client, val, ETP_INF_LENGTH);
	if (rc < 0) {
		dev_err(dev, "get device reset return value failed.\n");
		return -1;
	}

	rc = elan_i2c_get_desc(client, val);
	if (rc < 0) {
		dev_err(dev, "couldn't get device descriptor.\n");
		return -1;
	}

	rc = elan_i2c_get_report_desc(client, val);
	if (rc < 0) {
		dev_err(dev, "fetching report descriptor failed.\n");
		return -1;
	}

	return 0;
}

static void elan_i2c_report_absolute(struct elan_i2c_data *data, u8 *packet)
{
	struct input_dev *input = data->input;
	u8 *finger_data = &packet[ETP_FINGER_DATA_OFFSET];
	bool finger_on;
	int pos_x, pos_y;
	int pressure, mk_x, mk_y;
	int i;
	int area_x, area_y, major, minor, new_pressure;


	for (i = 0 ; i < ETP_MAX_FINGERS ; i++) {
		finger_on = (packet[3] >> (3 + i)) & 0x01;

		if (finger_on) {
			pos_x = ((finger_data[0] & 0xf0) << 4) | finger_data[1];
			pos_y = ((finger_data[0] & 0x0f) << 8) | finger_data[2];
			pos_y =  data->max_y - pos_y;
			mk_x = (finger_data[3] & 0x0f);
			mk_y = (finger_data[3] >> 4);
			pressure = finger_data[4];

			area_x = mk_x * (data->width_x - 90);
			area_y = mk_y * (data->width_y - 90);

			major = max(area_x, area_y);
			minor = min(area_x, area_y);
			new_pressure = pressure+ETP_MIN_TAP_PRESSURE;
			if (new_pressure > 255)
				new_pressure = 255;

			input_mt_slot(input, i);
			input_mt_report_slot_state(input, MT_TOOL_FINGER, true);

			input_report_abs(input, ABS_MT_POSITION_X, pos_x);
			input_report_abs(input, ABS_MT_POSITION_Y, pos_y);
			input_report_abs(input, ABS_MT_PRESSURE, new_pressure);
			input_report_abs(input, ABS_TOOL_WIDTH, mk_x);
			input_report_abs(input, ABS_MT_TOUCH_MAJOR, major);
			input_report_abs(input, ABS_MT_TOUCH_MINOR, minor);
			finger_data += ETP_FINGER_DATA_LEN;
		} else {
			input_mt_slot(input, i);
			input_mt_report_slot_state(input,
						MT_TOOL_FINGER, false);
		}
	}
	input_report_key(input, BTN_LEFT, ((packet[3] & 0x01) == 1));
	/* input_mt_report_pointer_emulation(input, true); */
	input_sync(input);
}

static int elan_i2c_check_packet(struct elan_i2c_data *data, u8 *packet)
{
	u16 length = le16_to_cpup((__le16 *)packet);
	u8 report_id = packet[HID_REPORT_ID_OFFSET];

	if ((length != ETP_REPORT_LENGTH) || (report_id != ETP_REPORT_ID)) {
		dev_info(&data->client->dev, "check package fail! length=%d, id=%x\n",
						length, report_id);
		return -1;
	}

	return 0;
}


static irqreturn_t elan_i2c_isr(int irq, void *dev_id)
{
	struct elan_i2c_data *data = dev_id;
	u8 packet[ETP_REPORT_LENGTH];
	int retval;

	retval = mutex_lock_interruptible(&data->debugfs_mutex);
	if (retval)
		return IRQ_HANDLED;

	if (data->updated_fw) {
		retval = i2c_master_recv(data->client, packet, ETP_INF_LENGTH);

		if (retval == 2 && !le16_to_cpup((__le16 *)packet)) {
			dev_info(&data->client->dev, "reinitializing after F/W update...");
			elan_i2c_initialize(data->client);
			elan_i2c_enable_absolute_mode(data->client);
			elan_i2c_wake_up(data->client);
		}
		data->updated_fw = false;
		goto elan_isr_end;
	}

	retval = i2c_master_recv(data->client, packet, ETP_REPORT_LENGTH);
	if (retval != ETP_REPORT_LENGTH ||
		      elan_i2c_check_packet(data, packet)) {
		dev_err(&data->client->dev, "wrong packet data.");
		goto elan_isr_end;
	}

	elan_i2c_report_absolute(data, packet);

	data->debugfs_buffer.bfetch = false;
	memcpy(data->debugfs_buffer.buffer, (packet + 2),
				(ETP_REPORT_LENGTH - 2));

	mutex_unlock(&data->debugfs_mutex);

elan_isr_end:
	return IRQ_HANDLED;
}

/*
 * (value from firmware) * 10 + 790 = dpi
 * we also have to convert dpi to dots/mm (*10/254 to avoid floating point)
 */
static unsigned int elan_i2c_convert_res(unsigned int val)
{
	return (val * 10 + 790) * 10 / 254;
}

static int elan_i2c_input_dev_create(struct elan_i2c_data *data)
{
	struct i2c_client *client = data->client;
	struct input_dev *input;
	unsigned int x_res, y_res;
	u8 val[3];
	int ret;

	data->input = input = input_allocate_device();
	if (!input)
		return -ENOMEM;

	input->name = "Elan I2C Touchpad";
	input->id.bustype = BUS_I2C;
	input->dev.parent = &data->client->dev;

	__set_bit(INPUT_PROP_POINTER, input->propbit);
	__set_bit(INPUT_PROP_BUTTONPAD, input->propbit);
	__set_bit(EV_KEY, input->evbit);
	__set_bit(EV_ABS, input->evbit);

	__set_bit(BTN_LEFT, input->keybit);
	__set_bit(BTN_TOUCH, input->keybit);
	__set_bit(BTN_TOOL_FINGER, input->keybit);
	__set_bit(BTN_TOOL_DOUBLETAP, input->keybit);
	__set_bit(BTN_TOOL_TRIPLETAP, input->keybit);
	__set_bit(BTN_TOOL_QUADTAP, input->keybit);
	__set_bit(BTN_TOOL_QUINTTAP, input->keybit);

	__set_bit(ABS_MT_TOUCH_MAJOR, input->absbit);
	__set_bit(ABS_MT_TOUCH_MINOR, input->absbit);
	__set_bit(ABS_MT_POSITION_X, input->absbit);
	__set_bit(ABS_MT_POSITION_Y, input->absbit);

	elan_i2c_get_unique_id(client, val);
	data->unique_id = le16_to_cpup((__le16 *)val);

	elan_i2c_get_fw_version(client, val);
	data->fw_version = le16_to_cpup((__le16 *)val);

	elan_i2c_get_iap_version(client, val);
	data->iap_version = le16_to_cpup((__le16 *)val);

	if (data->fw_version == -1 && data->iap_version == -1) {
		data->max_x = ETP_DEF_MAX_X;
		data->max_y = ETP_DEF_MAX_Y;
		data->width_x = data->max_x / (ETP_DEF_TRACENUM_X - 1);
		data->width_y = data->max_y / (ETP_DEF_TRACENUM_Y - 1);
		x_res = elan_i2c_convert_res(ETP_DEF_RES_X);
		y_res = elan_i2c_convert_res(ETP_DEF_RES_Y);
	} else {

		elan_i2c_get_x_max(client, val);
		data->max_x = (0x0f & val[1]) << 8 | val[0];

		elan_i2c_get_y_max(client, val);
		data->max_y = (0x0f & val[1]) << 8 | val[0];

		elan_i2c_get_trace_num(client, val);
		data->width_x = data->max_x / (val[0] - 1);
		data->width_y = data->max_y / (val[1] - 1);

		elan_i2c_get_resolution(client, val);
		x_res = elan_i2c_convert_res(val[0]);
		y_res = elan_i2c_convert_res(val[1]);
	}

	dev_info(&client->dev,
		"Elan I2C Trackpad Information:\n" \
		"    Module unique ID:  0x%04x\n" \
		"    Firmware Version:  0x%04x\n" \
		"    IAP Version:  0x%04x\n" \
		"    Max ABS X,Y:   %d,%d\n" \
		"    Width X,Y:   %d,%d\n" \
		"    Resolution X,Y:   %d,%d (dots/mm)\n",
		data->unique_id,
		data->fw_version,
		data->iap_version,
		data->max_x, data->max_y,
		data->width_x, data->width_y,
		x_res, y_res);

	input_set_abs_params(input, ABS_X, 0, data->max_x, 0, 0);
	input_set_abs_params(input, ABS_Y, 0, data->max_y, 0, 0);
	input_abs_set_res(input, ABS_X, x_res);
	input_abs_set_res(input, ABS_Y, y_res);
	input_set_abs_params(input, ABS_PRESSURE, 0, 255, 0, 0);
	input_set_abs_params(input, ABS_TOOL_WIDTH, 0, 15, 0, 0);

	input_mt_init_slots(input, ETP_MAX_FINGERS);
	input_set_abs_params(input, ABS_MT_POSITION_X, 0, data->max_x, 0, 0);
	input_set_abs_params(input, ABS_MT_POSITION_Y, 0, data->max_y, 0, 0);
	input_abs_set_res(input, ABS_MT_POSITION_X, x_res);
	input_abs_set_res(input, ABS_MT_POSITION_Y, y_res);
	input_set_abs_params(input, ABS_MT_PRESSURE, 0, 255, 0, 0);
	input_set_abs_params(input, ABS_MT_TOUCH_MAJOR, 0,
				15 * max(data->width_x, data->width_y), 0, 0);
	input_set_abs_params(input, ABS_MT_TOUCH_MINOR, 0,
				15 * min(data->width_x, data->width_y), 0, 0);

	/* Register the device in input subsystem */
	ret = input_register_device(input);
	if (ret) {
		dev_err(&client->dev, "input device register failed, %d\n",
			ret);
		goto err_free_device;
	}

	return 0;

err_free_device:
	input_free_device(input);
	return ret;
}

static int __devinit elan_i2c_probe(struct i2c_client *client,
				    const struct i2c_device_id *dev_id)
{
	struct elan_i2c_data *data;
	int ret;

	data = kzalloc(sizeof(struct elan_i2c_data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	data->client = client;
	data->irq = client->irq;
	data->updated_fw = false;
	data->enable_detail_info = false;

	ret = elan_i2c_initialize(client);
	if (ret < 0)
		goto err_init;

	ret = elan_i2c_input_dev_create(data);
	if (ret < 0)
		goto err_input_dev;

	if (elan_debugfs_init(data)) {
		dev_info(&client->dev, "error creating elan debugfs entries.\n");
		goto err_input_dev;
	}

	ret = request_threaded_irq(client->irq, NULL, elan_i2c_isr,
				   IRQF_TRIGGER_FALLING | IRQF_ONESHOT,
				   client->name, data);
	if (ret < 0) {
		dev_err(&client->dev, "Could not register interrupt for "
			DRIVER_NAME ", irq=%d, ret=%d\n", client->irq, ret);
		goto err_irq;
	}

	ret = elan_i2c_enable_absolute_mode(client);
	if (ret < 0) {
		dev_err(&client->dev, "can't switch to absolute mode.\n");
		goto err_switch_mode;
	}

	ret = elan_i2c_wake_up(client);
	if (ret < 0) {
		dev_err(&client->dev, "device wake up failed.\n");
		goto err_switch_mode;
	}


	i2c_set_clientdata(client, data);
	device_init_wakeup(&client->dev, 1);

	ret = sysfs_create_group(&client->dev.kobj, &elan_i2c_sysfs_group);
	if (ret < 0) {
		dev_err(&client->dev, "Cannot register dev attribute %d", ret);
		goto err_switch_mode;
	}

	dev_info(&client->dev, "Elan I2C Trackpad probe and initial success.\n");

	return 0;

err_switch_mode:
	free_irq(data->irq, data);
err_irq:
	input_free_device(data->input);
	debugfs_remove_recursive(data->debugfs_root);
	mutex_destroy(&data->debugfs_mutex);
err_input_dev:
	kfree(data);
err_init:
	dev_err(&client->dev, "Elan I2C Trackpad probe and initial fail!\n");
	return ret;
}

static int __devexit elan_i2c_remove(struct i2c_client *client)
{
	struct elan_i2c_data *data = i2c_get_clientdata(client);

	free_irq(data->irq, data);

	if (data->debugfs_root) {
		debugfs_remove_recursive(data->debugfs_root);
		mutex_destroy(&data->debugfs_mutex);
	}

	input_unregister_device(data->input);
	kfree(data);
	sysfs_remove_group(&client->dev.kobj, &elan_i2c_sysfs_group);

	return 0;
}

#ifdef CONFIG_PM_SLEEP
static int elan_i2c_suspend(struct device *dev)
{
	int ret;
	struct elan_i2c_data *data = dev_get_drvdata(dev);
	disable_irq(data->irq);

	ret = elan_i2c_sleep(data->client);
	if (ret < 0)
		dev_err(dev, "suspend mode failed, %d\n", ret);
	else
		dev_info(dev, "Elan tp going to suspend!\n");

	if (device_may_wakeup(dev)) {
		data->irq_wake = (enable_irq_wake(data->irq) == 0);
		dev_info(dev, "Elan TP enable irq wakeup\n");
	}

	return 0;
}

static int elan_i2c_resume(struct device *dev)
{
	int ret;
	struct elan_i2c_data *data = dev_get_drvdata(dev);

	if (device_may_wakeup(dev) && data->irq_wake) {
		disable_irq_wake(data->irq);
		dev_info(dev, "Elan TP disable irq wakeup\n");
	}
	elan_i2c_initialize(data->client);
	elan_i2c_enable_absolute_mode(data->client);
	ret = elan_i2c_wake_up(data->client);
	if (ret < 0)
		dev_info(dev, "resume active power failed, %d\n", ret);
	else
		dev_info(dev, "Elan tp wakeup.\n");

	enable_irq(data->irq);
	return 0;
}
#endif

static SIMPLE_DEV_PM_OPS(elan_i2c_pm_ops,
			 elan_i2c_suspend, elan_i2c_resume);

static const struct i2c_device_id elan_i2c_id[] = {
	{ DRIVER_NAME, 0 },
	{ },
};
MODULE_DEVICE_TABLE(i2c, elan_i2c_id);

static struct i2c_driver elan_i2c_driver = {
	.driver = {
		.name	= DRIVER_NAME,
		.owner	= THIS_MODULE,
		.pm	= &elan_i2c_pm_ops,
	},
	.probe		= elan_i2c_probe,
	.remove		= __devexit_p(elan_i2c_remove),
	.id_table	= elan_i2c_id,
};


static int __init elan_init(void)
{
	int ret;
	ret = i2c_add_driver(&elan_i2c_driver);
	if (ret) {
		pr_err("elan driver register FAILED.\n");
		return ret;
	}

	return ret;
}

static void __exit elan_exit(void)
{
	i2c_del_driver(&elan_i2c_driver);
}

module_init(elan_init);
module_exit(elan_exit);

MODULE_AUTHOR("Duson Lin <dusonlin@emc.com.tw>");
MODULE_DESCRIPTION("Elan I2C Touchpad driver");
MODULE_LICENSE("GPL");
