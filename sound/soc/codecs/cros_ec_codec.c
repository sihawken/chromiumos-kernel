/*
 * SPDX-License-Identifier: GPL-2.0
 *
 * Copyright 2019 Google, Inc.
 *
 * ChromeOS Embedded Controller codec driver.
 *
 * This driver uses the cros-ec interface to communicate with the ChromeOS
 * EC for audio function.
 */
#define DEBUG
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/kernel.h>
#include <linux/mfd/cros_ec.h>
#include <linux/mfd/cros_ec_commands.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>
#include <sound/tlv.h>
#include <linux/io.h>
#include <linux/debugfs.h>

#include "cros_ec_codec.h"

/*
 * struct cros_ec_codec_priv - ChromeOS EC codec driver private data.
 * @dev:		Device structure used in sysfs.
 * @ec_device:		cros_ec_device structure to talk to the physical device.
 * @controls:		Aggregation of controls.
 * @num_controls:	Number of controls.
 * @dapm_widgets:	Aggregation of DAPM widgets.
 * @num_dapm_widgets:	Number of DAPM widgets.
 * @dapm_routes:	Aggregation of DAPM routes.
 * @num_dapm_routes:	Number of DAPM routes.
 * @dai_drivers:	Aggregation of DAI drivers.
 * @num_dai_drivers:	Number of DAI drivers.
 */
struct cros_ec_codec_priv {
	struct device *dev;
	struct cros_ec_device *ec_device;

	struct snd_kcontrol_new *controls;
	size_t num_controls;

	struct snd_soc_dapm_widget *dapm_widgets;
	size_t num_dapm_widgets;

	struct snd_soc_dapm_route *dapm_routes;
	size_t num_dapm_routes;

	struct snd_soc_dai_driver *dai_drivers;
	size_t num_dai_drivers;

	struct notifier_block notifier;

	/* common */
	uintptr_t ec_shm_addr;
	uint32_t ec_shm_len;

	/* for EC_CODEC_FEATURE_WOV */
	u8 *audio_shm_p;
	u8 *lang_shm_p;

	struct dentry *debug_entry;
};

static u8 buf[32768];

static int send_wov_host_command(struct cros_ec_device *ec_dev, int subcmd,
				 u8 *out, u8 *in, size_t insize)
{
	struct cros_ec_command *msg = (struct cros_ec_command *)buf;
	struct ec_param_ec_codec_wov *param =
		(struct ec_param_ec_codec_wov *)msg->data;
	int ret;

	msg->version = 0;
	msg->command = EC_CMD_EC_CODEC_WOV;
	msg->outsize = sizeof(*param);
	msg->insize = insize;

	if (out)
		memcpy(msg->data, out, sizeof(*param));
	param->cmd = subcmd;

	ret = cros_ec_cmd_xfer_status(ec_dev, msg);
	if (ret < 0)
		goto error;

	if (insize)
		memcpy(in, msg->data, insize);

error:
	return ret;
}

static void handle_get_capabilities(struct cros_ec_codec_priv *priv)
{
	struct ec_response_ec_codec_wov_get_capabilities r;

	dev_dbg(priv->dev, "%s\n", __func__);

	if (send_wov_host_command(priv->ec_device,
				  EC_CODEC_WOV_GET_CAPABILITIES,
				  NULL, (u8 *)&r, sizeof(r)) < 0) {
		dev_err(priv->dev, "failed to send_wov_host_command\n");
		return;
	}

	printk(KERN_ERR "Capabilities:\n");
	if (r.capabilities & BIT(EC_CODEC_WOV_CAP_AUDIO_SHM))
		dev_dbg(priv->dev, "EC_CODEC_WOV_CAP_AUDIO_SHM\n");
	if (r.capabilities & BIT(EC_CODEC_WOV_CAP_LANG_SHM))
		dev_dbg(priv->dev, "EC_CODEC_WOV_CAP_LANG_SHM\n");
}

