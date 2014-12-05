/*
 * Copyright (C) 2014, Imagination Technologies
 * Author: Damien Horsley <Damien.Horsley@imgtec.com>
 *
 * Licensed under the GPL-2.
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/clk.h>
#include <linux/regmap.h>

#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>
#include <sound/initval.h>
#include <sound/dmaengine_pcm.h>
#include <linux/reset.h>


#define	IMG_I2S_IN_RX_FIFO			0

#define	IMG_I2S_IN_CTL				0x4
#define	IMG_I2S_IN_CTL_EXT_EN_MASK		BIT(25)
#define	IMG_I2S_IN_CTL_DATA_EN_MASK		BIT(24)
#define	IMG_I2S_IN_CTL_ACTIVE_CHAN_MASK		0xFFFFFFFC
#define	IMG_I2S_IN_CTL_ACTIVE_CHAN_SHIFT	2
#define	IMG_I2S_IN_CTL_16PACK_MASK		BIT(1)
#define	IMG_I2S_IN_CTL_ME_MASK			BIT(0)


#define	IMG_I2S_IN_CH_CTL			0x4
#define	IMG_I2S_IN_CH_CTL_CCDEL_MASK		0x38000
#define	IMG_I2S_IN_CH_CTL_CCDEL_SHIFT		15
#define	IMG_I2S_IN_CH_CTL_FEN_MASK		BIT(14)
#define	IMG_I2S_IN_CH_CTL_FMODE_MASK		BIT(13)
#define	IMG_I2S_IN_CH_CTL_16PACK_MASK		BIT(12)
#define	IMG_I2S_IN_CH_CTL_JUST_MASK		BIT(10)
#define	IMG_I2S_IN_CH_CTL_PACKH_MASK		BIT(9)
#define	IMG_I2S_IN_CH_CTL_CLK_TRANS_MASK	BIT(8)
#define	IMG_I2S_IN_CH_CTL_BLKP_MASK		BIT(7)
#define	IMG_I2S_IN_CH_CTL_FIFO_FLUSH_MASK	BIT(6)
#define	IMG_I2S_IN_CH_CTL_LSB_FIRST_MASK	BIT(5)
#define	IMG_I2S_IN_CH_CTL_CET_MASK		BIT(4)
#define	IMG_I2S_IN_CH_CTL_LRD_MASK		BIT(3)
#define	IMG_I2S_IN_CH_CTL_FW_MASK		BIT(2)
#define	IMG_I2S_IN_CH_CTL_SW_MASK		BIT(1)
#define	IMG_I2S_IN_CH_CTL_ME_MASK		BIT(0)



struct img_i2s_in {
	spinlock_t lock;
	void __iomem *base;
	struct clk *clk_sys;
	struct snd_dmaengine_dai_dma_data dma_data;
	struct platform_device *pdev;
	unsigned max_i2s_chan;
	unsigned max_i2s_chan_pow_2;
	unsigned active;
	unsigned active_channels;
	unsigned long max_sample_rate;
	unsigned frame_size;
	struct mutex freq_mutex;
	unsigned format_size;
};


static inline void img_i2s_in_wr_reg(struct img_i2s_in *i2s, u32 reg,
					u32 val)
{
	writel(val, i2s->base + reg);
}


static inline u32 img_i2s_in_rd_reg(struct img_i2s_in *i2s, u32 reg)
{
	return readl(i2s->base + reg);
}


static inline void img_i2s_in_wr_ch_reg(struct img_i2s_in *i2s, u32 chan,
					u32 reg, u32 val)
{
	writel(val, i2s->base + (i2s->max_i2s_chan_pow_2 * 0x20) +
			(chan * 0x20) + reg);
}


static inline u32 img_i2s_in_rd_ch_reg(struct img_i2s_in *i2s, u32 chan,
					u32 reg)
{
	return readl(i2s->base + (i2s->max_i2s_chan_pow_2 * 0x20) +
			(chan * 0x20) + reg);
}


static inline void img_i2s_in_flush(struct img_i2s_in *i2s)
{
	int i;
	u32 reg;

	for (i = 0; i < i2s->active_channels; i++) {
		reg = img_i2s_in_rd_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL);
		reg &= ~IMG_I2S_IN_CH_CTL_ME_MASK;
		img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
		reg |= IMG_I2S_IN_CH_CTL_FIFO_FLUSH_MASK;
		img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
		reg &= ~IMG_I2S_IN_CH_CTL_FIFO_FLUSH_MASK;
		img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
		reg |= IMG_I2S_IN_CH_CTL_ME_MASK;
		img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
	}
}


static int img_i2s_in_calc_rate_bin_search(struct img_i2s_in *i2s,
		unsigned long int *pfreq_high, unsigned long int freq_low,
		unsigned long int min_freq_8x)
{
	unsigned long int freq_t;
	unsigned long int freq_high = *pfreq_high;

	/*
	 * Perform binary search between the high and
	 * low frequencies until optimal min_freq_8x is found.
	 */
	while (1) {
		freq_t = ((freq_high - freq_low) / 2) + freq_low;
		freq_t = clk_round_rate(i2s->clk_sys, freq_t);
		if ((freq_t == freq_low) || (freq_t == freq_high))
			break;
		else if ((freq_t < min_freq_8x) || (freq_t > freq_high))
			return -EINVAL;
		freq_high = freq_t;
	}

	*pfreq_high = freq_high;

	return 0;
}


