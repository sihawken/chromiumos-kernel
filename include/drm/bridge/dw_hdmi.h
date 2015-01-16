/*
 * Copyright (C) 2011 Freescale Semiconductor, Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef __DW_HDMI__
#define __DW_HDMI__

#include <drm/drmP.h>

struct dw_hdmi;

enum hdmi_audio_wordlength {
	AUDIO_WORDLENGTH_16BIT = 16,
	AUDIO_WORDLENGTH_24BIT = 24,
	AUDIO_CONF1_DATWIDTH_MSK = 0x1F,
};

enum hdmi_audio_daifmt {
	AUDIO_DAIFMT_IIS = 0x00,
	AUDIO_DAIFMT_RIGHT_J = 0x20,
	AUDIO_DAIFMT_LEFT_J = 0x40,
	AUDIO_DAIFMT_BURST_1 = 0x60,
	AUDIO_DAIFMT_BURST_2 = 0x80,
	AUDIO_CONF1_DATAMODE_MSK = 0xE0,
};

enum hdmi_audio_channelnum {
	AUDIO_CHANNELNUM_2 = 0x01,
	AUDIO_CHANNELNUM_4 = 0x03,
	AUDIO_CHANNELNUM_6 = 0x07,
	AUDIO_CHANNELNUM_8 = 0x0F,
	AUDIO_CONF0_I2SINEN_MSK = 0x0F,
};

struct hdmi_audio_fmt {
	unsigned int sample_rate;
	enum hdmi_audio_daifmt dai_fmt;
	enum hdmi_audio_channelnum chan_num;
	enum hdmi_audio_wordlength word_length;
};

struct dw_hdmi_audio_data {
	struct dw_hdmi *dw;

	int irq;
	bool (*get_connect_status)(struct dw_hdmi *hdmi);

	void (*enable_clk)(struct dw_hdmi *hdmi);
	void (*disable_clk)(struct dw_hdmi *hdmi);
	void (*config_audio)(struct dw_hdmi *hdmi, struct hdmi_audio_fmt *aud);
};

enum {
	DW_HDMI_RES_8,
	DW_HDMI_RES_10,
	DW_HDMI_RES_12,
	DW_HDMI_RES_MAX,
};

enum dw_hdmi_devtype {
	IMX6Q_HDMI,
	IMX6DL_HDMI,
	RK3288_HDMI,
};

struct dw_hdmi_mpll_config {
	unsigned long mpixelclock;
	struct {
		u16 cpce;
		u16 gmp;
	} res[DW_HDMI_RES_MAX];
};

struct dw_hdmi_curr_ctrl {
	unsigned long mpixelclock;
	u16 curr[DW_HDMI_RES_MAX];
};

struct dw_hdmi_sym_term {
	unsigned long mpixelclock;
	u16 sym_ctr;    /*clock symbol and transmitter control*/
	u16 term;       /*transmission termination value*/
};

struct dw_hdmi_plat_data {
	enum dw_hdmi_devtype dev_type;
	const struct dw_hdmi_mpll_config *mpll_cfg;
	const struct dw_hdmi_curr_ctrl *cur_ctr;
	const struct dw_hdmi_sym_term *sym_term;
	enum drm_mode_status (*mode_valid)(struct drm_connector *connector,
					   struct drm_display_mode *mode);
};

int dw_hdmi_resume(struct platform_device *pdev);
int dw_hdmi_suspend(struct platform_device *pdev, pm_message_t state);
void dw_hdmi_unbind(struct device *dev, struct device *master, void *data);
int dw_hdmi_bind(struct device *dev, struct device *master,
		 void *data, struct drm_encoder *encoder,
		 struct resource *iores, int irq,
		 const struct dw_hdmi_plat_data *plat_data);
#endif /* __IMX_HDMI_H__ */
