/*
 * Synaptics TouchPad PS/2 mouse driver
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 as published by
 * the Free Software Foundation.
 */

#ifndef _SYNAPTICS_H
#define _SYNAPTICS_H

#define SYNAPTICS_FW_NAME	"synaptics.bin"

/* synaptics queries */
#define SYN_QUE_IDENTIFY		0x00
#define SYN_QUE_MODES			0x01
#define SYN_QUE_CAPABILITIES		0x02
#define SYN_QUE_MODEL			0x03
#define SYN_QUE_SERIAL_NUMBER_PREFIX	0x06
#define SYN_QUE_SERIAL_NUMBER_SUFFIX	0x07
#define SYN_QUE_RESOLUTION		0x08
#define SYN_QUE_EXT_CAPAB		0x09
#define SYN_QUE_FIRMWARE_ID		0x0a
#define SYN_QUE_EXT_CAPAB_0C		0x0c
#define SYN_QUE_EXT_MAX_COORDS		0x0d
#define SYN_QUE_EXT_MIN_COORDS		0x0f

/* synatics modes */
#define SYN_BIT_ABSOLUTE_MODE		(1 << 7)
#define SYN_BIT_HIGH_RATE		(1 << 6)
#define SYN_BIT_SLEEP_MODE		(1 << 3)
#define SYN_BIT_DISABLE_GESTURE		(1 << 2)
#define SYN_BIT_FOUR_BYTE_CLIENT	(1 << 1)
#define SYN_BIT_W_MODE			(1 << 0)

/* synaptics model ID bits */
#define SYN_MODEL_ROT180(m)		((m) & (1 << 23))
#define SYN_MODEL_PORTRAIT(m)		((m) & (1 << 22))
#define SYN_MODEL_SENSOR(m)		(((m) >> 16) & 0x3f)
#define SYN_MODEL_HARDWARE(m)		(((m) >> 9) & 0x7f)
#define SYN_MODEL_NEWABS(m)		((m) & (1 << 7))
#define SYN_MODEL_PEN(m)		((m) & (1 << 6))
#define SYN_MODEL_SIMPLIC(m)		((m) & (1 << 5))
#define SYN_MODEL_GEOMETRY(m)		((m) & 0x0f)

/* synaptics capability bits */
#define SYN_CAP_EXTENDED(c)		((c) & (1 << 23))
#define SYN_CAP_MIDDLE_BUTTON(c)	((c) & (1 << 18))
#define SYN_CAP_PASS_THROUGH(c)		((c) & (1 << 7))
#define SYN_CAP_SLEEP(c)		((c) & (1 << 4))
#define SYN_CAP_FOUR_BUTTON(c)		((c) & (1 << 3))
#define SYN_CAP_MULTIFINGER(c)		((c) & (1 << 1))
#define SYN_CAP_PALMDETECT(c)		((c) & (1 << 0))
#define SYN_CAP_SUBMODEL_ID(c)		(((c) & 0x00ff00) >> 8)
#define SYN_EXT_CAP_REQUESTS(c)		(((c) & 0x700000) >> 20)
#define SYN_CAP_MULTI_BUTTON_NO(ec)	(((ec) & 0x00f000) >> 12)
#define SYN_CAP_PRODUCT_ID(ec)		(((ec) & 0xff0000) >> 16)

/*
 * The following describes response for the 0x0c query.
 *
 * byte	mask	name			meaning
 * ----	----	-------			------------
 * 1	0x01	adjustable threshold	capacitive button sensitivity
 *					can be adjusted
 * 1	0x02	report max		query 0x0d gives max coord reported
 * 1	0x04	clearpad		sensor is ClearPad product
 * 1	0x08	advanced gesture	not particularly meaningful
 * 1	0x10	clickpad bit 0		1-button ClickPad
 * 1	0x60	multifinger mode	identifies firmware finger counting
 *					(not reporting!) algorithm.
 *					Not particularly meaningful
 * 1	0x80	covered pad		W clipped to 14, 15 == pad mostly covered
 * 2	0x01	clickpad bit 1		2-button ClickPad
 * 2	0x02	deluxe LED controls	touchpad support LED commands
 *					ala multimedia control bar
 * 2	0x04	reduced filtering	firmware does less filtering on
 *					position data, driver should watch
 *					for noise.
 * 2	0x08	image sensor		image sensor tracks 5 fingers, but only
 *					reports 2.
 * 2	0x20	report min		query 0x0f gives min coord reported
 */
