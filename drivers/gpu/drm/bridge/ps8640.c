/*
 * Copyright (c) 2014 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/i2c.h>
#include <linux/gpio.h>
#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/of_graph.h>
#include <linux/regulator/consumer.h>

#include <drm/drmP.h>
#include <drm/drm_crtc_helper.h>
#include <drm/drm_crtc.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_panel.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_edid.h>

#define PAGE2_GPIO_L	0xa6
#define PAGE2_GPIO_H	0xa7
#define PS_GPIO9	BIT(1)

#define PAGE4_REV_L	0xf0
#define PAGE4_REV_H	0xf1
#define PAGE4_CHIP_L	0xf2
#define PAGE4_CHIP_H	0xf3

/* Firmware */
#define SPI_RETRY_CNT	5
#define PS_FW_NAME		"edp_bridge_ps8640_v8.bin"

#define bridge_to_ps8640(e)	container_of(e, struct ps8640, bridge)
#define connector_to_ps8640(e)	container_of(e, struct ps8640, connector)

struct ps8640_info {
	u8 family_id;
	u8 variant_id;
	u16 version;
};

struct ps8640 {
	struct drm_connector connector;
	struct drm_bridge bridge;
	struct i2c_client *client;
	struct ps8640_driver_data *driver_data;
	struct regulator *pwr_1v2_supply;
	struct regulator *pwr_3v3_supply;
	struct drm_panel *panel;
	struct gpio_desc *gpio_rst_n;
	struct gpio_desc *gpio_pwr_n;
	struct gpio_desc *gpio_mode_sel_n;
	void *edid;
	u16 base_reg;
	bool enabled;

	/* firmware file name */
	bool in_fw_update;
	char *fw_file;
	struct ps8640_info info;
};

static int ps8640_regr(struct i2c_client *client, u16 i2c_addr,
		       u8 reg, u8 *value)
{
	int ret;

	client->addr = i2c_addr;

	ret = i2c_master_send(client, &reg, 1);
	if (ret <= 0) {
		DRM_ERROR("Failed to send i2c command, ret=%d\n", ret);
		return ret;
	}

	ret = i2c_master_recv(client, value, 1);
	if (ret <= 0) {
		DRM_ERROR("Failed to recv i2c data, ret=%d\n", ret);
		return ret;
	}

	return 0;
}

u8 ps8640_regr_rval(struct i2c_client *client, u16 i2c_addr, u8 reg)
{
	u8 val;

	ps8640_regr(client, i2c_addr, reg, &val);
	return val;
}

static int ps8640_regw(struct i2c_client *client, u16 i2c_addr,
		       u8 reg, u8 value)
{
	int ret;
	char buf[2];

	client->addr = i2c_addr;

	buf[0] = reg;
	buf[1] = value;
	ret = i2c_master_send(client, buf, ARRAY_SIZE(buf));
	if (ret <= 0) {
		DRM_ERROR("Failed to send i2c command, ret=%d\n", ret);
		return ret;
	}

	return 0;
}

int ps8640_read_bytes(struct i2c_client *client, u16 i2c_addr, u8 reg, u8 *buf,
		      int len)
{
	int ret;

	client->addr = i2c_addr;

	ret = i2c_master_send(client, &reg, 1);
	if (ret <= 0) {
		DRM_ERROR("Failed to send i2c command, ret=%d\n", ret);
		return ret;
	}

	ret = i2c_master_recv(client, buf, len);
	if (ret <= 0) {
		DRM_ERROR("Failed to recv i2c data, ret=%d\n", ret);
		return ret;
	}

	return 0;
}

static int ps8640_check_valid_id(struct ps8640 *ps_bridge)
{
	struct i2c_client *client = ps_bridge->client;
	u8 rev_id_low, rev_id_high, chip_id_low, chip_id_high;
	int retry_cnt = 0;

	do {
		ps8640_regr(client, ps_bridge->base_reg + 4, PAGE4_CHIP_H,
			    &chip_id_high);
		if (chip_id_high != 0x30)
			DRM_INFO("chip_id_high = 0x%x\n", chip_id_high);
	} while ((retry_cnt++ < 2) && (chip_id_high != 0x30));

	ps8640_regr(client, ps_bridge->base_reg + 4, PAGE4_REV_L, &rev_id_low);
	ps8640_regr(client, ps_bridge->base_reg + 4, PAGE4_REV_H, &rev_id_high);
	ps8640_regr(client, ps_bridge->base_reg + 4, PAGE4_CHIP_L,
		    &chip_id_low);

	if ((rev_id_low == 0x00) && (rev_id_high == 0x0a) &&
	    (chip_id_low == 0x00) && (chip_id_high == 0x30))
		return 1;

	return 0;
}

