/*
* EV620 I2C-HID Driver
*
* This file is part of the EV620 driver for Linux. This driver manages
* the interaction between the EV620 device and the Linux kernel using
* the I2C-HID protocol.
*
* Author: Eddie.lee
* Company: Egis Vision Inc.
* Email: Eddie.lee@egisvision.com
*
* Description:
*   This driver allows for the communication between the EV620 device
*   and the Linux kernel through the I2C-HID interface. It handles
*   basic device initialization, firmware and weight loading.
*
*/

#include <linux/module.h>
#include <linux/init.h>
#include <linux/version.h>
#include <linux/kernel.h>
#include <linux/i2c.h>
#include <linux/slab.h>
#include <linux/kthread.h>
#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/hid.h>
#include <linux/random.h>
#include "i2c-hid.h"

#include "ev620.h"

#define EV620_DRIVER_VERSION 	"1.0.0.0"
#define EV620_DRIVER_AUTHOR 	"Eddie.lee <eddie.lee@egisvision.com>"
#define EV620_DRIVER_DESC   	"EV620 I2C firmware/weight download"

int ev620_send_command(struct i2c_client *client, u8 vendor_cmd, u32 addr, u8* tx_data, u8 tx_len, u8* rx_data, u8 rx_len, u8 page_len);
int ev620_fw_ready = 0;

struct ev620_hid_data {
	struct i2c_client *client;
	struct i2chid_ops ops;
	struct task_struct *thread;
	int running;
};

static struct ev620_hid_data *hid_data;

int ev620_send_command(struct i2c_client *client, u8 vendor_cmd, u32 addr, u8* tx_data, u8 tx_len, u8* rx_data, u8 rx_len, u8 report_len) 
{
	#define EV620_MAX_TX_LEN 255
	#define EV620_MAX_RX_LEN 64
	struct i2c_msg msgs[2];
	int ret;
	
	char rx_buf[EV620_MAX_RX_LEN] = { 0 };
	u8 packetid;
	
	get_random_bytes(&packetid, sizeof(packetid));  // Generate a random byte

	char tx_buf[EV620_MAX_TX_LEN] = { 0x00, 0x03, 0x3E, 0x03, 0x00, 0x0E, 0x10, 0x00, 0x0E
	, vendor_cmd, tx_len, packetid,
	(u8)(addr & 0xFF), (u8)((addr >> 8) & 0xFF), (u8)((addr >> 16) & 0xFF), (u8)((addr >> 24) & 0xFF)};

	msgs[0].addr = client->addr;
	msgs[0].flags = 0;  // Write operation (sending the command)
	if (tx_data)
		msgs[0].len = 16 + tx_len;
	else
		msgs[0].len = 16;

	if (vendor_cmd == VCMD_MODE_DATA) { //burst write data
		msgs[0].buf = tx_data;
		msgs[0].len = tx_len; //header not included
	}
	else {
		if (tx_data) {
			memcpy(tx_buf + 16, tx_data, tx_len);
		}
		msgs[0].buf = tx_buf;
	}
	
	ret = i2c_transfer(client->adapter, msgs, 1);
	if (ret < 0) {
		return EV_STS_DEVICE_IO_CONTROL;
	}
	msleep(2);
	if (vendor_cmd == VCMD_MODE_DATA || vendor_cmd == VCMD_DEV_FW_TRANSFER_START || vendor_cmd == VCMD_HID_BRI_RESET) {
		
		return EV_STS_OK; //in this case, no need check response
	}


	//read response data
	msgs[1].addr = client->addr;
	msgs[1].flags = I2C_M_RD;  // Read operation
	msgs[1].len = report_len;
	msgs[1].buf = rx_buf;

	ret = i2c_transfer(client->adapter, msgs+1, 1);
	if (ret < 0) {
		return EV_STS_DEVICE_IO_CONTROL;
	}

	if (tx_data == NULL && rx_data == NULL)//command only
		return EV_STS_OK; //in this case, no need check response

	if (rx_buf[5] != packetid) {
		return EV_STS_INVALID_PACKET_ID;
	}

	if (rx_len > 0 && rx_data) {
		memcpy(rx_data, rx_buf + 6, rx_len);
	}

	return EV_STS_OK;
}

/******************************************************************************/
/* EV620 I2C write                                                            */
/******************************************************************************/
static int ev620_i2c_write(struct i2c_client *client, u32 addr, u8 *data, u8 len, u8* rx_buf)
{
	return ev620_send_command(client, VCMD_DEV_DATAWR, addr, data, len, rx_buf, 0, 64);
}

