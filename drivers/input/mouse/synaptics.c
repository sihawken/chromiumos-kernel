/*
 * Synaptics TouchPad PS/2 mouse driver
 *
 *   2003 Dmitry Torokhov <dtor@mail.ru>
 *     Added support for pass-through port. Special thanks to Peter Berg Larsen
 *     for explaining various Synaptics quirks.
 *
 *   2003 Peter Osterlund <petero2@telia.com>
 *     Ported to 2.5 input device infrastructure.
 *
 *   Copyright (C) 2001 Stefan Gmeiner <riddlebox@freesurf.ch>
 *     start merging tpconfig and gpm code to a xfree-input module
 *     adding some changes and extensions (ex. 3rd and 4th button)
 *
 *   Copyright (c) 1997 C. Scott Ananian <cananian@alumni.priceton.edu>
 *   Copyright (c) 1998-2000 Bruce Kalk <kall@compass.com>
 *     code for the special synaptics commands (from the tpconfig-source)
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 as published by
 * the Free Software Foundation.
 *
 * Trademarks are the property of their respective owners.
 */

#include <linux/module.h>
#include <linux/delay.h>
#include <linux/dmi.h>
#include <linux/firmware.h>
#include <linux/input/mt.h>
#include <linux/serio.h>
#include <linux/libps2.h>
#include <linux/slab.h>
#include "psmouse.h"
#include "synaptics.h"

/*
 * The x/y limits are taken from the Synaptics TouchPad interfacing Guide,
 * section 2.3.2, which says that they should be valid regardless of the
 * actual size of the sensor.
 * Note that newer firmware allows querying device for maximum useable
 * coordinates.
 */
#define XMIN_NOMINAL 1472
#define XMAX_NOMINAL 5472
#define YMIN_NOMINAL 1408
#define YMAX_NOMINAL 4448

static bool cr48_profile_sensor;

/*
 * Synaptics touchpads report the y coordinate from bottom to top, which is
 * opposite from what userspace expects.
 * This function is used to invert y before reporting.
 */
static int synaptics_invert_y(int y)
{
	return YMAX_NOMINAL + YMIN_NOMINAL - y;
}


/*****************************************************************************
 *	Stuff we need even when we do not want native Synaptics support
 ****************************************************************************/

/*
 * Set the synaptics touchpad mode byte by special commands
 */
static int synaptics_mode_cmd(struct psmouse *psmouse, unsigned char mode)
{
	unsigned char param[1];

	if (psmouse_sliced_command(psmouse, mode))
		return -1;
	param[0] = SYN_PS_SET_MODE2;
	if (ps2_command(&psmouse->ps2dev, param, PSMOUSE_CMD_SETRATE))
		return -1;
	return 0;
}

int synaptics_detect(struct psmouse *psmouse, bool set_properties)
{
	struct ps2dev *ps2dev = &psmouse->ps2dev;
	unsigned char param[4];

	param[0] = 0;

	ps2_command(ps2dev, param, PSMOUSE_CMD_SETRES);
	ps2_command(ps2dev, param, PSMOUSE_CMD_SETRES);
	ps2_command(ps2dev, param, PSMOUSE_CMD_SETRES);
	ps2_command(ps2dev, param, PSMOUSE_CMD_SETRES);
	ps2_command(ps2dev, param, PSMOUSE_CMD_GETINFO);

	if (param[1] != 0x47)
		return -ENODEV;

	if (set_properties) {
		psmouse->vendor = "Synaptics";
		psmouse->name = "TouchPad";
	}

	return 0;
}

void synaptics_reset(struct psmouse *psmouse)
{
	/* reset touchpad back to relative mode, gestures enabled */
	synaptics_mode_cmd(psmouse, 0);
}

#ifdef CONFIG_MOUSE_PS2_SYNAPTICS

/*****************************************************************************
 *	Synaptics communications functions
 ****************************************************************************/

/*
 * Send a command to the synpatics touchpad by special commands
 */
static int synaptics_send_cmd(struct psmouse *psmouse, unsigned char c, unsigned char *param)
{
	if (psmouse_sliced_command(psmouse, c))
		return -1;
	if (ps2_command(&psmouse->ps2dev, param, PSMOUSE_CMD_GETINFO))
		return -1;
	return 0;
}

/*
 * Read the model-id bytes from the touchpad
 * see also SYN_MODEL_* macros
 */
static int synaptics_model_id(struct psmouse *psmouse)
{
	struct synaptics_data *priv = psmouse->private;
	unsigned char mi[3];

	if (synaptics_send_cmd(psmouse, SYN_QUE_MODEL, mi))
		return -1;
	priv->model_id = (mi[0]<<16) | (mi[1]<<8) | mi[2];
	return 0;
}

/*
 * Read the board id from the touchpad
 * The board id is encoded in the "QUERY MODES" response
 */
static int synaptics_board_id(struct psmouse *psmouse)
{
	struct synaptics_data *priv = psmouse->private;
	unsigned char bid[3];

	if (synaptics_send_cmd(psmouse, SYN_QUE_MODES, bid))
		return -1;
	priv->board_id = (((unsigned)bid[0] & 0xfc) << 6) | (unsigned)bid[1];
	return 0;
}

/*
 * Read the firmware id from the touchpad
 */
static int synaptics_firmware_id(struct psmouse *psmouse)
{
	struct synaptics_data *priv = psmouse->private;
	unsigned char fwid[3];

	if (synaptics_send_cmd(psmouse, SYN_QUE_FIRMWARE_ID, fwid))
		return -1;
	priv->firmware_id = (fwid[0] << 16) | (fwid[1] << 8) | fwid[2];
	return 0;
}

/*
 * Read the capability-bits from the touchpad
 * see also the SYN_CAP_* macros
 */
static int synaptics_capability(struct psmouse *psmouse)
{
	struct synaptics_data *priv = psmouse->private;
	unsigned char cap[3];

	if (synaptics_send_cmd(psmouse, SYN_QUE_CAPABILITIES, cap))
		return -1;
	priv->capabilities = (cap[0] << 16) | (cap[1] << 8) | cap[2];
	priv->ext_cap = priv->ext_cap_0c = 0;

	/*
	 * Older firmwares had submodel ID fixed to 0x47
	 */
	if (SYN_ID_FULL(priv->identity) < 0x705 &&
	    SYN_CAP_SUBMODEL_ID(priv->capabilities) != 0x47) {
		return -1;
	}

	/*
	 * Unless capExtended is set the rest of the flags should be ignored
	 */
	if (!SYN_CAP_EXTENDED(priv->capabilities))
		priv->capabilities = 0;

	if (SYN_EXT_CAP_REQUESTS(priv->capabilities) >= 1) {
		if (synaptics_send_cmd(psmouse, SYN_QUE_EXT_CAPAB, cap)) {
			psmouse_warn(psmouse,
				     "device claims to have extended capabilities, but I'm not able to read them.\n");
		} else {
			priv->ext_cap = (cap[0] << 16) | (cap[1] << 8) | cap[2];

			/*
			 * if nExtBtn is greater than 8 it should be considered
			 * invalid and treated as 0
			 */
			if (SYN_CAP_MULTI_BUTTON_NO(priv->ext_cap) > 8)
				priv->ext_cap &= 0xff0fff;
		}
	}

	if (SYN_EXT_CAP_REQUESTS(priv->capabilities) >= 4) {
		if (synaptics_send_cmd(psmouse, SYN_QUE_EXT_CAPAB_0C, cap)) {
			psmouse_warn(psmouse,
				     "device claims to have extended capability 0x0c, but I'm not able to read it.\n");
		} else {
			priv->ext_cap_0c = (cap[0] << 16) | (cap[1] << 8) | cap[2];
		}
	}

	return 0;
}

/*
 * Identify Touchpad
 * See also the SYN_ID_* macros
 */
static int synaptics_identify(struct psmouse *psmouse)
{
	struct synaptics_data *priv = psmouse->private;
	unsigned char id[3];

	if (synaptics_send_cmd(psmouse, SYN_QUE_IDENTIFY, id))
		return -1;
	priv->identity = (id[0]<<16) | (id[1]<<8) | id[2];
	if (SYN_ID_IS_SYNAPTICS(priv->identity))
		return 0;
	return -1;
}

/*
 * Read touchpad resolution and maximum reported coordinates
 * Resolution is left zero if touchpad does not support the query
 */
static int synaptics_resolution(struct psmouse *psmouse)
{
	struct synaptics_data *priv = psmouse->private;
	unsigned char resp[3];

	if (SYN_ID_MAJOR(priv->identity) < 4)
		return 0;

	if (synaptics_send_cmd(psmouse, SYN_QUE_RESOLUTION, resp) == 0) {
		if (resp[0] != 0 && (resp[1] & 0x80) && resp[2] != 0) {
			priv->x_res = resp[0]; /* x resolution in units/mm */
			priv->y_res = resp[2]; /* y resolution in units/mm */
		}
	}

	if (SYN_EXT_CAP_REQUESTS(priv->capabilities) >= 5 &&
	    SYN_CAP_MAX_DIMENSIONS(priv->ext_cap_0c)) {
		if (synaptics_send_cmd(psmouse, SYN_QUE_EXT_MAX_COORDS, resp)) {
			psmouse_warn(psmouse,
				     "device claims to have max coordinates query, but I'm not able to read it.\n");
		} else {
			priv->x_max = (resp[0] << 5) | ((resp[1] & 0x0f) << 1);
			priv->y_max = (resp[2] << 5) | ((resp[1] & 0xf0) >> 3);
		}
	}

	if (SYN_EXT_CAP_REQUESTS(priv->capabilities) >= 7 &&
	    SYN_CAP_MIN_DIMENSIONS(priv->ext_cap_0c)) {
		if (synaptics_send_cmd(psmouse, SYN_QUE_EXT_MIN_COORDS, resp)) {
			psmouse_warn(psmouse,
				     "device claims to have min coordinates query, but I'm not able to read it.\n");
		} else {
			priv->x_min = (resp[0] << 5) | ((resp[1] & 0x0f) << 1);
			priv->y_min = (resp[2] << 5) | ((resp[1] & 0xf0) >> 3);
		}
	}

	return 0;
}

static int synaptics_query_hardware(struct psmouse *psmouse)
{
	if (synaptics_identify(psmouse))
		return -1;
	if (synaptics_model_id(psmouse))
		return -1;
	if (synaptics_firmware_id(psmouse))
		return -1;
	if (synaptics_board_id(psmouse))
		return -1;
	if (synaptics_capability(psmouse))
		return -1;
	if (synaptics_resolution(psmouse))
		return -1;

	return 0;
}

static int synaptics_set_advanced_gesture_mode(struct psmouse *psmouse)
{
	static unsigned char param = 0xc8;
	struct synaptics_data *priv = psmouse->private;

	if (!(SYN_CAP_ADV_GESTURE(priv->ext_cap_0c) ||
	      SYN_CAP_IMAGE_SENSOR(priv->ext_cap_0c)))
		return 0;

	if (psmouse_sliced_command(psmouse, SYN_QUE_MODEL))
		return -1;

	if (ps2_command(&psmouse->ps2dev, &param, PSMOUSE_CMD_SETRATE))
		return -1;

	/* Advanced gesture mode also sends multi finger data */
	priv->capabilities |= BIT(1);

	return 0;
}

static int synaptics_set_mode(struct psmouse *psmouse)
{
	struct synaptics_data *priv = psmouse->private;

	priv->mode = 0;
	if (priv->absolute_mode)
		priv->mode |= SYN_BIT_ABSOLUTE_MODE;
	if (priv->disable_gesture)
		priv->mode |= SYN_BIT_DISABLE_GESTURE;
	if (psmouse->rate >= 80)
		priv->mode |= SYN_BIT_HIGH_RATE;
	if (SYN_CAP_EXTENDED(priv->capabilities))
		priv->mode |= SYN_BIT_W_MODE;

	if (synaptics_mode_cmd(psmouse, priv->mode))
		return -1;

	if (priv->absolute_mode &&
	    synaptics_set_advanced_gesture_mode(psmouse)) {
		psmouse_err(psmouse, "Advanced gesture mode init failed.\n");
		return -1;
	}

	return 0;
}

static void synaptics_set_rate(struct psmouse *psmouse, unsigned int rate)
{
	struct synaptics_data *priv = psmouse->private;

	/*
	 * Ignore when entering bootloader.
	 * Instead, just awaken the waiting bl_enter routine.
	 */
	if (priv->bl_entering) {
		up(&priv->bl_sem);
		return;
	}

	if (rate >= 80) {
		priv->mode |= SYN_BIT_HIGH_RATE;
		psmouse->rate = 80;
	} else {
		priv->mode &= ~SYN_BIT_HIGH_RATE;
		psmouse->rate = 40;
	}

	synaptics_mode_cmd(psmouse, priv->mode);
}