static void ps8640_show_mcu_fw_version(struct ps8640 *ps_bridge)
{
	struct i2c_client *client = ps_bridge->client;
	u8 major_ver, minor_ver;

	ps8640_regr(client, ps_bridge->base_reg + 5, 0x4, &major_ver);
	ps8640_regr(client, ps_bridge->base_reg + 5, 0x5, &minor_ver);
	ps_bridge->info.version = (major_ver << 8) | minor_ver;

	DRM_INFO_ONCE("ps8640 rom fw version %d.%d\n", major_ver, minor_ver);
}

static int ps8640_bdg_enable(struct ps8640 *ps_bridge)
{
	struct i2c_client *client = ps_bridge->client;

	if (ps8640_check_valid_id(ps_bridge)) {
		ps8640_regw(client, ps_bridge->base_reg + 3, 0xfe, 0x13);
		ps8640_regw(client, ps_bridge->base_reg + 3, 0xff, 0x18);
		ps8640_regw(client, ps_bridge->base_reg + 3, 0xfe, 0x13);
		ps8640_regw(client, ps_bridge->base_reg + 3, 0xff, 0x1c);

		return 0;
	}

	return -1;
}

static void ps8640_prepare(struct ps8640 *ps_bridge)
{
	struct i2c_client *client = ps_bridge->client;
	int err, retry_cnt = 0;
	u8 set_vdo_done;

	if (ps_bridge->in_fw_update)
		return;

	if (ps_bridge->enabled)
		return;

	if (drm_panel_prepare(ps_bridge->panel)) {
		DRM_ERROR("failed to prepare panel\n");
		return;
	}

	err = regulator_enable(ps_bridge->pwr_1v2_supply);
	if (err < 0) {
		DRM_ERROR("failed to enable pwr_1v2_supply: %d\n", err);
		return;
	}

	err = regulator_enable(ps_bridge->pwr_3v3_supply);
	if (err < 0) {
		DRM_ERROR("failed to enable pwr_3v3_supply: %d\n", err);
		return;
	}

	gpiod_set_value(ps_bridge->gpio_pwr_n, 1);
	gpiod_set_value(ps_bridge->gpio_rst_n, 0);
	usleep_range(500, 700);
	gpiod_set_value(ps_bridge->gpio_rst_n, 1);

	do {
		msleep(20);
		ps8640_regr(client, ps_bridge->base_reg + 2, PAGE2_GPIO_H,
			    &set_vdo_done);
	} while ((retry_cnt++ < 70) && ((set_vdo_done & PS_GPIO9) != PS_GPIO9));

	ps8640_show_mcu_fw_version(ps_bridge);
	ps_bridge->enabled = true;
}

static void ps8640_pre_enable(struct drm_bridge *bridge)
{
	struct ps8640 *ps_bridge = bridge_to_ps8640(bridge);

	ps8640_prepare(ps_bridge);
}

static void ps8640_enable(struct drm_bridge *bridge)
{
	struct ps8640 *ps_bridge = bridge_to_ps8640(bridge);

	ps8640_bdg_enable(ps_bridge);

	if (drm_panel_enable(ps_bridge->panel)) {
		DRM_ERROR("failed to enable panel\n");
		return;
	}
}

static void ps8640_disable(struct drm_bridge *bridge)
{
	struct ps8640 *ps_bridge = bridge_to_ps8640(bridge);

	if (ps_bridge->in_fw_update)
		return;

	if (!ps_bridge->enabled)
		return;

	ps_bridge->enabled = false;

	if (drm_panel_disable(ps_bridge->panel)) {
		DRM_ERROR("failed to disable panel\n");
		return;
	}

	regulator_disable(ps_bridge->pwr_1v2_supply);
	regulator_disable(ps_bridge->pwr_3v3_supply);
	gpiod_set_value(ps_bridge->gpio_rst_n, 0);
	gpiod_set_value(ps_bridge->gpio_pwr_n, 0);
}

