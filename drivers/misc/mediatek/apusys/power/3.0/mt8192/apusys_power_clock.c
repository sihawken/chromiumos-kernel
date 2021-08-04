// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/clk.h>
#include <linux/io.h>
#include <linux/pm_runtime.h>

#include "apusys_log.h"
#include "apusys_power.h"
#include "apusys_power_reg.h"
#include "apusys_power_api.h"
#include "apusys_power_debug.h"
#include "apusys_power_driver.h"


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

#if APUSYS_PLL_INSIDE

// TODO: instance of APUPLL3 (apu_top) need to be initialized in kernel side

#else
static struct clk *clk_apupll_apupll;  /* MDLA  */
static struct clk *clk_apupll_npupll;  /* VPU   */
static struct clk *clk_apupll_apupll1; /* CONN  */
static struct clk *clk_apupll_apupll2; /* IOMMU */

#endif

#define KHZ	1000
#define MHZ	(KHZ * KHZ)

#if APUSYS_PLL_INSIDE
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


enum APUPLL {
	APUPLL,
	NPUPLL,
	APUPLL1,
	APUPLL2,
	APUPLL_MAX
};

static void _init_acc(enum DVFS_VOLTAGE_DOMAIN domain);

int prepare_apu_clock(struct device *dev)
{
	int ret = 0;
	int ret_all = 0;

	PREPARE_CLK(clk_apupll_apupll);
	PREPARE_CLK(clk_apupll_npupll);
	PREPARE_CLK(clk_apupll_apupll1);
	PREPARE_CLK(clk_apupll_apupll2);

	ENABLE_CLK(clk_apupll_apupll1);
	ENABLE_CLK(clk_apupll_apupll2);
	ENABLE_CLK(clk_apupll_npupll);
	ENABLE_CLK(clk_apupll_apupll);

	_init_acc(V_VPU0);
	_init_acc(V_VPU1);
	_init_acc(V_MDLA0);
	_init_acc(V_MDLA1);

	/* Deault ACC will raise APU_ DIV_2 */
	clk_set_rate(clk_apupll_apupll1,
			(BUCK_VCONN_DOMAIN_DEFAULT_FREQ * 2) * 1000);
	clk_set_rate(clk_apupll_apupll2,
			(BUCK_VCONN_DOMAIN_DEFAULT_FREQ * 2) * 1000);
	clk_set_rate(clk_apupll_npupll,
			(BUCK_VVPU_DOMAIN_DEFAULT_FREQ  * 2) * 1000);
	clk_set_rate(clk_apupll_apupll,
			(BUCK_VMDLA_DOMAIN_DEFAULT_FREQ * 2) * 1000);

	DISABLE_CLK(clk_apupll_apupll);
	DISABLE_CLK(clk_apupll_npupll);
	DISABLE_CLK(clk_apupll_apupll2);
	DISABLE_CLK(clk_apupll_apupll1);

	return ret;
}

void unprepare_apu_clock(void)
{
	LOG_DBG("%s bypass\n", __func__);
}

int enable_apupll(enum APUPLL apupll)
{
	int ret = 0;
	int ret_all = 0;

	switch (apupll) {
	case APUPLL:
		ENABLE_CLK(clk_apupll_apupll);
		break;
	case NPUPLL:
		ENABLE_CLK(clk_apupll_npupll);
		break;
	case APUPLL1:
		ENABLE_CLK(clk_apupll_apupll1);
		break;
	case APUPLL2:
		ENABLE_CLK(clk_apupll_apupll2);
		break;
	default:
		LOG_ERR("[%s][%d] Invaild apupll = %d\n",
			__func__, __LINE__, apupll);
		return -1;
	}

	return ret_all;
}

void disable_apupll(enum APUPLL apupll)
{
	switch (apupll) {
	case APUPLL:
		DISABLE_CLK(clk_apupll_apupll);
		break;
	case NPUPLL:
		DISABLE_CLK(clk_apupll_npupll);
		break;
	case APUPLL1:
		DISABLE_CLK(clk_apupll_apupll1);
		break;
	case APUPLL2:
		DISABLE_CLK(clk_apupll_apupll2);
		break;
	default:
		LOG_ERR("[%s][%d] Invaild apupll = %d\n",
			__func__, __LINE__, apupll);
	}
}