static int img_i2s_in_set_rate(struct img_i2s_in *i2s,
		long int max_sample_rate, unsigned frame_size,
		unsigned *bclk_filter_enable, unsigned *bclk_filter_value)
{
	unsigned long int min_freq_6x;
	unsigned long int min_freq_7x;
	unsigned long int min_freq_8x;
	unsigned long int freq_t;
	unsigned long int freq_low;
	unsigned long int freq_high;
	int ret;

	freq_t = max_sample_rate * frame_size;
	min_freq_6x = freq_t * 6;
	min_freq_7x = freq_t * 7;
	min_freq_8x = freq_t * 8;

	/*
	 * Try the min_freq_8x first, exit early if the returned freq
	 * is >= this freq as this will be the optimal freq
	 */
	freq_t = clk_round_rate(i2s->clk_sys, min_freq_8x);
	if (freq_t >= min_freq_8x) {
		freq_high = freq_t;
		*bclk_filter_enable = 1;
		*bclk_filter_value = 0;
	} else {
		freq_low = freq_t;

		/*
		 * Now try max possible freq. Exit with failure if the returned
		 * freq is lower than min_freq_6x.
		 */
		freq_t = clk_round_rate(i2s->clk_sys, ULONG_MAX);
		if (freq_t < min_freq_6x)
			return -EINVAL;

		freq_high = freq_t;

		if (freq_t < min_freq_7x)
			*bclk_filter_enable = 0;
		else if (freq_t < min_freq_8x) {
			*bclk_filter_enable = 1;
			*bclk_filter_value = 1;
		} else {
			ret = img_i2s_in_calc_rate_bin_search(i2s, &freq_high,
					freq_low, min_freq_8x);
			if (ret)
				return ret;
		}
	}

	if (clk_set_rate(i2s->clk_sys, freq_high))
		return -EINVAL;

	return 0;
}


static int img_i2s_in_info_frame_size(struct snd_kcontrol *kcontrol,
		struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = 1;
	uinfo->value.integer.min = 32;
	uinfo->value.integer.max = 64;
	uinfo->value.integer.step = 32;
	return 0;
}


static int img_i2s_in_get_frame_size(struct snd_kcontrol *kcontrol,
				  struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *cpu_dai = snd_kcontrol_chip(kcontrol);
	struct img_i2s_in *i2s = snd_soc_dai_get_drvdata(cpu_dai);

	ucontrol->value.integer.value[0] = i2s->frame_size;

	return 0;
}


