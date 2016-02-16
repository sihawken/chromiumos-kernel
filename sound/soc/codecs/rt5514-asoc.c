/*
 * rt5514.c  --  RT5514 ALSA SoC audio codec driver
 *
 * Copyright 2015 Realtek Semiconductor Corp.
 * Author: Oder Chiou <oder_chiou@realtek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#include <linux/fs.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/init.h>
#include <linux/delay.h>
#include <linux/pm.h>
#include <linux/regmap.h>
#include <linux/i2c.h>
#include <linux/spi/spi.h>
#include <linux/platform_device.h>
#include <linux/firmware.h>
#include <linux/gpio.h>
#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>
#include <sound/soc-dapm.h>
#include <sound/initval.h>
#include <sound/tlv.h>

#include "rt5514-asoc.h"
#include "rt5514-spi.h"

#define RT5514_READ_BY_SPI

#define VERSION "0.0.1 alsa 1.0.25"

static struct reg_default rt5514_init_list[] = {
	{0x2070, 0x00000040},
	{0x2104, 0x38020041},
	{0x20ac, 0x44000eee},
	{0x2200, 0x00028604},
	{0x2004, 0x00800880}, //set pin as AMICL
	{0x2224, 0x00000800}, //ADCFED
};
#define RT5514_INIT_REG_LEN ARRAY_SIZE(rt5514_init_list)

static int rt5514_reg_init(struct snd_soc_codec *codec)
{
	struct rt5514_priv *rt5514 = snd_soc_codec_get_drvdata(codec);
	int i;

	for (i = 0; i < RT5514_INIT_REG_LEN; i++)
		regmap_write(rt5514->regmap, rt5514_init_list[i].reg,
			rt5514_init_list[i].def);

	return 0;
}

static const struct reg_default rt5514_reg[] = {
	{0x2000, 0x00000000},
	{0x2004, 0x00808880},
	{0x2008, 0x00220000},
	{0x2010, 0x00000330},
	{0x2014, 0x20000000},
	{0x2030, 0xc00007d2},
	{0x206c, 0x80000080},
	{0x2070, 0x00f00288},
	{0x2080, 0x00804000},
	{0x20a0, 0x00000005},
	{0x20a4, 0x00000002},
	{0x20ac, 0x00000eee},
	{0x20d0, 0x0000882f},
	{0x2100, 0x00000004},
	{0x2104, 0x38022841},
	{0x2108, 0x00000000},
	{0x2110, 0x00400200},
	{0x2124, 0x40220012},
	{0x2140, 0x7fff006a},
	{0x2148, 0x00000000},
	{0x2190, 0x00020c2f},
	{0x2194, 0x00020c2f},
	{0x2198, 0x00000362},
	{0x21a0, 0x00020c2f},
	{0x21a4, 0x00020c2f},
	{0x21a8, 0x00000362},
	{0x2200, 0x00038604},
	{0x2204, 0x02000345},
	{0x2210, 0x0000a2a8},
	{0x2214, 0x00001180},
	{0x2218, 0x0000aaa8},
	{0x221c, 0x00151427},
	{0x2220, 0x00002000},
	{0x2224, 0x00000b88},
	{0x2228, 0x00000143},
	{0x222c, 0x00008d50},
	{0x2240, 0x0000000e},
	{0x2e00, 0x00000000},
	{0x2e04, 0x00000000},
	{0x2f00, 0x00055149},
	{0x2f08, 0x00000006},
	{0x2ff0, 0x00000001},
	{0x2ff4, 0x10ec5514},
};

static void rt5514_enable_dsp_clock(struct rt5514_priv *rt5514) {
	regmap_write(rt5514->regmap_physical, 0x18002000, 0x000010ec);  //reset
	regmap_write(rt5514->regmap_physical, 0x18002200, 0x00028604);  //LDO_I_limit
	regmap_write(rt5514->regmap_physical, 0x18002f00, 0x0005514b);  //(for reset DSP) mini-core reset
	regmap_write(rt5514->regmap_physical, 0x18002f00, 0x00055149);  //(for reset DSP) mini-core reset
	regmap_write(rt5514->regmap_physical, 0x180020a0, 0x00000000);  //DMIC_OUT1/2=HiZ
	regmap_write(rt5514->regmap_physical, 0x18002070, 0x00000040);  //PIN config
	regmap_write(rt5514->regmap_physical, 0x18002240, 0x0000000a);  //pll3(QN)=RCOSC*(10+2)
	regmap_write(rt5514->regmap_physical, 0x18002100, 0x0000000b);  //pll3 source=RCOSC, fsi=rt_clk
	regmap_write(rt5514->regmap_physical, 0x18002004, 0x00808b81);  //PU RCOSC, pll3
	regmap_write(rt5514->regmap_physical, 0x18002008, 0x00220000);  //PD ADC1/2
	regmap_write(rt5514->regmap_physical, 0x18002f08, 0x00000005);  //DSP clk source=pll3, ENABLE DSP clk
	regmap_write(rt5514->regmap_physical, 0x18002104, 0x10023541);  //256fs=/4,DMIC_CLK_OUT=/16(disable ad2)
	regmap_write(rt5514->regmap_physical, 0x18002108, 0x00000000);  //clk_sys source=mux_out
	regmap_write(rt5514->regmap_physical, 0x18001100, 0x00000214);  //DSP clk= 15M*(20+1)/32 =10M
	regmap_write(rt5514->regmap_physical, 0x18002148, 0x80000000);  //DB, pointer
	regmap_write(rt5514->regmap_physical, 0x18002140, 0x3fff00fa);  //DB, pop=4x
	regmap_write(rt5514->regmap_physical, 0x18002148, 0x00000000);  //DB, pointer
	regmap_write(rt5514->regmap_physical, 0x18002124, 0x00220012);  //DFLL reset
	regmap_write(rt5514->regmap_physical, 0x18002110, 0x000101f4);  //DFLL, set m/n
	regmap_write(rt5514->regmap_physical, 0x18002124, 0x80220012);  //DFLL,reset DFLL
	regmap_write(rt5514->regmap_physical, 0x18002124, 0xc0220012);  //DFLL
	regmap_write(rt5514->regmap_physical, 0x18002010, 0x10000772);  //(I2S) i2s format, TDM 4ch
	regmap_write(rt5514->regmap_physical, 0x180020ac, 0x44000eee);  //(I2S) source sel; tdm_0=ad0, tdm_1=ad1
	regmap_write(rt5514->regmap_physical, 0x18002190, 0x0002042f);  //(ad0) source of DMIC
	regmap_write(rt5514->regmap_physical, 0x18002194, 0x0002042f);  //(ad0) source of DMIC
	regmap_write(rt5514->regmap_physical, 0x18002198, 0x10000362);  //(ad0) DMIC-IN1 L/R select
	regmap_write(rt5514->regmap_physical, 0x180021a0, 0x0002042f);  //(ad1) source of DMIC
	regmap_write(rt5514->regmap_physical, 0x180021a4, 0x0002042f);  //(ad1) source of DMIC
	regmap_write(rt5514->regmap_physical, 0x180021a8, 0x10000362);  //(ad1) DMIC-IN2 L/R select
	regmap_write(rt5514->regmap_physical, 0x180020d0, 0x00008a2f);  //(ad2) gain=24dB for WOV
	regmap_write(rt5514->regmap_physical, 0x18001114, 0x00000001);  //dsp clk auto switch
	regmap_write(rt5514->regmap_physical, 0x18001118, 0x00000001);  //reduce DSP power
	regmap_write(rt5514->regmap_physical, 0x18001104, 0x00000003);  //UART clk=off
	regmap_write(rt5514->regmap_physical, 0x1800201c, 0x69f32067);  //(pitch VAD)fix1
	regmap_write(rt5514->regmap_physical, 0x18002020, 0x50d500a5);  //(pitch VAD)fix2
	regmap_write(rt5514->regmap_physical, 0x18002024, 0x000a0206);  //(pitch VAD)fix3
	regmap_write(rt5514->regmap_physical, 0x18002028, 0x01800114);  //(pitch VAD)fix4
	regmap_write(rt5514->regmap_physical, 0x18002038, 0x00100010);  //(hello VAD)fix1
	regmap_write(rt5514->regmap_physical, 0x1800204c, 0x000503c8);  //(ok VAD)fix1
	regmap_write(rt5514->regmap_physical, 0x18002050, 0x001a0308);  //(ok VAD)fix2
	regmap_write(rt5514->regmap_physical, 0x18002054, 0x50020502);  //(ok VAD)fix3
	regmap_write(rt5514->regmap_physical, 0x18002058, 0x50000d18);  //(ok VAD)fix4
	regmap_write(rt5514->regmap_physical, 0x1800205c, 0x640c0b14);  //(ok VAD)fix5
	regmap_write(rt5514->regmap_physical, 0x18002060, 0x00100001);  //(ok VAD)fix6
	regmap_write(rt5514->regmap_physical, 0x18002fa4, 0x00000000);  //(FW) SENSORY_SVSCORE(for UDT+SID)
	regmap_write(rt5514->regmap_physical, 0x18002fa8, 0x00000000);  //(FW) SENSORY_THRS(for UDT+SID)
	regmap_write(rt5514->regmap_physical, 0x18002fbc, 0x00000000);  //(FW) DLY_BUF_LTC_OFFSET (for ok/hello VAD)
}

static void rt5514_enable_dsp(struct rt5514_priv *rt5514) {
	regmap_write(rt5514->regmap_physical, 0x18001028, 0x0000000a);  //(FW) DRIVER_CTRL0: (1)VAD timeout[7:0], /0.1s; (2) buffer mode[15:14]:0=key phrase+voice command, 1: voice command, 2: key phrase
	regmap_write(rt5514->regmap_physical, 0x18002004, 0x00808b81);  //PU RCOSC, pll3
	regmap_write(rt5514->regmap_physical, 0x18002008, 0x00220000);  //PD ADC1/2
	regmap_write(rt5514->regmap_physical, 0x18002f00, 0x00055149);  //dsp stop
	regmap_write(rt5514->regmap_physical, 0x18002104, 0x14023541);  //CLK, 256fs=/4,DMIC_CLK_OUT=/16(enable ad2)
	regmap_write(rt5514->regmap_physical, 0x18002108, 0x00000000);  //CLK, clk_sys=mux_out/1
	regmap_write(rt5514->regmap_physical, 0x180020a4, 0x00808002);  //(PATH) DMIC_IN1(ri)->ad2, ad2(db_PCM)->IB2
	regmap_write(rt5514->regmap_physical, 0x18002f08, 0x00000005);  //DSP clk source=pll3, ENABLE DSP clk
	regmap_write(rt5514->regmap_physical, 0x18002030, 0x800007d3);  //(opt)VAD, clr and enable pitch/hello VAD (0x800007d2 for ok VAD, 0x800007d3 for pitch/hello VAD)
	regmap_write(rt5514->regmap_physical, 0x18002064, 0x80000002);  //(opt)VAD, clr and enable ok VAD (0x80000003 for ok VAD, 0x80000002 for pitch/hello VAD)
	regmap_write(rt5514->regmap_physical, 0x1800206c, 0x80000080);  //(opt)VAD type sel(..90h:hello, ..80h:pitch, ..A0h:ok)
	regmap_write(rt5514->regmap_physical, 0x18002f00, 0x00055148);  //dsp run
	regmap_write(rt5514->regmap_physical, 0x18002e04, 0x00000000);  //clear IRQ
	regmap_write(rt5514->regmap_physical, 0x18002030, 0x000007d3);  //(opt)VAD, release and enable pitch/hello VAD (0x7d2 for ok VAD, 0x7d3 for pitch/hello VAD)
	regmap_write(rt5514->regmap_physical, 0x18002064, 0x00000002);  //(opt)VAD, release and enable ok VAD (0x3 for ok VAD, 0x2 for pitch/hello VAD)
	regmap_write(rt5514->regmap_physical, 0x18002030, 0x000007d3);  //(opt)VAD, release and enable pitch/hello VAD (0x7d2 for ok VAD, 0x7d3 for pitch/hello VAD)
	regmap_write(rt5514->regmap_physical, 0x18002064, 0x00000002);  //(opt)VAD, release and enable ok VAD (0x3 for ok VAD, 0x2 for pitch/hello VAD)
}

static void rt5514_disable_dsp(struct rt5514_priv *rt5514) {
	regmap_write(rt5514->regmap_physical, 0x18002f00, 0x00055149),  //dsp stop
	regmap_write(rt5514->regmap_physical, 0x1800101c, 0x00000000);
	regmap_write(rt5514->regmap_physical, 0x18001100, 0x0000031f);
	regmap_write(rt5514->regmap_physical, 0x18001104, 0x00000007);
	regmap_write(rt5514->regmap_physical, 0x18001108, 0x00000000);
	regmap_write(rt5514->regmap_physical, 0x1800110c, 0x00000000);
	regmap_write(rt5514->regmap_physical, 0x18001110, 0x00000000);  //dsp clk autogat=0
	regmap_write(rt5514->regmap_physical, 0x18001114, 0x00000001);  //DSP BUS clk auto switch
	regmap_write(rt5514->regmap_physical, 0x18001118, 0x00000000);  //dsp bus clk autogat=0
	regmap_write(rt5514->regmap_physical, 0x18002f08, 0x00000006);  //dsp clk source=i2cosc
	regmap_write(rt5514->regmap_physical, 0x18002f00, 0x00055149);  //dsp stop
	regmap_write(rt5514->regmap_physical, 0x18002f00, 0x0005514b);  //dsp core reset
	regmap_write(rt5514->regmap_physical, 0x18002f00, 0x00055149);  //dsp stop
	regmap_write(rt5514->regmap_physical, 0xfafafafa, 0x00000001);  //i2c bypass=1
	regmap_write(rt5514->regmap_physical, 0x18002f10, 0x00000001);  //dsp TOP reset
	regmap_write(rt5514->regmap_physical, 0x18002f10, 0x00000000);  //dsp TOP reset
	regmap_write(rt5514->regmap_physical, 0x18002f10, 0x00000001);  //dsp TOP reset
	regmap_write(rt5514->regmap_physical, 0xfafafafa, 0x00000001);  //i2c bypass=1
	regmap_write(rt5514->regmap_physical, 0x18002000, 0x000010ec);  //regtop reset
	regmap_write(rt5514->regmap_physical, 0xfafafafa, 0x00000000);  //i2c bypass=0
}

static int rt5514_reset(struct snd_soc_codec *codec)
{
	struct rt5514_priv *rt5514 = snd_soc_codec_get_drvdata(codec);

	rt5514_disable_dsp(rt5514);

	return 0;
}

static bool rt5514_volatile_register(struct device *dev, unsigned int reg)
{
	switch (reg) {
	case 0x2ff0:
	case 0x2ff4:
		return true;

	default:
		return false;
	}
}

static bool rt5514_readable_register(struct device *dev, unsigned int reg)
{
	switch (reg) {
	case 0x2000:
	case 0x2004:
	case 0x2008:
	case 0x2010:
	case 0x2014:
	case 0x2030:
	case 0x206c:
	case 0x2070:
	case 0x2080:
	case 0x20a0:
	case 0x20a4:
	case 0x20ac:
	case 0x20d0:
	case 0x2100:
	case 0x2104:
	case 0x2108:
	case 0x2110:
	case 0x2124:
	case 0x2140:
	case 0x2148:
	case 0x2190:
	case 0x2194:
	case 0x2198:
	case 0x21a0:
	case 0x21a4:
	case 0x21a8:
	case 0x2200:
	case 0x2204:
	case 0x2210:
	case 0x2214:
	case 0x2218:
	case 0x221c:
	case 0x2220:
	case 0x2224:
	case 0x2228:
	case 0x222c:
	case 0x2240:
	case 0x2e00:
	case 0x2e04:
	case 0x2f00:
	case 0x2f08:
	case 0x2ff0:
	case 0x2ff4:
		return true;

	default:
		return false;
	}
}

static bool rt5514_readable_register_physical(struct device *dev, unsigned int reg)
{
	switch (reg) {
	case 0x18002000:
	case 0x18002004:
	case 0x18002008:
	case 0x18002010:
	case 0x18002014:
	case 0x18002030:
	case 0x1800206c:
	case 0x18002070:
	case 0x18002080:
	case 0x180020a0:
	case 0x180020a4:
	case 0x180020ac:
	case 0x180020d0:
	case 0x18002100:
	case 0x18002104:
	case 0x18002108:
	case 0x18002110:
	case 0x18002124:
	case 0x18002140:
	case 0x18002148:
	case 0x18002190:
	case 0x18002194:
	case 0x18002198:
	case 0x180021a0:
	case 0x180021a4:
	case 0x180021a8:
	case 0x18002200:
	case 0x18002204:
	case 0x18002210:
	case 0x18002214:
	case 0x18002218:
	case 0x1800221c:
	case 0x18002220:
	case 0x18002224:
	case 0x18002228:
	case 0x1800222c:
	case 0x18002240:
	case 0x18002e00:
	case 0x18002e04:
	case 0x18002f00:
	case 0x18002f08:
	case 0x18002ff0:
	case 0x18002ff4:
		return true;

	default:
		return false;
	}
}

/* {-3, 0, +3, +4.5, +7.5, +9.5, +12, +14, +17} dB */
static unsigned int bst_tlv[] = {
	TLV_DB_RANGE_HEAD(7),
	0, 2, TLV_DB_SCALE_ITEM(-300, 300, 0),
	3, 3, TLV_DB_SCALE_ITEM(450, 0, 0),
	4, 4, TLV_DB_SCALE_ITEM(750, 0, 0),
	5, 5, TLV_DB_SCALE_ITEM(950, 0, 0),
	6, 6, TLV_DB_SCALE_ITEM(1200, 0, 0),
	7, 7, TLV_DB_SCALE_ITEM(1400, 0, 0),
	8, 8, TLV_DB_SCALE_ITEM(1700, 0, 0),
};

