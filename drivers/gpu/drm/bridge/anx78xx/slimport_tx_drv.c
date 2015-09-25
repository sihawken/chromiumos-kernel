/*
 * Copyright(c) 2015, Analogix Semiconductor. All rights reserved.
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
 */

#include <drm/drm_crtc.h>
#include <drm/drm_edid.h>

#include <linux/delay.h>
#include <linux/types.h>

#include "anx78xx.h"
#include "slimport_tx_drv.h"

#define XTAL_27M	270
#define XTAL_CLK	XTAL_27M

struct slimport {
	bool	hdcp_enabled;	/* HDCP control enable/ disable from AP */

	u8	tx_test_bw;
	bool	tx_test_lt;
	bool	tx_test_edid;

	u8	changed_bandwidth;

	bool	need_clean_status;

	u8	hdcp_fail_count;
	u8	audio_stable_count;	/* Audio stable counter */

	u8	edid_blocks[EDID_LENGTH];

	bool	read_edid_flag;

	bool	down_sample_en;

	struct packet_audio	tx_packet_audio;
	struct packet_avi	tx_packet_avi;
	struct packet_mpeg	tx_packet_mpeg;
	struct packet_vsi	tx_packet_vsi;

	/* Interrupt status registers */
	u8	common_int[4];
	u8	dp_int;
	u8	hdmi_rx_int[7];

	enum sp_tx_state		tx_system_state;
	enum sp_tx_state		tx_system_state_bak;
	enum audio_output_status	tx_ao_state;
	enum video_output_status	tx_vo_state;
	enum sink_connection_status	tx_sc_state;
	enum sp_tx_lt_status		tx_lt_state;
	enum hdcp_status		hdcp_state;
	enum repeater_status		repeater_state;
};

static struct slimport sp;

static const u16 chipid_list[] = {
	0x7802,
	0x7806,
	0x7810,
	0x7812,
	0x7814,
	0x7816,
	0x7818,
};

static void sp_hdmi_rx_new_vsi_int(struct anx78xx *anx78xx);
static void sp_tx_show_information(struct anx78xx *anx78xx);
static void sp_print_system_state(struct anx78xx *anx78xx, u8 ss);
static void sp_clean_system_status(struct anx78xx *anx78xx);

/**
 * sp_reg_read: Read ai value from a single register.
 *
 * @anx78xx: Device to read from.
 * @addr: Address to read from.
 * @reg: Register to be read from.
 * @val: Pointer to store read value.
 *
 * A value of zero will be returned on success, a negative errno will
 * be returned in error cases.
 */
static int sp_reg_read(struct anx78xx *anx78xx, u8 addr, u8 offset, u8 *val)
{
	int ret;
	struct i2c_client *client = anx78xx->client;

	client->addr = addr >> 1;

	ret = i2c_smbus_read_byte_data(client, offset);
	if (ret < 0) {
		dev_err(&client->dev, "failed to read i2c addr=%x\n", addr);
		return ret;
	}

	*val = ret;

	return 0;
}

/**
 * sp_reg_write(): Write a value to a single register
 *
 * @anx78xx: Device to read from.
 * @addr: Address to write to.
 * @offset: Byte interpreted by slave.
 * @val: Value to be written.
 *
 * A value of zero will be returned on success, a negative errno will
 * be returned in error cases.
 */
static int sp_reg_write(struct anx78xx *anx78xx, u8 addr, u8 offset, u8 val)
{
	int ret;
	struct i2c_client *client = anx78xx->client;

	client->addr = addr >> 1;

	ret = i2c_smbus_write_byte_data(client, offset, val);
	if (ret < 0)
		dev_err(&client->dev, "failed to write i2c addr=%x\n", addr);

	return ret;
}

/**
 * sp_reg_update_bits: Perform a read/modify/write cycle on the register.
 *
 * @anx78xx: Device to read from.
 * @addr: Address to write to.
 * @offset: Byte interpreted by slave.
 * @mask: Bitmask to change.
 * @val: New value for bitmask.
 *
 * Returns zero for success, a negative number on error.
 */
static int sp_reg_update_bits(struct anx78xx *anx78xx, u8 addr, u8 offset,
			      u8 mask, u8 val)
{
	int ret;
	u8 orig, tmp;

	ret = sp_reg_read(anx78xx, addr, offset, &orig);
	if (ret < 0)
		return ret;

	tmp = orig & ~mask;
	tmp |= val & mask;

	return sp_reg_write(anx78xx, addr, offset, tmp);
}

/**
 * sp_reg_set_bits: Perform a read/write cycle to set bits in register.
 *
 * @anx78xx: Device to read from.
 * @addr: Address to write to.
 * @offset: Byte interpreted by slave.
 * @mask: Bitmask to change.
 *
 * Returns zero for success, a negative number on error.
 */
static inline int sp_reg_set_bits(struct anx78xx *anx78xx, u8 addr,
				  u8 offset, u8 mask)
{
	return sp_reg_update_bits(anx78xx, addr, offset, mask, mask);
}

/**
 * sp_reg_clear_bits: Perform a read/write cycle to clear bits in register.
 *
 * @anx78xx: Device to read from.
 * @addr: Address to write to.
 * @offset: Byte interpreted by slave.
 * @mask: Bitmask to change.
 *
 * Returns zero for success, a negative number on error.
 */
static inline int sp_reg_clear_bits(struct anx78xx *anx78xx, u8 addr,
				    u8 offset, u8 mask)
{
	return sp_reg_update_bits(anx78xx, addr, offset, mask, 0);
}

static inline void sp_tx_video_mute(struct anx78xx *anx78xx, bool enable)
{
	if (enable)
		sp_reg_set_bits(anx78xx, TX_P2, VID_CTRL1, VIDEO_MUTE);
	else
		sp_reg_clear_bits(anx78xx, TX_P2, VID_CTRL1, VIDEO_MUTE);
}

static inline void hdmi_rx_mute_audio(struct anx78xx *anx78xx, bool enable)
{
	if (enable)
		sp_reg_set_bits(anx78xx, RX_P0, RX_MUTE_CTRL, AUD_MUTE);
	else
		sp_reg_clear_bits(anx78xx, RX_P0, RX_MUTE_CTRL, AUD_MUTE);
}

static inline void hdmi_rx_mute_video(struct anx78xx *anx78xx, bool enable)
{
	if (enable)
		sp_reg_set_bits(anx78xx, RX_P0, RX_MUTE_CTRL, VID_MUTE);
	else
		sp_reg_clear_bits(anx78xx, RX_P0, RX_MUTE_CTRL, VID_MUTE);
}

static inline void sp_tx_addronly_set(struct anx78xx *anx78xx, bool enable)
{
	if (enable)
		sp_reg_set_bits(anx78xx, TX_P0, AUX_CTRL2, ADDR_ONLY);
	else
		sp_reg_clear_bits(anx78xx, TX_P0, AUX_CTRL2, ADDR_ONLY);
}

static inline void sp_tx_set_link_bw(struct anx78xx *anx78xx, u8 bw)
{
	sp_reg_write(anx78xx, TX_P0, SP_TX_LINK_BW_SET_REG, bw);
}

static inline u8 sp_tx_get_link_bw(struct anx78xx *anx78xx)
{
	u8 val;

	sp_reg_read(anx78xx, TX_P0, SP_TX_LINK_BW_SET_REG, &val);

	return val & LINK_BW_SET_MASK;
}

static inline bool sp_tx_get_pll_lock_status(struct anx78xx *anx78xx)
{
	u8 val;

	sp_reg_read(anx78xx, TX_P0, TX_DEBUG1, &val);

	return (val & DEBUG_PLL_LOCK) != 0;
}

static inline void gen_m_clk_with_downspreading(struct anx78xx *anx78xx)
{
	sp_reg_set_bits(anx78xx, TX_P0, SP_TX_M_CALCU_CTRL, M_GEN_CLK_SEL);
}

static inline void gen_m_clk_without_downspreading(struct anx78xx *anx78xx)
{
	sp_reg_clear_bits(anx78xx, TX_P0, SP_TX_M_CALCU_CTRL, M_GEN_CLK_SEL);
}

static inline void hdmi_rx_set_hpd(struct anx78xx *anx78xx, bool enable)
{
	if (enable)
		sp_reg_set_bits(anx78xx, TX_P2, VID_CTRL3, HPD_OUT);
	else
		sp_reg_clear_bits(anx78xx, TX_P2, VID_CTRL3, HPD_OUT);
}

static inline void hdmi_rx_set_termination(struct anx78xx *anx78xx,
					   bool enable)
{
	if (enable)
		sp_reg_clear_bits(anx78xx, RX_P0, HDMI_RX_TMDS_CTRL_REG7,
				  TERM_PD);
	else
		sp_reg_set_bits(anx78xx, RX_P0, HDMI_RX_TMDS_CTRL_REG7,
				TERM_PD);
}

static inline bool hdcp_repeater_mode(struct anx78xx *anx78xx)
{
	u8 val;

	sp_reg_read(anx78xx, RX_P1, HDCP_BCAPS_SHADOW, &val);

	return (val & BCAPS_REPEATER);
}

static inline void sp_tx_clean_hdcp_status(struct anx78xx *anx78xx)
{
	sp_reg_write(anx78xx, TX_P0, TX_HDCP_CTRL0,
		     BKSV_SRM_PASS | KSVLIST_VLD);
	sp_reg_set_bits(anx78xx, TX_P0, TX_HDCP_CTRL0, RE_AUTH);
	usleep_range(2000, 4000);
}

static const u8 DP_TX_OUTPUT_PRECISE_TUNE_BITS[20] = {
	0x01, 0x03, 0x07, 0x7f, 0x71, 0x6b, 0x7f,
	0x73, 0x7f, 0x7f, 0x00, 0x00, 0x00, 0x00,
	0x0c, 0x42, 0x1e, 0x3e, 0x72, 0x7e,
};

static void sp_tx_link_phy_initialization(struct anx78xx *anx78xx)
{
	int i;

	/*
	 * REVISIT : It is writing to a RESERVED bits in Analog Control 0
	 * register.
	 */
	sp_reg_write(anx78xx, TX_P2, SP_TX_ANALOG_CTRL0, 0x02);

	/*
	 * Write DP TX output emphasis precise tune bits.
	 */
	for (i = 0; i < ARRAY_SIZE(DP_TX_OUTPUT_PRECISE_TUNE_BITS); i++)
		sp_reg_write(anx78xx, TX_P1, SP_TX_LT_CTRL_REG0 + i,
			     DP_TX_OUTPUT_PRECISE_TUNE_BITS[i]);
}

static inline void sp_tx_set_sys_state(struct anx78xx *anx78xx, u8 ss)
{
	if ((sp.tx_system_state >= STATE_LINK_TRAINING) &&
	    (ss < STATE_LINK_TRAINING))
		sp_reg_set_bits(anx78xx, TX_P0, SP_TX_ANALOG_PD_REG, CH0_PD);

	sp.tx_system_state_bak = sp.tx_system_state;
	sp.tx_system_state = ss;

	sp_clean_system_status(anx78xx);
}

static inline void reg_hardware_reset(struct anx78xx *anx78xx)
{
	sp_reg_set_bits(anx78xx, TX_P2, SP_TX_RST_CTRL_REG, HW_RST);
	sp_tx_clean_state_machine();
	sp_tx_set_sys_state(anx78xx, STATE_SP_INITIALIZED);
	msleep(500);
}

static inline void write_dpcd_addr(struct anx78xx *anx78xx, u8 addrh,
				   u8 addrm, u8 addrl)
{
	sp_reg_write(anx78xx, TX_P0, AUX_ADDR_7_0, addrl);
	sp_reg_write(anx78xx, TX_P0, AUX_ADDR_15_8, addrm);

	/*
	 * DP AUX CH Address Register #2, only update bits[3:0]
	 * [7:4] RESERVED
	 * [3:0] AUX_ADDR[19:16], Register control AUX CH address.
	 */
	sp_reg_update_bits(anx78xx, TX_P0, AUX_ADDR_19_16, 0x0f, addrh);
}

static inline void system_state_change_with_case(struct anx78xx *anx78xx,
						 u8 status)
{
	if (sp.tx_system_state < status)
		return;

	if (sp.tx_system_state >= STATE_LINK_TRAINING &&
	    status < STATE_LINK_TRAINING)
		sp_reg_set_bits(anx78xx, TX_P0, SP_TX_ANALOG_PD_REG,
				CH0_PD);

	sp.tx_system_state_bak = sp.tx_system_state;
	sp.tx_system_state = status;
	sp_clean_system_status(anx78xx);
}

static int sp_wait_aux_op_finish(struct anx78xx *anx78xx)
{
	u8 errcnt;
	u8 val;
	struct device *dev = &anx78xx->client->dev;

	errcnt = 150;
	while (errcnt--) {
		sp_reg_read(anx78xx, TX_P0, AUX_CTRL2, &val);
		if (!(val & AUX_EN))
			break;
		usleep_range(2000, 4000);
	}

	if (!errcnt) {
		dev_err(dev, "aux operate failed!\n");
		return -1;
	}

	sp_reg_read(anx78xx, TX_P0, SP_TX_AUX_STATUS, &val);
	if (val & 0x0f) {
		dev_err(dev, "wait aux operation status %.2x\n", val);
		return -1;
	}

	return 0;
}

static void sp_print_system_state(struct anx78xx *anx78xx, u8 ss)
{
	struct device *dev = &anx78xx->client->dev;

	switch (ss) {
	case STATE_WAITING_CABLE_PLUG:
		dev_dbg(dev, "-STATE_WAITING_CABLE_PLUG-\n");
		break;
	case STATE_SP_INITIALIZED:
		dev_dbg(dev, "-STATE_SP_INITIALIZED-\n");
		break;
	case STATE_SINK_CONNECTION:
		dev_dbg(dev, "-STATE_SINK_CONNECTION-\n");
		break;
	case STATE_PARSE_EDID:
		dev_dbg(dev, "-STATE_PARSE_EDID-\n");
		break;
	case STATE_LINK_TRAINING:
		dev_dbg(dev, "-STATE_LINK_TRAINING-\n");
		break;
	case STATE_VIDEO_OUTPUT:
		dev_dbg(dev, "-STATE_VIDEO_OUTPUT-\n");
		break;
	case STATE_HDCP_AUTH:
		dev_dbg(dev, "-STATE_HDCP_AUTH-\n");
		break;
	case STATE_AUDIO_OUTPUT:
		dev_dbg(dev, "-STATE_AUDIO_OUTPUT-\n");
		break;
	case STATE_PLAY_BACK:
		dev_dbg(dev, "-STATE_PLAY_BACK-\n");
		break;
	default:
		dev_err(dev, "unknown system state\n");
		break;
	}
}

static void sp_tx_rst_aux(struct anx78xx *anx78xx)
{
	sp_reg_set_bits(anx78xx, TX_P2, RST_CTRL2, AUX_RST);
	sp_reg_clear_bits(anx78xx, TX_P2, RST_CTRL2, AUX_RST);
}