static void *map_shm(struct cros_ec_codec_priv *priv, uint8_t shm_id)
{
	struct ec_param_ec_codec_wov p;
	struct ec_response_ec_codec_wov_get_shm_addr r;
	uint64_t addr;

	p.get_shm_addr_param.shm_id = shm_id;

	if (send_wov_host_command(priv->ec_device,
				  EC_CODEC_WOV_GET_SHM_ADDR,
				  (u8 *)&p, (u8 *)&r, sizeof(r)) < 0) {
		dev_err(priv->dev, "failed to send_wov_host_command\n");
		return NULL;
	}

	dev_dbg(priv->dev, "phys_addr=%16x, len=%d\n", r.phys_addr, r.len);

	switch (r.type) {
	case EC_CODEC_WOV_SHM_TYPE_SYSTEM_RAM:
		addr = r.phys_addr;
		break;
	case EC_CODEC_WOV_SHM_TYPE_EC_RAM:
		addr = r.phys_addr + priv->ec_shm_addr;
		break;
	default:
		return NULL;
	}

	return devm_ioremap_nocache(priv->dev, addr, r.len);
}

static void handle_set_lang_shm(struct cros_ec_codec_priv *priv)
{
	struct ec_param_ec_codec_wov p;

	dev_dbg(priv->dev, "%s\n", __func__);

	if (!priv->lang_shm_p) {
		priv->lang_shm_p = map_shm(priv, EC_CODEC_WOV_SHM_ID_LANG);
		if (!priv->lang_shm_p) {
			dev_err(priv->dev, "failed to map_shm\n");
			return;
		}
	}

	strcpy(priv->lang_shm_p, "Helo~");

	strcpy(p.set_lang_shm_param.name, "~Dummy");

	if (send_wov_host_command(priv->ec_device,
				  EC_CODEC_WOV_SET_LANG_SHM,
				  (u8 *)&p, NULL, 0) < 0) {
		dev_err(priv->dev, "failed to send_wov_host_command\n");
		return;
	}
}

static void handle_set_lang(struct cros_ec_codec_priv *priv)
{
	struct ec_param_ec_codec_wov p;
	struct ec_param_ec_codec_wov_set_lang *pp = &p.set_lang_param;

	dev_dbg(priv->dev, "%s\n", __func__);

	strncpy(pp->name, "++Dummy--", ARRAY_SIZE(pp->name));
	strncpy(pp->buf, "@@DeadBeef@@", ARRAY_SIZE(pp->buf));
	pp->total_len = strnlen(pp->buf, 100);
	pp->offset = 0;
	pp->len = strnlen(pp->buf, 100);
	if (send_wov_host_command(priv->ec_device,
				  EC_CODEC_WOV_SET_LANG,
				  (u8 *)&p, NULL, 0) < 0) {
		dev_err(priv->dev, "failed to send_wov_host_command\n");
		return;
	}
}

static void handle_get_lang(struct cros_ec_codec_priv *priv)
{
	struct ec_response_ec_codec_wov_get_lang r;

	dev_dbg(priv->dev, "%s\n", __func__);

	if (send_wov_host_command(priv->ec_device,
				  EC_CODEC_WOV_GET_LANG,
				  NULL, (u8 *)&r, sizeof(r)) < 0) {
		dev_err(priv->dev, "failed to send_wov_host_command\n");
		return;
	}

	dev_dbg(priv->dev, "%s\n", r.name);
}

static void handle_read_audio_shm(struct cros_ec_codec_priv *priv)
{
	struct ec_param_ec_codec_wov p;
	struct ec_response_ec_codec_wov_read_audio_shm r;
	int i;

	dev_dbg(priv->dev, "%s\n", __func__);

	if (!priv->audio_shm_p) {
		priv->audio_shm_p = map_shm(priv, EC_CODEC_WOV_SHM_ID_AUDIO);
		if (!priv->audio_shm_p) {
			dev_err(priv->dev, "failed to map_shm\n");
			return;
		}
	}

	if (send_wov_host_command(priv->ec_device,
				  EC_CODEC_WOV_READ_AUDIO_SHM,
				  (u8 *)&p, (u8 *)&r, sizeof(r)) < 0) {
		dev_err(priv->dev, "failed to send_wov_host_command\n");
		return;
	}

	dev_dbg(priv->dev, "audio data (SHM):\n");
	for (i = 0; i < r.len; ++i)
		dev_dbg(priv->dev, "[%c]\n", priv->audio_shm_p[r.offset + i]);
}

