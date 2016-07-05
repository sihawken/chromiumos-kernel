/*
 * cros_ec_debugfs - debug logs for Chrome OS EC
 *
 * Copyright 2015 Google, Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include <linux/ctype.h>
#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/mfd/cros_ec.h>
#include <linux/mfd/cros_ec_commands.h>
#include <linux/mfd/cros_ec_dev.h>
#include <linux/poll.h>
#include <linux/sched.h>
#include <linux/seq_file.h>
#include <linux/slab.h>

#include "cros_ec_debugfs.h"

#define LOG_SHIFT		14
#define LOG_SIZE		(1 << LOG_SHIFT)
#define LOG_POLL_SEC		10
#define LOG_DROPPED_MESSAGE	"\n... some logs may have been dropped ...\n"

#define CIRC_NEXT(idx, size)	(((idx) + 1) & ((size) - 1))

/*
 * TODO(ejcaruso): Move this from a recurring task to being triggered by
 * host events in the future. For now, this should expose a stable interface
 * for a userspace log concatenator.
 *
 * Note: We also need to make sure that the EC log on the UART is large enough,
 * so that it is unlikely enough to overlow within LOG_POLL_SEC.
 */
static void cros_ec_console_log_work(struct work_struct *__work)
{
	struct cros_ec_debugfs *debug_info =
		container_of(to_delayed_work(__work),
			     struct cros_ec_debugfs,
			     log_poll_work);
	struct cros_ec_dev *ec = debug_info->ec;
	struct circ_buf *cb = &debug_info->log_buffer;
	struct cros_ec_command snapshot_msg = {
		.version = 0,
		.command = EC_CMD_CONSOLE_SNAPSHOT + ec->cmd_offset,
		.outdata = NULL,
		.outsize = 0,
		.indata = NULL,
		.insize = 0,
	};

	struct ec_params_console_read_v1 params = {
		.subcmd = CONSOLE_READ_RECENT,
	};

	struct cros_ec_command read_msg = {
		.version = 1,
		.command = EC_CMD_CONSOLE_READ + ec->cmd_offset,
		.outdata = (void *)&params,
		.outsize = sizeof(params),
		.indata = debug_info->ec_buffer,
		.insize = debug_info->ec_buffer_size,
	};

	int idx;
	int buf_space;
	int ret;

	ret = cros_ec_cmd_xfer(ec->ec_dev, &snapshot_msg);
	if (ret < 0) {
		dev_err(ec->dev, "EC communication failed\n");
		goto resched;
	}
	if (snapshot_msg.result != EC_RES_SUCCESS) {
		dev_err(ec->dev, "EC failed to snapshot the console log\n");
		goto resched;
	}

	/* Loop until we have read everything, or there's an error. */
	mutex_lock(&debug_info->log_mutex);
	buf_space = CIRC_SPACE(cb->head, cb->tail, LOG_SIZE);

	while (1) {
		if (!buf_space) {
			debug_info->log_may_have_dropped = true;
			break;
		}

		memset(debug_info->ec_buffer, '\0', debug_info->ec_buffer_size);
		ret = cros_ec_cmd_xfer(ec->ec_dev, &read_msg);
		if (ret < 0) {
			dev_err(ec->dev, "EC communication failed\n");
			break;
		}
		if (read_msg.result != EC_RES_SUCCESS) {
			dev_err(ec->dev,
				"EC failed to read the console log\n");
			break;
		}

		/* If the buffer is empty, we're done here. */
		if (debug_info->ec_buffer[0] == '\0')
			break;

		idx = 0;
		while (debug_info->ec_buffer[idx] != '\0' &&
		       idx < debug_info->ec_buffer_size &&
		       buf_space > 0) {
			cb->buf[cb->head] = debug_info->ec_buffer[idx];
			cb->head = CIRC_NEXT(cb->head, LOG_SIZE);
			idx++;
			buf_space--;
		}

		wake_up(&debug_info->log_wq);
	}

	mutex_unlock(&debug_info->log_mutex);

resched:
	schedule_delayed_work(&debug_info->log_poll_work,
			      msecs_to_jiffies(LOG_POLL_SEC * 1000));
}