static u8 sp_tx_aux_dpcdread_bytes(struct anx78xx *anx78xx, u8 addrh,
				   u8 addrm, u8 addrl, u8 ccount, u8 *pbuf)
{
	u8 val, val1, i;
	struct device *dev = &anx78xx->client->dev;

	sp_reg_write(anx78xx, TX_P0, BUF_DATA_COUNT, BUF_CLR);

	sp_reg_write(anx78xx, TX_P0, AUX_CTRL, ((ccount - 1) << 4) | 0x09);
	write_dpcd_addr(anx78xx, addrh, addrm, addrl);
	sp_reg_set_bits(anx78xx, TX_P0, AUX_CTRL2, AUX_EN);
	usleep_range(2000, 4000);

	if (sp_wait_aux_op_finish(anx78xx)) {
		dev_err(dev, "aux read failed\n");
		sp_reg_read(anx78xx, TX_P2, SP_TX_INT_STATUS1, &val);
		sp_reg_read(anx78xx, TX_P0, TX_DEBUG1, &val1);
		if (!(val1 & POLLING_EN) || (val & POLLING_ERR))
			sp_tx_rst_aux(anx78xx);
		return -1;
	}

	for (i = 0; i < ccount; i++) {
		sp_reg_read(anx78xx, TX_P0, BUF_DATA_0 + i, &val);
		pbuf[i] = val;
	}

	return 0;
}

static int sp_tx_aux_dpcdwrite_bytes(struct anx78xx *anx78xx, u8 addrh,
				     u8 addrm, u8 addrl, u8 ccount, u8 *pbuf)
{
	int i;

	sp_reg_write(anx78xx, TX_P0, AUX_CTRL, ((ccount - 1) << 4) | 0x08);
	write_dpcd_addr(anx78xx, addrh, addrm, addrl);
	for (i = 0; i < ccount && i < 16; i++)
		sp_reg_write(anx78xx, TX_P0, BUF_DATA_0 + i, pbuf[i]);

	sp_reg_set_bits(anx78xx, TX_P0, AUX_CTRL2, AUX_EN);
	return sp_wait_aux_op_finish(anx78xx);
}

static void sp_block_power_ctrl(struct anx78xx *anx78xx,
				enum sp_tx_power_block sp_tx_pd_block,
				bool power)
{
	if (power)
		sp_reg_clear_bits(anx78xx, TX_P2, SP_POWERD_CTRL_REG,
				  sp_tx_pd_block);
	else
		sp_reg_set_bits(anx78xx, TX_P2, SP_POWERD_CTRL_REG,
				sp_tx_pd_block);

	dev_dbg(&anx78xx->client->dev,
		"sp_tx_power_on: %.2x\n", sp_tx_pd_block);
}

void sp_tx_clean_state_machine(void)
{
	sp.tx_system_state = STATE_WAITING_CABLE_PLUG;
	sp.tx_system_state_bak = STATE_WAITING_CABLE_PLUG;
	sp.tx_sc_state = SC_INIT;
	sp.tx_lt_state = LT_INIT;
	sp.hdcp_state = HDCP_CAPABLE_CHECK;
	sp.tx_vo_state = VO_WAIT_VIDEO_STABLE;
	sp.tx_ao_state = AO_INIT;
}

void sp_tx_variable_init(void)
{
	sp.hdcp_enabled = false;

	sp.tx_system_state = STATE_WAITING_CABLE_PLUG;
	sp.tx_system_state_bak = STATE_WAITING_CABLE_PLUG;

	sp.read_edid_flag = false;

	memset(sp.edid_blocks, 0, sizeof(*sp.edid_blocks));

	sp.tx_lt_state = LT_INIT;
	sp.hdcp_state = HDCP_CAPABLE_CHECK;
	sp.repeater_state = HDCP_DONE;
	sp.tx_sc_state = SC_INIT;
	sp.tx_vo_state = VO_WAIT_VIDEO_STABLE;
	sp.tx_ao_state = AO_INIT;
	sp.changed_bandwidth = LINK_5P4G;

	sp.hdcp_fail_count = 0;
	sp.audio_stable_count = 0;

	sp.tx_test_lt = false;
	sp.tx_test_bw = 0;
	sp.tx_test_edid = false;
}

static void hdmi_rx_tmds_phy_initialization(struct anx78xx *anx78xx)
{
	sp_reg_write(anx78xx, RX_P0, HDMI_RX_TMDS_CTRL_REG1, 0x90);
	sp_reg_write(anx78xx, RX_P0, HDMI_RX_TMDS_CTRL_REG2, 0xa9);
	sp_reg_write(anx78xx, RX_P0, HDMI_RX_TMDS_CTRL_REG6, 0x92);
	sp_reg_write(anx78xx, RX_P0, HDMI_RX_TMDS_CTRL_REG7, 0x80);
	sp_reg_write(anx78xx, RX_P0, HDMI_RX_TMDS_CTRL_REG20, 0xf2);
}

static void hdmi_rx_initialization(struct anx78xx *anx78xx)
{
	sp_reg_write(anx78xx, RX_P0, RX_MUTE_CTRL, AUD_MUTE | VID_MUTE);
	sp_reg_set_bits(anx78xx, RX_P0, RX_CHIP_CTRL,
			MAN_HDMI5V_DET | PLLLOCK_CKDT_EN | DIGITAL_CKDT_EN);

	sp_reg_set_bits(anx78xx, RX_P0, RX_SRST, HDCP_MAN_RST | SW_MAN_RST |
			TMDS_RST | VIDEO_RST);
	sp_reg_clear_bits(anx78xx, RX_P0, RX_SRST, HDCP_MAN_RST |
			  SW_MAN_RST | TMDS_RST | VIDEO_RST);

	/* Sync detect change, GP set mute */
	sp_reg_set_bits(anx78xx, RX_P0, RX_AEC_EN0, AEC_EN06 | AEC_EN05);
	sp_reg_set_bits(anx78xx, RX_P0, RX_AEC_EN2, AEC_EN21);
	sp_reg_set_bits(anx78xx, RX_P0, RX_AEC_CTRL, AVC_EN | AAC_OE | AAC_EN);

	sp_reg_clear_bits(anx78xx, RX_P0, RX_SYS_PWDN1, PWDN_CTRL);

	sp_reg_set_bits(anx78xx, RX_P0, RX_VID_DATA_RNG, R2Y_INPUT_LIMIT);
	sp_reg_write(anx78xx, RX_P0, HDMI_RX_TMDS_CTRL_REG22, 0xc4);
	sp_reg_write(anx78xx, RX_P0, HDMI_RX_TMDS_CTRL_REG23, 0x18);

	/* Enable DDC stretch */
	sp_reg_write(anx78xx, TX_P0, TX_EXTRA_ADDR, 0x50);

	hdmi_rx_tmds_phy_initialization(anx78xx);
	hdmi_rx_set_hpd(anx78xx, false);
	hdmi_rx_set_termination(anx78xx, false);
}

static void xtal_clk_sel(struct anx78xx *anx78xx)
{
	u8 val;

	sp_reg_update_bits(anx78xx, TX_P2, TX_ANALOG_DEBUG2,
			   XTAL_FRQ | FORCE_SW_OFF_BYPASS, XTAL_FRQ_27M);

	sp_reg_write(anx78xx, TX_P0, AUX_CTRL3, XTAL_CLK & WAIT_COUNTER_7_0);
	sp_reg_write(anx78xx, TX_P0, AUX_CTRL4,
		     ((XTAL_CLK & 0xff00) >> 2) | (XTAL_CLK / 10));

	sp_reg_write(anx78xx, TX_P0, I2C_GEN_10US_TIMER0,
		     XTAL_CLK & 0xff);
	sp_reg_write(anx78xx, TX_P0, I2C_GEN_10US_TIMER1,
		     (XTAL_CLK & 0xff00) >> 8);
	sp_reg_write(anx78xx, TX_P0, AUX_MISC_CTRL,
		     XTAL_CLK / 10 - 1);

	sp_reg_read(anx78xx, RX_P0, HDMI_RX_TMDS_US_TIMER, &val);
	sp_reg_write(anx78xx, RX_P0, HDMI_RX_TMDS_US_TIMER,
		     (val & MS_TIMER_MARGIN_10_8) |
		     ((((XTAL_CLK / 10) >> 1) - 2) << 3));
}

void sp_tx_initialization(struct anx78xx *anx78xx)
{
	/* set terminal resistor to 50 ohm */
	sp_reg_write(anx78xx, TX_P0, AUX_CTRL2, 0x30);
	/* enable aux double diff output */
	sp_reg_set_bits(anx78xx, TX_P0, AUX_CTRL2, 0x08);

	if (!hdcp_repeater_mode(anx78xx)) {
		sp_reg_clear_bits(anx78xx, TX_P0, TX_HDCP_CTRL,
				  AUTO_EN | AUTO_START);
		sp_reg_write(anx78xx, TX_P0, OTP_KEY_PROTECT1, OTP_PSW1);
		sp_reg_write(anx78xx, TX_P0, OTP_KEY_PROTECT2, OTP_PSW2);
		sp_reg_write(anx78xx, TX_P0, OTP_KEY_PROTECT3, OTP_PSW3);
		sp_reg_set_bits(anx78xx, TX_P0, HDCP_KEY_CMD,
				DISABLE_SYNC_HDCP);
	}

	sp_reg_write(anx78xx, TX_P2, VID_CTRL8, VID_VRES_TH);

	sp_reg_write(anx78xx, TX_P0, HDCP_AUTO_TIMER, HDCP_AUTO_TIMER_VAL);
	sp_reg_set_bits(anx78xx, TX_P0, TX_HDCP_CTRL, LINK_POLLING);

	sp_reg_set_bits(anx78xx, TX_P0, TX_LINK_DEBUG, M_VID_DEBUG);
	sp_reg_set_bits(anx78xx, TX_P2, TX_ANALOG_DEBUG2, POWERON_TIME_1P5MS);

	xtal_clk_sel(anx78xx);
	sp_reg_write(anx78xx, TX_P0, AUX_DEFER_CTRL, 0x8c);

	sp_reg_set_bits(anx78xx, TX_P0, TX_DP_POLLING, AUTO_POLLING_DISABLE);
	/*
	 * Short the link integrity check timer to speed up bstatus
	 * polling for HDCP CTS item 1A-07
	 */
	sp_reg_write(anx78xx, TX_P0, SP_TX_LINK_CHK_TIMER, 0x1d);
	sp_reg_set_bits(anx78xx, TX_P0, TX_MISC, EQ_TRAINING_LOOP);

	/* power down the main link by default */
	sp_reg_set_bits(anx78xx, TX_P0, SP_TX_ANALOG_PD_REG, CH0_PD);

	sp_reg_write(anx78xx, TX_P2, SP_TX_INT_CTRL_REG, 0x01);

	sp_tx_link_phy_initialization(anx78xx);
	gen_m_clk_with_downspreading(anx78xx);

	sp.down_sample_en = false;
}

bool sp_chip_detect(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u16 id;
	u8 idh = 0, idl = 0;
	int i;

	anx78xx_poweron(anx78xx);

	/* check chip id */
	sp_reg_read(anx78xx, TX_P2, SP_TX_DEV_IDL_REG, &idl);
	sp_reg_read(anx78xx, TX_P2, SP_TX_DEV_IDH_REG, &idh);
	id = idl | (idh << 8);

	dev_dbg(dev, "CHIPID: ANX%x\n", id & 0xffff);

	for (i = 0; i < ARRAY_SIZE(chipid_list); i++) {
		if (id == chipid_list[i])
			return true;
	}

	return false;
}

/*
 * Check if it is ANALOGIX dongle.
 */
static const u8 ANX_OUI[3] = {0x00, 0x22, 0xb9};

static bool is_anx_dongle(struct anx78xx *anx78xx)
{
	u8 buf[3];

	/* DPCD 400 show ANX-dongle */
	sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x04, 0x00, 3, buf);
	if (!memcmp(buf, ANX_OUI, 3))
		return true;

	/* 0x0500~0x0502: BRANCH_IEEE_OUI */
	sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x05, 0x00, 3, buf);
	if (!memcmp(buf, ANX_OUI, 3))
		return true;

	return false;
}

static const u8 ANX7750[4] = {0x37, 0x37, 0x35, 0x30};

static u8 sp_tx_get_rx_bw(struct anx78xx *anx78xx)
{
	u8 bandwidth, max_link_rate;
	u8 buf[4];

	bandwidth = 0;
	/*
	 * When ANX dongle is connected, if CHIP_ID=0x7750 the bandwidth is
	 * 6.75G because ANX7750 DPCD 0x052x is not available.
	 */
	if (is_anx_dongle(anx78xx)) {
		sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x05, 0x03, 4, buf);
		if (!memcmp(buf, ANX7750, sizeof(ANX7750)))
			bandwidth = LINK_6P75G;
		else
			sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x05, 0x21,
						 1, &bandwidth);
	}

	sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x00, DPCD_MAX_LINK_RATE,
				 1, &max_link_rate);
	if (bandwidth < max_link_rate)
		bandwidth = max_link_rate;

	return bandwidth;
}

static u8 sp_tx_get_cable_type(struct anx78xx *anx78xx,
			       enum cable_type_status cable_type_state)
{
	struct device *dev = &anx78xx->client->dev;

	u8 port_preset;
	u8 cable_type, err;

	port_preset = 0;
	cable_type = DOWNSTREAM_IS_NULL;

	err = sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x00, 0x05, 1,
				       &port_preset);
	if (err) {
		dev_err(dev, "AUX access error\n");
		return cable_type;
	}

	dev_dbg(dev, "DPCD 0x005: %x\n", port_preset);

	switch (cable_type_state) {
	case CHECK_AUXCH:
	case GOT_CABLE_TYPE:
		switch ((port_preset & (BIT(1) | BIT(2))) >> 1) {
		case 0x00:
			cable_type = DOWNSTREAM_IS_DIGITAL;
			dev_dbg(dev, "Downstream is DP dongle.\n");
			break;
		case 0x01:
		case 0x03:
			cable_type = DOWNSTREAM_IS_ANALOG;
			dev_dbg(dev, "Downstream is VGA dongle.\n");
			break;
		case 0x02:
			cable_type = DOWNSTREAM_IS_HDMI;
			dev_dbg(dev, "Downstream is HDMI dongle.\n");
			break;
		default:
			cable_type = DOWNSTREAM_IS_NULL;
			dev_err(dev, "Downstream can not recognized.\n");
			break;
		}
	default:
		break;
	}
	return cable_type;
}

static bool sp_tx_get_dp_connection(struct anx78xx *anx78xx)
{
	u8 val;

	if (sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x02,
				     DPCD_SINK_COUNT, 1, &val))
		return false;

	if (!(val & 0x1f))
		return false;

	if (sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x00, 0x04, 1, &val))
		return false;

	if (val & 0x20) {
		sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x06, 0x00, 1, &val);
		/*
		 * Bit 5 = SET_DN_DEVICE_DP_PWR_5V
		 * Bit 6 = SET_DN_DEVICE_DP_PWR_12V
		 * Bit 7 = SET_DN_DEVICE_DP_PWR_18V
		 */
		val &= 0x1f;
		val |= 0x20;
		sp_tx_aux_dpcdwrite_bytes(anx78xx, 0x00, 0x06, 0x00, 1, &val);
	}

	return true;
}

