/**
 * Copyright (c) 2016 Fingerprint Cards AB <tech@fingerprints.com>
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
#include <linux/cdev.h>
#include <linux/delay.h>
#include <linux/gpio.h>
#include <linux/gpio/consumer.h>
#include <linux/idr.h>
#include <linux/interrupt.h>
#include <linux/mfd/cros_ec.h>
#include <linux/mfd/cros_ec_commands.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/poll.h>
#include <linux/regulator/consumer.h>
#include <linux/spi/spi.h>
#include <linux/types.h>
#include <asm/unaligned.h>

#define FPC_NUM_SUPPLIES	2

#define FPC_CMD_RESET		0xF8
#define FPC_CMD_SLEEP		0x28
#define FPC_CMD_CLEAR_IRQ	0x1C

#define FPC_REG_IRQ		0x18
#define FPC_REG_HWID		0xfc
#define FPC_REG_STATUS		0x14

#define FPC_FINGER_PRESENT	BIT(0)
#define FPC_RESET_MASK		0xFF
#define FPC_IDLE_MASK		0x1E

#define FPC_MAX_REG_SIZE	30
#define FPC_MAX_SETUP_REGS	16
#define FPC_MAX_POLL		100

#ifndef VM_RESERVED
#define  VM_RESERVED	(VM_DONTEXPAND | VM_DONTDUMP)
#endif

struct fpc_setup_xfer {
	u8 xfer_buf[FPC_MAX_REG_SIZE];
	int32_t xfer_size;
};

struct fpc_setup_data {
	struct fpc_setup_xfer xfers[FPC_MAX_SETUP_REGS];
	int32_t number_of_xfers;
};

struct fpc_data {
	struct device dev;
	struct cdev cdev;

	struct spi_device *spi;

	struct regulator_bulk_data supplies[FPC_NUM_SUPPLIES];
	struct gpio_desc *reset_gpio;

	wait_queue_head_t wait;

	struct mutex mutex;

	bool opened;
	bool dead;
	bool data_available;

	u16 hwid;

	u8 *xfer_buf;
	size_t xfer_size;

	struct fpc_setup_data *setup_data;

	u8 scratch_buf[4] ____cacheline_aligned;

#ifdef CONFIG_FPC1020_PASSTHRU_HACK
	/* For FP MCU passthrough */
	s64 last_transfer_ns;
	unsigned int start_of_msg_delay;
	unsigned int end_of_msg_delay;
	u8 *din;
	u8 *dout;
	int din_size;
	int dout_size;
#endif
};

static struct class *fpc_class;
static const char fpc_char_device_name[] = "fpc_sensor";
static int fpc_major;
static DEFINE_IDA(fpc_minor_ida);

static irqreturn_t fpc1020_irq_handler(int irq, void *_dev)
{
	struct fpc_data *fpc = _dev;

	wake_up(&fpc->wait);
	return IRQ_HANDLED;
}

#ifdef CONFIG_FPC1020_PASSTHRU_HACK

/* The header byte, which follows the preamble */
#define EC_MSG_HEADER			0xec

/*
 * Number of EC preamble bytes we read at a time. Since it takes
 * about 400-500us for the EC to respond there is not a lot of
 * point in tuning this. If the EC could respond faster then
 * we could increase this so that might expect the preamble and
 * message to occur in a single transaction. However, the maximum
 * SPI transfer size is 256 bytes, so at 5MHz we need a response
 * time of perhaps <320us (200 bytes / 1600 bits).
 */
#define EC_MSG_PREAMBLE_COUNT		32

/*
 * Allow for a long time for the EC to respond.  We support i2c
 * tunneling and support fairly long messages for the tunnel (249
 * bytes long at the moment).  If we're talking to a 100 kHz device
 * on the other end and need to transfer ~256 bytes, then we need:
 *  10 us/bit * ~10 bits/byte * ~256 bytes = ~25ms
 *
 * We'll wait 8 times that to handle clock stretching and other
 * paranoia.  Note that some battery gas gauge ICs claim to have a
 * clock stretch of 144ms in rare situations.  That's incentive for
 * not directly passing i2c through, but it's too late for that for
 * existing hardware.
 *
 * It's pretty unlikely that we'll really see a 249 byte tunnel in
 * anything other than testing.  If this was more common we might
 * consider having slow commands like this require a GET_STATUS
 * wait loop.  The 'flash write' command would be another candidate
 * for this, clocking in at 2-3ms.
 */
#define EC_MSG_DEADLINE_MS		200

/*
  * Time between raising the SPI chip select (for the end of a
  * transaction) and dropping it again (for the next transaction).
  * If we go too fast, the EC will miss the transaction. We know that we
  * need at least 70 us with the 16 MHz STM32 EC, so go with 200 us to be
  * safe.
  */
#define EC_SPI_RECOVERY_TIME_NS	(200 * 1000)

