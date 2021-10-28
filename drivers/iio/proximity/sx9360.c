// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright 2021 Google LLC.
 *
 * Driver for Semtech's SX9360 capacitive proximity/button solution.
 * Based on SX9360 driver and copy of datasheet at:
 * https://edit.wpgdadawant.com/uploads/news_file/program/2019/30184/tech_files/program_30184_suggest_other_file.pdf
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 as published by
 * the Free Software Foundation.
 */

#include <linux/acpi.h>
#include <linux/bitfield.h>
#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/irq.h>
#include <linux/gpio/consumer.h>
#include <linux/kernel.h>
#include <linux/log2.h>
#include <linux/module.h>
#include <linux/pm.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>

#include <linux/iio/buffer.h>
#include <linux/iio/events.h>
#include <linux/iio/iio.h>
#include <linux/iio/sysfs.h>
#include <linux/iio/trigger.h>
#include <linux/iio/triggered_buffer.h>
#include <linux/iio/trigger_consumer.h>

#define SX9360_DRIVER_NAME		"sx9360"

#define SX9360_IRQ_NAME			"sx9360_event"

/* Nominal Oscillator Frequency. */
#define SX9360_FOSC_MHZ			4
#define SX9360_FOSC_HZ			(SX9360_FOSC_MHZ * 1000000)

/* Register definitions. */
#define SX9360_REG_IRQ_SRC		0x00
#define SX9360_REG_STAT		0x01
#define SX9360_REG_STAT_COMPSTAT_MASK	GENMASK(2, 1)
#define SX9360_REG_IRQ_MSK		0x02
#define SX9360_CONVDONE_IRQ		BIT(0)
#define SX9360_FAR_IRQ			BIT(2)
#define SX9360_CLOSE_IRQ		BIT(3)
#define SX9360_REG_IRQ_CFG		0x03

#define SX9360_REG_GNRL_CTRL0		0x10
#define SX9360_REG_GNRL_CTRL0_PHEN_MASK GENMASK(1, 0)
#define SX9360_REG_GNRL_CTRL1		0x11
#define SX9360_REG_GNRL_CTRL1_SCANPERIOD_MASK GENMASK(2, 0)
#define SX9360_REG_GNRL_CTRL2		0x12
#define SX9360_REG_GNRL_CTRL2_PERIOD_102MS	0x32
#define SX9360_REG_GNRL_REG_2_PERIOD_MS(_r)	\
	(((_r) * 8192) / (SX9360_FOSC_HZ / 1000))
#define SX9360_REG_GNRL_FREQ_2_REG(_f)  (((_f) * 8192) / SX9360_FOSC_HZ)
#define SX9360_REG_GNRL_REG_2_FREQ(_r)  (SX9360_FOSC_HZ / ((_r) * 8192))

#define SX9360_REG_AFE_CTRL1		0x21
#define SX9360_REG_AFE_PARAM0_PHR	0x22
#define SX9360_REG_AFE_PARAM1_PHR	0x23
#define SX9360_REG_AFE_PARAM0_PHM	0x24
#define SX9360_REG_AFE_PARAM0_RSVD		0x04
#define SX9360_REG_AFE_PARAM0_RESOLUTION_MASK	GENMASK(2, 0)
#define SX9360_REG_AFE_PARAM0_RESOLUTION_128	0x02
#define SX9360_REG_AFE_PARAM1_PHM	0x25
#define SX9360_REG_AFE_PARAM1_AGAIN_PHM_6PF	0x40
#define SX9324_REG_AFE_PARAM1_FREQ_83_33HZ	0x06

#define SX9360_REG_PROX_CTRL0_PHR	0x40
#define SX9360_REG_PROX_CTRL0_PHM	0x41
#define SX9360_REG_PROX_CTRL0_GAIN_MASK	GENMASK(5, 3)
#define SX9360_REG_PROX_CTRL0_GAIN_1		0x80
#define SX9360_REG_PROX_CTRL0_RAWFILT_1P50	0x01
#define SX9360_REG_PROX_CTRL1		0x42
#define SX9360_REG_PROX_CTRL1_AVGNEG_THRESH_MASK	GENMASK(5, 3)
#define SX9360_REG_PROX_CTRL1_AVGNEG_THRESH_16K 0x20
#define SX9360_REG_PROX_CTRL2		0x43
#define SX9360_REG_PROX_CTRL2_AVGDEB_MASK	GENMASK(7, 6)
#define SX9360_REG_PROX_CTRL2_AVGDEB_2SAMPLES	0x40
#define SX9360_REG_PROX_CTRL2_AVGPOS_THRESH_16K	0x20
#define SX9360_REG_PROX_CTRL3		0x44
#define SX9360_REG_PROX_CTRL3_AVGNEG_FILT_MASK	GENMASK(5, 3)
#define SX9360_REG_PROX_CTRL3_AVGNEG_FILT_1P50	0x08
#define SX9360_REG_PROX_CTRL3_AVGPOS_FILT_MASK	GENMASK(2, 0)
#define SX9360_REG_PROX_CTRL3_AVGPOS_FILT_1P50	0x04
#define SX9360_REG_PROX_CTRL4		0x45
#define SX9360_REG_PROX_CTRL4_HYST_MASK			GENMASK(5, 4)
#define SX9360_REG_PROX_CTRL4_CLOSE_DEBOUNCE_MASK	GENMASK(3, 2)
#define SX9360_REG_PROX_CTRL4_FAR_DEBOUNCE_MASK		GENMASK(1, 0)
#define SX9360_REG_PROX_CTRL5		0x46
#define SX9360_REG_PROX_CTRL5_PROXTHRESH_32	0x08

#define SX9360_REG_REF_CORR0		0x60
#define SX9360_REG_REF_CORR1		0x61

#define SX9360_REG_USEFUL_PHR_MSB		0x90
#define SX9360_REG_USEFUL_PHR_LSB		0x91

#define SX9360_REG_OFFSET_PMR_MSB		0x92
#define SX9360_REG_OFFSET_PMR_LSB		0x93

#define SX9360_REG_USEFUL_PHM_MSB		0x94
#define SX9360_REG_USEFUL_PHM_LSB		0x95

#define SX9360_REG_AVG_PHM_MSB		0x96
#define SX9360_REG_AVG_PHM_LSB		0x97

#define SX9360_REG_DIFF_PHM_MSB		0x98
#define SX9360_REG_DIFF_PHM_LSB		0x99

#define SX9360_REG_OFFSET_PHM_MSB		0x9a
#define SX9360_REG_OFFSET_PHM_LSB		0x9b

#define SX9360_REG_USE_FILTER_MSB		0x9a
#define SX9360_REG_USE_FILTER_LSB		0x9b

#define SX9360_REG_RESET		0xcf
/* Write this to REG_RESET to do a soft reset. */
#define SX9360_SOFT_RESET		0xde

#define SX9360_REG_WHOAMI		0xfa
#define   SX9360_WHOAMI_VALUE				0x60
#define SX9360_REG_REVISION		0xfe



/* 2 channels, Phase Reference and Measurement. */
#define SX9360_NUM_CHANNELS		2

struct sx9360_reg_config {
	const char *register_name;
	u8 reg;
	u8 def;
};