static bool sp_sink_connection(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;

	switch (sp.tx_sc_state) {
	case SC_INIT:
		sp.tx_sc_state++;
	case SC_CHECK_CABLE_TYPE:
	case SC_WAITING_CABLE_TYPE:
	default:
		if (sp_tx_get_cable_type(anx78xx, CHECK_AUXCH) ==
		    DOWNSTREAM_IS_NULL) {
			sp.tx_sc_state++;
			if (sp.tx_sc_state >= SC_WAITING_CABLE_TYPE) {
				sp.tx_sc_state = SC_NOT_CABLE;
				dev_dbg(dev, "Can not get cable type!\n");
			}
			break;
		}

		sp.tx_sc_state = SC_SINK_CONNECTED;
	case SC_SINK_CONNECTED:
		if (sp_tx_get_dp_connection(anx78xx))
			return true;
		break;
	case SC_NOT_CABLE:
		reg_hardware_reset(anx78xx);
		break;
	}

	return false;
}

/******************start EDID process********************/
static void sp_tx_enable_video_input(struct anx78xx *anx78xx, bool enable)
{
	struct device *dev = &anx78xx->client->dev;
	u8 val;

	sp_reg_read(anx78xx, TX_P2, VID_CTRL1, &val);
	if (enable) {
		sp_reg_set_bits(anx78xx, TX_P2, VID_CTRL1, VIDEO_EN);
		dev_dbg(dev, "Slimport Video is enabled!\n");
	} else {
		sp_reg_clear_bits(anx78xx, TX_P2, VID_CTRL1, VIDEO_EN);
		dev_dbg(dev, "Slimport Video is disabled!\n");
	}
}

static u8 sp_get_edid_bandwidth(u8 *data)
{
	u16 pclk;

	pclk = ((u16)data[1] << 8) | ((u16)data[0] & 0xff);
	if (pclk <= 5300)
		return LINK_1P62G;
	else if (pclk <= 8900)
		return LINK_2P7G;
	else if (pclk <= 18000)
		return LINK_5P4G;
	else
		return LINK_6P75G;
}

static u8 sp_parse_edid_to_get_bandwidth(struct anx78xx *anx78xx)
{
	int i;
	u8 bandwidth, temp;

	bandwidth = LINK_1P62G;
	for (i = 0; i < 4; i++) {
		if (sp.edid_blocks[0x36 + 0x12 * i] == 0)
			break;
		temp = sp_get_edid_bandwidth(sp.edid_blocks + 0x36 + 0x12 * i);
		dev_dbg(&anx78xx->client->dev, "bandwidth via EDID : %x\n",
			temp);
		if (bandwidth < temp)
			bandwidth = temp;
		if (bandwidth >= LINK_6P75G)
			break;
	}

	return bandwidth;
}

u8 sp_get_link_bandwidth(struct anx78xx *anx78xx)
{
	u8 bandwidth, max_bandwidth;

	bandwidth = sp_tx_get_rx_bw(anx78xx);
	max_bandwidth = sp_parse_edid_to_get_bandwidth(anx78xx);
	if (bandwidth > max_bandwidth)
		return max_bandwidth;

	return bandwidth;
}

static int sp_tx_aux_wr(struct anx78xx *anx78xx, u8 offset)
{
	sp_reg_write(anx78xx, TX_P0, BUF_DATA_0, offset);
	sp_reg_write(anx78xx, TX_P0, AUX_CTRL, 0x04);
	sp_reg_set_bits(anx78xx, TX_P0, AUX_CTRL2, AUX_EN);

	return sp_wait_aux_op_finish(anx78xx);
}

static int sp_tx_aux_rd(struct anx78xx *anx78xx, u8 len_cmd)
{
	sp_reg_write(anx78xx, TX_P0, AUX_CTRL, len_cmd);
	sp_reg_set_bits(anx78xx, TX_P0, AUX_CTRL2, AUX_EN);

	return sp_wait_aux_op_finish(anx78xx);
}

static u8 sp_tx_get_edid_block(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u8 val;

	sp_tx_aux_wr(anx78xx, 0x7e);
	sp_tx_aux_rd(anx78xx, 0x01);
	sp_reg_read(anx78xx, TX_P0, BUF_DATA_0, &val);
	dev_dbg(dev, "EDID Block = %d\n", val + 1);

	if (val > 3)
		val = 1;
	return val;
}

static int sp_edid_read(struct anx78xx *anx78xx, u8 offset,
			u8 *pblock_buf)
{
	u8 data_cnt, errcnt;
	u8 val, ret;

	sp_tx_aux_wr(anx78xx, offset);
	sp_tx_aux_rd(anx78xx, 0xf5);
	data_cnt = 0;
	errcnt = 0;

	while (data_cnt < 16) {
		sp_reg_read(anx78xx, TX_P0, BUF_DATA_COUNT, &val);

		if (val & 0x1f) {
			data_cnt = data_cnt + (val & 0x1f);
			do {
				sp_reg_read(anx78xx, TX_P0,
					    BUF_DATA_0 + val - 1,
					    &pblock_buf[val - 1]);
			} while (--val);
		} else {
			if (errcnt++ <= 2) {
				sp_tx_rst_aux(anx78xx);
				val = 0x05 | ((0x0f - data_cnt) << 4);
				sp_tx_aux_rd(anx78xx, val);
			} else {
				return -1;
			}
		}
	}
	sp_reg_write(anx78xx, TX_P0, AUX_CTRL, 0x01);
	sp_reg_set_bits(anx78xx, TX_P0, AUX_CTRL2, ADDR_ONLY | AUX_EN);
	ret = sp_wait_aux_op_finish(anx78xx);
	sp_tx_addronly_set(anx78xx, false);

	return ret;
}

static void sp_tx_edid_read_initial(struct anx78xx *anx78xx)
{
	sp_reg_write(anx78xx, TX_P0, AUX_ADDR_7_0, 0x50);
	sp_reg_write(anx78xx, TX_P0, AUX_ADDR_15_8, 0);
	sp_reg_clear_bits(anx78xx, TX_P0, AUX_ADDR_19_16, 0xf0);
}

static int sp_seg_edid_read(struct anx78xx *anx78xx,
			    u8 segment, u8 offset)
{
	struct device *dev = &anx78xx->client->dev;
	u8 val, errcnt;
	int i;

	sp_reg_write(anx78xx, TX_P0, AUX_CTRL, 0x04);
	sp_reg_write(anx78xx, TX_P0, AUX_ADDR_7_0, 0x30);

	sp_reg_set_bits(anx78xx, TX_P0, AUX_CTRL2, ADDR_ONLY | AUX_EN);

	if (sp_wait_aux_op_finish(anx78xx))
		return -1;

	sp_reg_write(anx78xx, TX_P0, BUF_DATA_0, segment);
	sp_reg_write(anx78xx, TX_P0, AUX_CTRL, 0x04);

	sp_reg_update_bits(anx78xx, TX_P0, AUX_CTRL2, ADDR_ONLY | AUX_EN,
			   AUX_EN);

	errcnt = 10;
	while (errcnt--) {
		sp_reg_read(anx78xx, TX_P0, AUX_CTRL2, &val);
		if (!(val & AUX_EN))
			break;
		usleep_range(1000, 2000);
	}

	if (!errcnt) {
		dev_err(dev, "read AUX_CTRL2 failed.\n");
		sp_tx_rst_aux(anx78xx);
		return -1;
	}

	sp_reg_write(anx78xx, TX_P0, AUX_ADDR_7_0, 0x50);
	sp_tx_aux_wr(anx78xx, offset);
	sp_tx_aux_rd(anx78xx, 0xf5);

	errcnt = 10;
	for (i = 0; i < 16; i++) {
		while (errcnt--) {
			sp_reg_read(anx78xx, TX_P0, BUF_DATA_COUNT, &val);
			if (val & 0x1f)
				break;
			usleep_range(2000, 4000);
		}

		if (!errcnt) {
			dev_err(dev, "read BUF_DATA_COUNT failed.\n");
			sp_tx_rst_aux(anx78xx);
			return -1;
		}

		sp_reg_read(anx78xx, TX_P0, BUF_DATA_0 + i, &val);
	}

	sp_reg_write(anx78xx, TX_P0, AUX_CTRL, 0x01);
	sp_reg_set_bits(anx78xx, TX_P0, AUX_CTRL2, ADDR_ONLY | AUX_EN);
	sp_reg_clear_bits(anx78xx, TX_P0, AUX_CTRL2, ADDR_ONLY);
	sp_reg_read(anx78xx, TX_P0, AUX_CTRL2, &val);

	errcnt = 10;
	while (errcnt--) {
		sp_reg_read(anx78xx, TX_P0, AUX_CTRL2, &val);
		if (!(val & AUX_EN))
			break;
		usleep_range(1000, 2000);
	}

	if (!errcnt) {
		dev_err(dev, "read AUX_CTRL2 failed.\n");
		sp_tx_rst_aux(anx78xx);
		return -1;
	}

	return 0;
}

static int sp_edid_block_checksum(const u8 *raw_edid)
{
	int i;
	u8 csum = 0;

	for (i = 0; i < EDID_LENGTH; i++)
		csum += raw_edid[i];

	return csum;
}

static int sp_tx_edid_read(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u8 val, blocks, offset = 0;
	u8 pbuf[16];
	int i, j, count;

	sp_tx_edid_read_initial(anx78xx);
	sp_reg_write(anx78xx, TX_P0, AUX_CTRL, 0x04);
	sp_reg_set_bits(anx78xx, TX_P0, AUX_CTRL2, 0x03);

	if (sp_wait_aux_op_finish(anx78xx))
		return -1;

	sp_tx_addronly_set(anx78xx, false);

	blocks = sp_tx_get_edid_block(anx78xx);
	/* for every block */
	for (count = 0; count < blocks; count++) {
		switch (count) {
		case 0:
		case 1:
			for (i = 0; i < 8; i++) {
				offset = (i + count * 8) * 16;
				if (sp_edid_read(anx78xx, offset, pbuf))
					return -1;
				for (j = 0; j < 16; j++)
					sp.edid_blocks[offset + j] = pbuf[j];
			}
			break;
		case 2:
		case 3:
			offset = (count == 2) ? 0x00 : 0x80;
			for (j = 0; j < 8; j++) {
				if (sp_seg_edid_read(anx78xx, count / 2,
						     offset))
					return -1;
				offset = offset + 0x10;
			}
			break;
		default:
			break;
		}
	}

	sp_tx_rst_aux(anx78xx);

	if (!drm_edid_block_valid(sp.edid_blocks, 0, true, NULL)) {
		dev_err(dev, "EDID block is invalid\n");
		return -1;
	}

	sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x02, 0x18, 1, &val);
	if (val & 0x04) {
		val = sp_edid_block_checksum(sp.edid_blocks);
		dev_dbg(dev, "EDID checksum is is %d\n", val);
		sp_tx_aux_dpcdwrite_bytes(anx78xx, 0x00, 0x02, 0x61, 1,
					  &val);
		sp.tx_test_edid = true;
		val = 0x04;
		sp_tx_aux_dpcdwrite_bytes(anx78xx, 0x00, 0x02, 0x60, 1,
					  &val);
		dev_dbg(dev, "Test EDID done\n");
	}

	return 0;
}

static bool sp_check_with_pre_edid(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u8 i;
	u8 buf[16];
	bool ret = false;

	sp_tx_edid_read_initial(anx78xx);
	sp_reg_write(anx78xx, TX_P0, AUX_CTRL, 0x04);
	sp_reg_set_bits(anx78xx, TX_P0, AUX_CTRL2, 0x03);

	if (sp_wait_aux_op_finish(anx78xx))
		goto return_point;

	sp_tx_addronly_set(anx78xx, false);

	if (sp_edid_read(anx78xx, 0x70, buf))
		goto return_point;

	for (i = 0; i < 16; i++) {
		if (sp.edid_blocks[0x70 + i] != buf[i]) {
			dev_dbg(dev, "%s\n",
				"different checksum and blocks num\n");
			goto return_point;
		}
	}

	if (sp_edid_read(anx78xx, 0x08, buf))
		goto return_point;

	for (i = 0; i < 16; i++) {
		if (sp.edid_blocks[i + 8] != buf[i]) {
			dev_dbg(dev, "different edid information\n");
			goto return_point;
		}
	}

	ret = true;
return_point:
	sp_tx_rst_aux(anx78xx);

	return ret;
}

static bool sp_edid_process(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u8 bw, edid_bw, val;
	int i;

	if (sp.read_edid_flag) {
		if (!sp_check_with_pre_edid(anx78xx))
			sp.read_edid_flag = false;
	} else {
		if (sp_tx_edid_read(anx78xx)) {
			dev_err(dev, "ERR:EDID corruption!\n");
			return false;
		}
	}

	/* Release the HPD after the OTP loaddown */
	for (i = 0; i < 10; i++) {
		sp_reg_read(anx78xx, TX_P0, HDCP_KEY_STATUS, &val);
		if (val & 0x01)
			break;

		dev_dbg(dev, "waiting HDCP KEY loaddown\n");
		usleep_range(1000, 2000);
	}

	sp_reg_write(anx78xx, RX_P0, HDMI_RX_INT_MASK1_REG,
		     HDMI_DVI | CKDT_CHANGE | SCDT_CHANGE | CABLE_PLUG_CHG);

	if (!hdcp_repeater_mode(anx78xx)) {
		hdmi_rx_set_hpd(anx78xx, true);
		dev_dbg(dev, "hdmi_rx_set_hpd 1 !\n");
		hdmi_rx_set_termination(anx78xx, true);
	}

	bw = sp_tx_get_rx_bw(anx78xx);
	dev_dbg(dev, "RX BW %x\n", bw);

	edid_bw = sp_parse_edid_to_get_bandwidth(anx78xx);
	if (bw <= edid_bw)
		edid_bw = bw;

	dev_dbg(dev, "set link bw in edid %x\n", edid_bw);
	sp.changed_bandwidth = edid_bw;

	return true;
}

/******************End EDID process********************/

/******************start Link training process********************/
static void sp_tx_lvttl_bit_mapping(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u8 val, colorspace;
	u8 vid_bit;

	vid_bit = 0;
	sp_reg_read(anx78xx, RX_P1, HDMI_RX_AVI_DATA00_REG, &colorspace);
	colorspace &= 0x60;

	sp_reg_read(anx78xx, RX_P0, HDMI_RX_VIDEO_STATUS_REG1, &val);
	switch ((val & COLOR_DEPTH) >> 4) {
	default:
	case HDMI_LEGACY:
		val = IN_BPC_8BIT;
		vid_bit = 0;
		break;
	case HDMI_24BIT:
		val = IN_BPC_8BIT;
		if (colorspace == 0x20)
			vid_bit = 5;
		else
			vid_bit = 1;
		break;
	case HDMI_30BIT:
		val = IN_BPC_10BIT;
		if (colorspace == 0x20)
			vid_bit = 6;
		else
			vid_bit = 2;
		break;
	case HDMI_36BIT:
		val = IN_BPC_12BIT;
		if (colorspace == 0x20)
			vid_bit = 6;
		else
			vid_bit = 3;
		break;
	}

	/*
	 * For down sample video (12bit, 10bit ---> 8bit),
	 * this register doesn't change
	 */
	if (!sp.down_sample_en) {
		sp_reg_read(anx78xx, TX_P2, VID_CTRL2, &val);
		sp_reg_write(anx78xx, TX_P0, AUX_CTRL2,
			     (val & 0x8c) | (colorspace >> 5 | val));
	}

	/* For 10bit video must be set this value to 12bit by someone */
	if (sp.down_sample_en && val == IN_BPC_10BIT)
		vid_bit = 3;

	sp_reg_write(anx78xx, TX_P2, BIT_CTRL_SPECIFIC,
		     ENABLE_BIT_CTRL | vid_bit << 1);

	if (sp.tx_test_edid) {
		/* Set color depth to 6 bpc (18 bpp) for link cts */
		sp_reg_clear_bits(anx78xx, TX_P2, VID_CTRL2, IN_BPC);
		sp.tx_test_edid = false;
		dev_dbg(dev, "Color space is set to 6 bpc (18 bpp)\n");
	}

	if (colorspace) {
		sp_reg_write(anx78xx, TX_P0, SP_TX_VID_BLANK_SET1, 0x80);
		sp_reg_write(anx78xx, TX_P0, SP_TX_VID_BLANK_SET2, 0x00);
		sp_reg_write(anx78xx, TX_P0, SP_TX_VID_BLANK_SET3, 0x80);
	} else {
		sp_reg_write(anx78xx, TX_P0, SP_TX_VID_BLANK_SET1, 0x0);
		sp_reg_write(anx78xx, TX_P0, SP_TX_VID_BLANK_SET2, 0x0);
		sp_reg_write(anx78xx, TX_P0, SP_TX_VID_BLANK_SET3, 0x0);
	}
}

