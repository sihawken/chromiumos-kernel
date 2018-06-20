/*
 * wilco_ec - Access to the Chrome OS Wilco Embedded Controller
 *
 * Copyright 2018 Google LLC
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

#include <linux/platform_device.h>
#include <linux/ctype.h>
#include <linux/sysfs.h>
#include "wilco_ec.h"

#define EC_COMMAND_EC_INFO		0x38
#define EC_INFO_SIZE			 9
#define EC_COMMAND_DIAG_LED		0x7e
#define EC_COMMAND_GET_LOG		0x99
#define EC_LOG_MAX_ENTRY		 0xff
#define EC_COMMAND_STEALTH_MODE		0xfc
#define EC_COMMAND_BOOT_FLAGS		0xab

/* Raw data buffer */
static u8 raw_response_data[EC_PROTO_DATA_LEN];

/*
 * raw_bin: write a raw command and return the result
 *          using a binary file interface
 */

static ssize_t wilco_ec_raw_bin_write(struct file *filp, struct kobject *kobj,
				      struct bin_attribute *attr,
				      char *buf, loff_t loff, size_t count)
{
	struct wilco_ec_device *ec = attr->private;
	int ret;

	if (count < 1 || count > EC_PROTO_DATA_LEN)
		return -EINVAL;

	/* Clear response data buffer */
	memset(raw_response_data, 0, EC_PROTO_DATA_LEN);

	/* Send the requested command + data as raw transaction */
	ret = wilco_ec_send_command(ec, *buf, buf + 1, count - 1,
				    raw_response_data, EC_PROTO_DATA_LEN, -1);

	if (ret < 0)
		return ret;
	return count;
}

static ssize_t wilco_ec_raw_bin_read(struct file *filp, struct kobject *kobj,
				     struct bin_attribute *attr,
				     char *buf, loff_t off, size_t count)
{
	size_t buffer_size = ARRAY_SIZE(raw_response_data);

	memcpy(buf, raw_response_data, min(count, buffer_size));
	return count;
}

struct bin_attribute wilco_ec_attr_raw = {
	.attr = {
		.name = "raw_bin",
		.mode = 0600,
	},
	.size = EC_PROTO_DATA_LEN,
	.read = wilco_ec_raw_bin_read,
	.write = wilco_ec_raw_bin_write,
};

/*
 * raw: write a raw command and return the result
 *
 * example: read the EC info type 1:
 *  # echo 38 00 01 00 > raw
 *  # cat raw
 *  00 38 31 34 34 66 00 00 00 00 00 00 00 00 00 00 00...
 */

static ssize_t wilco_ec_show_raw(struct device *dev,
				 struct device_attribute *attr,
				 char *buf)
{
	ssize_t count = 0;
	int i;

	for (i = 0; i < EC_PROTO_DATA_LEN; ++i)
		count += scnprintf(buf + count, PAGE_SIZE - count,
				   "%02x ", raw_response_data[i]);

	count += scnprintf(buf + count, PAGE_SIZE - count, "\n");
	return count;
}

static ssize_t wilco_ec_store_raw(struct device *dev,
				  struct device_attribute *attr,
				  const char *buf, size_t count)
{
	struct wilco_ec_device *ec = dev_get_drvdata(dev);
	u8 raw_request_data[EC_PROTO_DATA_LEN];
	int in_offset = 0;
	int out_offset = 0;
	int ret;

	while (in_offset < count) {
		char word_buf[EC_PROTO_DATA_LEN];
		u8 byte;
		int start_offset = in_offset;
		int end_offset;

		/* Find the start of the byte */
		while (buf[start_offset] && isspace(buf[start_offset]))
			start_offset++;
		if (!buf[start_offset])
			break;

		/* Find the start of the next byte, if any */
		end_offset = start_offset;
		while (buf[end_offset] && !isspace(buf[end_offset]))
			end_offset++;
		if (start_offset > count || end_offset > count)
			break;
		if (start_offset > EC_PROTO_DATA_LEN ||
		    end_offset > EC_PROTO_DATA_LEN)
			break;

		/* Copy to a new NULL terminated string */
		memcpy(word_buf, buf + start_offset, end_offset - start_offset);
		word_buf[end_offset - start_offset] = '\0';

		/* Convert from hex string */
		ret = kstrtou8(word_buf, 16, &byte);
		if (ret)
			break;

		/* Fill this byte into the request buffer */
		raw_request_data[out_offset++] = byte;
		if (out_offset >= EC_PROTO_DATA_LEN)
			break;

		in_offset = end_offset;
	}
	if (out_offset == 0)
		return -EINVAL;

	/* Clear response data buffer */
	memset(raw_response_data, 0, EC_PROTO_DATA_LEN);

	/* Send the requested command + data as raw transaction */
	ret = wilco_ec_send_command(ec, raw_request_data[0],
				    raw_request_data + 1, out_offset - 1,
				    raw_response_data, EC_PROTO_DATA_LEN, -1);
	if (ret < 0)
		return ret;
	return count;
}

/*
 * version: show EC version information
 */

struct ec_info {
	u8 index;
	const char *label;
};

static ssize_t wilco_ec_show_info(struct wilco_ec_device *ec,
				  char *buf, ssize_t count,
				  struct ec_info *info)
{
	char result[EC_INFO_SIZE];
	int ret;

