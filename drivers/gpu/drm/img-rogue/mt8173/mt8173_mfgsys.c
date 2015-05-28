/*
* Copyright (c) 2014 MediaTek Inc.
* Author: Chiawen Lee <chiawen.lee@mediatek.com>
*
* This program is free software; you can redistribute it and/or modify
* it under the terms of the GNU General Public License version 2 as
* published by the Free Software Foundation.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*/
#include <linux/delay.h>
#include <linux/mutex.h>
#include <linux/clk.h>
#include <linux/io.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/of_address.h>
#include <linux/regulator/consumer.h>
#include <linux/pm_runtime.h>

#include "pvrsrv_error.h"

#include "mt8173_mfgsys.h"
#include "mt8173_mfgdvfs.h"

static char *top_mfg_clk_name[] = {
	"mfg_mem_in_sel",
	"mfg_axi_in_sel",
	"top_axi",
	"top_mem",
	"top_mfg",
};
#define MAX_TOP_MFG_CLK ARRAY_SIZE(top_mfg_clk_name)

/* TODO : this data should be attached to platform device */
struct mtk_mfg_base *mfg_base;

#define REG_MFG_AXI BIT(0)
#define	REG_MFG_MEM BIT(1)
#define	REG_MFG_G3D BIT(2)
#define	REG_MFG_26M BIT(3)
#define	REG_MFG_ALL (REG_MFG_AXI | REG_MFG_MEM | REG_MFG_G3D | REG_MFG_26M)

#define REG_MFG_CG_STA 0x00
#define REG_MFG_CG_SET 0x04
#define REG_MFG_CG_CLR 0x08

static void mtk_mfg_set_clock_gating(void)
{
	writel(REG_MFG_ALL, mfg_base->reg_base + REG_MFG_CG_SET);
}

static void mtk_mfg_clr_clock_gating(void)
{
	writel(REG_MFG_ALL, mfg_base->reg_base + REG_MFG_CG_CLR);
}

static int MtkEnableMfgClock(void)
{
	int i;

	mtk_mfg_debug("MtkEnableMfgClock Begin\n");

	pm_runtime_get_sync(&mfg_base->pdev->dev);
	for (i = 0; i < MAX_TOP_MFG_CLK; i++)
		clk_prepare_enable(mfg_base->top_clk[i]);
	mtk_mfg_clr_clock_gating();

	mtk_mfg_debug("MtkEnableMfgClock  end...\n");
	return PVRSRV_OK;
}

static int MtkDisableMfgClock(void)
{
	int i;

	mtk_mfg_debug("MtkDisableMfgClock Begin\n");

	mtk_mfg_set_clock_gating();
	for (i = MAX_TOP_MFG_CLK - 1; i >= 0; i--)
		clk_disable_unprepare(mfg_base->top_clk[i]);
	pm_runtime_put_sync(&mfg_base->pdev->dev);

	mtk_mfg_debug("MtkDisableMfgClock end\n");
	return PVRSRV_OK;
}

static int MTKEnableHWAPM(void)
{
	mtk_mfg_debug("MTKEnableHWAPM...\n");
	writel(0x003c3d4d, mfg_base->reg_base + 0x24);
	writel(0x4d45440b, mfg_base->reg_base + 0x28);
	writel(0x7a710184, mfg_base->reg_base + 0xe0);
	writel(0x835f6856, mfg_base->reg_base + 0xe4);
	writel(0x002b0234, mfg_base->reg_base + 0xe8);
	writel(0x80000000, mfg_base->reg_base + 0xec);
	writel(0x08000000, mfg_base->reg_base + 0xa0);
	return PVRSRV_OK;
}


static int MTKDisableHWAPM(void)
{
	mtk_mfg_debug("MTKDisableHWAPM...\n");
	writel(0x00, mfg_base->reg_base + 0x24);
	writel(0x00, mfg_base->reg_base + 0x28);
	writel(0x00, mfg_base->reg_base + 0xe0);
	writel(0x00, mfg_base->reg_base + 0xe4);
	writel(0x00, mfg_base->reg_base + 0xe8);
	writel(0x00, mfg_base->reg_base + 0xec);
	writel(0x00, mfg_base->reg_base + 0xa0);

	return PVRSRV_OK;
}

static DEFINE_MUTEX(g_DevPreMutex);
static DEFINE_MUTEX(g_DevPostMutex);