struct sx9360_data {
	struct mutex mutex;
	struct i2c_client *client;
	struct iio_trigger *trig;
	struct regmap *regmap;
	struct regulator_bulk_data supplies[2];
	/*
	 * Last reading of the proximity status for each channel.
	 * We only send an event to user space when this changes.
	 */
	unsigned long chan_prox_stat;
	bool trigger_enabled;
	/* Ensure correct alignment of timestamp when present. */
	struct {
		__be16 channels[SX9360_NUM_CHANNELS];
		s64 ts __aligned(8);
	} buffer;
	/* Remember which phases are enabled during a suspend. */
	unsigned int suspend_reg_gnrl_ctrl0;
	struct completion completion;
	unsigned long chan_read;
	unsigned long chan_event;
};

static const struct iio_event_spec sx9360_events[] = {
	{
		.type = IIO_EV_TYPE_THRESH,
		.dir = IIO_EV_DIR_RISING,
		.mask_shared_by_all = BIT(IIO_EV_INFO_PERIOD),
	},
	{
		.type = IIO_EV_TYPE_THRESH,
		.dir = IIO_EV_DIR_FALLING,
		.mask_shared_by_all = BIT(IIO_EV_INFO_PERIOD),
	},
	{
		.type = IIO_EV_TYPE_THRESH,
		.dir = IIO_EV_DIR_EITHER,
		.mask_separate = BIT(IIO_EV_INFO_ENABLE) |
				 BIT(IIO_EV_INFO_HYSTERESIS) |
				 BIT(IIO_EV_INFO_VALUE),
	},
};

static const struct iio_chan_spec sx9360_channels[] = {
	{
		.type = IIO_PROXIMITY,
		.info_mask_separate = BIT(IIO_CHAN_INFO_RAW) |
				      BIT(IIO_CHAN_INFO_HARDWAREGAIN),
		.info_mask_shared_by_all = BIT(IIO_CHAN_INFO_SAMP_FREQ),
		.info_mask_separate_available =
			BIT(IIO_CHAN_INFO_HARDWAREGAIN),
		.extend_name = "reference",
		.address = SX9360_REG_USEFUL_PHR_MSB,
		.channel = 0,
		.scan_index = 0,
		.scan_type = {
			.sign = 's',
			.realbits = 12,
			.storagebits = 16,
			.endianness = IIO_BE,
		},
	},
	{
		.type = IIO_PROXIMITY,
		.info_mask_separate = BIT(IIO_CHAN_INFO_RAW) |
				      BIT(IIO_CHAN_INFO_HARDWAREGAIN),
		.info_mask_shared_by_all = BIT(IIO_CHAN_INFO_SAMP_FREQ),
		.info_mask_separate_available =
			BIT(IIO_CHAN_INFO_HARDWAREGAIN),
		.extend_name = "measure",
		.address = SX9360_REG_USEFUL_PHM_MSB,
		.event_spec = sx9360_events,
		.num_event_specs = ARRAY_SIZE(sx9360_events),
		.channel = 1,
		.scan_index = 1,
		.scan_type = {
			.sign = 's',
			.realbits = 12,
			.storagebits = 16,
			.endianness = IIO_BE,
		},
	},
	IIO_CHAN_SOFT_TIMESTAMP(2),
};

static ssize_t sx9360_show_samp_freq_avail(struct device *dev,
					   struct device_attribute *attr,
					   char *buf)
{
	/*
	 * The control register holds the period, ~2ms.
	 * Therefore the smallest frequency is 4MHz / (2047 * 8192),
	 * The fastest is 4MHz / 8192.
	 * The interval is not linear, but given there is 2047 possible value,
	 * Returns the fake increment of (Max-Min)/2047
	 */
#define SX9360_FREQ_MAX_HZ "448.28125" // 4MHz / 8192
#define SX9360_FREQ_MIN_HZ "0.23853" // 4MHz / (8192 * 2047)

	return scnprintf(buf, PAGE_SIZE, "%s %s %s\n",
			 SX9360_FREQ_MIN_HZ, SX9360_FREQ_MIN_HZ,
			 SX9360_FREQ_MAX_HZ);
}
static IIO_DEV_ATTR_SAMP_FREQ_AVAIL(sx9360_show_samp_freq_avail);

static const struct regmap_range sx9360_writable_reg_ranges[] = {
	/*
	 * To set COMPSTAT for compensation, even if datasheet says register is
	 * RO.
	 */
	regmap_reg_range(SX9360_REG_STAT, SX9360_REG_IRQ_CFG),
	regmap_reg_range(SX9360_REG_GNRL_CTRL0, SX9360_REG_GNRL_CTRL2),
	regmap_reg_range(SX9360_REG_AFE_CTRL1, SX9360_REG_AFE_PARAM1_PHM),
	regmap_reg_range(SX9360_REG_PROX_CTRL0_PHR, SX9360_REG_PROX_CTRL5),
	regmap_reg_range(SX9360_REG_REF_CORR0, SX9360_REG_REF_CORR1),
	regmap_reg_range(SX9360_REG_OFFSET_PMR_MSB, SX9360_REG_OFFSET_PMR_LSB),
	regmap_reg_range(SX9360_REG_RESET, SX9360_REG_RESET),
};

static const struct regmap_access_table sx9360_writeable_regs = {
	.yes_ranges = sx9360_writable_reg_ranges,
	.n_yes_ranges = ARRAY_SIZE(sx9360_writable_reg_ranges),
};

/*
 * All allocated registers are readable, so we just list unallocated
 * ones.
 */
static const struct regmap_range sx9360_non_readable_reg_ranges[] = {
	regmap_reg_range(SX9360_REG_IRQ_CFG + 1, SX9360_REG_GNRL_CTRL0 - 1),
	regmap_reg_range(SX9360_REG_GNRL_CTRL2 + 1, SX9360_REG_AFE_CTRL1 - 1),
	regmap_reg_range(SX9360_REG_AFE_PARAM1_PHM + 1,
			 SX9360_REG_PROX_CTRL0_PHR - 1),
	regmap_reg_range(SX9360_REG_PROX_CTRL5 + 1, SX9360_REG_REF_CORR0 - 1),
	regmap_reg_range(SX9360_REG_REF_CORR1 + 1,
			 SX9360_REG_USEFUL_PHR_MSB - 1),
	regmap_reg_range(SX9360_REG_USE_FILTER_LSB + 1, SX9360_REG_RESET - 1),
	regmap_reg_range(SX9360_REG_RESET + 1, SX9360_REG_WHOAMI - 1),
	regmap_reg_range(SX9360_REG_WHOAMI + 1, SX9360_REG_REVISION - 1),
};

static const struct regmap_access_table sx9360_readable_regs = {
	.no_ranges = sx9360_non_readable_reg_ranges,
	.n_no_ranges = ARRAY_SIZE(sx9360_non_readable_reg_ranges),
};

static const struct regmap_range sx9360_volatile_reg_ranges[] = {
	regmap_reg_range(SX9360_REG_IRQ_SRC, SX9360_REG_STAT),
	regmap_reg_range(SX9360_REG_USEFUL_PHR_MSB, SX9360_REG_USE_FILTER_LSB),
	regmap_reg_range(SX9360_REG_WHOAMI, SX9360_REG_WHOAMI),
	regmap_reg_range(SX9360_REG_REVISION, SX9360_REG_REVISION),
};

static const struct regmap_access_table sx9360_volatile_regs = {
	.yes_ranges = sx9360_volatile_reg_ranges,
	.n_yes_ranges = ARRAY_SIZE(sx9360_volatile_reg_ranges),
};