static void ps8640_post_disable(struct drm_bridge *bridge)
{
	struct ps8640 *ps_bridge = bridge_to_ps8640(bridge);

	if (drm_panel_unprepare(ps_bridge->panel)) {
		DRM_ERROR("failed to unprepare panel\n");
		return;
	}
}

static int ps8640_get_modes(struct drm_connector *connector)
{
	struct ps8640 *ps_bridge = connector_to_ps8640(connector);
	struct i2c_client *client = ps_bridge->client;

	ps8640_prepare(ps_bridge);
	ps8640_regw(client, ps_bridge->base_reg + 2, 0xea, 0xd0);

	return drm_panel_get_modes(ps_bridge->panel);
}

static struct drm_encoder *ps8640_best_encoder(struct drm_connector *connector)
{
	struct ps8640 *ps_bridge;

	ps_bridge = connector_to_ps8640(connector);
	return ps_bridge->bridge.encoder;
}

static const struct drm_connector_helper_funcs
	ps8640_connector_helper_funcs = {
	.get_modes = ps8640_get_modes,
	.best_encoder = ps8640_best_encoder,
};

static enum drm_connector_status ps8640_detect(struct drm_connector *connector,
					       bool force)
{
	return connector_status_connected;
}

static void ps8640_connector_destroy(struct drm_connector *connector)
{
	drm_connector_unregister(connector);
	drm_connector_cleanup(connector);
}

static const struct drm_connector_funcs ps8640_connector_funcs = {
	.dpms = drm_atomic_helper_connector_dpms,
	.fill_modes = drm_helper_probe_single_connector_modes,
	.detect = ps8640_detect,
	.destroy = ps8640_connector_destroy,
	.reset = drm_atomic_helper_connector_reset,
	.atomic_duplicate_state = drm_atomic_helper_connector_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_connector_destroy_state,
};

int ps8640_bridge_attach(struct drm_bridge *bridge)
{
	struct ps8640 *ps_bridge = bridge_to_ps8640(bridge);
	int ret;

	if (!bridge->encoder) {
		DRM_ERROR("Parent encoder object not found");
		return -ENODEV;
	}

	ret = drm_connector_init(bridge->dev, &ps_bridge->connector,
				 &ps8640_connector_funcs,
				 DRM_MODE_CONNECTOR_eDP);

	if (ret) {
		DRM_ERROR("Failed to initialize connector with drm\n");
		return ret;
	}

	drm_connector_helper_add(&ps_bridge->connector,
				 &ps8640_connector_helper_funcs);
	drm_connector_register(&ps_bridge->connector);

	ps_bridge->connector.dpms = DRM_MODE_DPMS_ON;
	drm_mode_connector_attach_encoder(&ps_bridge->connector,
					  bridge->encoder);

	if (ps_bridge->panel)
		drm_panel_attach(ps_bridge->panel, &ps_bridge->connector);

	return ret;
}

static bool ps8640_bridge_mode_fixup(struct drm_bridge *bridge,
				     const struct drm_display_mode *mode,
				     struct drm_display_mode *adjusted_mode)
{
	return true;
}

static const struct drm_bridge_funcs ps8640_bridge_funcs = {
	.attach = ps8640_bridge_attach,
	.mode_fixup = ps8640_bridge_mode_fixup,
	.disable = ps8640_disable,
	.post_disable = ps8640_post_disable,
	.pre_enable = ps8640_pre_enable,
	.enable = ps8640_enable,
};

static ssize_t ps8640_fw_file_show(struct device *dev,
				   struct device_attribute *attr, char *buf)
{
	struct ps8640 *data = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "%s\n", data->fw_file);
}

