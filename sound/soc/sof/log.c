// SPDX-License-Identifier: (GPL-2.0 OR BSD-3-Clause)
//
// This file is provided under a dual BSD/GPLv2 license.  When using or
// redistributing this file, you may do so under either license.
//
// Copyright(c) 2018 Intel Corporation. All rights reserved.
//
// Author: Liam Girdwood <liam.r.girdwood@linux.intel.com>
//
// Generic IPC layer that can work over MMIO and SPI/I2C. PHY layer provided
// by platform driver code.
//

#define DEBUG
#include <linux/mutex.h>
#include <linux/types.h>

#include "sof-priv.h"

#define DEBUG_BUF_SIZE 512
static char ipc_cmd_output_buf[DEBUG_BUF_SIZE];

/* dai.h */
struct sof_dai_fmts_map {
	u32 fmt;
	u32 mask;
	const char *name;
};

static const struct sof_dai_fmts_map dai_fmts_map[] = {
	{SOF_DAI_FMT_I2S, SOF_DAI_FMT_FORMAT_MASK, "I2S"},
	{SOF_DAI_FMT_RIGHT_J, SOF_DAI_FMT_FORMAT_MASK, "RIGHT_J"},
	{SOF_DAI_FMT_LEFT_J, SOF_DAI_FMT_FORMAT_MASK, "LEFT_J"},
	{SOF_DAI_FMT_DSP_A, SOF_DAI_FMT_FORMAT_MASK, "DSP_A"},
	{SOF_DAI_FMT_DSP_B, SOF_DAI_FMT_FORMAT_MASK, "DSP_B"},
	{SOF_DAI_FMT_PDM, SOF_DAI_FMT_FORMAT_MASK, "PDM"},

	{SOF_DAI_FMT_CONT, SOF_DAI_FMT_CLOCK_MASK, "CONT"},
	{SOF_DAI_FMT_GATED, SOF_DAI_FMT_CLOCK_MASK, "GATED"},

	{SOF_DAI_FMT_NB_NF, SOF_DAI_FMT_INV_MASK, "NB_NF"},
	{SOF_DAI_FMT_NB_IF, SOF_DAI_FMT_INV_MASK, "NB_IF"},
	{SOF_DAI_FMT_IB_NF, SOF_DAI_FMT_INV_MASK, "IB_NF"},
	{SOF_DAI_FMT_IB_IF, SOF_DAI_FMT_INV_MASK, "IB_IF"},

	{SOF_DAI_FMT_CBM_CFM, SOF_DAI_FMT_MASTER_MASK, "CBM_CFM"},
	{SOF_DAI_FMT_CBS_CFM, SOF_DAI_FMT_MASTER_MASK, "CBS_CFM"},
	{SOF_DAI_FMT_CBM_CFS, SOF_DAI_FMT_MASTER_MASK, "CBM_CFS"},
	{SOF_DAI_FMT_CBS_CFS, SOF_DAI_FMT_MASTER_MASK, "CBS_CFS"},
};

static int print_sof_dai_fmts(char *buf, size_t size, u32 fmts)
{
	int i, count = 0;

	for (i = 0; i < ARRAY_SIZE(dai_fmts_map); i++) {
		if ((fmts & dai_fmts_map[i].mask) == dai_fmts_map[i].fmt)
			count += snprintf(buf + count, size - count, " %s", dai_fmts_map[i].name);
	}

	return count;
}

struct sof_ipc_dai_type_map {
	enum sof_ipc_dai_type type;
	const char *name;
};

static const struct sof_ipc_dai_type_map ipc_dai_type_map[] = {
	{SOF_DAI_INTEL_NONE, "NONE"},
	{SOF_DAI_INTEL_SSP, "SSP"},
	{SOF_DAI_INTEL_DMIC, "DMIC"},
	{SOF_DAI_INTEL_HDA, "HDA"},
	{SOF_DAI_INTEL_SOUNDWIRE, "SOUNDWIRE"},
};

const char *get_sof_ipc_dai_type_name(enum sof_ipc_dai_type type)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(ipc_dai_type_map); i++) {
		if (type == ipc_dai_type_map[i].type)
			return ipc_dai_type_map[i].name;
	}

	return NULL;
}

/* stream.h */
struct sof_rates_map {
	u32 rate;
	const char *name;
};

static const struct sof_rates_map rates_map[] = {
	{SOF_RATE_8000, "8000"},
	{SOF_RATE_11025, "11025"},
	{SOF_RATE_12000, "12000"},
	{SOF_RATE_16000, "16000"},
	{SOF_RATE_22050, "22050"},
	{SOF_RATE_24000, "24000"},
	{SOF_RATE_32000, "32000"},
	{SOF_RATE_44100, "44100"},
	{SOF_RATE_48000, "48000"},
	{SOF_RATE_64000, "64000"},
	{SOF_RATE_88200, "88200"},
	{SOF_RATE_96000, "96000"},
	{SOF_RATE_176400, "176400"},
	{SOF_RATE_192000, "192000"},
};

