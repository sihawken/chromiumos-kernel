// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018, The Linux Foundation. All rights reserved.
 * Copyright (c) 2019-2020. Linaro Limited.
 */

#include <linux/firmware.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of_graph.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/wait.h>
#include <linux/workqueue.h>
#include <drm/drm_modes.h>
#include <sound/hdmi-codec.h>

#include <drm/drm_atomic_helper.h>
#include <drm/drm_bridge.h>
#include <drm/drm_edid.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_print.h>
#include <drm/drm_probe_helper.h>


#define EDID_BLOCK_SIZE	128
#define EDID_SEG_SIZE 256

#define EDID_NUM_BLOCKS	2
#define PACKET_SIZE	32
#define PACKETS_PER_BLOCK	(EDID_BLOCK_SIZE / PACKET_SIZE)

#define FW_SIZE (64 * 1024)
#define LT_PAGE_SIZE 256
#define FW_FILE "LT9611EX.bin"
#define NOT_UPGRADE 0
#define UPGRADE 1

const struct firmware *fw;

u8 Fw_Crc;

struct lt9611ex {
	struct device *dev;
	struct drm_bridge bridge;
	struct drm_connector connector;

	enum drm_connector_status connector_status;

	struct regmap *regmap;
	/* Protects all accesses to registers by stopping the on-chip MCU */
	struct mutex ocm_lock;

	struct work_struct work;

	struct device_node *dsi0_node;
	struct device_node *dsi2_node;
	struct mipi_dsi_device *dsi0;
	struct mipi_dsi_device *dsi2;
	struct platform_device *audio_pdev;

	struct gpio_desc *reset_gpio;
	struct gpio_desc *enable_gpio;

	struct regulator_bulk_data supplies[2];

	struct i2c_client *client;

	bool hdmi_connected;
	u64 fw_version;

	hdmi_codec_plugged_cb plugged_cb;
	struct device *codec_dev;

	u8 *edid_buf;
	int edid_len;
	bool edid_valid;
};

// static struct task_struct *kthread_obj;


static const struct regmap_range chip_ranges[] = {
	{ .range_min = 0, .range_max = 0xffff },
};

static const struct regmap_access_table chip_table = {
	.yes_ranges = chip_ranges,
	.n_yes_ranges = ARRAY_SIZE(chip_ranges),
};

static const struct regmap_config lt9611ex_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,
	.volatile_table = &chip_table,
	.cache_type = REGCACHE_NONE,
};

struct lt9611ex_mode {
	u16 hdisplay;
	u16 vdisplay;
	u8 vrefresh;
};

typedef struct
{
	u8 Width;
	u32 Poly;
	u32 CrcInit;
	u32 XorOut;
	bool RefIn;
	bool RefOut;
}CrcInfoTypeS;

static void lt9611ex_audio_update_connector_status(struct lt9611ex *lt9611ex);

static __maybe_unused unsigned int BitsReverse(u32 inVal, u8 bits)
{
	u32 outVal = 0;
	u8 i;

	for (i = 0; i < bits; i++)
	{
		if (inVal & (1 << i)) outVal |= 1 << (bits - 1 - i);
	}

	return outVal;
}

static __maybe_unused unsigned int GetCRC(CrcInfoTypeS type, const u8 *buf, u64 bufLen)
{
	u8 width = type.Width;
	u32 poly = type.Poly;
	u32 crc = type.CrcInit;
	u32 xorout = type.XorOut;
	bool refin = type.RefIn;
	bool refout = type.RefOut;
	u8 n;
	u32 bits;
	u32 data;
	u8 i;

	n = (width < 8) ? 0 : (width-8);
	crc = (width < 8) ? (crc<<(8-width)) : crc;
	bits = (width < 8) ? 0x80 : (1 << (width-1));
	poly = (width < 8) ? (poly<<(8-width)) : poly;
	while(bufLen--)
	{
		data = *(buf++);
		if(refin == true)
			data = BitsReverse(data, 8);
		crc ^= (data << n);
		for (i = 0; i < 8; i++)
		{
			if(crc & bits)
			{
				crc = (crc << 1) ^ poly;
			}
			else
			{
				crc = crc << 1;
		}
		}
	}
	crc = (width < 8) ? (crc >> (8 - width)) : crc;
	if(refout == true)
		crc = BitsReverse(crc, width);
	crc ^= xorout;

	return (crc & ((2<<(width-1)) - 1));
}

static __maybe_unused u8 calculate_crc(const u8 *upgradeData, u64 len)
{

	CrcInfoTypeS type =
	{
		.Width = 8,
		.Poly = 0x31,
		.CrcInit = 0,
		.XorOut = 0,
		.RefOut = false,
		.RefIn = false,
	};
	u64 crc_size = FW_SIZE - 1;
	u8 default_val = 0xFF;

	type.CrcInit = GetCRC(type, upgradeData, len);

	crc_size -= len;
	while (crc_size--)
	{
		type.CrcInit = GetCRC(type, &default_val, 1);
	}
	return type.CrcInit;
}


static int WriteI2C_Byte(struct lt9611ex *lt9611ex, u8 addr, u8 val)
{
	int ret = 0;

	ret = regmap_write(lt9611ex->regmap, addr, val);
	if (ret < 0) {
		printk("regmap_write error: i2c addr=0x%02x, reg addr=0x%02x, error=%d",
			lt9611ex->client->addr, addr,ret);
		return ret;
	}

	return 0;
}

static int ReadI2C_Byte(struct lt9611ex *lt9611ex, u8 addr)
{
	int ret = 0;
	unsigned int val = 0;

	ret = regmap_read(lt9611ex->regmap, addr, &val);
	if (ret < 0) {
		printk("regmap_read error: i2c addr=0x%02x, reg addr=0x%02x, error=%d",
		lt9611ex->client->addr, addr, ret);

		return ret;
	}

 return (u8)val;
}



static bool I2CReadWriteFlow(struct lt9611ex *lt9611ex, u8 *params, unsigned int param_count, u8 *return_buffer, unsigned int return_count) 
{
	unsigned char temp;
	unsigned int count, i;

	// Step 1: Write 0x01 to 0xE0DE
	WriteI2C_Byte(lt9611ex, 0xFF, 0xE0);
	WriteI2C_Byte(lt9611ex, 0xDE, 0x01);

	// Step 2: Wait for the register 0xE0AE to equal 0x01, or timeout after 100 iterations
	count = 0;
	do {
		temp = ReadI2C_Byte(lt9611ex, 0xAE);
		usleep_range(1000, 2000);
		count++;
	} while (count <100 && temp != 0x01);

	if (temp != 0x01) {
		return -1;
	}

	// Step 3: Write the passed parameters to the specified registers
	for (i = 0; i < param_count; i++) {
		if (i > 0xDD - 0xB0) { // Out of address range
			break;
		}
		WriteI2C_Byte(lt9611ex, 0xB0 + i, params[i]);
	}

	// Step 4: Write 0x02 to 0xE0DE
	WriteI2C_Byte(lt9611ex, 0xDE, 0x02);

	// Step 5: Wait for the register 0xE0AE to equal 0x02, or timeout after 100 iterations
	count = 0;
	do {
		temp = ReadI2C_Byte(lt9611ex, 0xAE);
		usleep_range(1000, 2000);
		count++;
	} while (count < 100 && temp != 0x02);

	if (temp != 0x02) {
		return -2;
	}

	// Step 6: Read the returned data
	for (i = 0; i < return_count; i++) {
		return_buffer[i] = ReadI2C_Byte(lt9611ex, 0x85 + i);
	}

	return 0;
}

