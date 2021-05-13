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


#ifdef ADSP_BASE
#undef ADSP_BASE
#endif
#ifdef ADSP_SECURE_BASE
#undef ADSP_SECURE_BASE
#endif
#define ADSP_BASE                  mt_base
#define ADSP_SECURE_BASE           mt_secure


#define SET_BITS(addr, mask) writel(readl(addr) | (mask), addr)
#define CLR_BITS(addr, mask) writel(readl(addr) & ~(mask), addr)

/*
 * HIFIxDSP registers and bits
 */
static void __iomem *mt_base;
static void __iomem *mt_secure;


#define PDEBUG_ENABLE        0

/*reset sw*/
#define BRESET_SW            0
#define DRESET_SW            1
#define RUNSTALL             3
#define STATVECTOR_SEL       4

//INFRA REG
#define ADSP_PROT_STEP1_0_MASK                  ((0x1 << 3))
#define INFRACFG_AO_BASE                        (0x10001000)
#define INFRACFG_REG(offset)		            (INFRACFG_AO_BASE + offset)
#define INFRA_TOPAXI_PROTECTEN_2_CLR			INFRACFG_REG(0x0718)

//SCP REG
#define SCP_AO_BASE                             (0x10700000)
#define SCP_REG(offset)		                    (SCP_AO_BASE + offset)
#define L2TCM_SRAM_PD_0                         SCP_REG(0x210C0)
#define L2TCM_SRAM_PD_1                         SCP_REG(0x210C4)
#define L2TCM_SRAM_PD_2                         SCP_REG(0x210C8)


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
	//memory-region = <&adsp_mem_reserved>;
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

	pr_info("[ADSP] reserve memory: pa=%pa, size=0x%x\n",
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

	pr_info("[ADSP] base address: cfgreg-pa=%pa, cfgreg-va=%px \n",
		&adsp->pa_cfgreg,
		adsp->va_cfgreg);


	mt_base = adsp->va_cfgreg;
	mt_secure = adsp->va_cfgreg + (0xB000);

	pr_info("[ADSP] ADSP_BASE_VA=%px, ADSP_SECURE_BASE_VA =%px \n",
		mt_base,
		mt_secure);

	/* Parse TSIP-L2TCM */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 1);
	if (!res) {
		dev_info(dev, "no L2TCM resource\n");
		return -ENXIO;
	}

	adsp->pa_sram = (phys_addr_t)res->start;
	adsp->srammsize = (u32)resource_size(res);
	if (adsp->srammsize < TOTAL_SIZE_SHARED_SRAM_FROM_TAIL) {
		dev_info(dev, "adsp SRAM(0x%x) is not enough for share\n",
			(u32)adsp->srammsize);
		return -EINVAL;
	}

	pr_info("[ADSP] sram pa=%pa, 0x%x\n",
		 &adsp->pa_sram, adsp->srammsize);

	/* Parse MBOX base */
	for (i = 0; i < DSP_MBOX_NUM; i++) {
		res = platform_get_resource(pdev, IORESOURCE_MEM, 2 + i);
		if (!res) {
			dev_err(dev, "no MBOX resource %d\n", i);
			return -ENXIO;
		}

		adsp->pa_mboxreg[i] = (phys_addr_t)res->start;
		adsp->mboxsize[i] = (u32)resource_size(res);
		pr_info("[ADSP] MBOX[%d] pa :%pa, size=0x%xn",
			i, &adsp->pa_mboxreg[i], (u32)adsp->mboxsize[i]);

		//adsp->va_mboxreg[i] = devm_ioremap_resource(dev, res);
		//if (IS_ERR(adsp->va_mboxreg[i]))
			//return PTR_ERR(adsp->va_mboxreg[i]);

		//pr_info("[ADSP] MBOX[%d] pa :%pa, va : %px, size=0x%xn",
		//	i, &adsp->pa_mboxreg[i], adsp->va_mboxreg[i], (u32)resource_size(res));
	}

	res = platform_get_resource(pdev, IORESOURCE_MEM, 4);
	adsp->pa_dtcm_c0 = devm_ioremap_resource(dev, res);

	res = platform_get_resource(pdev, IORESOURCE_MEM, 5);
	adsp->pa_itcm_c0 = devm_ioremap_resource(dev, res);

	return ret;
}

int adsp_shared_base_ioremap(struct platform_device *pdev, void *data)
{
	int ret = 0;
	phys_addr_t phy_base;
	u32 shared_size;
	struct device *dev = &pdev->dev;
	struct adsp_chip_info *adsp = data;

	/* remap shared-sram base */
	shared_size = TOTAL_SIZE_SHARED_SRAM_FROM_TAIL;
	phy_base = adsp->pa_sram + adsp->srammsize - shared_size;
	/*replace devm_ioremap_nocache with devm_ioremap
	 * Function		Memory type	Cacheability	Cache hint
          * ioremap()		Device		n/a		n/a
           * ioremap_cache()	Normal		Writeback	Read allocate
           * ioremap_wc()		Normal		Non-cacheable	n/a
           * ioremap_wt()		Normal		Non-cacheable	n/a
	*/
	adsp->shared_sram = devm_ioremap(dev, phy_base, shared_size);
	if (!adsp->shared_sram) {
		dev_info(dev, "ioremap failed at line %d\n", __LINE__);
		ret = -ENOMEM;
		goto tail;
	}
	pr_info("[ADSP] shared-sram vbase=%px, size=0x%x\n",
		adsp->shared_sram, shared_size);

	/* remap shared-dram base to be non-cachable */
	shared_size = TOTAL_SIZE_SHARED_DRAM_FROM_TAIL;
	phy_base = adsp->pa_dram + adsp->dramsize - shared_size;
	adsp->shared_dram = devm_ioremap(dev, phy_base, shared_size);
	if (!adsp->shared_dram) {
		dev_info(dev, "ioremap failed at line %d\n", __LINE__);
		ret = -ENOMEM;
		goto tail;
	}
	pr_info("[ADSP] shared-dram vbase=%px, size=0x%x\n",
		adsp->shared_dram, shared_size);

	/* split shared-dram mblock for details used */
	//init_adsp_sysram_reserve_mblock(phy_base, adsp->shared_dram);
tail:
	return ret;
}