static int ps8640_update_file_name(struct device *dev, char **file_name,
				   const char *buf, size_t count)
{
	char *new_file_name;

	/* Simple sanity check */
	if (count > 64) {
		dev_warn(dev, "File name too long\n");
		return -EINVAL;
	}

	new_file_name = devm_kmalloc(dev, count + 1, GFP_KERNEL);
	if (!new_file_name)
		return -ENOMEM;

	memcpy(new_file_name, buf, count + 1);

	/* Echo into the sysfs entry may append newline at the end of buf */
	if (new_file_name[count - 1] == '\n')
		count--;

	new_file_name[count] = '\0';

	if (*file_name)
		devm_kfree(dev, *file_name);

	*file_name = new_file_name;

	return 0;
}

static ssize_t ps8640_fw_file_store(struct device *dev,
				    struct device_attribute *attr,
				    const char *buf, size_t count)
{
	struct ps8640 *data = dev_get_drvdata(dev);
	int ret;

	ret = ps8640_update_file_name(dev, &data->fw_file, buf, count);
	if (ret)
		return ret;

	return count;
}

/* Firmware Version is returned as Major.Minor.Build */
static ssize_t ps8640_fw_version_show(struct device *dev,
				      struct device_attribute *attr, char *buf)
{
	struct ps8640 *data = dev_get_drvdata(dev);
	struct ps8640_info *info = &data->info;

	return scnprintf(buf, PAGE_SIZE, "%u.%u\n", info->version >> 8,
			 info->version & 0xff);
}

/* Hardware Version is returned as FamilyID.VariantID */
static ssize_t ps8640_hw_version_show(struct device *dev,
				      struct device_attribute *attr, char *buf)
{
	struct ps8640 *data = dev_get_drvdata(dev);
	struct ps8640_info *info = &data->info;

	return scnprintf(buf, PAGE_SIZE, "ps%u.%u\n", info->family_id,
			 info->variant_id);
}

static bool ps8640_in_bootloader(struct ps8640 *data)
{
	return data->in_fw_update;
}

void ps8640_spi_dl_mode(struct ps8640 *ps_bridge)
{
	struct i2c_client *client = ps_bridge->client;
	u8 page2_address = ps_bridge->base_reg + 2;

	/* switch ps8640 mode to spi dl mode */
	gpiod_set_value(ps_bridge->gpio_mode_sel_n, 0);

	ps8640_regw(client, page2_address, 0xbc, 0xc0);
	/* stop MPU */
	ps8640_regw(client, page2_address, 0xbc, 0x40);
	/* set WP pin2high */
	ps8640_regw(client, page2_address, 0xb0, 0xc0);
	/*  Write-Disable */
	ps8640_regw(client, page2_address, 0x90, 0x04);
	ps8640_regw(client, page2_address, 0x92, 0x00);
	ps8640_regw(client, page2_address, 0x93, 0x05);
	/*  set WP pin2low */
	ps8640_regw(client, page2_address, 0xb0, 0x80);
}