/*****************************************************************************
 *	Synaptics pass-through PS/2 port support
 ****************************************************************************/
static int synaptics_pt_write(struct serio *serio, unsigned char c)
{
	struct psmouse *parent = serio_get_drvdata(serio->parent);
	char rate_param = SYN_PS_CLIENT_CMD; /* indicates that we want pass-through port */

	if (psmouse_sliced_command(parent, c))
		return -1;
	if (ps2_command(&parent->ps2dev, &rate_param, PSMOUSE_CMD_SETRATE))
		return -1;
	return 0;
}

static int synaptics_pt_start(struct serio *serio)
{
	struct psmouse *parent = serio_get_drvdata(serio->parent);
	struct synaptics_data *priv = parent->private;

	serio_pause_rx(parent->ps2dev.serio);
	priv->pt_port = serio;
	serio_continue_rx(parent->ps2dev.serio);

	return 0;
}

static void synaptics_pt_stop(struct serio *serio)
{
	struct psmouse *parent = serio_get_drvdata(serio->parent);
	struct synaptics_data *priv = parent->private;

	serio_pause_rx(parent->ps2dev.serio);
	priv->pt_port = NULL;
	serio_continue_rx(parent->ps2dev.serio);
}

static int synaptics_is_pt_packet(unsigned char *buf)
{
	return (buf[0] & 0xFC) == 0x84 && (buf[3] & 0xCC) == 0xC4;
}

static void synaptics_pass_pt_packet(struct serio *ptport, unsigned char *packet)
{
	struct psmouse *child = serio_get_drvdata(ptport);

	if (child && child->state == PSMOUSE_ACTIVATED) {
		serio_interrupt(ptport, packet[1], 0);
		serio_interrupt(ptport, packet[4], 0);
		serio_interrupt(ptport, packet[5], 0);
		if (child->pktsize == 4)
			serio_interrupt(ptport, packet[2], 0);
	} else
		serio_interrupt(ptport, packet[1], 0);
}

static void synaptics_pt_activate(struct psmouse *psmouse)
{
	struct synaptics_data *priv = psmouse->private;
	struct psmouse *child = serio_get_drvdata(priv->pt_port);

	/* adjust the touchpad to child's choice of protocol */
	if (child) {
		if (child->pktsize == 4)
			priv->mode |= SYN_BIT_FOUR_BYTE_CLIENT;
		else
			priv->mode &= ~SYN_BIT_FOUR_BYTE_CLIENT;

		if (synaptics_mode_cmd(psmouse, priv->mode))
			psmouse_warn(psmouse,
				     "failed to switch guest protocol\n");
	}
}

static void synaptics_pt_create(struct psmouse *psmouse)
{
	struct serio *serio;

	serio = kzalloc(sizeof(struct serio), GFP_KERNEL);
	if (!serio) {
		psmouse_err(psmouse,
			    "not enough memory for pass-through port\n");
		return;
	}

	serio->id.type = SERIO_PS_PSTHRU;
	strlcpy(serio->name, "Synaptics pass-through", sizeof(serio->name));
	strlcpy(serio->phys, "synaptics-pt/serio0", sizeof(serio->name));
	serio->write = synaptics_pt_write;
	serio->start = synaptics_pt_start;
	serio->stop = synaptics_pt_stop;
	serio->parent = psmouse->ps2dev.serio;

	psmouse->pt_activate = synaptics_pt_activate;

	psmouse_info(psmouse, "serio: %s port at %s\n",
		     serio->name, psmouse->phys);
	serio_register_port(serio);
}

/*****************************************************************************
 *	Functions to interpret the absolute mode packets
 ****************************************************************************/

static void synaptics_mt_state_set(struct synaptics_mt_state *state, int count,
				   int sgm, int agm)
{
	state->count = count;
	state->sgm = sgm;
	state->agm = agm;
}

static void synaptics_parse_agm(const unsigned char buf[],
				struct synaptics_data *priv,
				struct synaptics_hw_state *hw)
{
	struct synaptics_hw_state *agm = &priv->agm;
	int agm_packet_type;

	agm_packet_type = (buf[5] & 0x30) >> 4;
	switch (agm_packet_type) {
	case 1:
		/* Gesture packet: (x, y, z) half resolution */
		agm->w = hw->w;
		agm->x = (((buf[4] & 0x0f) << 8) | buf[1]) << 1;
		agm->y = (((buf[4] & 0xf0) << 4) | buf[2]) << 1;
		agm->z = ((buf[3] & 0x30) | (buf[5] & 0x0f)) << 1;
		break;

	case 2:
		/* AGM-CONTACT packet: (count, sgm, agm) */
		synaptics_mt_state_set(&agm->mt_state, buf[1], buf[2], buf[4]);
		break;

	default:
		break;
	}

	/* Record that at least one AGM has been received since last SGM */
	priv->agm_pending = true;
}

static int synaptics_parse_hw_state(const unsigned char buf[],
				    struct synaptics_data *priv,
				    struct synaptics_hw_state *hw)
{
	memset(hw, 0, sizeof(struct synaptics_hw_state));

	if (SYN_MODEL_NEWABS(priv->model_id)) {
		hw->w = (((buf[0] & 0x30) >> 2) |
			 ((buf[0] & 0x04) >> 1) |
			 ((buf[3] & 0x04) >> 2));

		hw->left  = (buf[0] & 0x01) ? 1 : 0;
		hw->right = (buf[0] & 0x02) ? 1 : 0;

		if (SYN_CAP_CLICKPAD(priv->ext_cap_0c)) {
			/*
			 * Clickpad's button is transmitted as middle button,
			 * however, since it is primary button, we will report
			 * it as BTN_LEFT.
			 */
			hw->left = ((buf[0] ^ buf[3]) & 0x01) ? 1 : 0;

		} else if (SYN_CAP_MIDDLE_BUTTON(priv->capabilities)) {
			hw->middle = ((buf[0] ^ buf[3]) & 0x01) ? 1 : 0;
			if (hw->w == 2)
				hw->scroll = (signed char)(buf[1]);
		}

		if (SYN_CAP_FOUR_BUTTON(priv->capabilities)) {
			hw->up   = ((buf[0] ^ buf[3]) & 0x01) ? 1 : 0;
			hw->down = ((buf[0] ^ buf[3]) & 0x02) ? 1 : 0;
		}

		if ((SYN_CAP_ADV_GESTURE(priv->ext_cap_0c) ||
			SYN_CAP_IMAGE_SENSOR(priv->ext_cap_0c)) &&
		    hw->w == 2) {
			synaptics_parse_agm(buf, priv, hw);
			return 1;
		}

		hw->x = (((buf[3] & 0x10) << 8) |
			 ((buf[1] & 0x0f) << 8) |
			 buf[4]);
		hw->y = (((buf[3] & 0x20) << 7) |
			 ((buf[1] & 0xf0) << 4) |
			 buf[5]);
		hw->z = buf[2];

		if (SYN_CAP_MULTI_BUTTON_NO(priv->ext_cap) &&
		    ((buf[0] ^ buf[3]) & 0x02)) {
			switch (SYN_CAP_MULTI_BUTTON_NO(priv->ext_cap) & ~0x01) {
			default:
				/*
				 * if nExtBtn is greater than 8 it should be
				 * considered invalid and treated as 0
				 */
				break;
			case 8:
				hw->ext_buttons |= ((buf[5] & 0x08)) ? 0x80 : 0;
				hw->ext_buttons |= ((buf[4] & 0x08)) ? 0x40 : 0;
			case 6:
				hw->ext_buttons |= ((buf[5] & 0x04)) ? 0x20 : 0;
				hw->ext_buttons |= ((buf[4] & 0x04)) ? 0x10 : 0;
			case 4:
				hw->ext_buttons |= ((buf[5] & 0x02)) ? 0x08 : 0;
				hw->ext_buttons |= ((buf[4] & 0x02)) ? 0x04 : 0;
			case 2:
				hw->ext_buttons |= ((buf[5] & 0x01)) ? 0x02 : 0;
				hw->ext_buttons |= ((buf[4] & 0x01)) ? 0x01 : 0;
			}
		}
	} else {
		hw->x = (((buf[1] & 0x1f) << 8) | buf[2]);
		hw->y = (((buf[4] & 0x1f) << 8) | buf[5]);

		hw->z = (((buf[0] & 0x30) << 2) | (buf[3] & 0x3F));
		hw->w = (((buf[1] & 0x80) >> 4) | ((buf[0] & 0x04) >> 1));

		hw->left  = (buf[0] & 0x01) ? 1 : 0;
		hw->right = (buf[0] & 0x02) ? 1 : 0;
	}

	return 0;
}

static void synaptics_report_semi_mt_slot(struct input_dev *dev, int slot,
					  bool active, int x, int y)
{
	input_mt_slot(dev, slot);
	input_mt_report_slot_state(dev, MT_TOOL_FINGER, active);
	if (active) {
		input_report_abs(dev, ABS_MT_POSITION_X, x);
		input_report_abs(dev, ABS_MT_POSITION_Y, synaptics_invert_y(y));
	}
}

static void synaptics_report_semi_mt_data(struct input_dev *dev,
					  const struct synaptics_hw_state *a,
					  const struct synaptics_hw_state *b,
					  int num_fingers)
{
	if (num_fingers >= 2) {
		synaptics_report_semi_mt_slot(dev, 0, true, min(a->x, b->x),
					      min(a->y, b->y));
		synaptics_report_semi_mt_slot(dev, 1, true, max(a->x, b->x),
					      max(a->y, b->y));
	} else if (num_fingers == 1) {
		synaptics_report_semi_mt_slot(dev, 0, true, a->x, a->y);
		synaptics_report_semi_mt_slot(dev, 1, false, 0, 0);
	} else {
		synaptics_report_semi_mt_slot(dev, 0, false, 0, 0);
		synaptics_report_semi_mt_slot(dev, 1, false, 0, 0);
	}
}

static void synaptics_report_buttons(struct psmouse *psmouse,
				     const struct synaptics_hw_state *hw)
{
	struct input_dev *dev = psmouse->dev;
	struct synaptics_data *priv = psmouse->private;
	int i;

	input_report_key(dev, BTN_LEFT, hw->left);
	input_report_key(dev, BTN_RIGHT, hw->right);

	if (SYN_CAP_MIDDLE_BUTTON(priv->capabilities))
		input_report_key(dev, BTN_MIDDLE, hw->middle);

	if (SYN_CAP_FOUR_BUTTON(priv->capabilities)) {
		input_report_key(dev, BTN_FORWARD, hw->up);
		input_report_key(dev, BTN_BACK, hw->down);
	}

	for (i = 0; i < SYN_CAP_MULTI_BUTTON_NO(priv->ext_cap); i++)
		input_report_key(dev, BTN_0 + i, hw->ext_buttons & (1 << i));
}

static void synaptics_report_slot(struct input_dev *dev, int slot,
				  const struct synaptics_hw_state *hw)
{
	input_mt_slot(dev, slot);
	input_mt_report_slot_state(dev, MT_TOOL_FINGER, (hw != NULL));
	if (!hw)
		return;

	input_report_abs(dev, ABS_MT_POSITION_X, hw->x);
	input_report_abs(dev, ABS_MT_POSITION_Y, synaptics_invert_y(hw->y));
	input_report_abs(dev, ABS_MT_PRESSURE, hw->z);
}

