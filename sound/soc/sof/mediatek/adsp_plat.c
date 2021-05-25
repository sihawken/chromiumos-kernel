// SPDX-License-Identifier: GPL-2.0

/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/device.h>       /* needed by device_* */
#include <linux/platform_device.h>
#include <linux/uaccess.h>      /* needed by copy_to_user */
#include <linux/mutex.h>
#include <linux/timer.h>
#include <linux/notifier.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/of_fdt.h>
#include "adsp_helper.h"
#include "adsp_reg.h"
#include "adsp_clk.h"

/*
 * HIFIxDSP registers and bits
 */
 #ifdef ADSP_USE_DRAM
#define DSP_DRAM_SIZE     0x1000000 /*16M*/
#else
#define DSP_DRAM_SIZE  0x0
#endif
#define REG_ALT_RESET_VEC       (DSP_ALTRESETVEC)
#define REG_P_DEBUG_BUS0        (DSP_PDEBUGBUS0)
	#define PDEBUG_ENABLE        0
#define REG_SEL_RESET_SW        (DSP_RESET_SW)
	/*reset sw*/
	#define BRESET_SW            0
	#define DRESET_SW            1
	#define RUNSTALL             3
	#define STATVECTOR_SEL       4

int platform_parse_resource(struct platform_device *pdev, void *data)
{
	int ret = 0;
	struct resource *res;
	struct resource resource;
	struct device_node *mem_region;
	struct device *dev = &pdev->dev;
	struct adsp_chip_info *adsp = data;
	int i = 0;

	res = &resource;
	mem_region = of_parse_phandle(dev->of_node, "memory-region", 0);
	if (!mem_region) {
		dev_info(dev, "no 'memory-region' phandle\n");
		return -ENODEV;
	}
	ret = of_address_to_resource(mem_region, 0, res);
	if (ret) {
		dev_info(dev, "of_address_to_resource failed\n");
		return ret;
	}

	adsp->pa_dram = (phys_addr_t)res->start;
	adsp->dramsize = (u32)resource_size(res);

	if (((u32)adsp->pa_dram) & 0x1000) {
		dev_info(dev, "adsp memory(0x%x) is not 4K-aligned\n",
			(u32)adsp->pa_dram);
		return -EINVAL;
	}

	if (adsp->dramsize < TOTAL_SIZE_SHARED_DRAM_FROM_TAIL) {
		dev_info(dev, "adsp memroy(0x%x) is not enough for share\n",
			(u32)adsp->dramsize);
		return -EINVAL;
	}

	pr_info("[ADSP] dram pbase=%pa, dramsize=0x%x\n",
		&adsp->pa_dram,
		adsp->dramsize);

	/* Parse CFG base */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res) {
		dev_info(dev, "no ADSP-CFG register resource\n");
		return -ENXIO;
	}
	/* remap for DSP register accessing */
	adsp->va_cfgreg = devm_ioremap_resource(dev, res);
	if (IS_ERR(adsp->va_cfgreg))
		return PTR_ERR(adsp->va_cfgreg);
	adsp->pa_cfgreg = (phys_addr_t)res->start;
	adsp->cfgregsize = (u32)resource_size(res);

	pr_info("[ADSP] cfgreg-vbase=%px, cfgregsize=0x%x\n",
		adsp->va_cfgreg,
		adsp->cfgregsize);

	/* Parse SRAM */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 1);
	if (!res) {
		dev_info(dev, "no SRAM resource\n");
		return -ENXIO;
	}
	adsp->pa_sram = (phys_addr_t)res->start;
	adsp->srammsize = (u32)resource_size(res);
	if (adsp->srammsize < TOTAL_SIZE_SHARED_SRAM_FROM_TAIL) {
		dev_info(dev, "adsp SRAM(0x%x) is not enough for share\n",
			(u32)adsp->srammsize);
		return -EINVAL;
	}

	pr_info("[ADSP] sram pbase=%pa,0x%x\n", &adsp->pa_sram, adsp->srammsize);

	/* Parse MBOX base */
	for (i = 0; i < DSP_MBOX_NUM; i++) {
		res = platform_get_resource(pdev, IORESOURCE_MEM, 2 + i);
		if (!res) {
			dev_err(dev, "no MBOX resource %d\n", i);
			return -ENXIO;
		}

		adsp->pa_mboxreg[i] = (phys_addr_t)res->start;
		adsp->va_mboxreg[i] = devm_ioremap_resource(dev, res);
		if (IS_ERR(adsp->va_mboxreg[i]))
			return PTR_ERR(adsp->va_mboxreg[i]);

		pr_info("[ADSP] MBOX %d pa_mboxreg :%pa, va_mboxreg : %px\n",
			i, &adsp->pa_mboxreg[i], adsp->va_mboxreg[i]);
	}

	return ret;
}