#define SYN_CAP_CLICKPAD(ex0c)		((ex0c) & 0x100000) /* 1-button ClickPad */
#define SYN_CAP_CLICKPAD2BTN(ex0c)	((ex0c) & 0x000100) /* 2-button ClickPad */
#define SYN_CAP_MAX_DIMENSIONS(ex0c)	((ex0c) & 0x020000)
#define SYN_CAP_MIN_DIMENSIONS(ex0c)	((ex0c) & 0x002000)
#define SYN_CAP_ADV_GESTURE(ex0c)	((ex0c) & 0x080000)
#define SYN_CAP_REDUCED_FILTERING(ex0c)	((ex0c) & 0x000400)
#define SYN_CAP_IMAGE_SENSOR(ex0c)	((ex0c) & 0x000800)

/* synaptics modes query bits */
#define SYN_MODE_ABSOLUTE(m)		((m) & (1 << 7))
#define SYN_MODE_RATE(m)		((m) & (1 << 6))
#define SYN_MODE_BAUD_SLEEP(m)		((m) & (1 << 3))
#define SYN_MODE_DISABLE_GESTURE(m)	((m) & (1 << 2))
#define SYN_MODE_PACKSIZE(m)		((m) & (1 << 1))
#define SYN_MODE_WMODE(m)		((m) & (1 << 0))

/* synaptics identify query bits */
#define SYN_ID_MODEL(i)			(((i) >> 4) & 0x0f)
#define SYN_ID_MAJOR(i)			((i) & 0x0f)
#define SYN_ID_MINOR(i)			(((i) >> 16) & 0xff)
#define SYN_ID_FULL(i)			((SYN_ID_MAJOR(i) << 8) | SYN_ID_MINOR(i))
#define SYN_ID_IS_SYNAPTICS(i)		((((i) >> 8) & 0xff) == 0x47)
#define SYN_ID_DISGEST_SUPPORTED(i)	(SYN_ID_MAJOR(i) >= 4)

/* synaptics special commands */
#define SYN_PS_SET_MODE2		0x14
#define SYN_PS_CLIENT_CMD		0x28

/* synaptics packet types */
#define SYN_NEWABS			0
#define SYN_NEWABS_STRICT		1
#define SYN_NEWABS_RELAXED		2
#define SYN_OLDABS			3

/* amount to fuzz position data when touchpad reports reduced filtering */
#define SYN_REDUCED_FILTER_FUZZ		8

#define SYN_FN_DESC_VERSION(virq)	(((virq) & 0x60) >> 5)
#define SYN_FN_DESC_IRQ_COUNT(virq)	(((virq) & 0x07) >> 0)

#define SYN_FN01_HAS_SENSOR_ID(q)	(((q)->props >> 3) & 0x01)
#define SYN_FN01_NONCOMPLIANT(q)	(((q)->props >> 1) & 0x01)
#define SYN_FN01_CUSTOM_MAP(q)		(((q)->props >> 0) & 0x01)
#define SYN_FN01_DATECODE_YEAR(q)	((q)->serial[0] & 0x1f)
#define SYN_FN01_DATECODE_MONTH(q)	((q)->serial[1] & 0x0f)
#define SYN_FN01_DATECODE_DAY(q)	((q)->serial[2] & 0x1f)
#define SYN_FN01_TESTER_ID(q)		((((q)->serial[3] & 0x7f) << 7) | \
					 ((q)->serial[4] & 0x7f))
#define SYN_FN01_SERIAL_NUM(q)		((((q)->serial[5] & 0x7f) << 7) | \
					 ((q)->serial[6] & 0x7f))

#define SYN_F01_CMD0(fn)		((fn)->desc.command + 0)

#define SYN_F01_CMD_RESET		0x01