static const DECLARE_TLV_DB_SCALE(adc_vol_tlv, -17625, 375, 0);

static const char *rt5514_dsp_mode[] = {
	"Stop", "Run"
};

static const SOC_ENUM_SINGLE_DECL(rt5514_dsp_mod_enum, 0, 0,
	rt5514_dsp_mode);

static int rt5514_dsp_mode_get(struct snd_kcontrol *kcontrol,
		struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_codec *codec = snd_kcontrol_chip(kcontrol);
	struct rt5514_priv *rt5514 = snd_soc_codec_get_drvdata(codec);

	ucontrol->value.integer.value[0] = rt5514->dsp_mode;

	return 0;
}

static int rt5514_dsp_mode_put(struct snd_kcontrol *kcontrol,
		struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_codec *codec = snd_kcontrol_chip(kcontrol);
	struct rt5514_priv *rt5514 = snd_soc_codec_get_drvdata(codec);
	const struct firmware *fw = NULL;

	if (ucontrol->value.integer.value[0] == rt5514->dsp_mode)
		return 0;

	rt5514->dsp_mode = ucontrol->value.integer.value[0];

	if (rt5514->dsp_mode) {
		rt5514_enable_dsp_clock(rt5514);

		request_firmware(&fw, "0x4ff60000.dat", codec->dev);
		if (fw) {
#if 0 //koro
			rt5514_spi_burst_write(0x4ff60000, fw->data,
				((fw->size/8)+1)*8);
#endif
			release_firmware(fw);
			fw = NULL;
		}

		request_firmware(&fw, "0x4ffc0000.dat", codec->dev);
		if (fw) {
#if 0 //koro
			rt5514_spi_burst_write(0x4ffc0000, fw->data,
				((fw->size/8)+1)*8);
#endif
			release_firmware(fw);
			fw = NULL;
		}

		rt5514_enable_dsp(rt5514);
	} else {
		rt5514_disable_dsp(rt5514);
		regcache_mark_dirty(rt5514->regmap);
		regcache_sync(rt5514->regmap);
	}

	return 0;
}