static int cros_ec_console_log_show(struct seq_file *m, void *data)
{
	struct cros_ec_debugfs *debug_info = m->private;
	struct circ_buf *cb = &debug_info->log_buffer;
	int to_write;
	int ret;

	mutex_lock(&debug_info->log_mutex);
	wait_event_cmd(debug_info->log_wq,
		       CIRC_CNT(cb->head, cb->tail, LOG_SIZE),
		       mutex_unlock(&debug_info->log_mutex),
		       mutex_lock(&debug_info->log_mutex));

	to_write = CIRC_CNT_TO_END(cb->head, cb->tail, LOG_SIZE);
	ret = seq_write(m, cb->buf + cb->tail, to_write);
	if (ret < 0)
		goto error;

	if (cb->head >= cb->tail)
		goto out;

	ret = seq_write(m, cb->buf, cb->head);
	if (ret < 0)
		goto error;

out:
	if (debug_info->log_may_have_dropped) {
		seq_puts(m, LOG_DROPPED_MESSAGE);
		debug_info->log_may_have_dropped = false;
	}

	cb->tail = cb->head;

error:
	mutex_unlock(&debug_info->log_mutex);
	return ret;
}

static int cros_ec_console_log_open(struct inode *inode, struct file *file)
{
	struct cros_ec_debugfs *debug_info = inode->i_private;

	return single_open_size(file,
				cros_ec_console_log_show,
				debug_info,
				LOG_SIZE + sizeof(LOG_DROPPED_MESSAGE));
}

static unsigned int cros_ec_console_log_poll(struct file *file,
					     poll_table *wait)
{
	struct seq_file *m = file->private_data;
	struct cros_ec_debugfs *debug_info = m->private;
	unsigned int mask = 0;

	poll_wait(file, &debug_info->log_wq, wait);

	mutex_lock(&debug_info->log_mutex);
	if (CIRC_CNT(debug_info->log_buffer.head,
		     debug_info->log_buffer.tail,
		     LOG_SIZE))
		mask |= POLLIN | POLLRDNORM;
	mutex_unlock(&debug_info->log_mutex);

	return mask;
}

const struct file_operations cros_ec_console_log_fops = {
	.owner = THIS_MODULE,
	.open = cros_ec_console_log_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.poll = cros_ec_console_log_poll,
	.release = single_release,
};

static int ec_read_version_supported(struct cros_ec_dev *ec)
{
	struct ec_params_get_cmd_versions_v1 params = {
		.cmd = EC_CMD_CONSOLE_READ,
	};
	struct ec_response_get_cmd_versions response;
	struct cros_ec_command msg = {
		.version = 0,
		.command = EC_CMD_GET_CMD_VERSIONS + ec->cmd_offset,
		.outdata = (void *)&params,
		.outsize = sizeof(params),
		.indata = (void *)&response,
		.insize = sizeof(response),
	};
	int ret;

	ret = cros_ec_cmd_xfer(ec->ec_dev, &msg);
	return ret >= 0 &&
	       msg.result == EC_RES_SUCCESS &&
	       (response.version_mask & EC_VER_MASK(1));
}

static int cros_ec_create_console_log(struct cros_ec_debugfs *debug_info)
{
	struct cros_ec_dev *ec = debug_info->ec;
	char *buf;

	if (!ec_read_version_supported(ec)) {
		dev_warn(ec->dev,
			"device does not support reading the console log\n");
		return 0;
	}

	buf = devm_kzalloc(ec->dev, LOG_SIZE, GFP_KERNEL);
	if (!buf)
		return -ENOMEM;

	debug_info->ec_buffer_size = ec->ec_dev->max_response;
	debug_info->ec_buffer = devm_kzalloc(ec->dev,
					debug_info->ec_buffer_size, GFP_KERNEL);
	if (!debug_info->ec_buffer)
		return -ENOMEM;

	if (!debugfs_create_file("console_log",
				 S_IFREG | S_IRUGO,
				 debug_info->dir,
				 debug_info,
				 &cros_ec_console_log_fops))
		return -ENOMEM;

	debug_info->log_buffer.buf = buf;
	debug_info->log_buffer.head = 0;
	debug_info->log_buffer.tail = 0;
	debug_info->log_may_have_dropped = false;

	mutex_init(&debug_info->log_mutex);
	init_waitqueue_head(&debug_info->log_wq);

	INIT_DELAYED_WORK(&debug_info->log_poll_work,
			  cros_ec_console_log_work);
	schedule_delayed_work(&debug_info->log_poll_work, 0);

	return 0;
}

static void cros_ec_cleanup_console_log(struct cros_ec_debugfs *debug_info)
{
	if (debug_info->log_buffer.buf) {
		cancel_delayed_work_sync(&debug_info->log_poll_work);
		mutex_destroy(&debug_info->log_mutex);
	}
}

static u8 read_mapped_mem8(struct cros_ec_device *ec_dev,
				unsigned int offset)
{
	int ret;
	u8 val;

	ret = ec_dev->cmd_readmem(ec_dev, offset, sizeof(val), &val);
	if (ret <= 0)
		return ret;
	return val;
}