static unsigned long sp_tx_pclk_calc(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	unsigned long str_plck;
	u16 vid_counter;
	u8 val;

	sp_reg_read(anx78xx, RX_P0, PCLK_HR_CNT2, &val);
	vid_counter = val << 8;
	sp_reg_read(anx78xx, RX_P0, PCLK_HR_CNT1, &val);
	vid_counter |= val;
	str_plck = (vid_counter * XTAL_CLK) >> 12;
	dev_dbg(dev, "PCLK = %ld.%ld\n", str_plck / 10, str_plck % 10);
	return str_plck;
}

static u8 sp_tx_bw_lc_sel(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	unsigned long pixel_clk;
	u8 link, val;

	pixel_clk = sp_tx_pclk_calc(anx78xx);

	sp_reg_read(anx78xx, RX_P0, HDMI_RX_VIDEO_STATUS_REG1, &val);
	switch ((val & COLOR_DEPTH) >> 4) {
	case HDMI_LEGACY:
	case HDMI_24BIT:
	default:
		break;
	case HDMI_30BIT:
		pixel_clk = (pixel_clk * 5) >> 2;
		break;
	case HDMI_36BIT:
		pixel_clk = (pixel_clk * 3) >> 1;
		break;
	}

	dev_dbg(dev, "pixel_clk = %ld.%ld\n", pixel_clk / 10, pixel_clk % 10);

	sp.down_sample_en = false;
	if (pixel_clk <= 530) {
		link = LINK_1P62G;
	} else if (pixel_clk <= 890) {
		link = LINK_2P7G;
	} else if (pixel_clk <= 1800) {
		link = LINK_5P4G;
	} else {
		link = LINK_6P75G;
		if (pixel_clk > 2240)
			sp.down_sample_en = true;
	}

	if (sp_tx_get_link_bw(anx78xx) != link) {
		sp.changed_bandwidth = link;
		dev_dbg(dev,
			"different bandwidth between sink and video %.2x",
			link);
		return -1;
	}
	return 0;
}

static void sp_tx_spread_enable(struct anx78xx *anx78xx, bool enable)
{
	u8 val;

	sp_reg_read(anx78xx, TX_P0, SP_TX_DOWN_SPREADING_CTRL1, &val);

	if (enable) {
		val |= SP_TX_SSC_DWSPREAD;
		sp_reg_write(anx78xx, TX_P0, SP_TX_DOWN_SPREADING_CTRL1,
			     val);

		sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x01,
					 DPCD_DOWNSPREAD_CTRL, 1, &val);
		val |= SPREAD_AMPLITUDE;
		sp_tx_aux_dpcdwrite_bytes(anx78xx, 0x00, 0x01,
					  DPCD_DOWNSPREAD_CTRL, 1, &val);
	} else {
		val &= ~SP_TX_SSC_DISABLE;
		sp_reg_write(anx78xx, TX_P0, SP_TX_DOWN_SPREADING_CTRL1,
			     val);

		sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x01,
					 DPCD_DOWNSPREAD_CTRL, 1, &val);
		val &= ~SPREAD_AMPLITUDE;
		sp_tx_aux_dpcdwrite_bytes(anx78xx, 0x00, 0x01,
					  DPCD_DOWNSPREAD_CTRL, 1, &val);
	}
}

static void sp_tx_config_ssc(struct anx78xx *anx78xx,
			     enum sp_ssc_dep sscdep)
{
	sp_reg_write(anx78xx, TX_P0, SP_TX_DOWN_SPREADING_CTRL1, 0x0);
	sp_reg_write(anx78xx, TX_P0, SP_TX_DOWN_SPREADING_CTRL1, sscdep);
	sp_tx_spread_enable(anx78xx, true);
}

static void sp_tx_enhancemode_set(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u8 val;

	sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x00, DPCD_MAX_LANE_COUNT,
				 1, &val);

	if (val & ENHANCED_FRAME_CAP) {
		sp_reg_set_bits(anx78xx, TX_P0, SP_TX_SYS_CTRL4_REG,
				ENHANCED_MODE);

		sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x01,
					 DPCD_LANE_COUNT_SET, 1, &val);
		val |= ENHANCED_FRAME_EN;
		sp_tx_aux_dpcdwrite_bytes(anx78xx, 0x00, 0x01,
					  DPCD_LANE_COUNT_SET, 1, &val);

		dev_dbg(dev, "Enhance mode enabled\n");
	} else {
		sp_reg_clear_bits(anx78xx, TX_P0, SP_TX_SYS_CTRL4_REG,
				  ENHANCED_MODE);

		sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x01,
					 DPCD_LANE_COUNT_SET, 1, &val);

		val &= ~ENHANCED_FRAME_EN;
		sp_tx_aux_dpcdwrite_bytes(anx78xx, 0x00, 0x01,
					  DPCD_LANE_COUNT_SET, 1, &val);

		dev_dbg(dev, "Enhance mode disabled\n");
	}
}

static u16 sp_tx_link_err_check(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u16 err;
	u8 buf[2];

	sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x02, 0x10, 2, buf);
	usleep_range(5000, 10000);
	sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x02, 0x10, 2, buf);

	if (buf[1] & 0x80) {
		err = ((buf[1] & 0x7f) << 8) + buf[0];
		dev_err(dev, "Error of Lane = %d\n", err);
		return err;
	}

	return 0;
}

static bool sp_lt_finish(struct anx78xx *anx78xx)
{
	u8 val;
	struct device *dev = &anx78xx->client->dev;

	sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x02, 0x02, 1, &val);

	if ((val & 0x07) != 0x07) {
		dev_dbg(dev, "LANE0 Status error: %.2x\n",
			val & 0x07);
		sp.tx_lt_state = LT_ERROR;
		return false;
	}

	/*
	 * If there is link error, adjust pre-emphasis to check error
	 * again. If there is no error, keep the setting, otherwise
	 * use 400mv0db
	 */
	if (sp.tx_test_lt) {
		sp.tx_test_lt = false;
		sp.tx_lt_state = LT_INIT;
		return true;
	}

	if (sp_tx_link_err_check(anx78xx)) {
		sp_reg_read(anx78xx, TX_P0, SP_TX_LT_SET_REG, &val);
		if (!(val & MAX_PRE_REACH)) {
			/* Increase one pre-level */
			sp_reg_write(anx78xx, TX_P0, SP_TX_LT_SET_REG,
				     val + 0x08);
			/*
			 * If error still exists, return to
			 * the link training value
			 */
			if (sp_tx_link_err_check(anx78xx))
				sp_reg_write(anx78xx, TX_P0, SP_TX_LT_SET_REG,
					     val);
		}
	}

	val = sp_tx_get_link_bw(anx78xx);
	if (val != sp.changed_bandwidth) {
		dev_dbg(dev, "cur:%.2x, per:%.2x\n", val,
			sp.changed_bandwidth);
		sp.tx_lt_state = LT_ERROR;
		return false;
	}

	dev_dbg(dev, "LT succeed, bw: %.2x", val);
	sp_reg_read(anx78xx, TX_P0, SP_TX_LT_SET_REG, &val);
	dev_dbg(dev, "Lane0 Set: %.2x\n", val);
	sp.tx_lt_state = LT_INIT;

	if (hdcp_repeater_mode(anx78xx)) {
		dev_dbg(dev, "HPD set to 1!\n");
		hdmi_rx_set_hpd(anx78xx, true);
		hdmi_rx_set_termination(anx78xx, true);
	}

	/*
	 * JIRA CLD-142: Under low voltage
	 * (DVD10 = 0.97V), some chips cannot output
	 * video, link down interrupt always happen.
	 */
	if (sp_tx_link_err_check(anx78xx) > 200) {
		dev_dbg(dev, "Need to reset Serdes FIFO");
		sp.tx_lt_state = LT_ERROR;
	} else {
		return true;
	}

	return false;
}

static bool sp_link_training(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u8 value, version;

	dev_dbg(dev, "sp.tx_lt_state : %x\n", (int)sp.tx_lt_state);

	switch (sp.tx_lt_state) {
	case LT_INIT:
		sp_block_power_ctrl(anx78xx, SP_TX_PWR_VIDEO, 1);
		sp_tx_video_mute(anx78xx, true);
		sp_tx_enable_video_input(anx78xx, false);
		sp.tx_lt_state = LT_WAIT_PLL_LOCK;
	/* fallthrough */
	case LT_WAIT_PLL_LOCK:
		if (!sp_tx_get_pll_lock_status(anx78xx)) {
			sp_reg_read(anx78xx, TX_P0, SP_TX_PLL_CTRL_REG,
				    &value);

			value |= PLL_RST;
			sp_reg_write(anx78xx, TX_P0, SP_TX_PLL_CTRL_REG,
				     value);

			value &= ~PLL_RST;
			sp_reg_write(anx78xx, TX_P0, SP_TX_PLL_CTRL_REG,
				     value);

			dev_dbg(dev, "PLL not lock!\n");
			break;
		} else {
			sp.tx_lt_state = LT_CHECK_LINK_BW;
		}
	/* fallthrough */
	case LT_CHECK_LINK_BW:
		value = sp_tx_get_rx_bw(anx78xx);
		if (value < sp.changed_bandwidth) {
			dev_dbg(dev, "****Over bandwidth****\n");
			sp.changed_bandwidth = value;
			break;
		} else {
			sp.tx_lt_state = LT_START;
		}
	/* fallthrough */
	case LT_START:
		if (sp.tx_test_lt) {
			sp.changed_bandwidth = sp.tx_test_bw;
			sp_reg_clear_bits(anx78xx, TX_P2, VID_CTRL2,
					  0x70);
		} else {
			sp_reg_write(anx78xx, TX_P0, SP_TX_LT_SET_REG, 0x00);
		}

		sp_reg_clear_bits(anx78xx, TX_P0, SP_TX_ANALOG_PD_REG,
				  CH0_PD);

		sp_tx_config_ssc(anx78xx, SSC_DEP_4000PPM);
		sp_tx_set_link_bw(anx78xx, sp.changed_bandwidth);
		sp_tx_enhancemode_set(anx78xx);

		sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x00, 0x00, 1,
					 &version);
		sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x06, 0x00, 1,
					 &value);
		if (version >= 0x12)
			value &= 0xf8;
		else
			value &= 0xfc;
		value |= 0x01;
		sp_tx_aux_dpcdwrite_bytes(anx78xx, 0x00, 0x06, 0x00, 1,
					  &value);

		sp_reg_write(anx78xx, TX_P0, LT_CTRL, SP_TX_LT_EN);
		sp.tx_lt_state = LT_WAITING_FINISH;
	/* fallthrough */
	case LT_WAITING_FINISH:
		/* here : waiting interrupt to change training state. */
		break;
	case LT_ERROR:
		sp_reg_set_bits(anx78xx, TX_P2, RST_CTRL2, SERDES_FIFO_RST);
		msleep(20);
		sp_reg_clear_bits(anx78xx, TX_P2, RST_CTRL2, SERDES_FIFO_RST);
		dev_err(dev, "LT ERROR Status: SERDES FIFO reset.");
		sp.tx_system_state_bak = sp.tx_system_state;
		sp_clean_system_status(anx78xx);
		sp.tx_lt_state = LT_INIT;
		break;
	case LT_FINISH:
		if (sp_lt_finish(anx78xx))
			return true;
		break;
	default:
		break;
	}

	return false;
}

/******************End Link training process********************/

/******************Start Output video process********************/
static bool sp_match_vic_for_bt709(u8 vic)
{
	/* Video Identification Code (VIC) for BT709 */
	return ((vic == 0x04) || (vic == 0x05) || (vic == 0x10) ||
		(vic == 0x13) || (vic == 0x14) || (vic == 0x1f) ||
		(vic == 0x20) || (vic == 0x21) || (vic == 0x22) ||
		(vic == 0x27) || (vic == 0x28) || (vic == 0x29) ||
		(vic == 0x2e) || (vic == 0x2f) || (vic == 0x3c) ||
		(vic == 0x3d) || (vic == 0x3e) || (vic == 0x3f) ||
		(vic == 0x40));
}

static void sp_tx_set_colorspace(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u8 color_space, val;

	if (sp.down_sample_en) {
		sp_reg_read(anx78xx, RX_P1, HDMI_RX_AVI_DATA00_REG,
			    &color_space);
		color_space &= AVI_COLOR_F;
		if (color_space == AVI_COLOR_YCBCR422) {
			dev_dbg(dev, "YCbCr4:2:2 ---> PASS THROUGH.\n");
			sp_reg_write(anx78xx, TX_P2, VID_CTRL6, 0x00);
			sp_reg_write(anx78xx, TX_P2, VID_CTRL5, 0x00);
			sp_reg_write(anx78xx, TX_P2, VID_CTRL2,
				     IN_BPC_8BIT | IN_COLOR_YCBCR422);
		} else if (color_space == AVI_COLOR_YCBCR444) {
			dev_dbg(dev, "YCbCr4:4:4 ---> YCbCr4:2:2\n");
			sp_reg_write(anx78xx, TX_P2, VID_CTRL6,
				     VIDEO_PROCESS_EN | UP_SAMPLE);
			sp_reg_write(anx78xx, TX_P2, VID_CTRL5, 0x00);
			sp_reg_write(anx78xx, TX_P2, VID_CTRL2,
				     IN_BPC_8BIT | IN_COLOR_YCBCR444);
		} else if (color_space == AVI_COLOR_RGB) {
			dev_dbg(dev, "RGB4:4:4 ---> YCbCr4:2:2\n");
			sp_reg_write(anx78xx, TX_P2, VID_CTRL6,
				     VIDEO_PROCESS_EN | UP_SAMPLE);
			sp_reg_write(anx78xx, TX_P2, VID_CTRL5,
				     CSC_STD_SEL | RANGE_R2Y | CSPACE_R2Y);
			sp_reg_write(anx78xx, TX_P2, VID_CTRL2,
				     IN_BPC_8BIT | IN_COLOR_RGB);
		}
	} else {
		sp_reg_read(anx78xx, TX_P2, VID_CTRL2, &color_space);

		/*
		 * To change the CSC_STD_SEL bit we need to set
		 * CSPACE_Y2R and CSPACE_ R2Y, otherwise has no
		 * effect or is undetermined.
		 */
		if ((color_space & IN_COLOR_F) == IN_COLOR_RGB) {
			sp_reg_clear_bits(anx78xx, TX_P2, VID_CTRL5,
					  RANGE_Y2R | CSPACE_Y2R |
					  CSC_STD_SEL);
			sp_reg_clear_bits(anx78xx, TX_P2, VID_CTRL6,
					  VIDEO_PROCESS_EN | UP_SAMPLE);
		} else {
			/*
			 * Colorimetric format of input video is YCbCr422
			 * or YCbCr444
			 */
			sp_reg_set_bits(anx78xx, TX_P2, VID_CTRL5,
					RANGE_Y2R | CSPACE_Y2R);

			sp_reg_read(anx78xx, RX_P1, HDMI_RX_AVI_DATA03_REG,
				    &val);

			if (sp_match_vic_for_bt709(val))
				sp_reg_set_bits(anx78xx, TX_P2, VID_CTRL5,
						CSC_STD_SEL);
			else	/* Convert based on BT601 */
				sp_reg_clear_bits(anx78xx, TX_P2, VID_CTRL5,
						  CSC_STD_SEL);
			/*
			 * Enable 4:2:2 to 4:4:4 up sample when is required
			 * and enable video process function.
			 */
			if ((color_space & IN_COLOR_F) == IN_COLOR_YCBCR422)
				sp_reg_set_bits(anx78xx, TX_P2, VID_CTRL6,
						VIDEO_PROCESS_EN | UP_SAMPLE);
			else	/* YCBCR444 */
				sp_reg_update_bits(anx78xx, TX_P2, VID_CTRL6,
						   VIDEO_PROCESS_EN | UP_SAMPLE,
						   VIDEO_PROCESS_EN);
		}
	}
}

