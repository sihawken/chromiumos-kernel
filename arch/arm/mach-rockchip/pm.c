/*
 * Copyright (c) 2014, Fuzhou Rockchip Electronics Co., Ltd
 * Author: Tony Xie <tony.xie@rock-chips.com>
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

#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/suspend.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <asm/cacheflush.h>
#include <asm/tlbflush.h>
#include <asm/suspend.h>
#include "pm.h"

static char bootram_save_data[RK3288_BOOTRAM_SIZE];
static u32 bootdata_data[RKPM_BOOTDATA_ARR_SIZE];
static void __iomem *rk3288_pmu_base;
static void __iomem *rk3288_cru_base;
static void __iomem *rk3288_bootram_base;
static void __iomem *rk3288_sgrf_base;

static struct rk_cpu_resume_data rk_cpu_data;

void rk_cpu_resume_data_init(void)
{
	rk_cpu_data.bootram_save = (char *)bootram_save_data;
	rk_cpu_data.bootram_save_size = sizeof(bootram_save_data);

	rk_cpu_data.bootram_base = (char *)rk3288_bootram_base;
	rk_cpu_data.bootram_phy = (char *)RK3288_BOOTRAM_PHYS;
	rk_cpu_data.bootram_size = RK3288_BOOTRAM_SIZE;

	rk_cpu_data.bootcode_base = rk_cpu_data.bootram_base
					+RKPM_BOOT_CODE_OFFSET;

	rk_cpu_data.bootcode_phy = rk_cpu_data.bootram_phy
					+RKPM_BOOT_CODE_OFFSET;

	rk_cpu_data.bootcode_src = (char *)rockchip_slp_cpu_resume;
	rk_cpu_data.bootcode_size = RKPM_BOOT_CODE_SIZE;

	rk_cpu_data.bootdata_base = rk_cpu_data.bootram_base
					+RKPM_BOOT_DATA_OFFSET;

	rk_cpu_data.bootdata_phy = rk_cpu_data.bootram_phy
					+RKPM_BOOT_DATA_OFFSET;

	rk_cpu_data.bootdata_src = (char *)bootdata_data;
	rk_cpu_data.bootdata_size = sizeof(bootdata_data);
}

static void sram_data_for_sleep(struct rk_cpu_resume_data *rdata)
{
	unsigned long data_base, data_end;

	/* save root sram data in ddr mem */
	memcpy(rdata->bootram_save, rdata->bootram_base,
	       rdata->bootram_size);

	/* move resume code and date to bootsram */
	memcpy(rdata->bootcode_base, rdata->bootcode_src,
	       rdata->bootcode_size);

	memcpy(rdata->bootdata_base, rdata->bootdata_src,
	       rdata->bootdata_size);

	data_base = (unsigned long)rdata->bootram_base;
	data_end = (unsigned long)rdata->bootram_base + rdata->bootram_size;
	flush_icache_range(data_base, data_end);

	data_base = (unsigned long)rdata->bootram_phy;
	data_end = (unsigned long)rdata->bootram_phy + rdata->bootram_size;
	outer_clean_range(data_base, data_end);
}

static void sram_data_resume(struct rk_cpu_resume_data *rdata)
{
	unsigned long data_base, data_end;

	memcpy(rdata->bootram_save, rdata->bootram_base, rdata->bootram_size);

	data_base = (unsigned long)rdata->bootram_base;
	data_end = (unsigned long)rdata->bootram_base + rdata->bootram_size;
	flush_icache_range(data_base, data_end);

	data_base = (unsigned long)rdata->bootram_phy;
	data_end = (unsigned long)rdata->bootram_phy + rdata->bootram_size;
	outer_clean_range(data_base, data_end);
}

static inline u32 rk3288_l2_config(void)
{
	u32 l2ctlr;

	asm("mrc p15, 1, %0, c9, c0, 2" : "=r" (l2ctlr));
	return l2ctlr;
}

static inline u32 rk3288_armerrata_818325(void)
{
	u32 armerrata;

	asm("mrc p15, 0, %0, c15, c0, 1" : "=r" (armerrata));
	return armerrata;
}

