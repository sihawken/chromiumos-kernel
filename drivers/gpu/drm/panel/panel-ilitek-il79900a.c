// SPDX-License-Identifier: GPL-2.0
/*
 * Panels based on the Ilitek IL79900A display controller.
 */
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/regulator/consumer.h>

#include <drm/drm_connector.h>
#include <drm/drm_crtc.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_panel.h>

#include <video/mipi_display.h>

#include <drm/display/drm_dsc_helper.h>
#include <drm/display/drm_dsc.h>

#ifndef PPS_PAYLOAD_SIZE
#define PPS_PAYLOAD_SIZE 128
#endif

#ifndef HAVE_MIPI_DSI_DSC_ENABLE
static inline int mipi_dsi_dsc_enable(struct mipi_dsi_device *dsi, bool enable)
{
    u8 buf[2] = { 0x03, enable ? 0x01 : 0x00 };
    return mipi_dsi_dcs_write_buffer(dsi, buf, sizeof(buf));
}
#endif

struct il79900a;

/*
 * Use this descriptor struct to describe different panels using the
 * Ilitek IL79900A display controller.
 */
struct panel_desc {
	const struct drm_display_mode *modes;
	unsigned int bpc;

	/**
	 * @width_mm: width of the panel's active display area
	 * @height_mm: height of the panel's active display area
	 */
	struct {
		unsigned int width_mm;
		unsigned int height_mm;
	} size;

	unsigned long mode_flags;
	enum mipi_dsi_pixel_format format;
	int (*init)(struct il79900a *il79900a);
	unsigned int lanes;
};

struct il79900a {
	struct drm_panel base;
	struct mipi_dsi_device *dsi;

	const struct panel_desc *desc;

	enum drm_panel_orientation orientation;
	struct regulator *pp1800;
	struct regulator *avee;
	struct regulator *avdd;
	struct gpio_desc *enable_gpio;

	struct drm_dsc_config dsc;
	bool dsc_enable;
	char pps_table[128];
};

/* IL79900A-specific commands, add new commands as you decode them */
#define IL79900A_DCS_SWITCH_PAGE	0xFF

#define il79900a_switch_page(ctx, page) \
	mipi_dsi_dcs_write_seq_multi(ctx, IL79900A_DCS_SWITCH_PAGE, \
				     0x5a, 0xa5, (page))

static int tianma_il79900a_init(struct il79900a *ili)
{
	struct mipi_dsi_multi_context ctx = { .dsi = ili->dsi };

	usleep_range(5000, 5100);

	il79900a_switch_page(&ctx, 0x06);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x3e, 0x62);

	il79900a_switch_page(&ctx, 0x01);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0xb0, 0x00);

	il79900a_switch_page(&ctx, 0x02);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x1b, 0x00);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x5d, 0x00);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x5e, 0x40);

	il79900a_switch_page(&ctx, 0x05);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0X9e, 0xe9);

	il79900a_switch_page(&ctx, 0x07);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0X29, 0x01);

	il79900a_switch_page(&ctx, 0x17);
	mipi_dsi_dcs_write_seq_multi(&ctx,
		0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12,
		0x00, 0x00, 0x89, 0x30, 0x80, 0x0a, 0x00, 0x06,
		0x40, 0x00, 0x08, 0x03, 0x20, 0x03, 0x20, 0x02,
		0x00, 0x02, 0x91, 0x00, 0x20, 0x00, 0xde, 0x00,
		0x0b, 0x00, 0x0c, 0x0d, 0xb7, 0x08, 0x83, 0x18,
		0x00, 0x10, 0xe0, 0x03, 0x0c, 0x20, 0x00, 0x06,
		0x0b, 0x0b, 0x33, 0x0e, 0x1c, 0x2a, 0x38, 0x46,
		0x54, 0x62, 0x69, 0x70, 0x77, 0x79, 0x7b, 0x7d,
		0x7e, 0x01, 0x02, 0x01, 0x00, 0x09, 0x40, 0x09,
		0xbe, 0x19, 0xfc, 0x19, 0xfa, 0x19, 0xf8, 0x1a,
		0x38, 0x1a, 0x78, 0x1a, 0xb6, 0x2a, 0xb6, 0x2a,
		0xf4, 0x2a, 0xf4, 0x4b, 0x34, 0x63, 0x74
	    );

	il79900a_switch_page(&ctx, 0x06);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x91, 0x45);

	il79900a_switch_page(&ctx, 0x16);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x03, 0x4b);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x04, 0x73);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x05, 0xdf);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x00, 0x01);

	il79900a_switch_page(&ctx, 0x10);
	//120HZ
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x12, 0x8c);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x14, 0x3c);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x15, 0x3d);

	//90HZ
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x1d, 0xfc);

	//60HZ
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x25, 0x9d);

	il79900a_switch_page(&ctx, 0x0e);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0xc0, 0x18);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x2a, 0x0e);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x38, 0xcd);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x80, 0x53);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x81, 0x0e);

	il79900a_switch_page(&ctx, 0x1e);
	mipi_dsi_dcs_write_seq_multi(&ctx, 0x61, 0x5c);

	il79900a_switch_page(&ctx, 0x00);
	mipi_dsi_dcs_write_seq_multi(&ctx, MIPI_DCS_EXIT_SLEEP_MODE);
	if (ctx.accum_err)
		return ctx.accum_err;
	
	msleep(120);

	mipi_dsi_dcs_write_seq_multi(&ctx, MIPI_DCS_SET_DISPLAY_ON);
	if (ctx.accum_err)
		return ctx.accum_err;

	msleep(20);

	return 0;
};