static const struct regmap_config sx9360_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,

	.max_register = SX9360_REG_REVISION,
	.cache_type = REGCACHE_RBTREE,

	.wr_table = &sx9360_writeable_regs,
	.rd_table = &sx9360_readable_regs,
	.volatile_table = &sx9360_volatile_regs,
};

static int sx9360_update_chan_en(struct sx9360_data *data,
				 unsigned long chan_read,
				 unsigned long chan_event)
{
	int ret;
	unsigned long channels = chan_read | chan_event;

	dev_err(&data->client->dev, "curent: read: %01lx - event: %01lx\n",
			data->chan_read, data->chan_event);
	dev_err(&data->client->dev, "asked: read: %01lx - event: %01lx\n",
			chan_read, chan_event);
	if ((data->chan_read | data->chan_event) != channels) {
		ret = regmap_update_bits(data->regmap, SX9360_REG_GNRL_CTRL0,
					 SX9360_REG_GNRL_CTRL0_PHEN_MASK,
					 channels);
		if (ret)
			return ret;
	}
	data->chan_read = chan_read;
	data->chan_event = chan_event;
	dev_err(&data->client->dev, "now: read: %01lx - event: %01lx\n",
			data->chan_read, data->chan_event);
	return 0;
}

static int sx9360_get_read_channel(struct sx9360_data *data, int channel)
{
	return sx9360_update_chan_en(data, data->chan_read | BIT(channel),
				     data->chan_event);
}

static int sx9360_put_read_channel(struct sx9360_data *data, int channel)
{
	return sx9360_update_chan_en(data, data->chan_read & ~BIT(channel),
				     data->chan_event);
}

static int sx9360_get_event_channel(struct sx9360_data *data, int channel)
{
	return sx9360_update_chan_en(data, data->chan_read,
				     data->chan_event | BIT(channel));
}

static int sx9360_put_event_channel(struct sx9360_data *data, int channel)
{
	return sx9360_update_chan_en(data, data->chan_read,
				     data->chan_event & ~BIT(channel));
}

static int sx9360_enable_irq(struct sx9360_data *data, unsigned int irq)
{
	if (!data->client->irq)
		return 0;
	return regmap_update_bits(data->regmap, SX9360_REG_IRQ_MSK, irq, irq);
}

static int sx9360_disable_irq(struct sx9360_data *data, unsigned int irq)
{
	if (!data->client->irq)
		return 0;
	return regmap_update_bits(data->regmap, SX9360_REG_IRQ_MSK, irq, 0);
}

static int sx9360_read_prox_data(struct sx9360_data *data,
				 const struct iio_chan_spec *chan,
				 __be16 *val)
{
	return regmap_bulk_read(data->regmap, chan->address, val, sizeof(*val));
}

/*
 * If we have no interrupt support, we have to wait for a scan period
 * after enabling a channel to get a result.
 */
static int sx9360_wait_for_sample(struct sx9360_data *data)
{
	int ret;
	__be16 buf;

	ret = regmap_bulk_read(data->regmap, SX9360_REG_GNRL_CTRL1,
			       &buf, sizeof(buf));
	if (ret < 0)
		return ret;
	msleep(SX9360_REG_GNRL_REG_2_PERIOD_MS(be16_to_cpu(buf)));

	return 0;
}

static int sx9360_read_proximity(struct sx9360_data *data,
				 const struct iio_chan_spec *chan,
				 int *val)
{
	int ret;
	__be16 rawval;

	mutex_lock(&data->mutex);

	ret = sx9360_get_read_channel(data, chan->channel);
	if (ret)
		goto out;

	ret = sx9360_enable_irq(data, SX9360_CONVDONE_IRQ);
	if (ret)
		goto out_put_channel;

	mutex_unlock(&data->mutex);

	if (data->client->irq) {
		ret = wait_for_completion_interruptible(&data->completion);
		reinit_completion(&data->completion);
	} else {
		ret = sx9360_wait_for_sample(data);
	}

	mutex_lock(&data->mutex);

	if (ret)
		goto out_disable_irq;

	ret = sx9360_read_prox_data(data, chan, &rawval);
	if (ret)
		goto out_disable_irq;

	*val = sign_extend32(be16_to_cpu(rawval), 11);

	ret = sx9360_disable_irq(data, SX9360_CONVDONE_IRQ);
	if (ret)
		goto out_put_channel;

	ret = sx9360_put_read_channel(data, chan->channel);
	if (ret)
		goto out;

	mutex_unlock(&data->mutex);

	return IIO_VAL_INT;

out_disable_irq:
	sx9360_disable_irq(data, SX9360_CONVDONE_IRQ);
out_put_channel:
	sx9360_put_read_channel(data, chan->channel);
out:
	mutex_unlock(&data->mutex);

	return ret;
}
static int sx9360_read_gain(struct sx9360_data *data,
			    const struct iio_chan_spec *chan, int *val)
{
	unsigned int reg, regval;
	int ret;

	reg = SX9360_REG_PROX_CTRL0_PHR + chan->channel;
	ret = regmap_read(data->regmap, reg, &regval);
	if (ret)
		return ret;

	*val = 1 << FIELD_GET(SX9360_REG_PROX_CTRL0_GAIN_MASK, regval);

	return IIO_VAL_INT;
}

static int sx9360_read_samp_freq(struct sx9360_data *data,
				 int *val, int *val2)
{
	int ret;
	__be16 buf;

	ret = regmap_bulk_read(data->regmap, SX9360_REG_GNRL_CTRL1,
			       &buf, sizeof(buf));
	if (ret < 0)
		return ret;
	*val = SX9360_FOSC_HZ;
	*val2 = be16_to_cpu(buf) * 8192;

	return IIO_VAL_FRACTIONAL;
}

static int sx9360_read_raw(struct iio_dev *indio_dev,
			   const struct iio_chan_spec *chan,
			   int *val, int *val2, long mask)
{
	struct sx9360_data *data = iio_priv(indio_dev);
	int ret;

	switch (mask) {
	case IIO_CHAN_INFO_RAW:
		ret = iio_device_claim_direct_mode(indio_dev);
		if (ret)
			return ret;

		ret = sx9360_read_proximity(data, chan, val);
		iio_device_release_direct_mode(indio_dev);
		return ret;
	case IIO_CHAN_INFO_HARDWAREGAIN:
		ret = iio_device_claim_direct_mode(indio_dev);
		if (ret)
			return ret;

		ret = sx9360_read_gain(data, chan, val);
		iio_device_release_direct_mode(indio_dev);
		return ret;
	case IIO_CHAN_INFO_SAMP_FREQ:
		return sx9360_read_samp_freq(data, val, val2);
	default:
		return -EINVAL;
	}
}

static const int sx9360_gain_vals[] = { 1, 2, 4, 8 };

static int sx9360_read_avail(struct iio_dev *indio_dev,
			     struct iio_chan_spec const *chan,
			     const int **vals, int *type, int *length,
			     long mask)
{
	if (chan->type != IIO_PROXIMITY)
		return -EINVAL;

	switch (mask) {
	case IIO_CHAN_INFO_HARDWAREGAIN:
		*type = IIO_VAL_INT;
		*length = ARRAY_SIZE(sx9360_gain_vals);
		*vals = sx9360_gain_vals;
		return IIO_AVAIL_LIST;
	}

	return -EINVAL;
}