static int img_i2s_in_change_frame_size(struct img_i2s_in *i2s,
		unsigned frame_size, u32 reg_set)
{
	int ret = 0;
	unsigned bclk_filter_enable, bclk_filter_value;
	u32 reg_mask = ~IMG_I2S_IN_CH_CTL_FW_MASK;
	unsigned long flags;
	int i;
	u32 reg;

	if (i2s->max_sample_rate) {
		ret = img_i2s_in_set_rate(i2s, i2s->max_sample_rate,
				frame_size, &bclk_filter_enable,
				&bclk_filter_value);
		if (!ret) {
			if (bclk_filter_enable)
				reg_set |= IMG_I2S_IN_CH_CTL_FEN_MASK;
			else
				reg_mask &= ~IMG_I2S_IN_CH_CTL_FEN_MASK;

			if (bclk_filter_value)
				reg_set |= IMG_I2S_IN_CH_CTL_FMODE_MASK;
			else
				reg_mask &= ~IMG_I2S_IN_CH_CTL_FMODE_MASK;
		}
	}

	if (!ret) {
		spin_lock_irqsave(&i2s->lock, flags);

		if (i2s->active) {
			spin_unlock_irqrestore(&i2s->lock, flags);
			return -EBUSY;
		}

		for (i = 0; i < i2s->active_channels; i++) {
			reg = img_i2s_in_rd_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL);
			reg &= ~IMG_I2S_IN_CH_CTL_ME_MASK;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
			reg = (reg & reg_mask) | reg_set;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
			reg |= IMG_I2S_IN_CH_CTL_ME_MASK;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
		}
		for (; i < i2s->max_i2s_chan; i++) {
			reg = img_i2s_in_rd_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL);
			reg = (reg & reg_mask) | reg_set;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
		}

		i2s->frame_size = frame_size;
		spin_unlock_irqrestore(&i2s->lock, flags);
	}

	return ret;
}


static int img_i2s_in_set_frame_size(struct snd_kcontrol *kcontrol,
				  struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *cpu_dai = snd_kcontrol_chip(kcontrol);
	struct img_i2s_in *i2s = snd_soc_dai_get_drvdata(cpu_dai);
	u32 reg_set = 0;
	int ret = 0;
	unsigned frame_size = ucontrol->value.integer.value[0];

	mutex_lock(&i2s->freq_mutex);

	if ((frame_size == 32) && (i2s->format_size == 24)) {
		mutex_unlock(&i2s->freq_mutex);
		return -EINVAL;
	}

	switch (frame_size) {
	case 64:
		reg_set = IMG_I2S_IN_CH_CTL_FW_MASK;
	case 32:
		ret = img_i2s_in_change_frame_size(i2s, frame_size, reg_set);
		break;
	default:
		ret = -EINVAL;
	}
	mutex_unlock(&i2s->freq_mutex);

	return ret;
}


static struct snd_kcontrol_new img_i2s_in_controls[] = {
	{
		.iface = SNDRV_CTL_ELEM_IFACE_PCM,
		.name = "Frame Size",
		.info = img_i2s_in_info_frame_size,
		.get = img_i2s_in_get_frame_size,
		.put = img_i2s_in_set_frame_size,
	},
};


static int img_i2s_in_trigger(struct snd_pcm_substream *substream, int cmd,
	struct snd_soc_dai *dai)
{
	struct img_i2s_in *i2s = snd_soc_dai_get_drvdata(dai);
	u32 reg;
	unsigned long flags;
	int ret = 0;

	dev_dbg(&i2s->pdev->dev, "trigger cmd %d\n", cmd);

	spin_lock_irqsave(&i2s->lock, flags);
	reg = img_i2s_in_rd_reg(i2s, IMG_I2S_IN_CTL);

	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_RESUME:
	case SNDRV_PCM_TRIGGER_PAUSE_RELEASE:
		img_i2s_in_wr_reg(i2s, IMG_I2S_IN_CTL,
			img_i2s_in_rd_reg(i2s, IMG_I2S_IN_CTL) |
			IMG_I2S_IN_CTL_ME_MASK);
		i2s->active = 1;
		break;

	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
	case SNDRV_PCM_TRIGGER_PAUSE_PUSH:

		img_i2s_in_wr_reg(i2s, IMG_I2S_IN_CTL,
			img_i2s_in_rd_reg(i2s, IMG_I2S_IN_CTL) &
			~IMG_I2S_IN_CTL_ME_MASK);

		if ((cmd == SNDRV_PCM_TRIGGER_STOP) ||
				((cmd == SNDRV_PCM_TRIGGER_SUSPEND) &&
				(!(substream->runtime->info &
				SNDRV_PCM_INFO_PAUSE))))
			img_i2s_in_flush(i2s);
		i2s->active = 0;
		break;
	default:
		ret = -EINVAL;
	}
	spin_unlock_irqrestore(&i2s->lock, flags);

	return ret;
}