#define SYN_FN11_NUM_SENSORS(q)		(((q)->num_sensors & 0x07) + 1)
#define SYN_FN11_NUM_FINGERS(q, n)	(((q)->sensor[n].info & 0x07) + 1)
#define SYN_FN11_HAS_REL(q, n)		(((q)->sensor[n].info >> 3) & 0x01)
#define SYN_FN11_HAS_ABS(q, n)		(((q)->sensor[n].info >> 4) & 0x01)
#define SYN_FN11_HAS_GEST(q, n)		(((q)->sensor[n].info >> 5) & 0x01)
#define SYN_FN11_HAS_ADJ(q, n)		(((q)->sensor[n].info >> 6) & 0x01)
#define SYN_FN11_CONFIGURABLE(q, n)	(((q)->sensor[n].info >> 7) & 0x01)
#define SYN_FN11_GESTURE_INFO(q, n)	(((q)->sensor[n].gesture_info[1] << 8)\
					 | ((q)->sensor[n].gesture_info[0]))
#define SYN_FN11_HAS_TOUCHSHAPES(q, n)	((SYN_FN11_GESTURE_INFO(q, n) >> 10) \
					 & 0x01)
#define SYN_FN11_NUM_TOUCHSHAPES(q, n)	(((q)->sensor[n].touch_shape & 0x1f) \
					 + 1)

#define SYN_FN34_UNLOCKED(q)		(((q)->props >> 1) & 0x01)
#define SYN_FN34_REGMAP(q)		(((q)->props >> 0) & 0x01)
#define SYN_FN34_BLOCK_SIZE(q)		(((q)->block_size[1] << 8) | \
					 (q)->block_size[0])
#define SYN_FN34_BLOCK_COUNT_FW(q)	(((q)->block_count_fw[1] << 8) | \
					 (q)->block_count_fw[0])
#define SYN_FN34_BLOCK_COUNT_CFG(q)	(((q)->block_count_cfg[1] << 8) | \
					 (q)->block_count_cfg[0])

/* $F34 Flash Programming command values */
#define SYN_F34_CMD_IDLE		0x00
#define SYN_F34_CMD_READ_FW		0x01	/* Maybe? */
#define SYN_F34_CMD_WRITE_FW		0x02
#define SYN_F34_CMD_ERASE_ALL		0x03
#define SYN_F34_CMD_WRITE_LOCKDOWN	0x04
#define SYN_F34_CMD_READ_CONFIG		0x05
#define SYN_F34_CMD_WRITE_CONFIG	0x06
#define SYN_F34_CMD_ERASE_CONFIG	0x07
#define SYN_F34_CMD_ENABLE_PROG		0x0F

#define SYN_F34_STATUS_MASK		0x70
#define SYN_F34_STATUS_SUCCESS		0x00
#define SYN_F34_STATUS_BUSY		0x10	/* undocumented? */
#define SYN_F34_STATUS_BAD_CMD		0x20
#define SYN_F34_STATUS_BAD_BLOCK	0x30
#define SYN_F34_STATUS_BLOCK_NOT_ERASED	0x40
#define SYN_F34_STATUS_BAD_KEY		0x50
#define SYN_F34_STATUS_FAIL		0x60
#define SYN_F34_STATUS_DEV_RESET	0x70
#define SYN_F34_PROG_ENABLED		0x80

#define SYN_F34_QUERY(fn)	(struct synaptics_fn34_query *)((fn)->query)

#define SYN_F34_D0(fn)			((fn)->desc.data + 0)
#define SYN_F34_D1(fn)			((fn)->desc.data + 1)
#define SYN_F34_D2(fn, i)		((fn)->desc.data + 2 + (i))
#define SYN_F34_D3(fn)		((fn)->desc.data + 2 + \
				 SYN_FN34_BLOCK_SIZE(SYN_F34_QUERY(fn)))


#define SYN_FW_HDR_SIZE			256

struct synaptics_fn_desc {
	u8 query;
	u8 command;
	u8 control;
	u8 data;
	u8 version_irq;
	u8 function;
};

struct synaptics_fn01_query {
	u8 id;
	u8 props;
	u8 product_info[2];
	u8 serial[7];
	u8 product_id[10];
	u8 rsvd;
	u8 sensor_id;
};