static int sx9360_set_samp_freq(struct sx9360_data *data,
				int val, int val2)
{
	int ret, reg;
	__be16 buf;

	reg = val * 8192 / SX9360_FOSC_HZ + val2 * 8192 / (SX9360_FOSC_MHZ);
	buf = cpu_to_be16(val);
	mutex_lock(&data->mutex);

	ret = regmap_bulk_write(
			data->regmap, SX9360_REG_GNRL_CTRL1, &buf, sizeof(buf));

	mutex_unlock(&data->mutex);

	return ret;
}

static irqreturn_t sx9360_irq_handler(int irq, void *private)
{
	struct iio_dev *indio_dev = private;
	struct sx9360_data *data = iio_priv(indio_dev);

	if (data->trigger_enabled)
		iio_trigger_poll(data->trig);

	/*
	 * Even if no event is enabled, we need to wake the thread to
	 * clear the interrupt state by reading SX9360_REG_IRQ_SRC.  It
	 * is not possible to do that here because regmap_read takes a
	 * mutex.
	 */
	return IRQ_WAKE_THREAD;
}

static void sx9360_push_events(struct iio_dev *indio_dev)
{
	int ret;
	unsigned int val, chan;
	struct sx9360_data *data = iio_priv(indio_dev);
	s64 timestamp = iio_get_time_ns(indio_dev);
	unsigned long prox_changed;

	ret = regmap_read(data->regmap, SX9360_REG_STAT, &val);
	if (ret < 0) {
		dev_err(&data->client->dev, "i2c transfer error in irq\n");
		return;
	}

	/*
	 * Only iterate over channels with changes on proximity status that have
	 * events enabled.
	 */
	prox_changed = (data->chan_prox_stat ^ val) & data->chan_event;

	for_each_set_bit(chan, &prox_changed, SX9360_NUM_CHANNELS) {
		int dir;
		u64 ev;

		dir = (val & BIT(chan)) ? IIO_EV_DIR_FALLING :
					  IIO_EV_DIR_RISING;
		ev = IIO_UNMOD_EVENT_CODE(IIO_PROXIMITY, chan,
					  IIO_EV_TYPE_THRESH, dir);

		iio_push_event(indio_dev, ev, timestamp);
	}
	data->chan_prox_stat = val;
}

static irqreturn_t sx9360_irq_thread_handler(int irq, void *private)
{
	struct iio_dev *indio_dev = private;
	struct sx9360_data *data = iio_priv(indio_dev);
	int ret;
	unsigned int val;

	mutex_lock(&data->mutex);

	ret = regmap_read(data->regmap, SX9360_REG_IRQ_SRC, &val);
	if (ret < 0) {
		dev_err(&data->client->dev, "i2c transfer error in irq\n");
		goto out;
	}

	if (val & (SX9360_CLOSE_IRQ | SX9360_FAR_IRQ))
		sx9360_push_events(indio_dev);

	if (val & SX9360_CONVDONE_IRQ)
		complete(&data->completion);

out:
	mutex_unlock(&data->mutex);

	return IRQ_HANDLED;
}

static int sx9360_read_event_config(struct iio_dev *indio_dev,
				    const struct iio_chan_spec *chan,
				    enum iio_event_type type,
				    enum iio_event_direction dir)
{
	struct sx9360_data *data = iio_priv(indio_dev);

	return !!(data->chan_event & BIT(chan->channel));
}

static int sx9360_write_event_config(struct iio_dev *indio_dev,
				     const struct iio_chan_spec *chan,
				     enum iio_event_type type,
				     enum iio_event_direction dir, int state)
{
	struct sx9360_data *data = iio_priv(indio_dev);
	unsigned int eventirq = SX9360_FAR_IRQ | SX9360_CLOSE_IRQ;
	int ret;

	/* If the state hasn't changed, there's nothing to do. */
	if (!!(data->chan_event & BIT(chan->channel)) == state)
		return 0;

	mutex_lock(&data->mutex);
	if (state) {
		ret = sx9360_get_event_channel(data, chan->channel);
		if (ret)
			goto out_unlock;
		if (!(data->chan_event & ~BIT(chan->channel))) {
			ret = sx9360_enable_irq(data, eventirq);
			if (ret)
				sx9360_put_event_channel(data, chan->channel);
		}
	} else {
		ret = sx9360_put_event_channel(data, chan->channel);
		if (ret)
			goto out_unlock;
		if (!data->chan_event) {
			ret = sx9360_disable_irq(data, eventirq);
			if (ret)
				sx9360_get_event_channel(data, chan->channel);
		}
	}

out_unlock:
	mutex_unlock(&data->mutex);
	return ret;
}

static int sx9360_read_thresh(struct sx9360_data *data, int *val)
{
	unsigned int regval;
	int ret;

	ret = regmap_read(data->regmap, SX9360_REG_PROX_CTRL5, &regval);
	if (ret)
		return ret;

	if (regval <= 1)
		*val = regval;
	else
		*val = (regval * regval) / 2;

	return IIO_VAL_INT;
}

static int sx9360_read_hysteresis(struct sx9360_data *data, int *val)
{
	unsigned int regval, pthresh;
	int ret;

	ret = sx9360_read_thresh(data, &pthresh);
	if (ret < 0)
		return ret;

	ret = regmap_read(data->regmap, SX9360_REG_PROX_CTRL4, &regval);
	if (ret)
		return ret;

	regval = FIELD_GET(SX9360_REG_PROX_CTRL4_HYST_MASK, regval);
	if (!regval)
		*val = 0;
	else
		*val = pthresh >> (5 - regval);

	return IIO_VAL_INT;
}

static int sx9360_read_far_debounce(struct sx9360_data *data, int *val)
{
	unsigned int regval;
	int ret;

	ret = regmap_read(data->regmap, SX9360_REG_PROX_CTRL4, &regval);
	if (ret)
		return ret;

	regval = FIELD_GET(SX9360_REG_PROX_CTRL4_FAR_DEBOUNCE_MASK, regval);
	if (regval)
		*val = 1 << regval;
	else
		*val = 0;

	return IIO_VAL_INT;
}

static int sx9360_read_close_debounce(struct sx9360_data *data, int *val)
{
	unsigned int regval;
	int ret;

	ret = regmap_read(data->regmap, SX9360_REG_PROX_CTRL4, &regval);
	if (ret)
		return ret;

	regval = FIELD_GET(SX9360_REG_PROX_CTRL4_CLOSE_DEBOUNCE_MASK, regval);
	if (regval)
		*val = 1 << regval;
	else
		*val = 0;

	return IIO_VAL_INT;
}

static int sx9360_read_event_val(struct iio_dev *indio_dev,
				 const struct iio_chan_spec *chan,
				 enum iio_event_type type,
				 enum iio_event_direction dir,
				 enum iio_event_info info, int *val, int *val2)
{
	struct sx9360_data *data = iio_priv(indio_dev);

	if (chan->type != IIO_PROXIMITY)
		return -EINVAL;

	switch (info) {
	case IIO_EV_INFO_VALUE:
		return sx9360_read_thresh(data, val);
	case IIO_EV_INFO_PERIOD:
		switch (dir) {
		case IIO_EV_DIR_RISING:
			return sx9360_read_far_debounce(data, val);
		case IIO_EV_DIR_FALLING:
			return sx9360_read_close_debounce(data, val);
		default:
			return -EINVAL;
		}
	case IIO_EV_INFO_HYSTERESIS:
		return sx9360_read_hysteresis(data, val);
	default:
		return -EINVAL;
	}
}