static __maybe_unused int lt9611ex_prepare_firmware_data(struct lt9611ex *lt9611ex)
{
	int ret;

	ret = request_firmware(&fw, FW_FILE, lt9611ex->dev);
	if (ret) {
		dev_err(lt9611ex->dev, "Failed to load firmware: %d\n", ret);
		return ret;
	}

	dev_info(lt9611ex->dev, "Firmware size: %zu bytes\n", fw->size);

	if (fw->size > FW_SIZE - 1) { 
		dev_err(lt9611ex->dev, "Firmware size exceeds 64KB limit.\n");
		release_firmware(fw);
		return -1;
	}

	Fw_Crc = calculate_crc(fw->data, fw->size);
	dev_info(lt9611ex->dev, "LT9611EX.bin CRC: 0x%02X\n", Fw_Crc);

	return 0;
}

static __maybe_unused void lt9611ex_config_parameters(struct lt9611ex *lt9611ex)
{
	WriteI2C_Byte(lt9611ex, 0xFF, 0xE0);
	WriteI2C_Byte(lt9611ex, 0xEE, 0x01);
	WriteI2C_Byte(lt9611ex, 0x5E, 0xC1);
	WriteI2C_Byte(lt9611ex, 0x58, 0x00);
	WriteI2C_Byte(lt9611ex, 0x59, 0x50);
	WriteI2C_Byte(lt9611ex, 0x5A, 0x10);
	WriteI2C_Byte(lt9611ex, 0x5A, 0x00);
	WriteI2C_Byte(lt9611ex, 0x58, 0x21);

}

static __maybe_unused void lt9611ex_flash_to_fifo(struct lt9611ex *lt9611ex, u64 addr)
{
	WriteI2C_Byte(lt9611ex, 0xff, 0xe0);
	WriteI2C_Byte(lt9611ex, 0x5e, 0x5f);
	WriteI2C_Byte(lt9611ex, 0x5a, 0x20);
	WriteI2C_Byte(lt9611ex, 0x5a, 0x00);
	WriteI2C_Byte(lt9611ex, 0x5b, ((addr & 0xFF0000) >> 16));
	WriteI2C_Byte(lt9611ex, 0x5c, ((addr & 0xFF00) >> 8));
	WriteI2C_Byte(lt9611ex, 0x5d, (addr & 0xFF));
	WriteI2C_Byte(lt9611ex, 0x5a,0x10);
	WriteI2C_Byte(lt9611ex, 0x5a,0x00);
}

static __maybe_unused void lt9611ex_wren(struct lt9611ex *lt9611ex)
{
	WriteI2C_Byte(lt9611ex, 0xff, 0xe0);
	WriteI2C_Byte(lt9611ex, 0x5a, 0x04);
	WriteI2C_Byte(lt9611ex, 0x5a, 0x00);
}

static __maybe_unused void lt9611ex_wrdi(struct lt9611ex *lt9611ex)
{
	WriteI2C_Byte(lt9611ex, 0xFF, 0xE0);
	WriteI2C_Byte(lt9611ex, 0x5A, 0x08);
	WriteI2C_Byte(lt9611ex, 0x5A, 0x00);
}

static __maybe_unused int lt9611ex_upgrade_judgment(struct lt9611ex *lt9611ex)
{
	u8 Read_Flash_Crc;

	lt9611ex_config_parameters(lt9611ex);
	lt9611ex_flash_to_fifo(lt9611ex, FW_SIZE-1);
	WriteI2C_Byte(lt9611ex, 0x58, 0x21);
	Read_Flash_Crc = ReadI2C_Byte(lt9611ex, 0x5f);
	dev_info(lt9611ex->dev, "Read Flash Firmware Crc=0x%02X",
		Read_Flash_Crc);

	lt9611ex_wrdi(lt9611ex);
	if(Fw_Crc == Read_Flash_Crc){
		return NOT_UPGRADE;
	}else{
		return UPGRADE; 
	}
}

static __maybe_unused u8 Flash_ReadFlashStatusReg(struct lt9611ex *lt9611ex)
{
	u8 ucFlashStatusReg = 0;

	WriteI2C_Byte(lt9611ex, 0xFF, 0xE1 );//fifo_rst_n
	WriteI2C_Byte(lt9611ex, 0x03, 0x3F );
	WriteI2C_Byte(lt9611ex, 0x03, 0xFF );

	WriteI2C_Byte(lt9611ex, 0xFF, 0xE0 );
	WriteI2C_Byte(lt9611ex, 0x5e, 0x40 );
	WriteI2C_Byte(lt9611ex, 0x56, 0x05 );//opcode=read status register
	WriteI2C_Byte(lt9611ex, 0x55, 0x25 );//[5]=rd_reg_flag;[2]=opcode_en;[1:0]=cmd_len
	WriteI2C_Byte(lt9611ex, 0x55, 0x01 );
	WriteI2C_Byte(lt9611ex, 0x58, 0x21 );

	ucFlashStatusReg=ReadI2C_Byte(lt9611ex, 0x5f);
	dev_info(lt9611ex->dev, "ucFlashStatusReg:%x\n", ucFlashStatusReg);

	return ucFlashStatusReg;
}

static __maybe_unused void lt9611ex_block_erase(struct lt9611ex *lt9611ex)
{
	u32 i = 0;
	u8 ucFlashStatuss = 0;
	u8 ucBlockNum = 0x00;
	u32 ulFlashAddr = 0x00;

	for(ucBlockNum = 0; ucBlockNum < 2; ucBlockNum++)
	{
		ulFlashAddr = ucBlockNum* 0x008000;
		WriteI2C_Byte(lt9611ex, 0xFF, 0xE0 );
		WriteI2C_Byte(lt9611ex, 0xEE, 0x01 );
		WriteI2C_Byte(lt9611ex, 0x5A, 0x04 );
		WriteI2C_Byte(lt9611ex, 0x5A, 0x00 );
		WriteI2C_Byte(lt9611ex, 0x5B, ulFlashAddr>>16 );//set flash address[23:16]
		WriteI2C_Byte(lt9611ex, 0x5C, ulFlashAddr>>8 );//set flash address[15:8]
		WriteI2C_Byte(lt9611ex, 0x5D, ulFlashAddr );//set flash address[7:0]
		WriteI2C_Byte(lt9611ex, 0x5A, 0x01 );
		WriteI2C_Byte(lt9611ex, 0x5A, 0x00 );
		msleep(100); //delay 100ms
		i=0;
		while(1)
		{
			ucFlashStatuss = Flash_ReadFlashStatusReg(lt9611ex); //wait erase finish
			if((ucFlashStatuss & 0x01) == 0)
			{
				break;
			}

			if(i > 50)
			{
				break;
			}
			i++;
			msleep(50);
		}
	}

	dev_info(lt9611ex->dev, "erase flash done.\n");
}

static __maybe_unused void lt9611ex_crc_to_sram(struct lt9611ex *lt9611ex)
{
	WriteI2C_Byte(lt9611ex, 0xff, 0xe0);
	WriteI2C_Byte(lt9611ex, 0x51, 0x00);
	WriteI2C_Byte(lt9611ex, 0x55, 0xc0);
	WriteI2C_Byte(lt9611ex, 0x55, 0x80);
	WriteI2C_Byte(lt9611ex, 0x5e, 0xc0);
	WriteI2C_Byte(lt9611ex, 0x58, 0x21);
}