static int img_i2s_in_hw_params(struct snd_pcm_substream *substream,
	struct snd_pcm_hw_params *params, struct snd_soc_dai *dai)
{
	struct img_i2s_in *i2s = snd_soc_dai_get_drvdata(dai);
	unsigned int rate = params_rate(params);
	unsigned int channels = params_channels(params);
	unsigned int i2s_channels = channels/2;
	int ret = 0;
	u32 reg;
	u32 control_reg;
	int i;
	unsigned long flags;
	unsigned bclk_filter_enable, bclk_filter_value;
	u32 control_set = 0;
	u32 control_mask = (~IMG_I2S_IN_CTL_16PACK_MASK &
			~IMG_I2S_IN_CTL_ACTIVE_CHAN_MASK);
	u32 chan_control_set = 0;
	u32 chan_control_mask = ~IMG_I2S_IN_CH_CTL_16PACK_MASK &
			~IMG_I2S_IN_CH_CTL_FEN_MASK &
			~IMG_I2S_IN_CH_CTL_FMODE_MASK &
			~IMG_I2S_IN_CH_CTL_SW_MASK;
	unsigned format_size;

	dev_dbg(&i2s->pdev->dev, "hw_params rate %u channels %u format %u\n",
			rate, channels, (unsigned int)params_format(params));

	switch (params_format(params)) {
	case SNDRV_PCM_FORMAT_S24_LE:
		format_size = 24;
		chan_control_set |= IMG_I2S_IN_CH_CTL_SW_MASK;
		break;
	case SNDRV_PCM_FORMAT_S16_LE:
		format_size = 16;
		control_set |= IMG_I2S_IN_CTL_16PACK_MASK;
		chan_control_set |= IMG_I2S_IN_CH_CTL_16PACK_MASK;
		break;
	default:
		return -EINVAL;
	}

	if ((channels < 2) ||
			(channels > (i2s->max_i2s_chan*2)) ||
			(channels % 2))
		return -EINVAL;

	control_set |= ((i2s_channels - 1) << IMG_I2S_IN_CTL_ACTIVE_CHAN_SHIFT);

	mutex_lock(&i2s->freq_mutex);

	if ((i2s->frame_size == 32) && (format_size == 24)) {
		mutex_unlock(&i2s->freq_mutex);
		return -EINVAL;
	}

	ret = img_i2s_in_set_rate(i2s, rate, i2s->frame_size,
			&bclk_filter_enable, &bclk_filter_value);

	if (!ret) {
		spin_lock_irqsave(&i2s->lock, flags);
		control_reg = img_i2s_in_rd_reg(i2s, IMG_I2S_IN_CTL);
		control_reg = (control_reg & control_mask) | control_set;
		img_i2s_in_wr_reg(i2s, IMG_I2S_IN_CTL, control_reg);

		for (i = 0; i < i2s_channels; i++) {
			reg = img_i2s_in_rd_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL);
			reg &= ~IMG_I2S_IN_CH_CTL_ME_MASK;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
			reg = (reg & chan_control_mask) | chan_control_set;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
			reg |= IMG_I2S_IN_CH_CTL_ME_MASK;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
		}
		for (; i < i2s->max_i2s_chan; i++) {
			reg = img_i2s_in_rd_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL);
			reg &= ~IMG_I2S_IN_CH_CTL_ME_MASK;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
			reg = (reg & chan_control_mask) | chan_control_set;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
		}

		i2s->active_channels = i2s_channels;
		i2s->max_sample_rate = rate;
		i2s->format_size = format_size;
		spin_unlock_irqrestore(&i2s->lock, flags);
	}

	mutex_unlock(&i2s->freq_mutex);

	return ret;
}


static int img_i2s_in_dai_probe(struct snd_soc_dai *dai)
{
	struct img_i2s_in *i2s = snd_soc_dai_get_drvdata(dai);

	dev_dbg(&i2s->pdev->dev, "dai_probe\n");

	snd_soc_dai_init_dma_data(dai, NULL, &i2s->dma_data);

	snd_soc_add_dai_controls(dai, img_i2s_in_controls,
			ARRAY_SIZE(img_i2s_in_controls));

	return 0;
}


