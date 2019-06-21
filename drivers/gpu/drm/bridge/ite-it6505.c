// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018, The Linux Foundation. All rights reserved.
 */
#include <linux/bits.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/extcon.h>
#include <linux/fs.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/semaphore.h>
#include <linux/types.h>

#include <crypto/hash.h>
#include <crypto/sha.h>

#include <drm/drm_atomic_helper.h>
#include <drm/drm_crtc.h>
#include <drm/drm_crtc_helper.h>
#include <drm/drm_dp_helper.h>
#include <drm/drm_edid.h>

#define AX 0
#define BX 1
#define AUDSEL I2S
#define AUDTYPE LPCM
#define AUDFS AUD48K
#define AUDCH 2
/* 0: Standard I2S;1: 32bit I2S */
#define I2SINPUTFMT 1
/* 0: Left-justified;1: Right-justified */
#define I2SJUSTIFIED 0
/* 0: Data delay 1T correspond to WS;1: No data delay correspond to WS */
#define I2SDATADELAY 0
/* 0: is left channel;1: is right channel */
#define I2SWSCHANNEL 0
/* 0: MSB shift first;1: LSB shift first */
#define I2SDATASEQ 0

#define LANESWAP 0
#define LANE 4
#define _HBR 1
#define ENHFRAME 1
#define ENSSC 1
#define TRAIN_DONE_WAIT_COUNT 100
#define AUTO_TRAIN_RETRY_COUNT 5
#define TRAIN_FAIL_HPD_COUNT 3
#define AUX_WAIT_TIMEOUT_MS 15
#define PCLK_DELAY 1
#define PCLK_INV 0

/* AX or BX */
#define CHIP_VERSION BX

enum sys_status {
	SYS_UNPLUG = 0,
	SYS_HPD,
	SYS_AUTOTRAIN,
	SYS_WAIT,
	SYS_TRAINFAIL,
	SYS_ReHDCP,
	SYS_PWRDN,
	SYS_NOROP,
	SYS_Unknown,
};

enum it6505_aud_sel {
	I2S = 0,
	SPDIF,
};

enum it6505_aud_fs {
	AUD24K = 0x6,
	AUD32K = 0x3,
	AUD48K = 0x2,
	AUD96K = 0xA,
	AUD192K = 0xE,
	AUD44P1K = 0x0,
	AUD88P2K = 0x8,
	AUD176P4K = 0xC,
};

enum it6505_aud_type {
	LPCM = 0,
	NLPCM,
	DSS,
	HBR,
};

enum aud_word_length {
	AUD16BIT = 0,
	AUD18BIT,
	AUD20BIT,
	AUD24BIT,
};

/* Audio Sample Word Length: AUD16BIT, AUD18BIT, AUD20BIT, AUD24BIT */
#define AUDWORDLENGTH AUD24BIT

struct it6505_platform_data {
	struct regulator *pwr18;
	struct regulator *ovdd;
	struct gpio_desc *gpiod_hpd;
	struct gpio_desc *gpiod_reset;
};

struct it6505 {
	struct drm_dp_aux aux;
	struct drm_bridge bridge;
	struct i2c_client *client;
	struct edid *edid;
	struct drm_connector connector;
	struct drm_dp_link link;
	struct it6505_platform_data pdata;
	struct mutex lock;
	struct regmap *regmap;
	struct drm_display_mode vid_info;
	/* thread sequence control */
	struct semaphore sem_notifier;

	struct notifier_block event_nb;
	struct extcon_dev *extcon;
	struct work_struct extcon_wq;
	struct work_struct sys_fsm_wq;

	enum sys_status status;
	bool hbr;
	u8 lane;
	u8 en_ssc;
	bool en_hframe;
	bool laneswap;

	enum it6505_aud_sel aud_sel;
	enum it6505_aud_fs aud_fs;
	enum it6505_aud_type aud_type;
	u8 aud_ch;
	u8 i2s_input_fmt;
	u8 i2s_justified;
	u8 i2s_data_delay;
	u8 i2s_ws_channel;
	u8 i2s_data_seq;
	enum aud_word_length audwordlength;
	unsigned int en_hdcp;
	unsigned int en_audio;
	u8 auto_train_retry;
	u8 train_fail_hpd;
	bool cp_capable;
	bool cp_done;
	u8 downstream_repeater;
	u8 shainput[64];
	u8 av[5][4];
	u8 bv[5][4];
	bool powered;
};

static const struct regmap_range it6505_bridge_volatile_ranges[] = {
	{ .range_min = 0, .range_max = 0xFF },
};

static const struct regmap_access_table it6505_bridge_volatile_table = {
	.yes_ranges = it6505_bridge_volatile_ranges,
	.n_yes_ranges = ARRAY_SIZE(it6505_bridge_volatile_ranges),
};

static const struct regmap_config it6505_bridge_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,
	.volatile_table = &it6505_bridge_volatile_table,
	.cache_type = REGCACHE_NONE,
};

static int dptxrd(struct it6505 *it6505, unsigned int reg_addr,
		  unsigned int *value)
{
	int err;
	struct device *dev = &it6505->client->dev;

	err = regmap_read(it6505->regmap, reg_addr, value);
	if (err < 0) {
		DRM_DEV_ERROR(dev, "read failed reg[0x%x] err: %d", reg_addr,
			      err);
		return err;
	}

	return 0;
}

static int dptxwr(struct it6505 *it6505, unsigned int reg_addr,
		  unsigned int reg_val)
{
	int err;
	struct device *dev = &it6505->client->dev;

	err = regmap_write(it6505->regmap, reg_addr, reg_val);

	if (err < 0) {
		DRM_DEV_ERROR(dev, "write failed reg[0x%x] = 0x%x err = %d",
			      reg_addr, reg_val, err);
		return err;
	}

	return 0;
}

static int dptxset(struct it6505 *it6505, unsigned int reg, unsigned int mask,
		   unsigned int value)
{
	int err;
	struct device *dev = &it6505->client->dev;

	err = regmap_update_bits(it6505->regmap, reg, mask, value);
	if (err < 0) {
		DRM_DEV_ERROR(
			dev, "write reg[0x%x] = 0x%x mask = 0x%x failed err %d",
			reg, value, mask, err);
		return err;
	}

	return 0;
}

static inline struct it6505 *connector_to_it6505(struct drm_connector *c)
{
	return container_of(c, struct it6505, connector);
}

static inline struct it6505 *bridge_to_it6505(struct drm_bridge *bridge)
{
	return container_of(bridge, struct it6505, bridge);
}

static void it6505_init_fsm(struct it6505 *it6505)
{
	it6505->en_audio = 1;
	it6505->aud_sel = AUDSEL;
	it6505->aud_fs = AUDFS;
	it6505->aud_ch = AUDCH;
	it6505->aud_type = AUDTYPE;
	it6505->i2s_input_fmt = I2SINPUTFMT;
	it6505->i2s_justified = I2SJUSTIFIED;
	it6505->i2s_data_delay = I2SDATADELAY;
	it6505->i2s_ws_channel = I2SWSCHANNEL;
	it6505->i2s_data_seq = I2SDATASEQ;
	it6505->audwordlength = AUDWORDLENGTH;

	it6505->status = SYS_Unknown;
	it6505->hbr = _HBR;
	it6505->lane = LANE;
	it6505->en_ssc = ENSSC;
	it6505->en_hframe = ENHFRAME;
	it6505->en_hdcp = 1;
	it6505->laneswap = LANESWAP;
}

static void dptx_init(struct it6505 *it6505)
{
	dptxwr(it6505, 0x05, 0x3B);
	usleep_range(1000, 2000);
	dptxwr(it6505, 0x05, 0x1F);
	usleep_range(1000, 1500);
}

static void it6505_termination_on(struct it6505 *it6505)
{
#if (CHIP_VERSION == BX)
	dptxset(it6505, 0x5D, 0x80, 0x00);
	dptxset(it6505, 0x5E, 0x02, 0x02);
#endif
}

static void it6505_termination_off(struct it6505 *it6505)
{
#if (CHIP_VERSION == BX)
	dptxset(it6505, 0x5D, 0x80, 0x80);
	dptxset(it6505, 0x5E, 0x02, 0x00);
	dptxset(it6505, 0x5C, 0xF0, 0x00);
#endif
}

static void it6505_int_mask_on(struct it6505 *it6505)
{
	dptxwr(it6505, 0x09, 0x1F);
	dptxwr(it6505, 0x0A, 0x07);
	dptxwr(it6505, 0x0B, 0x90);
}

static void it6505_int_mask_off(struct it6505 *it6505)
{
	dptxwr(it6505, 0x09, 0x00);
	dptxwr(it6505, 0x0A, 0x00);
	dptxwr(it6505, 0x0B, 0x00);
}

static int it6505_poweron(struct it6505 *it6505)
{
	struct it6505_platform_data *pdata = &it6505->pdata;
	int err = 0;
	struct device *dev = &it6505->client->dev;

	if (it6505->powered)
		return 0;

	err = regulator_enable(pdata->pwr18);
	if (err < 0) {
		DRM_DEV_ERROR(dev, "Failed to enable pwr18 regulator");
		return err;
	}
	/* time interval between IVDD and OVDD at least be 1ms */
	usleep_range(1000, 2000);
	err = regulator_enable(pdata->ovdd);
	if (err < 0) {
		DRM_DEV_ERROR(dev, "Failed to enable ovdd regulator");
		regulator_disable(pdata->pwr18);
		return err;
	}
	/* time interval between OVDD and SYSRSTN at least be 10ms */
	usleep_range(10000, 20000);
	gpiod_set_value_cansleep(pdata->gpiod_reset, 0);
	usleep_range(1000, 2000);
	gpiod_set_value_cansleep(pdata->gpiod_reset, 1);
	usleep_range(10000, 20000);

	dptx_init(it6505);
	it6505_init_fsm(it6505);
	it6505_int_mask_on(it6505);
	it6505->powered = true;
	return 0;
}

