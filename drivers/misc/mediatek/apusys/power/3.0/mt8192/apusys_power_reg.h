/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#define REG_POLLING_TIMEOUT_ROUNDS	(50) // 50 * 10us = 500us

/**************************************************
 * APU_MBOX related register
 *************************************************/
#define	APU_MBOX6_DUMMY_1	(0x040)
#define	APU_MBOX6_DUMMY_2	(0x044)
#define	APU_MBOX6_DUMMY_3	(0x048)

/* pseudo register to swap info. */
#define	APU_FIXED_OPP	APU_MBOX6_DUMMY_1
#define	APU_CURR_OPP	APU_MBOX6_DUMMY_2
#define	APU_THERMAL_OPP	APU_MBOX6_DUMMY_3

/**************************************************
 * APU_RPC related register
 *************************************************/
#define	APU_RPC_TOP_CON		(0x000)
#define	APU_RPC_TOP_SEL		(0x004)
#define	APU_RPC_SW_FIFO_WE	(0x008)
#define	APU_RPC_INTF_PWR_RDY	(0x044)

#define REG_WAKEUP_SET		(BIT(8) | BIT(9) | BIT(10) | BIT(11))
#define REG_WAKEUP_CLR		(BIT(12) | BIT(13) | BIT(14) | BIT(15))

/**************************************************
 * APU_PCU related register
 *************************************************/
#if 0 /* MT8192 TODO*/
#define	APU_PCUTOP_BASE		(g_APU_PCUTOP_BASE)
#define	APU_PCU_PMIC_TAR_BUF	(void *)(APU_PCUTOP_BASE + 0x120)
#define	APU_PCU_PMIC_CUR_BUF	(void *)(APU_PCUTOP_BASE + 0x124)
#define APU_PCU_PMIC_STATUS	(void *)(APU_PCUTOP_BASE + 0x128)
#endif

/**************************************************
 * APU_VCORE related register
 *************************************************/
#define APU_VCORE_CG_CON	(0x000)
#define APU_VCORE_CG_SET	(0x004)
#define	APU_VCORE_CG_CLR	(0x008)

/**************************************************
 * APU CONN related register
 *************************************************/
#define APU_CONN_CG_CON		(0x000)
#define APU_CONN_CG_CLR		(0x008)

/**************************************************
 * APU CONN1 related register
 *************************************************/
#define APU_CONN1_CG_CON		(0x000)
#define APU_CONN1_CG_CLR		(0x008)

/**************************************************
 * APU CONN1 related register
 *************************************************/
#define APU_CONN1_CG_CON	(0x000)
#define APU_CONN1_CG_CLR	(0x008)

/**************************************************
 * PLL and related register
 *************************************************/
extern void *g_APU_PLL_BASE;
#define APU_PLL_BASE		(g_APU_PLL_BASE)
#define APU_PLL4H_PLL1_CON0	(void *)(APU_PLL_BASE + 0x008)
#define APU_PLL4H_PLL1_CON1	(void *)(APU_PLL_BASE + 0x00C)
#define APU_PLL4H_PLL1_CON3	(void *)(APU_PLL_BASE + 0x014)

#define APU_PLL4H_PLL2_CON0	(void *)(APU_PLL_BASE + 0x018)
#define APU_PLL4H_PLL2_CON1	(void *)(APU_PLL_BASE + 0x01C)
#define APU_PLL4H_PLL2_CON3	(void *)(APU_PLL_BASE + 0x024)

#define APU_PLL4H_PLL3_CON0	(void *)(APU_PLL_BASE + 0x028)
#define APU_PLL4H_PLL3_CON1	(void *)(APU_PLL_BASE + 0x02C)
#define APU_PLL4H_PLL3_CON3	(void *)(APU_PLL_BASE + 0x034)