static const struct snd_kcontrol_new rt5514_snd_controls[] = {
	SOC_DOUBLE_TLV("MIC Boost Volume", 0x2220, 4, 0, 8, 0, bst_tlv),
	SOC_DOUBLE_R_TLV("ADC1 Capture Volume", 0x2190, 0x2194, 0, 127, 0,
		adc_vol_tlv),
	SOC_DOUBLE_R_TLV("ADC2 Capture Volume", 0x21a0, 0x21a4, 0, 127, 0,
		adc_vol_tlv),
	SOC_ENUM_EXT("DSP Control", rt5514_dsp_mod_enum, rt5514_dsp_mode_get,
		rt5514_dsp_mode_put),
};

/* ADC Mixer*/
static const struct snd_kcontrol_new rt5514_sto1_adc_l_mix[] = {
	SOC_DAPM_SINGLE("DMIC Switch", 0x2190, 11, 1, 1),
	SOC_DAPM_SINGLE("ADC Switch", 0x2190, 10, 1, 1),
};

static const struct snd_kcontrol_new rt5514_sto1_adc_r_mix[] = {
	SOC_DAPM_SINGLE("DMIC Switch", 0x2194, 11, 1, 1),
	SOC_DAPM_SINGLE("ADC Switch", 0x2194, 10, 1, 1),
};