static void synaptics_report_mt_data(struct psmouse *psmouse,
				     struct synaptics_mt_state *mt_state,
				     const struct synaptics_hw_state *sgm)
{
	struct input_dev *dev = psmouse->dev;
	struct synaptics_data *priv = psmouse->private;
	struct synaptics_hw_state *agm = &priv->agm;
	struct synaptics_mt_state *old = &priv->mt_state;

	switch (mt_state->count) {
	case 0:
		synaptics_report_slot(dev, 0, NULL);
		synaptics_report_slot(dev, 1, NULL);
		break;
	case 1:
		if (mt_state->sgm == -1) {
			synaptics_report_slot(dev, 0, NULL);
			synaptics_report_slot(dev, 1, NULL);
		} else if (mt_state->sgm == 0) {
			synaptics_report_slot(dev, 0, sgm);
			synaptics_report_slot(dev, 1, NULL);
		} else {
			synaptics_report_slot(dev, 0, NULL);
			synaptics_report_slot(dev, 1, sgm);
		}
		break;
	default:
		/*
		 * If the finger slot contained in SGM is valid, and either
		 * hasn't changed, or is new, or the old SGM has now moved to
		 * AGM, then report SGM in MTB slot 0.
		 * Otherwise, empty MTB slot 0.
		 */
		if (mt_state->sgm != -1 &&
		    (mt_state->sgm == old->sgm ||
		     old->sgm == -1 || mt_state->agm == old->sgm))
			synaptics_report_slot(dev, 0, sgm);
		else
			synaptics_report_slot(dev, 0, NULL);

		/*
		 * If the finger slot contained in AGM is valid, and either
		 * hasn't changed, or is new, then report AGM in MTB slot 1.
		 * Otherwise, empty MTB slot 1.
		 *
		 * However, in the case where the AGM is new, make sure that
		 * that it is either the same as the old SGM, or there was no
		 * SGM.
		 *
		 * Otherwise, if the SGM was just 1, and the new AGM is 2, then
		 * the new AGM will keep the old SGM's tracking ID, which can
		 * cause apparent drumroll.  This happens if in the following
		 * valid finger sequence:
		 *
		 *  Action                 SGM  AGM (MTB slot:Contact)
		 *  1. Touch contact 0    (0:0)
		 *  2. Touch contact 1    (0:0, 1:1)
		 *  3. Lift  contact 0    (1:1)
		 *  4. Touch contacts 2,3 (0:2, 1:3)
		 *
		 * In step 4, contact 3, in AGM must not be given the same
		 * tracking ID as contact 1 had in step 3.  To avoid this,
		 * the first agm with contact 3 is dropped and slot 1 is
		 * invalidated (tracking ID = -1).
		 */
		if (mt_state->agm != -1 &&
		    (mt_state->agm == old->agm ||
		     (old->agm == -1 &&
		      (old->sgm == -1 || mt_state->agm == old->sgm))))
			synaptics_report_slot(dev, 1, agm);
		else
			synaptics_report_slot(dev, 1, NULL);
		break;
	}

	/* Don't use active slot count to generate BTN_TOOL events. */
	input_mt_report_pointer_emulation(dev, false);

	/* Send the number of fingers reported by touchpad itself. */
	input_mt_report_finger_count(dev, mt_state->count);

	synaptics_report_buttons(psmouse, sgm);

	input_sync(dev);
}

/* Handle case where mt_state->count = 0 */
static void synaptics_image_sensor_0f(struct synaptics_data *priv,
				      struct synaptics_mt_state *mt_state)
{
	synaptics_mt_state_set(mt_state, 0, -1, -1);
	priv->mt_state_lost = false;
}

/* Handle case where mt_state->count = 1 */
static void synaptics_image_sensor_1f(struct synaptics_data *priv,
				      struct synaptics_mt_state *mt_state)
{
	struct synaptics_hw_state *agm = &priv->agm;
	struct synaptics_mt_state *old = &priv->mt_state;

	/*
	 * If the last AGM was (0,0,0), and there is only one finger left,
	 * then we absolutely know that SGM contains slot 0, and all other
	 * fingers have been removed.
	 */
	if (priv->agm_pending && agm->z == 0) {
		synaptics_mt_state_set(mt_state, 1, 0, -1);
		priv->mt_state_lost = false;
		return;
	}

	switch (old->count) {
	case 0:
		synaptics_mt_state_set(mt_state, 1, 0, -1);
		break;
	case 1:
		/*
		 * If mt_state_lost, then the previous transition was 3->1,
		 * and SGM now contains either slot 0 or 1, but we don't know
		 * which.  So, we just assume that the SGM now contains slot 1.
		 *
		 * If pending AGM and either:
		 *   (a) the previous SGM slot contains slot 0, or
		 *   (b) there was no SGM slot
		 * then, the SGM now contains slot 1
		 *
		 * Case (a) happens with very rapid "drum roll" gestures, where
		 * slot 0 finger is lifted and a new slot 1 finger touches
		 * within one reporting interval.
		 *
		 * Case (b) happens if initially two or more fingers tap
		 * briefly, and all but one lift before the end of the first
		 * reporting interval.
		 *
		 * (In both these cases, slot 0 will becomes empty, so SGM
		 * contains slot 1 with the new finger)
		 *
		 * Else, if there was no previous SGM, it now contains slot 0.
		 *
		 * Otherwise, SGM still contains the same slot.
		 */
		if (priv->mt_state_lost ||
		    (priv->agm_pending && old->sgm <= 0))
			synaptics_mt_state_set(mt_state, 1, 1, -1);
		else if (old->sgm == -1)
			synaptics_mt_state_set(mt_state, 1, 0, -1);
		break;
	case 2:
		/*
		 * If mt_state_lost, we don't know which finger SGM contains.
		 *
		 * So, report 1 finger, but with both slots empty.
		 * We will use slot 1 on subsequent 1->1
		 */
		if (priv->mt_state_lost) {
			synaptics_mt_state_set(mt_state, 1, -1, -1);
			break;
		}
		/*
		 * Since the last AGM was NOT (0,0,0), it was the finger in
		 * slot 0 that has been removed.
		 * So, SGM now contains previous AGM's slot, and AGM is now
		 * empty.
		 */
		synaptics_mt_state_set(mt_state, 1, old->agm, -1);
		break;
	case 3:
		/*
		 * Since last AGM was not (0,0,0), we don't know which finger
		 * is left.
		 *
		 * So, report 1 finger, but with both slots empty.
		 * We will use slot 1 on subsequent 1->1
		 */
		synaptics_mt_state_set(mt_state, 1, -1, -1);
		priv->mt_state_lost = true;
		break;
	case 4:
	case 5:
		/* mt_state was updated by AGM-CONTACT packet */
		break;
	}
}

/* Handle case where mt_state->count = 2 */
static void synaptics_image_sensor_2f(struct synaptics_data *priv,
				      struct synaptics_mt_state *mt_state)
{
	struct synaptics_mt_state *old = &priv->mt_state;

	switch (old->count) {
	case 0:
		synaptics_mt_state_set(mt_state, 2, 0, 1);
		break;
	case 1:
		/*
		 * If previous SGM contained slot 1 or higher, SGM now contains
		 * slot 0 (the newly touching finger) and AGM contains SGM's
		 * previous slot.
		 *
		 * Otherwise, SGM still contains slot 0 and AGM now contains
		 * slot 1.
		 */
		if (old->sgm >= 1)
			synaptics_mt_state_set(mt_state, 2, 0, old->sgm);
		else
			synaptics_mt_state_set(mt_state, 2, 0, 1);
		break;
	case 2:
		/*
		 * If mt_state_lost, SGM now contains either finger 1 or 2, but
		 * we don't know which.
		 * So, we just assume that the SGM contains slot 0 and AGM 1.
		 */
		if (priv->mt_state_lost)
			synaptics_mt_state_set(mt_state, 2, 0, 1);
		/*
		 * Otherwise, use the same mt_state, since it either hasn't
		 * changed, or was updated by a recently received AGM-CONTACT
		 * packet.
		 */
		break;
	case 3:
		/*
		 * 3->2 transitions have two unsolvable problems:
		 *  1) no indication is given which finger was removed
		 *  2) no way to tell if agm packet was for finger 3
		 *     before 3->2, or finger 2 after 3->2.
		 *
		 * So, report 2 fingers, but empty all slots.
		 * We will guess slots [0,1] on subsequent 2->2.
		 */
		synaptics_mt_state_set(mt_state, 2, -1, -1);
		priv->mt_state_lost = true;
		break;
	case 4:
	case 5:
		/* mt_state was updated by AGM-CONTACT packet */
		break;
	}
}

/* Handle case where mt_state->count = 3 */
static void synaptics_image_sensor_3f(struct synaptics_data *priv,
				      struct synaptics_mt_state *mt_state)
{
	struct synaptics_mt_state *old = &priv->mt_state;

	switch (old->count) {
	case 0:
		synaptics_mt_state_set(mt_state, 3, 0, 2);
		break;
	case 1:
		/*
		 * If previous SGM contained slot 2 or higher, SGM now contains
		 * slot 0 (one of the newly touching fingers) and AGM contains
		 * SGM's previous slot.
		 *
		 * Otherwise, SGM now contains slot 0 and AGM contains slot 2.
		 */
		if (old->sgm >= 2)
			synaptics_mt_state_set(mt_state, 3, 0, old->sgm);
		else
			synaptics_mt_state_set(mt_state, 3, 0, 2);
		break;
	case 2:
		/*
		 * If the AGM previously contained slot 3 or higher, then the
		 * newly touching finger is in the lowest available slot.
		 *
		 * If SGM was previously 1 or higher, then the new SGM is
		 * now slot 0 (with a new finger), otherwise, the new finger
		 * is now in a hidden slot between 0 and AGM's slot.
		 *
		 * In all such cases, the SGM now contains slot 0, and the AGM
		 * continues to contain the same slot as before.
		 */
		if (old->agm >= 3) {
			synaptics_mt_state_set(mt_state, 3, 0, old->agm);
			break;
		}

		/*
		 * After some 3->1 and all 3->2 transitions, we lose track
		 * of which slot is reported by SGM and AGM.
		 *
		 * For 2->3 in this state, report 3 fingers, but empty all
		 * slots, and we will guess (0,2) on a subsequent 0->3.
		 *
		 * To userspace, the resulting transition will look like:
		 *    2:[0,1] -> 3:[-1,-1] -> 3:[0,2]
		 */
		if (priv->mt_state_lost) {
			synaptics_mt_state_set(mt_state, 3, -1, -1);
			break;
		}

		/*
		 * If the (SGM,AGM) really previously contained slots (0, 1),
		 * then we cannot know what slot was just reported by the AGM,
		 * because the 2->3 transition can occur either before or after
		 * the AGM packet. Thus, this most recent AGM could contain
		 * either the same old slot 1 or the new slot 2.
		 * Subsequent AGMs will be reporting slot 2.
		 *
		 * To userspace, the resulting transition will look like:
		 *    2:[0,1] -> 3:[0,-1] -> 3:[0,2]
		 */
		synaptics_mt_state_set(mt_state, 3, 0, -1);
		break;
	case 3:
		/*
		 * If, for whatever reason, the previous agm was invalid,
		 * Assume SGM now contains slot 0, AGM now contains slot 2.
		 */
		if (old->agm <= 2)
			synaptics_mt_state_set(mt_state, 3, 0, 2);
		/*
		 * mt_state either hasn't changed, or was updated by a recently
		 * received AGM-CONTACT packet.
		 */
		break;

	case 4:
	case 5:
		/* mt_state was updated by AGM-CONTACT packet */
		break;
	}
}

/* Handle case where mt_state->count = 4, or = 5 */
static void synaptics_image_sensor_45f(struct synaptics_data *priv,
				       struct synaptics_mt_state *mt_state)
{
	/* mt_state was updated correctly by AGM-CONTACT packet */
	priv->mt_state_lost = false;
}

static void synaptics_image_sensor_process(struct psmouse *psmouse,
					   struct synaptics_hw_state *sgm)
{
	struct synaptics_data *priv = psmouse->private;
	struct synaptics_hw_state *agm = &priv->agm;
	struct synaptics_mt_state mt_state;

	/* Initialize using current mt_state (as updated by last agm) */
	mt_state = agm->mt_state;

	/*
	 * Update mt_state using the new finger count and current mt_state.
	 */
	if (sgm->z == 0)
		synaptics_image_sensor_0f(priv, &mt_state);
	else if (sgm->w >= 4)
		synaptics_image_sensor_1f(priv, &mt_state);
	else if (sgm->w == 0)
		synaptics_image_sensor_2f(priv, &mt_state);
	else if (sgm->w == 1 && mt_state.count <= 3)
		synaptics_image_sensor_3f(priv, &mt_state);
	else
		synaptics_image_sensor_45f(priv, &mt_state);

	/* Send resulting input events to user space */
	synaptics_report_mt_data(psmouse, &mt_state, sgm);

	/* Store updated mt_state */
	priv->mt_state = agm->mt_state = mt_state;
	priv->agm_pending = false;
}

static int synaptics_distsq(const struct input_mt_slot *slot,
			    const struct synaptics_hw_state *hw)
{
	int slot_x = input_mt_get_value(slot, ABS_MT_POSITION_X);
	int slot_y = input_mt_get_value(slot, ABS_MT_POSITION_Y);
	int dx = hw->x - slot_x;
	int dy = synaptics_invert_y(hw->y) - slot_y;
	return dx * dx + dy * dy;
}

static bool synaptics_is_sgm_slot(const struct input_mt_slot *slot,
				  const struct synaptics_hw_state *sgm,
				  const struct synaptics_hw_state *agm)
{
	return (synaptics_distsq(slot, sgm) < synaptics_distsq(slot, agm));
}

static int synaptics_get_sgm_slot(const struct input_mt_slot *slots,
				  const struct synaptics_hw_state *sgm)
{
	int distsq_slot0 = synaptics_distsq(&slots[0], sgm);
	int distsq_slot1 = synaptics_distsq(&slots[1], sgm);
	return (distsq_slot0 < distsq_slot1 ? 0 : 1);
}

