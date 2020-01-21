/*
 * Copyright (c) 2020 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See http://www.gnu.org/licenses/gpl-2.0.html for more details.
 */

#ifndef __DRAMC_H__
#define __DRAMC_H__

#define DRAMC_AO_RKCFG			0x034
#define DRAMC_AO_PD_CTRL		0x038
#define DRAMC_AO_MRS			0x05C
#define DRAMC_AO_SPCMD			0x060
#define DRAMC_AO_SPCMDCTRL		0x064
#define DRAMC_AO_DQSOSCR		0x0C8
#define DRAMC_AO_SHUSTATUS		0x0E4
#define DRAMC_AO_DQSOSCTHRD		0x854
#define DRAMC_AO_CKECTRL		0x024
#define DRAMC_AO_DQSOSC_PRD		0x868
#define DRAMC_AO_SHU1RK0_PI		0xA0C
#define DRAMC_AO_SHU1RK0_DQSOSC	0xA10
#define DRAMC_AO_SHU1RK1_PI     		0xB0C
#define DRAMC_AO_SHU1RK1_DQSOSC 	0xB10
#define DRAMC_NAO_MISC_STATUSA		0x80
#define DRAMC_NAO_SPCMDRESP		0x88
#define DRAMC_NAO_MRR_STATUS		0x8C
#define DDRPHY_SHU1_R0_B0_DQ7		0xE1C
#define DDRPHY_SHU1_R0_B1_DQ7		0xE6C
#define DDRPHY_SHU1_R1_B0_DQ7		0xF1C
#define DDRPHY_SHU1_R1_B1_DQ7		0xF6C

#define BYTE_CNT		2

enum {
	DRAMC_AO_CHA,
	DRAMC_AO_CHB,
	DRAMC_NAO_CHA ,
	DRAMC_NAO_CHB,
	PHY_AO_CHA,
	PHY_AO_CHB,
	PHY_NAO_CHA,
	PHY_NAO_CHB,
	DDR_REG_GROPU_CNT,
};

enum {
	CHANNEL_A = 0,
	CHANNEL_B,
	CHANNEL_CNT
};

enum {
	RANK_0 = 0,
	RANK_1,
	RANK_CNT
};

enum {
	DFS_SHUFFLE_1 = 0,
	DFS_SHUFFLE_2,
	DFS_SHUFFLE_3,
	DFS_SHUFFLE_CNT
};

enum dvfs_opp {
	OPP_UNREQ = -1,
	OPP_0 = 0,
	OPP_1,
	OPP_2,
	OPP_3,
	NUM_OPP,
};

enum TX_RESULT {
	TRACKING_DONE = 0,
	TX_TIMEOUT_MRR_ENABLE,
	TX_TIMEOUT_MRR_DISABLE,
	TX_TIMEOUT_DQSOSC,
	TX_TIMEOUT_DDRPHY,
	TX_FAIL_VARIATION,
	ZQCS_START_TIMEOUT,
	ZQCS_LATCH_TIMEOUT,
};

enum {
	LP4X_DDR1600 = 1600,
	LP4X_DDR2400 = 2400,
	LP4X_DDR3200 = 3200,
	LP4X_DDR3600 = 3600,
	LP4X_DDRFREQ_CNT,
};

struct mtk_dramc {
	bool  		is_emcp;
	void __iomem 	*dramc_ao_reg_base[CHANNEL_CNT];
	void __iomem 	*dramc_nao_reg_base[CHANNEL_CNT];
	void __iomem 	*ddrphy_ao_reg_base[CHANNEL_CNT];
	void __iomem 	*ddrphy_nao_reg_base[CHANNEL_CNT];
	void __iomem 	*scp_reg_base;
	struct device 	*dev;
	struct timer_list	timer;
};

#endif   /*__DRAMC_H__*/