static __maybe_unused void lt9611ex_data_to_sram(struct lt9611ex *lt9611ex)
{
	WriteI2C_Byte(lt9611ex, 0xff, 0xe0);
	WriteI2C_Byte(lt9611ex, 0x51, 0xff);
	WriteI2C_Byte(lt9611ex, 0x55, 0x80);
	WriteI2C_Byte(lt9611ex, 0x5e, 0xc0);
	WriteI2C_Byte(lt9611ex, 0x58, 0x21);
}

static __maybe_unused void lt9611ex_sram_to_flash(struct lt9611ex *lt9611ex, u64 addr)
{
	WriteI2C_Byte(lt9611ex, 0xff, 0xe0);
	WriteI2C_Byte(lt9611ex, 0x5b, ((addr & 0xFF0000) >> 16));
	WriteI2C_Byte(lt9611ex, 0x5c, ((addr & 0xFF00) >> 8));
	WriteI2C_Byte(lt9611ex, 0x5d, (addr & 0xFF));
	WriteI2C_Byte(lt9611ex, 0x5A, 0x30);
	WriteI2C_Byte(lt9611ex, 0x5A, 0x00);
}

static __maybe_unused int lt9611ex_write_data(struct lt9611ex *lt9611ex, const u8 *pfile, u64 filesize, u64 addr)
{
	int ret;
	int page = 0,num = 0, i = 0;

	page = (filesize % LT_PAGE_SIZE) ? ((filesize / LT_PAGE_SIZE) + 1) : (filesize / LT_PAGE_SIZE);
	if(page*LT_PAGE_SIZE > 64*1024)//more than 64K, return
	{
		dev_err(lt9611ex->dev, "File size is out of range!\n");
		return -1;
	}

	dev_info(lt9611ex->dev, "Writing to SRAM: %u pages, total size: %llu bytes\n", page, filesize);

	for(num = 0; num < page; num++)
	{
		lt9611ex_data_to_sram(lt9611ex);

		for(i = 0; i < LT_PAGE_SIZE; i++)
		{
			if((num*LT_PAGE_SIZE + i) < filesize)
			{
				ret = WriteI2C_Byte(lt9611ex, 0x59, *(pfile + (num * LT_PAGE_SIZE + i)));
				if (ret < 0) { 
					dev_err(lt9611ex->dev, "Error writing data at page %u, index %u\n", num, i);
					return -1;
				}
			}else{
				WriteI2C_Byte(lt9611ex, 0x59,0xFF);
			}
		}

		lt9611ex_wren(lt9611ex);
		lt9611ex_sram_to_flash(lt9611ex, addr);

		addr += LT_PAGE_SIZE;
	}

	lt9611ex_wrdi(lt9611ex); 

	return 0;
}

static __maybe_unused int lt9611ex_write_crc(struct lt9611ex *lt9611ex, const u8 *pfile, u64 addr)
{
	int ret;

	lt9611ex_crc_to_sram(lt9611ex);
	ret = WriteI2C_Byte(lt9611ex, 0x59, *pfile);
	if (ret < 0) { 
		dev_err(lt9611ex->dev, "Error writing Crc.\n");
		return -1;
	}

	lt9611ex_wren(lt9611ex);
	lt9611ex_sram_to_flash(lt9611ex, addr);
	lt9611ex_wrdi(lt9611ex); 

	return 0;
}

static __maybe_unused int lt9611ex_firmware_upgrade(struct lt9611ex *lt9611ex)
{
	int ret;

	lt9611ex_config_parameters(lt9611ex);
	lt9611ex_block_erase(lt9611ex);

	ret = lt9611ex_write_data(lt9611ex, fw->data, fw->size, 0);
	if (ret < 0) {
		dev_err(lt9611ex->dev, "Failed write firmware: %d\n", ret);
		return ret;
	}
	ret = lt9611ex_write_crc(lt9611ex, &Fw_Crc, FW_SIZE-1);
	if (ret < 0) {
		dev_err(lt9611ex->dev, "Failed write CRC: %d\n", ret);
		return ret;
	}
	dev_info(lt9611ex->dev, "Write Data done.\n");
	return 0;
}

static __maybe_unused int lt9611ex_upgrade_result(struct lt9611ex *lt9611ex)
{
	u8 CrcResult;
	WriteI2C_Byte(lt9611ex, 0xff, 0xe0);
	WriteI2C_Byte(lt9611ex, 0xee, 0x01);
	CrcResult = ReadI2C_Byte(lt9611ex, 0x21);
	if(CrcResult == Fw_Crc ) 
	{
		dev_info(lt9611ex->dev, "LT9611EX Upgrade Success.\n");
		return 0;
	} else {
		dev_info(lt9611ex->dev, "LT9611EX Upgrade Failed.\n");
		return -1;
	}
}

static struct lt9611ex *bridge_to_lt9611ex(struct drm_bridge *bridge)
{
	return container_of(bridge, struct lt9611ex, bridge);
}

static struct lt9611ex *connector_to_lt9611ex(struct drm_connector *connector)
{
	return container_of(connector, struct lt9611ex, connector);
}

static void lt9611ex_lock(struct lt9611ex *lt9611ex)
{
	mutex_lock(&lt9611ex->ocm_lock);
	WriteI2C_Byte(lt9611ex, 0xff, 0xe0);
	WriteI2C_Byte(lt9611ex, 0xee, 0x01);
}

static void lt9611ex_unlock(struct lt9611ex *lt9611ex)
{
	WriteI2C_Byte(lt9611ex, 0xff, 0xe0);
	WriteI2C_Byte(lt9611ex, 0xee, 0x00);
	msleep(50);
	mutex_unlock(&lt9611ex->ocm_lock);
}

static irqreturn_t lt9611ex_irq_thread_handler(int irq, void *dev_id)
{
	struct lt9611ex *lt9611ex = dev_id;
	int ret;
	u8 irq_status = 0;
	u8 Read_hpd_status_cmd[5] ={0x52,0x48,0x31,0x3a,0x00};
	u8 Read_hpd_status_data[5];

	mutex_lock(&lt9611ex->ocm_lock);

	WriteI2C_Byte(lt9611ex, 0XFF, 0XE0);
	irq_status = ReadI2C_Byte(lt9611ex, 0X84);

	if (irq_status & BIT(0)) {

		dev_info(lt9611ex->dev, "hpd interrupt trigger.\n");

		WriteI2C_Byte(lt9611ex, 0XDF, irq_status & BIT(0));
		usleep_range(10000, 15000);
		WriteI2C_Byte(lt9611ex, 0XDF, irq_status & (~BIT(0)));

		ret = I2CReadWriteFlow(lt9611ex, Read_hpd_status_cmd, 5, Read_hpd_status_data, 5);
		if (ret) {
			dev_err(lt9611ex->dev, "failed to read hpd status: %d\n", ret);
		} else {
			if (Read_hpd_status_data[4] == 0x02) {

				lt9611ex->hdmi_connected = true;
				lt9611ex->connector_status = connector_status_connected;
				dev_info(lt9611ex->dev, "HDMI connected.\n");

			} else if (Read_hpd_status_data[4] == 0x01) {

				lt9611ex->hdmi_connected = false;
				lt9611ex->connector_status = connector_status_disconnected;
				dev_info(lt9611ex->dev, "HDMI disconnected.\n");
			}
		}
		schedule_work(&lt9611ex->work);

	}

	mutex_unlock(&lt9611ex->ocm_lock);

	return IRQ_HANDLED;
}