static const struct snd_kcontrol_new rt5514_sto2_adc_l_mix[] = {
	SOC_DAPM_SINGLE("DMIC Switch", 0x21a0, 11, 1, 1),
	SOC_DAPM_SINGLE("ADC Switch", 0x21a0, 10, 1, 1),
};

static const struct snd_kcontrol_new rt5514_sto2_adc_r_mix[] = {
	SOC_DAPM_SINGLE("DMIC Switch", 0x21a4, 11, 1, 1),
	SOC_DAPM_SINGLE("ADC Switch", 0x21a4, 10, 1, 1),
};

/* DMIC Source */
static const char * const rt5514_dmic_src[] = {
	"DMIC1", "DMIC2"
};

static const SOC_ENUM_SINGLE_DECL(
	rt5514_stereo1_dmic_enum, 0x20a4, 0, rt5514_dmic_src);

static const struct snd_kcontrol_new rt5514_sto1_dmic_mux =
	SOC_DAPM_ENUM("Stereo1 DMIC Source", rt5514_stereo1_dmic_enum);

static const SOC_ENUM_SINGLE_DECL(
	rt5514_stereo2_dmic_enum, 0x20a4, 1, rt5514_dmic_src);

static const struct snd_kcontrol_new rt5514_sto2_dmic_mux =
	SOC_DAPM_ENUM("Stereo2 DMIC Source", rt5514_stereo2_dmic_enum);

static int calc_dmic_clk(int rate)
{
	int div[] = {2, 3, 4, 8, 12, 16, 24, 32};
	int i;

	if (rate < 1000000 * div[0]) {
		pr_warn("Base clock rate %d is too low\n", rate);
		return -EINVAL;
	}

	for (i = 0; i < ARRAY_SIZE(div); i++) {
		/* find divider that gives DMIC frequency below 3.072MHz */
		if (3072000 * div[i] >= rate)
			return i;
	}

	pr_warn("Base clock rate %d is too high\n", rate);
	return -EINVAL;
}

static int rt5514_set_dmic_clk(struct snd_soc_dapm_widget *w,
	struct snd_kcontrol *kcontrol, int event)
{
	struct snd_soc_codec *codec = snd_soc_dapm_to_codec(w->dapm);	//koro
	struct rt5514_priv *rt5514 = snd_soc_codec_get_drvdata(codec);
	int idx;

	idx = calc_dmic_clk(rt5514->sysclk);
	if (idx < 0)
		dev_err(codec->dev, "Failed to set DMIC clock\n");
	else
		regmap_update_bits(rt5514->regmap, 0x2104, 0x7 << 8,
			idx << 8);
	return idx;
}

static int rt5514_adc_power_event(struct snd_soc_dapm_widget *w,
	struct snd_kcontrol *kcontrol, int event)
{
	struct snd_soc_codec *codec = snd_soc_dapm_to_codec(w->dapm);	//koro
	struct rt5514_priv *rt5514 = snd_soc_codec_get_drvdata(codec);

	switch (event) {
	case SND_SOC_DAPM_PRE_PMU:
		regmap_update_bits(rt5514->regmap, 0x2004, 0x3e, 0x3e);
		regmap_update_bits(rt5514->regmap, 0x2008, 0xf000, 0xf000);
		break;

	case SND_SOC_DAPM_POST_PMD:
		regmap_update_bits(rt5514->regmap, 0x2004, 0x3e, 0);
		regmap_update_bits(rt5514->regmap, 0x2008, 0xf000, 0);
		break;

	default:
		return 0;
	}

	return 0;
}

static int rt5514_adcl_power_event(struct snd_soc_dapm_widget *w,
	struct snd_kcontrol *kcontrol, int event)
{
	struct snd_soc_codec *codec = snd_soc_dapm_to_codec(w->dapm);	//koro
	struct rt5514_priv *rt5514 = snd_soc_codec_get_drvdata(codec);

	switch (event) {
	case SND_SOC_DAPM_PRE_PMU:
		regmap_update_bits(rt5514->regmap, 0x2008, 0x455, 0x455);
		break;

	case SND_SOC_DAPM_POST_PMD:
		regmap_update_bits(rt5514->regmap, 0x2008, 0x455, 0);
		break;

	default:
		return 0;
	}

	return 0;
}

static int rt5514_adcr_power_event(struct snd_soc_dapm_widget *w,
	struct snd_kcontrol *kcontrol, int event)
{
	struct snd_soc_codec *codec = snd_soc_dapm_to_codec(w->dapm);	//koro
	struct rt5514_priv *rt5514 = snd_soc_codec_get_drvdata(codec);

	switch (event) {
	case SND_SOC_DAPM_PRE_PMU:
		regmap_update_bits(rt5514->regmap, 0x2008, 0x8aa, 0x8aa);
		break;

	case SND_SOC_DAPM_POST_PMD:
		regmap_update_bits(rt5514->regmap, 0x2008, 0x8aa, 0);
		break;

	default:
		return 0;
	}

	return 0;
}

static int rt5514_is_sys_clk_from_pll(struct snd_soc_dapm_widget *source,
			 struct snd_soc_dapm_widget *sink)
{
	struct snd_soc_codec *codec = snd_soc_dapm_to_codec(source->dapm);	//koro
	struct rt5514_priv *rt5514 = snd_soc_codec_get_drvdata(codec);

	unsigned int val;

	regmap_read(rt5514->regmap, 0x2108, &val);
	val &= 0x3;
	if (val == 0x3)
		return 1;
	else
		return 0;
}