static void handle_read_audio(struct cros_ec_codec_priv *priv)
{
	struct ec_response_ec_codec_wov_read_audio r;
	int i;

	dev_dbg(priv->dev, "%s\n", __func__);

	if (send_wov_host_command(priv->ec_device,
				  EC_CODEC_WOV_READ_AUDIO,
				  NULL, (u8 *)&r, sizeof(r)) < 0) {
		dev_err(priv->dev, "failed to send_wov_host_command\n");
		return;
	}

	dev_dbg(priv->dev, "audio data:\n");
	for (i = 0; i < r.len; ++i)
		dev_dbg(priv->dev, "[%c]\n", r.buf[i]);
}

static int cros_ec_codec_debug_open(struct inode *inode, struct file *file)
{
	file->private_data = inode->i_private;

	return nonseekable_open(inode, file);
}

static ssize_t cros_ec_codec_debug_write(struct file *file,
		const char __user *userbuf, size_t count, loff_t *ppos)
{
	char buf[128];
	size_t len, i;
	struct cros_ec_codec_priv *priv = file->private_data;
	struct {
		char *cmd;
		void (*handle)(struct cros_ec_codec_priv *);
	} cmds[] = {
		{ "get_capabilities", handle_get_capabilities },
		{ "set_lang_shm", handle_set_lang_shm },
		{ "set_lang", handle_set_lang },
		{ "get_lang", handle_get_lang },
		{ "read_audio_shm", handle_read_audio_shm },
		{ "read_audio", handle_read_audio },
		{ NULL, NULL }
	};

	len = min(count, ARRAY_SIZE(buf) - 1);
	if (copy_from_user(buf, userbuf, len))
		return -EFAULT;

	buf[len] = 0;
	if (buf[len - 1] == '\n')
		buf[len - 1] = 0;

	dev_dbg(priv->dev, "%s: receive cmd [%s]\n", __func__, buf);

	for (i = 0; cmds[i].cmd; ++i) {
		if (strcmp(cmds[i].cmd, buf) == 0) {
			cmds[i].handle(priv);
			break;
		}
	}

	return count;
}

static const struct file_operations cros_ec_codec_debug_fops = {
	.open = cros_ec_codec_debug_open,
	.write = cros_ec_codec_debug_write,
};

static int send_ec_host_command(struct cros_ec_device *ec_dev, uint32_t cmd,
				uint8_t *out, size_t outsize,
				uint8_t *in, size_t insize)
{
	int ret;
	struct cros_ec_command *msg;

	msg = kmalloc(sizeof(*msg) + max(outsize, insize), GFP_KERNEL);
	if (!msg)
		return -ENOMEM;

	msg->version = 0;
	msg->command = cmd;
	msg->outsize = outsize;
	msg->insize = insize;

	if (outsize)
		memcpy(msg->data, out, outsize);

	ret = cros_ec_cmd_xfer_status(ec_dev, msg);
	if (ret < 0)
		goto error;

	if (insize)
		memcpy(in, msg->data, insize);

	ret = 0;
error:
	kfree(msg);
	return ret;
}

/* EC_CODEC_FEATURE_DMIC */
static int dmic_get_gain(struct snd_kcontrol *kcontrol,
			 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component =
		snd_soc_kcontrol_component(kcontrol);
	struct cros_ec_codec_priv *priv =
		snd_soc_component_get_drvdata(component);
	struct ec_param_ec_codec_dmic p;
	struct ec_response_ec_codec_dmic_get_gain r;
	int ret;

	p.cmd = EC_CODEC_DMIC_GET_GAIN;
	ret = send_ec_host_command(priv->ec_device, EC_CMD_EC_CODEC_DMIC,
				   (uint8_t *)&p, sizeof(p),
				   (uint8_t *)&r, sizeof(r));
	if (ret < 0)
		return ret;

	ucontrol->value.integer.value[0] = r.left;
	ucontrol->value.integer.value[1] = r.right;

	return 0;
}

