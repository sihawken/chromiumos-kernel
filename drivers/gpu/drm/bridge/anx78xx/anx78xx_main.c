/*
 * Copyright(c) 2016, Analogix Semiconductor.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * Based on anx7808 driver obtained from chromeos with copyright:
 * Copyright(c) 2013, Google Inc.
 *
 */
#include <linux/async.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/interrupt.h>
#include <linux/i2c.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of_gpio.h>
#include <linux/of_irq.h>
#include <linux/of_platform.h>
#include <linux/regmap.h>
#include <linux/types.h>
#include <linux/gpio/consumer.h>
#include <drm/drmP.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_crtc.h>
#include <drm/drm_crtc_helper.h>
#include <drm/drm_dp_helper.h>
#include <drm/drm_edid.h>

#include "anx78xx.h"

#define HDMI_DETECT_TIMEOUT_MS 5000
#define HDMI_DETECT_INTERVAL_MS 100
#define LINK_TRAIN_TIMEOUT_MS 2000
#define LINK_TRAIN_INTERVAL_MS 100
#define XTAL_CLK 270 /* 27M */
#define AUX_CH_BUFFER_SIZE 16
#define FW_VERSION 0x23

/*
 * _wait_for - magic (register) wait macro
 *
 * Does the right thing for modeset paths when run under kdgb or similar atomic
 * contexts. Note that it's important that we check the condition again after
 * having timed out, since the timeout could be due to preemption or similar and
 * we've never had a chance to check the condition before the timeout.
 */
#define _wait_for(COND, TO_MS, INTVL_MS) ({ \
	unsigned long timeout__ = jiffies + msecs_to_jiffies(TO_MS) + 1;\
	int ret__ = 0;							\
	while (!(COND)) {						\
		if (time_after(jiffies, timeout__)) {			\
			if (!(COND))					\
				ret__ = -ETIMEDOUT;			\
			break;						\
		}							\
		if (drm_can_sleep())  {					\
			usleep_range(INTVL_MS * 1000,			\
				(INTVL_MS + 5) * 1000);			\
		} else {						\
			cpu_relax();					\
		}							\
	}								\
	ret__;								\
})

#define wait_for(COND, TO_MS, INTVL_MS) _wait_for(COND, TO_MS, INTVL_MS)

struct anx78xx_platform_data {
	struct gpio_desc *gpiod_cable_det;
	struct gpio_desc *gpiod_pd;
	struct gpio_desc *gpiod_reset;
	struct gpio_desc *gpiod_v10;

	int cable_det_irq;
	int intp_irq;
};

struct anx78xx {
	struct drm_dp_aux aux;
	struct drm_bridge bridge;
	struct i2c_client *client;
	struct i2c_client *i2c_dummy[5];
	struct edid *edid;
	struct drm_connector connector;
	struct drm_dp_link link;
	struct anx78xx_platform_data *pdata;
	struct mutex lock;

	struct regmap *tx_p0;
	struct regmap *tx_p1;
	struct regmap *tx_p2;
	struct regmap *rx_p0;
	struct regmap *rx_p1;

	u8 dpcd[DP_RECEIVER_CAP_SIZE];

	bool powered;
	int ds_type;
};

static inline int anx78xx_set_bits(struct regmap *map, u8 reg, u8 mask)
{
	return regmap_update_bits(map, reg, mask, mask);
}

static inline int anx78xx_clear_bits(struct regmap *map, u8 reg, u8 mask)
{
	return regmap_update_bits(map, reg, mask, 0);
}

static int anx78xx_aux_wait(struct anx78xx *anx78xx)
{
	u8 retry_cnt;
	unsigned int regval;
	struct device *dev = &anx78xx->client->dev;

	retry_cnt = 150;
	while (--retry_cnt) {
		regmap_read(anx78xx->tx_p0, SP_DP_AUX_CH_CTRL2_REG, &regval);
		if (!(regval & SP_AUX_EN))
			break;
		usleep_range(2000, 4000);
	}

	if (retry_cnt == 0) {
		dev_err(dev, "aux operate failed!\n");
		return -ETIMEDOUT;
	}

	regmap_read(anx78xx->tx_p0, SP_AUX_CH_STATUS_REG, &regval);
	if (regval & SP_AUX_STATUS) {
		dev_err(dev, "wait aux operation status %.2x\n", regval);
		return -ETIMEDOUT;
	}

	return 0;
}

static void anx78xx_aux_address(struct anx78xx *anx78xx, unsigned int addr)
{
	regmap_write(anx78xx->tx_p0, SP_AUX_ADDR_7_0_REG, addr & 0xff);
	regmap_write(anx78xx->tx_p0, SP_AUX_ADDR_15_8_REG,
		     (addr & 0xff00) >> 8);

	/*
	 * DP AUX CH Address Register #2, only update bits[3:0]
	 * [7:4] RESERVED
	 * [3:0] AUX_ADDR[19:16], Register control AUX CH address.
	 */
	regmap_update_bits(anx78xx->tx_p0, SP_AUX_ADDR_19_16_REG,
			   SP_AUX_ADDR_19_16_MASK, (addr & 0xf0000) >> 16);

}

static ssize_t anx78xx_aux_transfer(struct drm_dp_aux *aux,
				    struct drm_dp_aux_msg *msg)
{
	int i, err;
	struct anx78xx *anx78xx = container_of(aux, struct anx78xx, aux);
	ssize_t ret = 0;
	u8 ctrl1 = msg->request;
	u8 ctrl2 = SP_AUX_EN;
	u8 *ptr = msg->buffer;
	unsigned int regval;

	/*dev_dbg(&anx78xx->client->dev, "aux transfer: request %x, size %zu\n",
		msg->request, msg->size);*/

	/* The DP AUX transmit and receive buffer has 16 bytes. */
	if (msg->size > AUX_CH_BUFFER_SIZE)
		return -EINVAL;

	/* zero-sized messages specify address-only transactions. */
	if (msg->size < 1)
		ctrl2 |= SP_ADDR_ONLY;
	else	/* For non-zero-sized set the lenght field. */
		ctrl1 |= (msg->size - 1) << SP_AUX_LENGTH_SHIFT;

	if ((msg->request & DP_AUX_I2C_READ) == 0) {
		/* When WRITE | MOT write values to data buffer */
		for (i = 0; i < msg->size; i++) {
			regmap_write(anx78xx->tx_p0, SP_DP_BUF_DATA0_REG + i, *(ptr++));
		}
		ret = msg->size;
	}