static int it6505_poweroff(struct it6505 *it6505)
{
	struct it6505_platform_data *pdata = &it6505->pdata;
	int err = 0;
	struct device *dev = &it6505->client->dev;

	if (!it6505->powered)
		return 0;

	it6505_int_mask_off(it6505);
	gpiod_set_value_cansleep(pdata->gpiod_reset, 0);
	err = regulator_disable(pdata->pwr18);
	if (err < 0) {
		DRM_DEV_ERROR(dev, "Failed to disable pwr18 regulator");
		return err;
	}
	err = regulator_disable(pdata->ovdd);
	if (err < 0) {
		DRM_DEV_ERROR(dev, "Failed to disable ovdd regulator");
		return err;
	}

	kfree(it6505->edid);
	it6505->edid = NULL;
	it6505->powered = false;
	return 0;
}

static bool dptx_getsinkhpd(struct it6505 *it6505)
{
	unsigned int value;
	int ret;

	ret = dptxrd(it6505, 0x0D, &value);

	if (ret < 0)
		return false;

	return (value & 2) == 2;
}

static void dptx_chgbank(struct it6505 *it6505, unsigned int bank_id)
{
	dptxset(it6505, 0x0F, 0x01, bank_id & BIT(0));
}

static void show_vid_info(struct it6505 *it6505)
{
	int hsync_pol, vsync_pol, interlaced;
	int htotal, hdes, hdew, hfph, hsyncw;
	int vtotal, vdes, vdew, vfph, vsyncw;
	int rddata, rddata1, i;
	int pclk, sum;

	usleep_range(10000, 15000);
	dptx_chgbank(it6505, 0);
	dptxrd(it6505, 0xa0, &rddata);
	hsync_pol = rddata & BIT(0);
	vsync_pol = (rddata & BIT(2)) >> 2;
	interlaced = (rddata & BIT(4)) >> 4;

	dptxrd(it6505, 0xa1, &rddata);
	dptxrd(it6505, 0xa2, &rddata1);
	htotal = ((rddata1 & 0x1F) << 8) + rddata;

	dptxrd(it6505, 0xa3, &rddata);
	dptxrd(it6505, 0xa4, &rddata1);

	hdes = ((rddata1 & 0x1F) << 8) + rddata;

	dptxrd(it6505, 0xa5, &rddata);
	dptxrd(it6505, 0xa6, &rddata1);

	hdew = ((rddata1 & 0x1F) << 8) + rddata;

	dptxrd(it6505, 0xa7, &rddata);
	dptxrd(it6505, 0xa8, &rddata1);

	hfph = ((rddata1 & 0x1F) << 8) + rddata;

	dptxrd(it6505, 0xa9, &rddata);
	dptxrd(it6505, 0xaa, &rddata1);

	hsyncw = ((rddata1 & 0x1F) << 8) + rddata;

	dptxrd(it6505, 0xab, &rddata);
	dptxrd(it6505, 0xac, &rddata1);
	vtotal = ((rddata1 & 0x0F) << 8) + rddata;

	dptxrd(it6505, 0xad, &rddata);
	dptxrd(it6505, 0xae, &rddata1);
	vdes = ((rddata1 & 0x0F) << 8) + rddata;

	dptxrd(it6505, 0xaf, &rddata);
	dptxrd(it6505, 0xb0, &rddata1);
	vdew = ((rddata1 & 0x0F) << 8) + rddata;

	dptxrd(it6505, 0xb1, &rddata);
	dptxrd(it6505, 0xb2, &rddata1);
	vfph = ((rddata1 & 0x0F) << 8) + rddata;

	dptxrd(it6505, 0xb3, &rddata);
	dptxrd(it6505, 0xb4, &rddata1);
	vsyncw = ((rddata1 & 0x0F) << 8) + rddata;

	sum = 0;
	for (i = 0; i < 100; i++) {
		dptxset(it6505, 0x12, 0x80, 0x80);
		usleep_range(10000, 15000);
		dptxset(it6505, 0x12, 0x80, 0x00);

		dptxrd(it6505, 0x13, &rddata);
		dptxrd(it6505, 0x14, &rddata1);
		rddata = ((rddata1 & 0x0F) << 8) + rddata;

		sum += rddata;
	}

	sum /= 100;
	pclk = 13500 * 2048 / sum;
	it6505->vid_info.clock = pclk;
	it6505->vid_info.hdisplay = hdew;
	it6505->vid_info.hsync_start = hdew + hfph;
	it6505->vid_info.hsync_end = hdew + hfph + hsyncw;
	it6505->vid_info.htotal = htotal;
	it6505->vid_info.vdisplay = vdew;
	it6505->vid_info.vsync_start = vdew + vfph;
	it6505->vid_info.vsync_end = vdew + vfph + vsyncw;
	it6505->vid_info.vtotal = vtotal;
	it6505->vid_info.vrefresh = pclk / htotal / vtotal;

	DRM_DEV_DEBUG_DRIVER(&it6505->client->dev, DRM_MODE_FMT,
			     DRM_MODE_ARG(&it6505->vid_info));
}

static const char *const state_string[] = {
	[SYS_UNPLUG] = "SYS_UNPLUG",
	[SYS_HPD] = "SYS_HPD",
	[SYS_AUTOTRAIN] = "SYS_AUTOTRAIN",
	[SYS_WAIT] = "SYS_WAIT",
	[SYS_TRAINFAIL] = "SYS_TRAINFAIL",
	[SYS_ReHDCP] = "SYS_ReHDCP",
	[SYS_PWRDN] = "SYS_PWRDN",
	[SYS_NOROP] = "SYS_NOROP",
	[SYS_Unknown] = "SYS_Unknown",
};

static void dptx_sys_chg(struct it6505 *it6505, enum sys_status newstate)
{
	struct device *dev = &it6505->client->dev;

	if (newstate != SYS_UNPLUG) {
		if (!dptx_getsinkhpd(it6505))
			newstate = SYS_UNPLUG;
	}

	if (it6505->status == newstate)
		return;

	it6505->status = newstate;
	DRM_DEV_DEBUG_DRIVER(dev, "sys_state is changing to %s",
			     state_string[newstate]);

	switch (it6505->status) {
	case SYS_UNPLUG:
		kfree(it6505->edid);
		it6505->edid = NULL;
		it6505_termination_off(it6505);
		break;
	case SYS_HPD:
		it6505_termination_on(it6505);
		break;
	case SYS_NOROP:
		show_vid_info(it6505);
		break;
	default:
		break;
	}

	schedule_work(&it6505->sys_fsm_wq);
}

static bool it6505_aux_op_finished(struct it6505 *it6505)
{
	unsigned int value;
	int err;

	err = regmap_read(it6505->regmap, 0x2b, &value);
	if (err < 0)
		return false;

	return (value & BIT(5)) == 0;
}

static int dptx_auxwait(struct it6505 *it6505)
{
	unsigned int status;
	unsigned long timeout;
	int err;
	struct device *dev = &it6505->client->dev;

	timeout = jiffies + msecs_to_jiffies(AUX_WAIT_TIMEOUT_MS) + 1;

	while (!it6505_aux_op_finished(it6505)) {
		if (time_after(jiffies, timeout)) {
			DRM_DEV_ERROR(dev, "Timed out waiting AUX to finish");
			return -ETIMEDOUT;
		}
		usleep_range(1000, 2000);
	}

	err = dptxrd(it6505, 0x9f, &status);
	if (err < 0) {
		DRM_DEV_ERROR(dev, "Failed to read AUX channel: %d", err);
		return err;
	}

	if (status & 0x03) {
		DRM_DEV_ERROR(dev, "Failed to wait for AUX (status: 0x%x)",
			      status);
		return -ETIMEDOUT;
	}

	return 0;
}

static int dptx_aux_r_edid(struct it6505 *it6505,
			   unsigned int block, unsigned int offset)
{
	unsigned int value, status;
	int ret;
	struct device *dev = &it6505->client->dev;

	/* edid fifo clr */
	dptxset(it6505, 0x23, 0x01, 0x01);
	dptxset(it6505, 0x23, 0x01, 0x00);
	/* start address[7:0] */
	dptxwr(it6505, 0x24, (block % 2) * 128 + offset);
	/* start address[15:8] */
	dptxwr(it6505, 0x25, block / 256);
	/* writenum[3:0]+startadr[19:16] */
	dptxwr(it6505, 0x26, 0x80);
	/* aux edid read fire */
	dptxwr(it6505, 0x2b, 0x0b);
	dptx_auxwait(it6505);

	ret = dptxrd(it6505, 0x07, &value);
	if (ret < 0)
		return ret;

	if (value & BIT(0)) {
		ret = dptxrd(it6505, 0x9f, &status);
		if (ret < 0) {
			DRM_DEV_ERROR(dev, "AUX channel failed: %d", ret);
			return ret;
		}

		if (!(status & 0xc0))
			return 0;

		DRM_DEV_ERROR(dev, "aux channel request fail interrupt (%d)",
			      status);
		return -ETIMEDOUT;
	}
	return 0;
}