static int img_i2s_in_set_fmt(struct snd_soc_dai *dai, unsigned int fmt)
{
	struct img_i2s_in *i2s = snd_soc_dai_get_drvdata(dai);
	u32 reg;
	int i;
	int ret = 0;
	unsigned long flags;
	u32 chan_control_set = 0;
	u32 chan_control_mask = ~IMG_I2S_IN_CH_CTL_CLK_TRANS_MASK &
			~IMG_I2S_IN_CH_CTL_BLKP_MASK &
			~IMG_I2S_IN_CH_CTL_LRD_MASK;
	u32 lrd_set = 0;
	u32 blkp_set = 0;

	dev_dbg(&i2s->pdev->dev, "set format 0x%08X\n", fmt);

	switch (fmt & SND_SOC_DAIFMT_INV_MASK) {
	case SND_SOC_DAIFMT_NB_NF:
		lrd_set |= IMG_I2S_IN_CH_CTL_LRD_MASK;
		break;
	case SND_SOC_DAIFMT_NB_IF:
		break;
	case SND_SOC_DAIFMT_IB_NF:
		lrd_set |= IMG_I2S_IN_CH_CTL_LRD_MASK;
		blkp_set |= IMG_I2S_IN_CH_CTL_BLKP_MASK;
		break;
	case SND_SOC_DAIFMT_IB_IF:
		blkp_set |= IMG_I2S_IN_CH_CTL_BLKP_MASK;
		break;
	default:
		return -EINVAL;
	}

	switch (fmt & SND_SOC_DAIFMT_FORMAT_MASK) {
	case SND_SOC_DAIFMT_I2S:
		chan_control_set |= IMG_I2S_IN_CH_CTL_CLK_TRANS_MASK;
		break;
	case SND_SOC_DAIFMT_LEFT_J:
		break;
	default:
		return -EINVAL;
	}

	spin_lock_irqsave(&i2s->lock, flags);
	if (i2s->active)
		ret = -EINVAL;
	else {
		for (i = 0; i < i2s->active_channels; i++) {
			reg = img_i2s_in_rd_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL);
			reg &= ~IMG_I2S_IN_CH_CTL_ME_MASK;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
			reg = (reg & chan_control_mask) | chan_control_set;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
			reg |= IMG_I2S_IN_CH_CTL_ME_MASK;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
			reg = (reg & ~IMG_I2S_IN_CH_CTL_BLKP_MASK) | blkp_set;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
			reg = (reg & ~IMG_I2S_IN_CH_CTL_LRD_MASK) | lrd_set;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
		}
		for (; i < i2s->max_i2s_chan; i++) {
			reg = img_i2s_in_rd_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL);
			reg = (reg & chan_control_mask) | chan_control_set;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
			reg = (reg & ~IMG_I2S_IN_CH_CTL_BLKP_MASK) | blkp_set;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
			reg = (reg & ~IMG_I2S_IN_CH_CTL_LRD_MASK) | lrd_set;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
		}
	}
	spin_unlock_irqrestore(&i2s->lock, flags);

	return ret;
}


static int img_i2s_in_set_sysclk(struct snd_soc_dai *dai,
		int clk_id, unsigned int freq, int dir)
{
	struct img_i2s_in *i2s = snd_soc_dai_get_drvdata(dai);
	dev_dbg(&i2s->pdev->dev, "set sysclk id %d freq %u dir %d\n",
			clk_id, freq, dir);
	return 0;
}


static const struct snd_soc_dai_ops img_i2s_in_dai_ops = {
	.trigger = img_i2s_in_trigger,
	.hw_params = img_i2s_in_hw_params,
	.set_fmt = img_i2s_in_set_fmt,
	.set_sysclk = img_i2s_in_set_sysclk
};

static struct snd_soc_dai_driver img_i2s_in_dai = {
	.probe = img_i2s_in_dai_probe,
	.capture = {
		.channels_min = 2,
		.channels_max = 0, /* set during probe */
		.rates = SNDRV_PCM_RATE_8000_192000,
		.formats = SNDRV_PCM_FMTBIT_S24_LE | SNDRV_PCM_FMTBIT_S16_LE,
	},
	.ops = &img_i2s_in_dai_ops,
};


static const struct snd_soc_component_driver img_i2s_in_component = {
	.name = "img-i2s-in",
};


