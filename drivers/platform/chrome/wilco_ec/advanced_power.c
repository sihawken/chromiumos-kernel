// SPDX-License-Identifier: GPL-2.0
/*
 * Peak Shift and Advanced Battery Charging Power Policies
 *
 * Copyright 2019 Google LLC
 *
 * Peak Shift is a power saving policy that minimizes AC usage during the
 * peak usage times during the day. For each weekday a start and end time
 * to run in Peak Shift mode can be set. During these times the system will
 * run from the battery even if the AC is attached as long as the battery
 * stays above the threshold specified. After the end time specified the
 * system will run from AC if attached but will not charge the battery. The
 * system will again function normally using AC and recharging the battery
 * after the specified charge start time.
 *
 * Advanced Charging Mode allows the user to maximize the battery health.
 * In Advanced Charging Mode the system will use standard charging
 * algorithm and other techniques during non-work hours to maximize battery
 * health. During work hours, an express charge is used. This express
 * charge allows the battery to be charged faster; therefore, the battery
 * is at full charge sooner. For each day the time in which the system will
 * be most heavily used is specified by the start time and the duration.
 *
 * The current charging algorithm is exposed in the "charge_type" attribute,
 * for which there are the following options:
 * Standard: Fully charges battery at a standard rate
 * Adaptive: Battery settings adaptively optimized based on
 *	typical battery usage pattern
 * Fast: Battery charges over a shorter period
 * Trickle: Extends battery lifespan for users who use
 *	their Chromebooks connected to AC
 * Custom: A LOW and HIGH threshold percentage is specified.
 *	Charging begins when level drops below charge_control_start_threshold,
 *	and ceases when level is above charge_control_end_threshold.
 */
#include <linux/platform_device.h>
#include <linux/power_supply.h>
#include <linux/module.h>
#include <linux/platform_data/wilco-ec.h>

#include "properties.h"

#define DRV_NAME "wilco_adv_power"

/* ================ Backend for EC communication ================== */

/* Property IDs and related EC constants */
#define PID_ADV_CHARGING			0x04ED
#define PID_ADV_CHARGING_SUNDAY			0x04EE

#define PID_PEAK_SHIFT				0x0412
#define PID_PEAK_SHIFT_BATTERY_THRESHOLD	0x04EB
#define PID_PEAK_SHIFT_SUNDAY			0x04F5
#define PEAK_SHIFT_BATTERY_THRESHOLD_MIN	15
#define PEAK_SHIFT_BATTERY_THRESHOLD_MAX	100

#define PID_PRI_BAT_CHARGE_MODE			0x0710
#define PID_PRI_BAT_CHARGE_LOWER_LIMIT		0x0711
#define PID_PRI_BAT_CHARGE_UPPER_LIMIT		0x0712
enum charge_mode {
	CHARGE_MODE_STD = 1,	/* Used for Standard */
	CHARGE_MODE_EXP = 2,	/* Express Charge, used for Fast */
	CHARGE_MODE_AC = 3,		/* Mostly AC use, used for Trickle */
	CHARGE_MODE_AUTO = 4,	/* Used for Adaptive */
	CHARGE_MODE_CUSTOM = 5,	/* Used for Custom */
};
#define PRI_BAT_CHARGE_LOWER_LIMIT_MIN		50
#define PRI_BAT_CHARGE_LOWER_LIMIT_MAX		95
#define PRI_BAT_CHARGE_UPPER_LIMIT_MIN		55
#define PRI_BAT_CHARGE_UPPER_LIMIT_MAX		100


static inline u32 psp_to_AC_PID(enum power_supply_property psp)
{
	int day_of_week = psp - POWER_SUPPLY_PROP_ADV_CHARGING_SCHED_SUNDAY;

	return PID_ADV_CHARGING_SUNDAY + day_of_week;
}

static inline u32 psp_to_PS_PID(enum power_supply_property psp)
{
	int day_of_week = psp - POWER_SUPPLY_PROP_PEAK_SHIFT_SCHED_SUNDAY;

	return PID_PEAK_SHIFT_SUNDAY + day_of_week;
}