static int dptx_get_edidblock(void *data, u8 *buf, unsigned int blockno,
			      size_t len)
{
	struct it6505 *it6505 = data;
	int i;
	unsigned int offset, value;
	struct device *dev = &it6505->client->dev;

	dptxset(it6505, 0x05, 0x08, 0x08);
	dptxset(it6505, 0x05, 0x08, 0x00);
	DRM_DEV_DEBUG_DRIVER(dev, "blocknum = %d", blockno);

	/* enable pc aux access */
	dptxwr(it6505, 0x23, 0xC2);
	for (offset = 0; offset < EDID_LENGTH; offset += 8) {
		dptx_aux_r_edid(it6505, blockno, offset);

		for (i = 0; i < 8; i++) {
			dptxrd(it6505, 0x2f, &value);
			buf[offset + i] = value;
		}
		DRM_DEV_DEBUG_DRIVER(dev, "[0x%02x]: %8ph", offset,
				     buf + offset);
	}
	/* disable pc aux access */
	dptxwr(it6505, 0x23, 0x40);

	return 0;
}

static int it6505_get_modes(struct drm_connector *connector)
{
	struct it6505 *it6505 = connector_to_it6505(connector);
	int err, num_modes = 0;
	struct device *dev = &it6505->client->dev;

	it6505->train_fail_hpd = TRAIN_FAIL_HPD_COUNT;
	if (it6505->edid)
		return drm_add_edid_modes(connector, it6505->edid);

	mutex_lock(&it6505->lock);
	it6505_termination_on(it6505);

	it6505->edid =
		drm_do_get_edid(&it6505->connector, dptx_get_edidblock, it6505);
	if (!it6505->edid) {
		DRM_DEV_ERROR(dev, "Failed to read EDID");
		goto unlock;
	}

	err = drm_connector_update_edid_property(connector, it6505->edid);
	if (err) {
		DRM_DEV_ERROR(dev, "Failed to update EDID property: %d", err);
		goto unlock;
	}

	num_modes = drm_add_edid_modes(connector, it6505->edid);

unlock:
	mutex_unlock(&it6505->lock);

	return num_modes;
}

static const struct drm_connector_helper_funcs it6505_connector_helper_funcs = {
	.get_modes = it6505_get_modes,
};

static enum drm_connector_status it6505_detect(struct drm_connector *connector,
					       bool force)
{
	struct it6505 *it6505 = connector_to_it6505(connector);

	if (gpiod_get_value(it6505->pdata.gpiod_hpd))
		return connector_status_disconnected;

	return connector_status_connected;
}

static const struct drm_connector_funcs it6505_connector_funcs = {
	.fill_modes = drm_helper_probe_single_connector_modes,
	.detect = it6505_detect,
	.destroy = drm_connector_cleanup,
	.reset = drm_atomic_helper_connector_reset,
	.atomic_duplicate_state = drm_atomic_helper_connector_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_connector_destroy_state,
};

static ssize_t it6505_aux_transfer(struct drm_dp_aux *aux,
				   struct drm_dp_aux_msg *msg)
{
	return 0;
}

static int it6505_extcon_notifier(struct notifier_block *self,
				  unsigned long event, void *ptr)
{
	struct it6505 *it6505 = container_of(self, struct it6505, event_nb);

	schedule_work(&it6505->extcon_wq);
	return NOTIFY_DONE;
}

static void it6505_extcon_work(struct work_struct *work)
{
	struct it6505 *it6505 = container_of(work, struct it6505, extcon_wq);
	int state = extcon_get_state(it6505->extcon, EXTCON_DISP_DP);
	struct device *dev = &it6505->client->dev;

	down(&it6505->sem_notifier);
	DRM_DEV_DEBUG_DRIVER(dev, "EXTCON_DISP_DP = %d", state);
	if (state > 0) {
		it6505_poweron(it6505);
	} else {
		drm_helper_hpd_irq_event(it6505->connector.dev);
		it6505_poweroff(it6505);
	}
	up(&it6505->sem_notifier);
}

static int it6505_use_notifier_module(struct it6505 *it6505)
{
	int ret;
	struct device *dev = &it6505->client->dev;

	it6505->event_nb.notifier_call = it6505_extcon_notifier;
	INIT_WORK(&it6505->extcon_wq, it6505_extcon_work);
	ret = devm_extcon_register_notifier(&it6505->client->dev,
					    it6505->extcon, EXTCON_DISP_DP,
					    &it6505->event_nb);
	if (ret) {
		DRM_DEV_ERROR(dev, "failed to register notifier for DP");
		return ret;
	}
	return 0;
}

static int it6505_bridge_attach(struct drm_bridge *bridge)
{
	struct it6505 *it6505 = bridge_to_it6505(bridge);
	struct device *dev;
	int err;

	dev = &it6505->client->dev;
	if (!bridge->encoder) {
		DRM_DEV_ERROR(dev, "Parent encoder object not found");
		return -ENODEV;
	}

	err = drm_connector_init(bridge->dev, &it6505->connector,
				 &it6505_connector_funcs,
				 DRM_MODE_CONNECTOR_DisplayPort);
	if (err) {
		DRM_DEV_ERROR(dev, "Failed to initialize connector: %d", err);
		goto unregister_aux;
	}

	drm_connector_helper_add(&it6505->connector,
				 &it6505_connector_helper_funcs);

	err = drm_connector_register(&it6505->connector);
	if (err) {
		DRM_DEV_ERROR(dev, "Failed to register connector: %d", err);
		goto unregister_aux;
	}

	it6505->connector.polled = DRM_CONNECTOR_POLL_HPD;

	err = drm_connector_attach_encoder(&it6505->connector, bridge->encoder);
	if (err) {
		DRM_DEV_ERROR(dev, "Failed to link up connector to encoder: %d",
			      err);
		goto unregister_connector;
	}

	err = it6505_use_notifier_module(it6505);
	if (err < 0) {
		goto unregister_connector;
	}

	schedule_work(&it6505->extcon_wq);

	return 0;

unregister_connector:
	drm_connector_unregister(&it6505->connector);
unregister_aux:
	drm_dp_aux_unregister(&it6505->aux);
	return err;
}

static void it6505_bridge_detach(struct drm_bridge *bridge)
{
	struct it6505 *it6505 = bridge_to_it6505(bridge);

	devm_extcon_unregister_notifier(&it6505->client->dev, it6505->extcon,
					EXTCON_DISP_DP, &it6505->event_nb);
	flush_work(&it6505->extcon_wq);
	drm_connector_unregister(&it6505->connector);
	drm_dp_aux_unregister(&it6505->aux);
}

static enum drm_mode_status
it6505_bridge_mode_valid(struct drm_bridge *bridge,
			 const struct drm_display_mode *mode)
{
	if (mode->flags & DRM_MODE_FLAG_INTERLACE)
		return MODE_NO_INTERLACE;

	/* Max 1200p at 5.4 Ghz, one lane */
	if (mode->clock > 80000)
		return MODE_CLOCK_HIGH;

	return MODE_OK;
}

static int it6505_send_video_infoframe(struct it6505 *it6505,
				       struct hdmi_avi_infoframe *frame)
{
	u8 buffer[HDMI_INFOFRAME_SIZE(AVI)];
	int err, len;
	struct device *dev = &it6505->client->dev;

	len = hdmi_avi_infoframe_pack(frame, buffer, sizeof(buffer));
	if (len < 0) {
		DRM_DEV_ERROR(dev, "Failed to pack AVI infoframe: %d\n", len);
		return len;
	}

	err = dptxset(it6505, 0xe8, 1, 0);
	if (err)
		return err;

	err = regmap_bulk_write(it6505->regmap, 0xe9,
				buffer + HDMI_INFOFRAME_HEADER_SIZE,
				len - HDMI_INFOFRAME_HEADER_SIZE);
	if (err)
		return err;

	err = dptxset(it6505, 0xe8, 1, 1);
	if (err)
		return err;

	return 0;
}

static void it6505_bridge_mode_set(struct drm_bridge *bridge,
				   struct drm_display_mode *mode,
				   struct drm_display_mode *adjusted_mode)
{
	struct it6505 *it6505 = bridge_to_it6505(bridge);
	struct hdmi_avi_infoframe frame;
	int err;
	struct device *dev = &it6505->client->dev;

	mutex_lock(&it6505->lock);
	err = drm_hdmi_avi_infoframe_from_display_mode(&frame, adjusted_mode,
						       false);
	if (err) {
		DRM_DEV_ERROR(dev, "Failed to setup AVI infoframe: %d", err);
		goto unlock;
	}
	it6505->vid_info.base.id = adjusted_mode->base.id;
	strlcpy(it6505->vid_info.name, adjusted_mode->name,
		DRM_DISPLAY_MODE_LEN);
	it6505->vid_info.type = adjusted_mode->type;
	it6505->vid_info.flags = adjusted_mode->flags;
	err = it6505_send_video_infoframe(it6505, &frame);
	if (err)
		DRM_DEV_ERROR(dev, "Failed to send AVI infoframe: %d", err);

unlock:
	mutex_unlock(&it6505->lock);
}