static int dmic_put_gain(struct snd_kcontrol *kcontrol,
			 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component =
		snd_soc_kcontrol_component(kcontrol);
	struct cros_ec_codec_priv *priv =
		snd_soc_component_get_drvdata(component);
	struct soc_mixer_control *control =
		(struct soc_mixer_control *)kcontrol->private_data;
	int max_dmic_gain = control->max;
	int left = ucontrol->value.integer.value[0];
	int right = ucontrol->value.integer.value[1];
	struct ec_param_ec_codec_dmic p;

	if (left > max_dmic_gain || right > max_dmic_gain)
		return -EINVAL;

	dev_dbg(component->dev, "%s set mic gain to %u, %u\n",
		__func__, left, right);

	p.cmd = EC_CODEC_DMIC_SET_GAIN;
	p.set_gain_param.left = left;
	p.set_gain_param.right = right;
	return send_ec_host_command(priv->ec_device, EC_CMD_EC_CODEC_DMIC,
				    (uint8_t *)&p, sizeof(p), NULL, 0);
}

static const DECLARE_TLV_DB_SCALE(dmic_gain_tlv, 0, 100, 0);

enum {
	DMIC_CTL_GAIN = 0,
};

static struct snd_kcontrol_new dmic_controls[] = {
	[DMIC_CTL_GAIN] =
		SOC_DOUBLE_EXT_TLV("EC Mic Gain", SND_SOC_NOPM, SND_SOC_NOPM,
				   0, 0, 0, dmic_get_gain, dmic_put_gain,
				   dmic_gain_tlv),
};

/* EC_CODEC_FEATURE_I2S_RX */
static int i2s_rx_hw_params(struct snd_pcm_substream *substream,
			    struct snd_pcm_hw_params *params,
			    struct snd_soc_dai *dai)
{
	struct snd_soc_component *component = dai->component;
	struct cros_ec_codec_priv *priv =
		snd_soc_component_get_drvdata(component);
	struct ec_param_ec_codec_i2s_rx p;
	enum ec_codec_i2s_rx_sample_depth depth;
	int ret;

	if (params_rate(params) != 48000)
		return -EINVAL;

	switch (params_format(params)) {
	case SNDRV_PCM_FORMAT_S16_LE:
		depth = EC_CODEC_I2S_RX_SAMPLE_DEPTH_16;
		break;
	case SNDRV_PCM_FORMAT_S24_LE:
		depth = EC_CODEC_I2S_RX_SAMPLE_DEPTH_24;
		break;
	default:
		return -EINVAL;
	}

	dev_dbg(component->dev, "%s set depth to %u\n", __func__, depth);

	p.cmd = EC_CODEC_I2S_RX_SET_SAMPLE_DEPTH;
	p.set_sample_depth_param.depth = depth;
	ret = send_ec_host_command(priv->ec_device, EC_CMD_EC_CODEC_I2S_RX,
				   (uint8_t *)&p, sizeof(p), NULL, 0);
	if (ret < 0)
		return ret;

	dev_dbg(component->dev, "%s set bclk to %u\n", __func__,
		snd_soc_params_to_bclk(params));

	p.cmd = EC_CODEC_I2S_RX_SET_BCLK;
	p.set_bclk_param.bclk = snd_soc_params_to_bclk(params);
	return send_ec_host_command(priv->ec_device, EC_CMD_EC_CODEC_I2S_RX,
				    (uint8_t *)&p, sizeof(p), NULL, 0);
}

static int i2s_rx_set_fmt(struct snd_soc_dai *dai, unsigned int fmt)
{
	struct snd_soc_component *component = dai->component;
	struct cros_ec_codec_priv *priv =
		snd_soc_component_get_drvdata(component);
	struct ec_param_ec_codec_i2s_rx p;
	enum ec_codec_i2s_rx_config config;

	switch (fmt & SND_SOC_DAIFMT_MASTER_MASK) {
	case SND_SOC_DAIFMT_CBS_CFS:
		break;
	default:
		return -EINVAL;
	}

	switch (fmt & SND_SOC_DAIFMT_INV_MASK) {
	case SND_SOC_DAIFMT_NB_NF:
		break;
	default:
		return -EINVAL;
	}

	switch (fmt & SND_SOC_DAIFMT_FORMAT_MASK) {
	case SND_SOC_DAIFMT_I2S:
		config = EC_DAI_FMT_I2S;
		break;
	case SND_SOC_DAIFMT_RIGHT_J:
		config = EC_DAI_FMT_RIGHT_J;
		break;
	case SND_SOC_DAIFMT_LEFT_J:
		config = EC_DAI_FMT_LEFT_J;
		break;
	case SND_SOC_DAIFMT_DSP_A:
		config = EC_DAI_FMT_PCM_A;
		break;
	case SND_SOC_DAIFMT_DSP_B:
		config = EC_DAI_FMT_PCM_B;
		break;
	default:
		return -EINVAL;
	}

	dev_dbg(component->dev, "%s set format to %u\n", __func__, config);

	p.cmd = EC_CODEC_I2S_RX_SET_CONFIG;
	p.set_config_param.config = config;
	return send_ec_host_command(priv->ec_device, EC_CMD_EC_CODEC_I2S_RX,
				    (uint8_t *)&p, sizeof(p), NULL, 0);
}