static int sx9360_write_thresh(struct sx9360_data *data, int val)
{
	int ret;

	if (val >= 1)
		val = int_sqrt(2 * val);

	if (val > 0xff)
		return -EINVAL;

	mutex_lock(&data->mutex);
	ret = regmap_write(data->regmap, SX9360_REG_PROX_CTRL5, val);
	mutex_unlock(&data->mutex);

	return ret;
}

static int sx9360_write_hysteresis(struct sx9360_data *data, int _val)
{
	unsigned int hyst, val = _val;
	int ret, pthresh;

	ret = sx9360_read_thresh(data, &pthresh);
	if (ret < 0)
		return ret;

	if (val == 0)
		hyst = 0;
	else if (val >= pthresh >> 2)
		hyst = 3;
	else if (val >= pthresh >> 3)
		hyst = 2;
	else if (val >= pthresh >> 4)
		hyst = 1;
	else
		return -EINVAL;

	hyst = FIELD_PREP(SX9360_REG_PROX_CTRL4_HYST_MASK, hyst);
	mutex_lock(&data->mutex);
	ret = regmap_update_bits(data->regmap, SX9360_REG_PROX_CTRL4,
				 SX9360_REG_PROX_CTRL4_HYST_MASK, hyst);
	mutex_unlock(&data->mutex);

	return ret;
}

static int sx9360_write_far_debounce(struct sx9360_data *data, int val)
{
	int ret;
	unsigned int regval;

	if (val > 0)
		val = ilog2(val);
	if (!FIELD_FIT(SX9360_REG_PROX_CTRL4_FAR_DEBOUNCE_MASK, val))
		return -EINVAL;

	regval = FIELD_PREP(SX9360_REG_PROX_CTRL4_FAR_DEBOUNCE_MASK, val);

	mutex_lock(&data->mutex);
	ret = regmap_update_bits(data->regmap, SX9360_REG_PROX_CTRL4,
				 SX9360_REG_PROX_CTRL4_FAR_DEBOUNCE_MASK,
				 regval);
	mutex_unlock(&data->mutex);

	return ret;
}

static int sx9360_write_close_debounce(struct sx9360_data *data, int val)
{
	int ret;
	unsigned int regval;

	if (val > 0)
		val = ilog2(val);
	if (!FIELD_FIT(SX9360_REG_PROX_CTRL4_CLOSE_DEBOUNCE_MASK, val))
		return -EINVAL;

	regval = FIELD_PREP(SX9360_REG_PROX_CTRL4_CLOSE_DEBOUNCE_MASK, val);

	mutex_lock(&data->mutex);
	ret = regmap_update_bits(data->regmap, SX9360_REG_PROX_CTRL4,
				 SX9360_REG_PROX_CTRL4_CLOSE_DEBOUNCE_MASK,
				 regval);
	mutex_unlock(&data->mutex);

	return ret;
}

static int sx9360_write_event_val(struct iio_dev *indio_dev,
				  const struct iio_chan_spec *chan,
				  enum iio_event_type type,
				  enum iio_event_direction dir,
				  enum iio_event_info info, int val, int val2)
{
	struct sx9360_data *data = iio_priv(indio_dev);

	if (chan->type != IIO_PROXIMITY)
		return -EINVAL;

	switch (info) {
	case IIO_EV_INFO_VALUE:
		return sx9360_write_thresh(data, val);
	case IIO_EV_INFO_PERIOD:
		switch (dir) {
		case IIO_EV_DIR_RISING:
			return sx9360_write_far_debounce(data, val);
		case IIO_EV_DIR_FALLING:
			return sx9360_write_close_debounce(data, val);
		default:
			return -EINVAL;
		}
	case IIO_EV_INFO_HYSTERESIS:
		return sx9360_write_hysteresis(data, val);
	default:
		return -EINVAL;
	}
}

static int sx9360_write_gain(struct sx9360_data *data,
			    const struct iio_chan_spec *chan, int val)
{
	unsigned int gain, reg;
	int ret;

	gain = ilog2(val);
	reg = SX9360_REG_PROX_CTRL0_PHR + chan->channel;
	gain = FIELD_PREP(SX9360_REG_PROX_CTRL0_GAIN_MASK, gain);

	mutex_lock(&data->mutex);
	ret = regmap_update_bits(data->regmap, reg,
				 SX9360_REG_PROX_CTRL0_GAIN_MASK,
				 gain);
	mutex_unlock(&data->mutex);

	return ret;
}

static int sx9360_write_raw(struct iio_dev *indio_dev,
			    const struct iio_chan_spec *chan, int val, int val2,
			    long mask)
{
	struct sx9360_data *data = iio_priv(indio_dev);

	switch (mask) {
	case IIO_CHAN_INFO_SAMP_FREQ:
		return sx9360_set_samp_freq(data, val, val2);
	case IIO_CHAN_INFO_HARDWAREGAIN:
		return sx9360_write_gain(data, chan, val);
	}

	return -EINVAL;
}

/* TODO(gwendal): for debug only */
#ifndef REMOVE_AFTER_DEBUG
static ssize_t sx9360_show_ctrl_attr(struct device *dev,
				     struct device_attribute *dev_attr,
				     char *buf)
{
	struct iio_dev_attr *this_attr = to_iio_dev_attr(dev_attr);
	struct iio_dev *indio_dev = dev_to_iio_dev(dev);
	struct sx9360_data *data = iio_priv(indio_dev);
	unsigned int val;
	int ret;

	mutex_lock(&data->mutex);
	ret = regmap_read(data->regmap, this_attr->address, &val);
	mutex_unlock(&data->mutex);
	if (ret)
		return ret;

	return scnprintf(buf, PAGE_SIZE, "0x%02X\n", val);
}

static ssize_t sx9360_store_ctrl_attr(struct device *dev,
				      struct device_attribute *dev_attr,
				      const char *buf, size_t len)
{
	struct iio_dev_attr *this_attr = to_iio_dev_attr(dev_attr);
	struct iio_dev *indio_dev = dev_to_iio_dev(dev);
	struct sx9360_data *data = iio_priv(indio_dev);
	u8 val;
	int ret;

	if (kstrtou8(buf, 0, &val))
		return -EINVAL;

	mutex_lock(&data->mutex);
	ret = regmap_write(data->regmap, this_attr->address, val);
	mutex_unlock(&data->mutex);
	if (ret)
		return ret;

	return len;
}

#define SX9360_REG_RW(_regname, _reg) \
IIO_DEVICE_ATTR(sx9360_##_regname, 0644, sx9360_show_ctrl_attr, \
		sx9360_store_ctrl_attr, _reg)