static void dptx_set_aud_fmt(struct it6505 *it6505, enum it6505_aud_sel audsel,
			     unsigned int audch)
{
	unsigned int audsrc;
	/* I2S MODE */
	dptxwr(it6505, 0xB9,
	       (it6505->audwordlength << 5) | (it6505->i2s_data_seq << 4) |
		       (it6505->i2s_ws_channel << 3) |
		       (it6505->i2s_data_delay << 2) |
		       (it6505->i2s_justified << 1) | it6505->i2s_input_fmt);
	if (audsel == SPDIF) {
		dptxwr(it6505, 0xBA, 0x00);
		/* 0x30 = 128*FS */
		dptxset(it6505, 0x11, 0xF0, 0x30);
	} else {
		dptxwr(it6505, 0xBA, 0xe4);
	}

	dptxwr(it6505, 0xBB, 0x00);
	dptxwr(it6505, 0xBC, 0x00);
	audsrc = 1;

	if (audch > 2)
		audsrc |= 2;

	if (audch > 4)
		audsrc |= 4;

	if (audch == 8)
		audsrc |= 8;

	audsrc |= audsel << 4;

	dptxwr(it6505, 0xB8, audsrc);
}

static void dptx_set_aud_chsts(struct it6505 *it6505,
			       enum it6505_aud_type audtype,
			       enum it6505_aud_fs audfs)
{
	/* Channel Status */
	dptxwr(it6505, 0xBF, audtype << 1);
	dptxwr(it6505, 0xC0, 0x00);
	dptxwr(it6505, 0xC1, 0x00);
	dptxwr(it6505, 0xC2, audfs);
	switch (it6505->audwordlength) {
	case AUD16BIT:
		dptxwr(it6505, 0xC3, ((~audfs) << 4) + 0x02);
		break;

	case AUD18BIT:
		dptxwr(it6505, 0xC3, ((~audfs) << 4) + 0x04);
		break;

	case AUD20BIT:
		dptxwr(it6505, 0xC3, ((~audfs) << 4) + 0x03);
		break;

	case AUD24BIT:
		dptxwr(it6505, 0xC3, ((~audfs) << 4) + 0x0B);
		break;
	}
}

static void dptx_set_audio_infoframe(struct it6505 *it6505, unsigned int audch)
{
	struct device *dev = &it6505->client->dev;

	dptxwr(it6505, 0xf7, audch - 1);

	switch (audch) {
	case 2:
		dptxwr(it6505, 0xF9, 0x00);
		break;
	case 3:
		dptxwr(it6505, 0xF9, 0x01);
		break;
	case 4:
		dptxwr(it6505, 0xF9, 0x03);
		break;
	case 5:
		dptxwr(it6505, 0xF9, 0x07);
		break;
	case 6:
		dptxwr(it6505, 0xF9, 0x0B);
		break;
	case 7:
		dptxwr(it6505, 0xF9, 0x0F);
		break;
	case 8:
		dptxwr(it6505, 0xF9, 0x1F);
		break;
	default:
		DRM_DEV_ERROR(dev, "audio channel number error: %u", audch);
	}
	/* Enable Audio InfoFrame */
	dptxset(it6505, 0xE8, 0x22, 0x22);
}

static void it6505_set_audio(struct it6505 *it6505, enum it6505_aud_sel audsel,
			     enum it6505_aud_type audtype,
			     enum it6505_aud_fs audfs, unsigned int audch)
{
	/* Audio Clock Domain Reset */
	dptxset(it6505, 0x05, 0x02, 0x02);
	/* Audio mute */
	dptxset(it6505, 0xD3, 0x20, 0x20);
	/* Release Audio Clock Domain Reset */
	dptxset(it6505, 0x05, 0x02, 0x00);

	dptx_set_aud_chsts(it6505, audtype, audfs);
	dptx_set_audio_infoframe(it6505, audch);
	dptx_set_aud_fmt(it6505, audsel, audch);
	/* Enable Enhanced Audio TimeStmp Mode */
	dptxset(it6505, 0xD4, 0x04, 0x04);
	/* Disable Full Audio Packet */
	dptxset(it6505, 0xBB, 0x10, 0x00);

	dptxwr(it6505, 0xDE, 0x00);
	dptxwr(it6505, 0xDF, 0x80);
	dptxwr(it6505, 0xE0, 0x00);
	dptxset(it6505, 0xD3, 0x20, 0x00);

	/* Clear Video M Error Interrupt */
	dptxset(it6505, 0x08, 0x08, 0x08);
	/* Clear Audio FIFO OverFlow Interrupt */
	dptxset(it6505, 0x07, 0x04, 0x04);
}

/***************************************************************************
 * DPCD Read and EDID
 ***************************************************************************/

static unsigned int dptx_dpcdrd(struct it6505 *it6505, unsigned long offset)
{
	unsigned int startadr0, startadr1, startadr2;

	startadr0 = (unsigned int)((offset >> 0) & 0xFF);
	startadr1 = (unsigned int)((offset >> 8) & 0xFF);
	startadr2 = (unsigned int)((offset >> 16) & 0x0F);
	/* Enable PC Aux Access */
	dptxwr(it6505, 0x23, (0 << 6) + 0x02);
	/* Start Address[7:0] */
	dptxwr(it6505, 0x24, startadr0);
	/* Start Address[15:8] */
	dptxwr(it6505, 0x25, startadr1);
	/* WriteNum[3:0]+StartAdr[19:16] */
	dptxwr(it6505, 0x26, startadr2);
	/* Aux Read Fire */
	dptxwr(it6505, 0x2B, 0x00);
	dptx_auxwait(it6505);
	/* Disable PC Aux Access */
	dptxwr(it6505, 0x23, (0 << 6) + 0x00);

	dptxrd(it6505, 0x2C, &startadr0);

	return startadr0;
}

static int dptx_dpcdwr(struct it6505 *it6505, unsigned long offset,
		       unsigned long datain)
{
	unsigned int startadr0, startadr1, startadr2;

	startadr0 = (unsigned int)(offset >> 0) & 0xFF;
	startadr1 = (unsigned int)(offset >> 8) & 0xFF;
	startadr2 = (unsigned int)(offset >> 16) & 0x0F;
	/* Enable PC Aux Access */
	dptxwr(it6505, 0x23, (1 << 6) + 0x02);
	/* Start Address[7:0] */
	dptxwr(it6505, 0x24, startadr0);
	/* Start Address[15:8] */
	dptxwr(it6505, 0x25, startadr1);
	/* WriteNum[3:0]+StartAdr[19:16] */
	dptxwr(it6505, 0x26, startadr2);
	/* WriteData Byte 1 */
	dptxwr(it6505, 0x27, datain);
	/* Aux Write Fire */
	dptxwr(it6505, 0x2B, 0x05);
	dptx_auxwait(it6505);
	/* Aux Read Fire */
	dptxwr(it6505, 0x2B, 0x00);
	dptx_auxwait(it6505);
	/* Disable PC Aux Access */
	dptxwr(it6505, 0x23, (1 << 6) + 0x00);

	dptxrd(it6505, 0x2C, &startadr0);

	if (startadr0 != datain)
		return -EINVAL;

	return 0;
}

static void it6505_parse_dpcd(struct it6505 *it6505)
{
	u8 max_lanes, dpcd_rev;
	struct device *dev = &it6505->client->dev;
	u8 dpcd[16];
	int i;

	for (i = 0; i < 0x10; i++)
		dpcd[i] = dptx_dpcdrd(it6505, i);

	DRM_DEV_DEBUG_DRIVER(dev, "DPCD = %16ph", dpcd);

	dpcd_rev = dpcd[0];

	switch (dpcd[1]) {
	case 0x06:
		/* Does not support HBR. */
		it6505->hbr = false;
		break;

	case 0x0A:
		/* Support HBR. */
		it6505->hbr = true;
		break;

	default:
		DRM_DEV_ERROR(dev, "Unknown Maximum Link Rate: %u",
			      dpcd[1]);
		break;
	}

	max_lanes = dpcd[2] & 0x1F;
	if (max_lanes == 1 || max_lanes == 2 || max_lanes == 4) {
		it6505->lane = min(max_lanes, it6505->lane);
	} else {
		DRM_DEV_ERROR(dev, "Maximum Lane Count Error: %u", max_lanes);
	}

	/* Does not support Enhanced Framing Mode. */
	if (!(dpcd_rev >= 0x11 && dpcd[2] & BIT(7)))
		it6505->en_hframe = 0;

	/* Maximum Down-Spread: 0, No support SSC. */
	if (!(dpcd[3] & BIT(0)))
		it6505->en_ssc = 0;

	if (dptx_dpcdrd(it6505, 0x68028) & BIT(0)) {
		/* Sink support HDCP. */
		it6505->cp_capable = true;
	} else {
		/* Sink does not support HDCP. */
		it6505->cp_capable = false;
		it6505->en_hdcp = 0;
	}

	if (dptx_dpcdrd(it6505, 0x68028) & BIT(1)) {
		/* Downstream is repeater. */
		it6505->downstream_repeater = true;
	} else {
		/* Downstream is receiver. */
		it6505->downstream_repeater = false;
	}
}