static int _enable_acc(enum DVFS_VOLTAGE_DOMAIN domain, bool enable)
{
	void *acc_set = NULL;
	void *acc_clr = NULL;
	void *aacc_set[APUSYS_BUCK_DOMAIN_NUM] = {APU_ACC_CONFG_SET1,
		APU_ACC_CONFG_SET2, APU_ACC_CONFG_SET4, APU_ACC_CONFG_SET5,
		APU_ACC_CONFG_SET0, APU_ACC_CONFG_SET7};
	void *aacc_clr[APUSYS_BUCK_DOMAIN_NUM] = {APU_ACC_CONFG_CLR1,
		APU_ACC_CONFG_CLR2, APU_ACC_CONFG_CLR4, APU_ACC_CONFG_CLR5,
		APU_ACC_CONFG_CLR0, APU_ACC_CONFG_CLR7};

	switch (domain) {
	case V_VPU1:
	case V_MDLA1:
	case V_VPU0:
	case V_MDLA0:
	case V_APU_CONN:
	case V_TOP_IOMMU:
		acc_set = aacc_set[domain];
		acc_clr = aacc_clr[domain];
		break;
	default:
		return -1;
	}

	if (enable)
		writel(BIT(BIT_CGEN_APU), acc_set);
	else
		writel(BIT(BIT_CGEN_APU), acc_clr);

	return 0;
}

int enable_apuacc(enum DVFS_VOLTAGE_DOMAIN domain)
{
	return _enable_acc(domain, true);
}

void disable_apuacc(enum DVFS_VOLTAGE_DOMAIN domain)
{
	_enable_acc(domain, false);
	return;
}

int enable_apu_vcore_clksrc(void)
{
	int ret_all = 0;

	LOG_WRN("%s, ret = %d\n", __func__, ret_all);
	return ret_all;
}

int enable_apu_conn_clksrc(void)
{
	int ret_all = 0;

	// MNOC, uP
	enable_apupll(APUPLL1);

	// IOMMU
	enable_apupll(APUPLL2);

	if (ret_all)
		LOG_ERR("%s, ret = %d\n", __func__, ret_all);
	else
		LOG_DBG("%s, ret = %d\n", __func__, ret_all);

	return ret_all;
}

static void _init_acc(enum DVFS_VOLTAGE_DOMAIN domain)
{
	bool inverse = false;
	void *acc_set = NULL;
	void *acc_clr = NULL;
	void *aacc_set[APUSYS_BUCK_DOMAIN_NUM] = {APU_ACC_CONFG_SET1,
		APU_ACC_CONFG_SET2, APU_ACC_CONFG_SET4, APU_ACC_CONFG_SET5,
		APU_ACC_CONFG_SET0, APU_ACC_CONFG_SET7};
	void *aacc_clr[APUSYS_BUCK_DOMAIN_NUM] = {APU_ACC_CONFG_CLR1,
		APU_ACC_CONFG_CLR2, APU_ACC_CONFG_CLR4, APU_ACC_CONFG_CLR5,
		APU_ACC_CONFG_CLR0, APU_ACC_CONFG_CLR7};

	if (domain < V_VPU0 || domain >= APUSYS_BUCK_DOMAIN_NUM)
		return;

	if (domain == V_VPU1 || domain == V_MDLA1)
		inverse = true;

	acc_set = aacc_set[domain];
	acc_clr = aacc_clr[domain];

	if (inverse)
		writel(BIT(BIT_INVEN_OUT), acc_set);

	writel(BIT(BIT_SEL_APU),      acc_set);
	writel(BIT(BIT_CGEN_SOC),     acc_clr);
	writel(BIT(BIT_SEL_APU_DIV2), acc_set); /* default freq needed */
}