	/* write address and request */
	anx78xx_aux_address(anx78xx, msg->address);
	regmap_write(anx78xx->tx_p0, SP_DP_AUX_CH_CTRL1_REG, ctrl1);

	/* start transaction */
	regmap_update_bits(anx78xx->tx_p0, SP_DP_AUX_CH_CTRL2_REG,
			   SP_ADDR_ONLY | SP_AUX_EN, ctrl2);

	err = anx78xx_aux_wait(anx78xx);

	/* TODO: read status and clear errors */
	if (err)
		msg->reply = DP_AUX_I2C_REPLY_NACK;
	else
		msg->reply = DP_AUX_I2C_REPLY_ACK;

	if ((msg->size > 0) && (msg->reply == DP_AUX_NATIVE_REPLY_ACK)) {
		if (msg->request & DP_AUX_I2C_READ) {
			/* read values from data buffer */
			for (i = 0; i < msg->size; i++) {
				regmap_read(anx78xx->tx_p0,
					    SP_DP_BUF_DATA0_REG + i, &regval);
				*ptr = (u8)regval;
				ptr++;
			}
			ret = msg->size;
		}
	}

        anx78xx_clear_bits(anx78xx->tx_p0, SP_DP_AUX_CH_CTRL2_REG,
			  SP_ADDR_ONLY);

	return ret;
}

static void anx78xx_set_hpd(struct anx78xx *anx78xx, bool enable)
{
	if (!enable) {
		anx78xx_clear_bits(anx78xx->tx_p2, SP_VID_CTRL3_REG,
				   SP_HPD_OUT);
		anx78xx_set_bits(anx78xx->rx_p0, SP_TMDS_CTRL_BASE + 7,
				 SP_PD_RT);
	} else {
		anx78xx_clear_bits(anx78xx->rx_p0, SP_TMDS_CTRL_BASE + 7,
				   SP_PD_RT);
		anx78xx_set_bits(anx78xx->tx_p2, SP_VID_CTRL3_REG,
				 SP_HPD_OUT);
	}
}

static void anx78xx_rx_initialization(struct anx78xx *anx78xx)
{
	regmap_write(anx78xx->rx_p0, SP_HDMI_MUTE_CTRL_REG, SP_AUD_MUTE |
		     SP_VID_MUTE);
	anx78xx_set_bits(anx78xx->rx_p0, SP_CHIP_CTRL_REG, SP_MAN_HDMI5V_DET |
			SP_PLLLOCK_CKDT_EN | SP_DIGITAL_CKDT_EN);

	anx78xx_set_bits(anx78xx->rx_p0, SP_SOFTWARE_RESET1_REG,
			SP_HDCP_MAN_RST | SP_SW_MAN_RST | SP_TMDS_RST |
			SP_VIDEO_RST);
	anx78xx_clear_bits(anx78xx->rx_p0, SP_SOFTWARE_RESET1_REG,
			  SP_HDCP_MAN_RST | SP_SW_MAN_RST | SP_TMDS_RST |
			  SP_VIDEO_RST);

	/* Sync detect change, GP set mute */
	anx78xx_set_bits(anx78xx->rx_p0, SP_AUD_EXCEPTION_ENABLE_BASE + 1,
			BIT(5) | BIT(6));
	anx78xx_set_bits(anx78xx->rx_p0, SP_AUD_EXCEPTION_ENABLE_BASE + 3,
			SP_AEC_EN21);
	anx78xx_set_bits(anx78xx->rx_p0, SP_AUDVID_CTRL_REG, SP_AVC_EN |
			SP_AAC_OE | SP_AAC_EN);

	anx78xx_clear_bits(anx78xx->rx_p0, SP_SYSTEM_POWER_DOWN1_REG,
			  SP_PWDN_CTRL);

	anx78xx_set_bits(anx78xx->rx_p0, SP_VID_DATA_RANGE_CTRL_REG,
			SP_R2Y_INPUT_LIMIT);
	regmap_write(anx78xx->rx_p0, SP_TMDS_CTRL_BASE + 22, 0xc4);
	regmap_write(anx78xx->rx_p0, SP_TMDS_CTRL_BASE + 23, 0x18);

	/* Enable DDC stretch */
	regmap_write(anx78xx->tx_p0, SP_DP_EXTRA_I2C_DEV_ADDR_REG,
		     SP_I2C_EXTRA_ADDR);

	/* TMDS phy initialization */
	regmap_write(anx78xx->rx_p0, SP_TMDS_CTRL_BASE + 1, 0x90);
	regmap_write(anx78xx->rx_p0, SP_TMDS_CTRL_BASE + 2, 0xa9);
	regmap_write(anx78xx->rx_p0, SP_TMDS_CTRL_BASE + 6, 0x92);
	regmap_write(anx78xx->rx_p0, SP_TMDS_CTRL_BASE + 7, 0x80);
	regmap_write(anx78xx->rx_p0, SP_TMDS_CTRL_BASE + 20, 0xf2);

	/* clear hpd */
	anx78xx_set_hpd(anx78xx, false);
}

static const u8 dp_tx_output_precise_tune_bits[20] = {
	0x01, 0x03, 0x07, 0x7f, 0x71, 0x6b, 0x7f,
	0x73, 0x7f, 0x7f, 0x00, 0x00, 0x00, 0x00,
	0x0c, 0x42, 0x1e, 0x3e, 0x72, 0x7e,
};

static void anx78xx_link_phy_initialization(struct anx78xx *anx78xx)
{
	int i;

	/*
	 * REVISIT : It is writing to a RESERVED bits in Analog Control 0
	 * register.
	 */
	regmap_write(anx78xx->tx_p2, SP_ANALOG_CTRL0_REG, 0x02);

	/*
	 * Write DP TX output emphasis precise tune bits.
	 */
	for (i = 0; i < ARRAY_SIZE(dp_tx_output_precise_tune_bits); i++)
		regmap_write(anx78xx->tx_p1, SP_DP_TX_LT_CTRL0_REG + i,
			     dp_tx_output_precise_tune_bits[i]);
}