void ps8640_rom_erase(struct ps8640 *ps_bridge)
{
	struct i2c_client *client = ps_bridge->client;
	u16 page2_address = ps_bridge->base_reg + 2;
	u8 spi_rdy_st, spi_cmd_done, spi_erase_done;
	int retry_cnt = 0;
	int wait_erase_cnt = 0;

	ps8640_regw(client, page2_address, 0xb0, 0xc0);
	/*	Enable-Write-Status-Register */
	ps8640_regw(client, page2_address, 0x90, 0x06);
	ps8640_regw(client, page2_address, 0x92, 0x00);
	ps8640_regw(client, page2_address, 0x93, 0x05);
	ps8640_regw(client, page2_address, 0xb0, 0x80);

	/* disable all protection */
	ps8640_regw(client, page2_address, 0xb0, 0xc0);
	/* Write-Status-Register */
	ps8640_regw(client, page2_address, 0x90, 0x01);
	/* Status Register */
	ps8640_regw(client, page2_address, 0x90, 0x00);
	ps8640_regw(client, page2_address, 0x92, 0x01);
	ps8640_regw(client, page2_address, 0x93, 0x05);
	ps8640_regw(client, page2_address, 0xb0, 0x80);

	/* wait for SPI module ready */
	do {
		ps8640_regr(client, page2_address, 0x9e, &spi_rdy_st);
		msleep(20);

		if (retry_cnt == SPI_RETRY_CNT)
			goto wait_spi_ready_timeout;
	} while ((retry_cnt++ < SPI_RETRY_CNT) && (spi_rdy_st & 0x0c) == 0x0c);

	do {
		/*  0x05 RDSR; command of flash */
		ps8640_regw(client, page2_address, 0x90, 0x05);
		/*  command length */
		ps8640_regw(client, page2_address, 0x92, 0x00);
		/*  trigger read */
		ps8640_regw(client, page2_address, 0x93, 0x01);
		/*  wait for SPI command done */
		retry_cnt = 0;
		do {
			ps8640_regr(client, page2_address, 0x93, &spi_cmd_done);
			msleep(20);

			if (retry_cnt == SPI_RETRY_CNT)
				goto wait_spi_ready_timeout;
		} while ((retry_cnt++ < SPI_RETRY_CNT) &&
			 ((spi_cmd_done & 0x01) == 0x01));
	} while (ps8640_regr_rval(client, page2_address, 0x91) & 0x01);

	/* enable PS8640 mapping function */
	ps8640_regw(client, page2_address, 0xb0, 0xc0);
	ps8640_regw(client, page2_address, 0xda, 0xaa);
	ps8640_regw(client, page2_address, 0xda, 0x55);
	ps8640_regw(client, page2_address, 0xda, 0x50);
	ps8640_regw(client, page2_address, 0xda, 0x41);
	ps8640_regw(client, page2_address, 0xda, 0x52);
	ps8640_regw(client, page2_address, 0xda, 0x44);

	/* write enable */
	ps8640_regw(client, page2_address, 0xb0, 0xc0);
	/*  Write-Enable command */
	ps8640_regw(client, page2_address, 0x90, 0x06);
	ps8640_regw(client, page2_address, 0x92, 0x00);
	ps8640_regw(client, page2_address, 0x93, 0x05);
	ps8640_regw(client, page2_address, 0xb0, 0x80);

	/* chip erase (Below function can be replaced by Block erase) */
	ps8640_regw(client, page2_address, 0xb0, 0xc0);
	/* chip erase command */
	ps8640_regw(client, page2_address, 0x90, 0xC7);
	ps8640_regw(client, page2_address, 0x92, 0x00);
	ps8640_regw(client, page2_address, 0x93, 0x05);

	/* wait for SPI interface ready */
	retry_cnt = 0;
	do {
		ps8640_regr(client, page2_address, 0x9e, &spi_rdy_st);
		msleep(20);

		if (retry_cnt == SPI_RETRY_CNT)
			goto wait_spi_ready_timeout;
	} while ((retry_cnt++ < SPI_RETRY_CNT) && (spi_rdy_st & 0x0c) == 0x0c);

	/* wait for SPI ROM until not busy */
	do {
		/*  0x05 RDSR; Read-Status-Register */
		ps8640_regw(client, page2_address, 0x90, 0x05);
		/*  command length */
		ps8640_regw(client, page2_address, 0x92, 0x00);
		/*  trigger read */
		ps8640_regw(client, page2_address, 0x93, 0x01);
		/*  wait for SPI command done */
		retry_cnt = 0;
		do {
			ps8640_regr(client, page2_address, 0x93, &spi_cmd_done);
			msleep(20);
			if (retry_cnt == SPI_RETRY_CNT)
				goto wait_spi_ready_timeout;
		} while ((retry_cnt++ < SPI_RETRY_CNT) &&
			 ((spi_cmd_done & 0x01) == 0x01));

		ps8640_regr(client, page2_address, 0x91, &spi_erase_done);
	} while ((wait_erase_cnt++ < SPI_RETRY_CNT) && (spi_erase_done & 0x01));

	ps8640_regw(client, page2_address, 0xb0, 0x80);
	return;

wait_spi_ready_timeout:
	dev_err(&client->dev, "wait spi cmd err\n");
}

