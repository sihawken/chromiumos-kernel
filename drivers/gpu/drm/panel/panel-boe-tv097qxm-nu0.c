/*
 * Copyright (c) 2015 MediaTek Inc.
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

#include <linux/backlight.h>
#include <drm/drmP.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_panel.h>

#include <linux/gpio/consumer.h>
#include <linux/regulator/consumer.h>

#include <video/mipi_display.h>
#include <video/of_videomode.h>
#include <video/videomode.h>

#include <linux/backlight.h>
#include <linux/module.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/regulator/consumer.h>

//#define PANEL_SUPPORT_READBACK	/* option function to read data from some panel address*/

struct boe {
	struct device *dev;
	struct drm_panel panel;
	struct backlight_device *backlight;
	struct regulator_bulk_data supplies[3];
	struct regulator *avdd;
	struct regulator *avee;
	struct regulator *vddio;
	struct gpio_desc *reset_gpio;
	u32 power_on_delay;
	u32 reset_delay;
	u32 init_delay;

	u8 version;
	u8 id;
	bool prepared;
	bool enabled;

	int error;
};

#define boe_dcs_write_seq(ctx, seq...) \
({\
	const u8 d[] = { seq };\
	BUILD_BUG_ON_MSG(ARRAY_SIZE(d) > 64, "DCS sequence too big for stack");\
	boe_dcs_write(ctx, d, ARRAY_SIZE(d));\
})

#define boe_dcs_write_seq_static(ctx, seq...) \
({\
	static const u8 d[] = { seq };\
	boe_dcs_write(ctx, d, ARRAY_SIZE(d));\
})

static inline struct boe *panel_to_boe(struct drm_panel *panel)
{
	return container_of(panel, struct boe, panel);
}

static int boe_clear_error(struct boe *ctx)
{
	int ret = ctx->error;

	ctx->error = 0;
	return ret;
}

#ifdef PANEL_SUPPORT_READBACK
static int boe_dcs_read(struct boe *ctx, u8 cmd, void *data, size_t len)
{
	struct mipi_dsi_device *dsi = to_mipi_dsi_device(ctx->dev);
	ssize_t ret;

	if (ctx->error < 0)
		return 0;

	ret = mipi_dsi_dcs_read(dsi, cmd, data, len);
	if (ret < 0) {
		dev_err(ctx->dev, "error %d reading dcs seq:(%#x)\n", ret, cmd);
		ctx->error = ret;
	}

	return ret;
}

static void boe_panel_get_data(struct boe *ctx)
{
	u8 buffer[3] = {0};
	static int ret;

	if (0 == ret) {
		ret = boe_dcs_read(ctx,  0x0A, buffer, 1);
		dev_info(ctx->dev, "return %d data(0x%08x) to dsi engine\n",
			 ret, buffer[0] | (buffer[1] << 8));
	}
}
#endif

static void boe_dcs_write(struct boe *ctx, const void *data, size_t len)
{
	struct mipi_dsi_device *dsi = to_mipi_dsi_device(ctx->dev);
	ssize_t ret;

	if (ctx->error < 0)
		return;

	ret = mipi_dsi_dcs_write_buffer(dsi, data, len);
	if (ret < 0) {
		dev_err(ctx->dev, "error writing dcs seq\n");
		ctx->error = ret;
	}
}

static void boe_panel_init(struct boe *ctx)
{
	boe_dcs_write_seq_static(ctx, 0x35, 0x00);
	boe_dcs_write_seq_static(ctx, 0x29);
	mdelay(20);
}

static void boe_set_sequence(struct boe *ctx)
{
	boe_panel_init(ctx);
}

static int boe_power_on(struct boe *ctx)
{
	//gpiod_set_value(ctx->reset_gpio, 1);
	mdelay(100);

	return 0;
}

static int boe_power_off(struct boe *ctx)
{
	gpiod_set_value(ctx->reset_gpio, 0);
	return 0;
}

