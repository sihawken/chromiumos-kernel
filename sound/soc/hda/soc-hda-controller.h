/*
 *  Common functionality for for HD Audio.
 *
 *  This program is free software; you can redistribute it and/or modify it
 *  under the terms of the GNU General Public License as published by the Free
 *  Software Foundation; either version 2 of the License, or (at your option)
 *  any later version.
 *
 *  This program is distributed in the hope that it will be useful, but WITHOUT
 *  ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 *  FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 *  more details.
 */

#ifndef __SOUND_SOC_HDA_CONTROLLER_H
#define __SOUND_SOC_HDA_CONTROLLER_H

#include <sound/core.h>
#include <sound/initval.h>
#include <sound/soc.h>
#include <sound/hda_bus.h>
#include <sound/hda_controller.h>
#include <sound/soc-hda-sst-dsp.h>
#include <sound/soc-hda-bus.h>
#include "soc-hda-controls.h"

#define HDA_MONO 1
#define HDA_STEREO 2

#define HDA_SUSPEND_DELAY 2000

#define HDA_SSP_MODE_I2S	0
#define HDA_SSP_MODE_DSP_A	1
#define HDA_SSP_MODE_DSP_B	2
#define HDA_SSP_MAX_SLOTS	8
struct hda_platform_info;

/***
 * struct azx_ssp_dai_config - DAI configuration structure. SSP type of DAI
 * configuration. Configuration specific to SSP DAIs will go here.
 *
 * @slot_width : * Number of slots per frame for tdm/pcm mode,
 *		for I2S mode this is dont care. Currently slot_width
 *		supported is same as active bits in slots. All dummy
 *		bits will be programmed after the last slot in TDM mode
 * @slots : Number of slots per frame for tdm/pcm mode,
 *		for I2S mode this is dont care. Currently slot_width
 *		supported is same as active bits in slots. All dummy
 *		bits will be programmed after the last slot in TDM mode
 *
 * @ssp_mode : SP mode like DSP_A, I2S etc
 * @tx_slot_mask: Indicates which tx slot active
 * @rx_slot_mask: Indicates which rx slot active
 * @bclk_invert : Clock invert,
 *		clock_invert = 1,  data driven on rising edge of clock,
 *		sample on falling edge of clock.
 *		clock_invert =  0, data driver on falling edge of clock,
 *		sample on rising edge of clock.
 *
 * @fs_invert : Invert the frame sync,
 *		fs_invert = 0, frame sync active low
 *		fs_invert = 1, frame sync active high
 *
 * @fs_slave : Frame sync is slave or master 1 = slave, 0 = master
 * @bclk_slave : BCLK is master of slave 1 = slave, 0 = master
 * @i2s_instance: It its SSP dai, hardware I2S instance for this DAI
 */
struct azx_ssp_dai_config {
	u8 slot_width;
	u8 slots;
	u8 ssp_mode;
	u8 tx_slot_mask;
	u8 rx_slot_mask;
	bool bclk_invert;
	bool fs_invert;
	bool fs_slave;
	bool bclk_slave;
	u32 i2s_instance;
};

/***
 * struct azx_ssp_dai_config - DAI configuration structure. DSP widgets and
 * SSP registers will be configured based on this structure. This
 * structure will be filled in part based on number of call to DAI methods
 * like hw_params, set_tdm_slot and set_fmt.
 * @s_fmt: Sampling format likt 24bit per ch, 16 bits per ch
 * @num_channels :  number of active channels. This must be 2 for I2S mode
 * @sampling_rate : Sampling frequency in hertz 48000 for 48K sampling freq
 * @dai_type : if its a SSP Dai, need to configure somethings extra for SSP dai
 * @ssp_dai_config: Configuration specific to SSP dai
 */
struct azx_dai_config {
	u8 s_fmt;
	u8 num_channels;
	u32 sampling_rate;
	u32 dai_type;
	struct azx_ssp_dai_config ssp_dai_config;
};



struct snd_soc_azx {
	struct azx hda_azx;
	struct snd_soc_hda_bus *sbus;
	struct hda_platform_info *pinfo;
	struct sst_dsp_ctx *dsp;
	struct platform_device *i2s_pdev;
	/* Structure to save dai_configuration, private data  for each DAIs
	 * Memory will be allcated where platform driver is registered, based
	 * on number of DAIs getting registered.
	 */
	struct azx_dai_config *dai_config;
};

struct fw_resource {
	u32 max_mcps;
	u32 max_mem;
	u32 mcps;
	u32 mem;
};

struct hda_platform_info {
	struct azx *chip;
	struct device *dev;
	u32 *widget;
	struct fw_resource resource;
	struct list_head ppl_list;
	struct list_head ppl_start_list;
};

unsigned int azx_get_position(struct azx *chip, struct azx_dev *azx_dev,
				bool with_check);
int soc_hda_platform_unregister(struct device *dev);
int soc_hda_platform_register(struct device *dev);
int soc_hda_soc_read(struct snd_soc_component *comp,
		 unsigned int reg, unsigned int *val);
int soc_hda_soc_write(struct snd_soc_component *comp,
	unsigned int reg, unsigned int val);
void hda_sst_set_copier_dma_id(struct snd_soc_dai *dai, int dma_id, int stream,
		bool is_fe);
int hda_sst_set_fe_pipeline_state(struct snd_soc_dai *dai,
			 bool start, int stream);
void hda_sst_set_copier_hw_params(struct snd_soc_dai *dai,
	struct snd_pcm_hw_params *params, int stream, bool is_fe);
void hda_sst_set_be_dmic_config(struct snd_soc_dai *dai,
	struct snd_pcm_hw_params *params, int stream);
int hda_sst_dsp_control_init(struct snd_soc_platform *platform,
		struct azx *chip);

int dsp_register(struct azx *chip);
void azx_dsp_unregister(struct azx *chip);
int azx_load_dsp_prepare(struct device *dev, unsigned int format,
				unsigned int byte_size,
				struct snd_dma_buffer *bufp);
void azx_load_dsp_trigger(struct device *dev, bool start);
void azx_load_dsp_cleanup(struct device *dev,
				 struct snd_dma_buffer *dmab);

int azx_alloc_dma_buf(struct device *dev,
		struct snd_dma_buffer *dmab, u32 size);
int azx_free_dma_buf(struct device *dev,
		struct snd_dma_buffer *dmab);

int azx_load_dsp_init(struct device *dev);
bool azx_is_dsp_running(struct azx *chip);
int azx_calculate_ssp_regs(struct sst_dsp_ctx *ctx,
			struct azx_dai_config *cfg, void *ssp_regs);

#endif /* __SOUND_HDA_CONTROLLER_H */