static u32 read_mapped_mem32(struct cros_ec_device *ec_dev,
				unsigned int offset)
{
	int ret;
	u32 val;

	ret = ec_dev->cmd_readmem(ec_dev, offset, sizeof(val), &val);
	if (ret <= 0)
		return ret;

	return val;
}

static int read_mapped_string(struct cros_ec_device *ec_dev,
			      unsigned int offset, char *buffer, int max_size)
{
	return ec_dev->cmd_readmem(ec_dev, offset, max_size, buffer);
}

static bool is_string_printable(const char *buf)
{
	while (*buf) {
		if (!isprint(*buf))
			return false;
		buf++;
	}

	return true;
}

/* Check SBS numerical value range */
static bool is_battery_range(int val)
{
	return (val >= 0 && val <= 65535);
}

static int cros_ec_battery_show(struct seq_file *m, void *data)
{
	struct cros_ec_debugfs *debug_info = m->private;
	struct cros_ec_device *ec_dev = debug_info->ec->ec_dev;
	char batt_text[EC_MEMMAP_TEXT_MAX];
	int rv, val;

	val = read_mapped_mem8(ec_dev, EC_MEMMAP_BATTERY_VERSION);
	if (val < 1) {
		seq_printf(m, "Battery version %d is not supported\n", val);
		return 0;
	}

	seq_puts(m, "Battery info:\n");

	rv = read_mapped_string(ec_dev, EC_MEMMAP_BATT_MFGR, batt_text,
			sizeof(batt_text));
	if (rv < 0 || !is_string_printable(batt_text))
		goto cmd_error;
	seq_printf(m, "  OEM name:               %s\n", batt_text);

	rv = read_mapped_string(ec_dev, EC_MEMMAP_BATT_MODEL, batt_text,
			sizeof(batt_text));
	if (rv < 0 || !is_string_printable(batt_text))
		goto cmd_error;
	seq_printf(m, "  Model number:           %s\n", batt_text);

	rv = read_mapped_string(ec_dev, EC_MEMMAP_BATT_TYPE, batt_text,
			sizeof(batt_text));
	if (rv < 0 || !is_string_printable(batt_text))
		goto cmd_error;
	seq_printf(m, "  Chemistry   :           %s\n", batt_text);

	rv = read_mapped_string(ec_dev, EC_MEMMAP_BATT_SERIAL, batt_text,
			sizeof(batt_text));
	seq_printf(m, "  Serial number:          %s\n", batt_text);

	val = read_mapped_mem32(ec_dev, EC_MEMMAP_BATT_DCAP);
	if (!is_battery_range(val))
		goto cmd_error;
	seq_printf(m, "  Design capacity:        %u mAh\n", val);

	val = read_mapped_mem32(ec_dev, EC_MEMMAP_BATT_LFCC);
	if (!is_battery_range(val))
		goto cmd_error;
	seq_printf(m, "  Last full charge:       %u mAh\n", val);

	val = read_mapped_mem32(ec_dev, EC_MEMMAP_BATT_DVLT);
	if (!is_battery_range(val))
		goto cmd_error;
	seq_printf(m, "  Design output voltage   %u mV\n", val);

	val = read_mapped_mem32(ec_dev, EC_MEMMAP_BATT_CCNT);
	if (!is_battery_range(val))
		goto cmd_error;
	seq_printf(m, "  Cycle count             %u\n", val);

	val = read_mapped_mem32(ec_dev, EC_MEMMAP_BATT_VOLT);
	if (!is_battery_range(val))
		goto cmd_error;
	seq_printf(m, "  Present voltage         %u mV\n", val);

	val = read_mapped_mem32(ec_dev, EC_MEMMAP_BATT_RATE);
	if (!is_battery_range(val))
		goto cmd_error;
	seq_printf(m, "  Present current         %u mA\n", val);

	val = read_mapped_mem32(ec_dev, EC_MEMMAP_BATT_CAP);
	if (!is_battery_range(val))
		goto cmd_error;
	seq_printf(m, "  Remaining capacity      %u mAh\n", val);

	val = read_mapped_mem8(ec_dev, EC_MEMMAP_BATT_FLAG);
	seq_printf(m, "  Flags                   0x%02x", val);
	if (val & EC_BATT_FLAG_AC_PRESENT)
		seq_puts(m, " AC_PRESENT");
	if (val & EC_BATT_FLAG_BATT_PRESENT)
		seq_puts(m, " BATT_PRESENT");
	if (val & EC_BATT_FLAG_DISCHARGING)
		seq_puts(m, " DISCHARGING");
	if (val & EC_BATT_FLAG_CHARGING)
		seq_puts(m, " CHARGING");
	if (val & EC_BATT_FLAG_LEVEL_CRITICAL)
		seq_puts(m, " LEVEL_CRITICAL");
	seq_puts(m, "\n");

	return 0;

cmd_error:
	seq_puts(m, "Bad battery info value. Check protocol version.\n");
	return 0;
}