static void sp_tx_packet_avi_init(struct anx78xx *anx78xx)
{
	u8 val;
	int i;

	sp.tx_packet_avi.infoframe.type = HDMI_INFOFRAME_TYPE_AVI;
	sp.tx_packet_avi.infoframe.version = 2;
	sp.tx_packet_avi.infoframe.length = HDMI_AVI_INFOFRAME_SIZE;

	for (i = 0; i < sp.tx_packet_avi.infoframe.length; i++) {
		sp_reg_read(anx78xx, RX_P1, (HDMI_RX_AVI_DATA00_REG + i),
			    &val);
		sp.tx_packet_avi.data[i] = val;
	}

	sp.tx_packet_avi.data[0] &= ~0x60;
}

static void sp_tx_load_packet(struct anx78xx *anx78xx,
			      enum packets_type type)
{
	int i;

	switch (type) {
	case AVI_PACKETS:
		sp_reg_write(anx78xx, TX_P2, SP_TX_AVI_TYPE,
			     sp.tx_packet_avi.infoframe.type);
		sp_reg_write(anx78xx, TX_P2, SP_TX_AVI_VER,
			     sp.tx_packet_avi.infoframe.version);
		sp_reg_write(anx78xx, TX_P2, SP_TX_AVI_LEN,
			     sp.tx_packet_avi.infoframe.length);

		for (i = 0; i < sp.tx_packet_avi.infoframe.length; i++) {
			sp_reg_write(anx78xx, TX_P2, SP_TX_AVI_DB0 + i,
				     sp.tx_packet_avi.data[i]);
		}

		break;
	case VSI_PACKETS:
		sp_reg_write(anx78xx, TX_P2, SP_TX_MPEG_TYPE,
			     sp.tx_packet_vsi.infoframe.type);
		sp_reg_write(anx78xx, TX_P2, SP_TX_MPEG_VER,
			     sp.tx_packet_vsi.infoframe.version);
		sp_reg_write(anx78xx, TX_P2, SP_TX_MPEG_LEN,
			     sp.tx_packet_vsi.infoframe.length);

		for (i = 0; i < sp.tx_packet_vsi.infoframe.length; i++) {
			sp_reg_write(anx78xx, TX_P2, SP_TX_MPEG_DB0 + i,
				     sp.tx_packet_vsi.data[i]);
		}
		break;
	case MPEG_PACKETS:
		sp_reg_write(anx78xx, TX_P2, SP_TX_MPEG_TYPE,
			     sp.tx_packet_mpeg.infoframe.type);
		sp_reg_write(anx78xx, TX_P2, SP_TX_MPEG_VER,
			     sp.tx_packet_mpeg.infoframe.version);
		sp_reg_write(anx78xx, TX_P2, SP_TX_MPEG_LEN,
			     sp.tx_packet_mpeg.infoframe.length);

		for (i = 0; i < sp.tx_packet_mpeg.infoframe.length; i++) {
			sp_reg_write(anx78xx, TX_P2, SP_TX_MPEG_DB0 + i,
				     sp.tx_packet_mpeg.data[i]);
		}
		break;
	case AUDIF_PACKETS:
		sp_reg_write(anx78xx, TX_P2, SP_TX_AUD_TYPE,
			     sp.tx_packet_audio.infoframe.type);
		sp_reg_write(anx78xx, TX_P2, SP_TX_AUD_VER,
			     sp.tx_packet_audio.infoframe.version);
		sp_reg_write(anx78xx, TX_P2, SP_TX_AUD_LEN,
			     sp.tx_packet_audio.infoframe.length);
		for (i = 0; i < sp.tx_packet_audio.infoframe.length; i++) {
			sp_reg_write(anx78xx, TX_P2, SP_TX_AUD_DB0 + i,
				     sp.tx_packet_audio.data[i]);
		}
		break;
	default:
		break;
	}
}

static void sp_tx_config_packets(struct anx78xx *anx78xx,
				 enum packets_type type)
{
	switch (type) {
	case AVI_PACKETS:
		sp_reg_clear_bits(anx78xx, TX_P0, SP_TX_PKT_EN_REG,
				  AVI_IF_EN);
		sp_tx_load_packet(anx78xx, AVI_PACKETS);
		sp_reg_set_bits(anx78xx, TX_P0, SP_TX_PKT_EN_REG, AVI_IF_UD);
		sp_reg_set_bits(anx78xx, TX_P0, SP_TX_PKT_EN_REG, AVI_IF_EN);
		break;
	case VSI_PACKETS:
		sp_reg_clear_bits(anx78xx, TX_P0, SP_TX_PKT_EN_REG,
				  MPEG_IF_EN);
		sp_tx_load_packet(anx78xx, VSI_PACKETS);
		sp_reg_set_bits(anx78xx, TX_P0, SP_TX_PKT_EN_REG, MPEG_IF_UD);
		sp_reg_set_bits(anx78xx, TX_P0, SP_TX_PKT_EN_REG, MPEG_IF_EN);
		break;
	case MPEG_PACKETS:
		sp_reg_clear_bits(anx78xx, TX_P0, SP_TX_PKT_EN_REG,
				  MPEG_IF_EN);
		sp_tx_load_packet(anx78xx, MPEG_PACKETS);
		sp_reg_set_bits(anx78xx, TX_P0, SP_TX_PKT_EN_REG, MPEG_IF_UD);
		sp_reg_set_bits(anx78xx, TX_P0, SP_TX_PKT_EN_REG, MPEG_IF_EN);
		break;
	case AUDIF_PACKETS:
		sp_reg_clear_bits(anx78xx, TX_P0, SP_TX_PKT_EN_REG, AUD_IF_EN);
		sp_tx_load_packet(anx78xx, AUDIF_PACKETS);
		sp_reg_set_bits(anx78xx, TX_P0, SP_TX_PKT_EN_REG, AUD_IF_UP);
		sp_reg_set_bits(anx78xx, TX_P0, SP_TX_PKT_EN_REG, AUD_IF_EN);
		break;
	default:
		break;
	}
}

static bool sp_config_video_output(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u8 val;

	switch (sp.tx_vo_state) {
	default:
	case VO_WAIT_VIDEO_STABLE:
		sp_reg_read(anx78xx, RX_P0, HDMI_RX_SYS_STATUS_REG, &val);
		if ((val & TMDS_DE_DET) && (val & TMDS_CLOCK_DET)) {
			sp_tx_bw_lc_sel(anx78xx);
			sp_tx_enable_video_input(anx78xx, false);
			sp_tx_packet_avi_init(anx78xx);
			sp_tx_config_packets(anx78xx, AVI_PACKETS);
			sp_tx_set_colorspace(anx78xx);
			sp_tx_lvttl_bit_mapping(anx78xx);
			sp_reg_read(anx78xx, RX_P0, RX_PACKET_REV_STA, &val);
			if (val & VSI_RCVD)
				sp_hdmi_rx_new_vsi_int(anx78xx);
			sp_tx_enable_video_input(anx78xx, true);
			sp.tx_vo_state = VO_WAIT_TX_VIDEO_STABLE;
		} else {
			dev_dbg(dev, "HDMI input video not stable!\n");
			break;
		}
	/* fallthrough */
	case VO_WAIT_TX_VIDEO_STABLE:
		/*
		 * The flag is write clear and can be latched from last
		 * status. So the first read and write is to clear the
		 * previous status.
		 */
		sp_reg_read(anx78xx, TX_P0, SP_TX_SYS_CTRL2_REG, &val);
		sp_reg_write(anx78xx, TX_P0, SP_TX_SYS_CTRL2_REG, val);

		sp_reg_read(anx78xx, TX_P0, SP_TX_SYS_CTRL2_REG, &val);
		if (val & CHA_STA) {
			dev_dbg(dev, "Stream clock not stable!\n");
			break;
		} else {
			/*
			 * The flag is write clear and can be latched from
			 * last status. So the first read and write is to
			 * clear the previous status.
			 */
			sp_reg_read(anx78xx, TX_P0, SP_TX_SYS_CTRL3_REG,
				    &val);
			sp_reg_write(anx78xx, TX_P0, SP_TX_SYS_CTRL3_REG,
				     val);

			sp_reg_read(anx78xx, TX_P0, SP_TX_SYS_CTRL3_REG,
				    &val);
			if (val & STRM_VALID) {
				if (sp.tx_test_lt)
					sp.tx_test_lt = false;
				sp.tx_vo_state = VO_FINISH;
			} else {
				dev_err(dev, "Video stream not valid!\n");
				break;
			}
		}
	/* fallthrough */
	case VO_FINISH:
		sp_block_power_ctrl(anx78xx, SP_TX_PWR_AUDIO, false);
		hdmi_rx_mute_video(anx78xx, false);
		sp_tx_video_mute(anx78xx, false);
		sp_tx_show_information(anx78xx);
		return true;
	}

	return false;
}

/******************End Output video process********************/

/******************Start HDCP process********************/
static inline void sp_tx_hdcp_encryption_disable(struct anx78xx *anx78xx)
{
	sp_reg_clear_bits(anx78xx, TX_P0, TX_HDCP_CTRL0, HDCP_ENC_EN);
}

static inline void sp_tx_hdcp_encryption_enable(struct anx78xx *anx78xx)
{
	sp_reg_set_bits(anx78xx, TX_P0, TX_HDCP_CTRL0, HDCP_ENC_EN);
}

static void sp_tx_hw_hdcp_enable(struct anx78xx *anx78xx)
{
	sp_reg_clear_bits(anx78xx, TX_P0, TX_HDCP_CTRL0,
			  HDCP_ENC_EN | HARD_AUTH_EN);
	sp_reg_set_bits(anx78xx, TX_P0, TX_HDCP_CTRL0,
			HARD_AUTH_EN | BKSV_SRM_PASS |
			KSVLIST_VLD | HDCP_ENC_EN);

	sp_reg_write(anx78xx, TX_P0, SP_TX_WAIT_R0_TIME, 0xb0);
	sp_reg_write(anx78xx, TX_P0, SP_TX_WAIT_KSVR_TIME, 0xc8);
}

static bool sp_hdcp_process(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;

	switch (sp.hdcp_state) {
	case HDCP_CAPABLE_CHECK:
		sp.hdcp_fail_count = 0;
		if (is_anx_dongle(anx78xx))
			sp.hdcp_state = HDCP_WAITING_VID_STB;
		else
			sp.hdcp_state = HDCP_HW_ENABLE;
		if (!sp.hdcp_enabled)
			sp.hdcp_state = HDCP_NOT_SUPPORTED;
		if (sp.hdcp_state != HDCP_WAITING_VID_STB)
			break;
	/* fallthrough */
	case HDCP_WAITING_VID_STB:
		msleep(100);
		sp.hdcp_state = HDCP_HW_ENABLE;
	/* fallthrough */
	case HDCP_HW_ENABLE:
		sp_tx_video_mute(anx78xx, true);
		sp_tx_clean_hdcp_status(anx78xx);
		sp_block_power_ctrl(anx78xx, SP_TX_PWR_HDCP, false);
		msleep(20);
		sp_block_power_ctrl(anx78xx, SP_TX_PWR_HDCP, true);
		sp_reg_write(anx78xx, TX_P2, SP_COMMON_INT_MASK2, 0x01);
		msleep(50);
		sp_tx_hw_hdcp_enable(anx78xx);
		sp.hdcp_state = HDCP_WAITING_FINISH;
	/* fallthrough */
	case HDCP_WAITING_FINISH:
		break;
	case HDCP_FINISH:
		sp_tx_hdcp_encryption_enable(anx78xx);
		hdmi_rx_mute_video(anx78xx, false);
		sp_tx_video_mute(anx78xx, false);
		sp.hdcp_state = HDCP_CAPABLE_CHECK;
		dev_dbg(dev, "@@@@@@@hdcp_auth_pass@@@@@@\n");
		return true;
	case HDCP_FAILED:
		if (sp.hdcp_fail_count > 5) {
			reg_hardware_reset(anx78xx);
			sp.hdcp_state = HDCP_CAPABLE_CHECK;
			sp.hdcp_fail_count = 0;
			dev_dbg(dev, "*********hdcp_auth_failed*********\n");
		} else {
			sp.hdcp_fail_count++;
			sp.hdcp_state = HDCP_WAITING_VID_STB;
		}
		break;
	default:
	case HDCP_NOT_SUPPORTED:
		dev_dbg(dev, "Sink is not capable HDCP\n");
		sp_block_power_ctrl(anx78xx, SP_TX_PWR_HDCP, false);
		sp_tx_video_mute(anx78xx, false);
		sp.hdcp_state = HDCP_CAPABLE_CHECK;
		return true;
	}

	return false;
}

/******************End HDCP process********************/

/******************Start Audio process********************/
static void sp_tx_packet_audio_init(struct anx78xx *anx78xx)
{
	int i;
	u8 val;

	sp_reg_read(anx78xx, RX_P1, HDMI_RX_AUDIO_TYPE_REG, &val);
	sp.tx_packet_audio.infoframe.type = val;
	sp_reg_read(anx78xx, RX_P1, HDMI_RX_AUDIO_VER_REG, &val);
	sp.tx_packet_audio.infoframe.version = val;
	sp_reg_read(anx78xx, RX_P1, HDMI_RX_AUDIO_LEN_REG, &val);
	sp.tx_packet_audio.infoframe.length = val;

	for (i = 0; i < sp.tx_packet_audio.infoframe.length; i++) {
		sp_reg_read(anx78xx, RX_P1, HDMI_RX_AUDIO_DATA00_REG + i,
			    &val);
		sp.tx_packet_audio.data[i] = val;
	}
}