static const struct snd_soc_dai_ops i2s_rx_dai_ops = {
	.hw_params = i2s_rx_hw_params,
	.set_fmt = i2s_rx_set_fmt,
};

static int i2s_rx_enable_event(struct snd_soc_dapm_widget *w,
			       struct snd_kcontrol *kcontrol, int event)
{
	struct snd_soc_component *component =
		snd_soc_dapm_to_component(w->dapm);
	struct cros_ec_codec_priv *priv =
		snd_soc_component_get_drvdata(component);
	struct ec_param_ec_codec_i2s_rx p;
	int enable;

	switch (event) {
	case SND_SOC_DAPM_PRE_PMU:
		dev_dbg(component->dev,
			"%s got SND_SOC_DAPM_PRE_PMU event\n", __func__);
		enable = 1;
		break;
	case SND_SOC_DAPM_PRE_PMD:
		dev_dbg(component->dev,
			"%s got SND_SOC_DAPM_PRE_PMD event\n", __func__);
		enable = 0;
		break;
	default:
		return 0;
	}

	dev_dbg(component->dev, "%s set i2s rx to %u\n", __func__, enable);

	p.cmd = EC_CODEC_I2S_RX_ENABLE;
	p.enable_param.enable = enable;
	return send_ec_host_command(priv->ec_device, EC_CMD_EC_CODEC_I2S_RX,
				    (uint8_t *)&p, sizeof(p), NULL, 0);
}

static struct snd_soc_dapm_widget i2s_rx_dapm_widgets[] = {
	SND_SOC_DAPM_INPUT("DMIC"),

	SND_SOC_DAPM_SUPPLY("I2S RX Enable", SND_SOC_NOPM,
			    0, 0, i2s_rx_enable_event,
			    SND_SOC_DAPM_PRE_PMU | SND_SOC_DAPM_PRE_PMD),

	SND_SOC_DAPM_AIF_OUT("I2S RX", "I2S Capture", 0, SND_SOC_NOPM, 0, 0),
};

static struct snd_soc_dapm_route i2s_rx_dapm_routes[] = {
	{"I2S RX", NULL, "DMIC"},
	{"I2S RX", NULL, "I2S RX Enable"},
};

struct snd_soc_dai_driver i2s_rx_dai_drivers[] = {
	{
		.name = "EC Codec I2S RX",
		.capture = {
			.stream_name = "I2S Capture",
			.channels_min = 2,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_48000,
			.formats = SNDRV_PCM_FMTBIT_S16_LE |
				   SNDRV_PCM_FMTBIT_S24_LE,
		},
		.ops = &i2s_rx_dai_ops,
	},
};


/* EC_CODEC_FEATURE_WOV */
static struct snd_soc_dai_driver wov_dai_drivers[] = {
	{
		.name = "EC Codec WoV",
		.id = EC_CODEC_DAI_WOV,
		.capture = {
			.stream_name = "WoV Capture",
			.channels_min = 1,
			.channels_max = 1,
			.rates = SNDRV_PCM_RATE_16000,
			.formats = SNDRV_PCM_FMTBIT_S16_LE,
		},
	},
};

static int cros_ec_codec_host_event(struct notifier_block *nb,
		unsigned long queued_during_suspend, void *notify)
{
	struct cros_ec_codec_priv *priv;
	u32 host_event;

	priv = container_of(nb, struct cros_ec_codec_priv, notifier);
	host_event = cros_ec_get_host_event(priv->ec_device);
	if (host_event & EC_HOST_EVENT_MASK(EC_HOST_EVENT_WOV)) {
		return NOTIFY_OK;
	} else {
		return NOTIFY_DONE;
	}
}