static int cros_ec_battery_open(struct inode *inode, struct file *file)
{
	struct cros_ec_debugfs *debug_info = inode->i_private;

	return single_open(file, cros_ec_battery_show, debug_info);
}

const struct file_operations cros_ec_battery_fops = {
	.owner = THIS_MODULE,
	.open = cros_ec_battery_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
};

static int cros_ec_create_battery(struct cros_ec_debugfs *debug_info)
{
	struct cros_ec_dev *ec = debug_info->ec;

	if (!ec->ec_dev->cmd_readmem) {
		dev_warn(ec->dev,
		   "Device does not support readmem: no battery information\n");
		return 0;
	}

	if (!debugfs_create_file("battery",
				 S_IFREG | S_IRUGO,
				 debug_info->dir,
				 debug_info,
				 &cros_ec_battery_fops))
		return -ENOMEM;

	return 0;
}

static int cros_ec_panicinfo_show(struct seq_file *m, void *data)
{
	struct cros_ec_debugfs *debug_info = m->private;
	struct cros_ec_device *ec_dev = debug_info->ec->ec_dev;
	int ret, i;
	u8 *pdata;
	struct cros_ec_command msg = {
		.version = 0,
		.command = EC_CMD_GET_PANIC_INFO,
		.outdata = NULL,
		.outsize = 0,
		.insize = ec_dev->max_response,
	};

	pdata = kzalloc(msg.insize, GFP_KERNEL);
	if (!pdata)
		return -ENOMEM;

	msg.indata = pdata;

	ret = cros_ec_cmd_xfer(ec_dev, &msg);
	if (ret < 0) {
		seq_puts(m, "EC command error!\n");
		goto free;
	}

	if (ret == 0) {
		seq_puts(m, "No panic data.\n");
		goto free;
	}

	for (i = 0; i < ret; i++)
		seq_printf(m, "%02x", pdata[i]);
	seq_puts(m, "\n");
	ret = 0;

free:
	kfree(pdata);
	return ret;
}

static int cros_ec_panicinfo_open(struct inode *inode, struct file *file)
{
	struct cros_ec_debugfs *debug_info = inode->i_private;

	return single_open(file, cros_ec_panicinfo_show, debug_info);
}

const struct file_operations cros_ec_panicinfo_fops = {
	.owner = THIS_MODULE,
	.open = cros_ec_panicinfo_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
};

static int cros_ec_create_panicinfo(struct cros_ec_debugfs *debug_info)
{
	if (!debugfs_create_file("panicinfo",
				 S_IFREG | S_IRUGO,
				 debug_info->dir,
				 debug_info,
				 &cros_ec_panicinfo_fops))
		return -ENOMEM;

	return 0;
}

int cros_ec_debugfs_init(struct cros_ec_dev *ec)
{
	struct cros_ec_dev_platform *ec_platform = dev_get_platdata(ec->dev);
	const char *name = ec_platform->ec_name;
	struct cros_ec_debugfs *debug_info;
	int ret;

	debug_info = devm_kzalloc(ec->dev, sizeof(*debug_info), GFP_KERNEL);
	if (!debug_info)
		return -ENOMEM;

	debug_info->ec = ec;
	debug_info->dir = debugfs_create_dir(name, NULL);
	if (!debug_info->dir)
		return -ENOMEM;

	ret = cros_ec_create_battery(debug_info);
	if (ret)
		goto remove_debugfs;

	ret = cros_ec_create_panicinfo(debug_info);
	if (ret)
		goto remove_debugfs;

	ret = cros_ec_create_console_log(debug_info);
	if (ret)
		goto remove_debugfs;

	ec->debug_info = debug_info;

	return 0;

remove_debugfs:
	debugfs_remove_recursive(debug_info->dir);
	return ret;
}

void cros_ec_debugfs_remove(struct cros_ec_dev *ec)
{
	if (!ec->debug_info)
		return;

	debugfs_remove_recursive(ec->debug_info->dir);
	cros_ec_cleanup_console_log(ec->debug_info);
}