/******************************************************************************/
/* EV620 I2C read                                                             */
/******************************************************************************/
static int ev620_i2c_read(struct i2c_client *client, u32 addr, u16 len, u8 *data)
{
	return ev620_send_command(client, VCMD_DEV_DATARD, addr, NULL, len, data, len, 64);
}

static int ev620_ic_version(struct i2c_client *client, u16 *ic_ver)
{
	return ev620_i2c_read(client, 0x2003c, 2, (u8*)ic_ver);
}

static int ev620_RAM_version(struct i2c_client *client, u32 *ram_ver)
{
	*ram_ver = 0;
	return ev620_i2c_read(client, 0x14003, 3, (u8*)ram_ver);
}

static int ev620_i2c_read_write(struct i2c_client *client, u8* tx, u8 tx_len, u32 address, u8 rx_len, u8* rx)
{
	int sts;

	if (tx) {
		sts = ev620_i2c_write(client, address, tx, tx_len, NULL);
		if (sts != EV_STS_OK) {
			return EV_STS_WRITE_REGISTER_FAIL;
		}
	}

	sts = ev620_i2c_read(client, address, rx_len, rx);

	return sts;
}

static int ev620_check_clock(struct i2c_client *client, u32 addr, u8 data)
{
	u8 check;
	int sts;

	if (EV_STS_OK != (sts=ev620_i2c_read_write(client, &data, 1, addr, 1, &check)))
		return sts;

	if (check != data)
		return EV_STS_I2C_CLK0_NOMATCH;

	return EV_STS_OK;
}

static int ev620_read_sensor_type(struct i2c_client *client, u32 *sensor_type)
{
	uint8_t rx;

	if (sensor_type == NULL)
		return EV_STS_INVALID_PARAMETER;

	*sensor_type = EV_SENSOR_UNKNOWN;
	int sts = ev620_send_command(client, VCMD_DEV_I2CRD, 0xf0, NULL, 1, &rx, 1,64);
	if (sts == EV_STS_OK) {
		*sensor_type = rx == 0xba ? EV_SENSOR_GC6133 : EV_SENSOR_EV706;
	}

	return sts;
}

static const char *ev620_sensor_name(u32 sensor_type)
{
	switch (sensor_type) {
	case EV_SENSOR_GC6133:
		return "GC6133";
	case EV_SENSOR_EV706:
		return "EV706";
	default:
		return "UNKNOWN";
	}
}

static int ev620_sensor_reset(struct i2c_client *client)
{
	return ev620_send_command(client, VCMD_HID_BRI_RESET, 0x00, NULL, 0, NULL, 0, 64);
}

static int ev620_flashless_start(struct i2c_client *client)
{
	return ev620_send_command(client, VCMD_DEV_FW_TRANSFER_START, 0x00, NULL, 0, NULL, 0, 64);
}

static u16 ev620_crc16_calculate(const u8* data, u32 length)
{
	const u16 polynomial = 0x8005;
	u16 xor_in = 0;
	u16 xor_out = 0;
	u16 reg = xor_in;

	for (u32 i = 0; i < length; i++) {
		for (u8 j = 0; j < 8; ++j) {
			u16  topbit = (u16)(reg & 0x8000);
			if ((data[i] & (0x80 >> j)) > 0) {
				topbit ^= 0x8000;
			}
			reg <<= 1;
			if (topbit > 0) {
				reg ^= polynomial;
			}
		}
		reg &= 0xFFFF;
	}

	return (u16)(reg ^ xor_out);
}

static int ev620_burst_write(struct i2c_client *client,u8* data, u32 length,int interval)
{
	const u16 page_size = 8 * 1024;
	u32 data_remained = length,page_count = 0;
	struct i2c_msg msgs = {.addr = client->addr, .flags = 0};

	while (data_remained > 0) {
		msgs.len = data_remained >= page_size? page_size: data_remained;
		msgs.buf = data;

		int sts = i2c_transfer(client->adapter, &msgs, 1);
		if (sts < 0) {
			return EV_STS_WRITE_DATA_FAIL;
		}

		data_remained -= msgs.len;
		data += msgs.len;

		if (++page_count == 6) { //wait for calculate CRC every 48K
			msleep(interval);
			page_count = 0;
		}
	}

	msleep(1);

	return EV_STS_OK;
}

static int ev620_get_crc(struct i2c_client *client, u8* crc_buf)
{
	return ev620_send_command(client, VCMD_DEV_GET_CRC, 0x00, NULL, 0, crc_buf, 16, 64);
}

static int ev620_firmware_init(struct i2c_client *client)
{
	return ev620_send_command(client, VCMD_DEV_CALL_FW_INIT, 0x00, NULL, 0, NULL, 0, 64);
}

