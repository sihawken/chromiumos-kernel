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

#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/regmap.h>
#include "pm.h"
#include "embedded/rockchip_resume.h"

struct ddr_reg_base {
	void __iomem *pctrl_addr[2];
	void __iomem *phy_addr[2];
	void __iomem *msch_addr[2];
};

static const u32 ddr_phy_dll[] = {
	DDR_PUBL_DLLGCR,
	DDR_PUBL_ACDLLCR,
	DDR_PUBL_DX0DLLCR,
	DDR_PUBL_DX1DLLCR,
	DDR_PUBL_DX2DLLCR,
	DDR_PUBL_DX3DLLCR,
	DDR_PUBL_PIR,
};

static const u32 ddr_ctrl_reg[] = {
	DDR_PCTL_TOGCNT1U,
	DDR_PCTL_TINIT,
	DDR_PCTL_TEXSR,
	DDR_PCTL_TINIT,
	DDR_PCTL_TRSTH,
	DDR_PCTL_TOGCNT100N,
	DDR_PCTL_TREFI,
	DDR_PCTL_TMRD,
	DDR_PCTL_TRFC,
	DDR_PCTL_TRP,
	DDR_PCTL_TRTW,
	DDR_PCTL_TAL,
	DDR_PCTL_TCL,
	DDR_PCTL_TCWL,
	DDR_PCTL_TRAS,
	DDR_PCTL_TRC,
	DDR_PCTL_TRCD,
	DDR_PCTL_TRRD,
	DDR_PCTL_TRTP,
	DDR_PCTL_TWR,
	DDR_PCTL_TWTR,
	DDR_PCTL_TEXSR,
	DDR_PCTL_TXP,
	DDR_PCTL_TXPDLL,
	DDR_PCTL_TZQCS,
	DDR_PCTL_TZQCSI,
	DDR_PCTL_TDQS,
	DDR_PCTL_TCKSRE,
	DDR_PCTL_TCKSRX,
	DDR_PCTL_TCKE,
	DDR_PCTL_TMOD,
	DDR_PCTL_TRSTL,
	DDR_PCTL_TZQCL,
	DDR_PCTL_TMRR,
	DDR_PCTL_TCKESR,
	DDR_PCTL_TDPD,
	DDR_PCTL_SCFG,
	DDR_PCTL_CMDTSTATEN,
	DDR_PCTL_MCFG1,
	DDR_PCTL_MCFG,
	DDR_PCTL_DFITCTRLDELAY,
	DDR_PCTL_DFIODTCFG,
	DDR_PCTL_DFIODTCFG1,
	DDR_PCTL_DFIODTRANKMAP,
	DDR_PCTL_DFITPHYWRDATA,
	DDR_PCTL_DFITPHYWRLAT,
	DDR_PCTL_DFITRDDATAEN,
	DDR_PCTL_DFITPHYRDLAT,
	DDR_PCTL_DFITPHYUPDTYPE0,
	DDR_PCTL_DFITPHYUPDTYPE1,
	DDR_PCTL_DFITPHYUPDTYPE2,
	DDR_PCTL_DFITPHYUPDTYPE3,
	DDR_PCTL_DFITCTRLUPDMIN,
	DDR_PCTL_DFITCTRLUPDMAX,
	DDR_PCTL_DFITCTRLUPDDLY,
	DDR_PCTL_DFIUPDCFG,
	DDR_PCTL_DFITREFMSKI,
	DDR_PCTL_DFITCTRLUPDI,
	DDR_PCTL_DFISTCFG0,
	DDR_PCTL_DFISTCFG1,
	DDR_PCTL_DFITDRAMCLKEN,
	DDR_PCTL_DFITDRAMCLKDIS,
	DDR_PCTL_DFISTCFG2,
	DDR_PCTL_DFILPCFG0,
};

static const u32 ddr_phy_reg[] = {
	DDR_PUBL_DTPR0,
	DDR_PUBL_DTPR1,
	DDR_PUBL_DTPR2,
	DDR_PUBL_MR0,
	DDR_PUBL_MR1,
	DDR_PUBL_MR2,
	DDR_PUBL_MR3,
	DDR_PUBL_PGCR,
	DDR_PUBL_PTR0,
	DDR_PUBL_PTR1,
	DDR_PUBL_PTR2,
	DDR_PUBL_ACIOCR,
	DDR_PUBL_DXCCR,
	DDR_PUBL_DSGCR,
	DDR_PUBL_DCR,
	DDR_PUBL_ODTCR,
	DDR_PUBL_DTAR,
	DDR_PUBL_DX0GCR,
	DDR_PUBL_DX1GCR,
	DDR_PUBL_DX2GCR,
	DDR_PUBL_DX3GCR,
	DDR_PUBL_DX0DQTR,
	DDR_PUBL_DX0DQSTR,
	DDR_PUBL_DX1DQTR,
	DDR_PUBL_DX1DQSTR,
	DDR_PUBL_DX2DQTR,
	DDR_PUBL_DX2DQSTR,
	DDR_PUBL_DX3DQTR,
	DDR_PUBL_DX3DQSTR,
};