int ps8640_write_rom(struct ps8640 *ps_bridge, const struct firmware *fw)
{
	struct i2c_client *client = ps_bridge->client;
	struct device *dev = &client->dev;
	u16 page2_address = ps_bridge->base_reg + 2;
	u16 page7_address = ps_bridge->base_reg + 7;
	unsigned int i, pos = 0;
	u8 progress_cnt;

	ps8640_regw(client, page2_address, 0x82, 0x20);
	msleep(100);
	ps8640_regw(client, page2_address, 0x82, 0x00);

	while (pos < fw->size) {
		ps8640_regw(client, page2_address, 0x8e,
			    ((pos + 0x2000) >> 8) & 0xFF);
		ps8640_regw(client, page2_address, 0x8f,
			    ((pos + 0x2000) >> 16) & 0xFF);
		for (i = 0; i < 256; i++) {
			ps8640_regw(client, page7_address, i,
				    fw->data[pos + i]);
		}
		pos += 256;

		if (progress_cnt != (pos * 100) / fw->size) {
			progress_cnt = (pos * 100) / fw->size;
			dev_info(dev, "fw update progress percent %d\n",
				 progress_cnt);
		}
	}
	return 0;
}

int ps8640_spi_normal_mode(struct ps8640 *ps_bridge)
{
	struct i2c_client *client = ps_bridge->client;
	u16 page2_address = ps_bridge->base_reg + 2;
	u8 spi_rdy_st, spi_cmd_done, spi_erase_done;
	int retry_cnt = 0;
	int wait_erase_cnt = 0;

	/* write enable */
	ps8640_regw(client, page2_address, 0xb0, 0xc0);
	/*  Enable-Write-Status-Register */
	ps8640_regw(client, page2_address, 0x90, 0x06);
	ps8640_regw(client, page2_address, 0x92, 0x00);
	ps8640_regw(client, page2_address, 0x93, 0x05);
	ps8640_regw(client, page2_address, 0xb0, 0x80);
	/* enable write register protection */
	ps8640_regw(client, page2_address, 0xb0, 0xc0);
	/* write status register value */
	ps8640_regw(client, page2_address, 0x90, 0x01);
	/* protect BPL/BP0/BP1 */
	ps8640_regw(client, page2_address, 0x90, 0x8c);
	ps8640_regw(client, page2_address, 0x92, 0x01);
	ps8640_regw(client, page2_address, 0x93, 0x05);
	ps8640_regw(client, page2_address, 0xb0, 0x80);

	/* wait for SPI module ready */
	do {
		ps8640_regr(client, page2_address, 0x9e, &spi_rdy_st);
		msleep(20);

		if (retry_cnt == SPI_RETRY_CNT)
			goto wait_spi_ready_timeout;
	} while ((retry_cnt++ < SPI_RETRY_CNT) && (spi_rdy_st & 0x0c) == 0x0c);

	do {
		/*  0x05 RDSR; command of flash */
		ps8640_regw(client, page2_address, 0x90, 0x05);
		/*  command length */
		ps8640_regw(client, page2_address, 0x92, 0x00);
		/*  trigger read */
		ps8640_regw(client, page2_address, 0x93, 0x01);

		retry_cnt = 0;
		do {
			ps8640_regr(client, page2_address, 0x93, &spi_cmd_done);
			msleep(20);
			if (retry_cnt == SPI_RETRY_CNT)
				goto wait_spi_ready_timeout;
		} while ((retry_cnt++ < SPI_RETRY_CNT) &&
			 ((spi_cmd_done & 0x01) == 0x01));

		/*  wait for SPI command done */
		ps8640_regr(client, page2_address, 0x91, &spi_erase_done);
	} while ((wait_erase_cnt++ < SPI_RETRY_CNT) && (spi_erase_done & 0x01));
     /* disable PS8640 mapping function */
	ps8640_regw(client, page2_address, 0xda, 0x00);

	gpiod_set_value(ps_bridge->gpio_mode_sel_n, 1);
	return 0;

wait_spi_ready_timeout:
		dev_err(&client->dev, "wait spi cmd err\n");
		return -EIO;
}

static int ps8640_enter_bl(struct ps8640 *data)
{
	data->in_fw_update = true;
	ps8640_spi_dl_mode(data);
	ps8640_rom_erase(data);
	return 0;
}

static void ps8640_exit_bl(struct ps8640 *data, const struct firmware *fw)
{
	data->in_fw_update = false;
	ps8640_spi_normal_mode(data);
}