/*  Init the basic DSP DRAM address */
static int adsp_memory_remap_init(struct device *dev, void * data)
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
	vaddr_emi_map = ioremap(DSP_EMI_MAP_ADDR, 4);
	pr_info("vaddr_sram_con %px, vaddr_emi_map : %px\n", vaddr_sram_con, vaddr_emi_map);

	if (!vaddr_sram_con || !vaddr_emi_map) {
		err = -ENOMEM;
		goto TAIL;
	}

	writel(readl(vaddr_sram_con) & ~DSP_SRAM_POOL_PD_MASK, vaddr_sram_con);

	offset = adsp->pa_dram - DRAM_PHYS_BASE_FROM_DSP_VIEW;
	offset >>= 12;
	pr_info("adsp->pa_dram %llx, offset 0x%x\n", adsp->pa_dram, offset);
	WARN_ON(offset < 0);
	writel(offset, vaddr_emi_map);

	iounmap(vaddr_sram_con);
	iounmap(vaddr_emi_map);
TAIL:
	return err;
}

int adsp_must_setting_early(struct device *dev, void * data)
{
	return adsp_memory_remap_init(dev, data);
}

int adsp_clock_power_on(struct device *dev)
{
	int ret = 0;
	void __iomem *va_reg;
	//u32 base;


	/* Enable ADSP always on */
	ret = device_init_wakeup(dev, true);
	if (ret)
		goto TAIL;

	/* TINFO="Release bus protect - step1 : 0" */
	va_reg= devm_ioremap(dev, INFRA_TOPAXI_PROTECTEN_2_CLR,0x1000);
	writel(ADSP_PROT_STEP1_0_MASK, va_reg);

	/* support adsp-power at 'probe' phase */
	adsp_pm_register_early(dev);
	adsp_enable_scp_clock(dev);

	/* Open ADSP power */
	ret = adsp_power_enable(dev);
	if (ret)
		goto TAIL;

	/* Open ADSP clock */
	ret = adsp_default_clk_init(dev, 1);
	if (ret)
		goto TAIL;

	// Enable SCP L2TCM Power
	va_reg = devm_ioremap(dev, L2TCM_SRAM_PD_0, 0x1000);
	writel(0x0, va_reg);
	va_reg = devm_ioremap(dev, L2TCM_SRAM_PD_1, 0x1000);
	writel(0x0, va_reg);
	va_reg = devm_ioremap(dev, L2TCM_SRAM_PD_2, 0x1000);
	writel(0x0, va_reg);

TAIL:
	return ret;
}

int adsp_clock_power_off(struct device *dev)
{
	int ret = 0;

	/* Disable ADSP always on */
	ret = device_init_wakeup(dev, false);
	if (ret)
		goto TAIL;

	/* Close ADSP clock */
	ret = adsp_default_clk_init(dev, 0);
	if (ret)
		goto TAIL;

	/* Close ADSP power-domains */
	ret = adsp_power_disable(dev);

TAIL:
	return ret;
}

void hifixdsp_boot_sequence(u32 boot_addr)
{
	u32 val;

	/* ADSP bootup base */
	//set reset vector
	writel(boot_addr, ADSP_HIFI3_ALTVEC_C0);
	val = readl(ADSP_HIFI3_ALTVEC_C0);
	printk("HIFIxDSP ADSP_HIFI3_ALTVEC_C0 : 0x%08X \n", val);

	writel(0x3, ADSP_ALTVECSEL);
	val = readl(ADSP_ALTVECSEL);
	printk("HIFIxDSP ADSP_ALTVECSEL : 0x%08X \n", val);

	//Release SW reset
	writel(0x00, ADSP_CFGREG_SW_RSTN);
	val = readl(ADSP_CFGREG_SW_RSTN);
	printk("HIFIxDSP ADSP_CFGREG_SW_RSTN : 0x%08X \n", val);

	//set HIFI IO &Deassert audiodsp runstall	
	writel(0x7FFFFFFF, ADSP_HIFI3_IO_CONFIG);
	val = readl(ADSP_HIFI3_IO_CONFIG);
	printk("HIFIxDSP ADSP_HIFI3_IO_CONFIG : 0x%08X \n", val);


}

void hifixdsp_shutdown(void)
{
	writel(0x0, ADSP_CFGREG_SW_RSTN);
	writel(0xC0001002, ADSP_HIFI3_IO_CONFIG);
	writel(0xdf, ADSP_CLK_CTRL_BASE);
	writel(0x0, ADSP_A_IRQ_EN);
	writel(0x0, ADSP_A_WDT_REG);
}

int adsp_remove_setting_after_shutdown(void)
{
	int ret = 0;
	// TODO
	//writel(0x0, DSP_AUDIO_DSP2SPM_INT);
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