static int ev620_power_on(struct i2c_client *client, u32 addr)
{
	u8 data = 0x02;
	int sts = EV_POWER_ON_FAIL;

	for (int itry = 0; itry < 10; itry++) {
		msleep(100);
		//ALS_FEATURE_POWER_STATE, 2 = enable
		sts = ev620_send_command(client, VCMD_DEV_DATAWR, addr, &data, 1, NULL, 0, 64);
		if (sts == EV_STS_OK)
			break;
	}

	return sts;
}

static int ev620_als_power_on(struct i2c_client *client)
{
	return ev620_power_on(client, 0x14353);
}

static int ev620_acs_power_on(struct i2c_client *client)
{
	return ev620_power_on(client, 0x14314);
}

static int ev620_flashless(struct i2c_client *client)
{
	int sts;
	u16 ic_ver, firmware_crc, weight_crc;
	u32 ram_ver, sensor_type;
	u8 crc_buf[16];
	const struct firmware *flashless_raw_data = NULL;

	if (EV_STS_OK != (sts= ev620_ic_version(client, &ic_ver)))
		goto clean_up;

	if (ic_ver != 0x0620) { //check ic version
		sts = EV_STS_IC_VERSION_NOMATCH;
		goto clean_up;
	}
	
	if (EV_STS_OK != (sts = ev620_RAM_version(client, &ram_ver)))
		goto clean_up;

	if (ram_ver!= 0x00) {
		sts = EV_STS_IN_MODULE_CODE;
		ev620_fw_ready = 1;
		goto clean_up;
	}

	if (EV_STS_OK != (sts = ev620_check_clock(client, 0x20000,0x09))) //clk0
		goto clean_up;
	if (EV_STS_OK != (sts = ev620_check_clock(client, 0x20002,0x80))) //clk1
		goto clean_up;
	if (EV_STS_OK != (sts = ev620_check_clock(client, 0x20200,0x31))) //clk2
		goto clean_up;
	if (EV_STS_OK != (sts = ev620_check_clock(client, 0x20204,0x80))) //clk3
		goto clean_up;
	
	if (EV_STS_OK != (sts = ev620_read_sensor_type(client, &sensor_type)))
		goto clean_up;

	if (EV_STS_OK != (sts = ev620_sensor_reset(client))) {
		goto clean_up;
	}

	msleep(1100); //wait for sensor reset

	char data_file[48];
	sprintf(data_file, "flashless_128k_%s_v1.5.1.0500_MPS1.9.bin",ev620_sensor_name(sensor_type));
	sts = request_firmware(&flashless_raw_data, data_file, &client->dev);
	if (EV_STS_OK != (sts = ev620_flashless_start(client))) {
		goto clean_up;
	}

	firmware_crc = ev620_crc16_calculate((u8*)flashless_raw_data->data + 0x1000, 0x3800);
	sts = ev620_burst_write(client, (u8*)flashless_raw_data->data + 0x1000, 0x3800, 1);
	if (sts != EV_STS_OK) {
		goto clean_up;
	}

	weight_crc = ev620_crc16_calculate((u8*)flashless_raw_data->data + 0xA000, 0x15ff4);
	sts = ev620_burst_write(client, (u8*)flashless_raw_data->data + 0xA000, 0x15ff4, 1);
	if (sts != EV_STS_OK) {
		goto clean_up;
	}
	
	if (EV_STS_OK != (sts = ev620_get_crc(client, crc_buf))) {
		goto clean_up;
	}

	if (*((u16*)crc_buf) != firmware_crc) {
		sts = EV_STS_FW_CRC_NOMATCH;
		goto clean_up;
	}

	if (*((u16*)(crc_buf + 2)) != weight_crc) {
		sts = EV_STS_WGT_CRC_NOMATCH;
		goto clean_up;
	}

	if (EV_STS_OK != (sts = ev620_firmware_init(client))) {
		goto clean_up;
	}

	if (EV_STS_OK != (sts = ev620_als_power_on(client))) {
		goto clean_up;
	}

	if (EV_STS_OK != (sts = ev620_acs_power_on(client))) {
		goto clean_up;
	}

	pr_info("EV620 Flashless success, version=%s, Sensor Type=%d", EV620_DRIVER_VERSION, sensor_type);

clean_up:
	if (flashless_raw_data) {
		release_firmware(flashless_raw_data);
		flashless_raw_data = NULL;
	}

	if (sts == EV_STS_IN_MODULE_CODE) {
		pr_info("ev620 module mode enabled");
	}
	else if (sts != EV_STS_OK) {
		pr_err("Sensor Error, sts=%d", sts);
	}

	return sts;
}