static void synaptics_profile_sensor_process(struct psmouse *psmouse,
					     struct synaptics_hw_state *sgm,
					     int num_fingers)
{
	struct input_dev *dev = psmouse->dev;
	struct synaptics_data *priv = psmouse->private;
	struct synaptics_hw_state *agm = &priv->agm;
	struct synaptics_mt_state mt_state;

	/* Initialize using current mt_state (as updated by last agm) */
	mt_state = agm->mt_state;

	if (num_fingers >= 2) {
		/* Get previous sgm slot if exists */
		int sgm_slot = (mt_state.count != 0) ? mt_state.sgm : 0;
		if (mt_state.count == 1) {
			const struct input_mt_slot *mt = &dev->mt[sgm_slot];
			if (!synaptics_is_sgm_slot(mt, sgm, agm))
				sgm_slot = 1 - sgm_slot;
		}
		synaptics_report_slot(dev, sgm_slot, sgm);
		synaptics_report_slot(dev, 1 - sgm_slot, agm);
		synaptics_mt_state_set(&mt_state, num_fingers,
				       sgm_slot, 1 - sgm_slot);
	} else if (num_fingers == 1) {
		int sgm_slot = (mt_state.count != 0) ? mt_state.sgm : 0;
		if (mt_state.count >= 2)
			sgm_slot = synaptics_get_sgm_slot(dev->mt, sgm);
		synaptics_report_slot(dev, sgm_slot, sgm);
		synaptics_report_slot(dev, 1 - sgm_slot, NULL);
		synaptics_mt_state_set(&mt_state, 1, sgm_slot, -1);
	} else {
		synaptics_report_slot(dev, 0, NULL);
		synaptics_report_slot(dev, 1, NULL);
		synaptics_mt_state_set(&mt_state, 0, -1, -1);
	}
	/* Store updated mt_state */
	priv->mt_state = agm->mt_state = mt_state;
	/* Send the number of fingers reported by touchpad itself. */
	input_mt_report_finger_count(dev, mt_state.count);
	synaptics_report_buttons(psmouse, sgm);
	input_sync(dev);
}

/*
 *  called for each full received packet from the touchpad
 */
static void synaptics_process_packet(struct psmouse *psmouse)
{
	struct input_dev *dev = psmouse->dev;
	struct synaptics_data *priv = psmouse->private;
	struct synaptics_hw_state hw;
	int num_fingers;
	int finger_width;

	if (synaptics_parse_hw_state(psmouse->packet, priv, &hw))
		return;

	if (SYN_CAP_IMAGE_SENSOR(priv->ext_cap_0c)) {
		synaptics_image_sensor_process(psmouse, &hw);
		return;
	}

	if (hw.scroll) {
		priv->scroll += hw.scroll;

		while (priv->scroll >= 4) {
			input_report_key(dev, BTN_BACK, !hw.down);
			input_sync(dev);
			input_report_key(dev, BTN_BACK, hw.down);
			input_sync(dev);
			priv->scroll -= 4;
		}
		while (priv->scroll <= -4) {
			input_report_key(dev, BTN_FORWARD, !hw.up);
			input_sync(dev);
			input_report_key(dev, BTN_FORWARD, hw.up);
			input_sync(dev);
			priv->scroll += 4;
		}
		return;
	}

	if (hw.z > 0 && hw.x > 1) {
		num_fingers = 1;
		finger_width = 5;
		if (SYN_CAP_EXTENDED(priv->capabilities)) {
			switch (hw.w) {
			case 0 ... 1:
				if (SYN_CAP_MULTIFINGER(priv->capabilities))
					num_fingers = hw.w + 2;
				break;
			case 2:
				if (SYN_MODEL_PEN(priv->model_id))
					;   /* Nothing, treat a pen as a single finger */
				break;
			case 4 ... 15:
				if (SYN_CAP_PALMDETECT(priv->capabilities))
					finger_width = hw.w;
				break;
			}
		}
	} else {
		num_fingers = 0;
		finger_width = 0;
	}

	if (cr48_profile_sensor) {
		synaptics_profile_sensor_process(psmouse, &hw, num_fingers);
		return;
	}


	if (SYN_CAP_ADV_GESTURE(priv->ext_cap_0c))
		synaptics_report_semi_mt_data(dev, &hw, &priv->agm,
					      num_fingers);

	/* Post events
	 * BTN_TOUCH has to be first as mousedev relies on it when doing
	 * absolute -> relative conversion
	 */
	if (hw.z > 30) input_report_key(dev, BTN_TOUCH, 1);
	if (hw.z < 25) input_report_key(dev, BTN_TOUCH, 0);

	if (num_fingers > 0) {
		input_report_abs(dev, ABS_X, hw.x);
		input_report_abs(dev, ABS_Y, synaptics_invert_y(hw.y));
	}
	input_report_abs(dev, ABS_PRESSURE, hw.z);

	if (SYN_CAP_PALMDETECT(priv->capabilities))
		input_report_abs(dev, ABS_TOOL_WIDTH, finger_width);

	input_report_key(dev, BTN_TOOL_FINGER, num_fingers == 1);
	if (SYN_CAP_MULTIFINGER(priv->capabilities)) {
		input_report_key(dev, BTN_TOOL_DOUBLETAP, num_fingers == 2);
		input_report_key(dev, BTN_TOOL_TRIPLETAP, num_fingers == 3);
	}

	synaptics_report_buttons(psmouse, &hw);

	input_sync(dev);
}

static int synaptics_validate_byte(struct psmouse *psmouse,
				   int idx, unsigned char pkt_type)
{
	static const unsigned char newabs_mask[]	= { 0xC8, 0x00, 0x00, 0xC8, 0x00 };
	static const unsigned char newabs_rel_mask[]	= { 0xC0, 0x00, 0x00, 0xC0, 0x00 };
	static const unsigned char newabs_rslt[]	= { 0x80, 0x00, 0x00, 0xC0, 0x00 };
	static const unsigned char oldabs_mask[]	= { 0xC0, 0x60, 0x00, 0xC0, 0x60 };
	static const unsigned char oldabs_rslt[]	= { 0xC0, 0x00, 0x00, 0x80, 0x00 };
	const char *packet = psmouse->packet;

	if (idx < 0 || idx > 4)
		return 0;

	switch (pkt_type) {

	case SYN_NEWABS:
	case SYN_NEWABS_RELAXED:
		return (packet[idx] & newabs_rel_mask[idx]) == newabs_rslt[idx];

	case SYN_NEWABS_STRICT:
		return (packet[idx] & newabs_mask[idx]) == newabs_rslt[idx];

	case SYN_OLDABS:
		return (packet[idx] & oldabs_mask[idx]) == oldabs_rslt[idx];

	default:
		psmouse_err(psmouse, "unknown packet type %d\n", pkt_type);
		return 0;
	}
}

static unsigned char synaptics_detect_pkt_type(struct psmouse *psmouse)
{
	int i;

	for (i = 0; i < 5; i++)
		if (!synaptics_validate_byte(psmouse, i, SYN_NEWABS_STRICT)) {
			psmouse_info(psmouse, "using relaxed packet validation\n");
			return SYN_NEWABS_RELAXED;
		}

	return SYN_NEWABS_STRICT;
}

static psmouse_ret_t synaptics_process_byte(struct psmouse *psmouse)
{
	struct synaptics_data *priv = psmouse->private;

	if (psmouse->pktcnt >= 6) { /* Full packet received */
		if (unlikely(priv->pkt_type == SYN_NEWABS))
			priv->pkt_type = synaptics_detect_pkt_type(psmouse);

		if (SYN_CAP_PASS_THROUGH(priv->capabilities) &&
		    synaptics_is_pt_packet(psmouse->packet)) {
			if (priv->pt_port)
				synaptics_pass_pt_packet(priv->pt_port, psmouse->packet);
		} else
			synaptics_process_packet(psmouse);

		return PSMOUSE_FULL_PACKET;
	}

	return synaptics_validate_byte(psmouse, psmouse->pktcnt - 1, priv->pkt_type) ?
		PSMOUSE_GOOD_DATA : PSMOUSE_BAD_DATA;
}

/*****************************************************************************
 *	Driver initialization/cleanup functions
 ****************************************************************************/
static void set_abs_position_params(struct input_dev *dev,
				    struct synaptics_data *priv, int x_code,
				    int y_code)
{
	int x_min = priv->x_min ?: XMIN_NOMINAL;
	int x_max = priv->x_max ?: XMAX_NOMINAL;
	int y_min = priv->y_min ?: YMIN_NOMINAL;
	int y_max = priv->y_max ?: YMAX_NOMINAL;
	int fuzz = (SYN_CAP_REDUCED_FILTERING(priv->ext_cap_0c) &&
			!SYN_CAP_IMAGE_SENSOR(priv->ext_cap_0c)) ?
			SYN_REDUCED_FILTER_FUZZ : 0;

	input_set_abs_params(dev, x_code, x_min, x_max, fuzz, 0);
	input_set_abs_params(dev, y_code, y_min, y_max, fuzz, 0);
	input_abs_set_res(dev, x_code, priv->x_res);
	input_abs_set_res(dev, y_code, priv->y_res);
}

static void set_input_params(struct input_dev *dev, struct synaptics_data *priv)
{
	int i;

	/* Things that apply to both modes */
	__set_bit(INPUT_PROP_POINTER, dev->propbit);
	__set_bit(EV_KEY, dev->evbit);
	__set_bit(BTN_LEFT, dev->keybit);
	__set_bit(BTN_RIGHT, dev->keybit);

	if (SYN_CAP_MIDDLE_BUTTON(priv->capabilities))
		__set_bit(BTN_MIDDLE, dev->keybit);

	if (!priv->absolute_mode) {
		/* Relative mode */
		__set_bit(EV_REL, dev->evbit);
		__set_bit(REL_X, dev->relbit);
		__set_bit(REL_Y, dev->relbit);
		return;
	}

	/* Absolute mode */
	__set_bit(EV_ABS, dev->evbit);
	set_abs_position_params(dev, priv, ABS_X, ABS_Y);
	input_set_abs_params(dev, ABS_PRESSURE, 0, 255, 0, 0);

	if (SYN_CAP_IMAGE_SENSOR(priv->ext_cap_0c)) {
		input_mt_init_slots(dev, 2);
		set_abs_position_params(dev, priv, ABS_MT_POSITION_X,
					ABS_MT_POSITION_Y);
		/* Image sensors can report per-contact pressure */
		input_set_abs_params(dev, ABS_MT_PRESSURE, 0, 255, 0, 0);

		/* Image sensors can signal 4 and 5 finger clicks */
		__set_bit(BTN_TOOL_QUADTAP, dev->keybit);
		__set_bit(BTN_TOOL_QUINTTAP, dev->keybit);
	} else if (SYN_CAP_ADV_GESTURE(priv->ext_cap_0c)) {
		/* Non-image sensors with AGM use semi-mt */
		__set_bit(INPUT_PROP_SEMI_MT, dev->propbit);
		input_mt_init_slots(dev, 2);
		set_abs_position_params(dev, priv, ABS_MT_POSITION_X,
					ABS_MT_POSITION_Y);
	}

	if (cr48_profile_sensor)
		input_set_abs_params(dev, ABS_MT_PRESSURE, 0, 255, 0, 0);

	if (SYN_CAP_PALMDETECT(priv->capabilities))
		input_set_abs_params(dev, ABS_TOOL_WIDTH, 0, 15, 0, 0);

	__set_bit(BTN_TOUCH, dev->keybit);
	__set_bit(BTN_TOOL_FINGER, dev->keybit);

	if (SYN_CAP_MULTIFINGER(priv->capabilities)) {
		__set_bit(BTN_TOOL_DOUBLETAP, dev->keybit);
		__set_bit(BTN_TOOL_TRIPLETAP, dev->keybit);
	}

	if (SYN_CAP_FOUR_BUTTON(priv->capabilities) ||
	    SYN_CAP_MIDDLE_BUTTON(priv->capabilities)) {
		__set_bit(BTN_FORWARD, dev->keybit);
		__set_bit(BTN_BACK, dev->keybit);
	}

	for (i = 0; i < SYN_CAP_MULTI_BUTTON_NO(priv->ext_cap); i++)
		__set_bit(BTN_0 + i, dev->keybit);

	__clear_bit(EV_REL, dev->evbit);
	__clear_bit(REL_X, dev->relbit);
	__clear_bit(REL_Y, dev->relbit);

	if (SYN_CAP_CLICKPAD(priv->ext_cap_0c)) {
		__set_bit(INPUT_PROP_BUTTONPAD, dev->propbit);
		/* Clickpads report only left button */
		__clear_bit(BTN_RIGHT, dev->keybit);
		__clear_bit(BTN_MIDDLE, dev->keybit);
	}
}

/*****************************************************************************
 *	PS/2 access routines
 ****************************************************************************/