static const struct snd_soc_dapm_widget rt5514_dapm_widgets[] = {
	/* Input Lines */
	SND_SOC_DAPM_INPUT("DMIC1L"),
	SND_SOC_DAPM_INPUT("DMIC1R"),
	SND_SOC_DAPM_INPUT("DMIC2L"),
	SND_SOC_DAPM_INPUT("DMIC2R"),

	SND_SOC_DAPM_INPUT("AMICL"),
	SND_SOC_DAPM_INPUT("AMICR"),

	SND_SOC_DAPM_PGA("DMIC1", SND_SOC_NOPM, 0, 0, NULL, 0),
	SND_SOC_DAPM_PGA("DMIC2", SND_SOC_NOPM, 0, 0, NULL, 0),

	SND_SOC_DAPM_SUPPLY("DMIC CLK", SND_SOC_NOPM, 0, 0,
		rt5514_set_dmic_clk, SND_SOC_DAPM_PRE_PMU),

	SND_SOC_DAPM_SUPPLY("ADC CLK", 0x2104, 31, 0, NULL, 0),
	SND_SOC_DAPM_SUPPLY("ADC Power", SND_SOC_NOPM, 0, 0,
		rt5514_adc_power_event, SND_SOC_DAPM_PRE_PMU |
		SND_SOC_DAPM_POST_PMD),
	SND_SOC_DAPM_SUPPLY("ADCL Power", SND_SOC_NOPM, 0, 0,
		rt5514_adcl_power_event, SND_SOC_DAPM_PRE_PMU |
		SND_SOC_DAPM_POST_PMD),
	SND_SOC_DAPM_SUPPLY("ADCR Power", SND_SOC_NOPM, 0, 0,
		rt5514_adcr_power_event, SND_SOC_DAPM_PRE_PMU |
		SND_SOC_DAPM_POST_PMD),

	SND_SOC_DAPM_SUPPLY("PLL1 LDO ENABLE", 0x2264, 0, 0, NULL, 0),
	SND_SOC_DAPM_SUPPLY("PLL1 LDO", 0x2008, 16, 0, NULL, 0),
	SND_SOC_DAPM_SUPPLY("PLL1", 0x2008, 18, 0, NULL, 0),

	/* ADC Mux */
	SND_SOC_DAPM_MUX("Stereo1 DMIC Mux", SND_SOC_NOPM, 0, 0,
				&rt5514_sto1_dmic_mux),
	SND_SOC_DAPM_MUX("Stereo2 DMIC Mux", SND_SOC_NOPM, 0, 0,
				&rt5514_sto2_dmic_mux),

	/* ADC Mixer */
	SND_SOC_DAPM_SUPPLY("adc stereo1 filter", 0x2104, 23, 0, NULL, 0),
	SND_SOC_DAPM_SUPPLY("adc stereo2 filter", 0x2104, 24, 0, NULL, 0),

	SND_SOC_DAPM_MIXER("Sto1 ADC MIXL", SND_SOC_NOPM, 0, 0,
		rt5514_sto1_adc_l_mix, ARRAY_SIZE(rt5514_sto1_adc_l_mix)),
	SND_SOC_DAPM_MIXER("Sto1 ADC MIXR", SND_SOC_NOPM, 0, 0,
		rt5514_sto1_adc_r_mix, ARRAY_SIZE(rt5514_sto1_adc_r_mix)),
	SND_SOC_DAPM_MIXER("Sto2 ADC MIXL", SND_SOC_NOPM, 0, 0,
		rt5514_sto2_adc_l_mix, ARRAY_SIZE(rt5514_sto2_adc_l_mix)),
	SND_SOC_DAPM_MIXER("Sto2 ADC MIXR", SND_SOC_NOPM, 0, 0,
		rt5514_sto2_adc_r_mix, ARRAY_SIZE(rt5514_sto2_adc_r_mix)),

	SND_SOC_DAPM_ADC("Stereo1 ADC MIXL", NULL, 0x2190, 7, 1),
	SND_SOC_DAPM_ADC("Stereo1 ADC MIXR", NULL, 0x2194, 7, 1),
	SND_SOC_DAPM_ADC("Stereo2 ADC MIXL", NULL, 0x21a0, 7, 1),
	SND_SOC_DAPM_ADC("Stereo2 ADC MIXR", NULL, 0x21a4, 7, 1),

	/* ADC PGA */
	SND_SOC_DAPM_PGA("Stereo1 ADC MIX", SND_SOC_NOPM, 0, 0, NULL, 0),
	SND_SOC_DAPM_PGA("Stereo2 ADC MIX", SND_SOC_NOPM, 0, 0, NULL, 0),

	/* Audio Interface */
	SND_SOC_DAPM_AIF_OUT("AIF1TX", "AIF1 Capture", 0, SND_SOC_NOPM, 0, 0),
};

static const struct snd_soc_dapm_route rt5514_dapm_routes[] = {
	{ "DMIC1", NULL, "DMIC1L" },
	{ "DMIC1", NULL, "DMIC1R" },
	{ "DMIC2", NULL, "DMIC2L" },
	{ "DMIC2", NULL, "DMIC2R" },

	{ "DMIC1L", NULL, "DMIC CLK" },
	{ "DMIC1R", NULL, "DMIC CLK" },
	{ "DMIC2L", NULL, "DMIC CLK" },
	{ "DMIC2R", NULL, "DMIC CLK" },

	{ "Stereo1 DMIC Mux", "DMIC1", "DMIC1" },
	{ "Stereo2 DMIC Mux", "DMIC2", "DMIC2" },

	{ "Sto1 ADC MIXL", "DMIC Switch", "Stereo1 DMIC Mux" },
	{ "Sto1 ADC MIXL", "ADC Switch", "AMICL" },
	{ "Sto1 ADC MIXR", "DMIC Switch", "Stereo1 DMIC Mux" },
	{ "Sto1 ADC MIXR", "ADC Switch", "AMICR" },

	{ "AMICL", NULL, "ADC CLK" },
	{ "AMICL", NULL, "ADC Power" },
	{ "AMICL", NULL, "ADCL Power" },
	{ "AMICR", NULL, "ADC CLK" },
	{ "AMICR", NULL, "ADC Power" },
	{ "AMICR", NULL, "ADCR Power" },

	{ "PLL1 LDO", NULL, "PLL1 LDO ENABLE" },
	{ "PLL1", NULL, "PLL1 LDO" },

	{ "Stereo1 ADC MIXL", NULL, "Sto1 ADC MIXL" },
	{ "Stereo1 ADC MIXR", NULL, "Sto1 ADC MIXR" },

	{ "Stereo1 ADC MIX", NULL, "Stereo1 ADC MIXL" },
	{ "Stereo1 ADC MIX", NULL, "Stereo1 ADC MIXR" },
	{ "Stereo1 ADC MIX", NULL, "adc stereo1 filter" },
	{ "adc stereo1 filter", NULL, "PLL1", rt5514_is_sys_clk_from_pll },

	{ "Sto2 ADC MIXL", "DMIC Switch", "Stereo2 DMIC Mux" },
	{ "Sto2 ADC MIXL", "ADC Switch", "AMICL" },
	{ "Sto2 ADC MIXR", "DMIC Switch", "Stereo2 DMIC Mux" },
	{ "Sto2 ADC MIXR", "ADC Switch", "AMICR" },

	{ "Stereo2 ADC MIXL", NULL, "Sto2 ADC MIXL" },
	{ "Stereo2 ADC MIXR", NULL, "Sto2 ADC MIXR" },

	{ "Stereo2 ADC MIX", NULL, "Stereo2 ADC MIXL" },
	{ "Stereo2 ADC MIX", NULL, "Stereo2 ADC MIXR" },
	{ "Stereo2 ADC MIX", NULL, "adc stereo2 filter" },
	{ "adc stereo2 filter", NULL, "PLL1", rt5514_is_sys_clk_from_pll },

	{ "AIF1TX", NULL, "Stereo1 ADC MIX"},
	{ "AIF1TX", NULL, "Stereo2 ADC MIX"},
};

static int get_clk_info(int sclk, int rate)
{
	int i, pd[] = {1, 2, 3, 4, 6, 8, 12, 16};

	if (sclk <= 0 || rate <= 0)
		return -EINVAL;

	rate = rate << 8;
	for (i = 0; i < ARRAY_SIZE(pd); i++)
		if (sclk == rate * pd[i])
			return i;

	return -EINVAL;
}