/*
 * Date and hour information is passed to/from the EC using packed bytes,
 * where each byte represents an hour and a minute that some event occurs.
 * The minute field always happens at quarter-hour intervals, so either
 * 0, 15, 30, or 45. This allows this info to be packed within 2 bits.
 * Along with the 5 bits of hour info [0-23], this gives us 7 used bits
 * within each packed byte.
 */

struct adv_charging_payload {
	u16 RESERVED;
	u8 duration_time;
	u8 start_time;
} __packed;

struct peak_shift_payload {
	u8 start_time;
	u8 end_time;
	u8 charge_start_time;
	u8 RESERVED;
} __packed;

/**
 * Peak Shift and Advanced Charging properties each pack the hour and
 * minute info into the bytes differently, hence this struct.
 */
struct time_bcd_format {
	u8 hour_position;
	u8 minute_position;
};

const struct time_bcd_format ADV_CHARGING_BCD_FORMAT = {
	.minute_position = 0, // bits[0:2]
	.hour_position = 2    // bits[2:7]
			      // bit[7] is unused
};

const struct time_bcd_format PEAK_SHIFT_BCD_FORMAT = {
			     // bit[0] is unused
	.hour_position = 1,  // bits[1:7]
	.minute_position = 6 // bits[6:8]
};

/* Pack hour and minute info into a byte. */
static u8 pack_field(struct time_bcd_format fmt, int hours, int quarter_hour)
{
	int result = 0;

	quarter_hour /= 15;
	result |= hours << fmt.hour_position;
	result |= quarter_hour << fmt.minute_position;
	return (u8) result;
}

/* Extract hour and minute info from a byte. */
static void unpack_field(struct time_bcd_format fmt, u8 field, int *hours,
			 int *quarter_hour)
{
	*hours =	(field >> fmt.hour_position)   & 0x1f; // 00011111
	*quarter_hour = (field >> fmt.minute_position) & 0x03; // 00000011
	*quarter_hour *= 15;
}

#define valid_hours(h)   (h >= 0 && h < 24)
#define valid_minutes(m) (m >= 0 && m < 60 && (m % 15 == 0))

static bool
is_adv_charging_sched_valid(const struct adv_charging_schedule *sched)
{
	return (valid_hours(sched->start_hours) &&
		valid_hours(sched->duration_hours) &&
		valid_minutes(sched->start_minutes) &&
		valid_minutes(sched->duration_minutes));
}

static bool
is_peak_shift_schedule_valid(const struct peak_shift_schedule *sched)
{
	return (valid_hours(sched->start_hours) &&
		valid_hours(sched->end_hours) &&
		valid_hours(sched->charge_start_hours) &&
		valid_minutes(sched->start_minutes) &&
		valid_minutes(sched->end_minutes) &&
		valid_minutes(sched->charge_start_minutes));
}

static int get_adv_charging(struct wilco_ec_device *ec,
			    enum power_supply_property psp,
			    struct adv_charging_schedule *sched)
{
	struct ec_property_get_msg msg;
	struct adv_charging_payload *payload;
	int ret;

	msg.property_id = psp_to_AC_PID(psp);
	ret = wilco_ec_get_property(ec, &msg);
	if (ret)
		return ret;

	payload = (struct adv_charging_payload *) msg.data;
	unpack_field(ADV_CHARGING_BCD_FORMAT, payload->start_time,
		     &(sched->start_hours),
		     &(sched->start_minutes));
	unpack_field(ADV_CHARGING_BCD_FORMAT, payload->duration_time,
		     &(sched->duration_hours),
		     &(sched->duration_minutes));

	return 0;
}

static int set_adv_charging(struct wilco_ec_device *ec,
			    enum power_supply_property psp,
			    const struct adv_charging_schedule *sched)
{
	struct adv_charging_payload *payload;
	struct ec_property_set_msg msg;

	if (!is_adv_charging_sched_valid(sched))
		return -EINVAL;

	payload = (struct adv_charging_payload *) msg.data;
	payload->start_time = pack_field(ADV_CHARGING_BCD_FORMAT,
					 sched->start_hours,
					 sched->start_minutes);
	payload->duration_time = pack_field(ADV_CHARGING_BCD_FORMAT,
					    sched->duration_hours,
					    sched->duration_minutes);
	msg.length = 4;
	msg.op = OP_SET;
	msg.property_id = psp_to_AC_PID(psp);

	return wilco_ec_set_property(ec, &msg);
}