static int mtk_mfg_get_opp_table(struct platform_device *pdev)
{
	const struct property *prop;
	int i, nr;
	const __be32 *val;

	prop = of_find_property(pdev->dev.of_node, "operating-points", NULL);
	if (!prop)
		return -ENODEV;
	if (!prop->value)
		return -ENODATA;
	/*
	 * Each OPP is a set of tuples consisting of frequency and
	 * voltage like <freq-kHz vol-uV>.
	 */
	nr = prop->length / sizeof(u32);
	if (nr % 2) {
		dev_err(&pdev->dev, "Invalid OPP list\n");
		return -EINVAL;
	}

	mfg_base->fv_table_length = nr / 2;
	mfg_base->fv_table = devm_kcalloc(&pdev->dev,
					    mfg_base->fv_table_length,
					    sizeof(*mfg_base->fv_table),
					    GFP_KERNEL);
	if (!mfg_base->fv_table)
		return -ENOMEM;

	val = prop->value;

	for (i = 0; i < mfg_base->fv_table_length; ++i) {
		u32 freq = be32_to_cpup(val++);
		u32 volt = be32_to_cpup(val++);

		mfg_base->fv_table[i].freq = freq;
		mfg_base->fv_table[i].volt = volt;

		dev_info(&pdev->dev, "freq:%d kHz volt:%d uV\n", freq, volt);
	}

	return 0;
}

int mtk_mfg_bind_device_resource(struct platform_device *pdev)
{
	int i, err;
	int len = sizeof(struct clk *) * MAX_TOP_MFG_CLK;

	mfg_base->top_clk = devm_kzalloc(&pdev->dev, len, GFP_KERNEL);
	if (!mfg_base->top_clk)
		return -ENOMEM;

	mfg_base->reg_base = of_iomap(pdev->dev.of_node, 1);
	if (!mfg_base->reg_base) {
		mtk_mfg_debug("Unable to ioremap registers pdev %p\n", pdev);
		return -ENOMEM;
	}

	mfg_base->mmpll = devm_clk_get(&pdev->dev, "mmpll_clk");
	if (IS_ERR(mfg_base->mmpll)) {
		dev_err(&pdev->dev, "get mmpll_clk failed\n");
		/* if no mmpll, keep going but no freq/voltage modified */
		mfg_base->mfgsys_control = MFGSYS_NO_RESOURCE;
	}
#if MTK_GPU_DVFS_SUPPORT
	else
		mfg_base->mfgsys_control = MFGSYS_TRY_DVFS;
#endif
	for (i = 0; i < MAX_TOP_MFG_CLK; i++) {
		mfg_base->top_clk[i] = devm_clk_get(&pdev->dev,
						      top_mfg_clk_name[i]);
		if (IS_ERR(mfg_base->top_clk[i])) {
			err = PTR_ERR(mfg_base->top_clk[i]);
			dev_err(&pdev->dev, "devm_clk_get %s failed !!!\n",
				top_mfg_clk_name[i]);
			goto err_iounmap_reg_base;
		}
	}

	mfg_base->vgpu = devm_regulator_get(&pdev->dev, "mfgsys-power");
	if (IS_ERR(mfg_base->vgpu)) {
		err = PTR_ERR(mfg_base->vgpu);
		goto err_iounmap_reg_base;
	}

	if (regulator_enable(mfg_base->vgpu)) {
		mfg_base->mfgsys_control = MFGSYS_NO_RESOURCE;
		dev_err(&pdev->dev, "failed to enable regulator vgpu\n");
	}

	if (mtk_mfg_get_opp_table(pdev)) {
		mtk_mfg_debug("Unable to get opp table\n");
		mfg_base->mfgsys_control &= ~MFGSYS_TRY_DVFS;
	}

	pm_runtime_enable(&pdev->dev);
	mfg_base->pdev = pdev;

	return 0;

err_iounmap_reg_base:
	iounmap(mfg_base->reg_base);
	return err;
}

int mtk_mfg_unbind_device_resource(struct platform_device *pdev)
{
	iounmap(mfg_base->reg_base);

	regulator_disable(mfg_base->vgpu);
	pm_runtime_disable(&pdev->dev);
	mfg_base->pdev = NULL;

	return 0;
}