static inline struct il79900a *to_il79900a(struct drm_panel *panel)
{
	return container_of(panel, struct il79900a, base);
}

static int il79900a_enter_sleep_mode(struct il79900a *ili)
{
	struct mipi_dsi_device *dsi = ili->dsi;
	int ret;

	dsi->mode_flags &= ~MIPI_DSI_MODE_LPM;

	ret = mipi_dsi_dcs_set_display_off(dsi);
	if (ret < 0)
		return ret;

	ret = mipi_dsi_dcs_enter_sleep_mode(dsi);
	if (ret < 0)
		return ret;

	return 0;
}

static int il79900a_disable(struct drm_panel *panel)
{
	struct il79900a *ili = to_il79900a(panel);
	struct mipi_dsi_multi_context ctx = { .dsi = ili->dsi };
	int ret;

	il79900a_switch_page(&ctx, 0x00);
	if (ctx.accum_err)
		return ctx.accum_err;

	ret = il79900a_enter_sleep_mode(ili);
	if (ret < 0) {
		dev_err(panel->dev, "failed to set panel off: %d\n", ret);
		return ret;
	}

	msleep(150);

	return 0;
}

static int il79900a_unprepare(struct drm_panel *panel)
{
	struct il79900a *ili = to_il79900a(panel);

	gpiod_set_value(ili->enable_gpio, 0);
	usleep_range(1000, 2000);
	regulator_disable(ili->avee);
	regulator_disable(ili->avdd);
	usleep_range(5000, 7000);
	regulator_disable(ili->pp1800);

	return 0;
}

static int il79900a_prepare(struct drm_panel *panel)
{
	struct il79900a *ili = to_il79900a(panel);
	int ret;

	gpiod_set_value(ili->enable_gpio, 0);
	usleep_range(1000, 1500);

	ret = regulator_enable(ili->pp1800);
	if (ret < 0)
		return ret;

	usleep_range(3000, 5000);

	ret = regulator_enable(ili->avdd);
	if (ret < 0)
		goto poweroff1v8;
	ret = regulator_enable(ili->avee);
	if (ret < 0)
		goto poweroffavdd;

	usleep_range(10000, 11000);

	// MIPI needs to keep the LP11 state before the lcm_reset pin is pulled high
	ret = mipi_dsi_dcs_nop(ili->dsi);
	if (ret < 0) {
		dev_err(&ili->dsi->dev, "Failed to send NOP: %d\n", ret);
		goto poweroff;
	}
	usleep_range(1000, 2000);

	gpiod_set_value(ili->enable_gpio, 1);
	usleep_range(1000, 2000);
	gpiod_set_value(ili->enable_gpio, 0);
	usleep_range(10000, 11000);
	gpiod_set_value(ili->enable_gpio, 1);
	usleep_range(20000, 21000);

	ret = ili->desc->init(ili);
	if (ret < 0)
		goto poweroff;

	return 0;

poweroff:
	gpiod_set_value(ili->enable_gpio, 0);
	regulator_disable(ili->avee);
poweroffavdd:
	regulator_disable(ili->avdd);
poweroff1v8:
	usleep_range(5000, 7000);
	regulator_disable(ili->pp1800);

	return ret;
}

static int il79900a_enable(struct drm_panel *panel)
{
	msleep(130);
	return 0;
}