static int get_peak_shift(struct wilco_ec_device *ec,
			  enum power_supply_property psp,
			  struct peak_shift_schedule *sched)
{
	struct ec_property_get_msg msg;
	struct peak_shift_payload *payload;
	int ret;

	msg.property_id = psp_to_PS_PID(psp);
	ret = wilco_ec_get_property(ec, &msg);
	if (ret)
		return ret;

	payload = (struct peak_shift_payload *) msg.data;
	unpack_field(PEAK_SHIFT_BCD_FORMAT, payload->start_time,
		     &(sched->start_hours),
		     &(sched->start_minutes));
	unpack_field(PEAK_SHIFT_BCD_FORMAT, payload->end_time,
		     &(sched->end_hours),
		     &(sched->end_minutes));
	unpack_field(PEAK_SHIFT_BCD_FORMAT, payload->charge_start_time,
		     &(sched->charge_start_hours),
		     &(sched->charge_start_minutes));

	return 0;
}

static int set_peak_shift(struct wilco_ec_device *ec,
			  enum power_supply_property psp,
			  const struct peak_shift_schedule *sched)
{
	struct peak_shift_payload *payload;
	struct ec_property_set_msg msg;

	if (!is_peak_shift_schedule_valid(sched))
		return -EINVAL;

	payload = (struct peak_shift_payload *) msg.data;
	payload->start_time = pack_field(PEAK_SHIFT_BCD_FORMAT,
					 sched->start_hours,
					 sched->start_minutes);
	payload->end_time = pack_field(PEAK_SHIFT_BCD_FORMAT,
				       sched->end_hours,
				       sched->end_minutes);
	payload->charge_start_time = pack_field(PEAK_SHIFT_BCD_FORMAT,
						sched->charge_start_hours,
						sched->charge_start_minutes);
	msg.length = 4;
	msg.op = OP_SET;
	msg.property_id = psp_to_PS_PID(psp);

	return wilco_ec_set_property(ec, &msg);
}

static int set_charge_type(struct wilco_ec_device *ec, int psp_val)
{
	enum charge_mode mode;

	switch (psp_val) {
	case (POWER_SUPPLY_CHARGE_TYPE_TRICKLE):
		mode = CHARGE_MODE_AC;
		break;
	case (POWER_SUPPLY_CHARGE_TYPE_FAST):
		mode = CHARGE_MODE_EXP;
		break;
	case (POWER_SUPPLY_CHARGE_TYPE_STANDARD):
		mode = CHARGE_MODE_STD;
		break;
	case (POWER_SUPPLY_CHARGE_TYPE_ADAPTIVE):
		mode = CHARGE_MODE_AUTO;
		break;
	case (POWER_SUPPLY_CHARGE_TYPE_CUSTOM):
		mode = CHARGE_MODE_CUSTOM;
		break;
	default:
		return -EINVAL;
	}
	return wilco_ec_set_byte_property(ec, PID_PRI_BAT_CHARGE_MODE, mode);
}

/* ======================= Power Supply Interface ======================== */

static enum power_supply_property wilco_adv_power_props[] = {
	POWER_SUPPLY_PROP_PEAK_SHIFT_ENABLE,
	POWER_SUPPLY_PROP_PEAK_SHIFT_BATT_THRESHOLD,
	POWER_SUPPLY_PROP_PEAK_SHIFT_SCHED_SUNDAY,
	POWER_SUPPLY_PROP_PEAK_SHIFT_SCHED_MONDAY,
	POWER_SUPPLY_PROP_PEAK_SHIFT_SCHED_TUESDAY,
	POWER_SUPPLY_PROP_PEAK_SHIFT_SCHED_WEDNESDAY,
	POWER_SUPPLY_PROP_PEAK_SHIFT_SCHED_THURSDAY,
	POWER_SUPPLY_PROP_PEAK_SHIFT_SCHED_FRIDAY,
	POWER_SUPPLY_PROP_PEAK_SHIFT_SCHED_SATURDAY,