static int rt5514_hw_params(struct snd_pcm_substream *substream,
	struct snd_pcm_hw_params *params, struct snd_soc_dai *dai)
{
	struct snd_soc_codec *codec = dai->codec;
	struct rt5514_priv *rt5514 = snd_soc_codec_get_drvdata(codec);
	int pre_div, bclk_ms, frame_size;
	unsigned int val_len = 0;

	rt5514->lrck = params_rate(params);
	pre_div = get_clk_info(rt5514->sysclk, rt5514->lrck);
	if (pre_div < 0) {
		dev_err(codec->dev, "Unsupported clock setting\n");
		return -EINVAL;
	}

	frame_size = snd_soc_params_to_frame_size(params);
	if (frame_size < 0) {
		dev_err(codec->dev, "Unsupported frame size: %d\n", frame_size);
		return -EINVAL;
	}

	bclk_ms = frame_size > 32 ? 1 : 0;
	rt5514->bclk = rt5514->lrck * (32 << bclk_ms);

	dev_dbg(dai->dev, "bclk is %dHz and lrck is %dHz\n",
		rt5514->bclk, rt5514->lrck);
	dev_dbg(dai->dev, "bclk_ms is %d and pre_div is %d for iis %d\n",
				bclk_ms, pre_div, dai->id);

	switch (params_format(params)) {
	case SNDRV_PCM_FORMAT_S16_LE:
		break;
	case SNDRV_PCM_FORMAT_S20_3LE:
		val_len = 0x1;
		break;
	case SNDRV_PCM_FORMAT_S24_LE:
		val_len = 0x2;
		break;
	case SNDRV_PCM_FORMAT_S8:
		val_len = 0x3;
		break;
	default:
		return -EINVAL;
	}

	regmap_update_bits(rt5514->regmap, 0x2010, 0x3, val_len);
	regmap_update_bits(rt5514->regmap, 0x2108, 0x7 << 8, pre_div << 8);
	regmap_update_bits(rt5514->regmap, 0x2108, 0x7 << 4, pre_div << 4);

	return 0;
}

static int rt5514_prepare(struct snd_pcm_substream *substream,
				struct snd_soc_dai *dai)
{
	struct snd_soc_codec *codec = dai->codec;
	struct rt5514_priv *rt5514 = snd_soc_codec_get_drvdata(codec);

	rt5514->aif_pu = dai->id;

	return 0;
}

static int rt5514_set_dai_fmt(struct snd_soc_dai *dai, unsigned int fmt)
{
	struct snd_soc_codec *codec = dai->codec;
	struct rt5514_priv *rt5514 = snd_soc_codec_get_drvdata(codec);
	unsigned int reg_val = 0;

	switch (fmt & SND_SOC_DAIFMT_MASTER_MASK) {
	case SND_SOC_DAIFMT_CBM_CFM:
		rt5514->master = 1;
		break;

	case SND_SOC_DAIFMT_CBS_CFS:
		rt5514->master = 0;
		break;

	default:
		return -EINVAL;
	}

	switch (fmt & SND_SOC_DAIFMT_INV_MASK) {
	case SND_SOC_DAIFMT_NB_NF:
		break;

	case SND_SOC_DAIFMT_NB_IF:
		reg_val |= (0x1 << 26);
		break;

	case SND_SOC_DAIFMT_IB_NF:
		reg_val |= (0x1 << 25);
		break;

	case SND_SOC_DAIFMT_IB_IF:
		reg_val |= (0x1 << 25) | (0x1 << 26);
		break;

	default:
		return -EINVAL;
	}

	switch (fmt & SND_SOC_DAIFMT_FORMAT_MASK) {
	case SND_SOC_DAIFMT_I2S:
		break;

	case SND_SOC_DAIFMT_LEFT_J:
		reg_val |= (0x1 << 16);
		break;

	case SND_SOC_DAIFMT_DSP_A:
		reg_val |= (0x2 << 16);
		break;

	case SND_SOC_DAIFMT_DSP_B:
		reg_val |= (0x3 << 16);
		break;

	default:
		return -EINVAL;
	}

	regmap_update_bits(rt5514->regmap, 0x2010, (0x7 << 16) | (0x1 << 25) |
		(0x1 << 26), reg_val);

	return 0;
}

static int rt5514_set_dai_sysclk(struct snd_soc_dai *dai,
		int clk_id, unsigned int freq, int dir)
{
	struct snd_soc_codec *codec = dai->codec;
	struct rt5514_priv *rt5514 = snd_soc_codec_get_drvdata(codec);
	unsigned int reg_val = 0;

	if (freq == rt5514->sysclk && clk_id == rt5514->sysclk_src)
		return 0;

	switch (clk_id) {
	case RT5514_SCLK_S_MCLK:
		reg_val |= 0x2;
		break;

	case RT5514_SCLK_S_PLL1:
		reg_val |= 0x3;
		break;

	default:
		dev_err(codec->dev, "Invalid clock id (%d)\n", clk_id);
		return -EINVAL;
	}

	regmap_update_bits(rt5514->regmap, 0x2108, 0x3, reg_val);
	rt5514->sysclk = freq;
	rt5514->sysclk_src = clk_id;

	dev_dbg(dai->dev, "Sysclk is %dHz and clock id is %d\n", freq, clk_id);

	return 0;
}

/**
 * rt5514_pll_calc - Calcualte PLL M/N/K code.
 * @freq_in: external clock provided to codec.
 * @freq_out: target clock which codec works on.
 * @pll_code: Pointer to structure with M, N, K, bypass K and bypass M flag.
 *
 * Calcualte M/N/K code and bypass K/M flag to configure PLL for codec.
 *
 * Returns 0 for success or negative error code.
 */
static int rt5514_pll_calc(const unsigned int freq_in,
	const unsigned int freq_out, struct rt5514_pll_code *pll_code)
{
	int max_n = RT5514_PLL_N_MAX, max_m = RT5514_PLL_M_MAX;
	int k, n = 0, m = 0, red, n_t, m_t, pll_out, in_t;
	int out_t, red_t = abs(freq_out - freq_in);
	bool m_bypass = false, k_bypass = false;

	if (RT5514_PLL_INP_MAX < freq_in || RT5514_PLL_INP_MIN > freq_in)
		return -EINVAL;

	k = 100000000 / freq_out - 2;
	if (k > RT5514_PLL_K_MAX)
		k = RT5514_PLL_K_MAX;
	if (k < 0) {
		k = 0;
		k_bypass = true;
	}
	for (n_t = 0; n_t <= max_n; n_t++) {
		in_t = freq_in / (k_bypass ? 1 : (k + 2));
		pll_out = freq_out / (n_t + 2);
		if (in_t < 0)
			continue;
		if (in_t == pll_out) {
			m_bypass = true;
			n = n_t;
			goto code_find;
		}
		red = abs(in_t - pll_out);
		if (red < red_t) {
			m_bypass = true;
			n = n_t;
			m = m_t;
			if (red == 0)
				goto code_find;
			red_t = red;
		}
		for (m_t = 0; m_t <= max_m; m_t++) {
			out_t = in_t / (m_t + 2);
			red = abs(out_t - pll_out);
			if (red < red_t) {
				m_bypass = false;
				n = n_t;
				m = m_t;
				if (red == 0)
					goto code_find;
				red_t = red;
			}
		}
	}
	pr_debug("Only get approximation about PLL\n");

code_find:

	pll_code->m_bp = m_bypass;
	pll_code->k_bp = k_bypass;
	pll_code->m_code = m;
	pll_code->n_code = n;
	pll_code->k_code = k;

	return 0;
}