static int boe_disable(struct drm_panel *panel)
{
	struct boe *ctx = panel_to_boe(panel);
	int ret = 0;

	if (!ctx->enabled)
		return 0;

	ret = boe_power_off(ctx);

	if (ctx->backlight) {
		ctx->backlight->props.power = FB_BLANK_POWERDOWN;
		backlight_update_status(ctx->backlight);
	}

	ctx->enabled = false;

	return ret;
}

static int boe_unprepare(struct drm_panel *panel)
{
	struct boe *ctx = panel_to_boe(panel);

	if (!ctx->prepared)
		return 0;

	boe_dcs_write_seq_static(ctx, MIPI_DCS_SET_DISPLAY_OFF);
	boe_dcs_write_seq_static(ctx, MIPI_DCS_ENTER_SLEEP_MODE);
	msleep(120);

	boe_clear_error(ctx);

	ctx->prepared = false;

	return 0;
}

static int boe_prepare(struct drm_panel *panel)
{
	struct boe *ctx = panel_to_boe(panel);
	int ret = 0;

	if (ctx->prepared)
		return ret;

	if (ret < 0)
		return ret;

	if (ctx->vddio) {
		ret = regulator_enable(ctx->vddio);
		if (ret)
			DRM_ERROR("fails to enable ctx->vddio");
	}

	msleep(20);
	gpiod_set_value(ctx->reset_gpio, 1);
	udelay(20);
	gpiod_set_value(ctx->reset_gpio, 0);
	udelay(20);
	gpiod_set_value(ctx->reset_gpio, 1);

	msleep(20);

	if (ctx->avdd) {
		ret = regulator_enable(ctx->avdd);
		if (ret)
			DRM_ERROR("fails to enable ctx->avdd");
	}

	if (ctx->avee) {
		ret = regulator_enable(ctx->avee);
		if (ret)
			DRM_ERROR("fails to enable ctx->avee");
	}


	boe_set_sequence(ctx);

	ret = ctx->error;
	if (ret < 0)
		boe_unprepare(panel);

	ctx->prepared = true;

#ifdef PANEL_SUPPORT_READBACK
	boe_panel_get_data(ctx);
#endif

	return ret;
}

static int boe_enable(struct drm_panel *panel)
{
	struct boe *ctx = panel_to_boe(panel);
	int ret = 0;

	if (ctx->enabled)
		return 0;

	ret = boe_power_on(ctx);

	if (ctx->backlight) {
		ctx->backlight->props.power = FB_BLANK_UNBLANK;
		backlight_update_status(ctx->backlight);
	}

	ctx->enabled = true;

	return ret;
}

static struct drm_display_mode default_mode = {
	.clock = 241646,
	.hdisplay = 1536,
	.hsync_start = 1080 + 200,
	.hsync_end = 1080 + 200 + 4,
	.htotal = 1080 + 200 + 4 + 200,
	.vdisplay = 2048,
	.vsync_start = 2048 + 12,
	.vsync_end = 2048 + 12 + 2,
	.vtotal = 2048 + 12 + 2 + 14,
	.vrefresh = 60,
};

struct panel_desc {
	const struct drm_display_mode *modes;
	unsigned int num_modes;

	unsigned int bpc;

	struct {
		unsigned int width;
		unsigned int height;
	} size;

	/**
	 * @prepare: the time (in milliseconds) that it takes for the panel to
	 *           become ready and start receiving video data
	 * @enable: the time (in milliseconds) that it takes for the panel to
	 *          display the first valid frame after starting to receive
	 *          video data
	 * @disable: the time (in milliseconds) that it takes for the panel to
	 *           turn the display off (no content is visible)
	 * @unprepare: the time (in milliseconds) that it takes for the panel
	 *             to power itself down completely
	 */
	struct {
		unsigned int prepare;
		unsigned int enable;
		unsigned int disable;
		unsigned int unprepare;
	} delay;
};

static const struct panel_desc boe_panel = {
	.modes = &default_mode,
	.num_modes = 1,
	.bpc = 8,
	.size = {
		.width = 147,
		.height = 196,
	},
};