static int terminate_request(struct fpc_data *fpc)
{
	struct spi_message msg;
	struct spi_transfer trans;
	int ret;

	/*
	 * Turn off CS, possibly adding a delay to ensure the rising edge
	 * doesn't come too soon after the end of the data.
	 */
	spi_message_init(&msg);
	memset(&trans, 0, sizeof(trans));
	trans.delay_usecs = fpc->end_of_msg_delay;
	spi_message_add_tail(&trans, &msg);

	ret = spi_sync_locked(fpc->spi, &msg);

	/* Reset end-of-response timer */
	fpc->last_transfer_ns = ktime_get_ns();
	if (ret < 0) {
		dev_err(&fpc->dev, "cs-deassert spi transfer failed: %d\n",
			ret);
	}

	return ret;
}

/**
 * receive_n_bytes - receive n bytes from the EC.
 *
 * Assumes buf is a pointer into the fpc->din buffer
 */
static int receive_n_bytes(struct fpc_data *fpc, u8 *buf, int n)
{
	struct spi_transfer trans;
	struct spi_message msg;
	int ret;

	BUG_ON(buf - fpc->din + n > fpc->din_size);

	memset(&trans, 0, sizeof(trans));
	trans.cs_change = 1;
	trans.rx_buf = buf;
	trans.len = n;

	spi_message_init(&msg);
	spi_message_add_tail(&trans, &msg);
	ret = spi_sync_locked(fpc->spi, &msg);
	if (ret < 0)
		dev_err(&fpc->dev, "spi transfer failed: %d\n", ret);

	return ret;
}

/**
 * cros_ec_spi_receive_packet - Receive a packet from the EC.
 *
 * This function has two phases: reading the preamble bytes (since if we read
 * data from the EC before it is ready to send, we just get preamble) and
 * reading the actual message.
 *
 * The received data is placed into fpc->din.
 *
 * @fpc: FP MCU device
 * @need_len: Number of message bytes we need to read
 */
static int cros_ec_spi_receive_packet(struct fpc_data *fpc,
				      int need_len)
{
	struct ec_host_response *response;
	u8 *ptr, *end;
	int ret;
	unsigned long deadline;
	int todo;

	BUG_ON(EC_MSG_PREAMBLE_COUNT > fpc->din_size);

	/* Receive data until we see the header byte */
	deadline = jiffies + msecs_to_jiffies(EC_MSG_DEADLINE_MS);
	while (true) {
		unsigned long start_jiffies = jiffies;

		ret = receive_n_bytes(fpc, fpc->din, EC_MSG_PREAMBLE_COUNT);
		if (ret < 0)
			return ret;

		ptr = fpc->din;
		for (end = ptr + EC_MSG_PREAMBLE_COUNT; ptr != end; ptr++) {
			if (*ptr == EC_SPI_FRAME_START) {
				dev_dbg(&fpc->dev, "msg found at %zd\n",
					ptr - fpc->din);
				break;
			}
		}
		if (ptr != end)
			break;

		/*
		 * Use the time at the start of the loop as a timeout.  This
		 * gives us one last shot at getting the transfer and is useful
		 * in case we got context switched out for a while.
		 */
		if (time_after(start_jiffies, deadline)) {
			dev_warn(&fpc->dev, "EC failed to respond in time\n");
			return -ETIMEDOUT;
		}
	}

	/*
	 * ptr now points to the header byte. Copy any valid data to the
	 * start of our buffer
	 */
	todo = end - ++ptr;
	BUG_ON(todo < 0 || todo > fpc->din_size);
	todo = min(todo, need_len);
	memmove(fpc->din, ptr, todo);
	ptr = fpc->din + todo;
	dev_dbg(&fpc->dev, "need %d, got %d bytes from preamble\n",
		need_len, todo);
	need_len -= todo;

	/* If the entire response struct wasn't read, get the rest of it. */
	if (todo < sizeof(*response)) {
		ret = receive_n_bytes(fpc, ptr, sizeof(*response) - todo);
		if (ret < 0)
			return -EBADMSG;
		ptr += (sizeof(*response) - todo);
		todo = sizeof(*response);
	}

	response = (struct ec_host_response *)fpc->din;

	/* Abort if data_len is too large. */
	if (response->data_len > fpc->din_size)
		return -EMSGSIZE;

	/* Receive data until we have it all */
	while (need_len > 0) {
		/*
		 * We can't support transfers larger than the SPI FIFO size
		 * unless we have DMA. We don't have DMA on the ISP SPI ports
		 * for Exynos. We need a way of asking SPI driver for
		 * maximum-supported transfer size.
		 */
		todo = min(need_len, 256);
		dev_dbg(&fpc->dev, "loop, todo=%d, need_len=%d, ptr=%zd\n",
			todo, need_len, ptr - fpc->din);

		ret = receive_n_bytes(fpc, ptr, todo);
		if (ret < 0)
			return ret;

		ptr += todo;
		need_len -= todo;
	}

	dev_dbg(&fpc->dev, "loop done, ptr=%zd\n", ptr - fpc->din);

	return 0;
}