static int print_sof_rates(char *buf, size_t size, u32 rates)
{
	int i, count = 0;

	for (i = 0; i < ARRAY_SIZE(rates_map); i++) {
		if (rates & rates_map[i].rate)
			count += snprintf(buf + count, size - count, " %s", rates_map[i].name);
	}

	return count;
}

struct sof_ipc_frame_map {
	enum sof_ipc_frame frame;
	const char *name;
};

static const struct sof_ipc_frame_map ipc_frame_map[] = {
	{SOF_IPC_FRAME_S16_LE, "S16_LE"},
	{SOF_IPC_FRAME_S24_4LE, "S24_4LE"},
	{SOF_IPC_FRAME_S32_LE, "S32_LE"},
	{SOF_IPC_FRAME_FLOAT, "FLOAT"},
};

const char *get_sof_ipc_frame_name(enum sof_ipc_frame frame)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(ipc_frame_map); i++) {
		if (frame == ipc_frame_map[i].frame)
			return ipc_frame_map[i].name;
	}

	return NULL;
}

struct sof_ipc_buffer_format_map {
	enum sof_ipc_buffer_format format;
	const char *name;
};

static const struct sof_ipc_buffer_format_map ipc_buffer_format_map[] = {
	{SOF_IPC_BUFFER_INTERLEAVED, "INTERLEAVED"},
	{SOF_IPC_BUFFER_NONINTERLEAVED, "NONINTERLEAVED"},
};

const char *get_sof_ipc_buffer_format_name(enum sof_ipc_buffer_format format)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(ipc_buffer_format_map); i++) {
		if (format == ipc_buffer_format_map[i].format)
			return ipc_buffer_format_map[i].name;
	}

	return NULL;
}

struct sof_ipc_stream_direction_map {
	enum sof_ipc_stream_direction dir;
	const char *name;
};

static const struct sof_ipc_stream_direction_map ipc_stream_direction_map[] = {
	{SOF_IPC_STREAM_PLAYBACK, "PLAYBACK"},
	{SOF_IPC_STREAM_CAPTURE, "CAPTURE"},
};

const char *get_sof_ipc_stream_direction_name(enum sof_ipc_stream_direction dir)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(ipc_stream_direction_map); i++) {
		if (dir == ipc_stream_direction_map[i].dir)
			return ipc_stream_direction_map[i].name;
	}

	return NULL;
}

/* topology.h */
struct sof_comp_type_map {
	enum sof_comp_type type;
	const char *name;
};

static const struct sof_comp_type_map comp_type_map[] = {
	{SOF_COMP_NONE, "NONE"},
	{SOF_COMP_HOST, "HOST"},
	{SOF_COMP_DAI, "DAI"},
	{SOF_COMP_SG_HOST, "SG_HOST"},
	{SOF_COMP_SG_DAI, "SG_DAI"},
	{SOF_COMP_VOLUME, "VOLUME"},
	{SOF_COMP_MIXER, "MIXER"},
	{SOF_COMP_MUX, "MUX"},
	{SOF_COMP_SRC, "SRC"},
	{SOF_COMP_SPLITTER, "SPLITTER"},
	{SOF_COMP_TONE, "TONE"},
	{SOF_COMP_SWITCH, "SWITCH"},
	{SOF_COMP_BUFFER, "BUFFER"},
	{SOF_COMP_EQ_IIR, "EQ_IIR"},
	{SOF_COMP_EQ_FIR, "EQ_FIR"},
	{SOF_COMP_KEYWORD_DETECT, "KEYWORD_DETECT"},
	{SOF_COMP_KPB, "KPB"},
	{SOF_COMP_SELECTOR, "SELECTOR"},
	{SOF_COMP_DEMUX, "DEMUX"},
	{SOF_COMP_FILEREAD, "FILEREAD"},
	{SOF_COMP_FILEWRITE, "FILEWRITE"},
};

const char *get_sof_comp_type_name(enum sof_comp_type type)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(comp_type_map); i++) {
		if (type == comp_type_map[i].type)
			return comp_type_map[i].name;
	}

	return NULL;
}

struct sof_xrun_actions_map {
	u32 action;
	const char *name;
};

static const struct sof_xrun_actions_map xrun_actions_map[] = {
	{SOF_XRUN_STOP, "STOP"},
	{SOF_XRUN_UNDER_ZERO, "UNDER_ZERO"},
	{SOF_XRUN_OVER_NULL, "OVER_NULL"},
};

