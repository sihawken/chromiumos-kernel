/*
 * Copyright (c) 2014, Fuzhou Rockchip Electronics Co., Ltd
 * Author: Chris Zhong<zyw@rock-chips.com>
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 */

#include <linux/bug.h>
#include <linux/kernel.h>
#include "../ddr.h"
#include "../pm.h"

void delayus(u32 us)
{
	volatile u32 i;

	i = ((24 * us * 195 + 8191) / 8192);
	if (i)
		while (i--)
			;
}

static inline u32 readl(const void *addr)
{
	return *(volatile u32 *)addr;
}

static inline void writel(u32 val, void *addr)
{
	*(volatile u32 *)addr = val;
}

void  reset_dll(u32 *phy_addr)
{
	u32 reg[] = {DDR_PUBL_ACDLLCR, DDR_PUBL_DX0DLLCR, DDR_PUBL_DX1DLLCR,
		     DDR_PUBL_DX2DLLCR, DDR_PUBL_DX3DLLCR};
	u32 i;

	for (i = 0; i < ARRAY_SIZE(reg); i++)
		writel(readl(phy_addr + reg[i]) & ~DLLSRST, phy_addr + reg[i]);

	delayus(10);

	for (i = 0; i < ARRAY_SIZE(reg); i++)
		writel(readl(phy_addr + reg[i]) | DLLSRST, phy_addr + reg[i]);

	delayus(10);
}

static void phy_init(u32 *phy_addr)
{
	u32 val;

	val = readl(phy_addr + DDR_PUBL_PIR);

	val |= PIR_INIT | PIR_DLLSRST | PIR_DLLLOCK |
	       PIR_ZCAL | PIR_ITMSRST | PIR_CLRSR;

	writel(val, phy_addr + DDR_PUBL_PIR);

	delayus(1);

	while ((readl(phy_addr + DDR_PUBL_PGSR) &
		(PGSR_IDONE | PGSR_DLDONE | PGSR_ZCDONE)) !=
		(PGSR_IDONE | PGSR_DLDONE | PGSR_ZCDONE))
			;
}

static void memory_init(u32 *phy_addr)
{
	u32 val;

	val = readl(phy_addr + DDR_PUBL_PIR);

	val |= PIR_INIT | PIR_DRAMINIT | PIR_LOCKBYP |
	       PIR_ZCALBYP | PIR_CLRSR;

	writel(val, phy_addr + DDR_PUBL_PIR);

	delayus(1);
	while ((readl(phy_addr + DDR_PUBL_PGSR) & (PGSR_IDONE | PGSR_DLDONE))
	       != (PGSR_IDONE | PGSR_DLDONE))
			;
}

static void move_to_config_state(u32 *pctrl_addr, u32 *phy_addr)
{
	u32 state;

	while (1) {
		state = readl(pctrl_addr + DDR_PCTL_STAT) & PCTL_STAT_MSK;

		switch (state) {
		case LOW_POWER:
			writel(WAKEUP_STATE, pctrl_addr + DDR_PCTL_SCTL);
			while ((readl(pctrl_addr + DDR_PCTL_STAT) &
				PCTL_STAT_MSK) != ACCESS)
					;

			/* wait DLL lock */
			while ((readl(phy_addr + DDR_PUBL_PGSR) & PGSR_DLDONE)
				!= PGSR_DLDONE)
					;

			/* if at low power state,need wakeup first,
			 * and then enter the config
			 * so fallthrough here.
			 */
		case ACCESS:
		case INIT_MEM:
			writel(CFG_STATE, pctrl_addr + DDR_PCTL_SCTL);
			while ((readl(pctrl_addr + DDR_PCTL_STAT) &
				PCTL_STAT_MSK) != CONFIG)
					;
			break;
		case CONFIG:
			return;
		default:
			break;
		}
	}
}