	POWER_SUPPLY_PROP_ADV_CHARGING_ENABLE,
	POWER_SUPPLY_PROP_ADV_CHARGING_SCHED_SUNDAY,
	POWER_SUPPLY_PROP_ADV_CHARGING_SCHED_MONDAY,
	POWER_SUPPLY_PROP_ADV_CHARGING_SCHED_TUESDAY,
	POWER_SUPPLY_PROP_ADV_CHARGING_SCHED_WEDNESDAY,
	POWER_SUPPLY_PROP_ADV_CHARGING_SCHED_THURSDAY,
	POWER_SUPPLY_PROP_ADV_CHARGING_SCHED_FRIDAY,
	POWER_SUPPLY_PROP_ADV_CHARGING_SCHED_SATURDAY,

	POWER_SUPPLY_PROP_CHARGE_TYPE,
	POWER_SUPPLY_PROP_CHARGE_CONTROL_START_THRESHOLD,
	POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD,
};

struct wilco_adv_power_data {
	struct wilco_ec_device *ec;
	struct power_supply *psy;
};

static int wilco_adv_power_get_property(struct power_supply *psy,
					enum power_supply_property psp,
					union power_supply_propval *val)
{
	struct wilco_adv_power_data *data = power_supply_get_drvdata(psy);
	struct wilco_ec_device *ec = data->ec;

	switch (psp) {
	case POWER_SUPPLY_PROP_ADV_CHARGING_ENABLE:
		return wilco_ec_get_byte_property(ec, PID_ADV_CHARGING,
						  (u8 *)&val->intval);
	case POWER_SUPPLY_PROP_ADV_CHARGING_SCHED_SUNDAY ...
	     POWER_SUPPLY_PROP_ADV_CHARGING_SCHED_SATURDAY:
		return get_adv_charging(ec, psp, &val->abcval);
	case POWER_SUPPLY_PROP_PEAK_SHIFT_ENABLE:
		return wilco_ec_get_byte_property(ec, PID_PEAK_SHIFT,
						  (u8 *)&val->intval);
	case POWER_SUPPLY_PROP_PEAK_SHIFT_BATT_THRESHOLD:
		return wilco_ec_get_byte_property(ec,
			PID_PEAK_SHIFT_BATTERY_THRESHOLD, (u8 *)&val->intval);
	case POWER_SUPPLY_PROP_PEAK_SHIFT_SCHED_SUNDAY ...
	     POWER_SUPPLY_PROP_PEAK_SHIFT_SCHED_SATURDAY:
		return get_peak_shift(ec, psp, &val->psval);
	case POWER_SUPPLY_PROP_CHARGE_TYPE:
		return wilco_ec_get_byte_property(ec, PID_PRI_BAT_CHARGE_MODE,
						  (u8 *)&val->intval);
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_START_THRESHOLD:
		return wilco_ec_get_byte_property(ec,
			PID_PRI_BAT_CHARGE_LOWER_LIMIT, (u8 *)&val->intval);
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD:
		return wilco_ec_get_byte_property(ec,
			PID_PRI_BAT_CHARGE_UPPER_LIMIT, (u8 *)&val->intval);
	default:
		return -EINVAL;
	}
}

