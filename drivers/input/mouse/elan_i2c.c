/*
 * Elan I2C Touchpad diver
 *
 * Copyright (c) 2012 ELAN Microelectronics Corp.
 *
 * Author: 丁建中 (Jian-Jhong Ding) <jj_ding@emc.com.tw>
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

#define DRIVER_NAME		"elan_i2c"
#define HID_DESC_LENGTH		30
#define HID_REPORT_ID_OFFSET	2

/* Length of Elan touchpad information */
#define ETP_INF_LENGTH		2
#define ETP_MAX_FINGERS		5
#define ETP_REPORT_DESC_LENGTH	79
#define ETP_REPORT_LENGTH	30
#define ETP_FINGER_DATA_OFFSET	4
#define ETP_FINGER_DATA_LEN	5

#define ETP_REPORT_ID		0x5d

#define HID_CMD_REGISTER	0x0005
#define ETP_CMD_REGISTER	0x0300
#define ETP_CTRL_REGISTER	0x0301
#define ETP_IAP_CTRL_REGISTER	0x0310
#define ETP_IAP_REGISTER	0x0311
#define ETP_PROG_INDEX_REGISTER	0x0312

#define CMD_RESET		0x0100
#define CMD_WAKE_UP		0x0800
#define CMD_SLEEP		0x0801
#define CMD_ENABLE_ABS		0x0001
#define CMD_DISABLE_PROTECTION	0x0000
#define CMD_ENABLE_FW_UPDATE	0xe15a

#define REG_DESC		0x0001
#define REG_REPORT_DESC		0x0002
#define REG_UNIQUE_ID		0x0101
#define REG_FW_VERSION		0x0102
#define REG_XY_TRACE_NUM	0x0105
#define REG_X_AXIS_MAX		0x0106
#define REG_Y_AXIS_MAX		0x0107
#define REG_RESOLUTION		0x0108
#define REG_IAP_VERSION		0x0110

/* below: IAP F/W updater related #define's */
#define ETP_FW_NAME		"elan_i2c.bin"
#define ETP_FW_IAP_REG_L	0x01
#define ETP_FW_IAP_REG_H	0x06
#define ETP_FW_UPDATE_TIME	30
/* VERSION address */
#define ETP_IAP_VERSION_ADDR	0x0082
#define ETP_UNIQUE_ID_ADDR	0x0084
#define ETP_FW_IAP_START_ADDR	0x0640
/* IAP IAP ROM start address */
#define ETP_IAP_ROM_ADDR	0x0580
#define ETP_FW_IAP_MODE_ON	(1 << 0)
#define ETP_FW_IAP_PAGE_ERR	(1 << 5)
/* 1 Page = 128byte */
#define ETP_FW_PAGE_SIZE	128
/* IAP Controls Register address */
#define ETP_FW_PAGE_COUNT	256
#define ETP_FW_SIZE		(ETP_FW_PAGE_SIZE * ETP_FW_PAGE_COUNT)

/* The main device structure */
struct elan_i2c_data {
	struct i2c_client	*client;
	struct input_dev	*input;
	unsigned int		max_x;
	unsigned int		max_y;
	unsigned int		width_x;
	unsigned int		width_y;
	unsigned int		irq;

	/* fields required for IAP firmware updater */
	u16			unique_id;
	u16			fw_version;
	u16			iap_version;
	bool			updated_fw;
};

static int __elan_i2c_read_reg(struct i2c_client *client, u16 reg,
				u8 *val, u16 len)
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
	return elan_i2c_write_reg_cmd(client, HID_CMD_REGISTER,
					CMD_RESET);
}

static int elan_i2c_wake_up(struct i2c_client *client)
{
	return elan_i2c_write_reg_cmd(client, HID_CMD_REGISTER,
					CMD_WAKE_UP);
}

static int elan_i2c_sleep(struct i2c_client *client)
{
	return elan_i2c_write_reg_cmd(client, HID_CMD_REGISTER,
					CMD_SLEEP);
}

static int elan_i2c_enable_absolute_mode(struct i2c_client *client)
{
	return elan_i2c_write_reg_cmd(client, ETP_CMD_REGISTER,
					CMD_ENABLE_ABS);
}

static int elan_i2c_disable_protection(struct i2c_client *client)
{
	return elan_i2c_write_reg_cmd(client, ETP_CTRL_REGISTER,
					CMD_DISABLE_PROTECTION);
}

static int elan_i2c_get_desc(struct i2c_client *client, u8 *val)
{
	return __elan_i2c_read_reg(client, REG_DESC, val,
				   HID_DESC_LENGTH);
}