static void move_to_access_state(u32 *pctrl_addr, u32 *phy_addr)
{
	u32 state;

	while (1) {
		state = readl(pctrl_addr + DDR_PCTL_STAT) & PCTL_STAT_MSK;

		switch (state) {
		case LOW_POWER:
			if (LP_TRIG_VAL(readl(pctrl_addr + DDR_PCTL_STAT)) == 1)
				return;

			writel(WAKEUP_STATE, pctrl_addr + DDR_PCTL_SCTL);
			while ((readl(pctrl_addr + DDR_PCTL_STAT) &
				PCTL_STAT_MSK) != ACCESS)
					;

			/* wait DLL lock */
			while ((readl(phy_addr + DDR_PUBL_PGSR) & PGSR_DLDONE)
				!= PGSR_DLDONE)
					;

			break;
		case INIT_MEM:
			writel(CFG_STATE, pctrl_addr + DDR_PCTL_SCTL);
			while ((readl(pctrl_addr + DDR_PCTL_STAT) &
				PCTL_STAT_MSK) != CONFIG)
					;
			 /* fallthrough here */
		case CONFIG:
			writel(GO_STATE,  pctrl_addr + DDR_PCTL_SCTL);
			while (1) {
				int val = readl(pctrl_addr + DDR_PCTL_STAT);

				if ((val & PCTL_STAT_MSK) == ACCESS)
					return;
				else if ((LP_TRIG_VAL(val) == 1) &&
					 ((val & PCTL_STAT_MSK) == LOW_POWER))
					return;
			}
		case ACCESS:
			return;
		default:
			break;
		}
	}
}

void register_restore(u32 *addr, struct reg_tab *tab, u32 size)
{
	u32 i;

	for (i = 0; i < size; i++) {
		writel(tab->val, addr + tab->addr);
		tab++;
	}
}

#define PMU_ADDR		0xff730000
#define PMU_PWRMODE_CON_ADDR	((void *)(PMU_ADDR + RK3288_PMU_PWRMODE_CON))

void ddr_reg_resume(struct ddr_save *ddr)
{
	u32 ch;

	for (ch = 0; ARRAY_SIZE(ddr->pctrl_addr); ch++) {
		/* DLL bypass */
		register_restore(ddr->phy_addr[ch], ddr->ddr_phy_dll[ch],
				 ARRAY_SIZE(ddr->ddr_phy_dll[ch]));

		reset_dll(ddr->phy_addr[ch]);

		/* ddr ctrl restore */
		register_restore(ddr->pctrl_addr[ch], ddr->ddr_ctrl_reg,
				 ARRAY_SIZE(ddr->ddr_ctrl_reg));

		/* ddr hy restore */
		register_restore(ddr->phy_addr[ch], ddr->ddr_phy_reg[ch],
				 ARRAY_SIZE(ddr->ddr_phy_reg[ch]));

		/* msch restore */
		register_restore(ddr->msch_addr[ch], ddr->ddr_msch_reg[ch],
				 ARRAY_SIZE(ddr->ddr_msch_reg[ch]));

		phy_init(ddr->phy_addr[ch]);

		/* power up ddr power */
		writel(POWER_UP_START, ddr->pctrl_addr[ch] + DDR_PCTL_POWCTL);
		while (!(readl(ddr->pctrl_addr[ch] + DDR_PCTL_POWSTAT) &
			 POWER_UP_DONE))
				;

		/* zqcr restore */
		register_restore(ddr->phy_addr[ch], ddr->ddr_phy_zqcr,
				 ARRAY_SIZE(ddr->ddr_phy_zqcr));

		memory_init(ddr->phy_addr[ch]);

		move_to_config_state(ddr->pctrl_addr[ch], ddr->phy_addr[ch]);

		move_to_access_state(ddr->pctrl_addr[ch], ddr->phy_addr[ch]);
	}

	/* disable retention */
	writel(readl(PMU_PWRMODE_CON_ADDR) |
	       DDR0IO_RET_DE_REQ | DDR0I1_RET_DE_REQ,
	       PMU_PWRMODE_CON_ADDR);

	delayus(1);
}