static SX9360_REG_RW(IRQ_SRC, SX9360_REG_IRQ_SRC);
static SX9360_REG_RW(STAT, SX9360_REG_STAT);
static SX9360_REG_RW(IRQ_MSK, SX9360_REG_IRQ_MSK);
static SX9360_REG_RW(IRQ_CFG, SX9360_REG_IRQ_CFG);
static SX9360_REG_RW(GNRL_CTRL0, SX9360_REG_GNRL_CTRL0);
static SX9360_REG_RW(GNRL_CTRL1, SX9360_REG_GNRL_CTRL1);
static SX9360_REG_RW(GNRL_CTRL2, SX9360_REG_GNRL_CTRL2);
static SX9360_REG_RW(AFE_CTRL1, SX9360_REG_AFE_CTRL1);
static SX9360_REG_RW(AFE_PARAM0_PHR, SX9360_REG_AFE_PARAM0_PHR);
static SX9360_REG_RW(AFE_PARAM1_PHR, SX9360_REG_AFE_PARAM1_PHR);
static SX9360_REG_RW(AFE_PARAM0_PHM, SX9360_REG_AFE_PARAM0_PHM);
static SX9360_REG_RW(AFE_PARAM1_PHM, SX9360_REG_AFE_PARAM1_PHM);
static SX9360_REG_RW(PROX_CTRL0_PHR, SX9360_REG_PROX_CTRL0_PHR);
static SX9360_REG_RW(PROX_CTRL0_PHM, SX9360_REG_PROX_CTRL0_PHM);
static SX9360_REG_RW(PROX_CTRL1, SX9360_REG_PROX_CTRL1);
static SX9360_REG_RW(PROX_CTRL2, SX9360_REG_PROX_CTRL2);
static SX9360_REG_RW(PROX_CTRL3, SX9360_REG_PROX_CTRL3);
static SX9360_REG_RW(PROX_CTRL4, SX9360_REG_PROX_CTRL4);
static SX9360_REG_RW(PROX_CTRL5, SX9360_REG_PROX_CTRL5);
static SX9360_REG_RW(REF_CORR0, SX9360_REG_REF_CORR0);
static SX9360_REG_RW(REF_CORR1, SX9360_REG_REF_CORR1);
static SX9360_REG_RW(WHOAMI, SX9360_REG_WHOAMI);

#endif  /* REMOVE_AFTER_DEBUG */

static struct attribute *sx9360_attributes[] = {
	&iio_dev_attr_sampling_frequency_available.dev_attr.attr,
#ifndef REMOVE_AFTER_DEBUG
	&iio_dev_attr_sx9360_IRQ_SRC.dev_attr.attr,
	&iio_dev_attr_sx9360_STAT.dev_attr.attr,
	&iio_dev_attr_sx9360_IRQ_MSK.dev_attr.attr,
	&iio_dev_attr_sx9360_IRQ_CFG.dev_attr.attr,
	&iio_dev_attr_sx9360_GNRL_CTRL0.dev_attr.attr,
	&iio_dev_attr_sx9360_GNRL_CTRL1.dev_attr.attr,
	&iio_dev_attr_sx9360_GNRL_CTRL2.dev_attr.attr,
	&iio_dev_attr_sx9360_AFE_CTRL1.dev_attr.attr,
	&iio_dev_attr_sx9360_AFE_PARAM0_PHR.dev_attr.attr,
	&iio_dev_attr_sx9360_AFE_PARAM1_PHR.dev_attr.attr,
	&iio_dev_attr_sx9360_AFE_PARAM0_PHM.dev_attr.attr,
	&iio_dev_attr_sx9360_AFE_PARAM1_PHM.dev_attr.attr,
	&iio_dev_attr_sx9360_PROX_CTRL0_PHR.dev_attr.attr,
	&iio_dev_attr_sx9360_PROX_CTRL0_PHM.dev_attr.attr,
	&iio_dev_attr_sx9360_PROX_CTRL1.dev_attr.attr,
	&iio_dev_attr_sx9360_PROX_CTRL2.dev_attr.attr,
	&iio_dev_attr_sx9360_PROX_CTRL3.dev_attr.attr,
	&iio_dev_attr_sx9360_PROX_CTRL4.dev_attr.attr,
	&iio_dev_attr_sx9360_PROX_CTRL5.dev_attr.attr,
	&iio_dev_attr_sx9360_REF_CORR0.dev_attr.attr,
	&iio_dev_attr_sx9360_REF_CORR1.dev_attr.attr,
	&iio_dev_attr_sx9360_WHOAMI.dev_attr.attr,
#endif  /* REMOVE_AFTER_DEBUG */
	NULL
};

static const struct attribute_group sx9360_attribute_group = {
	.attrs = sx9360_attributes,
};

static const struct iio_info sx9360_info = {
	.attrs = &sx9360_attribute_group,
	.read_raw = sx9360_read_raw,
	.read_avail = sx9360_read_avail,
	.read_event_value = sx9360_read_event_val,
	.write_raw = sx9360_write_raw,
	.write_event_value = sx9360_write_event_val,
	.read_event_config = sx9360_read_event_config,
	.write_event_config = sx9360_write_event_config,
};

static int sx9360_set_trigger_state(struct iio_trigger *trig, bool state)
{
	struct iio_dev *indio_dev = iio_trigger_get_drvdata(trig);
	struct sx9360_data *data = iio_priv(indio_dev);
	int ret = 0;

	mutex_lock(&data->mutex);

	if (state)
		ret = sx9360_enable_irq(data, SX9360_CONVDONE_IRQ);
	else if (!data->chan_read)
		ret = sx9360_disable_irq(data, SX9360_CONVDONE_IRQ);
	if (ret)
		goto out;

	data->trigger_enabled = state;

out:
	mutex_unlock(&data->mutex);

	return ret;
}

static const struct iio_trigger_ops sx9360_trigger_ops = {
	.set_trigger_state = sx9360_set_trigger_state,
};

static irqreturn_t sx9360_trigger_handler(int irq, void *private)
{
	struct iio_poll_func *pf = private;
	struct iio_dev *indio_dev = pf->indio_dev;
	struct sx9360_data *data = iio_priv(indio_dev);
	int bit, ret, i = 0;
	__be16 val;

	mutex_lock(&data->mutex);

	for_each_set_bit(bit, indio_dev->active_scan_mask,
			 indio_dev->masklength) {
		ret = sx9360_read_prox_data(data, &indio_dev->channels[bit],
					    &val);
		if (ret < 0)
			goto out;

		data->buffer.channels[i++] = val;
	}

	iio_push_to_buffers_with_timestamp(indio_dev, &data->buffer,
					   pf->timestamp);

out:
	mutex_unlock(&data->mutex);

	iio_trigger_notify_done(indio_dev->trig);

	return IRQ_HANDLED;
}

static int sx9360_buffer_preenable(struct iio_dev *indio_dev)
{
	struct sx9360_data *data = iio_priv(indio_dev);
	unsigned long channels = 0;
	int bit, ret;

	mutex_lock(&data->mutex);
	for_each_set_bit(bit, indio_dev->active_scan_mask,
			 indio_dev->masklength)
		__set_bit(indio_dev->channels[bit].channel, &channels);

	ret = sx9360_update_chan_en(data, channels, data->chan_event);
	mutex_unlock(&data->mutex);
	return ret;
}

static int sx9360_buffer_postdisable(struct iio_dev *indio_dev)
{
	struct sx9360_data *data = iio_priv(indio_dev);
	int ret;

	mutex_lock(&data->mutex);
	ret = sx9360_update_chan_en(data, 0, data->chan_event);
	mutex_unlock(&data->mutex);
	return ret;
}

static const struct iio_buffer_setup_ops sx9360_buffer_setup_ops = {
	.preenable = sx9360_buffer_preenable,
	.postdisable = sx9360_buffer_postdisable,
};

struct sx9360_reg_default {
	u8 reg;
	u8 def;
};