static int ps8640_load_fw(struct ps8640 *data, const struct firmware *fw)
{
	struct i2c_client *client = data->client;
	struct device *dev = &client->dev;
	int ret;

	if (!ps8640_in_bootloader(data)) {
		ret = ps8640_enter_bl(data);
		if (ret) {
			dev_err(dev, "Failed to enter bootloader, %d.\n", ret);
			goto out;
		}
	}

	ps8640_write_rom(data, fw);
	ps8640_exit_bl(data, fw);
	return 0;

out:
	/* Device exits bl mode to app mode only if successful */
	ps8640_exit_bl(data, fw);
	return -EIO;
}

static ssize_t ps8640_update_fw_store(struct device *dev,
				      struct device_attribute *attr,
				      const char *buf, size_t count)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct ps8640 *data = i2c_get_clientdata(client);
	const struct firmware *fw;
	int error;

	error = request_firmware(&fw, data->fw_file, dev);
	if (error) {
		dev_err(dev, "Unable to open firmware %s: %d\n",
			data->fw_file, error);
		return error;
	}

	dev_info(dev, "jitao test fw.size = %zd\n", fw->size);

	error = ps8640_load_fw(data, fw);
	if (error)
		dev_err(dev, "The firmware update failed(%d)\n", error);
	else
		dev_info(dev, "The firmware update succeeded\n");

	release_firmware(fw);
	return error ?: count;
}

static DEVICE_ATTR(fw_file, S_IRUGO | S_IWUSR, ps8640_fw_file_show,
		   ps8640_fw_file_store);
static DEVICE_ATTR(fw_version, S_IRUGO, ps8640_fw_version_show, NULL);
static DEVICE_ATTR(hw_version, S_IRUGO, ps8640_hw_version_show, NULL);
static DEVICE_ATTR(update_fw, S_IWUSR, NULL, ps8640_update_fw_store);

static struct attribute *ps8640_attrs[] = {
	&dev_attr_fw_file.attr,
	&dev_attr_fw_version.attr,
	&dev_attr_hw_version.attr,
	&dev_attr_update_fw.attr,
	NULL
};

static const struct attribute_group ps8640_attr_group = {
	.attrs = ps8640_attrs,
};

static void ps8640_remove_sysfs_group(void *data)
{
	struct ps8640 *ps_bridge = data;

	sysfs_remove_group(&ps_bridge->client->dev.kobj, &ps8640_attr_group);
}

/* for fireware update end */