static int print_sof_xrun_actions(char *buf, size_t size, u32 actions)
{
	int i, count = 0;

	for (i = 0; i < ARRAY_SIZE(xrun_actions_map); i++) {
		if (actions & xrun_actions_map[i].action)
			count += snprintf(buf + count, size - count, " %s", xrun_actions_map[i].name);
	}

	return count;
}

struct sof_mem_caps_map {
	u32 cap;
	const char *name;
};

static const struct sof_mem_caps_map mem_caps_map[] = {
	{SOF_MEM_CAPS_RAM, "RAM"},
	{SOF_MEM_CAPS_ROM, "ROM"},
	{SOF_MEM_CAPS_EXT, "EXT"},
	{SOF_MEM_CAPS_LP, "LP"},
	{SOF_MEM_CAPS_HP, "HP"},
	{SOF_MEM_CAPS_DMA, "DMA"},
	{SOF_MEM_CAPS_CACHE, "CACHE"},
	{SOF_MEM_CAPS_EXEC, "EXEC"},
};

static int print_sof_mem_caps(char *buf, size_t size, u32 caps)
{
	int i, count = 0;

	for (i = 0; i < ARRAY_SIZE(mem_caps_map); i++) {
		if (caps & mem_caps_map[i].cap)
			count += snprintf(buf + count, size - count, " %s", mem_caps_map[i].name);
	}

	return count;
}

struct sof_volume_ramp_map {
	enum sof_volume_ramp ramp;
	const char *name;
};

static const struct sof_volume_ramp_map volume_ramp_map[] = {
	{SOF_VOLUME_LINEAR, "LINEAR"},
	{SOF_VOLUME_LOG, "LOG"},
	{SOF_VOLUME_LINEAR_ZC, "LINEAR_ZC"},
	{SOF_VOLUME_LOG_ZC, "LOG_ZC"},
};

const char *get_sof_volume_ramp_name(enum sof_volume_ramp ramp)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(volume_ramp_map); i++) {
		if (ramp == volume_ramp_map[i].ramp)
			return volume_ramp_map[i].name;
	}

	return NULL;
}

struct sof_ipc_process_type_map {
	enum sof_ipc_process_type type;
	const char *name;
};

static const struct sof_ipc_process_type_map ipc_process_type_map[] = {
	{SOF_PROCESS_NONE, "NONE"},
	{SOF_PROCESS_EQFIR, "EQFIR"},
	{SOF_PROCESS_EQIIR, "EQIIR"},
	{SOF_PROCESS_KEYWORD_DETECT, "KEYWORD_DETECT"},
	{SOF_PROCESS_KPB, "KPB"},
	{SOF_PROCESS_CHAN_SELECTOR, "CHAN_SELECTOR"},
	{SOF_PROCESS_MUX, "MUX"},
	{SOF_PROCESS_DEMUX, "DEMUX"},
};

const char *get_sof_ipc_process_type_name(enum sof_ipc_process_type type)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(ipc_process_type_map); i++) {
		if (type == ipc_process_type_map[i].type)
			return ipc_process_type_map[i].name;
	}

	return NULL;
}

struct sof_ipc_pipe_sched_time_domain_map {
	enum sof_ipc_pipe_sched_time_domain domain;
	const char *name;
};

static const struct sof_ipc_pipe_sched_time_domain_map ipc_pipe_sched_time_domain_map[] = {
	{SOF_TIME_DOMAIN_DMA, "DMA"},
	{SOF_TIME_DOMAIN_TIMER, "TIMER"},
};

const char *get_sof_ipc_pipe_sched_time_domain_name(enum sof_ipc_pipe_sched_time_domain domain)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(ipc_pipe_sched_time_domain_map); i++) {
		if (domain == ipc_pipe_sched_time_domain_map[i].domain)
			return ipc_pipe_sched_time_domain_map[i].name;
	}

	return NULL;
}

struct sof_ipc_cmd_map {
	uint32_t cmd;
	const char *name;
};

static const struct sof_ipc_cmd_map ipc_tplg_cmd_map[] = {
	{SOF_IPC_TPLG_COMP_NEW, "TPLG_COMP_NEW"},
	{SOF_IPC_TPLG_COMP_FREE, "TPLG_COMP_FREE"},
	{SOF_IPC_TPLG_COMP_CONNECT, "TPLG_COMP_CONNECT"},
	{SOF_IPC_TPLG_PIPE_NEW, "TPLG_PIPE_NEW"},
	{SOF_IPC_TPLG_PIPE_FREE, "TPLG_PIPE_FREE"},
	{SOF_IPC_TPLG_PIPE_CONNECT, "TPLG_PIPE_CONNECT"},
	{SOF_IPC_TPLG_PIPE_COMPLETE, "TPLG_PIPE_COMPLETE"},
	{SOF_IPC_TPLG_BUFFER_NEW, "TPLG_BUFFER_NEW"},
	{SOF_IPC_TPLG_BUFFER_FREE, "TPLG_BUFFER_FREE"},
};