static int elan_i2c_get_report_desc(struct i2c_client *client, u8 *val)
{
	return __elan_i2c_read_reg(client, REG_REPORT_DESC, val,
				   ETP_REPORT_DESC_LENGTH);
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

static bool elan_i2c_not_iap_mode(struct i2c_client *client)
{
	u8 val[2];
	u16 constant;
	int retval;

	retval = elan_i2c_read_reg(client, ETP_IAP_CTRL_REGISTER, val);
	if (retval < 0)
		return false;

	constant = le16_to_cpup((__le16 *)val);
	dev_dbg(&client->dev, "StartIAP_B: 0x%04x.\n", constant);
	if (constant && ETP_FW_IAP_MODE_ON)
		return false;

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
	dev_dbg(&client->dev, "IAP_PageError_B: 0x%04x.\n", constant);
	if (constant && ETP_FW_IAP_PAGE_ERR)
		return false;

	return true;
}

static int elan_i2c_enable_fw_update(struct i2c_client *client)
{
	u8 val[2];
	int retval;

	retval = elan_i2c_write_reg_cmd(client, ETP_IAP_REGISTER,
					  CMD_ENABLE_FW_UPDATE);
	if (retval < 0)
		return retval;

	/* read back to check we actually enabled successfully. */
	retval = elan_i2c_read_reg(client, ETP_IAP_REGISTER, val);
	if (retval < 0)
		return retval;

	if (le16_to_cpup((__le16 *)val) != CMD_ENABLE_FW_UPDATE)
		return -1;

	return retval;
}

/**********************************************************
 * IAP firmware updater related routines                  *
 **********************************************************/

static int elan_i2c_check_fw(struct elan_i2c_data *data,
			     const struct firmware *fw)
{
	struct device *dev = &data->client->dev;

	/* Firmware must match exact 32768 bytes = 256 128-byte blocks */
	if (fw->size != ETP_FW_SIZE) {
		dev_err(dev, "invalid firmware size = %zu, expected %d.\n",
			fw->size, ETP_FW_SIZE);
		return -EBADF;
	}

	/* Check between FW and Touchpad, whether FW mateches the Touch pad */
	if (memcmp(&fw->data[ETP_UNIQUE_ID_ADDR * 2],
		   &data->unique_id, 2)) {
		dev_err(dev, "Unique ID does not match. Aborting.");
		return -EBADF;
	}

	if (!memcmp(&fw->data[ETP_FW_IAP_START_ADDR * 2],
		    &data->iap_version, 2)) {
		dev_err(dev, "In-Application Programming F/W updating "
			     "version does not match. Aborting.");
		return -EEXIST;
	}

	return 0;
}

static int elan_i2c_prepare_fw_update(struct elan_i2c_data *data)
{
	struct i2c_client *client = data->client;
	struct device *dev = &data->client->dev;

	/*
	 * some regs used by IAP firmware updater are not writable until
	 * we disable the protection.
	 */
	if (elan_i2c_disable_protection(client)) {
		dev_err(dev, "failed disabling protection.\n");
		return -1;
	}

	if (elan_i2c_enable_fw_update(client)) {
		dev_err(dev, "failed enabling IAP firmware update.\n");
		return -1;
	}

	/* Wait 30 ms for F/W IAP initialization */
	msleep(ETP_FW_UPDATE_TIME);

	if (elan_i2c_not_iap_mode(client)) {
		dev_err(dev, "status wrong.\n");
		return -1;
	}

	return 0;
}

static int elan_i2c_write_fw_block(struct elan_i2c_data *data,
				   u16 block, const u8 *page)
{
	struct device *dev = &data->client->dev;
	int ret;
	int repeat = 3;
	u8 page_store[ETP_FW_PAGE_SIZE + 2];

	page_store[0] = ETP_FW_IAP_REG_L;
	page_store[1] = ETP_FW_IAP_REG_H;
	memcpy(&page_store[2], page, ETP_FW_PAGE_SIZE);

	do {
		ret = i2c_master_send(data->client, page_store,
					ETP_FW_PAGE_SIZE + 2);

		/*
		 * Wait 30ms for F/W to update one page ROM data.
		 */
		msleep(ETP_FW_UPDATE_TIME);

		if (elan_i2c_iap_page_write_ok(data->client))
			break;

		dev_err(dev, "IAP retry PAGE address = %04x\n",
			block + ETP_FW_IAP_START_ADDR);

		repeat--;
	} while (repeat == 0);

	if (repeat > 0)
		return 0;
	else
		return -1;

}

static int elan_i2c_firmware(struct elan_i2c_data *data)
{
	struct device *dev = &data->client->dev;
	const struct firmware *fw;
	const char *fw_name = ETP_FW_NAME;
	int i, j, ret;
	u16 boot_page_count;
	u16 checksum;

	ret = request_firmware(&fw, ETP_FW_NAME, dev);
	if (ret) {
		dev_err(dev, "Could not load firmware from %s, %d\n",
			fw_name, ret);
		return ret;
	}

	ret = elan_i2c_check_fw(data, fw);
	if (ret) {
		dev_err(dev, "Invalid Elan firmware from %s, %d\n",
			fw_name, ret);
		goto done;
	}

	if (elan_i2c_not_iap_mode(data->client)) {
		ret = elan_i2c_prepare_fw_update(data);
		if (ret)
			goto done;
	}

	checksum = 0;
	boot_page_count = ETP_FW_IAP_START_ADDR * 2 / ETP_FW_PAGE_SIZE;
	for (i = 0 ; i < ETP_FW_PAGE_COUNT ; i++) {
		size_t block = i;
		size_t addr  = i * ETP_FW_PAGE_SIZE;
		const u8 *page = &fw->data[addr];

		if (i >= boot_page_count) {
			ret = elan_i2c_write_fw_block(data, block, page);
			if (ret)
				return -1;
		}

		for (j = 0; j < ETP_FW_PAGE_SIZE ; j += 2)
			checksum += ((page[j + 1] << 8) | page[j]);

	}

	dev_info(dev, "F/W checksum %04X\n", checksum);
	ret = 0;

done:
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
static ssize_t elan_i2c_read_unique_id(struct device *dev,
					struct device_attribute *attr,
					char *buf)
{
	struct elan_i2c_data *data = dev_get_drvdata(dev);

	return sprintf(buf, "0x%04x\n", data->unique_id);
}

static ssize_t elan_i2c_read_fw_ver(struct device *dev,
				    struct device_attribute *attr,
				    char *buf)
{
	struct elan_i2c_data *data = dev_get_drvdata(dev);

	return sprintf(buf, "0x%04x\n", data->fw_version);
}

static ssize_t elan_i2c_read_iap_ver(struct device *dev,
				     struct device_attribute *attr,
				     char *buf)
{
	struct elan_i2c_data *data = dev_get_drvdata(dev);

	return sprintf(buf, "0x%04x\n", data->iap_version);
}

static ssize_t elan_i2c_update_fw(struct device *dev,
				  struct device_attribute *attr,
				  const char *buf, size_t count)
{
	struct elan_i2c_data *data = dev_get_drvdata(dev);
	int ret;

	ret = elan_i2c_firmware(data);
	if (ret)
		dev_err(dev, "firmware update failed.\n");
	else {
		dev_info(dev, "firmware update succeeded.\n");
		data->updated_fw = true;
	}

	return ret ? ret : count;
}

static DEVICE_ATTR(unique_id, S_IRUGO, elan_i2c_read_unique_id, NULL);
static DEVICE_ATTR(firmware_version, S_IRUGO, elan_i2c_read_fw_ver, NULL);
static DEVICE_ATTR(iap_version, S_IRUGO, elan_i2c_read_iap_ver, NULL);
static DEVICE_ATTR(update_fw, S_IWUSR, NULL, elan_i2c_update_fw);

static struct attribute *elan_i2c_sysfs_entries[] = {
	&dev_attr_unique_id.attr,
	&dev_attr_firmware_version.attr,
	&dev_attr_iap_version.attr,
	&dev_attr_update_fw.attr,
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

static void elan_i2c_report_absolute(struct elan_i2c_data *data,
				     u8 *packet)
{
	struct input_dev *input = data->input;
	u8 *finger_data = &packet[ETP_FINGER_DATA_OFFSET];
	bool finger_on;
	int pos_x, pos_y;
	int area_x, area_y, pressure;
	int i;

	for (i = 0 ; i < ETP_MAX_FINGERS ; i++) {
		finger_on = (packet[3] >> (3 + i)) & 0x01;

		if (finger_on) {
			pos_x = ((finger_data[0] & 0xf0) << 4) | finger_data[1];
			pos_y = data->max_y -
				(((finger_data[0] & 0x0f) << 8) |
				   finger_data[2]);
			area_x = (finger_data[3] & 0x0f) * data->width_x;
			area_y = (finger_data[3] >> 4) * data->width_y;
			pressure = finger_data[4];

			finger_data += ETP_FINGER_DATA_LEN;

			input_mt_slot(input, i);
			input_mt_report_slot_state(input, MT_TOOL_FINGER, true);

			input_report_abs(input, ABS_MT_POSITION_X, pos_x);
			input_report_abs(input, ABS_MT_POSITION_Y, pos_y);
			input_report_abs(input, ABS_MT_PRESSURE, pressure);
			/* use x-axis value as TOOL_WIDTH */
			input_report_abs(input, ABS_TOOL_WIDTH,
					 finger_data[3] & 0x0f);
			input_report_abs(input, ABS_MT_TOUCH_MAJOR,
					 max(area_x, area_y));
			input_report_abs(input, ABS_MT_TOUCH_MINOR,
					 min(area_x, area_y));
		} else {
			input_mt_slot(input, i);
			input_mt_report_slot_state(input, MT_TOOL_FINGER,
						   false);
		}
	}

	input_report_key(input, BTN_LEFT, ((packet[3] & 0x01) == 1));
	input_mt_report_pointer_emulation(input, true);
	input_sync(input);
}

static int elan_i2c_check_packet(u8 *packet)
{
	u16 length = le16_to_cpup((__le16 *)packet);
	u8 report_id = packet[HID_REPORT_ID_OFFSET];

	if (length != ETP_REPORT_LENGTH ||
	    report_id != ETP_REPORT_ID)
		return -1;

	return 0;
}

static irqreturn_t elan_i2c_isr(int irq, void *dev_id)
{
	struct elan_i2c_data *data = dev_id;
	u8 packet[ETP_REPORT_LENGTH];
	int retval;

	if (data->updated_fw) {
		retval = i2c_master_recv(data->client, packet, ETP_INF_LENGTH);

		if (retval == 2 && !le16_to_cpup((__le16 *)packet)) {
			dev_info(&data->client->dev,
				 "reinitializing after F/W update...");
			data->updated_fw = false;
			elan_i2c_initialize(data->client);
			elan_i2c_enable_absolute_mode(data->client);
			elan_i2c_wake_up(data->client);
		}

		goto elan_isr_end;
	}

	retval = i2c_master_recv(data->client, packet, ETP_REPORT_LENGTH);
	if (retval != ETP_REPORT_LENGTH || elan_i2c_check_packet(packet)) {
		dev_dbg(&data->client->dev, "wrong packet data.");
		goto elan_isr_end;
	}

	elan_i2c_report_absolute(data, packet);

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
	u8 val[2];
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

	elan_i2c_get_unique_id(client, val);
	data->unique_id = le16_to_cpup((__le16 *)val);

	elan_i2c_get_fw_version(client, val);
	data->fw_version = le16_to_cpup((__le16 *)val);

	elan_i2c_get_iap_version(client, val);
	data->iap_version = le16_to_cpup((__le16 *)val);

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

	ret = elan_i2c_initialize(client);
	if (ret < 0)
		goto err_init;

	ret = elan_i2c_input_dev_create(data);
	if (ret < 0)
		goto err_input_dev;

	ret = request_threaded_irq(client->irq, NULL, elan_i2c_isr,
				   IRQF_TRIGGER_FALLING | IRQF_ONESHOT,
				   client->name, data);
	if (ret < 0) {
		dev_dbg(&client->dev, "Could not register interrupt for "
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
		dev_err(&client->dev, "Cannot register Elan I2C dev attribute %d",
					ret);
		goto err_switch_mode;
	}

	return 0;

err_switch_mode:
	free_irq(data->irq, data);
err_irq:
	input_free_device(data->input);
err_input_dev:
	kfree(data);
err_init:
	return ret;
}

static int __devexit elan_i2c_remove(struct i2c_client *client)
{
	struct elan_i2c_data *data = i2c_get_clientdata(client);

	free_irq(data->irq, data);
	input_unregister_device(data->input);
	kfree(data);
	sysfs_remove_group(&client->dev.kobj, &elan_i2c_sysfs_group);

	return 0;
}

#ifdef CONFIG_PM_SLEEP
static int elan_i2c_suspend(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);

	if (device_may_wakeup(&client->dev))
		enable_irq_wake(client->irq);

	elan_i2c_sleep(client);

	return 0;
}

static int elan_i2c_resume(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	int ret;

	ret = elan_i2c_wake_up(client);
	if (ret < 0)
		return ret;

	if (device_may_wakeup(&client->dev))
		enable_irq_wake(client->irq);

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

module_i2c_driver(elan_i2c_driver);

MODULE_AUTHOR("JJ Ding <jj_ding@emc.com.tw>");
MODULE_DESCRIPTION("Elan I2C Touchpad driver");
MODULE_LICENSE("GPL");