static int wilco_adv_power_set_property(struct power_supply *psy,
					enum power_supply_property psp,
					const union power_supply_propval *val)
{
	struct wilco_adv_power_data *data = power_supply_get_drvdata(psy);
	struct wilco_ec_device *ec = data->ec;

	switch (psp) {
	case POWER_SUPPLY_PROP_ADV_CHARGING_ENABLE:
		if (val->intval < 0 || val->intval > 1)
			return -EINVAL;
		return wilco_ec_set_byte_property(ec, PID_ADV_CHARGING,
						  val->intval);
	case POWER_SUPPLY_PROP_ADV_CHARGING_SCHED_SUNDAY ...
	     POWER_SUPPLY_PROP_ADV_CHARGING_SCHED_SATURDAY:
		return set_adv_charging(ec, psp, &val->abcval);
	case POWER_SUPPLY_PROP_PEAK_SHIFT_ENABLE:
		if (val->intval < 0 || val->intval > 1)
			return -EINVAL;
		return wilco_ec_set_byte_property(ec, PID_PEAK_SHIFT,
						  val->intval);
	case POWER_SUPPLY_PROP_PEAK_SHIFT_BATT_THRESHOLD:
		if (val->intval < PEAK_SHIFT_BATTERY_THRESHOLD_MIN ||
		    val->intval > PEAK_SHIFT_BATTERY_THRESHOLD_MAX)
			return -EINVAL;
		return wilco_ec_set_byte_property(ec,
				PID_PEAK_SHIFT_BATTERY_THRESHOLD, val->intval);
	case POWER_SUPPLY_PROP_PEAK_SHIFT_SCHED_SUNDAY ...
	     POWER_SUPPLY_PROP_PEAK_SHIFT_SCHED_SATURDAY:
		return set_peak_shift(ec, psp, &val->psval);
	case POWER_SUPPLY_PROP_CHARGE_TYPE:
		return set_charge_type(ec, val->intval);
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_START_THRESHOLD:
		if (val->intval < PRI_BAT_CHARGE_LOWER_LIMIT_MIN ||
		    val->intval > PRI_BAT_CHARGE_LOWER_LIMIT_MAX)
			return -EINVAL;
		return wilco_ec_set_byte_property(ec,
				PID_PRI_BAT_CHARGE_LOWER_LIMIT, val->intval);
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD:
		if (val->intval < PRI_BAT_CHARGE_UPPER_LIMIT_MIN ||
		    val->intval > PRI_BAT_CHARGE_UPPER_LIMIT_MAX)
			return -EINVAL;
		return wilco_ec_set_byte_property(ec,
				PID_PRI_BAT_CHARGE_UPPER_LIMIT, val->intval);
	default:
		return -EINVAL;
	}
}

static int wilco_adv_power_property_is_writeable(struct power_supply *psy,
						 enum power_supply_property psp)
{
	return 1;
}

static const struct power_supply_desc wilco_ps_desc = {
	.properties	= wilco_adv_power_props,
	.num_properties	= ARRAY_SIZE(wilco_adv_power_props),
	.get_property	= wilco_adv_power_get_property,
	.set_property	= wilco_adv_power_set_property,
	.property_is_writeable = wilco_adv_power_property_is_writeable,
	.name		= DRV_NAME,
	.type		= POWER_SUPPLY_TYPE_MAINS,
};

static int wilco_adv_power_probe(struct platform_device *pdev)
{
	struct wilco_ec_device *ec = dev_get_drvdata(pdev->dev.parent);
	struct power_supply_config psy_cfg = {};
	struct wilco_adv_power_data *data;

	data = devm_kzalloc(&pdev->dev, sizeof(*data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	data->ec = ec;
	psy_cfg.drv_data = data;
	platform_set_drvdata(pdev, data);

	data->psy = power_supply_register(&pdev->dev, &wilco_ps_desc, &psy_cfg);
	if (IS_ERR(data->psy))
		return PTR_ERR(data->psy);

	return 0;
}

static int wilco_adv_power_remove(struct platform_device *pdev)
{
	struct wilco_adv_power_data *data = platform_get_drvdata(pdev);

	power_supply_unregister(data->psy);
	return 0;
}

static struct platform_driver wilco_adv_power_driver = {
	.probe	= wilco_adv_power_probe,
	.remove	= wilco_adv_power_remove,
	.driver = {
		.name = DRV_NAME,
	}
};
module_platform_driver(wilco_adv_power_driver);

MODULE_ALIAS("platform:" DRV_NAME);
MODULE_AUTHOR("Nick Crews <ncrews@chromium.org>");
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("Wilco EC advanced power management driver");