/*
 * read 3 consecutive 8-bit registers using an e9 command.
 * buf must point to 3 byte buffer.
 */
static int synaptics_read_e9(struct psmouse *psmouse, u8* buf)
{
	return ps2_command(&psmouse->ps2dev, buf, PSMOUSE_CMD_GETINFO);
}

/* write byte to PS/2 */
static int synaptics_write(struct psmouse *psmouse, u8 data)
{
	return ps2_command(&psmouse->ps2dev, NULL, data);
}


/* write e7 to trackpad*/
static int synaptics_write_e7(struct psmouse *psmouse)
{
	return ps2_command(&psmouse->ps2dev, NULL, PSMOUSE_CMD_SETSCALE21);
}

/* write f3 to trackpad*/
static int synaptics_write_f3(struct psmouse *psmouse, u8 buf)
{
	return ps2_command(&psmouse->ps2dev, &buf, PSMOUSE_CMD_SETRATE);
}

/* enable data reporting */
static int synaptics_enable(struct psmouse *psmouse)
{
	return ps2_command(&psmouse->ps2dev, NULL, PSMOUSE_CMD_ENABLE);
}

/* disable data reporting */
static int synaptics_disable(struct psmouse *psmouse)
{
	return ps2_command(&psmouse->ps2dev, NULL, PSMOUSE_CMD_DISABLE);
}

/*****************************************************************************
 *	RMI (Register Mapped Interface)
 ****************************************************************************/
static int synaptics_rmi_write(struct psmouse *psmouse, u8 addr, size_t len,
			       const u8 *data)
{
	int rc;
	int i;

	rc = synaptics_write_e7(psmouse);
	if (rc)
		return rc;
	rc = synaptics_write_f3(psmouse, addr);
	if (rc)
		return rc;
	for (i = 0; i < len; i++) {
		rc = synaptics_write_f3(psmouse, data[i]);
		if (rc)
			return rc;
	}
	return rc;
}

static int synaptics_rmi_write_byte(struct psmouse *psmouse, u8 addr, u8 data)
{
	return synaptics_rmi_write(psmouse, addr, 1, &data);
}

static int synaptics_rmi_read(struct psmouse *psmouse, u8 addr, size_t len,
			      u8 *data)
{
	int rc;
	u8 regs[3];
	size_t i;

	rc = synaptics_write_e7(psmouse);
	if (rc)
		return rc;
	rc = synaptics_write_f3(psmouse, addr);
	if (rc)
		return rc;
	for (i = 0; i < len; i += 3) {
		rc = synaptics_read_e9(psmouse, regs);
		if (rc)
			return rc;
		memcpy(&data[i], regs, (len - i <= 3) ? (len - i) : 3);
	}

	return 0;
}

static int synaptics_rmi_read_byte(struct psmouse *psmouse, u8 addr, u8 *data)
{
	return synaptics_rmi_read(psmouse, addr, 1, data);
}

/* enter RMI mode, and optionally store previous mode */
static int synaptics_rmi_enter(struct psmouse *psmouse, u8 *mode)
{
	int rc;
	u8 reg[3];

	rc = synaptics_disable(psmouse);
	if (rc)
		return rc;

	/* save starting mode */
	rc = synaptics_send_cmd(psmouse, SYN_QUE_MODES, reg);
	if (rc)
		return rc;
	printk(KERN_DEBUG "%s: current mode = %02x\n", __func__, reg[0]);

	if (reg[0] != 0x7f) {
		/* enable RMI mode ? */
		rc = synaptics_mode_cmd(psmouse, 0x7f);
		if (rc)
			return rc;
	}

	if (mode)
		*mode = reg[0];

	/* select page 00 */
	return synaptics_rmi_write_byte(psmouse, 0xff, 0x00);
}

/* exit RMI mode, and restore mode */
static int synaptics_rmi_exit(struct psmouse *psmouse, u8 mode)
{
	int rc;

	if (mode != 0x7f) {
		rc = synaptics_mode_cmd(psmouse, mode);
		if (rc)
			return rc;
	}

	return synaptics_enable(psmouse);
}

static int synaptics_read_query(struct psmouse *psmouse,
				struct synaptics_fn *fn)
{
	size_t query_size;

	switch (fn->desc.function) {
	case 0x01:
		query_size = sizeof(struct synaptics_fn01_query);
		break;
	case 0x11:
		query_size = sizeof(struct synaptics_fn11_query);
		break;
	case 0x34:
		query_size = sizeof(struct synaptics_fn34_query);
		break;
	default:
		return 0;
	}

	fn->query = kzalloc(query_size, GFP_KERNEL);
	if (!fn->query)
		return -ENOMEM;

	return synaptics_rmi_read(psmouse, fn->desc.query, query_size,
				  (u8 *)fn->query);
}

static struct synaptics_fn *synaptics_find_fn(struct psmouse *psmouse, u8 f)
{
	struct synaptics_data *priv = psmouse->private;
	struct synaptics_fn *fn;

	list_for_each_entry(fn, &priv->fn_list, list)
		if (fn->desc.function == f)
			return fn;

	return NULL;
}

static void synaptics_free_fn_table(struct psmouse *psmouse)
{
	struct synaptics_data *priv = psmouse->private;
	struct synaptics_fn *fn, *next;

	list_for_each_entry_safe(fn, next, &priv->fn_list, list) {
		list_del(&fn->list);
		kfree(fn->query);
		kfree(fn);
	}
}

static int synaptics_read_fn_table(struct psmouse *psmouse)
{
	struct synaptics_data *priv = psmouse->private;
	struct synaptics_fn_desc desc;
	struct synaptics_fn *fn;
	int rc;
	u8 mode;
	u8 addr;

	synaptics_free_fn_table(psmouse);

	rc = synaptics_rmi_enter(psmouse, &mode);
	if (rc)
		return rc;

	/* Walk back through the function table, stopping at function 0x00. */
	for (addr = 0xe9; addr >= sizeof(desc); addr -= sizeof(desc)) {
		rc = synaptics_rmi_read(psmouse, addr, sizeof(desc),
					(u8 *)&desc);
		if (rc)
			return rc;
		if (desc.function == 0x00)
			break;

		fn = kzalloc(sizeof(*fn), GFP_KERNEL);
		if (!fn)
			return -ENOMEM;
		fn->desc = desc;
		list_add_tail(&fn->list, &priv->fn_list);

		rc = synaptics_read_query(psmouse, fn);
		if (rc)
			return rc;
	}

	return synaptics_rmi_exit(psmouse, mode);
}

/* write Bootloader Key to F34_Flash_Data0,1 */
static int synaptics_bl_unlock(struct psmouse *psmouse, struct synaptics_fn *f)
{
	struct synaptics_fn34_query *fn34_q = f->query;
	return synaptics_rmi_write(psmouse, SYN_F34_D2(f, 0), 2, fn34_q->id);
}

static int synaptics_bl_enter(struct psmouse *psmouse, struct synaptics_fn *fn)
{
	struct synaptics_data *priv = psmouse->private;
	int rc;
	u8 status;

	printk(KERN_DEBUG "%s\n", __func__);

	rc = synaptics_rmi_read(psmouse, SYN_F34_D3(fn), 1, &status);
	printk(KERN_DEBUG "%s: status = %02x\n", __func__, status);

	/* Check if already in bootloader */
	if (status & SYN_F34_PROG_ENABLED)
		return 0;

	printk(KERN_DEBUG "%s: sending bl enter\n", __func__);
	rc = synaptics_bl_unlock(psmouse, fn);
	if (rc)
		return rc;

	/*
	 * Send command to enter bootloader mode.  Device will immediately
	 * send "0xaa 0x00", which causes psmouse-base to first call our
	 * reconnect(), and then call set_rate().
	 * We set bl_entering here, which causes reconnect to do nothing, and
	 * set_rate() to up(&bl_sem).
	 */
	priv->bl_entering = true;
	rc = synaptics_rmi_write_byte(psmouse, SYN_F34_D3(fn),
				      SYN_F34_CMD_ENABLE_PROG);
	if (rc) {
		priv->bl_entering = false;
		return rc;
	}
	rc = down_interruptible(&priv->bl_sem);
	priv->bl_entering = false;
	if (rc)
		return rc;

	/* Device has rebooted into bl mode. Now restore RMI mode. */
	rc = synaptics_rmi_enter(psmouse, NULL);
	if (rc)
		return rc;

	rc = synaptics_rmi_read_byte(psmouse, SYN_F34_D3(fn), &status);
	printk(KERN_DEBUG "%s: status = %02x\n", __func__, status);
	return rc;
}

static int synaptics_bl_exit(struct psmouse *psmouse)
{
	struct synaptics_fn *fn = synaptics_find_fn(psmouse, 0x01);

	if (!fn || !fn->query)
		return -EINVAL;

	/*
	 * Note: This command always fails since device does not immediately
	 * ACK the reset request, so we ignore the result.
	 *
	 * After a 500 ms or so, the device will respond with 'aa 00',
	 * which will kick off a complete reconnect of the device.
	 */
	synaptics_rmi_write_byte(psmouse, SYN_F01_CMD0(fn), SYN_F01_CMD_RESET);

	return 0;
}

static int synaptics_bl_write_block(struct psmouse *psmouse,
				    struct synaptics_fn *fn, u8 cmd,
				    u16 block, const u8 *data)
{
	struct synaptics_fn34_query *fn34_q = fn->query;
	int rc;
	u8 reg[3 + SYN_FN34_BLOCK_SIZE(fn34_q)];
	u8 status;

	/* BlockNum in F34_Flash_Data0,1 */
	reg[0] = block & 0xff;
	reg[1] = block >> 8;
	/* Data in F34_Flash_Data2.* */
	memcpy(&reg[2], data, SYN_FN34_BLOCK_SIZE(fn34_q));
	/* FlashCommand in F34_Flash_Data3 */
	reg[2 + SYN_FN34_BLOCK_SIZE(fn34_q)] = cmd;

	rc = synaptics_rmi_write(psmouse, SYN_F34_D0(fn), sizeof(reg), reg);
	if (rc)
		return rc;

	rc = synaptics_rmi_read(psmouse, SYN_F34_D3(fn), 1, &status);
	printk(KERN_DEBUG "%s: status = %02x\n", __func__, status);
	return rc;
}

static int synaptics_bl_write_cfg_block(struct psmouse *psmouse,
				       struct synaptics_fn *fn, u16 block,
				       const u8 *data)
{
	printk(KERN_DEBUG "%s(%u)\n", __func__, block);
	return synaptics_bl_write_block(psmouse, fn, SYN_F34_CMD_WRITE_CONFIG,
					block, data);
}

static int synaptics_bl_write_fw_block(struct psmouse *psmouse,
				       struct synaptics_fn *fn, u16 block,
				       const u8 *data)
{
	printk(KERN_DEBUG "%s(%u)\n", __func__, block);
	return synaptics_bl_write_block(psmouse, fn, SYN_F34_CMD_WRITE_FW,
					block, data);
}

static int synaptics_bl_erase(struct psmouse *psmouse,
			      struct synaptics_fn *fn, u8 cmd)
{
	int rc;
	u8 status;

	/* BootloaderID as key in F34_Flash_Data0 */
	rc = synaptics_bl_unlock(psmouse, fn);
	if (rc)
		return rc;

	/* FlashCommand in F34_Flash_Data3 */
	rc = synaptics_rmi_write_byte(psmouse, SYN_F34_D3(fn), cmd);

	/* Erasing all can take awhile.  Give it 1.3 seconds. */
	if (cmd == SYN_F34_CMD_ERASE_ALL)
		msleep(1300);
	else if (rc)
		return rc;

	rc = synaptics_rmi_read_byte(psmouse, SYN_F34_D3(fn), &status);
	printk(KERN_DEBUG "%s: status = %02x\n", __func__, status);
	return rc;
}

static int synaptics_bl_erase_cfg(struct psmouse *psmouse,
				  struct synaptics_fn *fn)
{
	printk(KERN_DEBUG "%s\n", __func__);
	return synaptics_bl_erase(psmouse, fn, SYN_F34_CMD_ERASE_CONFIG);
}

static int synaptics_bl_erase_all(struct psmouse *psmouse,
				  struct synaptics_fn *fn)
{
	printk(KERN_DEBUG "%s\n", __func__);
	return synaptics_bl_erase(psmouse, fn, SYN_F34_CMD_ERASE_ALL);
}