static void anx78xx_xtal_clk_sel(struct anx78xx *anx78xx)
{
	unsigned int regval;

	regmap_update_bits(anx78xx->tx_p2, SP_ANALOG_DEBUG2_REG,
			   SP_XTAL_FRQ | SP_FORCE_SW_OFF_BYPASS,
			   SP_XTAL_FRQ_27M);

	regmap_write(anx78xx->tx_p0, SP_DP_AUX_CH_CTRL3_REG,
		     XTAL_CLK & SP_WAIT_COUNTER_7_0_MASK);
	regmap_write(anx78xx->tx_p0, SP_DP_AUX_CH_CTRL4_REG,
		     ((XTAL_CLK & 0xff00) >> 2) | (XTAL_CLK / 10));

	regmap_write(anx78xx->tx_p0, SP_I2C_GEN_10US_TIMER0_REG,
		     XTAL_CLK & 0xff);
	regmap_write(anx78xx->tx_p0, SP_I2C_GEN_10US_TIMER1_REG,
		     (XTAL_CLK & 0xff00) >> 8);
	regmap_write(anx78xx->tx_p0, SP_AUX_MISC_CTRL_REG,
		     XTAL_CLK / 10 - 1);

	regmap_read(anx78xx->rx_p0, SP_HDMI_US_TIMER_CTRL_REG, &regval);
	regmap_write(anx78xx->rx_p0, SP_HDMI_US_TIMER_CTRL_REG,
		     (regval & SP_MS_TIMER_MARGIN_10_8_MASK) |
		     ((((XTAL_CLK / 10) >> 1) - 2) << 3));
}

static void anx78xx_tx_initialization(struct anx78xx *anx78xx)
{
	/* set terminal resistor to 50 ohm */
	regmap_write(anx78xx->tx_p0, SP_DP_AUX_CH_CTRL2_REG, 0x30);
	/* enable aux double diff output */
	anx78xx_set_bits(anx78xx->tx_p0, SP_DP_AUX_CH_CTRL2_REG, 0x08);

	anx78xx_clear_bits(anx78xx->tx_p0, SP_DP_HDCP_CTRL_REG,
			  SP_AUTO_EN | SP_AUTO_START);
	regmap_write(anx78xx->tx_p0, SP_OTP_KEY_PROTECT1_REG,
		     SP_OTP_PSW1);
	regmap_write(anx78xx->tx_p0, SP_OTP_KEY_PROTECT2_REG,
		     SP_OTP_PSW2);
	regmap_write(anx78xx->tx_p0, SP_OTP_KEY_PROTECT3_REG,
		     SP_OTP_PSW3);
	anx78xx_set_bits(anx78xx->tx_p0, SP_HDCP_KEY_COMMAND_REG,
			SP_DISABLE_SYNC_HDCP);

	regmap_write(anx78xx->tx_p2, SP_VID_CTRL8_REG, SP_VID_VRES_TH);

	/*
	 * DP HDCP auto authentication wait timer (when downstream starts to
	 * auth, DP side will wait for this period then do auth automatically)
	 */
	regmap_write(anx78xx->tx_p0, SP_HDCP_AUTO_TIMER_REG, 0x00);

	anx78xx_set_bits(anx78xx->tx_p0, SP_DP_HDCP_CTRL_REG, SP_LINK_POLLING);

	anx78xx_set_bits(anx78xx->tx_p0, SP_DP_LINK_DEBUG_CTRL_REG,
			SP_M_VID_DEBUG);
	anx78xx_set_bits(anx78xx->tx_p2, SP_ANALOG_DEBUG2_REG,
			SP_POWERON_TIME_1P5MS);

	anx78xx_xtal_clk_sel(anx78xx);

	regmap_write(anx78xx->tx_p0, SP_AUX_DEFER_CTRL_REG,
		     SP_DEFER_CTRL_EN | 0x0c);

	anx78xx_set_bits(anx78xx->tx_p0, SP_DP_POLLING_CTRL_REG,
			SP_AUTO_POLLING_DISABLE);
	/*
	 * Short the link integrity check timer to speed up bstatus
	 * polling for HDCP CTS item 1A-07
	 */
	regmap_write(anx78xx->tx_p0, SP_HDCP_LINK_CHECK_TIMER_REG, 0x1d);
	anx78xx_set_bits(anx78xx->tx_p0, SP_DP_MISC_CTRL_REG,
			SP_EQ_TRAINING_LOOP);

	/* power down the main link by default */
	anx78xx_set_bits(anx78xx->tx_p0, SP_DP_ANALOG_POWER_DOWN_REG,
			SP_CH0_PD);

	regmap_write(anx78xx->tx_p2, SP_INT_CTRL_REG, 0x01);

	anx78xx_link_phy_initialization(anx78xx);

	/* gen m_clk with downspreading */
	anx78xx_set_bits(anx78xx->tx_p0, SP_DP_M_CALCULATION_CTRL_REG,
			SP_M_GEN_CLK_SEL);
}

static void anx78xx_enable_interrupts(struct anx78xx *anx78xx)
{
	regmap_write(anx78xx->rx_p0, SP_INT_MASK_BASE + 1,
		     SP_POLLING_ERR | SP_CABLE_PLUG_CHG);

	regmap_write(anx78xx->rx_p0, SP_INT_MASK_BASE + 6, SP_NEW_AVI_PKT);

	regmap_write(anx78xx->tx_p2, SP_COMMON_INT_MASK4_REG,
		     SP_HPD_CHG | SP_HPD_LOST | SP_HPD_PLUG);
}

static void anx78xx_poweron(struct anx78xx *anx78xx)
{
	struct anx78xx_platform_data *pdata = anx78xx->pdata;

	DRM_DEBUG_KMS("\n");

	if (anx78xx->powered)
		return;

	if (pdata->gpiod_v10) {
		gpiod_set_value_cansleep(pdata->gpiod_v10, 1);
		usleep_range(1000, 2000);
	}

	gpiod_set_value_cansleep(pdata->gpiod_reset, 0);
	usleep_range(1000, 2000);

	gpiod_set_value_cansleep(pdata->gpiod_pd, 0);
	usleep_range(1000, 2000);

	gpiod_set_value_cansleep(pdata->gpiod_reset, 1);

	anx78xx->powered = true;

	/* Power on all modules */
	regmap_write(anx78xx->tx_p2, SP_POWERDOWN_CTRL_REG, 0x00);
	
	anx78xx_rx_initialization(anx78xx);
	anx78xx_tx_initialization(anx78xx);
	/* REVISIT: which interrupts should we enable */
	anx78xx_enable_interrupts(anx78xx);

	/*
	 * This delay seems to help keep the hardware in a good state. Without
	 * it, there are times where it fails silently.
	 */
	usleep_range(10000, 15000);
}