static void it6505_enable_hdcp(struct it6505 *it6505)
{
	int i;
	u8 bksvs[5], c;
	struct device *dev = &it6505->client->dev;

	/* Disable CP_Desired */
	dptxset(it6505, 0x38, 0x0B, 0x00);
	dptxset(it6505, 0x05, 0x10, 0x10);

	usleep_range(1000, 1500);
	c = dptx_dpcdrd(it6505, 0x68028);
	DRM_DEV_DEBUG_DRIVER(dev, "DPCD[0x68028]: 0x%x\n", c);
	if (!c)
		return;

	dptxset(it6505, 0x05, 0x10, 0x00);
	/* Disable CP_Desired */
	dptxset(it6505, 0x38, 0x01, 0x00);
	/* Use R0' 100ms waiting */
	dptxset(it6505, 0x38, 0x08, 0x00);
	/* clear the repeater List Chk Done and fail bit */
	dptxset(it6505, 0x39, 0x30, 0x00);

	for (i = 0; i < 5; i++)
		bksvs[i] = dptx_dpcdrd(it6505, 0x68000 + i);

	DRM_DEV_DEBUG_DRIVER(dev, "Sink BKSV = %5ph", bksvs);

	/* Select An Generator */
	dptxset(it6505, 0x3A, 0x01, 0x01);
	/* Enable An Generator */
	dptxset(it6505, 0x3A, 0x02, 0x02);
	/* delay1ms(10);*/
	usleep_range(10000, 15000);
	/* Stop An Generator */
	dptxset(it6505, 0x3A, 0x02, 0x00);

	dptxset(it6505, 0x38, 0x01, 0x01);
	dptxset(it6505, 0x39, 0x01, 0x01);
}

static void it6505_lanespeed_setup(struct it6505 *it6505)
{
	if (!it6505->hbr) {
		dptxset(it6505, 0x16, 0x01, 0x01);
		dptxset(it6505, 0x5C, 0x02, 0x00);
	} else {
		dptxset(it6505, 0x16, 0x01, 0x00);
		dptxset(it6505, 0x5C, 0x02, 0x02);
	}
}

static void it6505_lane_swap(struct it6505 *it6505)
{
	int err;
	union extcon_property_value property;
	struct device *dev = &it6505->client->dev;

	err = extcon_get_property(it6505->extcon, EXTCON_DISP_DP,
				  EXTCON_PROP_USB_TYPEC_POLARITY, &property);
	if (err) {
		DRM_DEV_ERROR(dev, "get property fail!");
		return;
	}
	it6505->laneswap = property.intval;

	dptxset(it6505, 0x16, 0x08, it6505->laneswap ? 0x08 : 0x00);
	dptxset(it6505, 0x16, 0x06, (it6505->lane - 1) << 1);
	DRM_DEV_DEBUG_DRIVER(dev, "it6505->laneswap = 0x%x", it6505->laneswap);

	if (it6505->laneswap) {
		switch (it6505->lane) {
		case 1:
			dptxset(it6505, 0x5C, 0xF1, 0x81);
			break;
		case 2:
			dptxset(it6505, 0x5C, 0xF1, 0xC1);
			break;
		default:
			dptxset(it6505, 0x5C, 0xF1, 0xF1);
			break;
		}
	} else {
		switch (it6505->lane) {
		case 1:
			dptxset(it6505, 0x5C, 0xF1, 0x11);
			break;
		case 2:
			dptxset(it6505, 0x5C, 0xF1, 0x31);
			break;
		default:
			dptxset(it6505, 0x5C, 0xF1, 0xF1);
			break;
		}
	}
}

static void it6505_lane_config(struct it6505 *it6505)
{
	it6505_lanespeed_setup(it6505);
	it6505_lane_swap(it6505);
}

static void it6505_set_ssc(struct it6505 *it6505)
{
	dptxset(it6505, 0x16, 0x10, it6505->en_ssc << 4);
	if (it6505->en_ssc) {
		/* Enable 27M 4463 PPM SSC */
		dptx_chgbank(it6505, 1);
		dptxwr(it6505, 0x88, 0x9e);
		dptxwr(it6505, 0x89, 0x1c);
		dptxwr(it6505, 0x8A, 0x42);
		dptx_chgbank(it6505, 0);
		dptxwr(it6505, 0x58, 0x07);
		dptxwr(it6505, 0x59, 0x29);
		dptxwr(it6505, 0x5A, 0x03);
		/* Stamp Interrupt Step */
		dptxset(it6505, 0xD4, 0x30, 0x10);
		dptx_dpcdwr(it6505, 0x107, 0x10);
	} else {
		dptx_dpcdwr(it6505, 0x107, 0x00);
		dptxset(it6505, 0xD4, 0x30, 0x00);
	}
}

static void pclk_phase(struct it6505 *it6505)
{
	dptxset(it6505, 0x10, 0x03, PCLK_DELAY);
	dptxset(it6505, 0x12, 0x10, PCLK_INV << 4);
}

static void afe_driving_setting(struct it6505 *it6505)
{
	dptx_chgbank(it6505, 1);
	dptxwr(it6505, 0x7E, 0x93);
	dptxwr(it6505, 0x7F, 0x2A);
	dptxwr(it6505, 0x81, 0x85);
	dptx_chgbank(it6505, 0);
}

static void dptx_output(struct it6505 *it6505, unsigned int hbr,
			unsigned int lane, unsigned int laneswap,
			unsigned int en_ssc, unsigned int en_hframe)
{
	dptxwr(it6505, 0x05, 0x13);
	/* change bank 0 */
	dptxset(it6505, 0x0F, 0x01, 0x00);
	/* RegTxFFRst set */
	dptxset(it6505, 0x61, 0x02, 0x02);
	/* RegTxFFRst clear */
	dptxset(it6505, 0x61, 0x02, 0x00);
	dptxwr(it6505, 0x64, 0x10);
	dptxwr(it6505, 0x65, 0x80);
	dptxwr(it6505, 0x66, 0x10);
	dptxwr(it6505, 0x67, 0x4F);
	dptxwr(it6505, 0x68, 0x09);
	dptxwr(it6505, 0x69, 0xBA);
	dptxwr(it6505, 0x6A, 0x3B);
	dptxwr(it6505, 0x6B, 0x4B);
	dptxwr(it6505, 0x6C, 0x3E);
	dptxwr(it6505, 0x6D, 0x4F);
	dptxwr(it6505, 0x6E, 0x09);
	dptxwr(it6505, 0x6F, 0x56);
	dptxwr(it6505, 0x70, 0x0E);
	dptxwr(it6505, 0x71, 0x00);
	dptxwr(it6505, 0x72, 0x00);
	dptxwr(it6505, 0x73, 0x4F);
	dptxwr(it6505, 0x74, 0x09);
	dptxwr(it6505, 0x75, 0x00);
	dptxwr(it6505, 0x76, 0x00);
	dptxwr(it6505, 0x77, 0xE7);
	dptxwr(it6505, 0x78, 0x10);
	dptxwr(it6505, 0xE8, 0x00);
	dptxset(it6505, 0xCE, 0x70, 0x60);
	dptxset(it6505, 0xD0, 0xC0, 0x80);
	dptxwr(it6505, 0xCA, 0x4D);
	dptxwr(it6505, 0xC9, 0xF5);
	dptxwr(it6505, 0x5C, 0x02);

	dptx_dpcdwr(it6505, 0x600, 0x01);
	dptxset(it6505, 0x59, 0x01, 0x01);
	dptxset(it6505, 0x5A, 0x05, 0x01);
	dptxwr(it6505, 0x12, 0x01);
	dptxwr(it6505, 0xCB, 0x17);
	dptxwr(it6505, 0x11, 0x09);
	dptxwr(it6505, 0x20, 0x28);
	dptxset(it6505, 0x23, 0x30, 0x00);
	dptxset(it6505, 0x3A, 0x04, 0x04);
	dptxset(it6505, 0x15, 0x01, 0x01);
	dptxwr(it6505, 0x0C, 0x08);

	dptxset(it6505, 0x5F, 0x20, 0x00);
	it6505_lane_config(it6505);

	it6505_set_ssc(it6505);

	if (en_hframe) {
		dptxwr(it6505, 0xD3, 0x33);
		dptx_dpcdwr(it6505, 0x101, 0x80);
	} else {
		dptxwr(it6505, 0xD3, 0x32);
	}

	dptxset(it6505, 0x15, 0x02, 0x02);
	dptxset(it6505, 0x15, 0x02, 0x00);
	dptxset(it6505, 0x05, 0x03, 0x02);
	dptxset(it6505, 0x05, 0x03, 0x00);

	/* reg60[2] = InDDR */
	dptxwr(it6505, 0x60, 0x44);
	/* M444B24 format */
	dptxwr(it6505, 0x62, 0x01);
	/* select RGB Bypass CSC */
	dptxwr(it6505, 0x63, 0x00);

	pclk_phase(it6505);
	dptxset(it6505, 0x61, 0x01, 0x01);
	dptxwr(it6505, 0x06, 0xFF);
	dptxwr(it6505, 0x07, 0xFF);
	dptxwr(it6505, 0x08, 0xFF);

	dptxset(it6505, 0xd3, 0x30, 0x00);
	dptxset(it6505, 0xd4, 0x41, 0x41);
	dptxset(it6505, 0xe8, 0x11, 0x11);

	afe_driving_setting(it6505);
	dptxwr(it6505, 0x17, 0x04);
	dptxwr(it6505, 0x17, 0x01);
}