int adsp_shared_base_ioremap(struct platform_device *pdev, void *data)
{
	int ret = 0;
	u32 shared_size;
	struct device *dev = &pdev->dev;
	struct adsp_chip_info *adsp = data;

	/* remap shared-dram base to be non-cachable */
	shared_size = TOTAL_SIZE_SHARED_DRAM_FROM_TAIL;
	//adsp->pa_shared_dram = adsp->pa_dram + DSP_DRAM_SIZE ;
	adsp->pa_shared_dram = adsp->pa_dram + adsp->dramsize - shared_size;
	if (adsp->va_dram) {
		//adsp->shared_dram = adsp->va_dram + adsp->dramsize - shared_size;
		adsp->shared_dram = adsp->va_dram + DSP_DRAM_SIZE -shared_size;
	} else {
		adsp->shared_dram = devm_ioremap(dev, adsp->pa_shared_dram, shared_size);
		if (!adsp->shared_dram) {
			dev_info(dev, "ioremap failed at line %d\n", __LINE__);
			ret = -ENOMEM;
			goto tail;
		}
	}
	pr_info("[ADSP] shared-dram vbase=%px, phy addr :%llx,  size=0x%x\n",
		adsp->shared_dram, adsp->pa_shared_dram, shared_size);
	/* split shared-dram mblock for details used */
	//init_adsp_sysram_reserve_mblock(phy_base, adsp->shared_dram);
tail:
	return ret;
}

/*  Init the basic DSP DRAM address */
int adsp_memory_remap_init(struct device *dev)
{
	int err = 0;
	void __iomem *vaddr_emi_map, *vaddr_sram_con;
	struct adsp_chip_info *adsp;
	int offset;

	adsp = get_adsp_chip_data();
	pr_info("adsp_memory_remap_init: 0x%llx\n",adsp->pa_dram);

	if (!adsp) {
		err = -EBUSY;
		goto TAIL;
	}

	vaddr_sram_con = ioremap(ADSP_SRAM_POOL_CON_ADDR, 4);
	vaddr_emi_map = ioremap(DSP_EMI_MAP_ADDR, 0x4);

	if (!vaddr_sram_con || !vaddr_emi_map) {
		err = -ENOMEM;
		goto TAIL;
	}

	writel(readl(vaddr_sram_con) & ~DSP_SRAM_POOL_PD_MASK, vaddr_sram_con);

	offset = adsp->pa_dram - DRAM_PHYS_BASE_FROM_DSP_VIEW;
	adsp->dram_offset  =  offset;
	offset >>= 12;
	pr_info("adsp->pa_dram %llx, offset 0x%x\n", adsp->pa_dram, offset);
	WARN_ON(offset < 0);
	writel(offset, vaddr_emi_map);
	pr_info("After  vaddr_sram_con : 0x%x, vaddr_emi_map 0x%x\n", readl(vaddr_sram_con), readl(vaddr_emi_map));

	iounmap(vaddr_sram_con);
	iounmap(vaddr_emi_map);
TAIL:
	return err;
}

int adsp_must_setting_early(struct device *dev)
{
	void __iomem *vaddr_scp_con;
	/* support adsp-power at 'probe' phase */

	adsp_pm_register_early(dev);

	vaddr_scp_con = ioremap(0x10724000, 0x4);
	writel((readl(vaddr_scp_con)| (1<<11)), vaddr_scp_con);
	iounmap(vaddr_scp_con);
	return 0;
}

int adsp_must_setting_late(struct device *dev)
{
	adsp_pm_unregister_last(dev);
	return 0;
}