static const struct sof_ipc_cmd_map ipc_pm_cmd_map[] = {
	{SOF_IPC_PM_CTX_SAVE, "PM_CTX_SAVE"},
	{SOF_IPC_PM_CTX_RESTORE, "PM_CTX_RESTORE"},
	{SOF_IPC_PM_CTX_SIZE, "PM_CTX_SIZE"},
	{SOF_IPC_PM_CLK_SET, "PM_CLK_SET"},
	{SOF_IPC_PM_CLK_GET, "PM_CLK_GET"},
	{SOF_IPC_PM_CLK_REQ, "PM_CLK_REQ"},
	{SOF_IPC_PM_CORE_ENABLE, "PM_CORE_ENABLE"},
};

static const struct sof_ipc_cmd_map ipc_comp_cmd_map[] = {
	{SOF_IPC_COMP_SET_VALUE, "COMP_SET_VALUE"},
	{SOF_IPC_COMP_GET_VALUE, "COMP_GET_VALUE"},
	{SOF_IPC_COMP_SET_DATA, "COMP_SET_DATA"},
	{SOF_IPC_COMP_GET_DATA, "COMP_GET_DATA"},
	{SOF_IPC_COMP_NOTIFICATION, "COMP_NOTIFICATION"},
};

static const struct sof_ipc_cmd_map ipc_stream_cmd_map[] = {
	{SOF_IPC_STREAM_PCM_PARAMS, "STREAM_PCM_PARAMS"},
	{SOF_IPC_STREAM_PCM_PARAMS_REPLY, "STREAM_PCM_PARAMS_REPLY"},
	{SOF_IPC_STREAM_PCM_FREE, "STREAM_PCM_FREE"},
	{SOF_IPC_STREAM_TRIG_START, "STREAM_TRIG_START"},
	{SOF_IPC_STREAM_TRIG_STOP, "STREAM_TRIG_STOP"},
	{SOF_IPC_STREAM_TRIG_PAUSE, "STREAM_TRIG_PAUSE"},
	{SOF_IPC_STREAM_TRIG_RELEASE, "STREAM_TRIG_RELEASE"},
	{SOF_IPC_STREAM_TRIG_DRAIN, "STREAM_TRIG_DRAIN"},
	{SOF_IPC_STREAM_TRIG_XRUN, "STREAM_TRIG_XRUN"},
	{SOF_IPC_STREAM_POSITION, "STREAM_POSITION"},
	{SOF_IPC_STREAM_VORBIS_PARAMS, "STREAM_VORBIS_PARAMS"},
	{SOF_IPC_STREAM_VORBIS_FREE, "STREAM_VORBIS_FREE"},
};

static const char *ipc_fw_ready_cmd = "FW_READY";

static const struct sof_ipc_cmd_map ipc_dai_cmd_map[] = {
	{SOF_IPC_DAI_CONFIG, "DAI_CONFIG"},
	{SOF_IPC_DAI_LOOPBACK, "DAI_LOOPBACK"},
};

static const struct sof_ipc_cmd_map ipc_trace_cmd_map[] = {
	{SOF_IPC_TRACE_DMA_PARAMS, "TRACE_DMA_PARAMS"},
	{SOF_IPC_TRACE_DMA_POSITION, "TRACE_DMA_POSITION"},
	{SOF_IPC_TRACE_DMA_PARAMS_EXT, "TRACE_DMA_PARAMS_EXT"},
};

const char *get_sof_ipc_cmd_name(uint32_t cmd)
{
	const struct sof_ipc_cmd_map *map;
	int count = 0, i;

	switch (cmd & SOF_GLB_TYPE_MASK) {
	case SOF_IPC_GLB_REPLY:
		break;
	case SOF_IPC_GLB_COMPOUND:
		break;
	case SOF_IPC_GLB_TPLG_MSG:
		map = ipc_tplg_cmd_map;
		count = ARRAY_SIZE(ipc_tplg_cmd_map);
		break;
	case SOF_IPC_GLB_PM_MSG:
		map = ipc_pm_cmd_map;
		count = ARRAY_SIZE(ipc_pm_cmd_map);
		break;
	case SOF_IPC_GLB_COMP_MSG:
		map = ipc_comp_cmd_map;
		count = ARRAY_SIZE(ipc_comp_cmd_map);
		break;
	case SOF_IPC_GLB_STREAM_MSG:
		map = ipc_stream_cmd_map;
		count = ARRAY_SIZE(ipc_stream_cmd_map);
		break;
	case SOF_IPC_FW_READY:
		return ipc_fw_ready_cmd; /* no command */
	case SOF_IPC_GLB_DAI_MSG:
		map = ipc_dai_cmd_map;
		count = ARRAY_SIZE(ipc_dai_cmd_map);
		break;
	case SOF_IPC_GLB_TRACE_MSG:
		map = ipc_trace_cmd_map;
		count = ARRAY_SIZE(ipc_trace_cmd_map);
		break;
	case SOF_IPC_GLB_GDB_DEBUG:
		break;
	case SOF_IPC_GLB_TEST_MSG:
		break;
	default:
		break;
	}

	for (i = 0; i < count; i++) {
		if ((cmd & SOF_CMD_TYPE_MASK) == map[i].cmd)
			return map[i].name;
	}

	return NULL;
}