#define APU_PLL4H_PLL4_CON0	(void *)(APU_PLL_BASE + 0x038)
#define APU_PLL4H_PLL4_CON1	(void *)(APU_PLL_BASE + 0x03C)
#define APU_PLL4H_PLL4_CON3	(void *)(APU_PLL_BASE + 0x044)

#define APU_PLL4H_FQMTR_CON0	(void *)(APU_PLL_BASE + 0x200)
#define APU_PLL4H_FQMTR_CON1	(void *)(APU_PLL_BASE + 0x204)

#define BIT_RG_PLL_EN		(0)
#define BIT_DA_PLL_SDM_PWR_ON	(0)
#define BIT_DA_PLL_SDM_ISO_EN	(1)
#define POSDIV_SHIFT		(24)

/**************************************************
 * ACC and related register
 *************************************************/
extern void *g_APU_ACC_BASE;
#define APU_ACC_BASE		(g_APU_ACC_BASE)
#define APU_ACC_CONFG_SET0	(void *)(APU_ACC_BASE + 0x000)
#define APU_ACC_CONFG_SET1	(void *)(APU_ACC_BASE + 0x004)
#define APU_ACC_CONFG_SET2	(void *)(APU_ACC_BASE + 0x008)
#define APU_ACC_CONFG_SET4	(void *)(APU_ACC_BASE + 0x010)
#define APU_ACC_CONFG_SET5	(void *)(APU_ACC_BASE + 0x014)
#define APU_ACC_CONFG_SET7	(void *)(APU_ACC_BASE + 0x01C)

#define APU_ACC_CONFG_CLR0	(void *)(APU_ACC_BASE + 0x040)
#define APU_ACC_CONFG_CLR1	(void *)(APU_ACC_BASE + 0x044)
#define APU_ACC_CONFG_CLR2	(void *)(APU_ACC_BASE + 0x048)
#define APU_ACC_CONFG_CLR4	(void *)(APU_ACC_BASE + 0x050)
#define APU_ACC_CONFG_CLR5	(void *)(APU_ACC_BASE + 0x054)
#define APU_ACC_CONFG_CLR7	(void *)(APU_ACC_BASE + 0x05C)

#define APU_ACC_FM_CONFG_SET	(void *)(APU_ACC_BASE + 0x0C0)
#define APU_ACC_FM_CONFG_CLR	(void *)(APU_ACC_BASE + 0x0C4)
#define APU_ACC_FM_SEL		(void *)(APU_ACC_BASE + 0x0C8)
#define APU_ACC_FM_CNT		(void *)(APU_ACC_BASE + 0x0CC)

#define BIT_LOOP_REF		(16)
#define BIT_CLKEN		(0)
#define BIT_FUNCEN		(1)
#define BIT_FM_DONE		(4)

#define BIT_CGEN_F26M		(0)
#define BIT_CGEN_PARK		(1)
#define BIT_CGEN_SOC		(2)
#define BIT_CGEN_APU		(3)
#define BIT_CGEN_OUT		(4)
#define BIT_SEL_PARK		(8)
#define BIT_SEL_F26M		(9)
#define BIT_SEL_APU_DIV2	(10)
#define BIT_SEL_APU		(11)
#define BIT_SEL_PARK_SRC_OUT	(12)
#define BIT_INVEN_OUT		(15)

/**************************************************
 * APU engine related register
 *************************************************/
#define APU0_APU_CG_CON			(0x100)
#define APU1_APU_CG_CON			(0x100)
#define APU_MDLA0_APU_MDLA_CG_CON	(0x000)
#define APU_MDLA1_APU_MDLA_CG_CON	(0x000)

/**************************************************
 * SPM and related register
 *************************************************/
#define SPM_OTHER_PWR_STATUS	(0x198)
#define SPM_EXT_BUCK_ISO	(0x3EC)
#define SPM_CROSS_WAKE_M01_REQ	(0x670)
#define APMCU_WAKEUP_APU	(0x1 << 0)