static __maybe_unused void lt9611ex_hpd_work(struct work_struct *work)
{
	struct lt9611ex *lt9611ex = container_of(work, struct lt9611ex, work);
	bool connected;

	if (lt9611ex->connector.dev) {
		if (lt9611ex->connector.dev->mode_config.funcs) {
			dev_info(lt9611ex->dev, "trigger drm_kms_helper_hotplug_event \n");
			drm_kms_helper_hotplug_event(lt9611ex->connector.dev);
		}
	} else {
		mutex_lock(&lt9611ex->ocm_lock);
		connected = lt9611ex->hdmi_connected;
		mutex_unlock(&lt9611ex->ocm_lock);

		drm_bridge_hpd_notify(&lt9611ex->bridge,
				 connected ?
				 connector_status_connected :
				 connector_status_disconnected);

		dev_info(lt9611ex->dev, "trigger drm_bridge_hpd_notify \n");
	}

	lt9611ex_audio_update_connector_status(lt9611ex);
	
}

static void lt9611ex_reset(struct lt9611ex *lt9611ex)
{
	gpiod_set_value_cansleep(lt9611ex->reset_gpio, 1);
	msleep(20);

	gpiod_set_value_cansleep(lt9611ex->reset_gpio, 0);
	msleep(20);

	gpiod_set_value_cansleep(lt9611ex->reset_gpio, 1);
	msleep(300);
}

static void lt9611ex_assert_5v(struct lt9611ex *lt9611ex)
{
	if (!lt9611ex->enable_gpio)
		return;

	gpiod_set_value_cansleep(lt9611ex->enable_gpio, 1);
	msleep(20);
}

static int lt9611ex_regulator_init(struct lt9611ex *lt9611ex)
{
	int ret;

	lt9611ex->supplies[0].supply = "vcc"; //3v3
	lt9611ex->supplies[1].supply = "vdd"; //1v2

	ret = devm_regulator_bulk_get(lt9611ex->dev, 2, lt9611ex->supplies);
	if (ret < 0)
		return ret;

//	regulator_set_load(lt9611ex->supplies[0].consumer, 50000);
//	regulator_set_load(lt9611ex->supplies[1].consumer, 300000);
	return 0;
}

static int lt9611ex_regulator_enable(struct lt9611ex *lt9611ex)
{
	int ret;

	ret = regulator_enable(lt9611ex->supplies[0].consumer);
	if (ret < 0)
		return ret;

	usleep_range(1000, 10000); /* 50000 according to dtsi */

	ret = regulator_enable(lt9611ex->supplies[1].consumer);
	if (ret < 0) {
		regulator_disable(lt9611ex->supplies[0].consumer);
		return ret;
	}

	return 0;
}

static int lt9611ex_regulator_disable(struct lt9611ex *lt9611ex)
{
	int ret;

	ret = regulator_disable(lt9611ex->supplies[0].consumer);
	if (ret < 0)
		return ret;

	usleep_range(1000, 10000); /* 50000 according to dtsi */

	ret = regulator_disable(lt9611ex->supplies[1].consumer);
	if (ret < 0) {
		return ret;
	}

	return 0;
}


static struct mipi_dsi_device *lt9611ex_attach_dsi(struct lt9611ex *lt9611ex,
						 struct device_node *dsi_node)
{
	const struct mipi_dsi_device_info info = { "lt9611ex", 0, NULL };
	struct mipi_dsi_device *dsi;
	struct mipi_dsi_host *host;
	struct device *dev = lt9611ex->dev;
	int ret;

	host = of_find_mipi_dsi_host_by_node(dsi_node);
	if (!host)
		return ERR_PTR(dev_err_probe(dev, -EPROBE_DEFER, "failed to find dsi host\n"));

	dsi = devm_mipi_dsi_device_register_full(dev, host, &info);
	if (IS_ERR(dsi)) {
		dev_err(dev, "failed to create dsi device\n");
		return dsi;
	}

	dsi->lanes = 4;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_SYNC_PULSE |
			 MIPI_DSI_MODE_VIDEO_HSE;

	ret = devm_mipi_dsi_attach(dev, dsi);
	if (ret < 0) {
		dev_err(dev, "failed to attach dsi to host\n");
		return ERR_PTR(ret);
	}

	return dsi;
}


//static enum drm_connector_status lt9611ex_connector_detect(struct drm_connector *connector,
//							 bool force)
//{
//	struct lt9611ex *lt9611ex = connector_to_lt9611ex(connector);
//
//	return lt9611ex->bridge.funcs->detect(&lt9611ex->bridge);
//}

static enum drm_connector_status lt9611ex_connector_detect(struct drm_connector *connector,
							 bool force)
{
	struct lt9611ex *lt9611ex = connector_to_lt9611ex(connector);
	enum drm_connector_status status;

	dev_info(lt9611ex->dev, "lt9611ex_connector_detect: force=%s\n", force ? "true" : "false");

	status = lt9611ex->bridge.funcs->detect(&lt9611ex->bridge);

	dev_info(lt9611ex->dev, "Detect result: %s (bridge: %s)\n",
			status == connector_status_connected ? "CONNECTED" :
			status == connector_status_disconnected ? "DISCONNECTED" : "UNKNOWN",
			lt9611ex->bridge.of_node->full_name);

	return status;
}

static int lt9611ex_connector_get_modes(struct drm_connector *connector)
{
	struct lt9611ex *lt9611ex = connector_to_lt9611ex(connector);
	const struct drm_edid *drm_edid;
	int count;

	drm_edid = drm_bridge_edid_read(&lt9611ex->bridge, connector);
	drm_edid_connector_update(connector, drm_edid);
	count = drm_edid_connector_add_modes(connector);

	dev_info(lt9611ex->dev, "lt9611ex_connector_get_modes drm_edid:\n");

	drm_edid_free(drm_edid);

	return count;
}

static enum drm_mode_status lt9611ex_connector_mode_valid(struct drm_connector *connector,
							 struct drm_display_mode *mode)
{
	struct lt9611ex *lt9611ex = connector_to_lt9611ex(connector);
	u32 Pixclk;

	Pixclk = (mode->htotal * mode->vtotal * drm_mode_vrefresh(mode))/1000/1000;

	dev_info(lt9611ex->dev, "lt9611ex_connector_mode_valid Pixclk: %u MB.\n", Pixclk);

 	//pixclk 12M~600M
	if((Pixclk > 15) && (Pixclk < 600))
		return MODE_OK;
 	else
		return MODE_BAD;

}


static const struct drm_connector_helper_funcs lt9611ex_bridge_connector_helper_funcs = {
	.get_modes = lt9611ex_connector_get_modes,
	.mode_valid = lt9611ex_connector_mode_valid,
};

static const struct drm_connector_funcs lt9611ex_bridge_connector_funcs = {
	.fill_modes = drm_helper_probe_single_connector_modes,
	.detect = lt9611ex_connector_detect,
	.destroy = drm_connector_cleanup,
	.reset = drm_atomic_helper_connector_reset,
	.atomic_duplicate_state = drm_atomic_helper_connector_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_connector_destroy_state,
};