static int sof_dbg_comp(char *buf, size_t size, struct sof_ipc_comp *comp)
{
	int count;

	count = snprintf(buf, size, " comp: id %u type %s pipeline_id %u", comp->id,
			 get_sof_comp_type_name(comp->type), comp->pipeline_id);

	return count;
}

static int sof_dbg_comp_config(char *buf, size_t size, struct sof_ipc_comp_config *config)
{
	int count;

	count = snprintf(buf, size, " cfg: periods_sink %u periods_source %u frame_fmt %s xrun_action 0x%x",
			config->periods_sink, config->periods_source, get_sof_ipc_frame_name(config->frame_fmt),
			config->xrun_action);
	count += print_sof_xrun_actions(buf + count, DEBUG_BUF_SIZE - count, config->xrun_action);

	return count;
}

static void ipc_log_msg_tplg_msg(struct snd_sof_dev *sdev, char *buf, int count, uint32_t cmd, void *msg_data)
{
	struct sof_ipc_comp *comp;
	struct sof_ipc_comp_host *host;
	struct sof_ipc_comp_dai *dai;
	struct sof_ipc_comp_volume *volume;
	struct sof_ipc_comp_mixer *mixer;
	struct sof_ipc_comp_mux *mux;
	struct sof_ipc_comp_src *src;
	struct sof_ipc_comp_tone *tone;
	struct sof_ipc_comp_process *process;
	struct sof_ipc_free *free;
	struct sof_ipc_pipe_comp_connect *connect;
	struct sof_ipc_pipe_new *new;
	struct sof_ipc_pipe_ready *ready;
	struct sof_ipc_buffer *buffer;

	switch (cmd & SOF_CMD_TYPE_MASK) {
	case SOF_IPC_TPLG_COMP_NEW:
		comp = (struct sof_ipc_comp *)msg_data;

		switch (comp->type) {
		case SOF_COMP_HOST:
			host = (struct sof_ipc_comp_host *)msg_data;

			count += sof_dbg_comp(buf + count, DEBUG_BUF_SIZE - count, &host->comp);
			count += sof_dbg_comp_config(buf + count, DEBUG_BUF_SIZE - count, &host->config);
			snprintf(buf + count, DEBUG_BUF_SIZE - count, " host: direction %s no_irq %u dmac_config %u",
				 get_sof_ipc_stream_direction_name(host->direction),
				 host->no_irq, host->dmac_config);
			break;
		case SOF_COMP_DAI:
			dai = (struct sof_ipc_comp_dai *)msg_data;

			count += sof_dbg_comp(buf + count, DEBUG_BUF_SIZE - count, &dai->comp);
			count += sof_dbg_comp_config(buf + count, DEBUG_BUF_SIZE - count, &dai->config);
			snprintf(buf + count, DEBUG_BUF_SIZE - count, " dai: direction %s dai_index %u type %s",
				 get_sof_ipc_stream_direction_name(dai->direction),
				 dai->dai_index, get_sof_ipc_dai_type_name(dai->type));
			break;
		case SOF_COMP_VOLUME:
			volume = (struct sof_ipc_comp_volume *)msg_data;

			count += sof_dbg_comp(buf + count, DEBUG_BUF_SIZE - count, &volume->comp);
			count += sof_dbg_comp_config(buf + count, DEBUG_BUF_SIZE - count, &volume->config);
			snprintf(buf + count, DEBUG_BUF_SIZE - count, " volume: channels %u min_value %u max_value %u ramp %s initial_ramp %u",
				 volume->channels, volume->min_value, volume->max_value,
				 get_sof_volume_ramp_name(volume->ramp), volume->initial_ramp);
			break;
		case SOF_COMP_MIXER:
			mixer = (struct sof_ipc_comp_mixer *)msg_data;

			count += sof_dbg_comp(buf + count, DEBUG_BUF_SIZE - count, &mixer->comp);
			count += sof_dbg_comp_config(buf + count, DEBUG_BUF_SIZE - count, &mixer->config);
			break;
		case SOF_COMP_MUX:
			mux = (struct sof_ipc_comp_mux *)msg_data;

			count += sof_dbg_comp(buf + count, DEBUG_BUF_SIZE - count, &mux->comp);
			count += sof_dbg_comp_config(buf + count, DEBUG_BUF_SIZE - count, &mux->config);

			if (mux->comp.hdr.size > sizeof(struct sof_ipc_comp_mux)) {
				/* It's a process */
				process = (struct sof_ipc_comp_process *)msg_data;
				snprintf(buf + count, DEBUG_BUF_SIZE - count, " process: size %u type %s",
					 process->size, get_sof_ipc_process_type_name(process->type));
			}
			break;
		case SOF_COMP_SRC:
			src = (struct sof_ipc_comp_src *)msg_data;

			count += sof_dbg_comp(buf + count, DEBUG_BUF_SIZE - count, &src->comp);
			count += sof_dbg_comp_config(buf + count, DEBUG_BUF_SIZE - count, &src->config);
			count += snprintf(buf + count, DEBUG_BUF_SIZE - count, " src: source_rate %u sink_rate %u rate_mask 0x%x",
					  src->source_rate, src->sink_rate, src->rate_mask);
			count += print_sof_rates(buf + count, DEBUG_BUF_SIZE - count, src->rate_mask);
			break;
		case SOF_COMP_TONE:
			tone = (struct sof_ipc_comp_tone *)msg_data;

			count += sof_dbg_comp(buf + count, DEBUG_BUF_SIZE - count, &tone->comp);
			count += sof_dbg_comp_config(buf + count, DEBUG_BUF_SIZE - count, &tone->config);
			snprintf(buf + count, DEBUG_BUF_SIZE - count, " tone: sample_rate %u frequency %u amplitude %u freq_mult %u ampl_mult %u length %u period %u repeats %u ramp_step %u",
				 tone->sample_rate, tone->frequency, tone->amplitude,
				 tone->freq_mult, tone->ampl_mult, tone->length,
				 tone->period, tone->repeats, tone->ramp_step);
			break;
		case SOF_COMP_EQ_IIR:
		case SOF_COMP_EQ_FIR:
		case SOF_COMP_KEYWORD_DETECT:
		case SOF_COMP_KPB:
		case SOF_COMP_SELECTOR:
		/*case SOF_COMP_MUX:*/
		case SOF_COMP_DEMUX:
			process = (struct sof_ipc_comp_process *)msg_data;

			count += sof_dbg_comp(buf + count, DEBUG_BUF_SIZE - count, &process->comp);
			count += sof_dbg_comp_config(buf + count, DEBUG_BUF_SIZE - count, &process->config);
			snprintf(buf + count, DEBUG_BUF_SIZE - count, " process: size %u type %s",
				 process->size, get_sof_ipc_process_type_name(process->type));
			break;
		default:
			break;
		}
		break;
	case SOF_IPC_TPLG_COMP_FREE:
		free = (struct sof_ipc_free *)msg_data;

		snprintf(buf + count, DEBUG_BUF_SIZE - count, " free: id %u", free->id);
		break;
	case SOF_IPC_TPLG_COMP_CONNECT:
		connect = (struct sof_ipc_pipe_comp_connect *)msg_data;

		snprintf(buf + count, DEBUG_BUF_SIZE - count, " connect: source_id %u sink_id %u",
			 connect->source_id, connect->sink_id);
		break;
	case SOF_IPC_TPLG_PIPE_NEW:
		new = (struct sof_ipc_pipe_new *)msg_data;

		count += snprintf(buf + count, DEBUG_BUF_SIZE - count, " new: pipeline_id %u comp_id %u sched_id %u core %u period %u priority %u period_mips %u frames_per_sched %u xrun_limit_usecs %u time_domain %s",
				  new->pipeline_id, new->comp_id, new->sched_id,
				  new->core, new->period, new->priority, new->period_mips,
				  new->frames_per_sched, new->xrun_limit_usecs,
				  get_sof_ipc_pipe_sched_time_domain_name(new->time_domain));
		break;
	case SOF_IPC_TPLG_PIPE_FREE:
		/* not implemented? */
		break;
	case SOF_IPC_TPLG_PIPE_CONNECT:
		/* not implemented? */
		break;
	case SOF_IPC_TPLG_PIPE_COMPLETE:
		ready = (struct sof_ipc_pipe_ready *)msg_data;

		count += snprintf(buf + count, DEBUG_BUF_SIZE - count, " ready: comp_id %u",
				  ready->comp_id);
		break;
	case SOF_IPC_TPLG_BUFFER_NEW:
		buffer = (struct sof_ipc_buffer *)msg_data;

		count += sof_dbg_comp(buf + count, DEBUG_BUF_SIZE - count, &buffer->comp);
		count += snprintf(buf + count, DEBUG_BUF_SIZE - count, " buffer: size %u caps 0x%x",
				  buffer->size, buffer->caps);
		count += print_sof_mem_caps(buf + count, DEBUG_BUF_SIZE - count, buffer->caps);
		break;
	case SOF_IPC_TPLG_BUFFER_FREE:
		/* not implemented? */
		break;
	default:
		break;
	}

	dev_dbg(sdev->dev, "%s\n", buf);

	return;
}