static const struct drm_display_mode tianma_il79900a_default_mode = {
	.clock = 543850,
	.hdisplay = 1600,
	.hsync_start = 1600 + 20,
	.hsync_end = 1600 + 20 + 2,
	.htotal = 1600 + 20 + 2 + 20,
	.vdisplay = 2560,
	.vsync_start = 2560 + 62,
	.vsync_end = 2560 + 62 + 2,
	.vtotal = 2560 + 62 + 2 + 136,
};

static const struct panel_desc tianma_il79900a_desc = {
	.modes = &tianma_il79900a_default_mode,
	.bpc = 8,
	.size = {
		.width_mm = 163,
		.height_mm = 260,
	},
	.lanes = 3,
	.format = MIPI_DSI_FMT_RGB888,
	.mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_SYNC_PULSE |
		      MIPI_DSI_MODE_LPM,
	.init = tianma_il79900a_init,
};

static int il79900a_get_modes(struct drm_panel *panel,
			      struct drm_connector *connector)
{
	struct il79900a *ili = to_il79900a(panel);
	const struct drm_display_mode *m = ili->desc->modes;
	struct drm_display_mode *mode;

	mode = drm_mode_duplicate(connector->dev, m);
	if (!mode) {
		dev_err(panel->dev, "failed to add mode %ux%u@%u\n",
			m->hdisplay, m->vdisplay, drm_mode_vrefresh(m));
		return -ENOMEM;
	}

	mode->type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED;
	drm_mode_set_name(mode);
	drm_mode_probed_add(connector, mode);

	connector->display_info.width_mm = ili->desc->size.width_mm;
	connector->display_info.height_mm = ili->desc->size.height_mm;
	connector->display_info.bpc = ili->desc->bpc;

	return 1;
}

static enum drm_panel_orientation il79900a_get_orientation(struct drm_panel *panel)
{
	struct il79900a *ili = to_il79900a(panel);

	return ili->orientation;
}

static const struct drm_panel_funcs il79900a_funcs = {
	.disable = il79900a_disable,
	.unprepare = il79900a_unprepare,
	.prepare = il79900a_prepare,
	.enable = il79900a_enable,
	.get_modes = il79900a_get_modes,
	.get_orientation = il79900a_get_orientation,
};

static int il79900a_add(struct il79900a *ili)
{
	struct device *dev = &ili->dsi->dev;
	int err;

	ili->avdd = devm_regulator_get(dev, "avdd");
	if (IS_ERR(ili->avdd))
		return PTR_ERR(ili->avdd);

	ili->avee = devm_regulator_get(dev, "avee");
	if (IS_ERR(ili->avee))
		return PTR_ERR(ili->avee);

	ili->pp1800 = devm_regulator_get(dev, "pp1800");
	if (IS_ERR(ili->pp1800))
		return PTR_ERR(ili->pp1800);

	ili->enable_gpio = devm_gpiod_get(dev, "enable", GPIOD_OUT_LOW);
	if (IS_ERR(ili->enable_gpio)) {
		dev_err(dev, "cannot get reset-gpios %ld\n",
			PTR_ERR(ili->enable_gpio));
		return PTR_ERR(ili->enable_gpio);
	}

	gpiod_set_value(ili->enable_gpio, 0);

	drm_panel_init(&ili->base, dev, &il79900a_funcs,
		       DRM_MODE_CONNECTOR_DSI);
	err = of_drm_get_panel_orientation(dev->of_node, &ili->orientation);
	if (err < 0) {
		dev_err(dev, "%pOF: failed to get orientation %d\n", dev->of_node, err);
		return err;
	}

	err = drm_panel_of_backlight(&ili->base);
	if (err)
		return err;

	ili->base.funcs = &il79900a_funcs;
	ili->base.dev = &ili->dsi->dev;

	drm_panel_add(&ili->base);

	return 0;
}