static int synaptics_bl_read_cfg_block(struct psmouse *psmouse,
				       struct synaptics_fn *fn, u16 block,
				       u8 *data)
{
	struct synaptics_fn34_query *fn34_q = fn->query;
	int rc;
	u8 reg[] = { block & 0xff, block >> 8 };
	u8 status;

	printk(KERN_DEBUG "%s: read config block %u\n", __func__, block);

	/* BlockNum in F34_Flash_Data0,1 */
	rc = synaptics_rmi_write(psmouse, SYN_F34_D0(fn), 2, reg);
	if (rc)
		return rc;

	/* FlashCommand in F34_Flash_Data3 */
	rc = synaptics_rmi_write_byte(psmouse, SYN_F34_D3(fn),
				      SYN_F34_CMD_READ_CONFIG);
	if (rc)
		return rc;

	rc = synaptics_rmi_read_byte(psmouse, SYN_F34_D3(fn), &status);
	printk(KERN_DEBUG "%s: status = %02x\n", __func__, status);
	if (rc)
		return rc;

	return synaptics_rmi_read(psmouse, SYN_F34_D2(fn, 0),
				  SYN_FN34_BLOCK_SIZE(fn34_q), data);
}

static int synaptics_read_config(struct psmouse *psmouse,
				 struct synaptics_fn *fn, u8 *data, int start,
				 int count)
{
	struct synaptics_fn34_query *fn34_q = fn->query;
	int rc;
	int i;
	u8 mode;

	if (start + count > SYN_FN34_BLOCK_COUNT_CFG(fn34_q))
		return -EINVAL;

	rc = synaptics_rmi_enter(psmouse, &mode);
	if (rc)
		return rc;

	rc = synaptics_bl_enter(psmouse, fn);
	if (rc)
		return rc;

	for (i = 0; i < count; i++) {
		int b = start + i;
		u8 *p = &data[SYN_FN34_BLOCK_SIZE(fn34_q) * i];

		rc = synaptics_bl_read_cfg_block(psmouse, fn, b, p);
		if (rc)
			return rc;
	}

	return synaptics_bl_exit(psmouse);
}

/*****************************************************************************
 *	firmware update
 ****************************************************************************/
/*
 * See http://en.wikipedia.org/wiki/Fletcher's_checksum
 * Notes:
 *
 * This reduces to the range 1..65535 rather than 0..65534.
 * Modulo 65535, the values 65535 = 0xffff and 0 are equivalent, but it is
 * easier to detect overflow if the former convention is used.
 *
 * This also provides the guarantee that the resultant checksum will never be
 * zero, so that value is available for a special flag, such as "checksum not
 * yet computed".
 * 65536 ≡ 1 mod 65535, so the end-around carry expression:
 *  (x & 0xffff) + (x >> 16)
 * reduces x modulo 65535. Only doing it once is not guaranteed to be complete,
 * but it will be in the range 1..0x1fffe. A second repetition guarantees a
 * fully reduced sum in the range of 1..0xffff.
 *
 * This uses a 32-bit accumulator to perform a number of sums before doing any
 * modular reduction. The magic value 360 is the largest number of sums that
 * can be performed without numeric overflow. Any smaller value is also
 * permissible; 256 may be convenient in many cases.
 *
 * For 8 bit checksums (with 16 bit accumulators) the maximum number of sums
 * that can be performed before doing the modular reduction is 21.
 */
static u32 fletcher32(const u8 *data, size_t len)
{
	u32 sum1 = 0xffff;
	u32 sum2 = 0xffff;
	u16 value;

	while (len) {
		size_t tlen = len > 360 ? 360 : len;
		len -= tlen;
		do {
			/* data is little-endian */
			value = data[0] + (data[1] << 8);
			data += 2;
			sum1 += value;
			sum2 += sum1;
			tlen -= sizeof(u16);
		} while (tlen);
		sum1 = (sum1 & 0xffff) + (sum1 >> 16);
		sum2 = (sum2 & 0xffff) + (sum2 >> 16);
	}
	/* Second reduction step to reduce sums to 16 bits */
	sum1 = (sum1 & 0xffff) + (sum1 >> 16);
	sum2 = (sum2 & 0xffff) + (sum2 >> 16);
	return sum2 << 16 | sum1;
}


static int synaptics_check_config(struct psmouse *psmouse,
				  const struct firmware *fw,
				  u16 start, u16 size)
{
	struct device *dev = &psmouse->ps2dev.serio->dev;
	u32 csum, csum_computed;

	if (fw->size != start + size) {
		dev_err(dev, "Invalid firmware size = %zu, should be %u\n",
			fw->size, start + size);
		return -EINVAL;
	}

	/*
	 * Confirm Fletcher-32 checksum over config region.
	 * Checksum is little-endian encoded in last four bytes of config block
	 */
	csum = (fw->data[start + size - 4] |
		fw->data[start + size - 3] << 8 |
		fw->data[start + size - 2] << 16 |
		fw->data[start + size - 1] << 24);
	csum_computed = fletcher32(&fw->data[start], size - 4);
	dev_dbg(dev, "Checksum: Computed = %08x Actual = %08x\n",
		csum_computed, csum);
	if (csum != csum_computed) {
		dev_err(dev, "Checksum mismatch. Computed = %08x Actual = %08x\n",
			csum_computed, csum);
		return -EINVAL;
	}

	return 0;
}

static int synaptics_check_header(struct psmouse *psmouse,
				  const struct firmware *fw)
{
	/* Confirm checksum in first 4 bytes */
	/* Confirm target board @ 0x10 */
	/* Confirm PS2 @ 0xa0 */
	return 0;
}

static int synaptics_config_update(struct psmouse *psmouse)
{
	struct device *dev = &psmouse->ps2dev.serio->dev;
	int rc;
	const struct firmware *fw;
	struct synaptics_fn *fn;
	struct synaptics_fn34_query *q;
	int start, size;
	int i;

	rc = synaptics_read_fn_table(psmouse);
	if (rc)
		return rc;

	fn = synaptics_find_fn(psmouse, 0x34);
	if (!fn || !fn->query)
		return -EINVAL;

	q = fn->query;
	start = SYN_FN34_BLOCK_COUNT_FW(q) * SYN_FN34_BLOCK_SIZE(q) +
			SYN_FW_HDR_SIZE;
	size = SYN_FN34_BLOCK_COUNT_CFG(q) * SYN_FN34_BLOCK_SIZE(q);
	printk(KERN_DEBUG "%s: cfg: start = %u size = %u\n", __func__, start,
	       size);

	rc = request_firmware(&fw, SYNAPTICS_FW_NAME, dev);
	if (rc) {
		dev_err(dev, "Could not load firmware from %s, %d\n",
			SYNAPTICS_FW_NAME, rc);
		return rc;
	}

	rc = synaptics_check_config(psmouse, fw, start, size);
	if (rc)
		goto done;

	rc = synaptics_rmi_enter(psmouse, NULL);
	if (rc)
		goto done;

	rc = synaptics_bl_enter(psmouse, fn);
	if (rc)
		goto done;

	rc = synaptics_bl_erase_cfg(psmouse, fn);
	if (rc)
		goto exit_bl;

	for (i = 0; i < SYN_FN34_BLOCK_COUNT_CFG(q); i++) {
		const u8 *p = &fw->data[start + SYN_FN34_BLOCK_SIZE(q) * i];
		rc = synaptics_bl_write_cfg_block(psmouse, fn, i, p);
		if (rc)
			goto exit_bl;
	}

exit_bl:
	rc = synaptics_bl_exit(psmouse);
	if (rc)
		goto done;

done:
	release_firmware(fw);
	return rc;
}


static int synaptics_fw_update(struct psmouse *psmouse)
{
	struct device *dev = &psmouse->ps2dev.serio->dev;
	int rc;
	const struct firmware *fw;
	struct synaptics_fn *fn;
	struct synaptics_fn34_query *q;
	int fw_start, fw_size;
	int cfg_start, cfg_size;
	int i;

	rc = synaptics_read_fn_table(psmouse);
	if (rc)
		return rc;

	fn = synaptics_find_fn(psmouse, 0x34);
	if (!fn || !fn->query)
		return -EINVAL;

	rc = request_firmware(&fw, SYNAPTICS_FW_NAME, dev);
	if (rc) {
		dev_err(dev, "Could not load firmware from %s, %d\n",
			SYNAPTICS_FW_NAME, rc);
		return rc;
	}

	rc = synaptics_check_header(psmouse, fw);
	if (rc)
		goto done;

	q = fn->query;
	fw_start = SYN_FW_HDR_SIZE;
	fw_size = SYN_FN34_BLOCK_COUNT_FW(q) * SYN_FN34_BLOCK_SIZE(q);
	printk(KERN_DEBUG "%s: fw: start = %u size = %u\n", __func__,
	       fw_start, fw_size);
	cfg_start = fw_start + fw_size;
	cfg_size = SYN_FN34_BLOCK_COUNT_CFG(q) * SYN_FN34_BLOCK_SIZE(q);
	printk(KERN_DEBUG "%s: cfg: start = %u size = %u\n", __func__,
	       cfg_start, cfg_size);

	rc = synaptics_check_config(psmouse, fw, cfg_start, cfg_size);
	if (rc)
		goto done;

	rc = synaptics_rmi_enter(psmouse, NULL);
	if (rc)
		goto done;

	rc = synaptics_bl_enter(psmouse, fn);
	if (rc)
		goto done;

	rc = synaptics_bl_erase_all(psmouse, fn);
	if (rc)
		goto exit_bl;

	/* First write firmware */
	for (i = 0; i < SYN_FN34_BLOCK_COUNT_FW(q); i++) {
		const u8 *p = &fw->data[fw_start + SYN_FN34_BLOCK_SIZE(q) * i];
		rc = synaptics_bl_write_fw_block(psmouse, fn, i, p);
		if (rc)
			goto exit_bl;
	}

	/* Next write config */
	for (i = 0; i < SYN_FN34_BLOCK_COUNT_CFG(q); i++) {
		const u8 *p = &fw->data[cfg_start + SYN_FN34_BLOCK_SIZE(q) * i];
		rc = synaptics_bl_write_cfg_block(psmouse, fn, i, p);
		if (rc)
			goto exit_bl;
	}

exit_bl:
	rc = synaptics_bl_exit(psmouse);
	if (rc)
		goto done;

done:
	release_firmware(fw);
	return rc;
}


/*****************************************************************************
 *	snprintf helpers for sysf entries
 ****************************************************************************/
static int snprintf_query_fn01(char *buf, int len,
			       const struct synaptics_fn01_query *q)
{
	return snprintf(buf, len,
			"\tFunction $01 RMI device control:\n"
			"\t\tManufacturer ID 0x%02x\n"
			"\t\tHasSensorID     %d\n"
			"\t\tNonCompliant    %d\n"
			"\t\tCustomMap       %d\n"
			"\t\tDate Code       20%u/%u/%u\n"
			"\t\tTester          %u\n"
			"\t\tSerial Number   %u\n"
			"\t\tProduct ID      \"%.10s\"\n"
			"\t\tSensor ID       0x%02x\n",
			q->id,
			SYN_FN01_HAS_SENSOR_ID(q),
			SYN_FN01_NONCOMPLIANT(q),
			SYN_FN01_CUSTOM_MAP(q),
			SYN_FN01_DATECODE_YEAR(q),
			SYN_FN01_DATECODE_MONTH(q),
			SYN_FN01_DATECODE_DAY(q),
			SYN_FN01_TESTER_ID(q),
			SYN_FN01_SERIAL_NUM(q),
			q->product_id,
			SYN_FN01_HAS_SENSOR_ID(q) ? q->sensor_id : 0x00);
}

static int snprintf_query_fn11(char *buf, int total,
			       const struct synaptics_fn11_query *q)
{
	int i;
	int num_sensors;
	int len = 0;

	len += snprintf(&buf[len], total - len,
		       "\tFunction $11 2-D Sensors:\n"
		       "\t\tSensor Count    %u\n",
		       SYN_FN11_NUM_SENSORS(q));

	num_sensors = (SYN_FN11_NUM_SENSORS(q) > 1) ? 1 :
			SYN_FN11_NUM_SENSORS(q);

	for (i = 0; i < num_sensors; i++)
		len += snprintf(&buf[len], total - len,
				"\t\tSensor #%u\n"
				"\t\t\tSensor Info       0x%02x\n"
				"\t\t\tNum Fingers       %d\n"
				"\t\t\tHas [ %s%s%s%s]\n"
				"\t\t\tIs Configurable   %d\n"
				"\t\t\tNum X Electrodes  %u\n"
				"\t\t\tNum Y Electrodes  %u\n"
				"\t\t\tMax Electrodes    %u\n"
				"\t\t\tABS data source   0x%02x\n"
				"\t\t\tREL data source   0x%02x\n"
				"\t\t\tGesture info      0x%04x\n"
				"\t\t\tNum Touch Shapes  %u\n",
				i,
				q->sensor[i].info,
				SYN_FN11_NUM_FINGERS(q, i),
				SYN_FN11_HAS_REL(q, i) ? "REL " : "",
				SYN_FN11_HAS_ABS(q, i) ? "ABS " : "",
				SYN_FN11_HAS_GEST(q, i) ? "GEST " : "",
				SYN_FN11_HAS_ADJ(q, i) ? "SENSE ADJ " : "",
				SYN_FN11_CONFIGURABLE(q, i),
				q->sensor[i].x_electrodes,
				q->sensor[i].y_electrodes,
				q->sensor[i].max_electrodes,
				q->sensor[i].abs_info,
				q->sensor[i].rel_info,
				SYN_FN11_GESTURE_INFO(q, i),
				SYN_FN11_HAS_TOUCHSHAPES(q, i) ?
						SYN_FN11_NUM_TOUCHSHAPES(q, i)
						: 0);

	return len;
}