static const struct sx9360_reg_default sx9360_default_regs[] = {
	{ SX9360_REG_IRQ_MSK, 0x00 },
	{ SX9360_REG_IRQ_CFG, 0x00 },
	/*
	 * The lower 2 bits should not be set as it enable sensors measurements.
	 * Turning the detection on before the configuration values are set to
	 * good values can cause the device to return erroneous readings.
	 */
	{ SX9360_REG_GNRL_CTRL0, 0x00 },
	{ SX9360_REG_GNRL_CTRL1, 0x00 },
	{ SX9360_REG_GNRL_CTRL2, SX9360_REG_GNRL_CTRL2_PERIOD_102MS },

	{ SX9360_REG_AFE_CTRL1, 0x00 },
	{ SX9360_REG_AFE_PARAM0_PHR, SX9360_REG_AFE_PARAM0_RSVD |
		SX9360_REG_AFE_PARAM0_RESOLUTION_128 },
	{ SX9360_REG_AFE_PARAM1_PHR, SX9360_REG_AFE_PARAM1_AGAIN_PHM_6PF |
		SX9324_REG_AFE_PARAM1_FREQ_83_33HZ },
	{ SX9360_REG_AFE_PARAM0_PHM, SX9360_REG_AFE_PARAM0_RSVD |
		SX9360_REG_AFE_PARAM0_RESOLUTION_128 },
	{ SX9360_REG_AFE_PARAM1_PHM, SX9360_REG_AFE_PARAM1_AGAIN_PHM_6PF |
		SX9324_REG_AFE_PARAM1_FREQ_83_33HZ },

	{ SX9360_REG_PROX_CTRL0_PHR, SX9360_REG_PROX_CTRL0_GAIN_1 |
		SX9360_REG_PROX_CTRL0_RAWFILT_1P50 },
	{ SX9360_REG_PROX_CTRL0_PHM, SX9360_REG_PROX_CTRL0_GAIN_1 |
		SX9360_REG_PROX_CTRL0_RAWFILT_1P50 },
	{ SX9360_REG_PROX_CTRL1, SX9360_REG_PROX_CTRL1_AVGNEG_THRESH_16K },
	{ SX9360_REG_PROX_CTRL2, SX9360_REG_PROX_CTRL2_AVGDEB_2SAMPLES |
		SX9360_REG_PROX_CTRL2_AVGPOS_THRESH_16K },
	{ SX9360_REG_PROX_CTRL3, SX9360_REG_PROX_CTRL3_AVGNEG_FILT_1P50 |
		SX9360_REG_PROX_CTRL3_AVGPOS_FILT_1P50 },
	{ SX9360_REG_PROX_CTRL4, 0x00 },
	{ SX9360_REG_PROX_CTRL5, SX9360_REG_PROX_CTRL5_PROXTHRESH_32 },
};

/* Activate all channels and perform an initial compensation. */
static int sx9360_init_compensation(struct iio_dev *indio_dev)
{
	struct sx9360_data *data = iio_priv(indio_dev);
	unsigned int val;
	int ret;

	/* run the compensation phase on all channels */
	ret = regmap_update_bits(data->regmap, SX9360_REG_STAT,
				 SX9360_REG_STAT_COMPSTAT_MASK,
				 SX9360_REG_STAT_COMPSTAT_MASK);
	if (ret)
		return ret;

	ret = regmap_read_poll_timeout(data->regmap, SX9360_REG_STAT, val,
				       !(val & SX9360_REG_STAT_COMPSTAT_MASK),
				       20000, 2000000);
	if (ret == -ETIMEDOUT)
		dev_err(&data->client->dev,
			"initial compensation timed out: 0x%02x\n",
			val);
	return ret;
}

static const struct sx9360_reg_default *
sx9360_get_default_reg(struct device *dev, int idx,
		       struct sx9360_reg_default *reg_def)
{
#define SX9360_RESOLUTION_DEF "semtech,resolution01"
	char prop[] = SX9360_RESOLUTION_DEF;
	u32 raw = 0, pos = 0;
	int ret;

	memcpy(reg_def, &sx9360_default_regs[idx], sizeof(*reg_def));
	switch (reg_def->reg) {
	case SX9360_REG_AFE_PARAM0_PHR:
	case SX9360_REG_AFE_PARAM0_PHM:
		if (reg_def->reg == SX9360_REG_AFE_PARAM0_PHR)
			strncpy(prop, "semtech,resolution_phr",
				ARRAY_SIZE(prop));
		else
			strncpy(prop, "semtech,resolution_pmr",
				ARRAY_SIZE(prop));

		ret = device_property_read_u32(dev, prop, &raw);
		if (ret)
			raw = FIELD_GET(SX9360_REG_AFE_PARAM0_RESOLUTION_MASK,
					reg_def->def);
		else
			raw = ilog2(raw);

		reg_def->def &= ~SX9360_REG_AFE_PARAM0_RESOLUTION_MASK;
		reg_def->def |= FIELD_PREP(
				SX9360_REG_AFE_PARAM0_RESOLUTION_MASK, raw);
		break;
	case SX9360_REG_PROX_CTRL3:
		ret = device_property_read_u32(dev, "semtech,avg-neg-strength",
					       &pos);
		if (ret) {
			raw = FIELD_GET(SX9360_REG_PROX_CTRL3_AVGNEG_FILT_MASK,
					reg_def->def);
		} else {
			/* Powers of 2, except for a gap between 16 and 64 */
			raw = clamp(ilog2(pos), 3, 11) - (pos >= 32 ? 4 : 3);
		}
		reg_def->def &= ~SX9360_REG_PROX_CTRL3_AVGNEG_FILT_MASK;
		reg_def->def |= FIELD_PREP(
				SX9360_REG_PROX_CTRL3_AVGNEG_FILT_MASK, raw);

		ret = device_property_read_u32(dev, "semtech,avg-pos-strength",
					       &pos);
		if (ret) {
			raw = FIELD_GET(SX9360_REG_PROX_CTRL3_AVGPOS_FILT_MASK,
					reg_def->def);
		} else {
			/* Powers of 2, except for a gap between 16 and 64 */
			raw = clamp(ilog2(pos), 3, 11) - (pos >= 32 ? 4 : 3);
		}
		reg_def->def &= ~SX9360_REG_PROX_CTRL3_AVGPOS_FILT_MASK;
		reg_def->def |= FIELD_PREP(
				SX9360_REG_PROX_CTRL3_AVGPOS_FILT_MASK, raw);
		break;
	}

	return reg_def;
}


static int sx9360_init_device(struct iio_dev *indio_dev)
{
	struct sx9360_data *data = iio_priv(indio_dev);
	const struct sx9360_reg_default *initval;
	struct sx9360_reg_default tmp;
	unsigned int val;
	int ret, i;

	ret = regmap_write(data->regmap, SX9360_REG_IRQ_MSK, 0);
	if (ret < 0)
		return ret;

	ret = regmap_write(data->regmap, SX9360_REG_RESET,
			   SX9360_SOFT_RESET);
	if (ret < 0)
		return ret;

	// wait for the reset to be completed
	usleep_range(10000, 20000);

	ret = regmap_write(data->regmap, SX9360_REG_RESET, 0);
	if (ret < 0)
		return ret;

	ret = regmap_read(data->regmap, SX9360_REG_IRQ_SRC, &val);
	if (ret < 0)
		return ret;

	/* Program some sane defaults. */
	for (i = 0; i < ARRAY_SIZE(sx9360_default_regs); i++) {
		initval = sx9360_get_default_reg(&indio_dev->dev, i, &tmp);
		ret = regmap_write(data->regmap, initval->reg, initval->def);
		if (ret)
			return ret;
	}

	return sx9360_init_compensation(indio_dev);
}

