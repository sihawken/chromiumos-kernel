// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/clk.h>
#include <linux/pm_runtime.h>

#include "apusys_log.h"
#include "apusys_power.h"
#include "apusys_power_reg.h"
#include "apusys_power_api.h"
#include "apusys_power_debug.h"

/**********************************************
 * macro for clock management operation
 **********************************************/
#define PREPARE_CLK(clk) \
{ \
	clk = devm_clk_get(dev, #clk); \
	if (IS_ERR(clk)) { \
		ret = -ENOENT; \
		LOG_ERR("can not find clk: %s\n", #clk); \
	} \
}

#define UNPREPARE_CLK(clk) \
{ \
	if (clk != NULL) \
		clk = NULL; \
}

#define ENABLE_CLK(clk) \
{ \
	ret = clk_prepare_enable(clk); \
	if (ret) { \
		LOG_ERR("fail to prepare & enable clk:%s\n", #clk); \
	} \
	ret_all |= ret; \
}

#define DISABLE_CLK(clk) \
{ \
	clk_disable_unprepare(clk); \
}

//#if APUSYS_PLL_INSIDE
#if 0

// TODO: instance of APUPLL3 (apu_top) need to be initialized in kernel side

#else
/* for dvfs clock source */
static struct clk *clk_top_dsp_sel;		/* CONN */
static struct clk *clk_top_dsp1_sel;
static struct clk *clk_top_dsp1_npupll_sel;	/* VPU_CORE0 */
static struct clk *clk_top_dsp2_sel;
static struct clk *clk_top_dsp2_npupll_sel;	/* VPU_CORE1 */
static struct clk *clk_top_dsp5_sel;
static struct clk *clk_top_dsp5_apupll_sel;	/* MDLA0 */
static struct clk *clk_top_ipu_if_sel;		/* VCORE */

/* for dvfs clock parent */
static struct clk *clk_top_clk26m;		//  26
static struct clk *clk_top_mainpll_d4_d2;	// 273
static struct clk *clk_top_univpll_d4_d2;	// 312
static struct clk *clk_top_univpll_d6_d2;	// 208
//static struct clk *clk_top_mmpll_d6;		// 458 for dsp7_sel (no use)
//static struct clk *clk_top_mmpll_d5;		// 550 for dsp7_sel (no use)
static struct clk *clk_top_mmpll_d4;		// 687
static struct clk *clk_top_univpll_d5;		// 499
static struct clk *clk_top_univpll_d4;		// 624
static struct clk *clk_top_univpll_d3;		// 832
//static struct clk *clk_top_mainpll_d6;	// 364 for dsp7_sel (no use)
static struct clk *clk_top_mainpll_d4;		// 546
static struct clk *clk_top_mainpll_d3;		// 728
static struct clk *clk_top_tvdpll_ck;		// 594
static struct clk *clk_top_apupll_ck;
static struct clk *clk_top_npupll_ck;

static struct clk *clk_apmixed_apupll_rate;	// apmixed apupll for set rate
static struct clk *clk_apmixed_npupll_rate;	// apmixed npupll for set rate
#endif

#define KHZ	1000
#define MHZ	(KHZ * KHZ)

//#if APUSYS_PLL_INSIDE
#if 0
int prepare_apu_clock(struct device *dev)
{
	int ret = 0;

	// TODO: prepare PLLs & all CLKMRG resources here in kernel boot time
	PREPARE_CLK(clk_top_dsp_sel);
	//PREPARE_CLK(clk_top_dsp7_sel);
	PREPARE_CLK(clk_top_ipu_if_sel);

	return 0;
}

void unprepare_apu_clock(void)
{
	// TODO: unprepare PLLs & all CLKMRG resources in kernel shutdown flow
	UNPREPARE_CLK(clk_top_dsp_sel);
	//UNPREPARE_CLK(clk_top_dsp7_sel);
	UNPREPARE_CLK(clk_top_ipu_if_sel);

}

int enable_apu_device_clksrc(enum DVFS_USER user)
{
	// we do not handle engine clock in apu_top driver
	return 0;
}

void disable_apu_device_clksrc(enum DVFS_USER user)
{
	// we do not handle engine clock in apu_top driver
}

int set_apu_clock_freq(enum DVFS_FREQ freq, enum DVFS_VOLTAGE_DOMAIN domain)
{
	// TODO: adjust top related freq by CLKMGR-PLL
	return 0;
}

unsigned int get_single_device_freq(enum DVFS_USER user)
{
	// TODO: get fmeter result from CLKMGR-FMETER
	return 0;
}

void dump_frequency(struct apu_power_info *info, int print_log)
{
	// TODO: get fmeter result from CLKMGR-FMETER
}
EXPORT_SYMBOL(dump_frequency);

#else // for APUSYS_PLL_INSIDE is disabled

int prepare_apu_clock(struct device *dev)
{
	int ret = 0;

	PREPARE_CLK(clk_top_dsp_sel);
	PREPARE_CLK(clk_top_dsp1_sel);
	PREPARE_CLK(clk_top_dsp1_npupll_sel);
	PREPARE_CLK(clk_top_dsp2_sel);
	PREPARE_CLK(clk_top_dsp2_npupll_sel);
	PREPARE_CLK(clk_top_dsp5_sel);
	PREPARE_CLK(clk_top_dsp5_apupll_sel);
	PREPARE_CLK(clk_top_ipu_if_sel);

	PREPARE_CLK(clk_top_clk26m);
	PREPARE_CLK(clk_top_mainpll_d4_d2);
	PREPARE_CLK(clk_top_univpll_d4_d2);
	PREPARE_CLK(clk_top_univpll_d6_d2);
	PREPARE_CLK(clk_top_mmpll_d4);
	PREPARE_CLK(clk_top_univpll_d5);
	PREPARE_CLK(clk_top_univpll_d4);
	PREPARE_CLK(clk_top_univpll_d3);
	PREPARE_CLK(clk_top_mainpll_d4);
	PREPARE_CLK(clk_top_mainpll_d3);
	PREPARE_CLK(clk_top_tvdpll_ck);
	PREPARE_CLK(clk_top_apupll_ck);
	PREPARE_CLK(clk_top_npupll_ck);

	PREPARE_CLK(clk_apmixed_apupll_rate);
	PREPARE_CLK(clk_apmixed_npupll_rate);

	/*set default clock for clock sources */
	set_apu_clock_freq(DVFS_FREQ_00_208000_F, V_APU_CONN);
	set_apu_clock_freq(DVFS_FREQ_00_273000_F, V_VPU0);
	set_apu_clock_freq(DVFS_FREQ_00_273000_F, V_VPU1);
	set_apu_clock_freq(DVFS_FREQ_00_312000_F, V_MDLA0);
	set_apu_clock_freq(DVFS_FREQ_00_208000_F, V_VCORE);	

	return ret;
}

void unprepare_apu_clock(void)
{
	/*mt8192 TODO*/
}

int enable_apu_device_clksrc(enum DVFS_USER user)
{
	int ret = 0;
	int ret_all = 0;

	switch (user) {
	case VPU0:
	case VPU1:
		ENABLE_CLK(clk_top_dsp1_sel);
		ENABLE_CLK(clk_top_dsp2_sel);
		ENABLE_CLK(clk_top_npupll_ck);
		ENABLE_CLK(clk_top_dsp1_npupll_sel);
		ENABLE_CLK(clk_top_dsp2_npupll_sel);
		break;
	case MDLA0:
		ENABLE_CLK(clk_top_dsp5_sel);
		ENABLE_CLK(clk_top_apupll_ck);
		ENABLE_CLK(clk_top_dsp5_apupll_sel);
		break;
	default:
		LOG_ERR("%s illegal DVFS_USER: %d\n", __func__, user);
		ret_all = -1;
	}

	if (ret_all)
		LOG_ERR("%s for DVFS_USER: %d, ret = %d\n",
						__func__, user, ret_all);
	else
		LOG_DBG("%s for DVFS_USER: %d, ret = %d\n",
						__func__, user, ret_all);

	return ret_all;
}
EXPORT_SYMBOL(enable_apu_device_clksrc);

void disable_apu_device_clksrc(enum DVFS_USER user)
{
	switch (user) {
	case VPU0:
	case VPU1:
		DISABLE_CLK(clk_top_dsp1_npupll_sel);
		DISABLE_CLK(clk_top_dsp2_npupll_sel);
		DISABLE_CLK(clk_top_npupll_ck);
		DISABLE_CLK(clk_top_dsp1_sel);
		DISABLE_CLK(clk_top_dsp2_sel);
	case MDLA0:
		DISABLE_CLK(clk_top_dsp5_apupll_sel);
		DISABLE_CLK(clk_top_apupll_ck);
		DISABLE_CLK(clk_top_dsp5_sel);
		break;
	default:
		LOG_ERR("%s illegal DVFS_USER: %d\n", __func__, user);
	}
	LOG_DBG("%s for DVFS_USER: %d\n", __func__, user);
}
EXPORT_SYMBOL(disable_apu_device_clksrc);

static struct clk *find_clk_by_domain(enum DVFS_VOLTAGE_DOMAIN domain)
{
	switch (domain) {
	case V_APU_CONN:
		return clk_top_dsp_sel;

	case V_VPU0:
		return clk_top_dsp1_sel;

	case V_VPU1:
		return clk_top_dsp2_sel;

	case V_MDLA0:
		return clk_top_dsp5_sel;

	case V_VCORE:
		return clk_top_ipu_if_sel;

	default:
		LOG_ERR("%s fail to find clk !\n", __func__);
		return NULL;
	}
}


// set normal clock
int set_apu_clock_freq(enum DVFS_FREQ freq, enum DVFS_VOLTAGE_DOMAIN domain)
{
	int ret = 0;
	struct clk *clk_src = NULL;
	struct clk *clk_target = NULL;

	switch (freq) {
	case DVFS_FREQ_00_026000_F:
		clk_src = clk_top_clk26m;
		break;

	case DVFS_FREQ_00_208000_F:
		clk_src = clk_top_univpll_d6_d2;
		break;

	case DVFS_FREQ_00_273000_F:
		clk_src = clk_top_mainpll_d4_d2;
		break;

	case DVFS_FREQ_00_312000_F:
		clk_src = clk_top_univpll_d4_d2;
		break;

	case DVFS_FREQ_00_499200_F:
		clk_src = clk_top_univpll_d5;
		break;

	case DVFS_FREQ_00_546000_F:
		clk_src = clk_top_mainpll_d4;
		break;

	case DVFS_FREQ_00_624000_F:
		clk_src = clk_top_univpll_d4;
		break;

	case DVFS_FREQ_00_687500_F:
		clk_src = clk_top_mmpll_d4;
		break;

	case DVFS_FREQ_00_728000_F:
		clk_src = clk_top_mainpll_d3;
		break;

	case DVFS_FREQ_00_832000_F:
		clk_src = clk_top_univpll_d3;
		break;

	case DVFS_FREQ_NOT_SUPPORT:
	default:
		clk_src = clk_top_clk26m;
		LOG_ERR("%s wrong freq : %d, force assign 26M\n",
							__func__, freq);
	}

	clk_target = find_clk_by_domain(domain);

	if (clk_target != NULL) {
		LOG_DBG("%s config domain %d to freq %d\n", __func__,
			domain, freq);

		ret |= clk_set_parent(clk_target, clk_src);

		if (domain == V_VPU0)
			ret |= clk_set_parent(clk_top_dsp1_npupll_sel,
				clk_top_dsp1_sel);
		else if (domain == V_VPU1)
			ret |= clk_set_parent(clk_top_dsp2_npupll_sel,
				clk_top_dsp2_sel);
		else if (domain == V_MDLA0)
			ret |= clk_set_parent(clk_top_dsp5_apupll_sel,
				clk_top_dsp5_sel);

		return ret;
	}

	LOG_ERR("%s config domain %d to freq %d failed\n", __func__,
			domain, freq);

	return -1;
}
EXPORT_SYMBOL(set_apu_clock_freq);

unsigned int get_single_device_freq(enum DVFS_USER user)
{
	switch (user) {
	case VPU0:
		return clk_get_rate(clk_top_dsp1_npupll_sel);
	case VPU1:
		return clk_get_rate(clk_top_dsp2_npupll_sel);
	case MDLA0:
		return clk_get_rate(clk_top_dsp5_apupll_sel);
	default:
		LOG_ERR("%s invalid user:%d\n", __func__, user);
		return 0;
	}
}
EXPORT_SYMBOL(get_single_device_freq);

// dump related frequencies of APUsys
void dump_frequency(struct apu_power_info *info, int print_log)
{
	int dsp1_freq_mux = 0;
	int dsp2_freq_mux = 0;
	int dsp5_freq_mux = 0;
	int dump_div = 1;

	if (info->dump_div > 0)
		dump_div = info->dump_div;

	info->dsp_freq = clk_get_rate(clk_top_dsp_sel);
	info->apupll_freq = clk_get_rate(clk_apmixed_apupll_rate);
	info->npupll_freq = clk_get_rate(clk_apmixed_npupll_rate);
	info->dsp1_freq = clk_get_rate(clk_top_dsp1_npupll_sel);
	info->dsp2_freq = clk_get_rate(clk_top_dsp2_npupll_sel);
	info->dsp5_freq = clk_get_rate(clk_top_dsp5_apupll_sel);
	dsp1_freq_mux = clk_get_rate(clk_top_dsp1_sel);
	dsp2_freq_mux = clk_get_rate(clk_top_dsp2_sel);
	dsp5_freq_mux = clk_get_rate(clk_top_dsp5_sel);
	info->ipuif_freq = clk_get_rate(clk_top_ipu_if_sel);

	// unit: HZ for clk_set_rate use case
	do_div(info->dsp_freq, dump_div * KHZ);
	do_div(info->apupll_freq, dump_div * KHZ);
	do_div(info->npupll_freq, dump_div * KHZ);
	do_div(info->dsp1_freq, dump_div * KHZ);
	do_div(info->dsp2_freq, dump_div * KHZ);
	do_div(info->dsp5_freq, dump_div * KHZ);
	do_div(dsp1_freq_mux, dump_div * KHZ);
	do_div(dsp2_freq_mux, dump_div * KHZ);
	do_div(dsp5_freq_mux, dump_div * KHZ);
	do_div(info->ipuif_freq, dump_div * KHZ);

	if (print_log) {
		LOG_DBG("dsp_freq = %d\n", info->dsp_freq);
		LOG_DBG("dsp1_freq = %d\n", info->dsp1_freq);
		LOG_DBG("dsp2_freq = %d\n", info->dsp2_freq);
		LOG_DBG("dsp5_freq = %d\n", info->dsp5_freq);
		LOG_DBG("dsp1_freq_mux = %d\n", dsp1_freq_mux);
		LOG_DBG("dsp2_freq_mux = %d\n", dsp2_freq_mux);
		LOG_DBG("dsp5_freq_mux = %d\n", dsp5_freq_mux);
		LOG_DBG("apupll_freq = %d\n", info->apupll_freq);
		LOG_DBG("npupll_freq = %d\n", info->npupll_freq);
		LOG_DBG("ipuif_freq = %d\n", info->ipuif_freq);
	}
}

EXPORT_SYMBOL(dump_frequency);

#endif // APUSYS_PLL_INSIDE

#if 0
int enable_apu_vcore_clksrc(void)
{
	int ret = 0;
	int ret_all = 0;

	ENABLE_CLK(clk_top_ipu_if_sel);
	LOG_WRN("%s, ret = %d\n", __func__, ret_all);
	return ret_all;
}

void disable_apu_vcore_clksrc(void)
{
	DISABLE_CLK(clk_top_ipu_if_sel);
	LOG_WRN("%s\n", __func__);
}

int enable_apu_conn_clksrc(void)
{
	int ret = 0;
	int ret_all = 0;

	ENABLE_CLK(clk_top_dsp_sel);

	if (ret_all)
		LOG_ERR("%s, ret = %d\n", __func__, ret_all);
	else
		LOG_DBG("%s, ret = %d\n", __func__, ret_all);

	return ret_all;
}

void disable_apu_conn_clksrc(void)
{
	DISABLE_CLK(clk_top_dsp_sel);
	LOG_DBG("%s\n", __func__);
}
#endif