static int rt5514_set_dai_pll(struct snd_soc_dai *dai, int pll_id, int source,
			unsigned int freq_in, unsigned int freq_out)
{
	struct snd_soc_codec *codec = dai->codec;
	struct rt5514_priv *rt5514 = snd_soc_codec_get_drvdata(codec);
	struct rt5514_pll_code pll_code;
	int ret;

	if (!freq_in || !freq_out) {
		dev_dbg(codec->dev, "PLL disabled\n");

		rt5514->pll_in = 0;
		rt5514->pll_out = 0;
		regmap_update_bits(rt5514->regmap, 0x2108, 0x3, 0x2);

		return 0;
	}

	if (source == rt5514->pll_src && freq_in == rt5514->pll_in &&
	    freq_out == rt5514->pll_out)
		return 0;

	switch (source) {
	case RT5514_PLL1_S_MCLK:
		regmap_update_bits(rt5514->regmap, 0x2100,
			0x7 << 12, 0x4 << 12);
		break;

	case RT5514_PLL1_S_BCLK:
		regmap_update_bits(rt5514->regmap, 0x2100,
			0x7 << 12, 0x3 << 12);
		break;

	default:
		dev_err(codec->dev, "Unknown PLL source %d\n", source);
		return -EINVAL;
	}

	ret = rt5514_pll_calc(freq_in, freq_out, &pll_code);
	if (ret < 0) {
		dev_err(codec->dev, "Unsupport input clock %d\n", freq_in);
		return ret;
	}

	dev_dbg(codec->dev, "m_bypass=%d k_bypass=%d m=%d n=%d k=%d\n",
		pll_code.m_bp, pll_code.k_bp,
		(pll_code.m_bp ? 0 : pll_code.m_code), pll_code.n_code,
		(pll_code.k_bp ? 0 : pll_code.k_code));

	regmap_write(rt5514->regmap, 0x2260,
		(pll_code.k_bp ? 0 : pll_code.k_code) << 16 |
		pll_code.n_code << 4 | (pll_code.m_bp ? 0 : pll_code.m_code));
	regmap_update_bits(rt5514->regmap, 0x2264, 0x6,
		pll_code.m_bp << 2 | pll_code.k_bp << 1);

	rt5514->pll_in = freq_in;
	rt5514->pll_out = freq_out;
	rt5514->pll_src = source;

	return 0;
}

static int rt5514_set_tdm_slot(struct snd_soc_dai *dai, unsigned int tx_mask,
			unsigned int rx_mask, int slots, int slot_width)
{
	struct snd_soc_codec *codec = dai->codec;
	struct rt5514_priv *rt5514 = snd_soc_codec_get_drvdata(codec);
	unsigned int val = 0;

	if (rx_mask || tx_mask)
		val |= (1 << 28);

	if (slots == 4)
		val |= (1 << 10) | (1 << 6);


	switch (slot_width) {
	case 20:
		val |= (1 << 8) | (1 << 4);
		break;

	case 24:
		val |= (2 << 8) | (2 << 4);
		break;

	case 32:
		val |= (3 << 8) | (3 << 4);
		break;

	case 16:
	default:
		break;
	}

	regmap_update_bits(rt5514->regmap, 0x2010, 0x10000ff0, val);

	return 0;
}

static int rt5514_set_bias_level(struct snd_soc_codec *codec,
			enum snd_soc_bias_level level)
{
	struct rt5514_priv *rt5514 = snd_soc_codec_get_drvdata(codec);

	switch (level) {
	case SND_SOC_BIAS_ON:
		break;

	case SND_SOC_BIAS_PREPARE:
		if (codec->dapm.bias_level == SND_SOC_BIAS_STANDBY) {
			if (rt5514->dsp_mode) {
				rt5514->dsp_mode = 0;
				rt5514_disable_dsp(rt5514);
				regcache_mark_dirty(rt5514->regmap);
				regcache_sync(rt5514->regmap);
			}
		}
		break;

	case SND_SOC_BIAS_STANDBY:
		break;

	case SND_SOC_BIAS_OFF:
		break;

	default:
		break;
	}
	codec->dapm.bias_level = level;

	return 0;
}

static int rt5514_probe(struct snd_soc_codec *codec)
{
	struct rt5514_priv *rt5514 = snd_soc_codec_get_drvdata(codec);

	pr_info("Codec driver version %s\n", VERSION);

	rt5514->codec = codec;

	rt5514_reset(codec);

	rt5514_reg_init(codec);

	rt5514_set_bias_level(codec, SND_SOC_BIAS_OFF);

	return 0;
}

static int rt5514_remove(struct snd_soc_codec *codec)
{
	rt5514_set_bias_level(codec, SND_SOC_BIAS_OFF);
	return 0;
}

#ifdef CONFIG_PM
static int rt5514_suspend(struct snd_soc_codec *codec)
{
	return 0;
}

static int rt5514_resume(struct snd_soc_codec *codec)
{
	return 0;
}
#else
#define rt5514_suspend NULL
#define rt5514_resume NULL
#endif

static int rt5514_i2c_read(void *context, unsigned int reg, unsigned int *val)
{
	struct i2c_client *client = context;
	struct rt5514_priv *rt5514 = i2c_get_clientdata(client);

	regmap_read(rt5514->regmap_physical, reg | 0x18000000, val);

	return 0;
}

static int rt5514_i2c_write(void *context, unsigned int reg, unsigned int val)
{
	struct i2c_client *client = context;
	struct rt5514_priv *rt5514 = i2c_get_clientdata(client);

	regmap_write(rt5514->regmap_physical, reg | 0x18000000, val);

	return 0;
}

#define RT5514_STEREO_RATES SNDRV_PCM_RATE_8000_192000
#define RT5514_FORMATS (SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_S20_3LE | \
			SNDRV_PCM_FMTBIT_S24_LE | SNDRV_PCM_FMTBIT_S8)

struct snd_soc_dai_ops rt5514_aif_dai_ops = {
	.hw_params = rt5514_hw_params,
	.prepare = rt5514_prepare,
	.set_fmt = rt5514_set_dai_fmt,
	.set_sysclk = rt5514_set_dai_sysclk,
	.set_pll = rt5514_set_dai_pll,
	.set_tdm_slot = rt5514_set_tdm_slot,
};

struct snd_soc_dai_driver rt5514_dai[] = {
	{
		.name = "rt5514-aif1",
		.id = 0,
		.capture = {
			.stream_name = "AIF1 Capture",
			.channels_min = 1,
			.channels_max = 4,
			.rates = RT5514_STEREO_RATES,
			.formats = RT5514_FORMATS,
		},
		.ops = &rt5514_aif_dai_ops,
	}
};