static void rk3288_pmupin_setfun(u8 port, u8 bank, u8 b_gpio, u8 fun)
{
	u32 off_set, val;

	bank -= 0xa;

	if (port == 0) {
		if (bank > 2)
			return;

		off_set = RK3288_PMU_GPIO0_A_IOMUX+bank*4;

		val = readl_relaxed(rk3288_pmu_base+off_set);
		val = RKPM_VAL_SETBITS(val, fun, b_gpio*2, 0x3);

		writel_relaxed(val, rk3288_pmu_base+off_set);
	}
}

static void rk3288_sram_data_prepare(u32 pwrmode)
{
	if (pwrmode&(BIT(pmu_scu_en)|BIT(pmu_a12_0_pd_en))) {
		bootdata_data[RKPM_BOOTDATA_L2LTY_F] = 1;
		bootdata_data[RKPM_BOOTDATA_L2LTY] = rk3288_l2_config();
		bootdata_data[RKPM_BOOTDATA_ARM_ERRATA_818325_F] = 1;

		bootdata_data[RKPM_BOOTDATA_ARM_ERRATA_818325] =
				rk3288_armerrata_818325();

		bootdata_data[RKPM_BOOTDATA_CPUSP] = RK3288_BOOTRAM_PHYS +
				((RK3288_BOOTRAM_SIZE-1)&~0x7);

		bootdata_data[RKPM_BOOTDATA_CPUCODE] = virt_to_phys(cpu_resume);
	} else {
		bootdata_data[RKPM_BOOTDATA_L2LTY_F] = 0;
		bootdata_data[RKPM_BOOTDATA_ARM_ERRATA_818325_F] = 0;
		bootdata_data[RKPM_BOOTDATA_CPUCODE] = 0;
		bootdata_data[RKPM_BOOTDATA_DDR_F] = 0;
	}

	sram_data_for_sleep(&rk_cpu_data);
	flush_cache_all();
	outer_flush_all();
	local_flush_tlb_all();
}

static u32 rk3288_powermode;
static u32 rk3288_sgrf_soc_con0, rk3288_pmu_wakeup_cfg0,
	rk3288_pmu_wakeup_cfg1, rk3288_pmu_pwr_mode_con0,
	rk3288_pmu_pwr_mode_con1;

static u32  rk3288_slp_mode_set(int level)
{
	u32 mode_set, mode_set1;

	rk3288_sgrf_soc_con0 =
		readl_relaxed(rk3288_sgrf_base+RK3288_SGRF_SOC_CON0);

	rk3288_pmu_wakeup_cfg0 =
		readl_relaxed(rk3288_pmu_base+RK3288_PMU_WAKEUP_CFG0);

	rk3288_pmu_wakeup_cfg1 =
		readl_relaxed(rk3288_pmu_base+RK3288_PMU_WAKEUP_CFG1);

	rk3288_pmu_pwr_mode_con0 =
		readl_relaxed(rk3288_pmu_base+RK3288_PMU_PWRMODE_CON);

	rk3288_pmu_pwr_mode_con1 =
		readl_relaxed(rk3288_pmu_base+RK3288_PMU_PWRMODE_CON1);

	/* setting gpio0_a0 arm off pin */
	rk3288_pmupin_setfun(0x0, 0xa, 0x0, 0x0);

	/*
	* 0x1<<0 armint wakup ,
	* if unused clk is gated in supend,it is  Recommend.
	* 0x1<<3, only gpio can wake up sys.
	*/
	writel_relaxed(0x1<<3, rk3288_pmu_base+RK3288_PMU_WAKEUP_CFG1);
	dsb();

	/* enable boot ram */
	writel_relaxed((0x1<<8)|(0x1<<(8+16)),
		       rk3288_sgrf_base+RK3288_SGRF_SOC_CON0);
	dsb();

	writel_relaxed(RK3288_BOOTRAM_PHYS,
		       rk3288_sgrf_base+RK3288_SGRF_FAST_BOOT_ADDR);
	dsb();

	mode_set = BIT(pmu_chip_pd_en) | BIT(pmu_l2flush_en)
		| BIT(pmu_sref0_enter_en) | BIT(pmu_sref1_enter_en)
		| BIT(pmu_ddr0_gating_en) | BIT(pmu_ddr1_gating_en)
		;

	mode_set1 = BIT(pmu_clr_core) | BIT(pmu_clr_cpup)
		| BIT(pmu_clr_alive) | BIT(pmu_clr_peri)
		| BIT(pmu_clr_bus) | BIT(pmu_clr_dma)
		;

	if (level == 0) {
		/*
		 * arm off,logic normal
		 * if pmu_clk_core_src_gate_en is not set,
		 * wakeup will  be error
		*/
		mode_set |= BIT(pmu_scu_en) | BIT(pmu_clk_core_src_gate_en);

	} else if (level == 1) {
		/* arm off,logic dp */
		mode_set |= BIT(pmu_scu_en) | BIT(pmu_bus_pd_en)
			| BIT(pmu_ddr1io_ret_en) | BIT(pmu_ddr0io_ret_en)
			| BIT(pmu_osc_24m_dis) | BIT(pmu_pmu_use_lf)
			| BIT(pmu_alive_use_lf) | BIT(pmu_pll_pd_en)
			;
	} else {
		mode_set = 0;
		mode_set1 = 0;
	}

	writel_relaxed(mode_set, rk3288_pmu_base + RK3288_PMU_PWRMODE_CON);
	dsb();

	writel_relaxed(mode_set1, rk3288_pmu_base + RK3288_PMU_PWRMODE_CON1);
	dsb();

	return readl_relaxed(rk3288_pmu_base + RK3288_PMU_PWRMODE_CON);
}