static void anx78xx_poweroff(struct anx78xx *anx78xx)
{
	struct anx78xx_platform_data *pdata = anx78xx->pdata;

	DRM_DEBUG_KMS("\n");

	if (!anx78xx->powered)
		return;

	if (pdata->gpiod_v10) {
		gpiod_set_value_cansleep(pdata->gpiod_v10, 0);
		usleep_range(1000, 2000);
	}

	gpiod_set_value_cansleep(pdata->gpiod_reset, 0);
	usleep_range(1000, 2000);

	gpiod_set_value_cansleep(pdata->gpiod_pd, 1);
	usleep_range(1000, 2000);

	anx78xx->powered = false;
}

static int anx78xx_init_gpio(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	struct anx78xx_platform_data *pdata = anx78xx->pdata;

	/* gpio for cable detection */
	pdata->gpiod_cable_det = devm_gpiod_get(dev, "cable-det", GPIOD_IN);
	if (IS_ERR(pdata->gpiod_cable_det))
		return PTR_ERR(pdata->gpiod_cable_det);

	/* gpio for chip power down */
	pdata->gpiod_pd = devm_gpiod_get(dev, "pd", GPIOD_OUT_HIGH);
	if (IS_ERR(pdata->gpiod_pd))
		return PTR_ERR(pdata->gpiod_pd);

	/* gpio for chip reset */
	pdata->gpiod_reset = devm_gpiod_get(dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(pdata->gpiod_reset))
		return PTR_ERR(pdata->gpiod_reset);

	/* gpio for V10 power control */
	pdata->gpiod_v10 = devm_gpiod_get_optional(dev, "v10", GPIOD_OUT_LOW);
	if (IS_ERR(pdata->gpiod_v10))
		return PTR_ERR(pdata->gpiod_v10);

	return 0;
}

static int anx78xx_detect_hdmi_input(struct anx78xx *anx78xx)
{
	unsigned int regval;

	DRM_DEBUG_KMS("\n");

	regmap_read(anx78xx->rx_p0, SP_SYSTEM_STATUS_REG, &regval);
	if (!(regval &  SP_TMDS_CLOCK_DET)) {
		DRM_DEBUG_KMS("Waiting for HDMI clock.\n");
		return -EAGAIN;
	}
	if (!(regval &  SP_TMDS_DE_DET)) {
		DRM_DEBUG_KMS("Waiting for HDMI signal.\n");
		return -EAGAIN;
	}

	regmap_write(anx78xx->rx_p0, SP_HDMI_MUTE_CTRL_REG, 0x00);

	return 0;
}

static int anx78xx_check_dp_link(struct anx78xx *anx78xx)
{
	int ret;
	u8 status;

	DRM_DEBUG_KMS("\n");

	ret = drm_dp_dpcd_readb(&anx78xx->aux, DP_LANE0_1_STATUS, &status);
	if (ret < 0)
		return ret;
	if ((status & DP_CHANNEL_EQ_BITS) != DP_CHANNEL_EQ_BITS) {
		DRM_DEBUG_KMS("Waiting for DP Lane 0 to train: %02x\n", status);
		return -EAGAIN;
	}

	return 0;
}

static int anx78xx_dp_link_training(struct anx78xx *anx78xx)
{
	int ret;
	u8 dp_bw, val;

	DRM_DEBUG_KMS("%s\n", __func__);

	anx78xx_clear_bits(anx78xx->tx_p2, SP_POWERDOWN_CTRL_REG, SP_TOTAL_PD);

	ret = drm_dp_dpcd_readb(&anx78xx->aux, DP_MAX_LINK_RATE, &dp_bw);
	if (ret < 0)
		return ret;

	switch (dp_bw) {
	case DP_LINK_BW_1_62:
	case DP_LINK_BW_2_7:
	case DP_LINK_BW_5_4:
		break;
	default:
		DRM_DEBUG_KMS("Waiting to read DP bandwidth.\n");
		return -EAGAIN;
	}

	anx78xx_set_bits(anx78xx->tx_p2, SP_VID_CTRL1_REG, SP_VIDEO_MUTE);
	anx78xx_clear_bits(anx78xx->tx_p2, SP_VID_CTRL1_REG, SP_VIDEO_EN);

	/* get dpcd info */
	ret = drm_dp_dpcd_read(&anx78xx->aux, DP_DPCD_REV,
			       &anx78xx->dpcd, DP_RECEIVER_CAP_SIZE);
	if (ret != DP_RECEIVER_CAP_SIZE) {
		DRM_ERROR("Failed to read DPCD\n");
		return ret;
	}

	/* clear channel x SERDES power down */
	anx78xx_clear_bits(anx78xx->tx_p0, SP_DP_ANALOG_POWER_DOWN_REG,
			  SP_CH0_PD);

	/* check link capabilities */
	ret = drm_dp_link_probe(&anx78xx->aux, &anx78xx->link);
	if (ret) {
		DRM_ERROR("Failed to probe link capabilities\n");
		return ret;
	}

	/* power up the sink */
	ret =  drm_dp_link_power_up(&anx78xx->aux, &anx78xx->link);
	if (ret) {
		DRM_ERROR("Failed to power up DisplayPort link\n");
		return ret;
	}

	/* possibly enable downspread on the sink */
	regmap_write(anx78xx->tx_p0, SP_DP_DOWNSPREAD_CTRL1_REG, 0);
        if (anx78xx->dpcd[3] & 0x1) {
		DRM_DEBUG("Enable downspread on the sink\n");
		/* 4000PPM */
		regmap_write(anx78xx->tx_p0, SP_DP_DOWNSPREAD_CTRL1_REG, 8);
		ret = drm_dp_dpcd_writeb(&anx78xx->aux, DP_DOWNSPREAD_CTRL,
					 DP_SPREAD_AMP_0_5);
		if (ret < 0)
			return ret;
	} else {
		ret = drm_dp_dpcd_writeb(&anx78xx->aux, DP_DOWNSPREAD_CTRL, 0);
		if (ret < 0)
			return ret;
	}

        /* set the lane count and the link rate on the sink */
        if (drm_dp_enhanced_frame_cap(anx78xx->dpcd)) {
		anx78xx_set_bits(anx78xx->tx_p0,
				SP_DP_SYSTEM_CTRL_BASE + 4,
				SP_ENHANCED_MODE);
                val |= DP_LANE_COUNT_ENHANCED_FRAME_EN;
	} else {
		anx78xx_clear_bits(anx78xx->tx_p0,
				  SP_DP_SYSTEM_CTRL_BASE + 4,
				  SP_ENHANCED_MODE);
	}

	val = drm_dp_link_rate_to_bw_code(anx78xx->link.rate);
	regmap_write(anx78xx->tx_p0, SP_DP_MAIN_LINK_BW_SET_REG, val);

	ret = drm_dp_link_configure(&anx78xx->aux, &anx78xx->link);
	if (ret) {
		DRM_ERROR("Failed to configure DisplayPort link\n");
		return ret;
	}

	/* start training on the source */
	regmap_write(anx78xx->tx_p0, SP_DP_LT_CTRL_REG, SP_LT_EN);

	ret = wait_for(!anx78xx_check_dp_link(anx78xx),
			LINK_TRAIN_TIMEOUT_MS, LINK_TRAIN_INTERVAL_MS);
	if (ret) {
		DRM_ERROR("Timed out trying to initiate link training\n");
		return ret;
	}

	anx78xx_clear_bits(anx78xx->tx_p2, SP_VID_CTRL1_REG, SP_VIDEO_MUTE);

	return 0;
}