static int lt9611ex_connector_init(struct drm_bridge *bridge, struct lt9611ex *lt9611ex)
{
	int ret;

	dev_info(lt9611ex->dev,"connector init start 1");

	if (!bridge->encoder) {
		DRM_ERROR("lt9611ex Parent encoder object not found");
		return -ENODEV;
	}

	dev_info(lt9611ex->dev,"connector init start 2");

	lt9611ex->connector.polled = DRM_CONNECTOR_POLL_HPD;

	drm_connector_helper_add(&lt9611ex->connector,
				 &lt9611ex_bridge_connector_helper_funcs);
	ret = drm_connector_init(bridge->dev, &lt9611ex->connector,
				 &lt9611ex_bridge_connector_funcs,
				 DRM_MODE_CONNECTOR_HDMIA);
	if (ret) {
		DRM_ERROR("lt9611ex Failed to initialize connector with drm\n");
		return ret;
	}

	return drm_connector_attach_encoder(&lt9611ex->connector, bridge->encoder);
}

static int lt9611ex_bridge_attach(struct drm_bridge *bridge,
				 enum drm_bridge_attach_flags flags)
{
	struct lt9611ex *lt9611ex = bridge_to_lt9611ex(bridge);
	int ret;

	dev_info(lt9611ex->dev,"lt9611ex_bridge_attach"); //-
	if (!(flags & DRM_BRIDGE_ATTACH_NO_CONNECTOR)) {
		ret = lt9611ex_connector_init(bridge, lt9611ex);
		if (ret < 0)
			return ret;
	}

	return 0;
}

static enum drm_mode_status lt9611ex_bridge_mode_valid(struct drm_bridge *bridge,
			 const struct drm_display_info *info,
			 const struct drm_display_mode *mode)
{
	struct lt9611ex *lt9611ex = bridge_to_lt9611ex(bridge);
	u32 Pixclk;

	Pixclk = (mode->htotal * mode->vtotal * drm_mode_vrefresh(mode))/1000/1000;

	dev_info(lt9611ex->dev, "lt9611ex_bridge_mode_valid Pixclk: %u MB.\n", Pixclk);

	if( (Pixclk > 15) && (Pixclk < 600))  //pixclk 15M~600M
		return MODE_OK;
 	else
		return MODE_BAD;
}


static int lt9611ex_timing_mode_match(struct lt9611ex *lt9611ex,
		const struct drm_display_mode *mode)
{
	struct drm_device *dev = lt9611ex->bridge.dev;
	struct drm_display_mode *dmt_mode;

	dmt_mode = drm_mode_find_dmt(dev,
				 mode->hdisplay,
				 mode->vdisplay,
				 drm_mode_vrefresh(mode),
				 mode->flags & DRM_MODE_FLAG_INTERLACE);

	if (dmt_mode && drm_mode_match(mode, dmt_mode, DRM_MODE_MATCH_TIMINGS)) {
		return 0; 
	}

	return -1;
}

static void lt9611ex_bridge_mode_set(struct drm_bridge *bridge,
				 const struct drm_display_mode *mode,
				 const struct drm_display_mode *adj_mode)
{
	struct lt9611ex *lt9611ex = bridge_to_lt9611ex(bridge);
	int ret;
	u32 h_total, hactive, hsync_len, hfront_porch, hback_porch;
	u32 v_total, vactive, vsync_len, vfront_porch, vback_porch;
	u8 video_timing_set_cmd[26] ={0x57, 0x4D, 0x33, 0x3A};
	u8 return_timing_set_param[3];
	u8 framerate;
	u8 vic = 0x00;

	h_total = mode->htotal;
	hactive = mode->hdisplay;
	hsync_len = mode->hsync_end - mode->hsync_start;
	hfront_porch = mode->hsync_start - mode->hdisplay;
	hback_porch = mode->htotal - mode->hsync_end;

	v_total = mode->vtotal;
	vactive = mode->vdisplay;
	vsync_len = mode->vsync_end - mode->vsync_start;
	vfront_porch = mode->vsync_start - mode->vdisplay;
	vback_porch = mode->vtotal - mode->vsync_end;
	framerate = drm_mode_vrefresh(mode);

	ret = lt9611ex_timing_mode_match(lt9611ex, mode);
	if (!ret)
		vic = 0x10;

	dev_info(lt9611ex->dev,
	"video info: h_total=%d, hactive=%d, hsync_len=%d, hfront_porch=%d, hback_porch=%d\n",
	h_total, hactive, hsync_len, hfront_porch, hback_porch);
	dev_info(lt9611ex->dev,
	"video info: v_total=%d, vactive=%d, vsync_len=%d, vfront_porch=%d, vback_porch=%d\n",
	v_total, vactive, vsync_len, vfront_porch, vback_porch);
	dev_info(lt9611ex->dev, "framerate=%d\n", framerate);
	dev_info(lt9611ex->dev, "vic = 0x%02x\n", vic);

	video_timing_set_cmd[4] = (h_total >> 8) & 0xFF;
	video_timing_set_cmd[5] = h_total & 0xFF;
	video_timing_set_cmd[6] = (hactive >> 8) & 0xFF;
	video_timing_set_cmd[7] = hactive & 0xFF;
	video_timing_set_cmd[8] = (hfront_porch >> 8) & 0xFF;
	video_timing_set_cmd[9] = hfront_porch & 0xFF;
	video_timing_set_cmd[10] = (hsync_len >> 8) & 0xFF;
	video_timing_set_cmd[11] = hsync_len & 0xFF;
	video_timing_set_cmd[12] = (hback_porch >> 8) & 0xFF;
	video_timing_set_cmd[13] = hback_porch & 0xFF;
	video_timing_set_cmd[14] = (v_total >> 8) & 0xFF;
	video_timing_set_cmd[15] = v_total & 0xFF;
	video_timing_set_cmd[16] = (vactive >> 8) & 0xFF;
	video_timing_set_cmd[17] = vactive & 0xFF;
	video_timing_set_cmd[18] = (vfront_porch >> 8) & 0xFF;
	video_timing_set_cmd[19] = vfront_porch & 0xFF;
	video_timing_set_cmd[20] = (vsync_len >> 8) & 0xFF;
	video_timing_set_cmd[21] = vsync_len & 0xFF;
	video_timing_set_cmd[22] = (vback_porch >> 8) & 0xFF;
	video_timing_set_cmd[23] = vback_porch & 0xFF;
	video_timing_set_cmd[24] = framerate;
	video_timing_set_cmd[25] = vic;

	mutex_lock(&lt9611ex->ocm_lock);
	ret = I2CReadWriteFlow(lt9611ex, video_timing_set_cmd, 26, return_timing_set_param, 3);
	if(ret)
		dev_err(lt9611ex->dev, "video set failed\n");
	mutex_unlock(&lt9611ex->ocm_lock);
}

static enum drm_connector_status lt9611ex_bridge_detect(struct drm_bridge *bridge)
{
	struct lt9611ex *lt9611ex = bridge_to_lt9611ex(bridge);
	int ret;
	bool connected = false;
	u8 Read_hpd_status_cmd[5] ={0x52,0x48,0x31,0x3a,0x00};
	u8 Read_hpd_status_data[5];