static int prepare_packet(struct fpc_data *fpc,
			  struct cros_ec_command *msg)
{
	struct ec_host_request *request;
	u8 *out;
	int i;
	u8 csum = 0;

	BUG_ON(msg->outsize + sizeof(*request) > fpc->dout_size);

	out = fpc->dout;
	request = (struct ec_host_request *)out;
	request->struct_version = EC_HOST_REQUEST_VERSION;
	request->checksum = 0;
	request->command = msg->command;
	request->command_version = msg->version;
	request->reserved = 0;
	request->data_len = msg->outsize;

	for (i = 0; i < sizeof(*request); i++)
		csum += out[i];

	/* Copy data and update checksum */
	memcpy(out + sizeof(*request), msg->data, msg->outsize);
	for (i = 0; i < msg->outsize; i++)
		csum += msg->data[i];

	request->checksum = -csum;

	return sizeof(*request) + msg->outsize;
}

/**
 * cros_ec_pkt_xfer_spi - Transfer a packet over SPI and receive the reply
 *
 * @fpc: FP MCU device
 * @ec_msg: Message to transfer
 */
static int cros_ec_pkt_xfer_spi(struct fpc_data *fpc,
				struct cros_ec_command *ec_msg)
{
	struct ec_host_request *request;
	struct ec_host_response *response;
	struct spi_transfer trans, trans_delay;
	struct spi_message msg;
	int i, len;
	u8 *ptr;
	u8 *rx_buf;
	u8 sum;
	int ret = 0, final_ret;

	len = prepare_packet(fpc, ec_msg);

	request = (struct ec_host_request *)fpc->dout;
	dev_dbg(&fpc->dev, "prepared, len=%d\n", len);

	/* If it's too soon to do another transaction, wait */
	if (fpc->last_transfer_ns) {
		unsigned long delay;	/* The delay completed so far */

		delay = ktime_get_ns() - fpc->last_transfer_ns;
		if (delay < EC_SPI_RECOVERY_TIME_NS)
			ndelay(EC_SPI_RECOVERY_TIME_NS - delay);
	}

	rx_buf = kzalloc(len, GFP_KERNEL);
	if (!rx_buf)
		return -ENOMEM;

	spi_bus_lock(fpc->spi->master);

	/*
	 * Leave a gap between CS assertion and clocking of data to allow the
	 * EC time to wakeup.
	 */
	spi_message_init(&msg);
	if (fpc->start_of_msg_delay) {
		memset(&trans_delay, 0, sizeof(trans_delay));
		trans_delay.delay_usecs = fpc->start_of_msg_delay;
		spi_message_add_tail(&trans_delay, &msg);
	}

	/* Transmit phase - send our message */
	memset(&trans, 0, sizeof(trans));
	trans.tx_buf = fpc->dout;
	trans.rx_buf = rx_buf;
	trans.len = len;
	trans.cs_change = 1;
	spi_message_add_tail(&trans, &msg);
	ret = spi_sync_locked(fpc->spi, &msg);

	/* Get the response */
	if (!ret) {
		/* Verify that EC can process command */
		for (i = 0; i < len; i++) {
			switch (rx_buf[i]) {
			case EC_SPI_PAST_END:
			case EC_SPI_RX_BAD_DATA:
			case EC_SPI_NOT_READY:
				ret = -EAGAIN;
				ec_msg->result = EC_RES_IN_PROGRESS;
			default:
				break;
			}
			if (ret)
				break;
		}
		if (!ret)
			ret = cros_ec_spi_receive_packet(fpc,
					ec_msg->insize + sizeof(*response));
	} else {
		dev_err(&fpc->dev, "spi transfer failed: %d\n", ret);
	}

	final_ret = terminate_request(fpc);

	spi_bus_unlock(fpc->spi->master);

	if (!ret)
		ret = final_ret;
	if (ret < 0)
		goto exit;

	ptr = fpc->din;

	/* check response error code */
	response = (struct ec_host_response *)ptr;
	ec_msg->result = response->result;
	if (ec_msg->result) {
		dev_dbg(&fpc->dev, "command 0x%02x returned %d\n",
			ec_msg->command, ec_msg->result);
		ret = ec_msg->result;
		goto exit;
	}

	len = response->data_len;
	sum = 0;
	if (len > ec_msg->insize) {
		dev_err(&fpc->dev, "packet too long (%d bytes, expected %d)",
			len, ec_msg->insize);
		ret = -EMSGSIZE;
		goto exit;
	}

	for (i = 0; i < sizeof(*response); i++)
		sum += ptr[i];

	/* copy response packet payload and compute checksum */
	memcpy(ec_msg->data, ptr + sizeof(*response), len);
	for (i = 0; i < len; i++)
		sum += ec_msg->data[i];

	if (sum) {
		dev_err(&fpc->dev,
			"bad packet checksum, calculated %x\n",
			sum);
		ret = -EBADMSG;
		goto exit;
	}