static int anx78xx_copy_regs(struct anx78xx *anx78xx, u8 from, u8 to,
			     int length)
{
	int i, err = 0;
	unsigned int regval;

	for (i = 0; i < length; i++) {
		err |= regmap_read(anx78xx->rx_p1, from + i, &regval);
		err |= regmap_write(anx78xx->tx_p2, to + i, regval);
	}

	if (err)
		return -EIO;
	return 0;
}

static void anx78xx_config_dp_output(struct anx78xx *anx78xx)
{
	DRM_DEBUG_KMS("\n");

	anx78xx_set_bits(anx78xx->tx_p2, SP_VID_CTRL1_REG, SP_VIDEO_EN);
}

static void anx78xx_update_video_infoframe(struct anx78xx *anx78xx)
{
	DRM_DEBUG_KMS("\n");

	anx78xx_clear_bits(anx78xx->tx_p0, SP_PACKET_SEND_CTRL_REG,
			  SP_AVI_IF_EN);

	regmap_write(anx78xx->tx_p2, SP_INFOFRAME_AVI_TYPE_REG,
		     HDMI_INFOFRAME_TYPE_AVI);
	regmap_write(anx78xx->tx_p2, SP_INFOFRAME_AVI_VER_REG, 2);
	regmap_write(anx78xx->tx_p2, SP_INFOFRAME_AVI_LEN_REG,
		     HDMI_AVI_INFOFRAME_SIZE);

	anx78xx_copy_regs(anx78xx, SP_AVI_INFOFRAME_DATA_BASE,
			  SP_INFOFRAME_AVI_DB0_REG, HDMI_AVI_INFOFRAME_SIZE);

	anx78xx_set_bits(anx78xx->tx_p0, SP_PACKET_SEND_CTRL_REG,
			SP_AVI_IF_UD);

	anx78xx_set_bits(anx78xx->tx_p0, SP_PACKET_SEND_CTRL_REG,
			SP_AVI_IF_EN);
}

static int anx78xx_send_video_infoframe(struct anx78xx *anx78xx,
					struct hdmi_avi_infoframe *frame)
{
	int i, err;
	u8 buffer[HDMI_INFOFRAME_HEADER_SIZE + HDMI_AVI_INFOFRAME_SIZE];

	DRM_DEBUG_KMS("\n");

	err = hdmi_avi_infoframe_pack(frame, buffer, sizeof(buffer));
        if (err < 0) {
		DRM_ERROR("Failed to pack AVI infoframe: %d\n", err);
		return err;
        }

	anx78xx_clear_bits(anx78xx->tx_p0, SP_PACKET_SEND_CTRL_REG,
			  SP_AVI_IF_EN);

	err = regmap_write(anx78xx->tx_p2, SP_INFOFRAME_AVI_TYPE_REG,
			   frame->type);
	if (err)
		return err;

	err = regmap_write(anx78xx->tx_p2, SP_INFOFRAME_AVI_VER_REG,
			   frame->version);
	if (err)
		return err;

	err = regmap_write(anx78xx->tx_p2, SP_INFOFRAME_AVI_LEN_REG,
			   frame->length);
	if (err)
		return err;

	for (i = 0; i < frame->length; i++) {
		err = regmap_write(anx78xx->tx_p2,
				   SP_INFOFRAME_AVI_DB0_REG + i,
				   buffer[i]);
		if (err)
			return err;
	}

	anx78xx_set_bits(anx78xx->tx_p0, SP_PACKET_SEND_CTRL_REG,
			SP_AVI_IF_UD);

	anx78xx_set_bits(anx78xx->tx_p0, SP_PACKET_SEND_CTRL_REG,
			SP_AVI_IF_EN);

	return err;
}

static inline struct anx78xx *
	connector_to_anx78xx(struct drm_connector *connector)
{
	return container_of(connector, struct anx78xx, connector);
}

static int anx78xx_get_downstream_info(struct anx78xx *anx78xx)
{
	int ret;
	u8 val;

	ret = drm_dp_dpcd_read(&anx78xx->aux, DP_SINK_COUNT, &val, 1);
	if (ret < 0)
		DRM_ERROR("Get sink count failed %d\n", ret);

	if (!DP_GET_SINK_COUNT(val)) {
		anx78xx->ds_type = -1;
		DRM_ERROR("Downstream disconnected\n");
		return 0;
	}

	ret = drm_dp_dpcd_read(&anx78xx->aux, DP_DOWNSTREAMPORT_PRESENT, &val,
			       1);
	if (ret < 0) {
		DRM_ERROR("Failed to get DPCD downstream present %d\n", ret);
		return ret;
	}

	switch (val & DP_DWN_STRM_PORT_TYPE_MASK) {
	case DP_DWN_STRM_PORT_TYPE_DP:
		anx78xx->ds_type = DP_DWN_STRM_PORT_TYPE_DP;
		break;
	case DP_DWN_STRM_PORT_TYPE_TMDS:
		anx78xx->ds_type = DP_DWN_STRM_PORT_TYPE_TMDS;
		break;
	default:
		DRM_ERROR("Unknown downstream type DS_PRESENT=%x.\n", val);
		break;
	}

	return (ret >= 0 ? 0 : ret);
}

