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
 *
 * This EC is an incompatible variant of the typical Chrome OS embedded
 * controller.  It uses the same low-level communication and a similar
 * protocol with some significant differences.  The EC firmware does
 * not support the same mailbox commands so it is not registered as a
 * cros_ec device type.
 */

#include <linux/acpi.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/mfd/cros_ec_lpc_mec.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include "wilco_ec.h"

#define EC_PROTO_VERSION	3

#define EC_CMDR_DATA		(1 << 0)  /* Data ready for host to read */
#define EC_CMDR_PENDING		(1 << 1)  /* Write pending to EC */
#define EC_CMDR_BUSY		(1 << 2)  /* EC is busy processing a command */
#define EC_CMDR_CMD		(1 << 3)  /* Last host write was a command */

#define EC_MAILBOX_ID		0xf0
#define EC_MAILBOX_VERSION	0
#define EC_MAILBOX_START	0xda
#define EC_MAILBOX_DATA_LEN	2

#define EC_ACPI_RES_COMMAND	0
#define EC_ACPI_RES_DATA	1
#define EC_ACPI_RES_PACKET	2

struct ec_host_request {
	u8 struct_version;	/* version (=3) */
	u8 checksum;		/* sum of all bytes must be 0 */
	u16 mailbox_id;		/* mailbox identiifer */
	u8 mailbox_version;	/* mailbox version (=0) */
	u8 reserved;		/* unused (=0) */
	u16 data_len;		/* length (+2 for command & reserved_raw) */
	u8 command;		/* mailbox command */
	u8 reserved_raw;	/* unused (=0) except by raw commands */
} __packed;

struct ec_host_response {
	u8 struct_version;	/* version (=3) */
	u8 checksum;		/* sum of all bytes must be 0 */
	u16 result;		/* result code */
	u16 data_len;		/* length of data after header */
	u8 reserved[3];		/* unused (=0) */
	u8 data[EC_PROTO_DATA_LEN];
} __packed;

struct wilco_ec_message {
	u8 command;		/* mailbox command code */
	u8 result;		/* request result */
	size_t request_len;	/* number of bytes to send to the EC */
	size_t response_len;	/* number of bytes expected from the EC */
	size_t ignore_len;	/* number of response data bytes to ignore */
	bool is_raw;		/* message is a raw command */
	u8 data[0];
};

static bool ec_response_timed_out(struct wilco_ec_device *ec)
{
	unsigned long one_second = jiffies + HZ;

	usleep_range(200, 300);
	do {
		if (!(inb(ec->io_command->start) &
		      (EC_CMDR_PENDING | EC_CMDR_BUSY)))
			return false;
		usleep_range(100, 200);
	} while (time_before(jiffies, one_second));

	return true;
}

static size_t wilco_ec_prepare(struct wilco_ec_device *ec,
			       struct wilco_ec_message *msg)
{
	struct ec_host_request *rq;
	u8 sum = 0;
	int i, len;

	memset(ec->request_data, 0, ec->request_len);
	memset(ec->response_data, 0, ec->response_len);

	rq = (struct ec_host_request *)ec->request_data;

	/* Fill in request packet */
	rq->struct_version = EC_PROTO_VERSION;
	rq->mailbox_id = EC_MAILBOX_ID;
	rq->mailbox_version = EC_MAILBOX_VERSION;
	rq->data_len = msg->request_len + EC_MAILBOX_DATA_LEN;
	rq->command = msg->command;

	/* Request header */
	len = sizeof(*rq);

	if (msg->is_raw && msg->request_len) {
		/* Raw message, do not ignore reserved_raw */
		rq->reserved_raw = msg->data[0];
		memcpy(ec->request_data + len, msg->data + 1,
		       msg->request_len - 1);
		len += msg->request_len - 1;
	} else if (msg->request_len) {
		/* Request data */
		memcpy(ec->request_data + len, msg->data, msg->request_len);
		len += msg->request_len;
	}

	/* Update checksum */
	for (i = 0; i < len; i++)
		sum += ec->request_data[i];
	rq->checksum = -sum;

	return len;
}

static int wilco_ec_transfer(struct wilco_ec_device *ec,
			     struct wilco_ec_message *msg)
{
	struct ec_host_response *rs;
	int ret = 0;
	u8 sum;

	dev_dbg(ec->dev,
		"transfer: cmd=0x%02x raw=%d ignore=%d rslen=%d rqlen=%d\n"
		 msg->command, msg->is_raw, msg->ignore_len,
		 msg->response_len, msg->request_len);