	mutex_lock(&lt9611ex->ocm_lock);

	ret = I2CReadWriteFlow(lt9611ex, Read_hpd_status_cmd, 5, Read_hpd_status_data, 5);
	if (ret)
		dev_err(lt9611ex->dev, "failed to read hpd status: %d\n", ret);
	else {
		if(Read_hpd_status_data[4] == 0x02)
			connected = true;
		else
			connected = false;
	}

	lt9611ex->hdmi_connected = connected;

	mutex_unlock(&lt9611ex->ocm_lock);

	return connected ? connector_status_connected :
				connector_status_disconnected;
}


static int lt9611ex_read_edid(struct lt9611ex *lt9611ex)
{
    int ret, i, bytes_to_copy, offset = 0;
    u8 packets_num;
    u8 Read_edid_data_cmd[5] = {0x52, 0x48, 0x33, 0x3A, 0x00};
    u8 Return_edid_data[37];
    u8 Read_edid_byte_num_cmd[5] = {0x52, 0x48, 0x32, 0x3A, 0x00};
    u8 Return_edid_byte_num[6];

    // 1. 首先读取EDID长度
    ret = I2CReadWriteFlow(lt9611ex, Read_edid_byte_num_cmd, 5, Return_edid_byte_num, 6);
    if (ret) {
        dev_err(lt9611ex->dev, "Failed to read EDID byte number\n");
        lt9611ex->edid_valid = false;
        return ret;
    }

    lt9611ex->edid_len = (Return_edid_byte_num[4] << 8) | Return_edid_byte_num[5];
    dev_info(lt9611ex->dev, "EDID LEN: %d.\n", lt9611ex->edid_len);

    // 2. 检查并分配/重新分配缓冲区
    if (!lt9611ex->edid_buf || lt9611ex->edid_len > (lt9611ex->edid_valid ? lt9611ex->edid_len : 0)) {
        kfree(lt9611ex->edid_buf);
        lt9611ex->edid_buf = kzalloc(lt9611ex->edid_len, GFP_KERNEL);
        if (!lt9611ex->edid_buf) {
            dev_err(lt9611ex->dev, "Failed to allocate EDID buffer\n");
            lt9611ex->edid_len = 0;
            lt9611ex->edid_valid = false;
            return -ENOMEM;
        }
    }

    // 3. 读取EDID数据
    packets_num = (lt9611ex->edid_len % 32) ? (lt9611ex->edid_len / 32 + 1) : (lt9611ex->edid_len / 32);
    for (i = 0; i < packets_num; i++) {
        Read_edid_data_cmd[4] = (u8)i;
        ret = I2CReadWriteFlow(lt9611ex, Read_edid_data_cmd, 5, Return_edid_data, 37);
        if (ret) {
            dev_err(lt9611ex->dev, "Failed to read EDID packet %d\n", i);
            lt9611ex->edid_valid = false;
            return -EIO;
        }
        offset = i * 32;
        bytes_to_copy = min(32, lt9611ex->edid_len - offset);
        memcpy(lt9611ex->edid_buf + offset, &Return_edid_data[5], bytes_to_copy);
    }

    // 4. 标记EDID数据为有效
    lt9611ex->edid_valid = true;

    // 5. 打印EDID数据（调试用）
    dev_info(lt9611ex->dev, "EDID data (%d bytes):\n", lt9611ex->edid_len);
    for (i = 0; i < lt9611ex->edid_len; i++) {
        if (i % 16 == 0) printk("\n");
        printk(KERN_CONT "0x%02x,", lt9611ex->edid_buf[i]);
    }
    printk("\n");

    return 0;
}

static int lt9611ex_get_edid_block(void *data, u8 *buf, unsigned int block, size_t len)
{
    struct lt9611ex *lt9611ex = data;
	unsigned int total_blocks;
    int ret;

    if (len > 128)
        return -EINVAL;

    dev_info(lt9611ex->dev, "lt9611ex_get_edid_block block:%d\n", block);

    guard(mutex)(&lt9611ex->ocm_lock);

    if (block == 0 || !lt9611ex->edid_valid) {
        // 只在block 0或EDID数据无效时读取完整EDID
        ret = lt9611ex_read_edid(lt9611ex);
        if (ret) {
            dev_err(lt9611ex->dev, "edid read failed\n");
            return ret;
        }
    }

    // 计算总块数
    total_blocks = lt9611ex->edid_len / 128;
    if (!total_blocks) {
        dev_err(lt9611ex->dev, "no valid EDID blocks\n");
        return -EIO;
    }

    // 检查请求的块是否有效
    if (block >= total_blocks) {
        dev_err(lt9611ex->dev, "requested block %u exceeds total blocks %u\n",
                block, total_blocks);
        return -EINVAL;
    }

    // 复制请求的块数据
    memcpy(buf, lt9611ex->edid_buf + (block * 128), len);

    return 0;
}

static const struct drm_edid *lt9611ex_bridge_edid_read(struct drm_bridge *bridge,
							 struct drm_connector *connector)
{
	struct lt9611ex *lt9611ex = bridge_to_lt9611ex(bridge);
	
	msleep(20);
	dev_info(lt9611ex->dev, ".edid_read = lt9611ex_bridge_edid_read\n");

	return drm_edid_read_custom(connector, lt9611ex_get_edid_block, lt9611ex);
}

static const struct drm_bridge_funcs lt9611ex_bridge_funcs = {
	.attach = lt9611ex_bridge_attach,
	.mode_valid = lt9611ex_bridge_mode_valid,
	.mode_set = lt9611ex_bridge_mode_set,
	.detect = lt9611ex_bridge_detect,
	.edid_read = lt9611ex_bridge_edid_read,
};

static int lt9611ex_parse_dt(struct device *dev,
			 struct lt9611ex *lt9611ex)
{
	lt9611ex->dsi0_node = of_graph_get_remote_node(dev->of_node, 0, -1);
	if (!lt9611ex->dsi0_node) {
		dev_err(lt9611ex->dev, "failed to get remote node for primary dsi\n");
		return -ENODEV;
	}

	lt9611ex->dsi2_node = of_graph_get_remote_node(dev->of_node, 2, -1);

	return 0;
}

static int lt9611ex_gpio_init(struct lt9611ex *lt9611ex)
{
	struct device *dev = lt9611ex->dev;

	lt9611ex->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(lt9611ex->reset_gpio)) {
		dev_err(dev, "failed to acquire reset gpio\n");
		return PTR_ERR(lt9611ex->reset_gpio);
	}

	lt9611ex->enable_gpio = devm_gpiod_get_optional(dev, "enable", GPIOD_OUT_LOW);
	if (IS_ERR(lt9611ex->enable_gpio)) {
		dev_err(dev, "failed to acquire enable gpio\n");
		return PTR_ERR(lt9611ex->enable_gpio);
	}

	return 0;
}


static __maybe_unused u64 lt9611ex_read_version(struct lt9611ex *lt9611ex)
{
	u64 version =0;

	WriteI2C_Byte(lt9611ex, 0xff, 0xe0);
	version = ((version << 8) | ReadI2C_Byte(lt9611ex, 0x80));
	version = ((version << 8) | ReadI2C_Byte(lt9611ex, 0x81));

	return version;
}

static int lt9611ex_hdmi_hw_params(struct device *dev, void *data,
				 struct hdmi_codec_daifmt *fmt,
				 struct hdmi_codec_params *hparms)
{
	struct lt9611ex *lt9611ex = dev_get_drvdata(dev);