	ret = len;
exit:
	kfree(rx_buf);
	if (ec_msg->command == EC_CMD_REBOOT_EC)
		msleep(EC_REBOOT_DELAY_MS);

	return ret;
}

static int cros_ec_protocol_init(struct fpc_data *fpc)
{
	struct {
		struct cros_ec_command msg;
		struct ec_response_get_protocol_info info;
	} proto;
	u16 max_request;
	u16 max_response;
	u16 proto_version;
	int ret;

	fpc->start_of_msg_delay = 30;
	fpc->end_of_msg_delay = 500;
	max_request = sizeof(struct ec_params_hello);
	max_response = sizeof(struct ec_response_get_protocol_info);
	fpc->din_size = EC_MSG_PREAMBLE_COUNT +
			   sizeof(struct ec_host_response) +
			   sizeof(struct ec_response_get_protocol_info);
	fpc->dout_size = sizeof(struct ec_host_request);
	fpc->din = devm_kzalloc(&fpc->dev, fpc->din_size, GFP_KERNEL);
	if (!fpc->din)
		return -ENOMEM;

	fpc->dout = devm_kzalloc(&fpc->dev, fpc->dout_size, GFP_KERNEL);
	if (!fpc->dout)
		return -ENOMEM;

	memset(&proto, 0, sizeof(proto));
	proto.msg.command = EC_CMD_GET_PROTOCOL_INFO;
	proto.msg.insize = sizeof(struct ec_response_get_protocol_info);

	ret = cros_ec_pkt_xfer_spi(fpc, &proto.msg);
	if (ret < 0) {
		dev_err(&fpc->dev, "cannot use EC protocol V3: %d\n", ret);
		return ret;
	}
	if (proto.msg.result != EC_RES_SUCCESS) {
		dev_err(&fpc->dev, "incorrect EC protocol V3: %d\n",
			proto.msg.result);
		return -EINVAL;
	}
	max_request = proto.info.max_request_packet_size -
		sizeof(struct ec_host_request);
	max_response = proto.info.max_response_packet_size -
		sizeof(struct ec_host_response);
	proto_version = min(EC_HOST_REQUEST_VERSION,
				fls(proto.info.protocol_versions) - 1);
	dev_info(&fpc->dev, "FP MCU using proto v%u\n", proto_version);

	fpc->din_size = max_response + sizeof(struct ec_host_response) +
		EC_MAX_RESPONSE_OVERHEAD;
	fpc->dout_size = max_request + sizeof(struct ec_host_request) +
		EC_MAX_REQUEST_OVERHEAD;

	return 0;
}

#define EC_CMD_FP_PASSTHRU 0x0400
struct ec_params_fp_passthru {
	uint16_t wlen; /* Number of bytes to write */
	uint16_t rlen; /* Number of bytes to read */
	uint8_t data[0]; /* Data to send */
};

static int fpc1020_spi_writeread(struct fpc_data *fpc, u8 *buf, int len,
				 int write_len)
{
	int ret;
	struct cros_ec_command *msg;
	struct ec_params_fp_passthru *params;
	int read_len;

	/* Stupid HACK: write_len is just a hint when present, else guess... */
	if (write_len < 0)
		for (write_len = 0; write_len < len; write_len++)
			if (buf[write_len] == 0x00)
				break;
	read_len = len - write_len;

	msg = kzalloc(sizeof(*msg) + sizeof(*params), GFP_KERNEL);
	msg->version = 0;
	msg->command = EC_CMD_FP_PASSTHRU;
	msg->outsize = sizeof(*params) + write_len;
	msg->insize = read_len;
	params = (void *)&msg->data[0];
	params->wlen = write_len;
	params->rlen = read_len;
	memcpy(&params->data[0], buf, write_len);

	ret = cros_ec_pkt_xfer_spi(fpc, msg);
	dev_dbg(&fpc->dev, "%d:%d/FP [%d/%*phC]>>[%d/%*phC]\n",
		ret, msg->result, write_len, write_len, buf,
		read_len, read_len, &msg->data[0]);
	if (ret < 0 || msg->result) {
		kfree(msg);
		return -EIO;
	}

	memcpy(buf + write_len, &msg->data[0], read_len);
	kfree(msg);
	return 0;
}
#else /* CONFIG_FPC1020_PASSTHRU_HACK */
static int fpc1020_spi_writeread(struct fpc_data *fpc, u8 *buf, int len,
				 int write_len)
{
	struct spi_transfer transfer = {
		.rx_buf = buf,
		.tx_buf = buf,
		.len = len,
	};

	return spi_sync_transfer(fpc->spi, &transfer, 1);
}
#endif /* CONFIG_FPC1020_PASSTHRU_HACK */

static int fpc1020_read_status(struct fpc_data *fpc, u8 *status)
{
	int error;

	fpc->scratch_buf[0] = FPC_REG_STATUS;
	error = fpc1020_spi_writeread(fpc, fpc->scratch_buf, 3, 1);
	if (error) {
		dev_err(&fpc->spi->dev,
			"%s: SPI failed: %d\n", __func__, error);
		return error;
	}

	*status = fpc->scratch_buf[2];
	return 0;
}