	if (msg->request_len > ec->request_len) {
		dev_err(ec->dev, "request data too large: %d > %d\n",
			msg->request_len, ec->request_len);
		return -EINVAL;
	}
	if (msg->response_len > ec->response_len) {
		dev_err(ec->dev, "response data too large: %d > %d\n",
			msg->response_len, ec->response_len);
		return -EINVAL;
	}

	mutex_lock(&ec->lock);

	/* Prepare request packet */
	ret = wilco_ec_prepare(ec, msg);

	/* Write request packet */
	cros_ec_lpc_io_bytes_mec(MEC_IO_WRITE, ec->io_packet->start,
				 ret, ec->request_data);

	/* Fill the remaining input buffer with zeroes */
	if (ret < EC_PROTO_DATA_LEN) {
		u8 zero_buf[EC_PROTO_DATA_LEN] = {0};

		cros_ec_lpc_io_bytes_mec(MEC_IO_WRITE,
					 ec->io_packet->start + ret,
					 EC_PROTO_DATA_LEN - ret,
					 zero_buf);
	}

	/* Start the command */
	outb(EC_MAILBOX_START, ec->io_command->start);
	if (ec_response_timed_out(ec)) {
		dev_err(ec->dev, "response timed out\n");
		ret = -EIO;
		goto done;
	}

	/* Check result */
	msg->result = inb(ec->io_data->start);
	if (msg->result != 0) {
		dev_err(ec->dev, "bad response: %d\n", msg->result);
		ret = -EIO;
		goto done;
	}

	/* Read back response */
	rs = (struct ec_host_response *)ec->response_data;
	sum = cros_ec_lpc_io_bytes_mec(MEC_IO_READ, ec->io_packet->start,
				       sizeof(*rs), ec->response_data);
	if (sum) {
		dev_err(ec->dev, "bad packet checksum %02x\n", rs->checksum);
		ret = -EBADMSG;
		goto done;
	}
	msg->result = rs->result;

	/* EC always returns EC_PROTO_DATA_LEN bytes */
	if (rs->data_len > EC_PROTO_DATA_LEN) {
		dev_err(ec->dev, "packet too long (%d bytes, expected %d)",
			rs->data_len, EC_PROTO_DATA_LEN);
		ret = -EMSGSIZE;
		goto done;
	}

	/* Ignore returned data size for raw messages */
	if (!msg->is_raw && msg->response_len > rs->data_len) {
		dev_err(ec->dev, "data too short (%d bytes, expected %d)",
			rs->data_len, msg->response_len);
		ret = -EMSGSIZE;
		goto done;
	}

	/* Ignore response data bytes as requested */
	memcpy(msg->data, rs->data + msg->ignore_len, msg->response_len);

	/* Return actual amount of data received */
	ret = msg->response_len;
done:
	mutex_unlock(&ec->lock);
	return ret;
}

int wilco_ec_send_command(struct wilco_ec_device *ec, u8 command,
			  const u8 *request_data, size_t request_len,
			  u8 *response_data, size_t response_len,
			  int ignore_len)
{
	struct wilco_ec_message *msg;
	int ret;

	if (request_len > ec->request_len ||
	    response_len > ec->response_len ||
	    (request_len && !request_data) ||
	    (response_len && !response_data))
		return -EINVAL;

	/* Allocate enough to store request and response */
	msg = kzalloc(sizeof(*msg) + max(request_len, response_len),
		      GFP_KERNEL);
	if (!msg)
		return -ENOMEM;

	/* Prepare message structure */
	msg->command = command;
	msg->request_len = request_len;
	msg->response_len = response_len;

	/* ignore_len < 0 indicates a raw transaction */
	if (ignore_len < 0) {
		msg->is_raw = true;
		msg->ignore_len = 0;
	} else {
		msg->ignore_len = ignore_len;
	}

	/* Copy request data if present */
	if (request_len)
		memcpy(msg->data, request_data, request_len);

	/* Do the EC transfer */
	ret = wilco_ec_transfer(ec, msg);

	/* Copy response data if present */
	if (ret > 0 && response_len)
		memcpy(response_data, msg->data, response_len);

	/* Return error if message result is non-zero */
	if (ret >= 0 && msg->result)
		ret = -EBADMSG;

	kfree(msg);
	return ret;
}

static void wilco_ec_acpi_notify(acpi_handle device, u32 value, void *data)
{
	struct wilco_ec_device *ec = data;

	dev_info(ec->dev, "wilco_ec_acpi_notify: 0x%08x\n", value);
}