static void ipc_log_msg_pm_msg(struct snd_sof_dev *sdev, char *buf, int count, uint32_t cmd, void *msg_data)
{
	struct sof_ipc_pm_core_config *config;

	switch (cmd & SOF_CMD_TYPE_MASK) {
	case SOF_IPC_PM_CTX_SAVE:
	case SOF_IPC_PM_CTX_RESTORE:
		/* no need to print sof_ipc_pm_ctx structure */
		break;
	case SOF_IPC_PM_CTX_SIZE:
		break;
	case SOF_IPC_PM_CLK_SET:
		break;
	case SOF_IPC_PM_CLK_GET:
		break;
	case SOF_IPC_PM_CLK_REQ:
		break;
	case SOF_IPC_PM_CORE_ENABLE:
		config = (struct sof_ipc_pm_core_config *)msg_data;

		count += snprintf(buf + count, DEBUG_BUF_SIZE - count, " config: enable_mask 0x%x",
				  config->enable_mask);
		break;
	default:
		break;
	}

	dev_dbg(sdev->dev, "%s\n", buf);

	return;
}

static void ipc_log_msg_stream_msg(struct snd_sof_dev *sdev, char *buf, int count, uint32_t cmd, void *msg_data)
{
	struct sof_ipc_pcm_params *pparams;
	struct sof_ipc_stream_params *sparams;
	struct sof_ipc_stream *stream;

	switch (cmd & SOF_CMD_TYPE_MASK) {
	case SOF_IPC_STREAM_PCM_PARAMS:
		pparams = (struct sof_ipc_pcm_params *)msg_data;
		sparams = &(pparams->params);

		count += snprintf(buf + count, DEBUG_BUF_SIZE - count, " pparams: comp_id %u flags 0x%x",
				  pparams->comp_id, pparams->flags);
		count += snprintf(buf + count, DEBUG_BUF_SIZE - count, " sparams: direction %s frame_fmt %s buffer_fmt %s rate %u stream_tag %u channels %u sample_valid_bytes %u sample_container_bytes %u host_period_bytes %u no_period_irq %u",
				  get_sof_ipc_stream_direction_name(sparams->direction),
				  get_sof_ipc_frame_name(sparams->frame_fmt), get_sof_ipc_buffer_format_name(sparams->buffer_fmt),
				  sparams->rate, sparams->stream_tag, sparams->channels,
				  sparams->sample_valid_bytes, sparams->sample_container_bytes,
				  sparams->host_period_bytes, sparams->no_period_irq);
		break;
	case SOF_IPC_STREAM_PCM_PARAMS_REPLY:
		break;
	case SOF_IPC_STREAM_PCM_FREE:
	case SOF_IPC_STREAM_TRIG_START:
	case SOF_IPC_STREAM_TRIG_STOP:
		stream = (struct sof_ipc_stream *)msg_data;

		count += snprintf(buf + count, DEBUG_BUF_SIZE - count, " stream: comp_id %u",
				  stream->comp_id);
		break;
	case SOF_IPC_STREAM_TRIG_PAUSE:
		break;
	case SOF_IPC_STREAM_TRIG_RELEASE:
		break;
	case SOF_IPC_STREAM_TRIG_DRAIN:
		break;
	case SOF_IPC_STREAM_TRIG_XRUN:
		break;
	case SOF_IPC_STREAM_POSITION:
		break;
	case SOF_IPC_STREAM_VORBIS_PARAMS:
		break;
	case SOF_IPC_STREAM_VORBIS_FREE:
		break;
	default:
		break;
	}

	dev_dbg(sdev->dev, "%s\n", buf);

	return;
}