static int anx78xx_get_modes(struct drm_connector *connector)
{
	int ret, num_modes = 0;
	bool power_cycle;
	struct edid *edid;
	struct anx78xx *anx78xx = connector_to_anx78xx(connector);

	mutex_lock(&anx78xx->lock);

	DRM_DEBUG_KMS("\n");

	power_cycle = !anx78xx->powered;

	if (power_cycle)
		anx78xx_poweron(anx78xx);

	ret = anx78xx_get_downstream_info(anx78xx);
	if (ret) {
		DRM_ERROR("Failed to get downstream info: %d\n", ret);
		num_modes = 0;
		goto out;
	}

	if (anx78xx->ds_type == -1) {
		DRM_ERROR("Downstream disconnected, no modes\n");
		num_modes = 0;
		goto out;
	}

	edid = drm_get_edid(connector, &anx78xx->aux.ddc);
	if (edid) {
		drm_mode_connector_update_edid_property(connector, edid);
		ret = drm_add_edid_modes(connector, edid);
		/* Store the ELD */
	        drm_edid_to_eld(connector, edid);
		kfree(edid);
	} else {
		DRM_ERROR("Failed to read edid\n");
	}

out:
	if (power_cycle)
		anx78xx_poweroff(anx78xx);

	mutex_unlock(&anx78xx->lock);

	return num_modes;
}

static struct drm_encoder *anx78xx_best_encoder(struct drm_connector *connector)
{
	struct anx78xx *anx78xx;

	anx78xx = connector_to_anx78xx(connector);

	return anx78xx->bridge.encoder;
}

static const struct drm_connector_helper_funcs
	anx78xx_connector_helper_funcs = {
	.get_modes = anx78xx_get_modes,
	.best_encoder = anx78xx_best_encoder,
};

static enum drm_connector_status anx78xx_detect(struct drm_connector *connector,
		bool force)
{
	struct anx78xx *anx78xx;
	enum drm_connector_status status;

	DRM_DEBUG_KMS("[CONNECTOR:%d:%s]\n", connector->base.id,
		      connector->name);

	anx78xx = container_of(connector, struct anx78xx, connector);

	mutex_lock(&anx78xx->lock);

	if (!gpiod_get_value(anx78xx->pdata->gpiod_cable_det)) {
		DRM_DEBUG_KMS("CONNECTOR STATUS DISCONNECTED\n");
		status = connector_status_disconnected;
		goto out;
	}

	status = connector_status_connected;

out:
	mutex_unlock(&anx78xx->lock);
	return status;
}

static void anx78xx_connector_destroy(struct drm_connector *connector)
{
	drm_connector_cleanup(connector);
}

static struct drm_connector_funcs anx78xx_connector_funcs = {
	.dpms = drm_atomic_helper_connector_dpms,
	.fill_modes = drm_helper_probe_single_connector_modes,
	.detect = anx78xx_detect,
	.destroy = anx78xx_connector_destroy,
	.reset = drm_atomic_helper_connector_reset,
	.atomic_duplicate_state = drm_atomic_helper_connector_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_connector_destroy_state,
};

static inline struct anx78xx *bridge_to_anx78xx(struct drm_bridge *bridge)
{
	return container_of(bridge, struct anx78xx, bridge);
}

static int anx78xx_bridge_attach(struct drm_bridge *bridge)
{
	struct anx78xx *anx78xx = bridge_to_anx78xx(bridge);
	int ret;

	DRM_DEBUG_KMS("\n");

	if (!bridge->encoder) {
		DRM_ERROR("Parent encoder object not found");
		return -ENODEV;
	}

	/* Register aux channel */
	anx78xx->aux.name = "DP-DDC";
	anx78xx->aux.dev = &anx78xx->client->dev;
	anx78xx->aux.transfer = anx78xx_aux_transfer;

	ret = drm_dp_aux_register(&anx78xx->aux);
	if (ret < 0) {
		DRM_ERROR("Failed to register aux channel: %d\n", ret);
		return ret;
	}

	ret = drm_connector_init(bridge->dev, &anx78xx->connector,
				 &anx78xx_connector_funcs,
				 DRM_MODE_CONNECTOR_DisplayPort);
	if (ret) {
		DRM_ERROR("Failed to initialize connector with drm: %d\n", ret);
		return ret;
	}

	drm_connector_helper_add(&anx78xx->connector,
				 &anx78xx_connector_helper_funcs);

	drm_connector_register(&anx78xx->connector);

	anx78xx->connector.polled = DRM_CONNECTOR_POLL_HPD;
	drm_mode_connector_attach_encoder(&anx78xx->connector,
					  bridge->encoder);

	return ret;
}

static bool anx78xx_bridge_mode_fixup(struct drm_bridge *bridge,
				      const struct drm_display_mode *mode,
				      struct drm_display_mode *adjusted_mode)
{
	DRM_DEBUG_KMS("\n");

/*
	dev_dbg(&anx78xx->client->dev, "mode_fixup %d<%d; %d; %d\n",
		sp_get_link_bandwidth_from_edid(anx78xx), DP_LINK_BW_5_4,
		mode->clock, mode->flags & DRM_MODE_FLAG_INTERLACE);
*/

	if (mode->flags & DRM_MODE_FLAG_INTERLACE)
		return false;

	/* Max 1200p at 5.4 Ghz, one lane */
	if (mode->clock > 154000)
		return false;

	/* FIXME: Max 720p at 2.7 Ghz, one lane */

	return true;
}

static void anx78xx_bridge_disable(struct drm_bridge *bridge)
{
	struct anx78xx *anx78xx = bridge_to_anx78xx(bridge);

	mutex_lock(&anx78xx->lock);

	DRM_DEBUG_KMS("\n");

	mutex_unlock(&anx78xx->lock);
}

static void anx78xx_bridge_post_disable(struct drm_bridge *bridge)
{
	struct anx78xx *anx78xx = bridge_to_anx78xx(bridge);

	mutex_lock(&anx78xx->lock);

	DRM_DEBUG_KMS("\n");

	anx78xx_poweroff(anx78xx);

	mutex_unlock(&anx78xx->lock);
}

static void anx78xx_bridge_mode_set(struct drm_bridge *bridge,
				    struct drm_display_mode *mode,
				    struct drm_display_mode *adjusted_mode)
{
	int err;
	struct hdmi_avi_infoframe frame;
	struct anx78xx *anx78xx = bridge_to_anx78xx(bridge);

	mutex_lock(&anx78xx->lock);

	DRM_DEBUG_KMS("\n");

	mode = adjusted_mode;

	err = drm_hdmi_avi_infoframe_from_display_mode(&frame, mode);
	if (err) {
		DRM_ERROR("Failed to setup AVI infoframe: %d\n", err);
		goto out;
	}

	err = anx78xx_send_video_infoframe(anx78xx, &frame);
	if (err)
		DRM_ERROR("Failed to send AVI infoframe: %d\n", err);

out:
	mutex_unlock(&anx78xx->lock);
}