static int boe_get_modes(struct drm_panel *panel)
{
	struct drm_display_mode *mode;

	mode = drm_mode_duplicate(panel->drm, &default_mode);
	if (!mode) {
		dev_err(panel->drm->dev, "failed to add mode %ux%ux@%u\n",
			default_mode.hdisplay, default_mode.vdisplay,
			default_mode.vrefresh);
		return -ENOMEM;
	}

	drm_mode_set_name(mode);
	drm_mode_probed_add(panel->connector, mode);

	panel->connector->display_info.width_mm = 147;
	panel->connector->display_info.height_mm = 196;

	return 1;
}

static const struct drm_panel_funcs boe_drm_funcs = {
	.disable = boe_disable,
	.unprepare = boe_unprepare,
	.prepare = boe_prepare,
	.enable = boe_enable,
	.get_modes = boe_get_modes,
};

static int boe_probe(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	struct boe *ctx;
	struct device_node *backlight;
	int ret;

	ctx = devm_kzalloc(dev, sizeof(struct boe), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;

	mipi_dsi_set_drvdata(dsi, ctx);

	ctx->dev = dev;

	dsi->lanes = 4;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_SYNC_PULSE
			  | MIPI_DSI_MODE_LPM | MIPI_DSI_MODE_EOT_PACKET
			  | MIPI_DSI_CLOCK_NON_CONTINUOUS;

	ctx->avdd = devm_regulator_get(dev, "avdd");
	if (IS_ERR(ctx->avdd)) {
		dev_info(dev, "no avdd regulator found\n");
		ctx->avdd = NULL;
	}

	ctx->avee = devm_regulator_get(dev, "avee");
	if (IS_ERR(ctx->avee)) {
		dev_info(dev, "no avee regulator found\n");
		ctx->avee = NULL;
	}

	ctx->vddio = devm_regulator_get(dev, "vddio");
	if (IS_ERR(ctx->vddio)) {
		dev_info(dev, "no vddio regulator found\n");
		ctx->vddio = NULL;
	}

	backlight = of_parse_phandle(dev->of_node, "backlight", 0);
	if (backlight) {
		ctx->backlight = of_find_backlight_by_node(backlight);
		of_node_put(backlight);

		if (!ctx->backlight)
			return -EPROBE_DEFER;
	}

	ctx->reset_gpio = devm_gpiod_get(dev, "reset");
	if (IS_ERR(ctx->reset_gpio)) {
		dev_err(dev, "cannot get reset-gpios %ld\n",
			PTR_ERR(ctx->reset_gpio));
		return PTR_ERR(ctx->reset_gpio);
	}
	ret = gpiod_direction_output(ctx->reset_gpio, 0);
	if (ret < 0) {
		dev_err(dev, "cannot configure reset-gpios %d\n", ret);
		return ret;
	}

	ctx->prepared = false;

	drm_panel_init(&ctx->panel);
	ctx->panel.dev = dev;
	ctx->panel.funcs = &boe_drm_funcs;

	ret = drm_panel_add(&ctx->panel);
	if (ret < 0)
		return ret;

	ret = mipi_dsi_attach(dsi);
	if (ret < 0)
		drm_panel_remove(&ctx->panel);

	return ret;
}

static int boe_remove(struct mipi_dsi_device *dsi)
{
	struct boe *ctx = mipi_dsi_get_drvdata(dsi);

	mipi_dsi_detach(dsi);
	drm_panel_remove(&ctx->panel);

	return 0;
}

static const struct of_device_id boe_of_match[] = {
	{ .compatible = "boe,tv097qxm", },
	{ }
};

MODULE_DEVICE_TABLE(of, boe_of_match);

static struct mipi_dsi_driver boe_driver = {
	.probe = boe_probe,
	.remove = boe_remove,
	.driver = {
		.name = "panel-tv097qxm-nu0",
		.owner = THIS_MODULE,
		.of_match_table = boe_of_match,
	},
};

module_mipi_dsi_driver(boe_driver);

MODULE_AUTHOR("Jitao Shi <jitao.shi@mediatek.com>");
MODULE_AUTHOR("Shaoming Chen <shaoming.chen@mediatek.com>");
MODULE_DESCRIPTION("BOE TV097QXM-NU0 LCD Panel Driver");
MODULE_LICENSE("GPL v2");