static struct resource *wilco_get_resource(struct platform_device *pdev,
					   int index)
{
	struct device *dev = &pdev->dev;
	struct resource *res;

	res = platform_get_resource(pdev, IORESOURCE_IO, index);
	if (!res) {
		dev_err(dev, "couldn't find IO resource %d\n", index);
		return NULL;
	}

	if (!devm_request_region(dev, res->start, resource_size(res),
				 dev_name(dev))) {
		dev_err(dev, "couldn't reserve IO region %d\n", index);
		return NULL;
	}

	return res;
}

static int wilco_ec_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct acpi_device *adev = ACPI_COMPANION(dev);
	struct wilco_ec_device *ec;
	acpi_status status;

	if (!adev)
		return -ENODEV;

	ec = devm_kzalloc(dev, sizeof(*ec), GFP_KERNEL);
	if (!ec)
		return -ENOMEM;
	platform_set_drvdata(pdev, ec);
	ec->dev = dev;
	mutex_init(&ec->lock);

	/* Prepare access to IO regions provided by ACPI */
	ec->io_command = wilco_get_resource(pdev, 0);	/* command */
	ec->io_data = wilco_get_resource(pdev, 1);		/* data */
	ec->io_packet = wilco_get_resource(pdev, 2);	/* MEC EMI */
	if (!ec->io_command || !ec->io_data || !ec->io_packet)
		return -ENODEV;

	/* Request data buffer */
	ec->request_len = sizeof(struct ec_host_request) +
		EC_PROTO_DATA_LEN;
	ec->request_data = devm_kzalloc(dev, ec->request_len, GFP_KERNEL);
	if (!ec->request_data)
		return -ENOMEM;

	/* Response data buffer */
	ec->response_len = sizeof(struct ec_host_response);
	ec->response_data = devm_kzalloc(dev, ec->response_len, GFP_KERNEL);
	if (!ec->response_data)
		return -ENOMEM;

	/* Install ACPI handler for Notify events */
	status = acpi_install_notify_handler(adev->handle, ACPI_ALL_NOTIFY,
					     wilco_ec_acpi_notify, ec);
	if (ACPI_FAILURE(status))
		dev_warn(dev, "Failed to register notifier %08x\n", status);

	/* Create sysfs files for usespace interaction */
	if (sysfs_create_group(&dev->kobj, &wilco_ec_attr_group))
		return -ENODEV;

	/* Set up raw binary interface */
	wilco_ec_attr_raw.private = ec;
	if (device_create_bin_file(dev, &wilco_ec_attr_raw)) {
		sysfs_remove_group(&dev->kobj, &wilco_ec_attr_group);
		return -ENODEV;
	}

	/* Initialize cros_ec register interface for communication */
	cros_ec_lpc_mec_init(ec->io_packet->start, EC_PROTO_DATA_LEN);

	return 0;
}

static int wilco_ec_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct acpi_device *adev = ACPI_COMPANION(dev);

	device_remove_bin_file(dev, &wilco_ec_attr_raw);
	sysfs_remove_group(&dev->kobj, &wilco_ec_attr_group);

	if (adev)
		acpi_remove_notify_handler(adev->handle, ACPI_ALL_NOTIFY,
					   wilco_ec_acpi_notify);

	/* Teardown cros_ec interface */
	cros_ec_lpc_mec_destroy();

	return 0;
}

static const struct acpi_device_id wilco_ec_acpi_device_ids[] = {
	{ "GOOG000A", 0 },
	{ }
};
MODULE_DEVICE_TABLE(acpi, wilco_ec_acpi_device_ids);

#ifdef CONFIG_PM_SLEEP
static int __maybe_unused wilco_ec_suspend(struct device *dev)
{
	return 0;
}

static int __maybe_unused wilco_ec_resume(struct device *dev)
{
	return 0;
}
#endif

const struct dev_pm_ops wilco_ec_pm_ops = {
	SET_LATE_SYSTEM_SLEEP_PM_OPS(wilco_ec_suspend, wilco_ec_resume)
};

static struct platform_driver wilco_ec_driver = {
	.driver = {
		.name = "wilco_ec",
		.acpi_match_table = wilco_ec_acpi_device_ids,
		.pm = &wilco_ec_pm_ops,
	},
	.probe = wilco_ec_probe,
	.remove = wilco_ec_remove,
};

module_platform_driver(wilco_ec_driver);

MODULE_AUTHOR("Duncan Laurie <dlaurie@chromium.org>");
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("ChromeOS Wilco EC driver");
MODULE_ALIAS("platform:wilco-ec");