static int fpc1020_clear_irq(struct fpc_data *fpc)
{
	int error;

	fpc->scratch_buf[0] = FPC_CMD_CLEAR_IRQ;
	error = fpc1020_spi_writeread(fpc, fpc->scratch_buf, 2, 1);
	if (error) {
		dev_err(&fpc->spi->dev, "%s: SPI failed: %d\n",
			__func__, error);
		return error;
	}

	return 0;
}

static int fpc1020_wait_for_idle(struct fpc_data *fpc)
{
	int error;
	int polls = 0;
	u8 status = 0;

	while (status != FPC_IDLE_MASK && polls < FPC_MAX_POLL) {
		error = fpc1020_clear_irq(fpc);
		if (error) {
			dev_err(&fpc->spi->dev, "%s: Clear irq failed: %d\n",
				__func__, error);
			return error;
		}

		error = fpc1020_read_status(fpc, &status);
		if (error) {
			dev_err(&fpc->spi->dev, "%s: Read status failed: %d\n",
				__func__, error);
			return error;
		}
		polls++;
	}

	if (status != FPC_IDLE_MASK) {
		dev_err(&fpc->spi->dev, "%s: Failed\n", __func__);
		return -1;
	}

	return 0;
}

static int fpc1020_reset(struct fpc_data *fpc)
{
	int error;

	fpc->scratch_buf[0] = FPC_CMD_RESET;
	error = fpc1020_spi_writeread(fpc, fpc->scratch_buf, 1, 1);
	if (error) {
		dev_err(&fpc->spi->dev,
			"%s: Reset cmd failed: %d\n", __func__, error);
		return error;
	}

	error = fpc1020_wait_for_idle(fpc);
	if (error) {
		dev_err(&fpc->spi->dev,
			"%s: Wait for idle failed: %d\n", __func__, error);
		return error;
	}

	return 0;
}

static int fpc1020_sensor_setup(struct fpc_data *fpc)
{
	int status;
	u8 *access_bytes;
	int i;

	if (!fpc->setup_data) {
		dev_err(&fpc->spi->dev, "%s: No setup data.\n", __func__);
		return -1;
	}

	if (fpc->setup_data->number_of_xfers == 0) {
		dev_err(&fpc->spi->dev, "%s: No transfers.\n", __func__);
		return -1;
	}

	access_bytes = kmalloc(FPC_MAX_REG_SIZE, GFP_KERNEL);
	if (!access_bytes)
		return -ENOMEM;

	for (i = 0; i < fpc->setup_data->number_of_xfers; i++) {
		if (fpc->setup_data->xfers[i].xfer_size > FPC_MAX_REG_SIZE) {
			status = -1;
			dev_err(&fpc->spi->dev,
				"%s: Invalid setup data size\n", __func__);
			break;
		}

		memcpy(access_bytes, fpc->setup_data->xfers[i].xfer_buf,
			fpc->setup_data->xfers[i].xfer_size);
		status = fpc1020_spi_writeread(fpc, access_bytes,
			fpc->setup_data->xfers[i].xfer_size, -1);
		if (status) {
			dev_err(&fpc->spi->dev, "%s: SPI transfer setup data failed: %d\n",
				__func__, status);
			break;
		}
	}

	kfree(access_bytes);
	return status;
}

static int fpc1020_sleep(struct fpc_data *fpc)
{
	int error;

	fpc->scratch_buf[0] = FPC_CMD_SLEEP;
	error = fpc1020_spi_writeread(fpc, fpc->scratch_buf, 1, 1);
	if (error) {
		dev_err(&fpc->spi->dev, "%s: SPI transfer failed: %d\n",
			__func__, error);
		return error;
	}

	return 0;
}

static int fpc1020_get_finger_present(struct fpc_data *fpc,
				      bool *finger_present)
{
	int error;

	*finger_present = false;

	fpc->scratch_buf[0] = FPC_REG_IRQ;

	error = fpc1020_spi_writeread(fpc, fpc->scratch_buf, 2, 1);
	if (error) {
		dev_err(&fpc->spi->dev,
			"Failed to read finger status: %d\n", error);
		return error;
	}

	if (fpc->scratch_buf[1] & FPC_FINGER_PRESENT)
		*finger_present = true;

	return 0;
}

static int fpc1020_power_on(struct fpc_data *fpc)
{
	int error;

	if (fpc->reset_gpio)
		gpiod_set_value_cansleep(fpc->reset_gpio, 1);

	error = regulator_bulk_enable(ARRAY_SIZE(fpc->supplies), fpc->supplies);
	if (error) {
		dev_err(&fpc->spi->dev,
			"failed to enable regulators: %d\n", error);
		return error;
	}

	if (fpc->reset_gpio) {
		usleep_range(100, 200);
		gpiod_set_value_cansleep(fpc->reset_gpio, 0);
	}

	usleep_range(10000, 20000);

	return 0;
}