	 dev_info(lt9611ex->dev, "SOC sample_rate: %d, sample_width: %d, fmt: %d\n",
                 hparms->sample_rate, hparms->sample_width, fmt->fmt);

	switch (hparms->sample_rate) {
	case 32000:
	case 44100:
	case 48000:
	case 88200:
	case 96000:
	case 176400:
	case 192000:
		break;
	default:
		return -EINVAL;
	}

	switch (hparms->sample_width) {
	case 16:
	case 24:
		break;
	default:
		return -EINVAL;
	}

	switch (fmt->fmt) {
	case HDMI_I2S:
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static void lt9611ex_audio_shutdown(struct device *dev, void *data)
{
	struct lt9611ex *lt9611ex = dev_get_drvdata(dev);
	dev_info(lt9611ex->dev, "lt9611ex_audio_shutdown \n");
}

static int lt9611ex_audio_startup(struct device *dev, void *data)
{
	struct lt9611ex *lt9611ex = dev_get_drvdata(dev);

	dev_info(lt9611ex->dev, "lt9611ex_hdmi_audio_startup \n");

	return 0;
}

//static int lt9611ex_hdmi_i2s_get_dai_id(struct snd_soc_component *component,
//					 struct device_node *endpoint)
//{
//	struct of_endpoint of_ep;
//	int ret;
//
//	ret = of_graph_parse_endpoint(endpoint, &of_ep);
//	if (ret < 0)
//		return ret;
//
//	/*
//	 * HDMI sound should be located as reg = <2>
//	 * Then, it is sound port 0
//	 */
//	if (of_ep.port == 2)
//		return 0;
//
//	return -EINVAL;
//}

static void lt9611ex_audio_update_connector_status(struct lt9611ex *lt9611ex)
{
	enum drm_connector_status status;

	dev_info(lt9611ex->dev, "lt9611ex_audio_update_connector_status \n");

	status = lt9611ex->connector_status;
	if (lt9611ex->plugged_cb && lt9611ex->codec_dev)
		lt9611ex->plugged_cb(lt9611ex->codec_dev,
				 status == connector_status_connected);
}

static int lt9611ex_hdmi_audio_hook_plugged_cb(struct device *dev,
					 void *data,
					 hdmi_codec_plugged_cb fn,
					 struct device *codec_dev)
{
	struct lt9611ex *lt9611ex = data;

	lt9611ex->plugged_cb = fn;
	lt9611ex->codec_dev = codec_dev;
	lt9611ex_audio_update_connector_status(lt9611ex);

	return 0;
}

static const struct hdmi_codec_ops lt9611ex_codec_ops = {
	.hw_params	= lt9611ex_hdmi_hw_params,
	.audio_shutdown = lt9611ex_audio_shutdown,
	.audio_startup = lt9611ex_audio_startup,
//	.get_dai_id	= lt9611ex_hdmi_i2s_get_dai_id,
	.hook_plugged_cb = lt9611ex_hdmi_audio_hook_plugged_cb,
};

static int lt9611ex_audio_init(struct device *dev, struct lt9611ex *lt9611ex)
{
	struct hdmi_codec_pdata codec_data = {
		.ops = &lt9611ex_codec_ops,
		.max_i2s_channels = 2,
		.i2s = 1,
		.data = lt9611ex,
	};

	lt9611ex->audio_pdev =
		platform_device_register_data(dev, HDMI_CODEC_DRV_NAME,
					 PLATFORM_DEVID_AUTO,
					 &codec_data, sizeof(codec_data));

	return PTR_ERR_OR_ZERO(lt9611ex->audio_pdev);
}

static void lt9611ex_audio_exit(struct lt9611ex *lt9611ex)
{
	if (lt9611ex->audio_pdev) {
		platform_device_unregister(lt9611ex->audio_pdev);
		lt9611ex->audio_pdev = NULL;
	}
}


static int lt9611ex_firmware_update_store(struct lt9611ex *lt9611ex)
{
	int ret;

	lt9611ex_lock(lt9611ex);
	ret = lt9611ex_prepare_firmware_data(lt9611ex);
	if (ret < 0) {
		dev_err(lt9611ex->dev, "Failed prepare firmware data: %d\n", ret);
		goto out;
	}

	ret = lt9611ex_firmware_upgrade(lt9611ex);
	if (ret<0) {
			dev_err(lt9611ex->dev, "Upgrade failure.\n");
			goto out;
	}
	lt9611ex_reset(lt9611ex);
	msleep(1000);
	ret = lt9611ex_upgrade_result(lt9611ex);
	if (ret < 0) {
		goto out;
	}

out:
	lt9611ex_unlock(lt9611ex);
	lt9611ex_reset(lt9611ex);
	if (fw) {
		release_firmware(fw);
		fw = NULL;
	}

	return ret;
}

//static int lt9611ex_main(void *data)
static int lt9611ex_main(struct lt9611ex *lt9611ex)
{
	// struct lt9611ex *lt9611ex = data;
	int ret;

	// lt9611ex_lock(lt9611ex);
	// ret = lt9611ex_prepare_firmware_data(lt9611ex);
	// if (ret < 0) {
	// 	dev_err(lt9611ex->dev, "Failed prepare firmware data: %d\n", ret);
	// 	goto unlock_and_exit;
	// }
	// ret = lt9611ex_upgrade_judgment(lt9611ex);
	// if (ret == UPGRADE)
	// {
	// 	dev_info(lt9611ex->dev, "The CRC is different, need to upgrade the firmware.\n");
	// 	dev_info(lt9611ex->dev, "The old version is 0x%04llx.\n", lt9611ex_read_version(lt9611ex));
	// 	ret = lt9611ex_firmware_upgrade(lt9611ex);
	// 	if (ret<0) {
	// 		dev_err(lt9611ex->dev, "Upgrade failure.\n");
	// 		goto unlock_and_exit;
	// 	}
	// 	lt9611ex_reset(lt9611ex);
	// 	msleep(1000);
	// 	ret = lt9611ex_upgrade_result(lt9611ex);
	// 	if (ret < 0) {
	// 		goto unlock_and_exit;
	// 	}

	// } else if (ret == NOT_UPGRADE) 
	// {
	// 	dev_info(lt9611ex->dev,"CRC is same, not need upgrade");
	// }

	// lt9611ex->fw_version = lt9611ex_read_version(lt9611ex);
	// dev_info(lt9611ex->dev, "Current version:0x%04llx", lt9611ex->fw_version);

	// lt9611ex_reset(lt9611ex);
	// msleep(500);

	// if (fw) {
	// 	release_firmware(fw);
	// 	fw = NULL;
	// }

	// lt9611ex_unlock(lt9611ex);


	INIT_WORK(&lt9611ex->work, lt9611ex_hpd_work);

	ret = request_threaded_irq(lt9611ex->client->irq, NULL,
			 lt9611ex_irq_thread_handler,
			 IRQF_ONESHOT, "lt9611ex", lt9611ex);
	if (ret) {
		dev_err(lt9611ex->dev, "failed to request irq\n");
		goto err_disable_regulators;
	}

	lt9611ex->bridge.funcs = &lt9611ex_bridge_funcs;
	lt9611ex->bridge.of_node = lt9611ex->client->dev.of_node;
	lt9611ex->bridge.ops = DRM_BRIDGE_OP_DETECT | DRM_BRIDGE_OP_EDID | DRM_BRIDGE_OP_HPD;
	lt9611ex->bridge.type = DRM_MODE_CONNECTOR_HDMIA;

	drm_bridge_add(&lt9611ex->bridge);

	/* Attach primary DSI */
	lt9611ex->dsi0 = lt9611ex_attach_dsi(lt9611ex, lt9611ex->dsi0_node);
	if (IS_ERR(lt9611ex->dsi0)) {
		ret = PTR_ERR(lt9611ex->dsi0);
		goto err_remove_bridge;
	}

	/* Attach secondary DSI, if specified */
	if (lt9611ex->dsi2_node) {
		lt9611ex->dsi2 = lt9611ex_attach_dsi(lt9611ex, lt9611ex->dsi2_node);
		if (IS_ERR(lt9611ex->dsi2)) {
			ret = PTR_ERR(lt9611ex->dsi2);
			goto err_remove_bridge;
		}
	}

//TEST
   lt9611ex->connector_status = connector_status_connected;

	return lt9611ex_audio_init(lt9611ex->dev, lt9611ex);

// unlock_and_exit:
// 	if (fw) {
// 		release_firmware(fw);
// 		fw = NULL;
// 	}
// 	lt9611ex_unlock(lt9611ex);
// 	return ret;

err_remove_bridge:
	free_irq(lt9611ex->client->irq, lt9611ex);
	cancel_work_sync(&lt9611ex->work);
	drm_bridge_remove(&lt9611ex->bridge);

err_disable_regulators:
	regulator_bulk_disable(ARRAY_SIZE(lt9611ex->supplies), lt9611ex->supplies);
	of_node_put(lt9611ex->dsi2_node);
	of_node_put(lt9611ex->dsi0_node);

	return ret;

}

static ssize_t lt9611ex_firmware_store(struct device *dev, struct device_attribute *attr, const char *buf, size_t len)
{
	struct lt9611ex *lt9611ex = dev_get_drvdata(dev);
	int ret;

	ret = lt9611ex_firmware_update_store(lt9611ex);
	if (ret < 0)
		return ret;
	return len;
}

static ssize_t lt9611ex_firmware_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct lt9611ex *lt9611ex = dev_get_drvdata(dev);

	return sysfs_emit(buf, "0x%04llx\n", lt9611ex->fw_version);
}

static DEVICE_ATTR_RW(lt9611ex_firmware);

static struct attribute *lt9611ex_attrs[] = {
	&dev_attr_lt9611ex_firmware.attr,
	NULL,
};

static const struct attribute_group lt9611ex_attr_group = {
	.attrs = lt9611ex_attrs,
};

static const struct attribute_group *lt9611ex_attr_groups[] = {
	&lt9611ex_attr_group,
	NULL,
};

static int lt9611ex_probe(struct i2c_client *client)
{
	struct lt9611ex *lt9611ex;
	struct device *dev = &client->dev;
	int ret;

	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C)) {
		dev_err(dev, "device doesn't support I2C\n");
		return -ENODEV;
	}

	lt9611ex = devm_kzalloc(dev, sizeof(*lt9611ex), GFP_KERNEL);
	if (!lt9611ex)
		return -ENOMEM;

	lt9611ex->dev = dev;
	lt9611ex->client = client;
	mutex_init(&lt9611ex->ocm_lock);

	lt9611ex->regmap = devm_regmap_init_i2c(client, &lt9611ex_regmap_config);
	if (IS_ERR(lt9611ex->regmap)) {
		dev_err(lt9611ex->dev, "regmap i2c init failed\n");
		return PTR_ERR(lt9611ex->regmap);
	}

	ret = lt9611ex_parse_dt(dev, lt9611ex);
	if (ret) {
		dev_err(dev, "failed to parse device tree\n");
		return ret;
	}

	ret = lt9611ex_gpio_init(lt9611ex);
	if (ret < 0)
		goto err_of_put;

	ret = lt9611ex_regulator_init(lt9611ex);
	if (ret < 0)
		goto err_of_put;

	lt9611ex_assert_5v(lt9611ex);

	ret = lt9611ex_regulator_enable(lt9611ex);
	if (ret)
		goto err_of_put;

	lt9611ex_reset(lt9611ex);

	i2c_set_clientdata(client, lt9611ex);