static const struct {
	uint32_t feature;
	struct snd_kcontrol_new *controls;
	size_t num_controls;
	struct snd_soc_dapm_widget *dapm_widgets;
	size_t num_dapm_widgets;
	struct snd_soc_dapm_route *dapm_routes;
	size_t num_dapm_routes;
	struct snd_soc_dai_driver *dai_drivers;
	size_t num_dai_drivers;
} feature_table[] = {
	{
		.feature = EC_CODEC_FEATURE_DMIC,
		.controls = dmic_controls,
		.num_controls = ARRAY_SIZE(dmic_controls),
	},
	{
		.feature = EC_CODEC_FEATURE_I2S_RX,
		.dapm_widgets = i2s_rx_dapm_widgets,
		.num_dapm_widgets = ARRAY_SIZE(i2s_rx_dapm_widgets),
		.dapm_routes = i2s_rx_dapm_routes,
		.num_dapm_routes = ARRAY_SIZE(i2s_rx_dapm_routes),
		.dai_drivers = i2s_rx_dai_drivers,
		.num_dai_drivers = ARRAY_SIZE(i2s_rx_dai_drivers),
	},
	{
		.feature = EC_CODEC_FEATURE_WOV,
		.dai_drivers = wov_dai_drivers,
		.num_dai_drivers = ARRAY_SIZE(wov_dai_drivers),
	},
};

static int parse_features(struct cros_ec_codec_priv *priv)
{
	struct device *dev = priv->dev;
	uint32_t features;
	int i, val, ret;

	if (device_property_read_u32(dev, "features", &features) < 0) {
		dev_err(dev, "Failed to read 'features'\n");
		return -EINVAL;
	}

	dev_dbg(dev, "features = %x\n", features);

	priv->num_controls = 0;
	priv->num_dapm_widgets = 0;
	priv->num_dapm_routes = 0;
	priv->num_dai_drivers = 0;

	if (features & EC_CODEC_FEATURE_DMIC) {
		struct soc_mixer_control *control;

		ret = device_property_read_u32(dev, "max-dmic-gain", &val);
		if (ret) {
			dev_err(dev, "Failed to read 'max-dmic-gain'\n");
			return ret;
		}

		control = (struct soc_mixer_control *)
				dmic_controls[DMIC_CTL_GAIN].private_value;
		control->max = val;
		control->platform_max = val;
	}

	for (i = 0; i < ARRAY_SIZE(feature_table); ++i) {
		if (!(features & feature_table[i].feature))
			continue;

		priv->num_controls += feature_table[i].num_controls;
		priv->num_dapm_widgets += feature_table[i].num_dapm_widgets;
		priv->num_dapm_routes += feature_table[i].num_dapm_routes;
		priv->num_dai_drivers += feature_table[i].num_dai_drivers;
	}

	dev_dbg(dev, "num of controls: %zd\n", priv->num_controls);
	dev_dbg(dev, "num of dapm widgets: %zd\n", priv->num_dapm_widgets);
	dev_dbg(dev, "num of dapm routes: %zd\n", priv->num_dapm_routes);
	dev_dbg(dev, "num of dai drivers: %zd\n", priv->num_dai_drivers);

	if (!priv->num_dai_drivers)
		return 0;

	priv->controls = devm_kcalloc(dev, priv->num_controls,
				      sizeof(struct snd_kcontrol_new),
				      GFP_KERNEL);
	if (!priv->controls)
		return -ENOMEM;

	priv->dapm_widgets = devm_kcalloc(dev, priv->num_dapm_widgets,
					  sizeof(struct snd_soc_dapm_widget),
					  GFP_KERNEL);
	if (!priv->dapm_widgets)
		return -ENOMEM;

	priv->dapm_routes = devm_kcalloc(dev, priv->num_dapm_routes,
					 sizeof(struct snd_soc_dapm_route),
					 GFP_KERNEL);
	if (!priv->dapm_routes)
		return -ENOMEM;

	priv->dai_drivers = devm_kcalloc(dev, priv->num_dai_drivers,
					 sizeof(struct snd_soc_dai_driver),
					 GFP_KERNEL);
	if (!priv->dai_drivers)
		return -ENOMEM;

	priv->num_controls = 0;
	priv->num_dapm_widgets = 0;
	priv->num_dapm_routes = 0;
	priv->num_dai_drivers = 0;

	for (i = 0; i < ARRAY_SIZE(feature_table); ++i) {
		if (!(features & feature_table[i].feature))
			continue;

		memcpy(&priv->controls[priv->num_controls],
		       feature_table[i].controls,
		       feature_table[i].num_controls *
		       sizeof(struct snd_kcontrol_new));
		priv->num_controls += feature_table[i].num_controls;

		memcpy(&priv->dapm_widgets[priv->num_dapm_widgets],
		       feature_table[i].dapm_widgets,
		       feature_table[i].num_dapm_widgets *
		       sizeof(struct snd_soc_dapm_widget));
		priv->num_dapm_widgets += feature_table[i].num_dapm_widgets;

		memcpy(&priv->dapm_routes[priv->num_dapm_routes],
		       feature_table[i].dapm_routes,
		       feature_table[i].num_dapm_routes *
		       sizeof(struct snd_soc_dapm_route));
		priv->num_dapm_routes += feature_table[i].num_dapm_routes;

		memcpy(&priv->dai_drivers[priv->num_dai_drivers],
		       feature_table[i].dai_drivers,
		       feature_table[i].num_dai_drivers *
		       sizeof(struct snd_soc_dai_driver));
		priv->num_dai_drivers += feature_table[i].num_dai_drivers;
	}

	return 0;
}

