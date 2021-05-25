// SPDX-License-Identifier: (GPL-2.0-only OR BSD-3-Clause)
//
// Copyright 2021 Mediatek
//
// Author: YC Hung <yc.hung@mediatek.com>
//
// Hardware interface for mt8195 DSP code loader

#include <linux/firmware.h>
#include <linux/of_platform.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/pm_domain.h>
#include <linux/delay.h>

#include <linux/module.h>
#include <sound/sof.h>
#include <sound/sof/xtensa.h>
#include "mt8195.h"

void hifixdsp_boot_sequence(u32 boot_addr)
{
	u32 val;

	/* ADSP bootup base */
	writel(boot_addr, DSP_ALTRESETVEC);

	/* pull high RunStall (set bit3 to 1) */
	val = readl(DSP_RESET_SW);
	val |= (0x1 << RUNSTALL);
	writel(val, DSP_RESET_SW);

	/* pull high StatVectorSel to use AltResetVec (set bit4 to 1) */
	val = readl(DSP_RESET_SW);
	val |= (0x1 << STATVECTOR_SEL);
	writel(val, DSP_RESET_SW);

	/* toggle  Dreset & BReset */
	/* pull high DReset & BReset */
	val = readl(DSP_RESET_SW);
	val |= (0x1 << BRESET_SW) | (0x1 << DRESET_SW);
	writel(val, DSP_RESET_SW);

	/* pull low DReset & BReset */
	val = readl(DSP_RESET_SW);
	val &= ~((u32)((0x1 << BRESET_SW) | (0x1 << DRESET_SW)));
	writel(val, DSP_RESET_SW);

	/* Enable PDebug */
	val = readl(DSP_PDEBUGBUS0);
	val |= (0x1 << PDEBUG_ENABLE);
	writel(val, DSP_PDEBUGBUS0);

	/* release RunStall (set bit3 to 0) */
	val = readl(DSP_RESET_SW);
	val &= ~((u32)(0x1 << RUNSTALL));
	writel(val, DSP_RESET_SW);
}

void hifixdsp_shutdown(void)
{
	u32 val;

	/* Clear to 0 firstly */
	val = 0x0;
	writel(val, DSP_RESET_SW);

	/* RUN_STALL pull high again to reset */
	val = readl(DSP_RESET_SW);
	val |= (0x1 << RUNSTALL);
	writel(val, DSP_RESET_SW);
}