static void dptx_process_sys_wait(struct it6505 *it6505)
{
	u8 dpcd1[0x09], dpcd2[0x18];
	int i, reg0e, reg0d, len1, len2;
	struct device *dev = &it6505->client->dev;

	dptxrd(it6505, 0x0E, &reg0e);
	len1 = ARRAY_SIZE(dpcd1);
	len2 = ARRAY_SIZE(dpcd2);
	DRM_DEV_DEBUG_DRIVER(dev, "SYS_WAIT state, reg0E = 0x%x", reg0e);

	for (i = 0; i < len1; i++)
		dpcd1[i] = dptx_dpcdrd(it6505, 0x100 + i);
	DRM_DEV_DEBUG_DRIVER(dev, "dpcd[0x100] = %*ph", len1, dpcd1);

	for (i = 0; i < len2; i++)
		dpcd2[i] = dptx_dpcdrd(it6505, 0x200 + i);
	DRM_DEV_DEBUG_DRIVER(dev, "dpcd[0x200] = %*ph", len2, dpcd2);

	if (reg0e & BIT(4)) {
		if (it6505->en_audio)
			it6505_set_audio(it6505, it6505->aud_sel,
					 it6505->aud_type, it6505->aud_fs,
					 it6505->aud_ch);

		if (it6505->cp_capable) {
			if (it6505->en_hdcp) {
				dptx_sys_chg(it6505, SYS_ReHDCP);
			} else {
				dptx_sys_chg(it6505, SYS_NOROP);
			}
		} else {
			dptx_sys_chg(it6505, SYS_NOROP);
		}
	} else {
		dptxrd(it6505, 0x0D, &reg0d);
		DRM_DEV_DEBUG_DRIVER(
			dev,
			"Auto Link Training failed: reg0E = 0x%x, reg0D = 0x%x",
			reg0e, reg0d);

		if (it6505->auto_train_retry > 0) {
			it6505->auto_train_retry--;
			dptx_sys_chg(it6505, SYS_AUTOTRAIN);
		} else {
			dptx_dpcdwr(it6505, 0x102, 0x00);
			if (it6505->train_fail_hpd > 0) {
				it6505->train_fail_hpd--;
				dptx_sys_chg(it6505, SYS_HPD);
			} else {
				dptx_sys_chg(it6505, SYS_TRAINFAIL);
			}
		}
	}
}

static void dptx_process_sys_hpd(struct it6505 *it6505)
{
	it6505_parse_dpcd(it6505);

	it6505->auto_train_retry = AUTO_TRAIN_RETRY_COUNT;
	dptx_sys_chg(it6505, SYS_AUTOTRAIN);
}

static void dptx_process_sys_autotrain(struct it6505 *it6505)
{
	int reg0e, i;
	dptx_output(it6505, it6505->hbr, it6505->lane, it6505->laneswap,
		    it6505->en_ssc, it6505->en_hframe);

	/*
	 * Waiting for training done flag.
	 * Because we don't know how long this step will take, poll with a 1ms
	 * wait.
	 */
	for (i = 0; i < TRAIN_DONE_WAIT_COUNT; i++) {
		usleep_range(1000, 2000);
		dptxrd(it6505, 0x0E, &reg0e);
		if (reg0e & BIT(4))
			break;
	}

	dptx_sys_chg(it6505, SYS_WAIT);
}

static void dptx_process_sys_rehdcp(struct it6505 *it6505)
{
	it6505_enable_hdcp(it6505);
}

static void it6505_sys_fsm_work(struct work_struct *work)
{
	struct it6505 *it6505 = container_of(work, struct it6505, sys_fsm_wq);
	struct device *dev = &it6505->client->dev;

	if (it6505->status != SYS_UNPLUG && !dptx_getsinkhpd(it6505))
		dptx_sys_chg(it6505, SYS_UNPLUG);

	DRM_DEV_DEBUG_DRIVER(dev, "sys_fsm_work: %s",
			     state_string[it6505->status]);
	switch (it6505->status) {
	case SYS_WAIT:
		dptx_process_sys_wait(it6505);
		break;
	case SYS_HPD:
		dptx_process_sys_hpd(it6505);
		break;
	case SYS_AUTOTRAIN:
		dptx_process_sys_autotrain(it6505);
		break;
	case SYS_ReHDCP:
		dptx_process_sys_rehdcp(it6505);
		break;
	default:
		break;
	}
}

static int sha1_digest(struct it6505 *it6505, u8 *sha1_input, unsigned int size,
		       u8 *output_av)
{
	struct shash_desc *desc;
	struct crypto_shash *tfm;
	int err;
	struct device *dev = &it6505->client->dev;

	tfm = crypto_alloc_shash("sha1", 0, 0);
	if (IS_ERR(tfm)) {
		DRM_DEV_ERROR(dev, "crypto_alloc_shash sha1 failed");
		return PTR_ERR(tfm);
	}
	desc = kzalloc(sizeof(*desc) + crypto_shash_descsize(tfm), GFP_KERNEL);
	if (!desc) {
		crypto_free_shash(tfm);
		return -ENOMEM;
	}

	desc->tfm = tfm;
	err = crypto_shash_digest(desc, sha1_input, size, output_av);
	if (err)
		DRM_DEV_ERROR(dev, "crypto_shash_digest sha1 failed");

	crypto_free_shash(tfm);
	kfree(desc);
	return err;
}

static int it6505_makeup_sha1_input(struct it6505 *it6505)
{
	int msgcnt = 0, i;
	unsigned int value;
	struct device *dev = &it6505->client->dev;
	u8 am0[8];
	u8 binfo[2];

	dptxset(it6505, 0x3A, 0x20, 0x20);
	for (i = 0; i < 8; i++) {
		dptxrd(it6505, 0x4C + i, &value);
		am0[i] = value;
	}
	DRM_DEV_DEBUG_DRIVER(dev, "read am0 = %8ph", am0);
	dptxset(it6505, 0x3A, 0x20, 0x00);

	binfo[0] = dptx_dpcdrd(it6505, 0x6802A);
	binfo[1] = dptx_dpcdrd(it6505, 0x6802B);
	DRM_DEV_DEBUG_DRIVER(dev, "read Binfo 0x%x 0x%x", binfo[0], binfo[1]);

	for (i = 0; i < (binfo[0] & 0x7F); i++) {
		it6505->shainput[msgcnt] =
			dptx_dpcdrd(it6505, 0x6802C + (i % 3) * 5);
		msgcnt++;
		it6505->shainput[msgcnt] =
			dptx_dpcdrd(it6505, 0x6802D + (i % 3) * 5);
		msgcnt++;
		it6505->shainput[msgcnt] =
			dptx_dpcdrd(it6505, 0x6802E + (i % 3) * 5);
		msgcnt++;
		it6505->shainput[msgcnt] =
			dptx_dpcdrd(it6505, 0x6802F + (i % 3) * 5);
		msgcnt++;
		it6505->shainput[msgcnt] =
			dptx_dpcdrd(it6505, 0x68030 + (i % 3) * 5);
		msgcnt++;

		DRM_DEV_DEBUG_DRIVER(dev, "KSV List %d device : %5ph", i,
				     it6505->shainput + i * 5);
	}
	it6505->shainput[msgcnt++] = binfo[0];
	it6505->shainput[msgcnt++] = binfo[1];
	for (i = 0; i < 8; i++)
		it6505->shainput[msgcnt++] = am0[i];

	return msgcnt;
}

static void it6505_check_sha1_result(struct it6505 *it6505)
{
	unsigned int i, shapass;
	struct device *dev = &it6505->client->dev;

	for (i = 0; i < 5; i++)
		DRM_DEV_DEBUG_DRIVER(dev, "av %d: %4ph", i, it6505->av[i]);

	shapass = 1;
	for (i = 0; i < 5; i++) {
		it6505->bv[i][0] = dptx_dpcdrd(it6505, 0x68017 + i * 4);
		it6505->bv[i][1] = dptx_dpcdrd(it6505, 0x68016 + i * 4);
		it6505->bv[i][2] = dptx_dpcdrd(it6505, 0x68015 + i * 4);
		it6505->bv[i][3] = dptx_dpcdrd(it6505, 0x68014 + i * 4);
		DRM_DEV_DEBUG_DRIVER(dev, "bv %d: %4ph", i, it6505->bv[i]);
		if ((it6505->bv[i][0] != it6505->av[i][0]) ||
		    (it6505->bv[i][1] != it6505->av[i][1]) ||
		    (it6505->bv[i][2] != it6505->av[i][2]) ||
		    (it6505->bv[i][3] != it6505->av[i][3])) {
			shapass = 0;
		}
	}
	if (shapass) {
		dptxset(it6505, 0x39, BIT(4), BIT(4));
	} else {
		dptxset(it6505, 0x39, BIT(5), BIT(5));
	}
}