	ret = wilco_ec_simple_command(ec, EC_COMMAND_EC_INFO,
				      info->index, result, EC_INFO_SIZE);
	if (ret != EC_INFO_SIZE)
		return scnprintf(buf + count, PAGE_SIZE - count,
				 "%-12s : ERROR %d\n", info->label, ret);

	return scnprintf(buf + count, PAGE_SIZE - count,
			 "%-12s : %s\n", info->label, result);
}

static ssize_t wilco_ec_show_version(struct device *dev,
				     struct device_attribute *attr,
				     char *buf)
{
	struct wilco_ec_device *ec = dev_get_drvdata(dev);
	struct ec_info wilco_ec_info[] = {
		{ 0, "Label" },
		{ 1, "SVN Revision" },
		{ 2, "Model Number" },
		{ 3, "Build Date" },
		{ 0xff, NULL },
	};
	struct ec_info *info = wilco_ec_info;
	ssize_t c = 0;

	for (info = wilco_ec_info; info->label; info++)
		c += wilco_ec_show_info(ec, buf, c, info);
	return c;
}

/*
 * stealth: Enable/disable stealth mode
 *  0: Enable
 *  1: Disable
 */

static ssize_t wilco_ec_store_stealth_mode(struct device *dev,
					   struct device_attribute *attr,
					   const char *buf, size_t count)
{
	struct wilco_ec_device *ec = dev_get_drvdata(dev);
	u8 param;
	int ret;

	ret = kstrtou8(buf, 0, &param);
	if (ret)
		return ret;

	ret = wilco_ec_simple_command(ec, EC_COMMAND_STEALTH_MODE,
				      param, NULL, 0);
	if (ret < 0)
		return ret;
	return count;
}

static ssize_t wilco_ec_show_boot_flags(struct device *dev,
					struct device_attribute *attr,
					char *buf)
{
	struct wilco_ec_device *ec = dev_get_drvdata(dev);
	u8 bitmap;
	int ret;

	ret = wilco_ec_send_command(ec, EC_COMMAND_BOOT_FLAGS, NULL, 0,
				    &bitmap, sizeof(bitmap), 0);
	if (ret < 0)
		return ret;

	return scnprintf(buf, PAGE_SIZE, "%02x\n", bitmap);
}

/*
 * log: Read EC log data
 */

struct ec_log_entry {
	u8 data[4];
	u8 timestamp[4];
	u8 flags;
	u8 thermal[5];
} __packed;

struct ec_log_type {
	u8 type;
	const char *label;
};

static ssize_t show_log_entry(struct wilco_ec_device *ec,
			      struct ec_log_type *log, u8 index,
			      char *buf, ssize_t count)
{
	struct ec_log_entry entry;
	u8 request[] = { log->type, index };
	int ret;
	ssize_t count = 0;

	/* Read the the log entry for type+index */
	ret = wilco_ec_send_command(ec, EC_COMMAND_GET_LOG, request,
				    ARRAY_SIZE(request), (u8 *)&entry,
				    sizeof(entry), 0);
	if (ret != sizeof(entry))
		return -1;

	/* End of list */
	if (entry.data[0] == 0xff && entry.data[1] == 0xff)
		return 0;

	count += scnprintf(buf + count, PAGE_SIZE - count,
		"type=%s index=%d flags=%02x data=%02x_%02x_%02x_%02x ",
		log->label, index, entry.flags, entry.data[0],
		entry.data[1], entry.data[2], entry.data[3]);

	count += scnprintf(buf + count, PAGE_SIZE - count,
		"thermal=%02x_%02x_%02x_%02x_%02x time=%02x_%02x_%02x_%02x\n",
		entry.thermal[0], entry.thermal[1], entry.thermal[2],
		entry.thermal[3], entry.thermal[4],
		entry.timestamp[0], entry.timestamp[1],
		entry.timestamp[2], entry.timestamp[3]);

	return count;
}

static ssize_t wilco_ec_show_log(struct device *dev,
				 struct device_attribute *attr,
				 char *buf)
{
	struct wilco_ec_device *ec = dev_get_drvdata(dev);
	struct ec_log_type *log;
	struct ec_log_type log_types[] = {
		{ 1, "Power" },
		{ 2, "Progress" },
		{ 3, "Thermal" },
		{ 4, "BIOS" },
		{ 5, "Diag" },
		{ 0, NULL },
	};
	ssize_t ret, count = 0;
	int index;

	for (log = log_types; log->label; log++) {
		for (index = 0; index < EC_LOG_MAX_ENTRY; index++) {
			ret = show_log_entry(ec, log, index, buf, count);
			if (ret <= 0)
				break;
			count += ret;
		}
	}
	return count;
}

static DEVICE_ATTR(version, 0400, wilco_ec_show_version, NULL);
static DEVICE_ATTR(log, 0400, wilco_ec_show_log, NULL);
static DEVICE_ATTR(boot_flags, 0400, wilco_ec_show_boot_flags, NULL);
static DEVICE_ATTR(stealth, 0200, NULL, wilco_ec_store_stealth_mode);
static DEVICE_ATTR(raw, 0600, wilco_ec_show_raw, wilco_ec_store_raw);

static struct attribute *wilco_ec_attrs[] = {
	&dev_attr_version.attr,
	&dev_attr_log.attr,
	&dev_attr_boot_flags.attr,
	&dev_attr_stealth.attr,
	&dev_attr_raw.attr,
	NULL
};

struct attribute_group wilco_ec_attr_group = {
	.attrs = wilco_ec_attrs
};