static unsigned int fpc1020_poll(struct file *filp, poll_table *wait)
{
	struct fpc_data *fpc = filp->private_data;
	bool finger_present = false;
	unsigned int retval = POLLOUT;

	poll_wait(filp, &fpc->wait, wait);

	mutex_lock(&fpc->mutex);
	if (fpc->dead) {
		retval = POLLHUP;
		goto out;
	}

	if (fpc1020_get_finger_present(fpc, &finger_present)) {
		retval = POLLERR;
		goto out;
	}

	if (finger_present)
		retval = POLLIN | POLLRDNORM;

out:
	mutex_unlock(&fpc->mutex);
	return retval;
}

static int fpc1020_open(struct inode *inode, struct file *file)
{
	struct fpc_data *fpc = container_of(inode->i_cdev,
					    struct fpc_data, cdev);
	int retval;

	mutex_lock(&fpc->mutex);

	if (fpc->opened) {
		retval = -EBUSY;
		goto out;
	}

	fpc->opened = true;
	get_device(&fpc->dev);

	file->private_data = fpc;

	retval = 0;

out:
	mutex_unlock(&fpc->mutex);
	return retval;
}

static int fpc1020_release(struct inode *inode, struct file *file)
{
	struct fpc_data *fpc = file->private_data;

	mutex_lock(&fpc->mutex);
	fpc->opened = false;
	fpc->data_available = false;
	kfree(fpc->xfer_buf);
	fpc->xfer_buf = NULL;
	fpc->xfer_size = 0;
	mutex_unlock(&fpc->mutex);

	put_device(&fpc->dev);
	return 0;
}

static ssize_t fpc1020_read(struct file *filp, char *buf, size_t count,
			    loff_t *offp)
{
	struct fpc_data *fpc = filp->private_data;
	int error = 0;

	mutex_lock(&fpc->mutex);

	if (!fpc->data_available) {
		dev_dbg(&fpc->spi->dev, "No data available to read\n");
		error = -EIO;
		goto out;
	}

	if (count > fpc->xfer_size) {
		dev_dbg(&fpc->spi->dev,
			"Invalid read size, count %zu, have %zu\n",
			count, fpc->xfer_size);
		error = -EINVAL;
		goto out;
	}

	if (copy_to_user(buf, fpc->xfer_buf, count))
		error = -EFAULT;

	kfree(fpc->xfer_buf);
	fpc->xfer_buf = NULL;
	fpc->data_available = false;

out:
	mutex_unlock(&fpc->mutex);
	return error ?: count;
}

static ssize_t fpc1020_write(struct file *filp, const char *buf, size_t count,
			     loff_t *offp)
{
	struct fpc_data *fpc = filp->private_data;
	int error = 0;

	mutex_lock(&fpc->mutex);

	if (fpc->data_available) {
		dev_dbg(&fpc->spi->dev,
			"Cannot write, there is data available to read.\n");
		error = -EBUSY;
		goto out;
	}

	fpc->xfer_size = count;
	fpc->xfer_buf = memdup_user(buf, count);
	if (!fpc->xfer_buf) {
		error = -ENOMEM;
		goto out;
	}

	error = fpc1020_spi_writeread(fpc, fpc->xfer_buf, fpc->xfer_size, -1);
	if (error) {
		kfree(fpc->xfer_buf);
		fpc->xfer_buf = NULL;
		goto out;
	}

	fpc->data_available = true;

out:
	mutex_unlock(&fpc->mutex);
	return error ?: count;
}

static int fpc1020_mmap_fault(struct vm_area_struct *vma, struct vm_fault *vmf)
{
	struct page *page;
	struct fpc_data *fpc = vma->vm_private_data;
	int status = 0;

	mutex_lock(&fpc->mutex);

	if (!fpc->setup_data) {
		dev_err(&fpc->spi->dev, "%s: no data\n", __func__);
		status = -ENOMEM;
		goto out;
	}

	page = virt_to_page(fpc->setup_data);
	get_page(page);
	vmf->page = page;

out:
	mutex_unlock(&fpc->mutex);
	return status;
}

struct vm_operations_struct mmap_vm_ops = {
	.fault = fpc1020_mmap_fault,
};

static int fpc1020_mmap(struct file *filp, struct vm_area_struct *vma)
{
	struct fpc_data *fpc = filp->private_data;

	vma->vm_ops = &mmap_vm_ops;
	vma->vm_flags |= VM_RESERVED;
	vma->vm_private_data = fpc;
	return 0;
}

static const struct file_operations fpc_fops = {
	.owner		= THIS_MODULE,
	.mmap		= fpc1020_mmap,
	.poll		= fpc1020_poll,
	.open		= fpc1020_open,
	.release	= fpc1020_release,
	.read		= fpc1020_read,
	.write		= fpc1020_write,
	.llseek		= no_llseek,
};