#if 0
static int ev620_thread_func(void *data)
{
	struct ev620_hid_data *dev_data = (struct ev620_hid_data *)data;
	int interval = 0; //to enter while-loop immediately
	int sts = 0;

	while (!kthread_should_stop()) {
		msleep(interval);

		sts = ev620_flashless(dev_data->client);
		if (sts < EV_STS_OK) { //fail retry
			interval = 10000;
			ev620_fw_ready = 0;
			continue;
		} else {
			ev620_fw_ready = 1;	
			interval = 120000; //keep thread for recovery sensor
		}
	}

	return 0;
}
#endif
static int ev620_i2c_hid_power_up(struct i2chid_ops *ops)
{
	return 0;
}

static void ev620_i2c_hid_power_down(struct i2chid_ops *ops)
{
	return;
}

#ifdef CONFIG_ACPI
static const struct acpi_device_id ev620_acpi_match[] = {
	{ "EGIS0620", 0 },
	{ }
};
MODULE_DEVICE_TABLE(acpi, ev620_acpi_match);
#endif

#ifdef CONFIG_OF
static const struct of_device_id ev620_of_match[] = {
	{ .compatible = "egisVision,ev620" },
	{ .compatible = "hid-over-i2c" },
	{},
};
MODULE_DEVICE_TABLE(of, ev620_of_match);
#endif

static const struct i2c_device_id ev620_idtable[] = {
	{ "ev620", 0 },
	{ },
};
MODULE_DEVICE_TABLE(i2c, ev620_idtable);

static const struct i2c_board_info ev620_i2c_board_info = {
	I2C_BOARD_INFO("ev620", 0x48)
};

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6,2,0)
static int ev620_probe(struct i2c_client *client)
#else
static int ev620_probe(struct i2c_client *client, const struct i2c_device_id *id)
#endif
{
	int ret = 0;
	int hid_probe_retry = 0;
	int flashless_retry = 0;

	hid_data = devm_kzalloc(&client->dev, sizeof(*hid_data), GFP_KERNEL);
	if (!hid_data) {
		return -ENOMEM;
	}

	hid_data->ops.power_up = ev620_i2c_hid_power_up;
	hid_data->ops.power_down = ev620_i2c_hid_power_down;
	hid_data->client = client;
	hid_data->running = 1;
	i2c_set_clientdata(client, hid_data);

retry:
        ret = ev620_flashless(client);
	/*** flashless success and ev620 already in module code ***/
        if (ret == EV_STS_OK || ret == EV_STS_IN_MODULE_CODE) {
		msleep(10);
		ret = i2c_hid_core_probe(client, &hid_data->ops, 0x0001, 0);
		if (ret < 0) {
			msleep(10);
			hid_probe_retry++;
			if (hid_probe_retry > 3)
				goto exit;
			else {
				goto retry;
			}
		}
		else {
#if 0
			/*** next release to add ***/
			/*** Create and start the thread ***/
			hid_data->thread = kthread_run(ev620_thread_func, hid_data, "ev620_i2c_thread");
			if (IS_ERR(hid_data->thread)) {
				ret = PTR_ERR(hid_data->thread);
				devm_kfree(&client->dev, hid_data);
				goto exit;
			}
#endif
		}
        }
        else {
                /*** flashless retry ***/
		flashless_retry++;
		printk("flashless retry: %d\n", flashless_retry);
		if (flashless_retry > 3) {
			goto exit;
		}
		else {
			ret = ev620_sensor_reset(client);
			msleep(1100);
			goto retry;
		}
        }

	pr_info("egisvision flashless driver version: %s\n", EV620_DRIVER_VERSION);

exit:
	return ret;
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6,2,0)
static void ev620_remove(struct i2c_client *client)
#else
static int ev620_remove(struct i2c_client *client)
#endif
{
	/*** next release to add ***/
#if 0
	if (hid_data->running) {
		kthread_stop(hid_data->thread);
		hid_data->running = 0;
	}
#endif
	devm_kfree(&client->dev, hid_data);

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6,1,0)
#else
	return 0;
#endif
}

static struct i2c_driver ev620_driver = {
	.driver = {
		.name = "ev620",
		.owner = THIS_MODULE,
		.acpi_match_table = ACPI_PTR(ev620_acpi_match),
		.of_match_table = of_match_ptr(ev620_of_match),
	},
	.probe = ev620_probe,
	.remove = ev620_remove,
	.id_table = ev620_idtable,
	};

module_i2c_driver(ev620_driver);

MODULE_VERSION(EV620_DRIVER_VERSION);
MODULE_LICENSE("GPL");
MODULE_AUTHOR(EV620_DRIVER_AUTHOR);
MODULE_DESCRIPTION(EV620_DRIVER_DESC);