static void ipc_log_msg_dai_msg(struct snd_sof_dev *sdev, char *buf, int count, uint32_t cmd, void *msg_data)
{
	struct sof_ipc_dai_config *config;
	struct sof_ipc_dai_ssp_params *ssp;
	struct sof_ipc_dai_dmic_params *dmic;
	struct sof_ipc_dai_hda_params *hda;
	int i;

	switch (cmd & SOF_CMD_TYPE_MASK) {
	case SOF_IPC_DAI_CONFIG:
		config = (struct sof_ipc_dai_config *)msg_data;

		count += snprintf(buf + count, DEBUG_BUF_SIZE - count, " config: type %s dai_index %u format 0x%x",
				  get_sof_ipc_dai_type_name(config->type), config->dai_index,
				  config->format);
		count += print_sof_dai_fmts(buf + count, DEBUG_BUF_SIZE - count,
					    config->format);

		switch (config->type) {
		case SOF_DAI_INTEL_SSP:
			ssp = &(config->ssp);

			count += snprintf(buf + count, DEBUG_BUF_SIZE - count, " ssp: mclk_id %u mclk_rate %u fsync_rate %u bclk_rate %u tdm_slots %u rx_slots %u tx_slots %u sample_valid_bits %u tdm_slot_width %u mclk_direction %u frame_pulse_width %u tdm_per_slot_padding_flag %u clks_control %u quirks %u",
					  ssp->mclk_id, ssp->mclk_rate, ssp->fsync_rate,
					  ssp->bclk_rate, ssp->tdm_slots, ssp->rx_slots,
					  ssp->tx_slots, ssp->sample_valid_bits,
					  ssp->tdm_slot_width, ssp->mclk_direction,
					  ssp->frame_pulse_width, ssp->tdm_per_slot_padding_flag,
					  ssp->clks_control, ssp->quirks);
			break;
		case SOF_DAI_INTEL_DMIC:
			dmic = &(config->dmic);

			count += snprintf(buf + count, DEBUG_BUF_SIZE - count, " dmic: driver_ipc_version %u pdmclk_min %u pdmclk_max %u fifo_fs %u fifo_bits %u duty_min %u duty_max %u num_pdm_active %u wake_up_time %u min_clock_on_time %u unmute_ramp_time %u",
					  dmic->driver_ipc_version, dmic->pdmclk_min,
					  dmic->pdmclk_max, dmic->fifo_fs, dmic->fifo_bits,
					  dmic->duty_min, dmic->duty_max, dmic->num_pdm_active,
					  dmic->wake_up_time, dmic->min_clock_on_time,
					  dmic->unmute_ramp_time);

			for (i = 0; i < dmic->num_pdm_active; i++) {
				count += snprintf(buf + count, DEBUG_BUF_SIZE - count, " pdm: id %u enable_mic_a %u enable_mic_b %u polarity_mic_a %u polarity_mic_b %u clk_edge %u skew %u",
						  dmic->pdm[i].id, dmic->pdm[i].enable_mic_a,
						  dmic->pdm[i].enable_mic_b, dmic->pdm[i].polarity_mic_a,
						  dmic->pdm[i].polarity_mic_b, dmic->pdm[i].clk_edge,
						  dmic->pdm[i].skew);
			}
			break;
		case SOF_DAI_INTEL_HDA:
			hda = &(config->hda);

			count += snprintf(buf + count, DEBUG_BUF_SIZE - count, " hda: link_dma_ch %u",
					  hda->link_dma_ch);
			break;
		default:
			break;
		}
		break;
	case SOF_IPC_DAI_LOOPBACK:
		break;
	default:
		break;
	}

	dev_dbg(sdev->dev, "%s\n", buf);

	return;
}