static ssize_t hwid_show(struct device *dev,
			 struct device_attribute *attr, char *buf)
{
	struct spi_device *spi = to_spi_device(dev);
	struct fpc_data *fpc = spi_get_drvdata(spi);

	return snprintf(buf, PAGE_SIZE, "%04X\n", fpc->hwid);
}

static DEVICE_ATTR_RO(hwid);

static const struct attribute_group fpc1020_group = {
	.attrs = (struct attribute *[]) {
		&dev_attr_hwid.attr,
		NULL
	},
};

static void fpc1020_free(struct device *dev)
{
	struct fpc_data *fpc = container_of(dev, struct fpc_data, dev);

	free_page((unsigned long)fpc->setup_data);
	kfree(fpc->xfer_buf);
	kfree(fpc);
}

static int fpc1020_get_hwid(struct fpc_data *fpc)
{
	int error;

	fpc->scratch_buf[0] = FPC_REG_HWID;
	fpc->scratch_buf[1] = 0;
	fpc->scratch_buf[2] = 0;

	error = fpc1020_spi_writeread(fpc, fpc->scratch_buf, 3, 1);
	if (error) {
		dev_err(&fpc->spi->dev, "%s: SPI transfer failed: %d\n",
			__func__, error);
		return error;
	}

	fpc->hwid = get_unaligned_be16(&fpc->scratch_buf[1]);
	if (fpc->hwid == 0 || fpc->hwid == 0xffff) {
		dev_err(&fpc->spi->dev, "invalid HWID: %#04x\n", fpc->hwid);
		return -EIO;
	}

	return 0;
}

static int fpc1020_spi_probe(struct spi_device *spi)
{
	struct fpc_data *fpc;
	int minor;
	int error = -1;

	minor = ida_simple_get(&fpc_minor_ida, 0, 0, GFP_KERNEL);
	if (minor < 0) {
		error = minor;
		dev_err(&spi->dev,
			"failed to get a new minor number: %d\n", error);
		return error;
	}

	fpc = kzalloc(sizeof(*fpc), GFP_KERNEL);
	if (!fpc)
		goto err_free_minor;

	fpc->setup_data = (struct fpc_setup_data *)get_zeroed_page(GFP_KERNEL);

	dev_set_name(&fpc->dev, "fpc_sensor%d", minor);
	fpc->dev.devt = MKDEV(fpc_major, minor);
	fpc->dev.class = fpc_class;
	fpc->dev.parent = &spi->dev;
	fpc->dev.release = fpc1020_free;
	device_initialize(&fpc->dev);

	fpc->spi = spi;
	mutex_init(&fpc->mutex);
	init_waitqueue_head(&fpc->wait);
	fpc->opened = false;

	fpc->supplies[0].supply = "vdd";
	fpc->supplies[1].supply = "vddio";

	error = regulator_bulk_get(&spi->dev,
		ARRAY_SIZE(fpc->supplies), fpc->supplies);
	if (error) {
		dev_err(&spi->dev, "couldn't get regulators: %d\n", error);
		goto err_free_fpc;
	}

	fpc->reset_gpio = gpiod_get_optional(&spi->dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(fpc->reset_gpio)) {
		error = PTR_ERR(fpc->reset_gpio);
		dev_err(&spi->dev, "failed to acquire reset gpio: %d\n", error);
		goto err_free_regulators;
	}

	error = fpc1020_power_on(fpc);
	if (error) {
		dev_err(&spi->dev, "failed to power on chip: %d\n", error);
		goto err_free_gpio;
	}

	spi->mode = SPI_MODE_0;
	spi->bits_per_word = 8;
	spi->max_speed_hz = 4000000;
	error = spi_setup(spi);
	if (error) {
		dev_err(&spi->dev, "failed to set up SPI device: %d\n", error);
		goto err_power_off;
	}

#ifdef CONFIG_FPC1020_PASSTHRU_HACK
	error = cros_ec_protocol_init(fpc);
	if (error)
		goto err_power_off;
#endif

	error = fpc1020_get_hwid(fpc);
	if (error)
		goto err_power_off;

	cdev_init(&fpc->cdev, &fpc_fops);
	fpc->cdev.kobj.parent = &fpc->dev.kobj;
	error = cdev_add(&fpc->cdev, fpc->dev.devt, 1);
	if (error)
		goto err_power_off;

	error = device_add(&fpc->dev);
	if (error)
		goto err_remove_cdev;

	error = request_irq(spi->irq, fpc1020_irq_handler,
			    IRQF_TRIGGER_FALLING /* FIXME: follow DTS */,
			    "fpc1020", fpc);
	if (error) {
		dev_err(&spi->dev, "failed to request irq %d: %d",
			spi->irq, error);
		goto err_device_del;
	}

	fpc->data_available = false;

	spi_set_drvdata(spi, fpc);

	error = fpc1020_sleep(fpc);
	if (error) {
		dev_err(&spi->dev,
			"failed to put device to sleep: %d\n", error);
		goto err_device_del;
	}

	error = sysfs_create_group(&spi->dev.kobj, &fpc1020_group);
	if (error) {
		dev_err(&spi->dev,
			"failed to create sysfs attributes: %d\n", error);
		goto err_device_del;
	}

	device_init_wakeup(&spi->dev,
		device_property_read_bool(&spi->dev, "wakeup-source"));

	return 0;

err_device_del:
	fpc->dead = true;
	wake_up(&fpc->wait);
	device_del(&fpc->dev);
err_remove_cdev:
	cdev_del(&fpc->cdev);
err_power_off:
	regulator_bulk_disable(ARRAY_SIZE(fpc->supplies), fpc->supplies);
err_free_gpio:
	if (fpc->reset_gpio)
		gpiod_put(fpc->reset_gpio);
err_free_regulators:
	regulator_bulk_free(ARRAY_SIZE(fpc->supplies), fpc->supplies);
err_free_fpc:
	put_device(&fpc->dev);
err_free_minor:
	ida_simple_remove(&fpc_minor_ida, minor);
	return error;
}