static void  rk3288_slp_mode_set_resume(void)
{
	writel_relaxed(rk3288_pmu_wakeup_cfg0,
		       rk3288_pmu_base+RK3288_PMU_WAKEUP_CFG0);

	writel_relaxed(rk3288_pmu_wakeup_cfg1,
		       rk3288_pmu_base+RK3288_PMU_WAKEUP_CFG1);

	writel_relaxed(rk3288_pmu_pwr_mode_con0,
		       rk3288_pmu_base+RK3288_PMU_PWRMODE_CON);

	writel_relaxed(rk3288_pmu_pwr_mode_con1,
		       rk3288_pmu_base+RK3288_PMU_PWRMODE_CON1);

	writel_relaxed(rk3288_sgrf_soc_con0|(0x1<<(8+16)),
		       rk3288_sgrf_base+RK3288_SGRF_SOC_CON0);
}

#define RK3288_CRU_MODE_CON (0x50)
#define RK3288_CRU_SEL0_CON (0x60)
#define RK3288_CRU_SEL1_CON (0x64)
#define RK3288_CRU_SEL10_CON (0x88)
#define RK3288_CRU_SEL33_CON (0xe4)
#define RK3288_CRU_SEL37_CON (0xf4)

static u32 rk3288_cru_mode, rk3288_cru_sel0, rk3288_cru_sel1,
	rk3288_cru_sel10, rk3288_cru_sel33, rk3288_cru_sel37;

void rk3288_cru_save(void)
{
	/*
	* cru will be set in fastboot by ic,
	* so the following is save related reg
	*/
	rk3288_cru_mode = readl_relaxed(rk3288_cru_base + RK3288_CRU_MODE_CON);
	rk3288_cru_sel0 = readl_relaxed(rk3288_cru_base + RK3288_CRU_SEL0_CON);
	rk3288_cru_sel1 = readl_relaxed(rk3288_cru_base + RK3288_CRU_SEL1_CON);

	rk3288_cru_sel10 =
		readl_relaxed(rk3288_cru_base + RK3288_CRU_SEL10_CON);

	rk3288_cru_sel33 =
		readl_relaxed(rk3288_cru_base + RK3288_CRU_SEL33_CON);

	rk3288_cru_sel37 =
		readl_relaxed(rk3288_cru_base + RK3288_CRU_SEL37_CON);

	/* set pll into slow mode */
	writel_relaxed(0xff0f0010, rk3288_cru_base + RK3288_CRU_MODE_CON);
}

void rk3288_cru_resume(void)
{
	writel_relaxed(rk3288_cru_mode | 0xffff0000,
		       rk3288_cru_base + RK3288_CRU_MODE_CON);

	writel_relaxed(rk3288_cru_sel0 | 0xffff0000,
		       rk3288_cru_base + RK3288_CRU_SEL0_CON);

	writel_relaxed(rk3288_cru_sel1 | 0xffff0000,
		       rk3288_cru_base + RK3288_CRU_SEL1_CON);

	writel_relaxed(rk3288_cru_sel10 | 0xffff0000,
		       rk3288_cru_base + RK3288_CRU_SEL10_CON);

	writel_relaxed(rk3288_cru_sel33 | 0xffff0000,
		       rk3288_cru_base + RK3288_CRU_SEL33_CON);

	writel_relaxed(rk3288_cru_sel37 | 0xffff0000,
		       rk3288_cru_base + RK3288_CRU_SEL37_CON);
}