struct synaptics_fn11_sensor {
	u8 info;
	u8 x_electrodes;
	u8 y_electrodes;
	u8 max_electrodes;
	u8 abs_info;
	u8 rel_info;
	u8 gesture_info[2];
	u8 rsvd;
	u8 touch_shape;
};

/* Assuming only 1 sensor */
struct synaptics_fn11_query {
	u8 num_sensors;
	/* TODO kmalloc the correct number of these */
	struct synaptics_fn11_sensor sensor[1];
};

struct synaptics_fn34_query {
	u8 id[2];
	u8 props;
	u8 block_size[2];
	u8 block_count_fw[2];
	u8 block_count_cfg[2];
};

struct synaptics_fn {
	struct list_head list;
	struct synaptics_fn_desc desc;
	void *query;
};

/*
 * A structure to describe which internal touchpad finger slots are being
 * reported in raw packets.
 */
struct synaptics_mt_state {
	int count;			/* num fingers being tracked */
	int sgm;			/* which slot is reported by sgm pkt */
	int agm;			/* which slot is reported by agm pkt*/
};

/*
 * A structure to describe the state of the touchpad hardware (buttons and pad)
 */
struct synaptics_hw_state {
	int x;
	int y;
	int z;
	int w;
	unsigned int left:1;
	unsigned int right:1;
	unsigned int middle:1;
	unsigned int up:1;
	unsigned int down:1;
	unsigned char ext_buttons;
	signed char scroll;

	/* As reported in last AGM-CONTACT packets */
	struct synaptics_mt_state mt_state;
};

struct synaptics_data {
	/* Data read from the touchpad */
	unsigned long int model_id;		/* Model-ID */
	unsigned long int firmware_id;		/* Firmware-ID */
	unsigned long int board_id;		/* Board-ID */
	unsigned long int capabilities;		/* Capabilities */
	unsigned long int ext_cap;		/* Extended Capabilities */
	unsigned long int ext_cap_0c;		/* Ext Caps from 0x0c query */
	unsigned long int identity;		/* Identification */
	unsigned int x_res, y_res;		/* X/Y resolution in units/mm */
	unsigned int x_max, y_max;		/* Max coordinates (from FW) */
	unsigned int x_min, y_min;		/* Min coordinates (from FW) */

	unsigned char pkt_type;			/* packet type - old, new, etc */
	unsigned char mode;			/* current mode byte */
	int scroll;

	bool absolute_mode;			/* run in Absolute mode */
	bool disable_gesture;			/* disable gestures */

	struct serio *pt_port;			/* Pass-through serio port */

	struct synaptics_mt_state mt_state;	/* Current mt finger state */
	bool mt_state_lost;			/* mt_state may be incorrect */

	/*
	 * Last received Advanced Gesture Mode (AGM) packet. An AGM packet
	 * contains position data for a second contact, at half resolution.
	 */
	struct synaptics_hw_state agm;
	bool agm_pending;			/* new AGM packet received */

	/* RMI4 function descriptors */
	struct list_head fn_list;

	bool bl_entering;
	/* TODO: use a completion */
	struct semaphore bl_sem;
};


void synaptics_module_init(void);
int synaptics_detect(struct psmouse *psmouse, bool set_properties);
int synaptics_init(struct psmouse *psmouse);
int synaptics_init_relative(struct psmouse *psmouse);
void synaptics_reset(struct psmouse *psmouse);
bool synaptics_supported(void);

/*
 *  We explicitly do NOT want to protection, since we need to string commands
 * together
 */

#define SYNAPTICS_DEFINE_ATTR(_name, _mode, _data, _show, _set) \
	__PSMOUSE_DEFINE_ATTR(_name, _mode, _data, _show, _set, false)

#define SYNAPTICS_DEFINE_RO_ATTR(_name, _mode, _data, _show) \
	static ssize_t _show(struct psmouse *, void *, char *); \
	__PSMOUSE_DEFINE_ATTR_VAR(_name, _mode, _data, _show, NULL, false)

#define SYNAPTICS_DEFINE_WO_ATTR(_name, _mode, _data, _set) \
	static ssize_t _set(struct psmouse *, void *, const char *, size_t); \
	__PSMOUSE_DEFINE_ATTR_VAR(_name, _mode, _data, NULL, _set, false)

#endif /* _SYNAPTICS_H */