static void sp_tx_enable_audio_output(struct anx78xx *anx78xx, bool enable)
{
	u8 val;

	sp_reg_clear_bits(anx78xx, TX_P0, SP_TX_AUD_CTRL, AUD_EN);
	if (enable) {
		sp_tx_packet_audio_init(anx78xx);
		sp_tx_config_packets(anx78xx, AUDIF_PACKETS);

		sp_reg_read(anx78xx, RX_P0, HDMI_STATUS, &val);
		if (val & HDMI_AUD_LAYOUT) {
			sp_reg_read(anx78xx, RX_P1, HDMI_RX_AUDIO_DATA00_REG,
				    &val);
			sp_reg_write(anx78xx, TX_P2, SP_TX_AUD_CH_NUM_REG5,
				     (val & 0x07) << 5 | AUDIO_LAYOUT);
		} else {
			sp_reg_write(anx78xx, TX_P2, SP_TX_AUD_CH_NUM_REG5,
				     I2S_CH_NUM_2 & ~AUDIO_LAYOUT);
		}
		sp_reg_set_bits(anx78xx, TX_P0, SP_TX_AUD_CTRL, AUD_EN);
	} else {
		sp_reg_clear_bits(anx78xx, TX_P0, SP_TX_PKT_EN_REG, AUD_IF_EN);
	}
}

static int sp_calculate_audio_m_value(struct anx78xx *anx78xx)
{
	u8 val;
	struct device *dev = &anx78xx->client->dev;
	unsigned long m_aud, ls_clk = 0;
	unsigned long aud_freq = 0;

	sp_reg_read(anx78xx, RX_P0, AUD_SPDIF_CHST4, &val);

	switch (val & 0x0f) {
	case FS_FREQ_44100HZ:
		aud_freq = 44100;
		break;
	case FS_FREQ_48000HZ:
		aud_freq = 48000;
		break;
	case FS_FREQ_32000HZ:
		aud_freq = 32000;
		break;
	case FS_FREQ_88200HZ:
		aud_freq = 88200;
		break;
	case FS_FREQ_96000HZ:
		aud_freq = 96000;
		break;
	case FS_FREQ_176400HZ:
		aud_freq = 176400;
		break;
	case FS_FREQ_192000HZ:
		aud_freq = 192000;
		break;
	default:
		dev_err(dev, "Invalid sampling clock frequency %d\n",
			val & 0x0f);
		return -1;
	}

	switch (sp_tx_get_link_bw(anx78xx)) {
	case LINK_1P62G:
		ls_clk = 162000;
		break;
	case LINK_2P7G:
		ls_clk = 270000;
		break;
	case LINK_5P4G:
		ls_clk = 540000;
		break;
	case LINK_6P75G:
		ls_clk = 675000;
		break;
	default:
		dev_err(dev, "Invalid main link bandwidth setting\n");
		return -2;
	}

	dev_dbg(dev, "aud_freq = %ld , LS_CLK = %ld\n", aud_freq, ls_clk);

	m_aud = (((512 * aud_freq) / ls_clk) * 32768) / 1000;
	sp_reg_write(anx78xx, TX_P1, SP_TX_AUD_INTERFACE_CTRL4, m_aud & 0xff);
	m_aud = m_aud >> 8;
	sp_reg_write(anx78xx, TX_P1, SP_TX_AUD_INTERFACE_CTRL5, m_aud & 0xff);
	sp_reg_write(anx78xx, TX_P1, SP_TX_AUD_INTERFACE_CTRL6, 0x00);

	return 0;
}

static void sp_tx_config_audio(struct anx78xx *anx78xx)
{
	int i;
	u8 val;

	sp_block_power_ctrl(anx78xx, SP_TX_PWR_AUDIO, true);

	sp_reg_read(anx78xx, TX_P0, SP_TX_LINK_BW_SET_REG, &val);
	if (val & INITIAL_SLIM_M_AUD_SEL)
		if (sp_calculate_audio_m_value(anx78xx))
			return;

	sp_reg_clear_bits(anx78xx, TX_P1, SP_TX_AUD_INTERFACE_CTRL0,
			  AUD_INTERFACE_DISABLE);

	sp_reg_set_bits(anx78xx, TX_P1, SP_TX_AUD_INTERFACE_CTRL2,
			M_AUD_ADJUST_ST);

	sp_reg_read(anx78xx, RX_P0, HDMI_STATUS, &val);
	if (val & HDMI_AUD_LAYOUT)
		sp_reg_set_bits(anx78xx, TX_P2, SP_TX_AUD_CH_NUM_REG5,
				I2S_CH_NUM_8 | AUDIO_LAYOUT);
	else
		sp_reg_clear_bits(anx78xx, TX_P2, SP_TX_AUD_CH_NUM_REG5,
				  I2S_CH_NUM_8 | AUDIO_LAYOUT);

	/* transfer audio channel status from HDMI Rx to Slimport Tx */
	for (i = 0; i < 5; i++) {
		sp_reg_read(anx78xx, RX_P0, HDMI_RX_AUD_IN_CH_STATUS1_REG + i,
			    &val);
		sp_reg_write(anx78xx, TX_P2, SP_TX_AUD_CH_STATUS_REG1 + i,
			     val);
	}

	/* enable audio */
	sp_tx_enable_audio_output(anx78xx, true);
}

static bool sp_config_audio_output(struct anx78xx *anx78xx)
{
	u8 val;

	switch (sp.tx_ao_state) {
	default:
	case AO_INIT:
	case AO_CTS_RCV_INT:
	case AO_AUDIO_RCV_INT:
		sp_reg_read(anx78xx, RX_P0, HDMI_STATUS, &val);
		if (!val & HDMI_MODE) {
			sp.tx_ao_state = AO_INIT;
			return true;
		}
		break;
	case AO_RCV_INT_FINISH:
		if (sp.audio_stable_count++ > 2) {
			sp.tx_ao_state = AO_OUTPUT;
		} else {
			sp.tx_ao_state = AO_INIT;
			break;
		}
	/* fallthrough */
	case AO_OUTPUT:
		sp.audio_stable_count = 0;
		sp.tx_ao_state = AO_INIT;
		sp_tx_video_mute(anx78xx, false);
		hdmi_rx_mute_audio(anx78xx, false);
		sp_tx_config_audio(anx78xx);
		return true;
	}

	return false;
}

/******************End Audio process********************/

static void sp_initialization(struct anx78xx *anx78xx)
{
	sp.read_edid_flag = false;

	/* Power on all modules */
	sp_reg_write(anx78xx, TX_P2, SP_POWERD_CTRL_REG, 0x00);
	/* Driver Version */
	sp_reg_write(anx78xx, TX_P1, FW_VER_REG, FW_VERSION);
	hdmi_rx_initialization(anx78xx);
	sp_tx_initialization(anx78xx);
	msleep(200);
}

static void sp_state_process(struct anx78xx *anx78xx)
{
	switch (sp.tx_system_state) {
	case STATE_WAITING_CABLE_PLUG:
		if (anx78xx_cable_is_detected(anx78xx)) {
			sp_tx_variable_init();
			anx78xx_poweron(anx78xx);
			sp.tx_system_state_bak = sp.tx_system_state;
			sp.tx_system_state = STATE_SP_INITIALIZED;
		} else {
			anx78xx_poweroff(anx78xx);
			break;
		}
	/* fallthrough */
	case STATE_SP_INITIALIZED:
		sp_initialization(anx78xx);
		sp.tx_system_state_bak = sp.tx_system_state;
		sp.tx_system_state = STATE_SINK_CONNECTION;
	/* fallthrough */
	case STATE_SINK_CONNECTION:
		if (sp_sink_connection(anx78xx)) {
			sp.tx_system_state_bak = sp.tx_system_state;
			sp.tx_system_state = STATE_PARSE_EDID;
		} else {
			break;
		}
	/* fallthrough */
	case STATE_PARSE_EDID:
		if (sp_edid_process(anx78xx)) {
			sp.tx_system_state_bak = sp.tx_system_state;
			sp.tx_system_state = STATE_LINK_TRAINING;
		} else {
			break;
		}
	/* fallthrough */
	case STATE_LINK_TRAINING:
		if (sp_link_training(anx78xx)) {
			sp.tx_system_state_bak = sp.tx_system_state;
			sp.tx_system_state = STATE_VIDEO_OUTPUT;
		} else {
			break;
		}
	/* fallthrough */
	case STATE_VIDEO_OUTPUT:
		if (sp_config_video_output(anx78xx)) {
			sp.tx_system_state_bak = sp.tx_system_state;
			sp.tx_system_state = STATE_HDCP_AUTH;
		} else {
			break;
		}
	/* fallthrough */
	case STATE_HDCP_AUTH:
		if (!hdcp_repeater_mode(anx78xx)) {
			if (sp_hdcp_process(anx78xx)) {
				sp.tx_system_state_bak = sp.tx_system_state;
				sp.tx_system_state = STATE_AUDIO_OUTPUT;
			} else {
				break;
			}
		} else {
			sp.tx_system_state_bak = sp.tx_system_state;
			sp.tx_system_state = STATE_AUDIO_OUTPUT;
		}
	/* fallthrough */
	case STATE_AUDIO_OUTPUT:
		if (sp_config_audio_output(anx78xx)) {
			sp.tx_system_state_bak = sp.tx_system_state;
			sp.tx_system_state = STATE_PLAY_BACK;
		} else {
			break;
		}
	/* fallthrough */
	case STATE_PLAY_BACK:
	default:
		break;
	}
}

/*
 * Interrupt receiver function, gets the service interrupts and updates the
 * status of the interrupts so that correct interrupt service routines can
 * be called in the SlimPort task handler function.
 */
static void sp_int_receiver(struct anx78xx *anx78xx)
{
	int i;

	/* Common Interrupt Status Registers */
	for (i = 0; i < ARRAY_SIZE(sp.common_int); i++) {
		sp_reg_read(anx78xx, TX_P2, SP_COMMON_INT_STATUS1 + i,
			    &sp.common_int[i]);
		sp_reg_write(anx78xx, TX_P2, SP_COMMON_INT_STATUS1 + i,
			     sp.common_int[i]);
	}

	/* Display Port Interrupt Status Register */
	sp_reg_read(anx78xx, TX_P2, SP_TX_INT_STATUS1, &sp.dp_int);
	sp_reg_write(anx78xx, TX_P2, SP_TX_INT_STATUS1, sp.dp_int);

	/* HDMI Interrupt Status Registers */
	for (i = 0; i < ARRAY_SIZE(sp.hdmi_rx_int); i++) {
		sp_reg_read(anx78xx, RX_P0, HDMI_RX_INT_STATUS1_REG + i,
			    &sp.hdmi_rx_int[i]);
		sp_reg_write(anx78xx, RX_P0, HDMI_RX_INT_STATUS1_REG + i,
			     sp.hdmi_rx_int[i]);
	}
}

/******************Start task process********************/
static void sp_tx_pll_changed_int_handler(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;

	if (sp.tx_system_state >= STATE_LINK_TRAINING) {
		if (!sp_tx_get_pll_lock_status(anx78xx)) {
			dev_dbg(dev, "PLL:PLL not lock!\n");
			sp_tx_set_sys_state(anx78xx, STATE_LINK_TRAINING);
		}
	}
}

static void sp_tx_phy_auto_test(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u8 b_sw;
	u8 buf[16];
	int i;

	/* DPCD 0x219 TEST_LINK_RATE */
	sp_tx_aux_dpcdread_bytes(anx78xx, 0x0, 0x02, 0x19, 1, buf);
	dev_dbg(dev, "DPCD:0x00219 = %.2x\n", buf[0]);
	switch (buf[0]) {
	case LINK_1P62G:
	case LINK_2P7G:
	case LINK_5P4G:
	case LINK_6P75G:
		sp_tx_set_link_bw(anx78xx, buf[0]);
		sp.tx_test_bw = buf[0];
		break;
	default:
		sp_tx_set_link_bw(anx78xx, LINK_6P75G);
		sp.tx_test_bw = LINK_6P75G;
		break;
	}

	/* DPCD 0x248 PHY_TEST_PATTERN */
	sp_tx_aux_dpcdread_bytes(anx78xx, 0x0, 0x02, 0x48, 1, buf);
	dev_dbg(dev, "DPCD:0x00248 = %.2x\n", buf[0]);
	switch (buf[0]) {
	case 0:
		break;
	case 1:
		sp_reg_write(anx78xx, TX_P0, SP_TX_TRAINING_PTN_SET_REG, 0x04);
		break;
	case 2:
		sp_reg_write(anx78xx, TX_P0, SP_TX_TRAINING_PTN_SET_REG, 0x08);
		break;
	case 3:
		sp_reg_write(anx78xx, TX_P0, SP_TX_TRAINING_PTN_SET_REG, 0x0c);
		break;
	case 4:
		sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x02, 0x50, 0xa,
					 buf);
		for (i = 0; i < 10; i++) {
			sp_reg_write(anx78xx, TX_P1,
				     SP_TX_LT_TEST_PATTERN_REG0 + i,
				     buf[0]);
		}
		sp_reg_write(anx78xx, TX_P0, SP_TX_TRAINING_PTN_SET_REG, 0x30);
		break;
	case 5:
		sp_reg_write(anx78xx, TX_P0, ADDR_DP_CEP_TRAINING_CTRL0, 0x00);
		sp_reg_write(anx78xx, TX_P0, ADDR_DP_CEP_TRAINING_CTRL1, 0x01);
		sp_reg_write(anx78xx, TX_P0, SP_TX_TRAINING_PTN_SET_REG, 0x14);
		break;
	}

	sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x00, 0x03, 1, buf);
	dev_dbg(dev, "DPCD:0x00003 = %.2x\n", buf[0]);
	if (buf[0] & 0x01)
		sp_tx_config_ssc(anx78xx, SSC_DEP_4000PPM);
	else
		sp_tx_spread_enable(anx78xx, false);

	/* get swing and emphasis adjust request */
	sp_reg_read(anx78xx, TX_P0, SP_TX_LT_SET_REG, &b_sw);

	sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x02, 0x06, 1, buf);
	dev_dbg(dev, "DPCD:0x00206 = %.2x\n", buf[0]);
	switch (buf[0] & 0x0f) {
	case 0x00:
	case 0x01:
	case 0x02:
	case 0x03:
		sp_reg_write(anx78xx, TX_P0, SP_TX_LT_SET_REG,
			     (b_sw & ~TX_SW_SET_MASK) | (buf[0] & 0x0f));
		break;
	case 0x04:
	case 0x05:
	case 0x06:
		sp_reg_write(anx78xx, TX_P0, SP_TX_LT_SET_REG,
			     (b_sw & ~TX_SW_SET_MASK) |
			     ((buf[0] & 0x0f) + 4));
		break;
	case 0x08:
		sp_reg_write(anx78xx, TX_P0, SP_TX_LT_SET_REG,
			     (b_sw & ~TX_SW_SET_MASK) | 0x10);
		break;
	case 0x09:
		sp_reg_write(anx78xx, TX_P0, SP_TX_LT_SET_REG,
			     (b_sw & ~TX_SW_SET_MASK) | 0x11);
		break;
	case 0x0c:
		sp_reg_write(anx78xx, TX_P0, SP_TX_LT_SET_REG,
			     (b_sw & ~TX_SW_SET_MASK) | 0x18);
		break;
	default:
		break;
	}
}