static void rk3288_save_setting(void)
{
	rk3288_powermode = rk3288_slp_mode_set(0);

	if (rk3288_powermode & BIT(pmu_pwr_mode_en))
		rk3288_sram_data_prepare(rk3288_powermode);

	rk3288_cru_save();
}

static void rk3288_save_setting_resume(void)
{
	sram_data_resume(&rk_cpu_data);
}

static void rkpm_resume_first(void)
{
	rk3288_cru_resume();
	rk3288_slp_mode_set_resume();
}

static int rockchip_lpmode_enter(unsigned long arg)
{
	local_flush_tlb_all();
	flush_cache_all();
	outer_flush_all();
	outer_disable();
	flush_cache_all();

	dsb();
	wfi();
	dsb();
	return 0;
}

static int rk3288_suspend_enter(suspend_state_t state)
{
	pr_info("%s\n", __func__);

	local_fiq_disable();

	rk3288_save_setting();

	cpu_suspend(0, rockchip_lpmode_enter);

	rkpm_resume_first();

	rk3288_save_setting_resume();

	local_fiq_enable();

	pr_info("%s-out\n", __func__);
	return 0;
}

static int rk3288_suspend_iomap(void)
{
	struct device_node *node;

	node = of_find_compatible_node(NULL, NULL, "rockchip,rk3288-pmu");
	if (!node) {
		pr_err("%s: could not find pmu dt node\n", __func__);
		return -1;
	}

	rk3288_pmu_base = of_iomap(node, 0);
	if (!rk3288_pmu_base) {
		pr_err("%s: could not map pmu registers\n", __func__);
		return -1;
	}


	node = of_find_compatible_node(NULL, NULL, "mmio-sram");
	if (!node) {
		pr_err("%s: could not find bootram dt node\n", __func__);
		return -1;
	}

	rk3288_bootram_base = of_iomap(node, 0);
	if (!rk3288_bootram_base) {
		pr_err("%s: could not map bootram registers\n", __func__);
		return -1;
	}
	node = of_find_compatible_node(NULL, NULL, "rockchip,rk3288-cru");
	if (!node) {
		pr_err("%s: could not find cru dt node\n", __func__);
		return -1;
	}

	rk3288_cru_base = of_iomap(node, 0);
	if (!rk3288_cru_base) {
		pr_err("%s: could not map cru registers\n", __func__);
		return -1;
	}


	rk3288_bootram_base = ioremap(RK3288_BOOTRAM_PHYS, RK3288_BOOTRAM_SIZE);
	rk3288_sgrf_base = ioremap(RK3288_SGRF_PHYS, RK3288_SGRF_SIZE);

	return 0;
}

static int rk3288_suspend_init(void)
{
	int ret;

	ret = rk3288_suspend_iomap();
	rk_cpu_resume_data_init();
	return ret;
}

static const struct platform_suspend_ops rk3288_suspend_ops = {
	.enter = rk3288_suspend_enter,
	.valid	 = suspend_valid_only_mem,
};

static int rockchip_suspend_init_check
				(struct rockchip_suspend_of_device_id *matches)
{
	int ret = -1;
	struct of_device_id *id = &matches->id;

	if (!id->compatible && !id->data)
		return -1;
	if (of_machine_is_compatible(id->compatible)) {
		ret = matches->init();
		if (!ret)
			suspend_set_ops(id->data);
	}
	return ret;
}

static struct rockchip_suspend_of_device_id rockchip_suspend_dt_match[] = {
	{
		.id = {
			.compatible = "rockchip,rk3288",
			.data = (void *)&rk3288_suspend_ops,
		},
		.init = rk3288_suspend_init,
	},
	{},
};

int __init rockchip_suspend_init(void)
{
	int ret = -1;
	struct rockchip_suspend_of_device_id *matches =
		rockchip_suspend_dt_match;

	while (&matches->id && matches->init) {
		if (rockchip_suspend_init_check(matches))
			break;
		matches++;
	}

	return ret;
}

