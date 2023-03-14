/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#ifndef APU_PWR_H
#define APU_PWR_H

#include <linux/rpmsg.h>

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
	struct device *dev;
	const struct apupwr_plat_data *plat_data;
	void __iomem *regs[APUPW_MAX_REGS];
	unsigned int phy_addr[APUPW_MAX_REGS];

	/* rpmsg struct for power ipi */
	struct rpmsg_driver tx_rpmsg_driver;
	struct rpmsg_device *tx_rpmsg_device;

	/* debug */
	struct dentry *dbg_root;
};

/* request send from AP to uP */
enum apupwr_rpmsg_cmd {
	APUPWR_DEV_CTL,
	APUPWR_DEV_SET_OPP,
	APUPWR_DUMP_OPP_TBL,
	APUPWR_DUMP_OPP_TBL2,
	APUPWR_CURR_STATUS,
	APUPWR_PWR_PROFILING,
	APUPWR_CLK_SET_RATE,
	APUPWR_BUK_SET_VOLT,
	APUPWR_ARE_DBG,
	APUPWR_DPIDLE_SKIP,
	APUPWR_RPMSG_CMD_MAX,
};

/* power cmd format (from AP to uP) */
struct apupwr_rpmsg_data {
	enum apupwr_rpmsg_cmd cmd;
	int data0;
	int data1;
	int data2;
	int data3;
};

/* send a apu_power_rpmsg message to remote side */
int apu_power_tx_send(struct apu_power *apupwr,
		      struct apupwr_rpmsg_data *rpmsg_data,
		      int timeout);

void test_ipi_wakeup_apu(struct apu_power *apupwr);
enum apupwr_rpmsg_cmd get_curr_rpmsg_cmd(struct apu_power *apupwr);
int apu_power_ipi_init(struct apu_power *apupwr);
void apu_power_ipi_exit(struct apu_power *apupwr);


#if IS_ENABLED(CONFIG_MTK_APUSYS_DEBUG)
void apu_power_debugfs_init(struct apu_power *apupwr);
void apu_power_debugfs_exit(void);
#else
static inline void apu_power_debugfs_init(struct apu_power *apupwr) { }
static inline void apu_power_debugfs_exit(void) { }
#endif
#endif