static int il79900a_probe(struct mipi_dsi_device *dsi)
{
	struct il79900a *ili;
	int ret;
	const struct panel_desc *desc;

	ili = devm_kzalloc(&dsi->dev, sizeof(*ili), GFP_KERNEL);
	if (!ili)
		return -ENOMEM;

	desc = of_device_get_match_data(&dsi->dev);
	dsi->lanes = desc->lanes;
	dsi->format = desc->format;
	dsi->mode_flags = desc->mode_flags;
	ili->desc = desc;
	//ili->dsi = dsi;
	ili->dsc.dsc_version_major = 1;
	ili->dsc.dsc_version_minor = 2;
	ili->dsc.slice_height = 8;
	ili->dsc.slice_width = 800;
	ili->dsc.slice_count = 2;
	ili->dsc.bits_per_component = 8;
	ili->dsc.bits_per_pixel = 8 << 4; /* 4 fractional bits */
	ili->dsc.block_pred_enable = true;
	ili->dsc.native_420 = false;
	ili->dsc.native_422 = false;
	ili->dsc.simple_422 = false;
	ili->dsc.vbr_enable = false;
	ili->dsc.rc_model_size = DSC_RC_MODEL_SIZE_CONST;
	ili->dsc.pic_width = 1600;
	ili->dsc.pic_height = 2560;
	ili->dsc.convert_rgb = 0;
	ili->dsc.vbr_enable = 0;
	//drm_dsc_set_rc_buf_thresh(&ili->dsc);
	ili->dsc.rc_buf_thresh[0] = 14;
	ili->dsc.rc_buf_thresh[1] = 28;
	ili->dsc.rc_buf_thresh[2] = 42;
	ili->dsc.rc_buf_thresh[3] = 56;
	ili->dsc.rc_buf_thresh[4] = 70;
	ili->dsc.rc_buf_thresh[5] = 84;
	ili->dsc.rc_buf_thresh[6] = 98;
	ili->dsc.rc_buf_thresh[7] = 105;
	ili->dsc.rc_buf_thresh[8] = 112;
	ili->dsc.rc_buf_thresh[9] = 119;
	ili->dsc.rc_buf_thresh[10] = 121;
	ili->dsc.rc_buf_thresh[11] = 123;
	ili->dsc.rc_buf_thresh[12] = 125;
	ili->dsc.rc_buf_thresh[13] = 126;
	//drm_dsc_set_c
	ili->dsc.rc_model_size = DSC_RC_MODEL_SIZE_CONST;
	ili->dsc.rc_edge_factor = DSC_RC_EDGE_FACTOR_CONST;
	ili->dsc.rc_tgt_offset_high = DSC_RC_TGT_OFFSET_HI_CONST;
	ili->dsc.rc_tgt_offset_low = DSC_RC_TGT_OFFSET_LO_CONST;
	ili->dsc.mux_word_size = DSC_MUX_WORD_SIZE_8_10_BPC;
	ili->dsc.line_buf_depth = ili->dsc.bits_per_component + 1;
	//ret = drm_dsc_setup_rc_params(&ili->dsc, DRM_DSC_1_2_444);
	ili->dsc.first_line_bpg_offset = 12;
	ili->dsc.initial_xmit_delay = 512;
	ili->dsc.initial_offset = 6144;
	ili->dsc.rc_quant_incr_limit0 = 11;
	ili->dsc.rc_quant_incr_limit1 = 11;
	ili->dsc.nfl_bpg_offset = 1402;
	ili->dsc.rc_range_params[0].range_min_qp = 0;
	ili->dsc.rc_range_params[1].range_min_qp = 0;
	ili->dsc.rc_range_params[2].range_min_qp = 1;
	ili->dsc.rc_range_params[3].range_min_qp = 1;
	ili->dsc.rc_range_params[4].range_min_qp = 3;
	ili->dsc.rc_range_params[5].range_min_qp = 3;
	ili->dsc.rc_range_params[6].range_min_qp = 3;
	ili->dsc.rc_range_params[7].range_min_qp = 3;
	ili->dsc.rc_range_params[8].range_min_qp = 3;
	ili->dsc.rc_range_params[9].range_min_qp = 3;
	ili->dsc.rc_range_params[10].range_min_qp = 5;
	ili->dsc.rc_range_params[11].range_min_qp = 5;
	ili->dsc.rc_range_params[12].range_min_qp = 5;
	ili->dsc.rc_range_params[13].range_min_qp = 9;
	ili->dsc.rc_range_params[14].range_min_qp = 12;
	ili->dsc.rc_range_params[0].range_max_qp = 4;
	ili->dsc.rc_range_params[1].range_max_qp = 4;
	ili->dsc.rc_range_params[2].range_max_qp = 5;
	ili->dsc.rc_range_params[3].range_max_qp = 6;
	ili->dsc.rc_range_params[4].range_max_qp = 7;
	ili->dsc.rc_range_params[5].range_max_qp = 7;
	ili->dsc.rc_range_params[6].range_max_qp = 7;
	ili->dsc.rc_range_params[7].range_max_qp = 8;
	ili->dsc.rc_range_params[8].range_max_qp = 9;
	ili->dsc.rc_range_params[9].range_max_qp = 10;
	ili->dsc.rc_range_params[10].range_max_qp = 10;
	ili->dsc.rc_range_params[11].range_max_qp = 11;
	ili->dsc.rc_range_params[12].range_max_qp = 11;
	ili->dsc.rc_range_params[13].range_max_qp = 12;
	ili->dsc.rc_range_params[14].range_max_qp = 13;
	/*
	 * Range BPG Offset uses 2's complement and is only a 6 bits. So
	 * mask it to get only 6 bits.
	 */
	ili->dsc.rc_range_params[0].range_bpg_offset = 2 & DSC_RANGE_BPG_OFFSET_MASK;
	ili->dsc.rc_range_params[1].range_bpg_offset = 0 & DSC_RANGE_BPG_OFFSET_MASK;
	ili->dsc.rc_range_params[2].range_bpg_offset = 0 & DSC_RANGE_BPG_OFFSET_MASK;
	ili->dsc.rc_range_params[3].range_bpg_offset = -2 & DSC_RANGE_BPG_OFFSET_MASK;
	ili->dsc.rc_range_params[4].range_bpg_offset = -4 & DSC_RANGE_BPG_OFFSET_MASK;
	ili->dsc.rc_range_params[5].range_bpg_offset = -6 & DSC_RANGE_BPG_OFFSET_MASK;
	ili->dsc.rc_range_params[6].range_bpg_offset = -8 & DSC_RANGE_BPG_OFFSET_MASK;
	ili->dsc.rc_range_params[7].range_bpg_offset = -8 & DSC_RANGE_BPG_OFFSET_MASK;
	ili->dsc.rc_range_params[8].range_bpg_offset = -8 & DSC_RANGE_BPG_OFFSET_MASK;
	ili->dsc.rc_range_params[9].range_bpg_offset = -10 & DSC_RANGE_BPG_OFFSET_MASK;
	ili->dsc.rc_range_params[10].range_bpg_offset = -10 & DSC_RANGE_BPG_OFFSET_MASK;
	ili->dsc.rc_range_params[11].range_bpg_offset = -12 & DSC_RANGE_BPG_OFFSET_MASK;
	ili->dsc.rc_range_params[12].range_bpg_offset = -12 & DSC_RANGE_BPG_OFFSET_MASK;
	ili->dsc.rc_range_params[13].range_bpg_offset = -12 & DSC_RANGE_BPG_OFFSET_MASK;
	ili->dsc.rc_range_params[14].range_bpg_offset = -12 & DSC_RANGE_BPG_OFFSET_MASK;
	ili->dsc.initial_scale_value = 32;
	pr_info("%s @%d +++\n", __func__, __LINE__);
	//drm_dsc_compute_rc_parameters(&ili->dsc);
	ili->dsc.slice_chunk_size = 800;
	ili->dsc.initial_dec_delay = 657;
	ili->dsc.final_offset = 4320;
	ili->dsc.scale_increment_interval = 222;
	ili->dsc.scale_decrement_interval = 11;
	ili->dsc.initial_scale_value = 32;
	ili->dsc.nfl_bpg_offset = 3511;
	ili->dsc.slice_bpg_offset = 2179;
	ili->dsc.flatness_max_qp = 12;
	ili->dsc.flatness_min_qp = 3;
	dsi->dsc = &ili->dsc;
	ili->dsi = dsi;
	pr_info("il79900a 3K enable dsc\n");
	ret = il79900a_add(ili);
	if (ret < 0)
		return ret;

	mipi_dsi_set_drvdata(dsi, ili);

	ret = mipi_dsi_attach(dsi);
	if (ret)
		drm_panel_remove(&ili->base);

	return ret;
}

static void il79900a_remove(struct mipi_dsi_device *dsi)
{
	struct il79900a *ili = mipi_dsi_get_drvdata(dsi);
	int ret;

	ret = mipi_dsi_detach(dsi);
	if (ret < 0)
		dev_err(&dsi->dev, "failed to detach from DSI host: %d\n", ret);

	if (ili->base.dev)
		drm_panel_remove(&ili->base);
}

static const struct of_device_id il79900a_of_match[] = {
	{ .compatible = "tianma,il79900a",
	  .data = &tianma_il79900a_desc
	},
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, il79900a_of_match);

static struct mipi_dsi_driver il79900a_driver = {
	.driver = {
		.name = "panel-il79900a",
		.of_match_table = il79900a_of_match,
	},
	.probe = il79900a_probe,
	.remove = il79900a_remove,
};
module_mipi_dsi_driver(il79900a_driver);

MODULE_AUTHOR("Langyan Ye <yelangyan@huaqin.corp-partner.google.com>");
MODULE_DESCRIPTION("Ilitek IL79900A-based panels driver");
MODULE_LICENSE("GPL");