int adsp_clock_power_on(struct device *dev)
{
	int ret = 0;
	void __iomem *va_scpreg, *va_dspsysreg;
	u32 base;

	/* Enable ADSP always on */
	ret = device_init_wakeup(dev, true);
	if (ret) {
		pr_err("%s [ADSP] device_init_wakeup fail ret : %d\n", __func__, ret);
		goto TAIL;
	}

	/* Open ADSP power */
	adsp_power_enable(dev);

	/* Open ADSP clock */
	ret = adsp_default_clk_init(dev, 1);
	if (ret) {
		pr_err("%s [ADSP] adsp_default_clk_init fail ret : %d\n", __func__, ret);
		goto err_clk_init;
	}

	/* Allow ICE to access DSP register */
	va_scpreg = devm_ioremap(dev, 0x10724000, 0x1000);
	base = readl(va_scpreg);
	base |= (0x1 << 11);
	writel(base, va_scpreg);

	/* Power on ADSP SRAM */
	va_dspsysreg= devm_ioremap(dev, 0x1080c000,0x1000);
	base = readl(va_dspsysreg + 0x30);
	base &= 0xfffffff0;
	writel(base, va_dspsysreg + 0x30);

err_clk_init:
	device_init_wakeup(dev, false);
TAIL:
	return ret;
}

int adsp_clock_power_off(struct device *dev)
{
	int ret = 0;

	/* Close ADSP clock */
	ret = adsp_default_clk_init(dev, 0);
	if (ret) {
		pr_err("%s [ADSP] adsp_default_clk_init fail ret : %d\n", __func__, ret);
		goto TAIL;
	}

	/* Close ADSP power-domains */
	adsp_power_disable(dev);

	/* Disable ADSP always on */
	ret = device_init_wakeup(dev, false);
	if (ret) {
		pr_err("%s [ADSP] device_init_wakeup fail ret : %d\n", __func__, ret);
		goto TAIL;
	}

TAIL:
	return ret;
}

void hifixdsp_boot_sequence(u32 boot_addr)
{
	u32 val;

	/* ADSP bootup base */
	writel(boot_addr, REG_ALT_RESET_VEC);
	val = readl(REG_ALT_RESET_VEC);
	pr_info("[ADSP] HIFIxDSP boot from base : 0x%08X\n", val);

	/* pull high RunStall (set bit3 to 1) */
	val = readl(REG_SEL_RESET_SW);
	val |= (0x1 << RUNSTALL);
	writel(val, REG_SEL_RESET_SW);

	/* pull high StatVectorSel to use AltResetVec (set bit4 to 1) */
	val = readl(REG_SEL_RESET_SW);
	val |= (0x1 << STATVECTOR_SEL);
	writel(val, REG_SEL_RESET_SW);

	/* toggle  Dreset & BReset */
	/* pull high DReset & BReset */
	val = readl(REG_SEL_RESET_SW);
	val |= (0x1 << BRESET_SW) | (0x1 << DRESET_SW);
	writel(val, REG_SEL_RESET_SW);

	/* pull low DReset & BReset */
	val = readl(REG_SEL_RESET_SW);
	val &= ~((u32)((0x1 << BRESET_SW) | (0x1 << DRESET_SW)));
	writel(val, REG_SEL_RESET_SW);

	/* Enable PDebug */
	val = readl(REG_P_DEBUG_BUS0);
	val |= (0x1 << PDEBUG_ENABLE);
	writel(val, REG_P_DEBUG_BUS0);

	/* release RunStall (set bit3 to 0) */
	val = readl(REG_SEL_RESET_SW);
	val &= ~((u32)(0x1 << RUNSTALL));
	writel(val, REG_SEL_RESET_SW);
}

void hifixdsp_shutdown(void)
{
	u32 val;

	/* Clear to 0 firstly */
	val = 0x0;
	writel(val, REG_SEL_RESET_SW);

	/* RUN_STALL pull high again to reset */
	val = readl(REG_SEL_RESET_SW);
	val |= (0x1 << RUNSTALL);
	writel(val, REG_SEL_RESET_SW);
}

int adsp_remove_setting_after_shutdown(void)
{
	int ret = 0;

	writel(0x0, DSP_AUDIO_DSP2SPM_INT);

	return ret;
}

int adsp_shutdown_notify_check(void)
{
	int ret = 0;

	return ret;
}

void __iomem *get_adsp_reg_base(void)
{
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();
	if (!adsp)
		return NULL;

	/*
	 * adsp->va_cfgreg : DSP-CFG virtual base,
	 * which must be ioremapped before first-use.
	 */
	return adsp->va_cfgreg;
}

void __iomem *get_mbox_reg_base(u32 id)
{
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();
	if (!adsp)
		return NULL;

	if (id >= DSP_MBOX_NUM)
		return NULL;

	/*
	 * adsp->va_mboxreg : DSP-MBOX virtual base,
	 * which must be ioremapped before first-use.
	 */
	return adsp->va_mboxreg[id];
}