static void sp_hpd_irq_process(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u8 val;
	u8 test_vector;
	u8 buf[6];

	sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x02, 0x00, 6, buf);
	dev_dbg(dev, "+++++++++++++Get HPD IRQ %x\n", buf[1]);

	if (buf[1] != 0)
		sp_tx_aux_dpcdwrite_bytes(anx78xx, 0x00, 0x02,
					  DPCD_SERVICE_IRQ_VECTOR, 1,
					  &buf[1]);

	/* HDCP IRQ */
	if ((buf[1] & CP_IRQ) &&
	    (sp.hdcp_state > HDCP_WAITING_FINISH ||
	     sp.tx_system_state >= STATE_HDCP_AUTH)) {
		sp_tx_aux_dpcdread_bytes(anx78xx, 0x06, 0x80, 0x29, 1,
					 &val);
		if (val & 0x04) {
			if (!hdcp_repeater_mode(anx78xx)) {
				system_state_change_with_case(anx78xx,
							      STATE_HDCP_AUTH);
				sp_tx_clean_hdcp_status(anx78xx);
			} else {
				sp.repeater_state = HDCP_ERROR;
			}
			dev_dbg(dev, "CP_IRQ, HDCP sync lost.\n");
		}
	}

	/* PHY and Link CTS test */
	if (buf[1] & TEST_IRQ) {
		sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x02, 0x18, 1,
					 &test_vector);

		if (test_vector & 0x01) {
			sp.tx_test_lt = true;

			sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x02, 0x19, 1,
						 &val);
			switch (val) {
			case LINK_1P62G:
			case LINK_2P7G:
			case LINK_5P4G:
			case LINK_6P75G:
				sp_tx_set_link_bw(anx78xx, val);
				sp.tx_test_bw = val;
				break;
			default:
				sp_tx_set_link_bw(anx78xx, LINK_6P75G);
				sp.tx_test_bw = LINK_6P75G;
				break;
			}

			dev_dbg(dev, " test_bw = %.2x\n", sp.tx_test_bw);

			sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x02, 0x60, 1,
						 &val);
			val = val | TEST_ACK;
			sp_tx_aux_dpcdwrite_bytes(anx78xx, 0x00, 0x02, 0x60, 1,
						  &val);

			dev_dbg(dev, "Set TEST_ACK!\n");
			if (sp.tx_system_state >= STATE_LINK_TRAINING) {
				sp.tx_lt_state = LT_INIT;
				sp_tx_set_sys_state(anx78xx,
						    STATE_LINK_TRAINING);
			}
			dev_dbg(dev, "IRQ:test-LT request!\n");
		}

		if (test_vector & 0x02) {
			sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x02, 0x60, 1,
						 &val);
			val = val | TEST_ACK;
			sp_tx_aux_dpcdwrite_bytes(anx78xx, 0x00, 0x02, 0x60, 1,
						  &val);
		}
		if (test_vector & 0x04) {
			if (sp.tx_system_state > STATE_PARSE_EDID)
				sp_tx_set_sys_state(anx78xx, STATE_PARSE_EDID);
			sp.tx_test_edid = true;
			dev_dbg(dev, "Test EDID Requested!\n");
		}

		if (test_vector & 0x08) {
			sp.tx_test_lt = true;

			sp_tx_phy_auto_test(anx78xx);

			sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x02, 0x60, 1,
						 &val);
			val = val | 0x01;
			sp_tx_aux_dpcdwrite_bytes(anx78xx, 0x00, 0x02, 0x60, 1,
						  &val);
		}
	}

	if (sp.tx_system_state > STATE_LINK_TRAINING) {
		if ((sp.tx_system_state == STATE_HDCP_AUTH) &&
		    (buf[1] & CP_IRQ)) {
			dev_dbg(dev, "CP_IRQ!\n");
		} else if (!(buf[4] & 0x01) || ((buf[2] & 0x05) != 0x05)) {
			sp_tx_set_sys_state(anx78xx, STATE_LINK_TRAINING);
			dev_dbg(dev, "INT: re-LT request!\n");
			return;
		}

		dev_dbg(dev, "Lane align %x\n", buf[4]);
		dev_dbg(dev, "Lane clock recovery %x\n", buf[2]);
	}
}

static void sp_tx_packet_vsi_init(struct anx78xx *anx78xx)
{
	u8 val;
	int i;

	sp.tx_packet_vsi.infoframe.type = HDMI_INFOFRAME_TYPE_VENDOR;
	sp.tx_packet_vsi.infoframe.version = 1;
	sp.tx_packet_vsi.infoframe.length = HDMI_VSI_INFOFRAME_SIZE;

	for (i = 0; i < sp.tx_packet_vsi.infoframe.length; i++) {
		sp_reg_read(anx78xx, RX_P1, HDMI_RX_MPEG_DATA00_REG + i,
			    &val);
		sp.tx_packet_mpeg.data[i] = val;
	}
}

static void sp_tx_packet_mpeg_init(struct anx78xx *anx78xx)
{
	u8 val;
	int i;

	sp.tx_packet_mpeg.infoframe.type = HDMI_INFOFRAME_TYPE_MPEG;
	sp.tx_packet_mpeg.infoframe.version = 1;
	sp.tx_packet_mpeg.infoframe.length = HDMI_MPEG_INFOFRAME_SIZE;

	for (i = 0; i < sp.tx_packet_mpeg.infoframe.length; i++) {
		sp_reg_read(anx78xx, RX_P1, HDMI_RX_MPEG_DATA00_REG + i,
			    &val);
		sp.tx_packet_mpeg.data[i] = val;
	}
}

static void sp_tx_auth_done_int_handler(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u8 buf[2];

	if (hdcp_repeater_mode(anx78xx)) {
		sp_reg_read(anx78xx, TX_P0, HDCP_STATUS, &buf[0]);
		if ((buf[0] & AUTHEN_PASS) &&
		    (sp.repeater_state == HDCP_DOING))
			sp.repeater_state = HDCP_DONE;
		else
			sp.repeater_state = HDCP_ERROR;

		return;
	}

	if (sp.hdcp_state > HDCP_HW_ENABLE &&
	    sp.tx_system_state == STATE_HDCP_AUTH) {
		sp_reg_read(anx78xx, TX_P0, HDCP_RX_BSTATUS0, &buf[0]);
		sp_reg_read(anx78xx, TX_P0, HDCP_RX_BSTATUS1, &buf[1]);
		if ((buf[0] & 0x08) || (buf[1] & 0x80)) {
			dev_dbg(dev, "max cascade/devs exceeded!\n");
			sp_tx_hdcp_encryption_disable(anx78xx);
			sp.hdcp_state = HDCP_FINISH;
		} else {
			sp_reg_read(anx78xx, TX_P0, HDCP_STATUS, buf);
		}

		if (buf[0] & AUTHEN_PASS) {
			sp_tx_aux_dpcdread_bytes(anx78xx, 0x06, 0x80, 0x2a, 2,
						 buf);
			if ((buf[0] & 0x08) || (buf[1] & 0x80)) {
				dev_dbg(dev, "max cascade/devs exceeded!\n");
				sp_tx_hdcp_encryption_disable(anx78xx);
			} else
				dev_dbg(dev, "%s\n",
					"Authentication pass in Auth_Done");

			sp.hdcp_state = HDCP_FINISH;
		} else {
			dev_err(dev, "Authentication failed in AUTH_done\n");
			sp_tx_video_mute(anx78xx, true);
			sp_tx_clean_hdcp_status(anx78xx);
			sp.hdcp_state = HDCP_FAILED;
		}
	}
}

static void sp_tx_lt_done_int_handler(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u8 val;

	if (sp.tx_lt_state == LT_WAITING_FINISH &&
	    sp.tx_system_state == STATE_LINK_TRAINING) {
		sp_reg_read(anx78xx, TX_P0, LT_CTRL, &val);
		if (val & LT_ERROR_TYPE) {
			val = (val & LT_ERROR_TYPE) >> 4;
			dev_dbg(dev, "LT failed in interrupt, ERR = %.2x\n",
				val);
			sp.tx_lt_state = LT_ERROR;
		} else {
			dev_dbg(dev, "lt_done: LT Finish\n");
			sp.tx_lt_state = LT_FINISH;
		}
	}
}

static void sp_hdmi_rx_clk_det_int(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;

	dev_dbg(dev, "*HDMI_RX Interrupt: Pixel Clock Change.\n");
	if (sp.tx_system_state > STATE_VIDEO_OUTPUT) {
		sp_tx_video_mute(anx78xx, true);
		sp_tx_enable_audio_output(anx78xx, false);
		sp_tx_set_sys_state(anx78xx, STATE_VIDEO_OUTPUT);
	}
}

static void sp_hdmi_rx_hdmi_dvi_int(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u8 val;

	sp_reg_read(anx78xx, RX_P0, HDMI_STATUS, &val);
	if ((val & HDMI_DET) == DVI_MODE) {
		dev_dbg(dev, "Detected DVI MODE -> mute audio\n");
		hdmi_rx_mute_audio(anx78xx, true);
		system_state_change_with_case(anx78xx, STATE_LINK_TRAINING);
	}
}

static void sp_hdmi_rx_new_avi_int(struct anx78xx *anx78xx)
{
	sp_tx_lvttl_bit_mapping(anx78xx);
	sp_tx_set_colorspace(anx78xx);
	sp_tx_packet_avi_init(anx78xx);
	sp_tx_config_packets(anx78xx, AVI_PACKETS);
}

static void sp_hdmi_rx_new_vsi_int(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u8 hdmi_video_format, v3d_structure, mpeg_type, mpeg_ver;

	sp_reg_clear_bits(anx78xx, TX_P0, SP_TX_3D_VSC_CTRL,
			  INFO_FRAME_VSC_EN);

	/* VSI package header */
	sp_reg_read(anx78xx, RX_P1, HDMI_RX_MPEG_TYPE_REG, &mpeg_type);
	sp_reg_read(anx78xx, RX_P1, HDMI_RX_MPEG_VER_REG, &mpeg_ver);
	if ((mpeg_type || mpeg_ver) != 0x01)
		return;

	dev_dbg(dev, "Setup VSI package!\n");

	sp_tx_packet_vsi_init(anx78xx);
	sp_tx_config_packets(anx78xx, VSI_PACKETS);

	sp_reg_read(anx78xx, RX_P1, HDMI_RX_MPEG_DATA03_REG,
		    &hdmi_video_format);

	if ((hdmi_video_format & 0xe0) == 0x40) {
		dev_dbg(dev, "3D VSI packet detected. Config VSC packet\n");

		sp_reg_read(anx78xx, RX_P1, HDMI_RX_MPEG_DATA05_REG,
			    &v3d_structure);

		switch (v3d_structure & 0xf0) {
		case 0x00:
			v3d_structure = 0x02;
			break;
		case 0x20:
			v3d_structure = 0x03;
			break;
		case 0x30:
			v3d_structure = 0x04;
			break;
		default:
			v3d_structure = 0x00;
			dev_dbg(dev, "3D structure is not supported\n");
			break;
		}
		sp_reg_write(anx78xx, TX_P0, SP_TX_VSC_DB1, v3d_structure);
	}
	sp_reg_set_bits(anx78xx, TX_P0, SP_TX_3D_VSC_CTRL, INFO_FRAME_VSC_EN);
	sp_reg_clear_bits(anx78xx, TX_P0, SP_TX_PKT_EN_REG, SPD_IF_EN);
	sp_reg_set_bits(anx78xx, TX_P0, SP_TX_PKT_EN_REG, SPD_IF_UD);
	sp_reg_set_bits(anx78xx, TX_P0, SP_TX_PKT_EN_REG, SPD_IF_EN);
}

static void sp_hdmi_rx_no_vsi_int(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u8 val;

	sp_reg_read(anx78xx, TX_P0, SP_TX_3D_VSC_CTRL, &val);
	if (val & INFO_FRAME_VSC_EN) {
		dev_dbg(dev, "No new VSI is received, disable VSC packet\n");
		val &= ~INFO_FRAME_VSC_EN;
		sp_reg_write(anx78xx, TX_P0, SP_TX_3D_VSC_CTRL, val);
		sp_tx_packet_mpeg_init(anx78xx);
		sp_tx_config_packets(anx78xx, MPEG_PACKETS);
	}
}

static inline void sp_hdmi_rx_restart_audio_chk(struct anx78xx *anx78xx)
{
	system_state_change_with_case(anx78xx, STATE_AUDIO_OUTPUT);
}

static void sp_hdmi_rx_cts_rcv_int(struct anx78xx *anx78xx)
{
	if (sp.tx_ao_state == AO_INIT)
		sp.tx_ao_state = AO_CTS_RCV_INT;
	else if (sp.tx_ao_state == AO_AUDIO_RCV_INT)
		sp.tx_ao_state = AO_RCV_INT_FINISH;
}

static void sp_hdmi_rx_audio_rcv_int(struct anx78xx *anx78xx)
{
	if (sp.tx_ao_state == AO_INIT)
		sp.tx_ao_state = AO_AUDIO_RCV_INT;
	else if (sp.tx_ao_state == AO_CTS_RCV_INT)
		sp.tx_ao_state = AO_RCV_INT_FINISH;
}

static void sp_hdmi_rx_audio_samplechg_int(struct anx78xx *anx78xx)
{
	u16 i;
	u8 val;

	/* transfer audio channel status from HDMI Rx to Slimport Tx */
	for (i = 0; i < 5; i++) {
		sp_reg_read(anx78xx, RX_P0, HDMI_RX_AUD_IN_CH_STATUS1_REG + i,
			    &val);
		sp_reg_write(anx78xx, TX_P2, SP_TX_AUD_CH_STATUS_REG1 + i,
			     val);
	}
}

static void sp_hdmi_rx_hdcp_error_int(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	static u8 count;

	dev_dbg(dev, "*HDMI_RX Interrupt: hdcp error.\n");
	if (count >= 40) {
		count = 0;
		dev_dbg(dev, "Lots of hdcp error occurred ...\n");
		hdmi_rx_mute_audio(anx78xx, true);
		hdmi_rx_mute_video(anx78xx, true);
		hdmi_rx_set_hpd(anx78xx, false);
		usleep_range(10000, 11000);
		hdmi_rx_set_hpd(anx78xx, true);
	} else {
		count++;
	}
}

static void sp_hdmi_rx_new_gcp_int(struct anx78xx *anx78xx)
{
	u8 val;

	sp_reg_read(anx78xx, RX_P1, HDMI_RX_GENERAL_CTRL, &val);
	if (val & SET_AVMUTE) {
		hdmi_rx_mute_video(anx78xx, true);
		hdmi_rx_mute_audio(anx78xx, true);
	} else if (val & CLEAR_AVMUTE) {
		hdmi_rx_mute_video(anx78xx, false);
		hdmi_rx_mute_audio(anx78xx, false);
	}
}

static void sp_tx_hpd_lost(struct anx78xx *anx78xx)
{
	hdmi_rx_set_hpd(anx78xx, false);
	sp_tx_set_sys_state(anx78xx, STATE_WAITING_CABLE_PLUG);
}