static int ps8640_probe(struct i2c_client *client,
			const struct i2c_device_id *id)
{
	struct device *dev = &client->dev;
	struct ps8640 *ps_bridge;
	struct device_node *np = dev->of_node;
	struct device_node *in_ep, *out_ep;
	struct device_node *panel_node = NULL;
	int ret, size;
	u32 temp_reg;
	const u8 *edidp;

	ps_bridge = devm_kzalloc(dev, sizeof(*ps_bridge), GFP_KERNEL);
	if (!ps_bridge)
		return -ENOMEM;

	in_ep = of_graph_get_next_endpoint(np, NULL);
	if (in_ep) {
		out_ep = of_graph_get_next_endpoint(np, in_ep);
		of_node_put(in_ep);
		if (out_ep) {
			panel_node = of_graph_get_remote_port_parent(out_ep);
			of_node_put(out_ep);
		}
	}
	if (panel_node) {
		ps_bridge->panel = of_drm_find_panel(panel_node);
		of_node_put(panel_node);
		if (!ps_bridge->panel)
			return -EPROBE_DEFER;
	}

	ps_bridge->client = client;

	edidp = of_get_property(np, "edid", &size);

	if (edidp)
		ps_bridge->edid = devm_kmemdup(&client->dev, edidp, size,
					       GFP_KERNEL);

	ps_bridge->pwr_3v3_supply = devm_regulator_get(dev, "ps8640-3v3");
	if (IS_ERR(ps_bridge->pwr_3v3_supply)) {
		dev_err(dev, "cannot get ps_bridge->pwr_3v3_supply\n");
		return PTR_ERR(ps_bridge->pwr_3v3_supply);
	}

	ps_bridge->pwr_1v2_supply = devm_regulator_get(dev, "ps8640-1v2");
	if (IS_ERR(ps_bridge->pwr_1v2_supply)) {
		dev_err(dev, "cannot get ps_bridge->pwr_1v2_supply\n");
		return PTR_ERR(ps_bridge->pwr_1v2_supply);
	}

	ps_bridge->gpio_mode_sel_n = devm_gpiod_get(&client->dev, "mode-sel");
	if (IS_ERR(ps_bridge->gpio_mode_sel_n)) {
		ret = PTR_ERR(ps_bridge->gpio_mode_sel_n);
		DRM_ERROR("cannot get gpio_mode_sel_n %d\n", ret);
		return ret;
	}

	ret = gpiod_direction_output(ps_bridge->gpio_mode_sel_n, 1);
	if (ret) {
		DRM_ERROR("cannot configure gpio_mode_sel_n\n");
		return ret;
	}

	ps_bridge->gpio_pwr_n = devm_gpiod_get(&client->dev, "power");
	if (IS_ERR(ps_bridge->gpio_pwr_n)) {
		ret = PTR_ERR(ps_bridge->gpio_pwr_n);
		DRM_ERROR("cannot get gpio_pwr_n %d\n", ret);
		return ret;
	}

	ret = gpiod_direction_output(ps_bridge->gpio_pwr_n, 1);
	if (ret) {
		DRM_ERROR("cannot configure gpio_pwr_n\n");
		return ret;
	}

	ps_bridge->gpio_rst_n = devm_gpiod_get(&client->dev, "reset");
	if (IS_ERR(ps_bridge->gpio_rst_n)) {
		ret = PTR_ERR(ps_bridge->gpio_rst_n);
		DRM_ERROR("cannot get gpio_rst_n %d\n", ret);
		return ret;
	}

	ret = gpiod_direction_output(ps_bridge->gpio_rst_n, 1);
	if (ret) {
		DRM_ERROR("cannot configure gpio_rst_n\n");
		return ret;
	}

	ret = of_property_read_u32(dev->of_node, "reg", &temp_reg);
	if (ret) {
		DRM_ERROR("Can't read base_reg value\n");
		return ret;
	}
	ps_bridge->base_reg = temp_reg;

	ps_bridge->bridge.funcs = &ps8640_bridge_funcs;
	ps_bridge->bridge.of_node = dev->of_node;
	ret = drm_bridge_add(&ps_bridge->bridge);
	if (ret) {
		DRM_ERROR("Failed to add bridge\n");
		return ret;
	}

	ret = ps8640_update_file_name(&client->dev, &ps_bridge->fw_file,
				      PS_FW_NAME, strlen(PS_FW_NAME));
	if (ret)
		return ret;

	i2c_set_clientdata(client, ps_bridge);

	ret = sysfs_create_group(&client->dev.kobj, &ps8640_attr_group);
	if (ret) {
		dev_err(dev, "failed to create sysfs entries: %d\n", ret);
		return ret;
	}

	ret = devm_add_action(dev, ps8640_remove_sysfs_group, ps_bridge);
	if (ret) {
		ps8640_remove_sysfs_group(ps_bridge);
		dev_err(dev, "failed to add sysfs cleanup action: %d\n", ret);
		return ret;
	}

	return 0;
}

static int ps8640_remove(struct i2c_client *client)
{
	struct ps8640 *ps_bridge = i2c_get_clientdata(client);

	drm_bridge_remove(&ps_bridge->bridge);

	return 0;
}

static const struct i2c_device_id ps8640_i2c_table[] = {
	{"parade,ps8640", 0},
	{},
};
MODULE_DEVICE_TABLE(i2c, ps8640_i2c_table);

static const struct of_device_id ps8640_match[] = {
	{ .compatible = "parade,ps8640" },
	{},
};
MODULE_DEVICE_TABLE(of, ps8640_match);

static struct i2c_driver ps8640_driver = {
	.id_table = ps8640_i2c_table,
	.probe = ps8640_probe,
	.remove = ps8640_remove,
	.driver = {
		.name = "parade,ps8640",
		.owner = THIS_MODULE,
		.of_match_table = ps8640_match,
	},
};
module_i2c_driver(ps8640_driver);

MODULE_AUTHOR("Jitao Shi <jitao.shi@mediatek.com>");
MODULE_AUTHOR("CK Hu <ck.hu@mediatek.com>");
MODULE_DESCRIPTION("PARADE ps8640 DSI-eDP converter driver");
MODULE_LICENSE("GPL v2");