static struct snd_soc_codec_driver soc_codec_dev_rt5514 = {
	.probe = rt5514_probe,
	.remove = rt5514_remove,
	.suspend = rt5514_suspend,
	.resume = rt5514_resume,
	.set_bias_level = rt5514_set_bias_level,
	.idle_bias_off = true,
	.controls = rt5514_snd_controls,
	.num_controls = ARRAY_SIZE(rt5514_snd_controls),
	.dapm_widgets = rt5514_dapm_widgets,
	.num_dapm_widgets = ARRAY_SIZE(rt5514_dapm_widgets),
	.dapm_routes = rt5514_dapm_routes,
	.num_dapm_routes = ARRAY_SIZE(rt5514_dapm_routes),
};

static const struct regmap_config rt5514_regmap_physical = {
	.name = "physical",
	.reg_bits = 32,
	.val_bits = 32,

	.max_register = 0x18002ff4,
	.readable_reg = rt5514_readable_register_physical,

	.cache_type = REGCACHE_NONE,
};

static const struct regmap_config rt5514_regmap = {
	.reg_bits = 16,
	.val_bits = 32,

	.max_register = 0x2ff4,
	.volatile_reg = rt5514_volatile_register,
	.readable_reg = rt5514_readable_register,
	.reg_read = rt5514_i2c_read,
	.reg_write = rt5514_i2c_write,

	.cache_type = REGCACHE_RBTREE,
	.reg_defaults = rt5514_reg,
	.num_reg_defaults = ARRAY_SIZE(rt5514_reg),
	.use_single_rw = true,
};

static const struct i2c_device_id rt5514_i2c_id[] = {
	{ "rt5514", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, rt5514_i2c_id);

#if 0 //koro
static ssize_t rt5514_reg_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct rt5514_priv *rt5514 = i2c_get_clientdata(client);
	int count = 0;
	unsigned int i, value;
	int ret;

	for (i = 0x18002000; i <= 0x18002ff4; i+=4) {
		if (rt5514_readable_register_physical(NULL, i)) {
#ifdef RT5514_READ_BY_SPI
			ret = rt5514_spi_read_addr(i, &value);
#else
			ret = regmap_read(rt5514->regmap_physical, i, &value);
#endif
			if (ret < 0)
				count += sprintf(buf + count,
					"%08x: XXXXXXXX\n", i);
			else
				count += sprintf(buf + count, "%08x: %08x\n", i,
					value);

			if (count >= PAGE_SIZE - 1)
				break;
		}
	}

	return count;
}

static ssize_t rt5514_reg_store(struct device *dev,
	struct device_attribute *attr, const char *buf, size_t count)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct rt5514_priv *rt5514 = i2c_get_clientdata(client);
	unsigned int val = 0, addr = 0;
	int i;

	for (i = 0; i < count; i++) {
		if (*(buf + i) <= '9' && *(buf + i) >= '0')
			addr = (addr << 4) | (*(buf + i)-'0');
		else if (*(buf + i) <= 'f' && *(buf + i) >= 'a')
			addr = (addr << 4) | ((*(buf + i) - 'a') + 0xa);
		else if (*(buf + i) <= 'F' && *(buf + i) >= 'A')
			addr = (addr << 4) | ((*(buf + i)-'A') + 0xa);
		else
			break;
	}

	for (i = i + 1 ; i < count; i++) {
		if (*(buf + i) <= '9' && *(buf + i) >= '0')
			val = (val << 4) | (*(buf + i) - '0');
		else if (*(buf + i) <= 'f' && *(buf + i) >= 'a')
			val = (val << 4) | ((*(buf + i) - 'a') + 0xa);
		else if (*(buf + i) <= 'F' && *(buf + i) >= 'A')
			val = (val << 4) | ((*(buf + i) - 'A') + 0xa);
		else
			break;
	}

	if (i == count) {
#ifdef RT5514_READ_BY_SPI
		rt5514_spi_read_addr(addr, &val);
#else
		regmap_read(rt5514->regmap_physical, addr, &val);
#endif
		pr_info("0x%08x = 0x%08x\n", addr, val);
	} else {
#ifdef RT5514_READ_BY_SPI
		rt5514_spi_write_addr(addr, val);
#else
		regmap_write(rt5514->regmap_physical, i, val);
#endif
	}
	return count;
}
static DEVICE_ATTR(rt5514_reg, 0666, rt5514_reg_show, rt5514_reg_store);
#endif

static int rt5514_i2c_probe(struct i2c_client *i2c,
		    const struct i2c_device_id *id)
{
	struct rt5514_priv *rt5514;
	int ret;

	rt5514 = devm_kzalloc(&i2c->dev, sizeof(struct rt5514_priv),
				GFP_KERNEL);
	if (NULL == rt5514)
		return -ENOMEM;

	i2c_set_clientdata(i2c, rt5514);

	rt5514->regmap_physical = devm_regmap_init_i2c(i2c,
					&rt5514_regmap_physical);
	if (IS_ERR(rt5514->regmap_physical)) {
		ret = PTR_ERR(rt5514->regmap_physical);
		dev_err(&i2c->dev, "Failed to allocate register map: %d\n",
			ret);
		return ret;
	}

	rt5514->regmap = devm_regmap_init(&i2c->dev, NULL, i2c, &rt5514_regmap);
	if (IS_ERR(rt5514->regmap)) {
		ret = PTR_ERR(rt5514->regmap);
		dev_err(&i2c->dev, "Failed to allocate register map: %d\n",
			ret);
		return ret;
	}
#if 0 //koro
	ret = device_create_file(&i2c->dev, &dev_attr_rt5514_reg);
	if (ret < 0)
		printk("failed to add rt5514_reg sysfs files\n");
#endif
	return snd_soc_register_codec(&i2c->dev, &soc_codec_dev_rt5514,
			rt5514_dai, ARRAY_SIZE(rt5514_dai));
}

static int rt5514_i2c_remove(struct i2c_client *i2c)
{
	snd_soc_unregister_codec(&i2c->dev);
	kfree(i2c_get_clientdata(i2c));
	return 0;
}

void rt5514_i2c_shutdown(struct i2c_client *client)
{
	struct rt5514_priv *rt5514 = i2c_get_clientdata(client);
	struct snd_soc_codec *codec = rt5514->codec;

	if (codec != NULL)
		rt5514_set_bias_level(codec, SND_SOC_BIAS_OFF);
}

struct i2c_driver rt5514_i2c_driver = {
	.driver = {
		.name = "rt5514",
		.owner = THIS_MODULE,
	},
	.probe = rt5514_i2c_probe,
	.remove   = rt5514_i2c_remove,
	.shutdown = rt5514_i2c_shutdown,
	.id_table = rt5514_i2c_id,
};
module_i2c_driver(rt5514_i2c_driver);


MODULE_DESCRIPTION("ASoC RT5514 driver");
MODULE_AUTHOR("Oder Chiou <oder_chiou@realtek.com>");
MODULE_LICENSE("GPL");