int enable_apu_device_clksrc(enum DVFS_USER user)
{
	int ret_all = 0;

	switch (user) {
	case VPU0:
	case VPU1:
		enable_apupll(NPUPLL);
		if (user == VPU0)
			enable_apuacc(V_VPU0);
		else
			enable_apuacc(V_VPU1);

		break;
	case MDLA0:
	case MDLA1:
		enable_apupll(APUPLL);
		if (user == MDLA0)
			enable_apuacc(V_MDLA0);
		else
			enable_apuacc(V_MDLA1);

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

void disable_apu_conn_clksrc(void)
{
	// IOMMU
	disable_apupll(APUPLL2);
	// MNOC, uP
	disable_apupll(APUPLL1);

	LOG_DBG("%s\n", __func__);
}

void disable_apu_device_clksrc(enum DVFS_USER user)
{
	switch (user) {
	case VPU0:
		disable_apuacc(V_VPU0);
		disable_apupll(NPUPLL);
		break;
	case VPU1:
		disable_apuacc(V_VPU1);
		disable_apupll(NPUPLL);
		break;
	case MDLA0:
		disable_apuacc(V_MDLA0);
		disable_apupll(APUPLL);
		break;
	case MDLA1:
		disable_apuacc(V_MDLA1);
		disable_apupll(APUPLL);
		break;
	default:
		LOG_ERR("%s illegal DVFS_USER: %d\n", __func__, user);
	}

	LOG_DBG("%s for DVFS_USER: %d\n", __func__, user);
}

#if 0
static unsigned int apu_get_dds(enum DVFS_FREQ freq,
	enum DVFS_VOLTAGE_DOMAIN domain)
{
	int opp = 0;

	for (opp = 0; opp < APUSYS_MAX_NUM_OPPS; opp++) {
		if (apusys_opps.opps[opp][domain].freq == freq)
			return apusys_opps.opps[opp][domain].dds;
	}

	LOG_DBG("%s freq %d find no dds\n",
		__func__, freq);
	return 0;
}

static enum DVFS_FREQ_POSTDIV apu_get_posdiv_power(enum DVFS_FREQ freq,
	enum DVFS_VOLTAGE_DOMAIN domain)
{
	int opp = 0;

	for (opp = 0; opp < APUSYS_MAX_NUM_OPPS; opp++) {
		if (apusys_opps.opps[opp][domain].freq == freq)
			return apusys_opps.opps[opp][domain].post_divider;
	}

	LOG_DBG("%s freq %d find no post divider\n",
		__func__, freq);
	return POSDIV_4;
}

static bool apu_get_div2(enum DVFS_FREQ freq, enum DVFS_VOLTAGE_DOMAIN domain)
{
	int opp = 0;

	for (opp = 0; opp < APUSYS_MAX_NUM_OPPS; opp++) {
		if (apusys_opps.opps[opp][domain].freq == freq)
			return apusys_opps.opps[opp][domain].div2;
	}

	LOG_DBG("%s freq %d find no div2\n",
		__func__, freq);
	return false;
}

int config_apupll_freq(enum DVFS_FREQ freq, enum DVFS_VOLTAGE_DOMAIN domain)
{
	int ret = 0;
	void *acc_clr0 = NULL, *acc_clr1 = NULL;
	void *acc_set0 = NULL, *acc_set1 = NULL;
	void *pll_con1 = NULL;
	struct clk *clk_apupll = NULL;
	enum DVFS_FREQ_POSTDIV posdiv_power = 0;
	unsigned int dds;
	bool div2;

	posdiv_power = apu_get_posdiv_power(freq, domain);
	dds = apu_get_dds(freq, domain);
	div2 = apu_get_div2(freq, domain);

	switch (domain) {
	case V_MDLA0: //MDLA
	case V_MDLA1:
		acc_clr0 = APU_ACC_CONFG_CLR4;
		acc_clr1 = APU_ACC_CONFG_CLR5;
		acc_set0 = APU_ACC_CONFG_SET4;
		acc_set1 = APU_ACC_CONFG_SET5;
		pll_con1 = APU_PLL4H_PLL1_CON1;
		clk_apupll = clk_apupll_apupll;

		ret = set_apu_clock_source(DVFS_FREQ_ACC_PARKING, V_MDLA0);
		ret = set_apu_clock_source(DVFS_FREQ_ACC_PARKING, V_MDLA1);
		break;
	case V_VPU0:
	case V_VPU1:
		acc_clr0 = APU_ACC_CONFG_CLR1;
		acc_clr1 = APU_ACC_CONFG_CLR2;
		acc_set0 = APU_ACC_CONFG_SET1;
		acc_set1 = APU_ACC_CONFG_SET2;
		pll_con1 = APU_PLL4H_PLL2_CON1;
		clk_apupll = clk_apupll_npupll;

		ret = set_apu_clock_source(DVFS_FREQ_ACC_PARKING, V_VPU0);
		ret = set_apu_clock_source(DVFS_FREQ_ACC_PARKING, V_VPU1);
		break;
	case V_APU_CONN:
		acc_clr0 = APU_ACC_CONFG_CLR0;
		acc_set0 = APU_ACC_CONFG_SET0;
		pll_con1 = APU_PLL4H_PLL3_CON1;
		clk_apupll = clk_apupll_apupll1;

		ret = set_apu_clock_source(DVFS_FREQ_ACC_PARKING, V_APU_CONN);
		break;
	case V_TOP_IOMMU:
		acc_clr0 = APU_ACC_CONFG_CLR7;
		acc_set0 = APU_ACC_CONFG_SET7;
		pll_con1 = APU_PLL4H_PLL4_CON1;
		clk_apupll = clk_apupll_apupll2;

		ret = set_apu_clock_source(DVFS_FREQ_ACC_PARKING, V_TOP_IOMMU);
		break;
	default:
		pr_info("[%s][%d] invalid input domain (%d)\n",
			__func__, __LINE__, domain);
		return -1;
	}

	clk_set_rate(clk_apupll, (div2) ? (freq * 1000 * 2) : (freq * 1000));

	if (div2 == true)
		DRV_WriteReg32(acc_set0, BIT(BIT_SEL_APU_DIV2));
	if ((div2 == true) && (acc_set1))
		DRV_WriteReg32(acc_set1, BIT(BIT_SEL_APU_DIV2));

	/*
	 * Switch back to APUPLL
	 * Only switch back to APUPLL while CG_APU on
	 * And clksrc is not APUPLL
	 */
	switch (domain) {
	case V_VPU0:
	case V_VPU1:
		if ((DRV_Reg32(acc_set0) & BIT(BIT_CGEN_APU)) &&
			!(DRV_Reg32(acc_set0) & BIT(BIT_SEL_APU))) {
			ret = set_apu_clock_source(DVFS_FREQ_ACC_APUPLL, V_VPU0);
			LOG_DBG("[%s][%d] domain %d, parking back to APUPLL\n",
				__func__, __LINE__, domain);
		}
		if ((DRV_Reg32(acc_set1) & BIT(BIT_CGEN_APU)) &&
			!(DRV_Reg32(acc_set1) & BIT(BIT_SEL_APU))) {
			ret = set_apu_clock_source(DVFS_FREQ_ACC_APUPLL, V_VPU1);
			LOG_DBG("[%s][%d] domain %d, parking back to APUPLL\n",
				__func__, __LINE__, domain);
		}
		break;
	case V_MDLA0:
	case V_MDLA1:
		if ((DRV_Reg32(acc_set0) & BIT(BIT_CGEN_APU)) &&
			!(DRV_Reg32(acc_set0) & BIT(BIT_SEL_APU))) {
			ret = set_apu_clock_source(DVFS_FREQ_ACC_APUPLL, V_MDLA0);
			LOG_DBG("[%s][%d] domain %d, parking back to APUPLL\n",
				__func__, __LINE__, domain);
		}
		if ((DRV_Reg32(acc_set1) & BIT(BIT_CGEN_APU)) &&
			!(DRV_Reg32(acc_set1) & BIT(BIT_SEL_APU))) {
			ret = set_apu_clock_source(DVFS_FREQ_ACC_APUPLL, V_MDLA1);
			LOG_DBG("[%s][%d] domain %d, parking back to APUPLL\n",
				__func__, __LINE__, domain);
		}
		break;
	case V_APU_CONN:
	case V_TOP_IOMMU:
		/*
		 * Top's clock always come from its' PLL
		 * Only park out when freq change, but park back when
		 * freq change finished immediately
		 */
		ret = set_apu_clock_source(DVFS_FREQ_ACC_APUPLL, domain);
		LOG_DBG("[%s][%d] domain %d, parking back to APUPLL\n",
			__func__, __LINE__, domain);
		break;
	default:
		pr_info("[%s][%d] invalid input domain (%d)\n",
			__func__, __LINE__, domain);
		return -1;
	}

	LOG_DBG("[%s][%d] set domain %d to freq %d\n",
		__func__, __LINE__, domain, freq);
	return ret;
}
#endif

/*
 * acc_clk_set_parent:ACC MUX select
 * 0. freq parameters here, only ACC clksrc is valid
 * 1. Switch between APUPLL <=> Parking (F26M, PARK)
 * 2. Turn on/off CG_F26M, CG_PARK, CG_SOC, but no CG_APU
 * 3. Clear APU Div2 while Parking
 * 4. Only use clksrc of APUPLL while ACC CG_APU is on
 */

#if 0
int set_apu_clock_source(enum DVFS_FREQ freq, enum DVFS_VOLTAGE_DOMAIN domain)
{
	void *acc_set = NULL;
	void *acc_clr = NULL;
	void *aacc_set[APUSYS_BUCK_DOMAIN_NUM] = {APU_ACC_CONFG_SET1,
		APU_ACC_CONFG_SET2, APU_ACC_CONFG_SET4, APU_ACC_CONFG_SET5,
		APU_ACC_CONFG_SET0, APU_ACC_CONFG_SET7};
	void *aacc_clr[APUSYS_BUCK_DOMAIN_NUM] = {APU_ACC_CONFG_CLR1,
		APU_ACC_CONFG_CLR2, APU_ACC_CONFG_CLR4, APU_ACC_CONFG_CLR5,
		APU_ACC_CONFG_CLR0, APU_ACC_CONFG_CLR7};

	switch (domain) {
	case V_VPU1:
	case V_VPU0:
	case V_MDLA0:
	case V_MDLA1:
	case V_APU_CONN:
	case V_TOP_IOMMU:
		acc_set = aacc_set[domain];
		acc_clr = aacc_clr[domain];
		break;
	default:
		return -1;
	}

	// Select park source
	switch (freq) {
	case DVFS_FREQ_ACC_PARKING:
		// Select park source
		DRV_WriteReg32(acc_set, BIT(BIT_SEL_PARK));
		DRV_WriteReg32(acc_clr, BIT(BIT_SEL_F26M));
		// Enable park cg
		DRV_WriteReg32(acc_set, BIT(BIT_CGEN_PARK));
		DRV_WriteReg32(acc_clr, BIT(BIT_CGEN_F26M) | BIT(BIT_CGEN_SOC));
		// Select park path
		DRV_WriteReg32(acc_clr, BIT(BIT_SEL_APU));
		// clear apu div 2
		DRV_WriteReg32(acc_clr, BIT(BIT_SEL_APU_DIV2));
		break;

	case DVFS_FREQ_ACC_APUPLL:
		// Select park path
		DRV_WriteReg32(acc_set, BIT(BIT_SEL_APU));
		// Clear park cg
		DRV_WriteReg32(acc_clr, BIT(BIT_CGEN_PARK) |
			BIT(BIT_CGEN_F26M) | BIT(BIT_CGEN_SOC));
		break;

	case DVFS_FREQ_ACC_26M:
	case DVFS_FREQ_NOT_SUPPORT:
	default:
		// Select park source
		DRV_WriteReg32(acc_set, BIT(BIT_SEL_F26M));
		DRV_WriteReg32(acc_clr, BIT(BIT_SEL_PARK));
		// Enable park cg
		DRV_WriteReg32(acc_set, BIT(BIT_CGEN_F26M));
		DRV_WriteReg32(acc_clr, BIT(BIT_CGEN_PARK) | BIT(BIT_CGEN_SOC));
		// Select park path
		DRV_WriteReg32(acc_clr, BIT(BIT_SEL_APU));
		// clear apu div 2
		DRV_WriteReg32(acc_clr, BIT(BIT_SEL_APU_DIV2));
		LOG_ERR("%s wrong freq : %d, force assign 26M\n",
							__func__, freq);
	}

	LOG_DBG("%s config domain %s to ACC %d\n",
		__func__, buck_domain_str[domain], freq);

	return 0;
}
#endif
static void get_acc_info(struct apu_power_info *info)
{
	void *acc_set[] = {APU_ACC_CONFG_SET0, APU_ACC_CONFG_SET1,
			   APU_ACC_CONFG_SET2, NULL,
			   APU_ACC_CONFG_SET4, APU_ACC_CONFG_SET5,
			   NULL,               APU_ACC_CONFG_SET7};
	int i = 0;

	for (i = 0; i < APUSYS_ACC_NUM; i++)
		if (acc_set[i])
			info->acc_status[i] = readl(acc_set[i]);
}

static void get_apu_freq(struct apu_power_info *info)
{
	unsigned int pll_freq[] = {info->apupll1_freq, info->npupll_freq,
				   info->npupll_freq,  0,
				   info->apupll_freq,  info->apupll_freq,
				   0,                  info->apupll2_freq};
	unsigned int park_pll_freq[] = {info->apupll2_freq, info->apupll1_freq,
					info->apupll1_freq, 0,
					info->apupll1_freq, info->apupll1_freq,
					0,                  info->apupll1_freq};
	unsigned int *freq[] = {&info->conn_freq,  &info->vpu0_freq,
				&info->vpu1_freq,  NULL,
				&info->mdla0_freq, &info->mdla1_freq,
				NULL,              &info->ipuif_freq};
	bool div2 = false;
	int i = 0;

	for (i = 0; i < APUSYS_ACC_NUM; i++) {
		if (freq[i] == NULL)
			continue;

		if (info->acc_status[i] & BIT(BIT_SEL_APU)) {
			div2 = ((info->acc_status[i] & BIT(BIT_SEL_APU_DIV2))
						== BIT(BIT_SEL_APU_DIV2));
			*freq[i] = div2 ? pll_freq[i] / 2 : pll_freq[i];
		} else {
			/* DIV 4 from parking source */
			*freq[i] = park_pll_freq[i] / 4;
		}
	}
}

// dump related frequencies of APUsys
void dump_frequency(struct apu_power_info *info, int print_log)
{
	int apupll_freq = 0;
	int npupll_freq = 0;
	int apupll1_freq = 0;
	int apupll2_freq = 0;
	int dump_div = 1;

	apupll_freq = clk_get_rate(clk_apupll_apupll);
	npupll_freq = clk_get_rate(clk_apupll_npupll);
	apupll1_freq = clk_get_rate(clk_apupll_apupll1);
	apupll2_freq = clk_get_rate(clk_apupll_apupll2);

	info->apupll_freq = apupll_freq / dump_div;
	info->npupll_freq = npupll_freq / dump_div;
	info->apupll1_freq = apupll1_freq / dump_div;
	info->apupll2_freq = apupll2_freq / dump_div;

	get_acc_info(info);
	get_apu_freq(info);

	dump_div = info->dump_div ? info->dump_div : 1;
	do_div(info->apupll_freq, dump_div * KHZ);
	do_div(info->npupll_freq, dump_div * KHZ);
	do_div(info->apupll2_freq, dump_div * KHZ);
	do_div(info->apupll1_freq, dump_div * KHZ);

	do_div(info->vpu0_freq, dump_div * KHZ);
	do_div(info->vpu1_freq, dump_div * KHZ);
	do_div(info->mdla0_freq, dump_div * KHZ);
	do_div(info->mdla1_freq, dump_div * KHZ);
	do_div(info->conn_freq, dump_div * KHZ);
	do_div(info->ipuif_freq, dump_div * KHZ);

	LOG_DBG("(apupll_freq, npupll_freq, apupll1_freq, apupll2_freq) = (%d, %d, %d, %d)\n",
		info->apupll_freq, info->npupll_freq, info->apupll1_freq, info->apupll2_freq);
	LOG_DBG("(vpu0_freq, vpu1_freq, mdla0_freq, mdla1_freq) = (%d, %d, %d, %d)\n",
		info->vpu0_freq, info->vpu1_freq,
		info->mdla0_freq, info->mdla1_freq);
	LOG_DBG("(conn_freq, ipuif_freq) = (%d, %d)\n",
		info->conn_freq, info->ipuif_freq);
}
EXPORT_SYMBOL(dump_frequency);

#endif // APUSYS_PLL_INSIDE