static const u32 ddr_msch_reg[] = {
	DDR_MSCH_DDRCONF,
	DDR_MSCH_DDRTIMING,
	DDR_MSCH_DDRMODE,
	DDR_MSCH_READLATENCY,
	DDR_MSCH_ACTIVATE,
	DDR_MSCH_DEVTODEV,
};

static const u32 ddr_phy_zqcr[] = {
	DDR_PUBL_ZQ0CR0,
	DDR_PUBL_ZQ1CR0,
};

static struct ddr_save gddr_save;

static struct ddr_reg_base gddr_reg_base;

static void ddr_reg_save(void __iomem *regbase, const u32 reg[],
			struct reg_tab *tab, u32 size)
{
	u32 i;

	for (i = 0; i < size; i++) {
		tab->addr = reg[i];
		tab->val = readl_relaxed(regbase + reg[i]);
		tab++;
	}
}

void ddr_save(u32 addr)
{
	struct rockchip_resume_params *params =
			(struct rockchip_resume_params *)addr;

	/* ddr ctrl save */
	ddr_reg_save(gddr_reg_base.pctrl_addr[0], ddr_ctrl_reg,
		     gddr_save.ddr_ctrl_reg, ARRAY_SIZE(ddr_ctrl_reg));

	/* ddr phy 0 save */
	ddr_reg_save(gddr_reg_base.phy_addr[0], ddr_phy_reg,
		     gddr_save.ddr_phy_reg[0], ARRAY_SIZE(ddr_phy_reg));
	ddr_reg_save(gddr_reg_base.phy_addr[0], ddr_phy_dll,
		     gddr_save.ddr_phy_dll[0], ARRAY_SIZE(ddr_phy_dll));
	ddr_reg_save(gddr_reg_base.phy_addr[0], ddr_phy_zqcr,
		     gddr_save.ddr_phy_zqcr, ARRAY_SIZE(ddr_phy_zqcr));

	/* msch 0 save */
	ddr_reg_save(gddr_reg_base.msch_addr[0], ddr_msch_reg,
		     gddr_save.ddr_msch_reg[0], ARRAY_SIZE(ddr_msch_reg));

	/* ddr phy 1 save */
	ddr_reg_save(gddr_reg_base.phy_addr[1], ddr_phy_reg,
		     gddr_save.ddr_phy_reg[1], ARRAY_SIZE(ddr_phy_reg));
	ddr_reg_save(gddr_reg_base.phy_addr[1], ddr_phy_dll,
		     gddr_save.ddr_phy_dll[1], ARRAY_SIZE(ddr_phy_dll));

	/* msch 1 save */
	ddr_reg_save(gddr_reg_base.msch_addr[1], ddr_msch_reg,
		     gddr_save.ddr_msch_reg[1], ARRAY_SIZE(ddr_msch_reg));

	memcpy(&params->ddr_save, &gddr_save, sizeof(gddr_save));
}

int ddr_save_init(void)
{
	struct device_node *node;
	struct resource res;
	void __iomem *reg_base;
	u32 i;

	node = of_find_compatible_node(NULL, NULL, "rockchip,rk3288-dmc");
	if (!node) {
		pr_err("%s: could not find dmc dt node\n", __func__);
		return -1;
	}

	for (i = 0; i < 4; i++) {
		reg_base = of_iomap(node, i);
		if (!reg_base) {
			pr_err("%s: could not map dmc base\n", __func__);
			return -1;
		}

		if (of_address_to_resource(node, i, &res)) {
			pr_err("%s: could not get dmc phy addr\n", __func__);
			return -1;
		}

		if (i % 2) {
			gddr_reg_base.phy_addr[i/2] = reg_base;
			gddr_save.phy_addr[i/2] = (u32 *)res.start;
		} else {
			gddr_reg_base.pctrl_addr[i/2] = reg_base;
			gddr_save.pctrl_addr[i/2] = (u32 *)res.start;
		}
	}

	node = of_find_compatible_node(NULL, NULL, "rock-chip,rk3288-noc");
	if (!node) {
		pr_err("%s: could not find dmc dt node\n", __func__);
		return -1;
	}

	reg_base = of_iomap(node, 0);
	if (!reg_base) {
		pr_err("%s: could not map msch base\n", __func__);
		return -1;
	}

	if (of_address_to_resource(node, 0, &res)) {
		pr_err("%s: could not get msch phy addr\n", __func__);
		return -1;
	}
	gddr_reg_base.msch_addr[0] = reg_base;
	gddr_save.msch_addr[0] = (u32 *)res.start;

	gddr_reg_base.msch_addr[1] = reg_base + 0x80;
	gddr_save.msch_addr[1] = (u32 *)(res.start + 0x80);

	return 0;
}