static int snprintf_query_fn34(char *buf, int len,
			       const struct synaptics_fn34_query *q)
{
	return snprintf(buf, len,
			"\tFunction $34 Flash memory management:\n"
			"\t\tBootloader ID       \"%.2s\"\n"
			"\t\tUnlocked            %u\n"
			"\t\tRegMap              %u\n"
			"\t\tBlock Size          %u\n"
			"\t\tFW Block Count      %u\n"
			"\t\tConfig Block Count  %u\n",
			q->id,
			SYN_FN34_UNLOCKED(q),
			SYN_FN34_REGMAP(q),
			SYN_FN34_BLOCK_SIZE(q),
			SYN_FN34_BLOCK_COUNT_FW(q),
			SYN_FN34_BLOCK_COUNT_CFG(q));
}

static int snprintf_fn_desc(char *buf, int len,
			       const struct synaptics_fn_desc *fn)
{
	return snprintf(buf, len,
			"\tfunction: %02x\n"
			"\tversion: %01x\tIRQ count: %d\n"
			"\tdata base:\t%02x\n"
			"\tcontrol base:\t%02x\n"
			"\tcommand base:\t%02x\n"
			"\tquery base:\t%02x\n",
			fn->function,
			SYN_FN_DESC_VERSION(fn->version_irq),
			SYN_FN_DESC_IRQ_COUNT(fn->version_irq),
			fn->data, fn->control, fn->command, fn->query);
}

static int snprintf_fn(char *buf, int total,
			  const struct synaptics_fn *fn)
{
	int len = 0;

	len += snprintf_fn_desc(&buf[len], total - len, &fn->desc);

	switch (fn->desc.function) {
	case 0x01:
		len += snprintf_query_fn01(&buf[len], total - len, fn->query);
		break;
	case 0x11:
		len += snprintf_query_fn11(&buf[len], total - len, fn->query);
		break;
	case 0x34:
		len += snprintf_query_fn34(&buf[len], total - len, fn->query);
		break;
	default:
		break;
	}

	return len;
}

static int snprintf_data(char *buf, int total, const u8* data, int count)
{
	int i;
	int len = 0;

	printk(KERN_DEBUG "%s: count = %u\n", __func__, count);

	/* hex print 16 bytes per line */
	for (i = 0; i < count; i++) {
		if (i % 16 == 0)
			len += snprintf(&buf[len], total - len, "%04x\t", i);
		len += snprintf(&buf[len], total - len, "%02x", data[i]);
		len += snprintf(&buf[len], total - len,
				(i % 16 == 15) ? "\n" : " ");
	}
	if (i % 16 != 15)
		len += snprintf(&buf[len], total - len, "\n");
	return len;
}

/*****************************************************************************
 *	sysfs interface
 ****************************************************************************/
/* Sysfs entry to read 3 consecutive 8-bit registers using an e9 command */
static ssize_t synaptics_attr_show_read_e9(struct psmouse *psmouse, void *data,
					   char *buf)
{
	int rc;
	u8 reg[3];

	rc = synaptics_read_e9(psmouse, reg);
	if (rc)
		return rc;

	printk(KERN_DEBUG "%s: [ %02x %02x %02x ]\n", __func__,
	       reg[0], reg[1], reg[2]);

	return sprintf(buf, "0x%02x 0x%02x 0x%02x\n", reg[0], reg[1], reg[2]);
}

/* Sysfs entry to write 1 raw byte  */
static ssize_t synaptics_attr_set_write_raw(struct psmouse *psmouse,
					    void *data, const char *buf,
					    size_t count)
{
	int rc;
	u8 value;

	rc = kstrtou8(buf, 16, &value);
	if (rc)
		return rc;

	printk(KERN_DEBUG "%s(%02x)\n", __func__, value);
	rc = synaptics_write(psmouse, value);
	if (rc)
		return rc;

	return count;
}

/* Sysfs entry to write 1 byte using a sliced command */
static ssize_t synaptics_attr_set_write_sliced(struct psmouse *psmouse,
					       void *data, const char *buf,
					       size_t count)
{
	int rc;
	u8 value;

	rc = kstrtou8(buf, 16, &value);
	if (rc)
		return rc;

	printk(KERN_DEBUG "%s(%02x)\n", __func__, value);
	rc = psmouse_sliced_command(psmouse, value);
	if (rc)
		return rc;

	return count;
}

/* Sysfs entry to write 1 byte using an 0xf3 command */
static ssize_t synaptics_attr_set_write_f3(struct psmouse *psmouse, void *data,
					   const char *buf, size_t count)
{
	int rc;
	u8 value;

	rc = kstrtou8(buf, 16, &value);
	if (rc)
		return rc;

	printk(KERN_DEBUG "%s(%02x)\n", __func__, value);
	rc = synaptics_write_f3(psmouse, value);
	if (rc)
		return rc;

	return count;
}

/* Sysfs entry to write 0xe7 */
static ssize_t synaptics_attr_set_write_e7(struct psmouse *psmouse, void *data,
					   const char *buf, size_t count)
{
	int rc;

	printk(KERN_DEBUG "%s\n", __func__);
	rc = synaptics_write_e7(psmouse);
	if (rc)
		return rc;

	return count;
}

/* Sysfs entry to enable/disable data reporting */
static ssize_t synaptics_attr_set_enable(struct psmouse *psmouse, void *data,
					 const char *buf, size_t count)
{
	int rc;
	u8 value;

	rc = kstrtou8(buf, 16, &value);
	if (rc)
		return rc;

	printk(KERN_DEBUG "%s(%02x)\n", __func__, value);
	rc = (value) ? synaptics_enable(psmouse) : synaptics_disable(psmouse);
	if (rc)
		return rc;

	return count;
}

/* Sysfs entry to read mode bytes */
static ssize_t synaptics_attr_show_mode(struct psmouse *psmouse, void *data,
					char *buf)
{
	int rc;
	u8 reg[3];

	rc = synaptics_send_cmd(psmouse, SYN_QUE_MODES, reg);
	if (rc)
		return rc;

	printk(KERN_DEBUG "%s: [ %02x %02x %02x ]\n", __func__,
	       reg[0], reg[1], reg[2]);

	return sprintf(buf, "0x%02x 0x%02x 0x%02x\n", reg[0], reg[1], reg[2]);
}

/* Sysfs entry to set mode byte */
static ssize_t synaptics_attr_set_mode(struct psmouse *psmouse, void *data,
				       const char *buf, size_t count)
{
	int rc;
	u8 mode;

	rc = kstrtou8(buf, 16, &mode);
	if (rc)
		return rc;

	printk(KERN_DEBUG "%s(%02x)\n", __func__, mode);
	rc = synaptics_mode_cmd(psmouse, mode);
	if (rc)
		return rc;

	return count;
}

/* Sysfs entry to read mode bytes */
static ssize_t synaptics_attr_show_function_table(struct psmouse *psmouse,
						  void *data, char *buf)
{
	struct synaptics_data *priv = psmouse->private;
	struct synaptics_fn *fn;
	int rc;
	int total = PAGE_SIZE;
	int len = 0;

	rc = synaptics_read_fn_table(psmouse);
	if (rc)
		return rc;

	len += snprintf(&buf[len], total - len, "Function Descriptor Table\n");

	list_for_each_entry(fn, &priv->fn_list, list)
		len += snprintf_fn(&buf[len], total - len, fn);

	return len;
}

/* Sysfs entry to read mode bytes */
static ssize_t synaptics_attr_show_config(struct psmouse *psmouse,
					  void *data, char *buf)
{
	struct synaptics_fn *fn;
	struct synaptics_fn34_query *fn34_q;
	int rc;
	int total = PAGE_SIZE;
	int len = 0;
	int size;
	u8 *config;

	rc = synaptics_read_fn_table(psmouse);
	if (rc)
		return rc;

	fn = synaptics_find_fn(psmouse, 0x34);
	if (!fn || !fn->query)
		return -EINVAL;

	fn34_q = fn->query;
	size = SYN_FN34_BLOCK_COUNT_CFG(fn34_q) * SYN_FN34_BLOCK_SIZE(fn34_q);
	printk(KERN_DEBUG "%s: cfg size = %u\n", __func__, size);

	config = kzalloc(size, GFP_KERNEL);
	if (!config)
		return -ENOMEM;

	rc = synaptics_read_config(psmouse, fn, config, 0,
				   SYN_FN34_BLOCK_COUNT_CFG(fn34_q));
	printk(KERN_DEBUG "%s: read_config = %d\n", __func__, rc);
	if (rc)
		goto err_free_config;

	len += snprintf(&buf[len], total - len, "Configuration Bytes:\n");
	len += snprintf_data(&buf[len], total - len, config, size);

err_free_config:
	kfree(config);
	return rc ? rc : len;
}

/* Sysfs entry to update firmware */
static ssize_t synaptics_attr_show_update_fw(struct psmouse *psmouse,
					     void *data, char *buf)
{
	struct device *dev = &psmouse->ps2dev.serio->dev;
	int rc;
	struct timespec start, end, elapsed;

	printk(KERN_DEBUG "%s\n", __func__);

	getrawmonotonic(&start);
	rc = synaptics_fw_update(psmouse);
	getrawmonotonic(&end);
	elapsed = timespec_sub(end, start);
	dev_dbg(dev, "elapsed: %ld.%09lu\n", elapsed.tv_sec, elapsed.tv_nsec);

	if (rc)
		dev_err(dev, "synaptics firmware update failed, %d\n", rc);
	else
		dev_dbg(dev, "synaptics firmware update succeeded\n");

	return rc ? rc : 0;
}

/* Sysfs entry to update config data */
static ssize_t synaptics_attr_show_update_config(struct psmouse *psmouse,
						 void *data, char *buf)
{
	struct device *dev = &psmouse->ps2dev.serio->dev;
	int rc;
	struct timespec start, end, elapsed;

	printk(KERN_DEBUG "%s\n", __func__);

	getrawmonotonic(&start);
	rc = synaptics_config_update(psmouse);
	getrawmonotonic(&end);
	elapsed = timespec_sub(end, start);
	dev_dbg(dev, "elapsed: %ld.%09lu\n", elapsed.tv_sec, elapsed.tv_nsec);

	if (rc)
		dev_err(dev, "synaptics config update failed, %d\n", rc);
	else
		dev_dbg(dev, "synaptics config update succeeded\n");

	return rc ? rc : 0;
}

/* Sysfs entry for board ID */
static ssize_t synaptics_show_board_id(struct psmouse *psmouse, void *data,
				       char *buf)
{
	struct synaptics_data *priv = psmouse->private;
	return scnprintf(buf, PAGE_SIZE, "%lu\n", priv->board_id);
}

static ssize_t synaptics_show_disable_gesture(struct psmouse *psmouse,
					      void *data, char *buf)
{
	struct synaptics_data *priv = psmouse->private;

	return sprintf(buf, "%c\n", priv->disable_gesture ? '1' : '0');
}

static ssize_t synaptics_set_disable_gesture(struct psmouse *psmouse,
					     void *data, const char *buf,
					     size_t len)
{
	struct synaptics_data *priv = psmouse->private;
	unsigned int value;
	int err;

	err = kstrtouint(buf, 10, &value);
	if (err)
		return err;

	if (value > 1)
		return -EINVAL;

	if (value == priv->disable_gesture)
		return len;

	priv->disable_gesture = value;
	if (value)
		priv->mode |= SYN_BIT_DISABLE_GESTURE;
	else
		priv->mode &= ~SYN_BIT_DISABLE_GESTURE;

	if (synaptics_mode_cmd(psmouse, priv->mode))
		return -EIO;

	return len;
}

/* Sysfs entry for firmware ID */
static ssize_t synaptics_show_firmware_id(struct psmouse *psmouse, void *data,
					  char *buf)
{
	struct synaptics_data *priv = psmouse->private;
	return scnprintf(buf, PAGE_SIZE, "%lu\n", priv->firmware_id);
}

/*
 * The PSMOUSE attributes disable the interface before executing the handler.
 * The SYNAPTICS attributes do not, which is useful for stringing multiple
 * sysfs commands together.
 */