static int cros_ec_codec_platform_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct cros_ec_device *ec_device = dev_get_drvdata(pdev->dev.parent);
	struct cros_ec_codec_priv *priv;
	uint32_t val[2];
	int ret;
	struct snd_soc_component_driver component_driver = {0};

	priv = devm_kzalloc(dev, sizeof(struct cros_ec_codec_priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->dev = dev;
	priv->ec_device = ec_device;

	priv->notifier.notifier_call = cros_ec_codec_host_event;
	ret = blocking_notifier_chain_register(&ec_device->event_notifier,
					       &priv->notifier);
	if (ret) {
		dev_err(dev, "Failed to register notifier\n");
		return ret;
	}

	if (device_property_read_u32_array(dev, "ec-shm", val, 2) == 0) {
		priv->ec_shm_addr = (uintptr_t)val[0];
		priv->ec_shm_len = val[1];
	}

	ret = parse_features(priv);
	if (ret) {
		dev_err(dev, "Failed to parse features\n");
		return ret;
	}

	platform_set_drvdata(pdev, priv);

	priv->debug_entry = debugfs_create_file("ec_codec", 0644, NULL, priv,
						&cros_ec_codec_debug_fops);
	if (!priv->debug_entry)
		dev_warn(dev, "Failed to create debugfs");

	component_driver.controls = priv->controls;
	component_driver.num_controls = priv->num_controls;
	component_driver.dapm_widgets = priv->dapm_widgets;
	component_driver.num_dapm_widgets = priv->num_dapm_widgets;
	component_driver.dapm_routes = priv->dapm_routes;
	component_driver.num_dapm_routes = priv->num_dapm_routes;

	return snd_soc_register_component(dev, &component_driver,
					  priv->dai_drivers,
					  priv->num_dai_drivers);
}

static int cros_ec_codec_platform_remove(struct platform_device *pdev)
{
	struct cros_ec_codec_priv *priv = platform_get_drvdata(pdev);

	if (priv->debug_entry)
		debugfs_remove(priv->debug_entry);

	return 0;
}

#ifdef CONFIG_OF
static const struct of_device_id cros_ec_codec_of_match[] = {
	{ .compatible = "google,cros-ec-codec" },
	{},
};
MODULE_DEVICE_TABLE(of, cros_ec_codec_of_match);
#endif

static struct platform_driver cros_ec_codec_platform_driver = {
	.driver = {
		.name = "cros-ec-codec",
		.of_match_table = of_match_ptr(cros_ec_codec_of_match),
	},
	.probe = cros_ec_codec_platform_probe,
	.remove = cros_ec_codec_platform_remove,
};

module_platform_driver(cros_ec_codec_platform_driver);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("ChromeOS EC codec driver");
MODULE_AUTHOR("Cheng-Yi Chiang <cychiang@chromium.org>");
MODULE_ALIAS("platform:cros-ec-codec");