static PVRSRV_DEV_POWER_STATE g_eCurrPowerState = PVRSRV_DEV_POWER_STATE_ON;
static PVRSRV_DEV_POWER_STATE g_eNewPowerState = PVRSRV_DEV_POWER_STATE_DEFAULT;

void MTKSysSetInitialPowerState(void)
{
	mtk_mfg_debug("MTKSysSetInitialPowerState ---\n");
}

void MTKSysRestoreInitialPowerState(void)
{
	mtk_mfg_debug("MTKSysRestoreInitialPowerState ---\n");
}

PVRSRV_ERROR MTKSysDevPrePowerState(PVRSRV_DEV_POWER_STATE eNewPowerState,
				    PVRSRV_DEV_POWER_STATE eCurrentPowerState,
				    IMG_BOOL bForced)
{
	mtk_mfg_debug("MTKSysDevPrePowerState (%d->%d), bForced = %d\n",
		      eCurrentPowerState, eNewPowerState, bForced);

	mutex_lock(&g_DevPreMutex);

	if (PVRSRV_DEV_POWER_STATE_OFF == eNewPowerState
	    && PVRSRV_DEV_POWER_STATE_ON == eCurrentPowerState)	{
		MTKDisableHWAPM();
		MtkDisableMfgClock();
	} else if (PVRSRV_DEV_POWER_STATE_ON == eNewPowerState
		   && PVRSRV_DEV_POWER_STATE_OFF == eCurrentPowerState) {
		MtkEnableMfgClock();
		MTKEnableHWAPM();
	} else {
		mtk_mfg_debug("MTKSysDevPrePowerState do nothing!\n");
	}

	g_eCurrPowerState = eCurrentPowerState;
	g_eNewPowerState = eNewPowerState;

	mutex_unlock(&g_DevPreMutex);
	return PVRSRV_OK;
}

PVRSRV_ERROR MTKSysDevPostPowerState(PVRSRV_DEV_POWER_STATE eNewPowerState,
				     PVRSRV_DEV_POWER_STATE eCurrentPowerState,
				     IMG_BOOL bForced)
{
	/* Post power sequence move to PrePowerState */
	return PVRSRV_OK;

	mtk_mfg_debug("MTKSysDevPostPowerState (%d->%d)\n",
		      eCurrentPowerState, eNewPowerState);

	mutex_lock(&g_DevPostMutex);

	if (PVRSRV_DEV_POWER_STATE_ON == eNewPowerState
	   && PVRSRV_DEV_POWER_STATE_OFF == eCurrentPowerState) {
		MtkEnableMfgClock();
	} else if (PVRSRV_DEV_POWER_STATE_OFF == eNewPowerState
		   && PVRSRV_DEV_POWER_STATE_ON == eCurrentPowerState) {
		MtkDisableMfgClock();
	} else {
		mtk_mfg_debug("MTKSysDevPostPowerState do nothing!\n");
	}

	mutex_unlock(&g_DevPostMutex);

	return PVRSRV_OK;
}

PVRSRV_ERROR MTKSystemPrePowerState(PVRSRV_SYS_POWER_STATE eNewPowerState)
{
	mtk_mfg_debug("MTKSystemPrePowerState eNewPowerState %d\n",
		      eNewPowerState);
	return PVRSRV_OK;
}

PVRSRV_ERROR MTKSystemPostPowerState(PVRSRV_SYS_POWER_STATE eNewPowerState)
{
	mtk_mfg_debug("MTKSystemPostPowerState eNewPowerState %d\n",
		      eNewPowerState);
	return PVRSRV_OK;
}

int MTKMFGSystemInit(struct platform_device *pdev)
{
	int err;

	mtk_mfg_debug("MTKMFGSystemInit Begin\n");

	mfg_base = devm_kzalloc(&pdev->dev, sizeof(*mfg_base), GFP_KERNEL);
	if (!mfg_base)
		return -ENOMEM;

	err = mtk_mfg_bind_device_resource(pdev);
	if (err != 0)
		return err;

	mtk_mfg_gpu_dvfs_init(mfg_base);

	mtk_mfg_debug("MTKMFGSystemInit End\n");
	return 0;
}

void MTKMFGSystemDeInit(struct platform_device *pdev)
{
	mtk_mfg_bind_device_resource(pdev);
	mtk_mfg_gpu_dvfs_deinit(mfg_base);
}