static int sx9360_set_indio_dev_name(struct device *dev,
				     struct iio_dev *indio_dev,
				     unsigned int whoami)
{
	unsigned int long ddata;

	ddata = (uintptr_t)device_get_match_data(dev);
	if (ddata != whoami) {
		dev_err(dev, "WHOAMI does not match device data: %u\n", whoami);
		return -ENODEV;
	}

	switch (whoami) {
	case SX9360_WHOAMI_VALUE:
		indio_dev->name = "sx9360";
		break;
	default:
		dev_err(dev, "unexpected WHOAMI response: %u\n", whoami);
		return -ENODEV;
	}

	return 0;
}

static void sx9360_regulator_disable(void *_data)
{
	struct sx9360_data *data = _data;

	regulator_bulk_disable(ARRAY_SIZE(data->supplies), data->supplies);
}

static int sx9360_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct iio_dev *indio_dev;
	struct sx9360_data *data;
	unsigned int whoami;
	int ret;

	indio_dev = devm_iio_device_alloc(&client->dev, sizeof(*data));
	if (indio_dev == NULL)
		return -ENOMEM;

	data = iio_priv(indio_dev);
	data->client = client;
	data->supplies[0].supply = "vdd";
	data->supplies[1].supply = "svdd";
	mutex_init(&data->mutex);
	init_completion(&data->completion);

	data->regmap = devm_regmap_init_i2c(client, &sx9360_regmap_config);
	if (IS_ERR(data->regmap))
		return PTR_ERR(data->regmap);

	ret = devm_regulator_bulk_get(dev, ARRAY_SIZE(data->supplies),
				      data->supplies);
	if (ret)
		return ret;

	ret = regulator_bulk_enable(ARRAY_SIZE(data->supplies), data->supplies);
	if (ret)
		return ret;
	/* Must wait for Tpor time after initial power up */
	usleep_range(1000, 1100);

	ret = devm_add_action_or_reset(dev, sx9360_regulator_disable, data);
	if (ret)
		return ret;

	ret = regmap_read(data->regmap, SX9360_REG_WHOAMI, &whoami);
	if (ret) {
		dev_err(dev, "error in reading WHOAMI register: %d", ret);
		return ret;
	}

	ret = sx9360_set_indio_dev_name(dev, indio_dev, whoami);
	if (ret)
		return ret;

	ACPI_COMPANION_SET(&indio_dev->dev, ACPI_COMPANION(dev));
	indio_dev->channels = sx9360_channels;
	indio_dev->num_channels = ARRAY_SIZE(sx9360_channels);
	indio_dev->info = &sx9360_info;
	indio_dev->modes = INDIO_DIRECT_MODE;
	i2c_set_clientdata(client, indio_dev);

	ret = sx9360_init_device(indio_dev);
	if (ret < 0) {
		dev_err(dev, "tried to init sx9360 - error %d\n", ret);
		return ret;
	}

	if (client->irq <= 0)
		dev_warn(dev, "no valid irq found\n");
	else {
		ret = devm_request_threaded_irq(dev, client->irq,
				sx9360_irq_handler, sx9360_irq_thread_handler,
				IRQF_TRIGGER_LOW | IRQF_ONESHOT,
				SX9360_IRQ_NAME, indio_dev);
		if (ret < 0) {
			dev_err(dev, "threaded_irq  sx9360 - error %d\n", ret);
			return ret;
		}

		data->trig = devm_iio_trigger_alloc(dev,
				"%s-dev%d", indio_dev->name, indio_dev->id);
		if (!data->trig)
			return -ENOMEM;

		data->trig->dev.parent = dev;
		data->trig->ops = &sx9360_trigger_ops;
		iio_trigger_set_drvdata(data->trig, indio_dev);

		ret = devm_iio_trigger_register(dev, data->trig);
		if (ret) {
			dev_err(dev, "devm_iio_trigger_register  sx9360 - error %d\n", ret);
			return ret;
		}
	}

	ret = devm_iio_triggered_buffer_setup(dev, indio_dev,
					      NULL, sx9360_trigger_handler,
					      &sx9360_buffer_setup_ops);
	if (ret < 0) {
		dev_err(dev, "devm_iio_triggered_buffer_setup - error %d\n",
				ret);
		return ret;
	}

	ret = devm_iio_device_register(dev, indio_dev);
	if (ret < 0) {
		dev_err(dev, "devm_iio_device_register - error %d\n", ret);
		return ret;
	}

	return 0;
}

static int __maybe_unused sx9360_suspend(struct device *dev)
{
	struct iio_dev *indio_dev = i2c_get_clientdata(to_i2c_client(dev));
	struct sx9360_data *data = iio_priv(indio_dev);
	unsigned int regval;
	int ret;

	mutex_lock(&data->mutex);
	ret = regmap_read(data->regmap, SX9360_REG_GNRL_CTRL0, &regval);

	data->suspend_reg_gnrl_ctrl0 =
		FIELD_GET(SX9360_REG_GNRL_CTRL0_PHEN_MASK, regval);

	if (ret < 0)
		goto out;

	// disable all phases, send the device to sleep
	ret = regmap_write(data->regmap, SX9360_REG_GNRL_CTRL0, 0);

out:
	mutex_unlock(&data->mutex);
	return ret;
}

static int __maybe_unused sx9360_resume(struct device *dev)
{
	struct iio_dev *indio_dev = i2c_get_clientdata(to_i2c_client(dev));
	struct sx9360_data *data = iio_priv(indio_dev);
	int ret;

	mutex_lock(&data->mutex);
	ret = regmap_update_bits(data->regmap, SX9360_REG_GNRL_CTRL0,
				 SX9360_REG_GNRL_CTRL0_PHEN_MASK,
				 data->suspend_reg_gnrl_ctrl0);
	mutex_unlock(&data->mutex);

	return ret;
}

static const struct dev_pm_ops sx9360_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(sx9360_suspend, sx9360_resume)
};

static const struct acpi_device_id sx9360_acpi_match[] = {
	{ "STH9360", SX9360_WHOAMI_VALUE},
	{ },
};
MODULE_DEVICE_TABLE(acpi, sx9360_acpi_match);

static const struct of_device_id sx9360_of_match[] = {
	{ .compatible = "semtech,sx9360", (void *)SX9360_WHOAMI_VALUE},
	{ }
};
MODULE_DEVICE_TABLE(of, sx9360_of_match);

static const struct i2c_device_id sx9360_id[] = {
	{"sx9360", SX9360_WHOAMI_VALUE},
	{ },
};
MODULE_DEVICE_TABLE(i2c, sx9360_id);

static struct i2c_driver sx9360_driver = {
	.driver = {
		.name	= SX9360_DRIVER_NAME,
		.acpi_match_table = ACPI_PTR(sx9360_acpi_match),
		.of_match_table = of_match_ptr(sx9360_of_match),
		.pm = &sx9360_pm_ops,

		/*
		 * Lots of i2c transfers in probe + over 200 ms waiting in
		 * sx9360_init_compensation() mean a slow probe; prefer async
		 * so we don't delay boot if we're builtin to the kernel.
		 */
		.probe_type = PROBE_PREFER_ASYNCHRONOUS,
	},
	.probe_new	= sx9360_probe,
	.id_table	= sx9360_id,
};
module_i2c_driver(sx9360_driver);

MODULE_AUTHOR("Gwendal Grignou <gwendal@chromium.org>");
MODULE_DESCRIPTION("Driver for Semtech SX9360 proximity sensor");
MODULE_LICENSE("GPL v2");