static void hpd_irq(struct it6505 *it6505)
{
	unsigned int dpcd201, dpcd202, dpcd203, dpcd204;
	unsigned int aux_busy_cnt, aux_busy, value;
	unsigned int bstatus;
	int len;
	struct device *dev = &it6505->client->dev;

	dpcd201 = dptx_dpcdrd(it6505, 0x201);
	dpcd204 = dptx_dpcdrd(it6505, 0x204);

	DRM_DEV_DEBUG_DRIVER(dev, "dpcd201 = 0x%x, dpcd204 = 0x%x", dpcd201,
			     dpcd204);

	if (dpcd201 & BIT(2)) {
		dptxrd(it6505, 0x38, &value);
		bstatus = dptx_dpcdrd(it6505, 0x68029);
		DRM_DEV_DEBUG_DRIVER(dev, "reg38 = 0x%x, bstatus = 0x%x", value,
				     bstatus);
		if (value & BIT(0) &&
		    (!it6505->cp_done || bstatus & BIT(2))) {
			/* Trigger CP_IRQ to HDCP engine */
			dptxset(it6505, 0x39, 0x02, 0x02);
			aux_busy_cnt = 0;
			do {
				usleep_range(1000, 1500);
				aux_busy_cnt++;
				dptxrd(it6505, 0x2B, &value);
				aux_busy = (value & BIT(5)) >> 5;
			} while (aux_busy && aux_busy_cnt < 20);

			if (aux_busy) {
				DRM_DEV_ERROR(dev, "AUX Busy Period!");
			} else {
				bstatus = dptx_dpcdrd(it6505, 0x68029);
				DRM_DEV_DEBUG_DRIVER(dev, "bstatus = 0x%x",
						     bstatus);
			}
		}

		if (bstatus & BIT(0)) {
			/* HDCP KSV list ready */
			len = it6505_makeup_sha1_input(it6505);
			sha1_digest(it6505, it6505->shainput, len,
				    (u8 *)it6505->av);

			it6505_check_sha1_result(it6505);
		}
		if (bstatus & BIT(2)) {
			// Link Integrity Fail, restart HDCP
			dptx_sys_chg(it6505, SYS_ReHDCP);
		}
	}

	if ((dpcd204 & BIT(7)) == 0x80) {
		dpcd202 = dptx_dpcdrd(it6505, 0x202);
		dpcd203 = dptx_dpcdrd(it6505, 0x203);
		DRM_DEV_DEBUG_DRIVER(dev, "dpcd202 = 0x%x, dpcd203 = 0x%x",
				     dpcd202, dpcd203);

		if ((it6505->lane == 1 && (dpcd202 & 0x04) != 0x04) ||
		    (it6505->lane == 2 && (dpcd202 & 0x44) != 0x44) ||
		    (it6505->lane == 4 &&
		     ((dpcd202 & 0x44) != 0x44 || (dpcd203 & 0x44) != 0x44)) ||
		    (it6505->lane == 1 && (dpcd203 & 0x40) != 0x40) ||
		    (it6505->lane == 2 && (dpcd203 & 0x44) != 0x44) ||
		    (it6505->lane == 4 &&
		     ((dpcd203 & 0x44) != 0x44 || (dpcd202 & 0x44) != 0x44)) ||
		    (dpcd204 & 0x01) != 0x01) {
			// Link Re-Training
			dptxset(it6505, 0xD3, 0x30, 0x30);
			dptxset(it6505, 0xE8, 0x33, 0x00);
			dptx_sys_chg(it6505, SYS_HPD);
		}
	}
}

static void it6505_check_reg06(struct it6505 *it6505, unsigned int reg06)
{
	unsigned int rddata, err;
	union extcon_property_value property;
	struct device *dev = &it6505->client->dev;

	if (reg06 & BIT(0)) {
		/* hpd pin status change */
		drm_helper_hpd_irq_event(it6505->connector.dev);
		dptxrd(it6505, 0x0D, &rddata);
		if (rddata & BIT(1)) {
			err = extcon_get_property(
				it6505->extcon, EXTCON_DISP_DP,
				EXTCON_PROP_USB_TYPEC_POLARITY, &property);
			if (err < 0) {
				DRM_DEV_ERROR(
					dev,
					"Get EXTCON_DISP_DP property failed");
			} else {
				it6505->laneswap = property.intval;
				dptx_sys_chg(it6505, SYS_HPD);
			}
		} else {
			dptx_sys_chg(it6505, SYS_UNPLUG);
		}
	}

	if (it6505->cp_capable) {
		if (reg06 & BIT(3)) {
			/* HDCP encryption Fail Interrupt */
			it6505->cp_done = 0;
			it6505->en_hdcp = 0;
			if (it6505->downstream_repeater)
				hpd_irq(it6505);
		}

		if (reg06 & BIT(4)) {
			/* HDCP encryption Done Interrupt */
			it6505->cp_done = 1;
			it6505->en_hdcp = 1;
			dptx_sys_chg(it6505, SYS_NOROP);
		}
	}

	if (reg06 & BIT(1)) {
		/* HPD IRQ Interrupt */
		hpd_irq(it6505);
	}
}

static void it6505_check_reg07(struct it6505 *it6505, unsigned int reg07)
{
	if (it6505->status == SYS_UNPLUG)
		return;

	if (it6505->en_audio && (reg07 & BIT(2))) {
		/* Audio FIFO OverFlow Interrupt */
		dptxset(it6505, 0xD3, 0x20, 0x20);
		dptxset(it6505, 0xE8, 0x22, 0x00);
		dptxset(it6505, 0xB8, 0x80, 0x80);
		dptxset(it6505, 0xB8, 0x80, 0x00);
		it6505_set_audio(it6505, it6505->aud_sel, it6505->aud_type,
				 it6505->aud_fs, it6505->aud_ch);
	}
}

static void it6505_check_reg08(struct it6505 *it6505, unsigned int reg08)
{
	if (it6505->status == SYS_UNPLUG)
		return;

	if (reg08 & BIT(4)) {
		/* Link Training Fail Interrupt, restart training */
		dptx_sys_chg(it6505, SYS_AUTOTRAIN);
	}

	if (reg08 & BIT(7)) {
		/* IO Latch FIFO OverFlow Interrupt */
		dptxset(it6505, 0x61, 0x02, 0x02);
		dptxset(it6505, 0x61, 0x02, 0x00);
	}
}

static void it6505_dptx_irq(struct it6505 *it6505)
{
	unsigned int reg06, reg07, reg08, reg0d;
	struct device *dev = &it6505->client->dev;

	dptxrd(it6505, 0x06, &reg06);
	dptxrd(it6505, 0x07, &reg07);
	dptxrd(it6505, 0x08, &reg08);
	dptxrd(it6505, 0x0D, &reg0d);

	dptxwr(it6505, 0x06, reg06);
	dptxwr(it6505, 0x07, reg07);
	dptxwr(it6505, 0x08, reg08);

	DRM_DEV_DEBUG_DRIVER(dev, "reg06 = 0x%02x", reg06);
	DRM_DEV_DEBUG_DRIVER(dev, "reg07 = 0x%02x", reg07);
	DRM_DEV_DEBUG_DRIVER(dev, "reg08 = 0x%02x", reg08);
	DRM_DEV_DEBUG_DRIVER(dev, "reg0d = 0x%02x", reg0d);

	if (reg06 != 0)
		it6505_check_reg06(it6505, reg06);

	if (reg07 != 0)
		it6505_check_reg07(it6505, reg07);

	if (reg08 != 0)
		it6505_check_reg08(it6505, reg08);
}

static void it6505_bridge_enable(struct drm_bridge *bridge)
{
	struct it6505 *it6505 = bridge_to_it6505(bridge);

	dptx_sys_chg(it6505, SYS_HPD);
}

static void it6505_bridge_disable(struct drm_bridge *bridge)
{
	struct it6505 *it6505 = bridge_to_it6505(bridge);

	dptx_sys_chg(it6505, SYS_UNPLUG);
}

static const struct drm_bridge_funcs it6505_bridge_funcs = {
	.attach = it6505_bridge_attach,
	.detach = it6505_bridge_detach,
	.mode_valid = it6505_bridge_mode_valid,
	.mode_set = it6505_bridge_mode_set,
	.enable = it6505_bridge_enable,
	.disable = it6505_bridge_disable,
};

static irqreturn_t it6505_intp_threaded_handler(int unused, void *data)
{
	struct it6505 *it6505 = data;

	down(&it6505->sem_notifier);

	it6505_dptx_irq(it6505);

	up(&it6505->sem_notifier);
	return IRQ_HANDLED;
}

static int it6505_init_pdata(struct it6505 *it6505)
{
	struct it6505_platform_data *pdata = &it6505->pdata;
	struct device *dev = &it6505->client->dev;

	/* 1.0V digital core power regulator  */
	pdata->pwr18 = devm_regulator_get(dev, "pwr18");
	if (IS_ERR(pdata->pwr18)) {
		DRM_DEV_ERROR(dev, "pwr18 regulator not found");
		return PTR_ERR(pdata->pwr18);
	}

	pdata->ovdd = devm_regulator_get(dev, "ovdd");
	if (IS_ERR(pdata->ovdd)) {
		DRM_DEV_ERROR(dev, "ovdd regulator not found");
		return PTR_ERR(pdata->ovdd);
	}

	/* GPIO for HPD */
	pdata->gpiod_hpd = devm_gpiod_get(dev, "hpd", GPIOD_IN);
	if (IS_ERR(pdata->gpiod_hpd))
		return PTR_ERR(pdata->gpiod_hpd);

	/* GPIO for chip reset */
	pdata->gpiod_reset = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);

	return PTR_ERR_OR_ZERO(pdata->gpiod_reset);
}

static ssize_t print_timing_show(struct device *dev,
				 struct device_attribute *attr, char *buf)
{
	struct it6505 *it6505 = dev_get_drvdata(dev);
	struct drm_display_mode *vid = &it6505->vid_info;
	char *str = buf, *end = buf + PAGE_SIZE;

	str += scnprintf(str, end - str, "---video timing---\n");
	str += scnprintf(str, end - str, "PCLK: %d.%03dMHz\n",
			 vid->clock / 1000, vid->clock % 1000);
	str += scnprintf(str, end - str, "HTotal: %d\n", vid->htotal);
	str += scnprintf(str, end - str, "HActive: %d\n", vid->hdisplay);
	str += scnprintf(str, end - str, "HFrontPorch: %d\n",
			 vid->hsync_start - vid->hdisplay);
	str += scnprintf(str, end - str, "HSyncWidth: %d\n",
			 vid->hsync_end - vid->hsync_start);
	str += scnprintf(str, end - str, "HBackPorch: %d\n",
			 vid->htotal - vid->hsync_end);
	str += scnprintf(str, end - str, "VTotal: %d\n", vid->vtotal);
	str += scnprintf(str, end - str, "VActive: %d\n", vid->vdisplay);
	str += scnprintf(str, end - str, "VFrontPorch: %d\n",
			 vid->vsync_start - vid->vdisplay);
	str += scnprintf(str, end - str, "VSyncWidth: %d\n",
			 vid->vsync_end - vid->vsync_start);
	str += scnprintf(str, end - str, "VBackPorch: %d\n",
			 vid->vtotal - vid->vsync_end);