//	kthread_obj = kthread_run(lt9611ex_main, lt9611ex, "lt9611ex_kthread");
//	if (IS_ERR(kthread_obj)) {
//		ret = PTR_ERR(kthread_obj);
//		dev_err(&client->dev, "Failed to create kernel thread:%d\n", ret);
//		kthread_obj = NULL;
//		goto err_disable_regulators;
//	}

	lt9611ex_main(lt9611ex);


	return 0;
//
//err_disable_regulators:
//	regulator_bulk_disable(ARRAY_SIZE(lt9611ex->supplies), lt9611ex->supplies);

err_of_put:
	of_node_put(lt9611ex->dsi2_node);
	of_node_put(lt9611ex->dsi0_node);
	return ret;
}


static __maybe_unused int lt9611ex_bridge_suspend(struct device *dev)
{
	struct lt9611ex *lt9611ex = dev_get_drvdata(dev);

	return lt9611ex_regulator_disable(lt9611ex);
}

static __maybe_unused int lt9611ex_bridge_resume(struct device *dev)
{
	struct lt9611ex *lt9611ex = dev_get_drvdata(dev);

	return lt9611ex_regulator_enable(lt9611ex);
}

static const struct dev_pm_ops lt9611ex_bridge_pm_ops = {
		SET_RUNTIME_PM_OPS(lt9611ex_bridge_suspend,
						lt9611ex_bridge_resume, NULL)
 };


static void lt9611ex_remove(struct i2c_client *client)
{
	struct lt9611ex *lt9611ex = i2c_get_clientdata(client);

	free_irq(client->irq, lt9611ex);
	kfree(lt9611ex->edid_buf);
	cancel_work_sync(&lt9611ex->work);
	lt9611ex_audio_exit(lt9611ex);
	drm_bridge_remove(&lt9611ex->bridge);

	mutex_destroy(&lt9611ex->ocm_lock);

	regulator_bulk_disable(ARRAY_SIZE(lt9611ex->supplies), lt9611ex->supplies);

	of_node_put(lt9611ex->dsi2_node);
	of_node_put(lt9611ex->dsi0_node);
}

static struct i2c_device_id lt9611ex_id[] = {
	{ "lontium,lt9611ex", 0 },
	{ /* sentinel */ }
};

static const struct of_device_id lt9611ex_match_table[] = {
	{ .compatible = "lontium,lt9611ex" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, lt9611ex_match_table);

static struct i2c_driver lt9611ex_driver = {
	.driver = {
		.name = "lt9611ex",
		.of_match_table = lt9611ex_match_table,
		.pm = &lt9611ex_bridge_pm_ops,
		.dev_groups = lt9611ex_attr_groups,
	},
	.probe = lt9611ex_probe,
	.remove = lt9611ex_remove,
	.id_table = lt9611ex_id,
};
module_i2c_driver(lt9611ex_driver);

MODULE_AUTHOR("TONY <syyang@lontium.com>");
MODULE_LICENSE("GPL v2");

MODULE_FIRMWARE(FW_FILE);