static void anx78xx_bridge_pre_enable(struct drm_bridge *bridge)
{
	struct anx78xx *anx78xx = bridge_to_anx78xx(bridge);

	mutex_lock(&anx78xx->lock);

	DRM_DEBUG_KMS("\n");

	anx78xx_poweron(anx78xx);

	anx78xx_set_hpd(anx78xx, true);

	mutex_unlock(&anx78xx->lock);
}

static void anx78xx_bridge_enable(struct drm_bridge *bridge)
{
	int ret;
	struct anx78xx *anx78xx = bridge_to_anx78xx(bridge);

	mutex_lock(&anx78xx->lock);

	DRM_DEBUG_KMS("\n");

	if (!anx78xx->powered)
		goto out;

	ret = wait_for(!anx78xx_detect_hdmi_input(anx78xx),
			HDMI_DETECT_TIMEOUT_MS, HDMI_DETECT_INTERVAL_MS);
	if (ret) {
		DRM_ERROR("Timed out waiting for hdmi input\n");
		goto out;
	}

	ret = anx78xx_dp_link_training(anx78xx);
	if (ret)
		goto out;

	anx78xx_config_dp_output(anx78xx);
out:
	mutex_unlock(&anx78xx->lock);
}

static const struct drm_bridge_funcs anx78xx_bridge_funcs = {
	.attach		= anx78xx_bridge_attach,
	.mode_fixup	= anx78xx_bridge_mode_fixup,
	.disable	= anx78xx_bridge_disable,
	.post_disable	= anx78xx_bridge_post_disable,
	.mode_set	= anx78xx_bridge_mode_set,
	.pre_enable	= anx78xx_bridge_pre_enable,
	.enable		= anx78xx_bridge_enable,
};

static irqreturn_t anx78xx_cable_det_threaded_handler(int unused, void *data)
{
	struct anx78xx *anx78xx = data;

	mutex_lock(&anx78xx->lock);

	DRM_DEBUG_KMS("\n");

	if (gpiod_get_value(anx78xx->pdata->gpiod_cable_det))
		anx78xx_poweron(anx78xx);
	else
		anx78xx_poweroff(anx78xx);
	
	mutex_unlock(&anx78xx->lock);

	drm_helper_hpd_irq_event(anx78xx->connector.dev);

	return IRQ_HANDLED;
}

static void anx78xx_handle_common_int_4(struct anx78xx *anx78xx, u8 irq)
{
	int ret;

	DRM_DEBUG_KMS("Handle common interrupt 4 %02x\n", irq);

	ret = regmap_write(anx78xx->tx_p2, SP_COMMON_INT_STATUS4_REG, irq);
	if (ret)
		DRM_ERROR("Failed to write SP_COMMON_INT_STATUS4 %d\n", ret);
}

static void anx78xx_handle_dp_int_1(struct anx78xx *anx78xx, u8 irq)
{
	int ret;

	DRM_DEBUG_KMS("Handle DP interrupt 1: %02x\n", irq);

	ret = regmap_write(anx78xx->tx_p2, SP_DP_INT_STATUS1_REG, irq);
	if (ret)
		DRM_ERROR("Write dp int 1 failed %d\n", ret);
}

static void anx78xx_handle_hdmi_int_6(struct anx78xx *anx78xx, u8 irq)
{
	int ret;

	DRM_DEBUG_KMS("Handle HDMI interrupt 6: %02x\n", irq);

	ret = regmap_write(anx78xx->rx_p0, SP_INT_STATUS6_REG, irq);
	if (ret)
		DRM_ERROR("Write hdmi int 6 failed %d\n", ret);

	if (irq & SP_NEW_AVI_PKT)
		anx78xx_update_video_infoframe(anx78xx);
}

static irqreturn_t anx78xx_intp_threaded_handler(int unused, void *data)
{
	struct anx78xx *anx78xx = data;
	int ret;
	unsigned int irq;

	mutex_lock(&anx78xx->lock);

	DRM_DEBUG_KMS("INTP irq\n");

	/* Make sure we are still powered on after waiting for the lock */
	if (!anx78xx->powered)
		goto out;

	ret = regmap_read(anx78xx->tx_p2, SP_DP_INT_STATUS1_REG, &irq);
	if (ret)
		DRM_ERROR("Failed to read dp int 1 status %d\n", ret);
	else if (irq)
		anx78xx_handle_dp_int_1(anx78xx, irq);

	if (!anx78xx->powered)
		goto out;

	ret = regmap_read(anx78xx->tx_p2, SP_COMMON_INT_STATUS4_REG, &irq);
	if (ret)
		DRM_ERROR("Failed to read common int 4 status %d\n", ret);
	else if (irq)
		anx78xx_handle_common_int_4(anx78xx, irq);

	ret = regmap_read(anx78xx->rx_p0, SP_INT_STATUS6_REG, &irq);
	if (ret)
		DRM_ERROR("Failed to read hdmi int 6 status %d\n", ret);
	else if (irq)
		anx78xx_handle_hdmi_int_6(anx78xx, irq);

out:
	mutex_unlock(&anx78xx->lock);
	return IRQ_HANDLED;
}

static void unregister_i2c_dummy_clients(struct anx78xx *anx78xx)
{
	int i;

	for (i = 0; i < 5; i++)
		if (anx78xx->i2c_dummy[i])
			i2c_unregister_device(anx78xx->i2c_dummy[i]);
}

static const struct regmap_config anx78xx_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,
};