static int img_i2s_in_probe(struct platform_device *pdev)
{
	struct img_i2s_in *i2s;
	struct resource *res;
	void __iomem *base;
	int ret;
	struct reset_control *rst;
	unsigned i;
	u32 reg;
	u32 *max_chan;

	dev_dbg(&pdev->dev, "probe\n");

	i2s = devm_kzalloc(&pdev->dev, sizeof(*i2s), GFP_KERNEL);
	if (!i2s)
		return -ENOMEM;

	platform_set_drvdata(pdev, i2s);

	i2s->pdev = pdev;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	base = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR(base))
		return PTR_ERR(base);

	i2s->base = base;

	max_chan = dev_get_platdata(&pdev->dev);
	if (max_chan)
		i2s->max_i2s_chan = *max_chan;
	else if (of_property_read_u32(pdev->dev.of_node, "max-channels",
			&i2s->max_i2s_chan)) {
		dev_err(&pdev->dev, "No max-channels property\n");
		return -EINVAL;
	}

	i = i2s->max_i2s_chan;
	while (i & (i - 1))
		i++;
	i2s->max_i2s_chan_pow_2 = i;

	i2s->clk_sys = devm_clk_get(&pdev->dev, "sys");
	if (IS_ERR(i2s->clk_sys))
		return PTR_ERR(i2s->clk_sys);

	ret = clk_prepare_enable(i2s->clk_sys);
	if (ret)
		return ret;

	i2s->dma_data.addr = res->start + IMG_I2S_IN_RX_FIFO;
	i2s->dma_data.addr_width = 4;
	i2s->dma_data.maxburst = 1;
	i2s->active = 0;
	i2s->active_channels = 0;
	i2s->max_sample_rate = 0;
	i2s->frame_size = 64;
	i2s->format_size = 0;
	img_i2s_in_dai.capture.channels_max = i2s->max_i2s_chan * 2;

	rst = devm_reset_control_get(&pdev->dev, "rst");
	if (IS_ERR(rst)) {
		dev_dbg(&pdev->dev,
				"No top level reset found\n");
		img_i2s_in_wr_reg(i2s, IMG_I2S_IN_CTL,
				img_i2s_in_rd_reg(i2s, IMG_I2S_IN_CTL) &
				~IMG_I2S_IN_CTL_ME_MASK);
		for (i = 0; i < i2s->max_i2s_chan; i++) {
			reg = img_i2s_in_rd_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL);
			reg &= ~IMG_I2S_IN_CH_CTL_ME_MASK;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
			reg |= IMG_I2S_IN_CH_CTL_FIFO_FLUSH_MASK;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
			reg &= ~IMG_I2S_IN_CH_CTL_FIFO_FLUSH_MASK;
			img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL, reg);
		}
	} else {
		reset_control_assert(rst);
		reset_control_deassert(rst);
	}

	img_i2s_in_wr_reg(i2s, IMG_I2S_IN_CTL, 0);

	for (i = 0; i < i2s->max_i2s_chan; i++)
		img_i2s_in_wr_ch_reg(i2s, i, IMG_I2S_IN_CH_CTL,
			(4 << IMG_I2S_IN_CH_CTL_CCDEL_SHIFT) |
			IMG_I2S_IN_CH_CTL_JUST_MASK |
			IMG_I2S_IN_CH_CTL_FW_MASK);

	spin_lock_init(&i2s->lock);
	mutex_init(&i2s->freq_mutex);

	ret = devm_snd_soc_register_component(&pdev->dev, &img_i2s_in_component,
					 &img_i2s_in_dai, 1);
	if (ret)
		goto err_clk_disable;

	ret = devm_snd_dmaengine_pcm_register(&pdev->dev, NULL, 0);
	if (ret)
		goto err_clk_disable;

	dev_info(&pdev->dev, "Probe successful\n");

	return 0;

err_clk_disable:
	clk_disable_unprepare(i2s->clk_sys);
	return ret;
}


static int img_i2s_in_dev_remove(struct platform_device *pdev)
{
	struct img_i2s_in *i2s = platform_get_drvdata(pdev);

	dev_dbg(&pdev->dev, "remove\n");

	clk_disable_unprepare(i2s->clk_sys);

	return 0;
}


static const struct of_device_id img_i2s_in_of_match[] = {
	{ .compatible = "img,i2s-in"},
	{},
};
MODULE_DEVICE_TABLE(of, img_i2s_of_match);


static struct platform_driver img_i2s_in_driver = {
	.driver = {
		.name = "img-i2s-in",
		.owner = THIS_MODULE,
		.of_match_table = img_i2s_in_of_match,
	},
	.probe = img_i2s_in_probe,
	.remove = img_i2s_in_dev_remove,
};
module_platform_driver(img_i2s_in_driver);

MODULE_AUTHOR("Damien Horsley <Damien.Horsley@imgtec.com>");
MODULE_DESCRIPTION("IMG I2S_IN driver");
MODULE_LICENSE("GPL");

