/* SPDX-License-Identifier: GPL-2.0 */
/*
 * cros_ec_sensorhub- Chrome OS EC MEMS Sensor Hub driver.
 *
 * Copyright (C) 2019 Google, Inc
 *
 */

#ifndef __LINUX_PLATFORM_DATA_CROS_EC_SENSORHUB_H
#define __LINUX_PLATFORM_DATA_CROS_EC_SENSORHUB_H

#include <linux/iio/iio.h>
#include <linux/platform_data/cros_ec_commands.h>

/**
 * struct cros_ec_sensor_platform - ChromeOS EC sensor platform information.
 * @sensor_num: Id of the sensor, as reported by the EC.
 */
struct cros_ec_sensor_platform {
	u8 sensor_num;
};

/**
 * Callback function to send datum to specific sensors.
 */
typedef int (*cros_ec_sensorhub_push_data_cb_t)(
		struct iio_dev *indio_dev,
		int16_t *data,
		int64_t timestamp);

struct cros_ec_sensorhub_sensor_push_data {
	struct iio_dev *indio_dev;
	cros_ec_sensorhub_push_data_cb_t push_data_cb;
};

enum {
	LAST_TS,
	NEW_TS,
	ALL_TS
};

#define CROS_EC_SENSOR_MAX 16

struct __ec_todo_packed cros_ec_fifo_info {
	struct ec_response_motion_sense_fifo_info info;
	uint16_t lost[CROS_EC_SENSOR_MAX];
};

struct cros_ec_sensors_ring_sample {
	uint8_t sensor_id;
	uint8_t flag;
	int16_t  vector[3];
	s64      timestamp;
} __packed;

/* State used for cros_ec_ring_fix_overflow */
struct cros_ec_sensors_ec_overflow_state {
	s64 offset;
	s64 last;
};

/* Precision of fixed point for the m values from the filter */
#define M_PRECISION (1 << 23)

/* Length of the filter, how long to remember entries for */
#define TS_HISTORY_SIZE 64

/* Only activate the filter once we have at least this many elements. */
#define TS_HISTORY_THRESHOLD 8

/*
 * If we don't have any history entries for this long, empty the filter to
 * make sure there are no big discontinuities.
 */
#define TS_HISTORY_BORED_US 500000

struct cros_ec_sensors_ts_filter_state {
	s64 x_offset, y_offset;
	s64 x_history[TS_HISTORY_SIZE]; /* stored relative to x_offset */
	s64 y_history[TS_HISTORY_SIZE]; /* stored relative to y_offset */
	s64 m_history[TS_HISTORY_SIZE]; /* stored as *M_PRECISION */
	int history_len;

	s64 temp_buf[TS_HISTORY_SIZE];

	s64 median_m;
	s64 median_error;
};

#define FUTURE_TS_ANALYTICS_COUNT_MAX 100

/**
 * struct cros_ec_sensorhub - Sensor Hub device data.
 */
struct cros_ec_sensorhub {
	struct device *dev;
	struct cros_ec_dev *ec;

	/* Structure to send FIFO requests. */
	struct cros_ec_command *msg;
	struct ec_params_motion_sense *params;
	struct ec_response_motion_sense *resp;
	struct mutex cmd_lock;

	/* Notifier to kick the FIFO interrupt */
	struct notifier_block notifier;

	/* Preprocessed ring to send to kfifos */
	struct cros_ec_sensors_ring_sample *ring;

	s64    fifo_timestamp[ALL_TS];
	struct cros_ec_fifo_info fifo_info;
	int    fifo_size;

	/* Used for timestamp spreading calculations when a batch shows up */
	s64 penultimate_batch_timestamp[CROS_EC_SENSOR_MAX];
	int penultimate_batch_len[CROS_EC_SENSOR_MAX];
	s64 last_batch_timestamp[CROS_EC_SENSOR_MAX];
	int last_batch_len[CROS_EC_SENSOR_MAX];
	s64 newest_sensor_event[CROS_EC_SENSOR_MAX];

	struct cros_ec_sensors_ec_overflow_state overflow_a;
	struct cros_ec_sensors_ec_overflow_state overflow_b;

	struct cros_ec_sensors_ts_filter_state filter;

	/*
	 * The timestamps reported from the EC have low jitter.
	 * Timestamps also come before every sample.
	 * Set either by feature bits coming from the EC or userspace.
	 */
	bool tight_timestamps;

	/*
	 * Statistics used to compute shaved time. This occures when
	 * timestamp interpolation from EC time to AP time accidentally
	 * puts timestamps in the future. These timestamps are clamped
	 * to `now` and these count/total_ns maintain the statistics for
	 * how much time was removed in a given period..
	 */
	s32 future_timestamp_count;
	s64 future_timestamp_total_ns;

	/*
	 * Dynamic array to be able to spread datum to iio sensor objects.
	 */
	struct cros_ec_sensorhub_sensor_push_data push_data[CROS_EC_SENSOR_MAX];
};

/**
 * Function to register the callback to the sensor hub.
 * The callback cb will be used by cros_ec_sensorhub_ring to distribute events
 * from the EC.
 */
int cros_ec_sensorhub_register_push_data(
		struct cros_ec_sensorhub *sensor_hub,
		u8 sensor_num,
		struct iio_dev *indio_dev,
		cros_ec_sensorhub_push_data_cb_t cb);
void cros_ec_sensorhub_unregister_push_data(
		struct cros_ec_sensorhub *sensor_hub,
		u8 sensor_num);

#if IS_ENABLED(CONFIG_IIO_CROS_EC_SENSORS_RING)
#define CROS_EC_SENSOR_BROADCAST (CROS_EC_SENSOR_MAX - 1)
typedef int (*cros_ec_sensorhub_push_samples_cb_t)(
		struct iio_dev *indio_dev,
		struct cros_ec_sensors_ring_sample *sample);

int cros_ec_sensorhub_register_push_sample(
		struct cros_ec_sensorhub *sensor_hub,
		struct iio_dev *indio_dev,
		cros_ec_sensorhub_push_samples_cb_t cb);
void cros_ec_sensorhub_unregister_push_sample(
		struct cros_ec_sensorhub *sensor_hub);
#endif


/**
 * Add/Remove the fifo functionality if the EC supports it.
 */
int cros_ec_sensorhub_ring_add(struct cros_ec_sensorhub *sensor_hub);
int cros_ec_sensorhub_ring_remove(struct cros_ec_sensorhub *sensor_hub);
int cros_ec_sensorhub_ring_fifo_toggle(
		struct cros_ec_sensorhub *sensorhub,
		bool on);

#endif   /* __LINUX_PLATFORM_DATA_CROS_EC_SENSORHUB_H */