static int anx78xx_i2c_probe(struct i2c_client *client,
			     const struct i2c_device_id *id)
{
	struct anx78xx *anx78xx;
	struct anx78xx_platform_data *pdata;
	int ret;

	anx78xx = devm_kzalloc(&client->dev, sizeof(*anx78xx), GFP_KERNEL);
	if (!anx78xx)
		return -ENOMEM;

	anx78xx->pdata = devm_kzalloc(&client->dev,
				      sizeof(struct anx78xx_platform_data),
				      GFP_KERNEL);
	if (!anx78xx->pdata)
		return -ENOMEM;

	pdata = anx78xx->pdata;

	mutex_init(&anx78xx->lock);

#if IS_ENABLED(CONFIG_OF)
	anx78xx->bridge.of_node = client->dev.of_node;
#endif

	anx78xx->client = client;
	i2c_set_clientdata(client, anx78xx);

	ret = anx78xx_init_gpio(anx78xx);
	if (ret) {
		DRM_ERROR("Failed to initialize gpios\n");
		return ret;
	}

	pdata->cable_det_irq = gpiod_to_irq(pdata->gpiod_cable_det);
	if (pdata->cable_det_irq < 0) {
		DRM_ERROR("Failed to get cable_det irq %d\n",
			  pdata->cable_det_irq);
		return -ENODEV;
	}

	pdata->intp_irq = client->irq;
	if (!pdata->intp_irq) {
		DRM_ERROR("Failed to get CABLE_DET and INTP irq\n");
		return -ENODEV;
	}

	/* TX_P0 */
	anx78xx->i2c_dummy[0] = i2c_new_dummy(client->adapter, TX_P0 >> 1);
	if (!anx78xx->i2c_dummy[0]) {
		DRM_ERROR("Failed to reserve i2c bus %02x.\n", TX_P0 >> 1);
		return -EINVAL;
	}

	anx78xx->tx_p0 = devm_regmap_init_i2c(anx78xx->i2c_dummy[0],
					      &anx78xx_regmap_config);
	if (IS_ERR(anx78xx->tx_p0)) {
		ret = PTR_ERR(anx78xx->tx_p0);
		DRM_ERROR("Failed regmap initialization %02x.\n", TX_P0 >> 1);
		goto err_i2c;
	}

	/* TX_P1 */
	anx78xx->i2c_dummy[1] = i2c_new_dummy(client->adapter, TX_P1 >> 1);
	if (!anx78xx->i2c_dummy[1]) {
		DRM_ERROR("Failed to reserve i2c bus %02x.\n", TX_P1 >> 1);
		return -EINVAL;
	}

	anx78xx->tx_p1 = devm_regmap_init_i2c(anx78xx->i2c_dummy[1],
					      &anx78xx_regmap_config);
	if (IS_ERR(anx78xx->tx_p1)) {
		ret = PTR_ERR(anx78xx->tx_p1);
		DRM_ERROR("Failed regmap initialization %02x.\n", TX_P1 >> 1);
		goto err_i2c;
	}

	/* TX_P2 */
	anx78xx->i2c_dummy[2] = i2c_new_dummy(client->adapter, TX_P2 >> 1);
	if (!anx78xx->i2c_dummy[2]) {
		DRM_ERROR("Failed to reserve i2c bus %02x.\n", TX_P2 >> 1);
		goto err_i2c;
	}

	anx78xx->tx_p2 = devm_regmap_init_i2c(anx78xx->i2c_dummy[2],
					      &anx78xx_regmap_config);
	if (IS_ERR(anx78xx->tx_p2)) {
		ret = PTR_ERR(anx78xx->tx_p2);
		DRM_ERROR("Failed regmap initialization %02x.\n", TX_P2 >> 1);
		goto err_i2c;
	}

	/* RX_P0 */
	anx78xx->i2c_dummy[3] = i2c_new_dummy(client->adapter, RX_P0 >> 1);
	if (!anx78xx->i2c_dummy[3]) {
		DRM_ERROR("Failed to reserve i2c bus %02x.\n", RX_P0 >> 1);
		goto err_i2c;
	}

	anx78xx->rx_p0 = devm_regmap_init_i2c(anx78xx->i2c_dummy[3],
					      &anx78xx_regmap_config);
	if (IS_ERR(anx78xx->rx_p0)) {
		ret = PTR_ERR(anx78xx->rx_p0);
		DRM_ERROR("Failed regmap initialization %02x.\n", RX_P0 >> 1);
		goto err_i2c;
	}

	/* RX_P1 */
	anx78xx->i2c_dummy[4] = i2c_new_dummy(client->adapter, RX_P1 >> 1);
	if (!anx78xx->i2c_dummy[4]) {
		DRM_ERROR("Failed to reserve i2c bus %02x.\n", RX_P1 >> 1);
		goto err_i2c;
	}

	anx78xx->rx_p1 = devm_regmap_init_i2c(anx78xx->i2c_dummy[4],
					      &anx78xx_regmap_config);
	if (IS_ERR(anx78xx->rx_p1)) {
		ret = PTR_ERR(anx78xx->rx_p1);
		DRM_ERROR("Failed regmap initialization %02x.\n", RX_P1 >> 1);
		goto err_i2c;
	}

	/* TODO: Detect the chip */

	ret = devm_request_threaded_irq(&client->dev, pdata->cable_det_irq,
					NULL,
					anx78xx_cable_det_threaded_handler,
					IRQF_TRIGGER_RISING |
					IRQF_TRIGGER_FALLING | IRQF_ONESHOT,
					"anx78xx-cable-det", anx78xx);
	if (ret) {
		DRM_ERROR("Failed to request CABLE_DET threaded irq\n");
		goto err_i2c;
	}

	ret = devm_request_threaded_irq(&client->dev, pdata->intp_irq, NULL,
					anx78xx_intp_threaded_handler,
					IRQF_TRIGGER_RISING | IRQF_ONESHOT,
					"anx78xx-intp", anx78xx);
	if (ret) {
		DRM_ERROR("Failed to request INTP threaded irq\n");
		goto err_i2c;
	}

	anx78xx->bridge.funcs = &anx78xx_bridge_funcs;
	ret = drm_bridge_add(&anx78xx->bridge);
	if (ret < 0) {
		DRM_ERROR("Failed to add drm bridge\n");
		goto err_i2c;
	}

	return 0;

err_i2c:
	unregister_i2c_dummy_clients(anx78xx);
	return ret;
}

static int anx78xx_i2c_remove(struct i2c_client *client)
{
	struct anx78xx *anx78xx = i2c_get_clientdata(client);

	drm_bridge_remove(&anx78xx->bridge);

	unregister_i2c_dummy_clients(anx78xx);

	return 0;
}

static const struct i2c_device_id anx78xx_id[] = {
	{"anx7814", 0},
	{ /* sentinel */ }
};

MODULE_DEVICE_TABLE(i2c, anx78xx_id);

#if IS_ENABLED(CONFIG_OF)
static const struct of_device_id anx78xx_match_table[] = {
	{.compatible = "analogix,anx7814",},
	{ /* sentinel */ },
};
MODULE_DEVICE_TABLE(of, anx78xx_match_table);
#endif

static struct i2c_driver anx78xx_driver = {
	.driver = {
		   .name = "anx7814",
		   .of_match_table = of_match_ptr(anx78xx_match_table),
		  },
	.probe = anx78xx_i2c_probe,
	.remove = anx78xx_i2c_remove,
	.id_table = anx78xx_id,
};

module_i2c_driver(anx78xx_driver);

MODULE_DESCRIPTION("ANX78xx SlimPort Transmitter driver");
MODULE_AUTHOR("Enric Balletbo i Serra <enric.balletbo@collabora.com>");
MODULE_LICENSE("GPL v2");