	return str - buf;
}

static ssize_t sha_debug_show(struct device *dev, struct device_attribute *attr,
			      char *buf)
{
	int i = 0;
	char *str = buf, *end = buf + PAGE_SIZE;
	struct it6505 *it6505 = dev_get_drvdata(dev);

	str += scnprintf(str, end - str, "sha input:\n");
	for (i = 0; i < ARRAY_SIZE(it6505->shainput); i += 16)
		str += scnprintf(str, end - str, "%16ph\n",
				 it6505->shainput + i);

	str += scnprintf(str, end - str, "av:\n");
	for (i = 0; i < ARRAY_SIZE(it6505->av); i++)
		str += scnprintf(str, end - str, "%4ph\n", it6505->av[i]);

	str += scnprintf(str, end - str, "bv:\n");
	for (i = 0; i < ARRAY_SIZE(it6505->bv); i++)
		str += scnprintf(str, end - str, "%4ph\n", it6505->bv[i]);

	return end - str;
}

static ssize_t en_hdcp_show(struct device *dev, struct device_attribute *attr,
			    char *buf)
{
	struct it6505 *it6505 = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "%d\n", it6505->en_hdcp);
}

static ssize_t en_hdcp_store(struct device *dev, struct device_attribute *attr,
			     const char *buf, size_t count)
{
	struct it6505 *it6505 = dev_get_drvdata(dev);
	unsigned int reg3f, hdcp;

	if (!it6505->powered || it6505->status == SYS_UNPLUG) {
		DRM_DEV_ERROR(dev, "can not set en_hdcp");
		return -EINVAL;
	}

	if (kstrtoint(buf, 10, &it6505->en_hdcp) < 0)
		return -EINVAL;

	if (it6505->en_hdcp) {
		if (it6505->cp_capable) {
			dptx_sys_chg(it6505, SYS_ReHDCP);
		} else {
			// sink not support HDCP
			it6505->en_hdcp = 0;
		}
	} else {
		dptxset(it6505, 0x05, 0x10, 0x10);
		dptxset(it6505, 0x05, 0x10, 0x00);
		dptxrd(it6505, 0x3F, &reg3f);
		hdcp = (reg3f & BIT(7)) >> 7;
		if (hdcp) {
			DRM_DEV_ERROR(dev, "Failed to disable hdcp");
			it6505->en_hdcp = 1;
		}
	}
	return count;
}

static ssize_t en_audio_show(struct device *dev, struct device_attribute *attr,
			     char *buf)
{
	struct it6505 *it6505 = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "%d\n", it6505->en_audio);
}

static ssize_t en_audio_store(struct device *dev, struct device_attribute *attr,
			      const char *buf, size_t count)
{
	struct it6505 *it6505 = dev_get_drvdata(dev);

	if (!it6505->powered || it6505->status == SYS_UNPLUG) {
		DRM_DEV_ERROR(dev, "can not set en_audio");
		return -EINVAL;
	}

	if (kstrtoint(buf, 10, &it6505->en_audio) < 0)
		return -EINVAL;

	if (it6505->en_audio) {
		it6505_set_audio(it6505, it6505->aud_sel, it6505->aud_type,
				 it6505->aud_fs, it6505->aud_ch);
	} else {
		dptxset(it6505, 0x05, 0x02, 0x02);
		dptxset(it6505, 0x05, 0x02, 0x00);
	}

	return count;
}

static ssize_t power_status_store(struct device *dev,
				  struct device_attribute *attr,
				  const char *buf, size_t count)
{
	struct it6505 *it6505 = dev_get_drvdata(dev);
	int pwr;

	if (kstrtoint(buf, 10, &pwr) < 0)
		return -EINVAL;

	if (pwr)
		it6505_poweron(it6505);
	else
		it6505_poweroff(it6505);

	return count;
}

static ssize_t power_status_show(struct device *dev,
				 struct device_attribute *attr, char *buf)
{
	struct it6505 *it6505 = dev_get_drvdata(dev);

	return scnprintf(buf, PAGE_SIZE, "%d\n", it6505->powered);
}

static DEVICE_ATTR_RO(print_timing);
static DEVICE_ATTR_RO(sha_debug);
static DEVICE_ATTR_RW(en_hdcp);
static DEVICE_ATTR_RW(en_audio);
static DEVICE_ATTR_RW(power_status);

static const struct attribute *it6505_attrs[] = {
	&dev_attr_print_timing.attr,
	&dev_attr_sha_debug.attr,
	&dev_attr_en_hdcp.attr,
	&dev_attr_en_audio.attr,
	&dev_attr_power_status.attr,
	NULL,
};

static int it6505_i2c_probe(struct i2c_client *client,
			    const struct i2c_device_id *id)
{
	struct it6505 *it6505;
	struct it6505_platform_data *pdata;
	struct device *dev = &client->dev;
	struct extcon_dev *extcon;
	int err = 0, hpd_irq, intp_irq;

	it6505 = devm_kzalloc(&client->dev, sizeof(*it6505), GFP_KERNEL);
	if (!it6505)
		return -ENOMEM;

	mutex_init(&it6505->lock);

	pdata = &it6505->pdata;

	it6505->bridge.of_node = client->dev.of_node;
	it6505->client = client;
	i2c_set_clientdata(client, it6505);

	/* get extcon device from DTS */
	extcon = extcon_get_edev_by_phandle(dev, 0);
	if (PTR_ERR(extcon) == -EPROBE_DEFER)
		return -EPROBE_DEFER;
	if (IS_ERR(extcon)) {
		DRM_DEV_ERROR(dev, "can not get extcon device!");
		return -EINVAL;
	}

	it6505->extcon = extcon;
	INIT_WORK(&it6505->sys_fsm_wq, it6505_sys_fsm_work);

	err = it6505_init_pdata(it6505);
	if (err) {
		DRM_DEV_ERROR(dev, "Failed to initialize pdata: %d", err);
		return err;
	}

	it6505->regmap =
		devm_regmap_init_i2c(client, &it6505_bridge_regmap_config);
	if (IS_ERR(it6505->regmap)) {
		DRM_DEV_ERROR(dev, "regmap i2c init failed");
		return PTR_ERR(it6505->regmap);
	}

	hpd_irq = gpiod_to_irq(pdata->gpiod_hpd);

	if (hpd_irq < 0) {
		DRM_DEV_ERROR(dev, "Failed to get HPD IRQ: %d", hpd_irq);
		return -ENODEV;
	}

	intp_irq = client->irq;

	if (!intp_irq) {
		DRM_DEV_ERROR(dev, "Failed to get CABLE_DET and INTP IRQ");
		return -ENODEV;
	}

	err = devm_request_threaded_irq(&client->dev, intp_irq, NULL,
					it6505_intp_threaded_handler,
					IRQF_TRIGGER_FALLING | IRQF_ONESHOT,
					"it6505-intp", it6505);
	if (err) {
		DRM_DEV_ERROR(dev, "Failed to request INTP threaded IRQ: %d",
			      err);
		return err;
	}

	/* Register aux channel */
	it6505->aux.name = "DP-AUX";
	it6505->aux.dev = dev;
	it6505->aux.transfer = it6505_aux_transfer;
	err = drm_dp_aux_register(&it6505->aux);
	if (err < 0) {
		DRM_DEV_ERROR(dev, "Failed to register aux: %d", err);
		return err;
	}

	/* thread sequence control */
	sema_init(&it6505->sem_notifier, 1);
	err = sysfs_create_files(&client->dev.kobj, it6505_attrs);
	if (err) {
		drm_dp_aux_unregister(&it6505->aux);
		return err;
	}

	it6505->bridge.funcs = &it6505_bridge_funcs;
	drm_bridge_add(&it6505->bridge);
	return 0;
}

static int it6505_remove(struct i2c_client *client)
{
	struct it6505 *it6505 = i2c_get_clientdata(client);

	drm_bridge_remove(&it6505->bridge);
	sysfs_remove_files(&client->dev.kobj, it6505_attrs);
	kfree(it6505->edid);
	it6505->edid = NULL;
	drm_connector_unregister(&it6505->connector);
	drm_dp_aux_unregister(&it6505->aux);
	return 0;
}

static const struct i2c_device_id it6505_id[] = {
	{ "it6505", 0 },
	{ }
};

MODULE_DEVICE_TABLE(i2c, it6505_id);

static const struct of_device_id it6505_of_match[] = {
	{ .compatible = "ite,it6505" },
	{ }
};

struct i2c_driver it6505_i2c_driver = {
	.driver = {
		.name = "it6505_dptx",
		.owner = THIS_MODULE,
		.of_match_table = it6505_of_match,
	},
	.probe = it6505_i2c_probe,
	.remove = it6505_remove,
	.id_table = it6505_id,
};

static int __init it6505_init(void)
{
	i2c_add_driver(&it6505_i2c_driver);
	return 0;
}

static void __exit it6505_exit(void)
{
	i2c_del_driver(&it6505_i2c_driver);
}

module_init(it6505_init);
module_exit(it6505_exit);

MODULE_AUTHOR("Jitao Shi <jitao.shi@mediatek.com>");
MODULE_DESCRIPTION("IT6505 DisplayPort Transmitter driver");
MODULE_LICENSE("GPL v2");