static void sp_tx_hpd_change(struct anx78xx *anx78xx)
{
	u8 val;

	if (sp.common_int[3] & HPD_IRQ)
		sp_hpd_irq_process(anx78xx);

	sp_reg_read(anx78xx, TX_P0, SP_TX_SYS_CTRL3_REG, &val);
	if (val & HPD_STATUS) {
		if (sp.common_int[3] & HPD_IRQ)
			sp_hpd_irq_process(anx78xx);
	} else {
		sp_reg_read(anx78xx, TX_P0, SP_TX_SYS_CTRL3_REG, &val);
		if (val & HPD_STATUS) {
			hdmi_rx_set_hpd(anx78xx, false);
			sp_tx_set_sys_state(anx78xx,
					    STATE_WAITING_CABLE_PLUG);
		}
	}
}

static void sp_tx_hpd_int_handler(struct anx78xx *anx78xx, u8 hpd_source)
{
	struct device *dev = &anx78xx->client->dev;

	switch (hpd_source) {
	case HPD_LOST:
		sp_tx_hpd_lost(anx78xx);
		break;
	case HPD_CHANGE:
		dev_dbg(dev, "HPD:____________HPD changed!\n");
		usleep_range(2000, 4000);
		sp_tx_hpd_change(anx78xx);
		break;
	default:
		break;
	}
}

static void sp_system_isr_handler(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;

	if (sp.tx_system_state == STATE_WAITING_CABLE_PLUG) {
		if (sp.common_int[3] & HPD_PLUG)
			sp_tx_hpd_int_handler(anx78xx, HPD_PLUG);
	} else  {
		if (sp.common_int[3] & HPD_CHANGE)
			sp_tx_hpd_int_handler(anx78xx, HPD_CHANGE);
		else if (sp.common_int[3] & HPD_LOST)
			sp_tx_hpd_int_handler(anx78xx, HPD_LOST);
	}

	if (sp.common_int[0] & PLL_LOCK_CHG)
		sp_tx_pll_changed_int_handler(anx78xx);

	if (sp.common_int[1] & HDCP_AUTH_DONE)
		sp_tx_auth_done_int_handler(anx78xx);

	if ((sp.common_int[2] & HDCP_LINK_CHECK_FAIL) &&
	    !hdcp_repeater_mode(anx78xx)) {
		system_state_change_with_case(anx78xx,
					      STATE_LINK_TRAINING);
		dev_dbg(dev, "HDCP Sync Lost!\n");
	}

	if (sp.dp_int & TRAINING_FINISH)
		sp_tx_lt_done_int_handler(anx78xx);

	if (sp.tx_system_state > STATE_SINK_CONNECTION) {
		if (sp.hdmi_rx_int[5] & NEW_AVI)
			sp_hdmi_rx_new_avi_int(anx78xx);
	}

	if (sp.tx_system_state > STATE_VIDEO_OUTPUT) {
		if (sp.hdmi_rx_int[6] & NEW_VS) {
			sp.hdmi_rx_int[6] &= ~NO_VSI;
			sp_hdmi_rx_new_vsi_int(anx78xx);
		}
		if (sp.hdmi_rx_int[6] & NO_VSI)
			sp_hdmi_rx_no_vsi_int(anx78xx);
	}

	if (sp.tx_system_state >= STATE_VIDEO_OUTPUT) {
		if (sp.hdmi_rx_int[0] & CKDT_CHANGE)
			sp_hdmi_rx_clk_det_int(anx78xx);

		if (sp.hdmi_rx_int[0] & SCDT_CHANGE)
			dev_dbg(dev, "HDCP Sync Detected.\n");

		if (sp.hdmi_rx_int[0] & HDMI_DVI)
			sp_hdmi_rx_hdmi_dvi_int(anx78xx);

		if ((sp.hdmi_rx_int[5] & NEW_AUD) ||
		    (sp.hdmi_rx_int[2] & AUD_MODE_CHANGE))
			sp_hdmi_rx_restart_audio_chk(anx78xx);

		if (sp.hdmi_rx_int[5] & CTS_RCV)
			sp_hdmi_rx_cts_rcv_int(anx78xx);

		if (sp.hdmi_rx_int[4] & AUDIO_RCV)
			sp_hdmi_rx_audio_rcv_int(anx78xx);

		if (sp.hdmi_rx_int[1] & HDCP_ERR)
			sp_hdmi_rx_hdcp_error_int(anx78xx);

		if (sp.hdmi_rx_int[5] & NEW_CP)
			sp_hdmi_rx_new_gcp_int(anx78xx);

		if (sp.hdmi_rx_int[1] & AUDIO_SAMPLE_CHANGE)
			sp_hdmi_rx_audio_samplechg_int(anx78xx);
	}
}

static void sp_tx_show_information(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;
	u8 val, val1;
	u16 h_res, h_act, v_res, v_act;
	u16 h_fp, h_sw, h_bp, v_fp, v_sw, v_bp;
	unsigned long refresh;
	unsigned long pclk;

	dev_dbg(dev, "\n************* SP Video Information **************\n");

	switch (sp_tx_get_link_bw(anx78xx)) {
	case LINK_1P62G:
		dev_dbg(dev, "BW = 1.62G\n");
		break;
	case LINK_2P7G:
		dev_dbg(dev, "BW = 2.7G\n");
		break;
	case LINK_5P4G:
		dev_dbg(dev, "BW = 5.4G\n");
		break;
	case LINK_6P75G:
		dev_dbg(dev, "BW = 6.75G\n");
		break;
	default:
		break;
	}

	pclk = sp_tx_pclk_calc(anx78xx);
	pclk = pclk / 10;

	sp_reg_read(anx78xx, TX_P2, SP_TX_TOTAL_LINE_STA_L, &val);
	sp_reg_read(anx78xx, TX_P2, SP_TX_TOTAL_LINE_STA_H, &val1);

	v_res = val1;
	v_res = v_res << 8;
	v_res = v_res + val;

	sp_reg_read(anx78xx, TX_P2, SP_TX_ACT_LINE_STA_L, &val);
	sp_reg_read(anx78xx, TX_P2, SP_TX_ACT_LINE_STA_H, &val1);

	v_act = val1;
	v_act = v_act << 8;
	v_act = v_act + val;

	sp_reg_read(anx78xx, TX_P2, SP_TX_TOTAL_PIXEL_STA_L, &val);
	sp_reg_read(anx78xx, TX_P2, SP_TX_TOTAL_PIXEL_STA_H, &val1);

	h_res = val1;
	h_res = h_res << 8;
	h_res = h_res + val;

	sp_reg_read(anx78xx, TX_P2, SP_TX_ACT_PIXEL_STA_L, &val);
	sp_reg_read(anx78xx, TX_P2, SP_TX_ACT_PIXEL_STA_H, &val1);

	h_act = val1;
	h_act = h_act << 8;
	h_act = h_act + val;

	sp_reg_read(anx78xx, TX_P2, SP_TX_H_F_PORCH_STA_L, &val);
	sp_reg_read(anx78xx, TX_P2, SP_TX_H_F_PORCH_STA_H, &val1);

	h_fp = val1;
	h_fp = h_fp << 8;
	h_fp = h_fp + val;

	sp_reg_read(anx78xx, TX_P2, SP_TX_H_SYNC_STA_L, &val);
	sp_reg_read(anx78xx, TX_P2, SP_TX_H_SYNC_STA_H, &val1);

	h_sw = val1;
	h_sw = h_sw << 8;
	h_sw = h_sw + val;

	sp_reg_read(anx78xx, TX_P2, SP_TX_H_B_PORCH_STA_L, &val);
	sp_reg_read(anx78xx, TX_P2, SP_TX_H_B_PORCH_STA_H, &val1);

	h_bp = val1;
	h_bp = h_bp << 8;
	h_bp = h_bp + val;

	sp_reg_read(anx78xx, TX_P2, SP_TX_V_F_PORCH_STA, &val);
	v_fp = val;

	sp_reg_read(anx78xx, TX_P2, SP_TX_V_SYNC_STA, &val);
	v_sw = val;

	sp_reg_read(anx78xx, TX_P2, SP_TX_V_B_PORCH_STA, &val);
	v_bp = val;

	dev_dbg(dev, "Total resolution is %d * %d\n", h_res, v_res);

	dev_dbg(dev, "HF=%d, HSW=%d, HBP=%d\n", h_fp, h_sw, h_bp);
	dev_dbg(dev, "VF=%d, VSW=%d, VBP=%d\n", v_fp, v_sw, v_bp);
	dev_dbg(dev, "Active resolution is %d * %d", h_act, v_act);

	if (h_res == 0 || v_res == 0) {
		refresh = 0;
	} else {
		refresh = pclk * 1000;
		refresh = refresh / h_res;
		refresh = refresh * 1000;
		refresh = refresh / v_res;
	}
	dev_dbg(dev, "   @ %ldHz\n", refresh);

	sp_reg_read(anx78xx, TX_P0, SP_TX_VID_CTRL, &val);

	if ((val & COLOR_F) == COLOR_F_RGB)
		dev_dbg(dev, "ColorSpace: RGB,");
	else if ((val & COLOR_F) == COLOR_F_YCBCR422)
		dev_dbg(dev, "ColorSpace: YCbCr422,");
	else if ((val & COLOR_F) == COLOR_F_YCBCR444)
		dev_dbg(dev, "ColorSpace: YCbCr444,");

	sp_reg_read(anx78xx, TX_P0, SP_TX_VID_CTRL, &val);

	if ((val & BPC) == BPC_6BITS)
		dev_dbg(dev, "6 BPC\n");
	else if ((val & BPC) == BPC_8BITS)
		dev_dbg(dev, "8 BPC\n");
	else if ((val & BPC) == BPC_10BITS)
		dev_dbg(dev, "10 BPC\n");
	else if ((val & BPC) == BPC_12BITS)
		dev_dbg(dev, "12 BPC\n");

	if (is_anx_dongle(anx78xx)) {
		sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x05, 0x23, 1, &val);
		dev_dbg(dev, "Analogix Dongle FW Ver %.2x\n", val & 0x7f);
	}

	dev_dbg(dev, "\n**************************************************\n");
}

static void sp_clean_system_status(struct anx78xx *anx78xx)
{
	u8 val;
	struct device *dev = &anx78xx->client->dev;

	dev_dbg(dev, "sp_clean_system_status. A -> B;\n");
	dev_dbg(dev, "A:");
	sp_print_system_state(anx78xx, sp.tx_system_state_bak);
	dev_dbg(dev, "B:");
	sp_print_system_state(anx78xx, sp.tx_system_state);

	if (sp.tx_system_state_bak >= STATE_LINK_TRAINING) {
		if (sp.tx_system_state >= STATE_AUDIO_OUTPUT) {
			hdmi_rx_mute_audio(anx78xx, true);
		} else {
			hdmi_rx_mute_video(anx78xx, true);
			sp_tx_video_mute(anx78xx, true);
		}
	}

	if (!hdcp_repeater_mode(anx78xx)) {
		if (sp.tx_system_state_bak >= STATE_HDCP_AUTH &&
		    sp.tx_system_state <= STATE_HDCP_AUTH) {
			sp_reg_read(anx78xx, TX_P0, TX_HDCP_CTRL0, &val);
			if (val & ~(KSVLIST_VLD | BKSV_SRM_PASS))
				sp_tx_clean_hdcp_status(anx78xx);
		}
	} else {
		if (sp.tx_system_state_bak > STATE_LINK_TRAINING &&
		    sp.tx_system_state <= STATE_LINK_TRAINING) {
			/* Inform AP to re-auth */
			hdmi_rx_set_hpd(anx78xx, false);
			hdmi_rx_set_termination(anx78xx, false);
			msleep(50);
		}
	}

	sp.hdcp_state = HDCP_CAPABLE_CHECK;
	sp.tx_sc_state = SC_INIT;
	sp.tx_lt_state = LT_INIT;
	sp.tx_vo_state = VO_WAIT_VIDEO_STABLE;
	/* Reset audio stable counter */
	sp.audio_stable_count = 0;
}

static void sp_aux_monitor(struct anx78xx *anx78xx)
{
	int i;
	u8 val;

	for (i = 0; i < 5; i++) {
		if (sp_tx_aux_dpcdread_bytes(anx78xx, 0x00, 0x00, 0x00,
					     1, &val)) {
			anx78xx_poweroff(anx78xx);
			sp_tx_set_sys_state(anx78xx, STATE_WAITING_CABLE_PLUG);
		} else {
			return;
		}
	}
}

static void sp_hdcp_repeater_reauth(struct anx78xx *anx78xx)
{
	u8 val, ctrl, status;
	struct device *dev = &anx78xx->client->dev;

	msleep(50);
	sp_reg_read(anx78xx, RX_P1, HDMI_RX_HDCP_STATUS_REG, &val);

	if (val & AUTH_EN) {
		sp_reg_read(anx78xx, TX_P0, TX_HDCP_CTRL0, &ctrl);
		if (ctrl & HARD_AUTH_EN) {
			sp_reg_read(anx78xx, TX_P0, HDCP_STATUS,
				    &status);
			if (!(status & AUTHEN_PASS) && (status & AUTH_FAIL)) {
				dev_dbg(dev, "Clean HDCP and re-auth\n");
				sp.repeater_state = HDCP_ERROR;
			}
		} else {
			dev_dbg(dev, "Repeater mode, enable HW HDCP\n");
			sp.repeater_state = HDCP_ERROR;
		}
	}

	sp_reg_read(anx78xx, TX_P0, TX_HDCP_CTRL0, &ctrl);
	sp_reg_read(anx78xx, TX_P0, HDCP_STATUS, &status);

	if ((ctrl == TX_HDCP_FUNCTION_ENABLE) && (status & AUTH_FAIL)) {
		dev_dbg(dev, "HDCP encryption failure 0x%02x\n", status);
		sp.repeater_state = HDCP_ERROR;
	}

	if (sp.repeater_state == HDCP_ERROR) {
		sp_tx_clean_hdcp_status(anx78xx);
		msleep(50);
		/* Clear HDCP AUTH interrupt */
		sp_reg_set_bits(anx78xx, TX_P2, SP_COMMON_INT_STATUS2,
				HDCP_AUTH_DONE);
		sp_tx_hw_hdcp_enable(anx78xx);
		sp.repeater_state = HDCP_DOING;
	}
}

static void sp_tasks_handler(struct anx78xx *anx78xx)
{
	sp_aux_monitor(anx78xx);

	if (sp.tx_system_state > STATE_WAITING_CABLE_PLUG)
		sp_system_isr_handler(anx78xx);

	/* If device supports HDCP repeater function re-auth */
	if (hdcp_repeater_mode(anx78xx))
		sp_hdcp_repeater_reauth(anx78xx);

	if (!sp.hdcp_enabled) {
		system_state_change_with_case(anx78xx, STATE_HDCP_AUTH);
		sp.hdcp_enabled = true;
	}

	/* clear up backup system state */
	if (sp.tx_system_state_bak != sp.tx_system_state)
		sp.tx_system_state_bak = sp.tx_system_state;
}

/******************End task  process********************/

void sp_main_process(struct anx78xx *anx78xx)
{
	sp_state_process(anx78xx);
	if (sp.tx_system_state > STATE_WAITING_CABLE_PLUG) {
		sp_int_receiver(anx78xx);
		sp_tasks_handler(anx78xx);
	}
}

int sp_system_init(struct anx78xx *anx78xx)
{
	struct device *dev = &anx78xx->client->dev;

	if (!sp_chip_detect(anx78xx)) {
		anx78xx_poweroff(anx78xx);
		dev_err(dev, "failed to detect anx78xx\n");
		return -ENODEV;
	}

	sp_tx_variable_init();
	return 0;
}
