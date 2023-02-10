/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#ifndef __MT8188_APUPWR_H__
#define __MT8188_APUPWR_H__

#include <linux/io.h>
#include <linux/clk.h>

#define APU_POWER_BRING_UP	(0) /* pwr all on in kernel */
#define DEBUG_DUMP_REG		(0) /* dump overall apu registers for debug */
#define THERMAL_TEMP_UPDATE	(0) /* 1: update apu temperature periodically */
#define APUPW_DUMP_FROM_APMCU	(0) /* 1: dump reg from APMCU, 0: from ATF */

#define VAPU_DEF_VOLT		(opp_tbl->opp[0].vapu)
#define VSRAM_DEF_VOLT		((VAPU_DEF_VOLT > VSRAM_CON_SAFE_VOLT) ?	\
					VSRAM_CON_SAFE_VOLT_H		\
						: VSRAM_CON_SAFE_VOLT)
#define USER_MAX_OPP_VAL	(0) /* fastest speed user can specify */
#define TURBO_BOOST_OPP		USER_MAX_OPP_VAL
#define TURBO_BOOST_VAL		(100)
#define MTK_POLL_DELAY_US	(10)
#define MTK_POLL_TIMEOUT	USEC_PER_SEC

#define VSRAM_CON_SAFE_VOLT	(750000)
#define VSRAM_CON_SAFE_VOLT_H	(800000)

/* MHZ */
#define MDLA_DEFAULT_FREQ	(opp_tbl->opp[0].pll_freq[PLL_DLA] / 1000)
#define MVPU_DEFAULT_FREQ	(opp_tbl->opp[0].pll_freq[PLL_VPU] / 1000)
#define MNOC_DEFAULT_FREQ	(opp_tbl->opp[0].pll_freq[PLL_CONN] / 1000)

#define TEMP_UPDATE_TIME	(3000) /* update apu temperature time */

/* log lvl */
enum {
	APUSYS_PWR_LOG_ERR,
	APUSYS_PWR_LOG_WARN,
	APUSYS_PWR_LOG_INFO,
	APUSYS_PWR_LOG_DEBUG,
	APUSYS_PWR_LOG_VERBOSE,
};

#define LOG_DBG(format, args...) \
	do { \
		if (g_pwr_log_level >= APUSYS_PWR_LOG_DEBUG) \
			pr_info("[apu_top_3] " format, ##args); \
	} while (0)

enum smc_rcx_pwr_op {
	SMC_RCX_PWR_AFC_EN = 0,
	SMC_RCX_PWR_WAKEUP_RPC,
	SMC_RCX_PWR_CG_EN,
};

enum smc_pwr_dump {
	SMC_PWR_DUMP_RPC = 0,
	SMC_PWR_DUMP_PCU,
	SMC_PWR_DUMP_ARE,
	SMC_PWR_DUMP_ALL,
};

enum t_acx_id {
	ACX0 = 0,
	CLUSTER_NUM,
	RCX,
};

enum t_dev_id {
	VPU0 = 0,
	DLA0,
	DLA1,
	DEVICE_NUM,
};

enum apu_clksrc_id {
	PLL_CONN = 0, /* MNOC */
	PLL_UP,
	PLL_VPU,
	PLL_DLA,
	PLL_NUM,
};

enum apu_buck_id {
	BUCK_VAPU = 0,
	BUCK_VSRAM,
	BUCK_VCORE,
	BUCK_NUM,
};

enum dvfs_device_id {
	DVFS_DEV_MVPU = 0,
	DVFS_DEV_MDLA,
	DVFS_DEV_MAX,
};

enum apupw_reg {
	sys_spm,
	bcrm_fmem_pdn,
	apu_rcx,
	apu_vcore,
	apu_md32_mbox,
	apu_rpc,
	apu_pcu,
	apu_ao_ctl,
	apu_pll,
	apu_acc,
	apu_are0,
	apu_are1,
	apu_are2,
	apu_acx0,
	apu_acx0_rpc_lite,
	APUPW_MAX_REGS,
};

struct apu_power {
	void __iomem *regs[APUPW_MAX_REGS];
	unsigned int phy_addr[APUPW_MAX_REGS];
};

struct rpc_status_dump {
	uint32_t rpc_reg_status;
	uint32_t conn_reg_status;
	uint32_t vcore_reg_status;	/* rpc_lite bypss this */
};

void mt8188_apu_dump_rpc_status(enum t_acx_id id, struct rpc_status_dump *dump);

/* RPC offset define */
#define APU_RPC_INTF_PWR_RDY      0x0044

/* ARE offset define */
#define APU_ARE_ETRY0_SRAM_H    0x0C00
#define APU_ARE_ETRY0_SRAM_L    0x0800

/* vcore offset define */
#define APUSYS_VCORE_CG_CON     0x0000
#define APUSYS_VCORE_CG_SET     0x0004
#define APUSYS_VCORE_CG_CLR     0x0008
#define APUSYS_VCORE_SW_RST     0x000C

/* rcx offset define */
#define APU_RCX_CG_CON          0x0000
#define APU_RCX_CG_SET          0x0004
#define APU_RCX_CG_CLR          0x0008
#define APU_RCX_SW_RST          0x000C

/* acx 0/1 offset define */
#define APU_ACX_CONN_CG_CON     0x3C000
#define APU_ACX_CONN_CG_CLR     0x3C008
#endif /* __MT8188_APUPWR_H__ */