static int fpc1020_spi_remove(struct spi_device *spi)
{
	struct fpc_data *fpc = spi_get_drvdata(spi);
	int minor = MINOR(fpc->dev.devt);

	sysfs_remove_group(&spi->dev.kobj, &fpc1020_group);

	/* Let userspace waiters know that device is being removed */
	fpc->dead = true;
	wake_up(&fpc->wait);

	device_del(&fpc->dev);
	cdev_del(&fpc->cdev);
	regulator_bulk_disable(ARRAY_SIZE(fpc->supplies), fpc->supplies);
	regulator_bulk_free(ARRAY_SIZE(fpc->supplies), fpc->supplies);
	if (fpc->reset_gpio)
		gpiod_put(fpc->reset_gpio);
	put_device(&fpc->dev);
	ida_simple_remove(&fpc_minor_ida, minor);
	return 0;
}

static int __maybe_unused fpc1020_suspend(struct device *dev)
{
	struct spi_device *spi = to_spi_device(dev);
	struct fpc_data *fpc = spi_get_drvdata(spi);

	if (device_may_wakeup(dev)) {
		if (enable_irq_wake(spi->irq))
			dev_err(&spi->dev, "enable_irq_wake failed\n");

		if (fpc1020_reset(fpc))
			dev_err(&fpc->spi->dev,
				"%s: sensor reset failed\n", __func__);

		if (fpc1020_sensor_setup(fpc))
			dev_err(&fpc->spi->dev,
				"%s: sensor setup failed\n", __func__);
	}

	if (fpc1020_sleep(fpc))
		dev_warn(&spi->dev,
			 "failed to put device to sleep when suspending\n");

	return 0;
}

static int __maybe_unused fpc1020_resume(struct device *dev)
{
	struct spi_device *spi = to_spi_device(dev);

	if (device_may_wakeup(dev))
		disable_irq_wake(spi->irq);

	return 0;
}

static SIMPLE_DEV_PM_OPS(fpc1020_pm_ops, fpc1020_suspend, fpc1020_resume);

#ifdef CONFIG_OF
static const struct of_device_id fpc_of_match[] = {
	{ .compatible = "fpc,fpc1020" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, fpc_of_match);
#endif

static struct spi_driver fpc1020_spi_driver = {
	.driver = {
		.name = "fpc1020",
		.pm = &fpc1020_pm_ops,
		.of_match_table = of_match_ptr(fpc_of_match),
	},
	.probe =	fpc1020_spi_probe,
	.remove =	fpc1020_spi_remove,
};

static int __init fpc1020_init(void)
{
	int error;

	fpc_class = class_create(THIS_MODULE, "fpc_sensor");
	if (IS_ERR(fpc_class)) {
		error = PTR_ERR(fpc_class);
		pr_err("failed to create fpc_sensor class: %d\n", error);
		return error;
	}

	fpc_major = register_chrdev(0, fpc_char_device_name, &fpc_fops);
	if (fpc_major < 0) {
		error = fpc_major;
		pr_err("failed to register char device: %d\n", error);
		goto err_destroy_class;
	}

	error = spi_register_driver(&fpc1020_spi_driver);
	if (error) {
		pr_err("failed to register FPC SPI driver: %d\n", error);
		goto err_unregister_chrdev;
	}

	return 0;

err_unregister_chrdev:
	unregister_chrdev(fpc_major, fpc_char_device_name);
err_destroy_class:
	class_destroy(fpc_class);
	return error;
}
module_init(fpc1020_init);

static void __exit fpc1020_exit(void)
{
	spi_unregister_driver(&fpc1020_spi_driver);
	unregister_chrdev(fpc_major, fpc_char_device_name);
	class_destroy(fpc_class);
}
module_exit(fpc1020_exit);

MODULE_AUTHOR("Fingerprint Cards AB <tech@fingerprints.com>");
MODULE_DESCRIPTION("FPC1020 touch sensor driver.");
MODULE_LICENSE("GPL v2");
MODULE_ALIAS("spi:fpc1020");