void ipc_log_msg_data(struct snd_sof_dev *sdev, u8 *text, uint32_t cmd, void *msg_data)
{
	char *buf = ipc_cmd_output_buf;
	int count = 0;

	count = snprintf(buf, DEBUG_BUF_SIZE, "%s: 0x%x cmd: %s", text, cmd, get_sof_ipc_cmd_name(cmd));

	switch (cmd & SOF_GLB_TYPE_MASK) {
	case SOF_IPC_GLB_REPLY:
	case SOF_IPC_GLB_COMPOUND:
		dev_dbg(sdev->dev, "%s\n", buf);
		break;
	case SOF_IPC_GLB_TPLG_MSG:
		ipc_log_msg_tplg_msg(sdev, buf, count, cmd, msg_data);
		break;
	case SOF_IPC_GLB_PM_MSG:
		ipc_log_msg_pm_msg(sdev, buf, count, cmd, msg_data);
		break;
	case SOF_IPC_GLB_COMP_MSG:
		dev_dbg(sdev->dev, "%s\n", buf);
		break;
	case SOF_IPC_GLB_STREAM_MSG:
		ipc_log_msg_stream_msg(sdev, buf, count, cmd, msg_data);
		break;
	case SOF_IPC_FW_READY:
		dev_dbg(sdev->dev, "%s\n", buf);
		break;
	case SOF_IPC_GLB_DAI_MSG:
		ipc_log_msg_dai_msg(sdev, buf, count, cmd, msg_data);
		break;
	case SOF_IPC_GLB_TRACE_MSG:
	case SOF_IPC_GLB_GDB_DEBUG:
	case SOF_IPC_GLB_TEST_MSG:
	default:
		dev_dbg(sdev->dev, "%s\n", buf);
		break;
	}

	return;
}
