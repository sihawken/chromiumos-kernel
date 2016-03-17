/*
 * ANX7688 HDMI->DP bridge driver
 *
 * Copyright (C) 2016 Google, Inc.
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

#define DEBUG 1

#include <linux/delay.h>
#include <linux/gpio.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <drm/drmP.h>
#include <drm/drm_crtc.h>

struct anx7688_platform_data {
#if 0
	struct gpio_desc *gpiod_cable_det;
#endif
};

struct anx7688 {
	struct drm_bridge bridge;
	struct i2c_client *client;
	struct anx7688_platform_data pdata;
};

static int anx7688_read(struct i2c_client *client, u8 reg, u8 *data,
			u16 data_len)
{
	int ret;
	struct i2c_msg msgs[] = {
		{
		 .addr = client->addr,
		 .flags = 0,
		 .len = 1,
		 .buf = &reg,
		 },
		{
		 .addr = client->addr,
		 .flags = I2C_M_RD,
		 .len = data_len,
		 .buf = data,
		 }
	};

	ret = i2c_transfer(client->adapter, msgs, 2);

	if (ret == 2)
		return 0;
	if (ret < 0)
		return ret;
	else
		return -EIO;
}

static inline struct anx7688 *bridge_to_anx7688(struct drm_bridge *bridge)
{
	return container_of(bridge, struct anx7688, bridge);
}

static bool anx7688_bridge_mode_fixup(struct drm_bridge *bridge,
				      const struct drm_display_mode *mode,
				      struct drm_display_mode *adjusted_mode)
{
	struct anx7688 *anx7688 = bridge_to_anx7688(bridge);
	u8 regs[2]; /* 0x85: bandwidth, 0x86: lane count */
	int totalbw;
	int ret;

	/* FIXME: Is there a way to cache these? */
	ret = anx7688_read(anx7688->client, 0x85, regs, 2);
	if (ret < 0) {
		DRM_ERROR("Failed to read bandwidth/lane count\n");
		return false;
	}

	totalbw = regs[0] * regs[1];

	if (totalbw == 0) {
		DRM_ERROR("Bandwidth/lane count are 0, not rejecting modes\n");
		return true;
	}

	dev_dbg(&anx7688->client->dev, "mode_fixup bw=%d lc=%d => %d; %d; %d\n",
		regs[0], regs[1], totalbw,
		mode->clock, mode->flags & DRM_MODE_FLAG_INTERLACE);

	if (mode->flags & DRM_MODE_FLAG_INTERLACE)
		return false;

	/* Max 4K@30 at 5.4 Ghz, 2 lanes */
	if (totalbw <= 40 && mode->clock > 262790)
		return false;

	/* Max 1200p@60 at 2.7 Ghz, 2 lanes or 5.4 Ghz, 1 lane */
	if (totalbw <= 20 && mode->clock > 154000)
		return false;

	/* Max 720p@60 at 1.62 Ghz, 2 lanes or 2.7 Ghz, 1 lane */
	if (totalbw <= 12 && mode->clock > 74250)
		return false;

	/* Max 800x600@60 at 1.62 Ghz, one lane */
	if (totalbw <= 6 && mode->clock > 40000)
		return false;

	return true;
}

static const struct drm_bridge_funcs anx7688_bridge_funcs = {
	.mode_fixup	= anx7688_bridge_mode_fixup,
};

static int anx7688_i2c_probe(struct i2c_client *client,
			     const struct i2c_device_id *id)
{
	struct anx7688 *anx7688;
	struct anx7688_platform_data *pdata;
	int ret;
	u8 buffer[4];

	anx7688 = devm_kzalloc(&client->dev, sizeof(*anx7688), GFP_KERNEL);
	if (!anx7688)
		return -ENOMEM;

	pdata = &anx7688->pdata;

#if IS_ENABLED(CONFIG_OF)
	anx7688->bridge.of_node = client->dev.of_node;
#endif

	anx7688->client = client;
	i2c_set_clientdata(client, anx7688);

	ret = anx7688_read(client, 0x00, buffer, 4);
	if (ret) {
		DRM_ERROR("Failed to read chip vendor/device id\n");
		return ret;
	}

	if (buffer[0] != 0x29 || buffer[1] != 0x1f ||
	    buffer[2] != 0x88 || buffer[3] != 0x76) {
		DRM_ERROR("Invalid vendor/device id %02x%02x/%02x%02x\n",
			buffer[1], buffer[0], buffer[3], buffer[2]);
		return -ENODEV;
	}

	ret = anx7688_read(client, 0x80, buffer, 2);
	if (ret) {
		DRM_ERROR("Failed to read firmware version\n");
		return ret;
	}
	pr_info("ANX7688 firwmare version %02x%02x\n", buffer[0], buffer[1]);

	if (buffer[0] != 0x00 || buffer[1] != 0x85) {
		DRM_ERROR("Invalid firmware version %02x%02x\n",
			  buffer[0], buffer[1]);
		return -ENODEV;
	}

#if 0
	pdata->gpiod_cable_det = devm_gpiod_get(&client->dev,
						"cable-det", GPIOD_IN);
	if (IS_ERR(pdata->gpiod_cable_det))
		return PTR_ERR(pdata->gpiod_cable_det);
#endif

	anx7688->bridge.funcs = &anx7688_bridge_funcs;
	ret = drm_bridge_add(&anx7688->bridge);
	if (ret < 0) {
		DRM_ERROR("Failed to add drm bridge\n");
		goto err_i2c;
	}

	return 0;

err_i2c:
	return ret;
}

static int anx7688_i2c_remove(struct i2c_client *client)
{
	struct anx7688 *anx7688 = i2c_get_clientdata(client);

	drm_bridge_remove(&anx7688->bridge);

	return 0;
}

static const struct i2c_device_id anx7688_id[] = {
	{"anx7688", 0},
	{ /* sentinel */ }
};

MODULE_DEVICE_TABLE(i2c, anx7688_id);

#if IS_ENABLED(CONFIG_OF)
static const struct of_device_id anx7688_match_table[] = {
	{.compatible = "analogix,anx7688",},
	{ /* sentinel */ },
};
MODULE_DEVICE_TABLE(of, anx7688_match_table);
#endif

static struct i2c_driver anx7688_driver = {
	.driver = {
		   .name = "anx7688",
		   .of_match_table = of_match_ptr(anx7688_match_table),
		  },
	.probe = anx7688_i2c_probe,
	.remove = anx7688_i2c_remove,
	.id_table = anx7688_id,
};

module_i2c_driver(anx7688_driver);

MODULE_DESCRIPTION("ANX7688 SlimPort Transmitter driver");
MODULE_AUTHOR("Nicolas Boichat <drinkcat@chromium.org>");
MODULE_LICENSE("GPL v2");