PSMOUSE_DEFINE_RO_ATTR(board_id, S_IRUGO, NULL, synaptics_show_board_id);
SYNAPTICS_DEFINE_RO_ATTR(config, S_IRUGO, NULL, synaptics_attr_show_config);
PSMOUSE_DEFINE_ATTR(disable_gesture, S_IWUSR | S_IRUGO, NULL,
		    synaptics_show_disable_gesture,
		    synaptics_set_disable_gesture);
SYNAPTICS_DEFINE_WO_ATTR(enable, S_IWUGO, NULL, synaptics_attr_set_enable);
PSMOUSE_DEFINE_RO_ATTR(firmware_id, S_IRUGO, NULL, synaptics_show_firmware_id);
SYNAPTICS_DEFINE_RO_ATTR(function_table, S_IRUGO, NULL,
			 synaptics_attr_show_function_table);
SYNAPTICS_DEFINE_ATTR(mode, S_IRUGO | S_IWUGO, NULL, synaptics_attr_show_mode,
		      synaptics_attr_set_mode);
SYNAPTICS_DEFINE_RO_ATTR(read_e9, S_IRUGO, NULL, synaptics_attr_show_read_e9);

/*
 * These are 'show' attributes because the psmouse-base set attribute helper
 * grabs the psmouse_mutex.
 * This causes deadlock when waiting to reboot into bootloader mode, since
 * reconnect() and therefore set_mode() are never called, so bl_sem is never
 * up'ed.
 */
SYNAPTICS_DEFINE_RO_ATTR(update_config, S_IRUGO | S_IWUGO, NULL,
			 synaptics_attr_show_update_config);
SYNAPTICS_DEFINE_RO_ATTR(update_fw, S_IRUGO | S_IWUGO, NULL,
			 synaptics_attr_show_update_fw);

SYNAPTICS_DEFINE_WO_ATTR(write_e7, S_IWUGO, NULL, synaptics_attr_set_write_e7);
SYNAPTICS_DEFINE_WO_ATTR(write_f3, S_IWUGO, NULL, synaptics_attr_set_write_f3);
SYNAPTICS_DEFINE_WO_ATTR(write_raw, S_IWUGO, NULL,
			 synaptics_attr_set_write_raw);
SYNAPTICS_DEFINE_WO_ATTR(write_sliced, S_IWUGO, NULL,
			 synaptics_attr_set_write_sliced);

static struct attribute *synaptics_attrs[] = {
	&psmouse_attr_board_id.dattr.attr,
	&psmouse_attr_config.dattr.attr,
	&psmouse_attr_enable.dattr.attr,
	&psmouse_attr_firmware_id.dattr.attr,
	&psmouse_attr_function_table.dattr.attr,
	&psmouse_attr_mode.dattr.attr,
	&psmouse_attr_read_e9.dattr.attr,
	&psmouse_attr_update_config.dattr.attr,
	&psmouse_attr_update_fw.dattr.attr,
	&psmouse_attr_write_e7.dattr.attr,
	&psmouse_attr_write_f3.dattr.attr,
	&psmouse_attr_write_raw.dattr.attr,
	&psmouse_attr_write_sliced.dattr.attr,
	NULL
};

static struct attribute_group synaptics_attr_group = {
	.attrs = synaptics_attrs,
};

static void synaptics_disconnect(struct psmouse *psmouse)
{
	struct synaptics_data *priv = psmouse->private;

	if (!priv->absolute_mode && SYN_ID_DISGEST_SUPPORTED(priv->identity))
		device_remove_file(&psmouse->ps2dev.serio->dev,
				   &psmouse_attr_disable_gesture.dattr);

	sysfs_remove_group(&psmouse->ps2dev.serio->dev.kobj,
			   &synaptics_attr_group);

	synaptics_reset(psmouse);
	synaptics_free_fn_table(psmouse);
	kfree(psmouse->private);
	psmouse->private = NULL;
}

static int synaptics_reconnect(struct psmouse *psmouse)
{
	struct synaptics_data *priv = psmouse->private;
	struct synaptics_data old_priv = *priv;
	int retry = 0;
	int error;

	/* Ignore reconnect() when entering bootloader. */
	if (priv->bl_entering)
		return 0;

	do {
		psmouse_reset(psmouse);
		if (retry) {
			/*
			 * On some boxes, right after resuming, the touchpad
			 * needs some time to finish initializing (I assume
			 * it needs time to calibrate) and start responding
			 * to Synaptics-specific queries, so let's wait a
			 * bit.
			 */
			ssleep(1);
		}
		error = synaptics_detect(psmouse, 0);
	} while (error && ++retry < 3);

	if (error)
		return -1;

	if (retry > 1)
		psmouse_dbg(psmouse, "reconnected after %d tries\n", retry);

	if (synaptics_query_hardware(psmouse)) {
		psmouse_err(psmouse, "Unable to query device.\n");
		return -1;
	}

	if (synaptics_set_mode(psmouse)) {
		psmouse_err(psmouse, "Unable to initialize device.\n");
		return -1;
	}

	if (old_priv.identity != priv->identity ||
	    old_priv.model_id != priv->model_id ||
	    old_priv.capabilities != priv->capabilities ||
	    old_priv.ext_cap != priv->ext_cap) {
		psmouse_err(psmouse,
			    "hardware appears to be different: id(%ld-%ld), model(%ld-%ld), caps(%lx-%lx), ext(%lx-%lx).\n",
			    old_priv.identity, priv->identity,
			    old_priv.model_id, priv->model_id,
			    old_priv.capabilities, priv->capabilities,
			    old_priv.ext_cap, priv->ext_cap);
		return -1;
	}

	return 0;
}

static bool impaired_toshiba_kbc;

static const struct dmi_system_id __initconst toshiba_dmi_table[] = {
#if defined(CONFIG_DMI) && defined(CONFIG_X86)
	{
		/* Toshiba Satellite */
		.matches = {
			DMI_MATCH(DMI_SYS_VENDOR, "TOSHIBA"),
			DMI_MATCH(DMI_PRODUCT_NAME, "Satellite"),
		},
	},
	{
		/* Toshiba Dynabook */
		.matches = {
			DMI_MATCH(DMI_SYS_VENDOR, "TOSHIBA"),
			DMI_MATCH(DMI_PRODUCT_NAME, "dynabook"),
		},
	},
	{
		/* Toshiba Portege M300 */
		.matches = {
			DMI_MATCH(DMI_SYS_VENDOR, "TOSHIBA"),
			DMI_MATCH(DMI_PRODUCT_NAME, "PORTEGE M300"),
		},

	},
	{
		/* Toshiba Portege M300 */
		.matches = {
			DMI_MATCH(DMI_SYS_VENDOR, "TOSHIBA"),
			DMI_MATCH(DMI_PRODUCT_NAME, "Portable PC"),
			DMI_MATCH(DMI_PRODUCT_VERSION, "Version 1.0"),
		},

	},
#endif
	{ }
};

static bool broken_olpc_ec;

static const struct dmi_system_id __initconst olpc_dmi_table[] = {
#if defined(CONFIG_DMI) && defined(CONFIG_OLPC)
	{
		/* OLPC XO-1 or XO-1.5 */
		.matches = {
			DMI_MATCH(DMI_SYS_VENDOR, "OLPC"),
			DMI_MATCH(DMI_PRODUCT_NAME, "XO"),
		},
	},
#endif
	{ }
};

static const struct dmi_system_id __initconst cr48_dmi_table[] = {
#if defined(CONFIG_DMI) && defined(CONFIG_X86)
	{
		/* Cr-48 Chromebook (Codename Mario) */
		.matches = {
			DMI_MATCH(DMI_SYS_VENDOR, "IEC"),
			DMI_MATCH(DMI_PRODUCT_NAME, "Mario"),
		},
	},
#endif
	{ }
};

void __init synaptics_module_init(void)
{
	impaired_toshiba_kbc = dmi_check_system(toshiba_dmi_table);
	broken_olpc_ec = dmi_check_system(olpc_dmi_table);
	cr48_profile_sensor = dmi_check_system(cr48_dmi_table);
}

static int __synaptics_init(struct psmouse *psmouse, bool absolute_mode)
{
	struct synaptics_data *priv;
	int err = -1;

	/*
	 * The OLPC XO has issues with Synaptics' absolute mode; the constant
	 * packet spew overloads the EC such that key presses on the keyboard
	 * are missed.  Given that, don't even attempt to use Absolute mode.
	 * Relative mode seems to work just fine.
	 */
	if (absolute_mode && broken_olpc_ec) {
		psmouse_info(psmouse,
			     "OLPC XO detected, not enabling Synaptics protocol.\n");
		return -ENODEV;
	}

	psmouse->private = priv = kzalloc(sizeof(struct synaptics_data), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	INIT_LIST_HEAD(&priv->fn_list);
	sema_init(&priv->bl_sem, 0);

	psmouse_reset(psmouse);

	if (synaptics_query_hardware(psmouse)) {
		psmouse_err(psmouse, "Unable to query device.\n");
		goto init_fail;
	}

	priv->absolute_mode = absolute_mode;
	if (SYN_ID_DISGEST_SUPPORTED(priv->identity))
		priv->disable_gesture = true;

	if (synaptics_set_mode(psmouse)) {
		psmouse_err(psmouse, "Unable to initialize device.\n");
		goto init_fail;
	}

	priv->pkt_type = SYN_MODEL_NEWABS(priv->model_id) ? SYN_NEWABS : SYN_OLDABS;

	psmouse_info(psmouse,
		     "Touchpad model: %ld, fw: %ld.%ld, id: %#lx, caps: %#lx/%#lx/%#lx, board id: %lu, fw id: %lu\n",
		     SYN_ID_MODEL(priv->identity),
		     SYN_ID_MAJOR(priv->identity), SYN_ID_MINOR(priv->identity),
		     priv->model_id,
		     priv->capabilities, priv->ext_cap, priv->ext_cap_0c,
		     priv->board_id, priv->firmware_id);

	set_input_params(psmouse->dev, priv);

	/*
	 * Encode touchpad model so that it can be used to set
	 * input device->id.version and be visible to userspace.
	 * Because version is __u16 we have to drop something.
	 * Hardware info bits seem to be good candidates as they
	 * are documented to be for Synaptics corp. internal use.
	 */
	psmouse->model = ((priv->model_id & 0x00ff0000) >> 8) |
			  (priv->model_id & 0x000000ff);

	if (absolute_mode) {
		psmouse->protocol_handler = synaptics_process_byte;
		psmouse->pktsize = 6;
	} else {
		/* Relative mode follows standard PS/2 mouse protocol */
		psmouse->protocol_handler = psmouse_process_byte;
		psmouse->pktsize = 3;
	}

	psmouse->set_rate = synaptics_set_rate;
	psmouse->disconnect = synaptics_disconnect;
	psmouse->reconnect = synaptics_reconnect;
	psmouse->cleanup = synaptics_reset;
	/* Synaptics can usually stay in sync without extra help */
	psmouse->resync_time = 0;

	if (SYN_CAP_PASS_THROUGH(priv->capabilities))
		synaptics_pt_create(psmouse);

	/*
	 * Toshiba's KBC seems to have trouble handling data from
	 * Synaptics at full rate.  Switch to a lower rate (roughly
	 * the same rate as a standard PS/2 mouse).
	 */
	if (psmouse->rate >= 80 && impaired_toshiba_kbc) {
		psmouse_info(psmouse,
			     "Toshiba %s detected, limiting rate to 40pps.\n",
			     dmi_get_system_info(DMI_PRODUCT_NAME));
		psmouse->rate = 40;
	}

	if (!priv->absolute_mode && SYN_ID_DISGEST_SUPPORTED(priv->identity)) {
		err = device_create_file(&psmouse->ps2dev.serio->dev,
					 &psmouse_attr_disable_gesture.dattr);
		if (err) {
			psmouse_err(psmouse,
				    "Failed to create disable_gesture attribute (%d)",
				    err);
			goto init_fail;
		}
	}

	err = sysfs_create_group(&psmouse->ps2dev.serio->dev.kobj,
				 &synaptics_attr_group);
	if (err)
		psmouse_warn(psmouse,
			    "Failed to create sysfs attributes (%d)", err);

	return 0;

 init_fail:
	kfree(priv);
	return err;
}

int synaptics_init(struct psmouse *psmouse)
{
	return __synaptics_init(psmouse, true);
}

int synaptics_init_relative(struct psmouse *psmouse)
{
	return __synaptics_init(psmouse, false);
}

bool synaptics_supported(void)
{
	return true;
}

#else /* CONFIG_MOUSE_PS2_SYNAPTICS */

void __init synaptics_module_init(void)
{
}

int synaptics_init(struct psmouse *psmouse)
{
	return -ENOSYS;
}

bool synaptics_supported(void)
{
	return false;
}

#endif /* CONFIG_MOUSE_PS2_SYNAPTICS */
