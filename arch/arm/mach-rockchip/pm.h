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

#ifndef __MACH_ROCKCHIP_PM_H
#define __MACH_ROCKCHIP_PM_H

/* cpu sp addr */
#define RKPM_BOOTDATA_CPUSP (0)
/* cpu resume fun,phy base */
#define RKPM_BOOTDATA_CPUCODE (RKPM_BOOTDATA_CPUSP+1)
/* ddr flag , 1 need to resume ddr ctr */
#define RKPM_BOOTDATA_DDR_F (RKPM_BOOTDATA_CPUCODE+1)
/* ddr pll flag, 1  need to resume dpll */
#define RKPM_BOOTDATA_DPLL_F (RKPM_BOOTDATA_DDR_F+1)
/* ddr resume code ,phy base */
#define RKPM_BOOTDATA_DDRCODE (RKPM_BOOTDATA_DPLL_F+1)
/* ddr resume data ,phy base */
#define RKPM_BOOTDATA_DDRDATA (RKPM_BOOTDATA_DDRCODE+1)
/* for l2 resume */
#define RKPM_BOOTDATA_L2LTY_F (RKPM_BOOTDATA_DDRDATA+1)
#define RKPM_BOOTDATA_L2LTY (RKPM_BOOTDATA_L2LTY_F+1)
/* for arm errata 81835 resume */
#define RKPM_BOOTDATA_ARM_ERRATA_818325_F (RKPM_BOOTDATA_L2LTY+1)
#define RKPM_BOOTDATA_ARM_ERRATA_818325 (RKPM_BOOTDATA_ARM_ERRATA_818325_F+1)
#define RKPM_BOOTDATA_ARR_SIZE (RKPM_BOOTDATA_ARM_ERRATA_818325+1)


#define RKPM_BOOT_CODE_OFFSET (0x0)
#define RKPM_BOOT_CODE_SIZE (0x100)
#define RKPM_BOOT_DATA_OFFSET (RKPM_BOOT_CODE_OFFSET+RKPM_BOOT_CODE_SIZE)
#define RKPM_BOOT_DATA_SIZE (RKPM_BOOTDATA_ARR_SIZE*4)
#define RKPM_BOOT_DDRCODE_OFFSET (RKPM_BOOT_DATA_OFFSET+RKPM_BOOT_DATA_SIZE)

#ifndef __ASSEMBLY__

struct rk_cpu_resume_data {
	/* boot ram info*/
	char *bootram_base;
	char *bootram_phy;
	u32 bootram_size;
	/* boot ram info save*/
	char *bootram_save;
	u32 bootram_save_size;
	/* code info in boot ram*/
	char *bootcode_base;
	char *bootcode_phy;
	char *bootcode_src;
	u32 bootcode_size;
	/* code  data info in boot ram*/
	char *bootdata_base;
	char *bootdata_phy;
	char *bootdata_src;
	u32 bootdata_size;
	/* intsram info */
	char *intsram_base;
	char *intsram_phy;
	u32 intsram_size;
	char *intram_save;
};

struct rockchip_suspend_of_device_id {
	struct of_device_id id;

	int (*init)(void);
};

void rockchip_slp_cpu_resume(void);
int __init rockchip_suspend_init(void);

#define RKPM_BITS_CLR_VAL(val, bits_shift, msk) (val&~(msk<<bits_shift))
#define RKPM_SETBITS(bits, bits_shift, msk)	(((bits)&(msk)) << (bits_shift))
#define RKPM_VAL_SETBITS(val, bits, bits_shift, msk) \
		(RKPM_BITS_CLR_VAL(val, bits_shift, msk) |\
		RKPM_SETBITS(bits, bits_shift, msk))

/******fllowing is rk3288 defined**********/
#define RK3288_PMU_WAKEUP_CFG0          0x00
#define RK3288_PMU_WAKEUP_CFG1          0x04
#define RK3288_PMU_PWRDN_CON            0x08
#define RK3288_PMU_PWRDN_ST             0x0c
#define RK3288_PMU_IDLE_REQ             0x10
#define RK3288_PMU_IDLE_ST              0x14
#define RK3288_PMU_PWRMODE_CON          0x18
#define RK3288_PMU_PWR_STATE            0x1c
#define RK3288_PMU_OSC_CNT              0x20
#define RK3288_PMU_PLL_CNT              0x24
#define RK3288_PMU_STABL_CNT            0x28
#define RK3288_PMU_DDR0IO_PWRON_CNT     0x2c
#define RK3288_PMU_DDR1IO_PWRON_CNT     0x30
#define RK3288_PMU_CORE_PWRDWN_CNT      0x34
#define RK3288_PMU_CORE_PWRUP_CNT       0x38
#define RK3288_PMU_GPU_PWRDWN_CNT       0x3c
#define RK3288_PMU_GPU_PWRUP_CNT        0x40
#define RK3288_PMU_WAKEUP_RST_CLR_CNT   0x44
#define RK3288_PMU_SFT_CON              0x48
#define RK3288_PMU_DDR_SREF_ST          0x4c
#define RK3288_PMU_INT_CON              0x50
#define RK3288_PMU_INT_ST               0x54
#define RK3288_PMU_BOOT_ADDR_SEL        0x58
#define RK3288_PMU_GRF_CON              0x5c
#define RK3288_PMU_GPIO_SR              0x60
#define RK3288_PMU_GPIO0_A_PULL         0x64
#define RK3288_PMU_GPIO0_B_PULL         0x68
#define RK3288_PMU_GPIO0_C_PULL         0x6c
#define RK3288_PMU_GPIO0_A_DRV          0x70
#define RK3288_PMU_GPIO0_B_DRV          0x74
#define RK3288_PMU_GPIO0_C_DRV          0x78
#define RK3288_PMU_GPIO_OP              0x7c
#define RK3288_PMU_GPIO0_SEL18          0x80
#define RK3288_PMU_GPIO0_A_IOMUX        0x84
#define RK3288_PMU_GPIO0_B_IOMUX        0x88
#define RK3288_PMU_GPIO0_C_IOMUX        0x8c
#define RK3288_PMU_PWRMODE_CON1        0x90
#define RK3288_PMU_SYS_REG0             0x94
#define RK3288_PMU_SYS_REG1             0x98
#define RK3288_PMU_SYS_REG2             0x9c
#define RK3288_PMU_SYS_REG3             0xa0

enum rk3288_pwr_mode_con {
	pmu_pwr_mode_en = 0,
	pmu_clk_core_src_gate_en,
	pmu_global_int_disable,
	pmu_l2flush_en,
	pmu_bus_pd_en,
	pmu_a12_0_pd_en,
	pmu_scu_en,
	pmu_pll_pd_en,
	pmu_chip_pd_en, /*power off pin enable */
	pmu_pwroff_comb,
	pmu_alive_use_lf,
	pmu_pmu_use_lf,
	pmu_osc_24m_dis,
	pmu_input_clamp_en,
	pmu_wakeup_reset_en,
	pmu_sref0_enter_en,
	pmu_sref1_enter_en,
	pmu_ddr0io_ret_en,
	pmu_ddr1io_ret_en,
	pmu_ddr0_gating_en,
	pmu_ddr1_gating_en,
	pmu_ddr0io_ret_de_req,
	pmu_ddr1io_ret_de_req
};

enum rk3288_pwr_mode_con1 {
	pmu_clr_bus = 0,
	pmu_clr_core,
	pmu_clr_cpup,
	pmu_clr_alive,
	pmu_clr_dma,
	pmu_clr_peri,
	pmu_clr_gpu,
	pmu_clr_video,
	pmu_clr_hevc,
	pmu_clr_vio,
};

#define RK3288_BOOTRAM_PHYS (0xFF720000)
#define RK3288_BOOTRAM_SIZE SZ_4K

#define RK3288_SGRF_PHYS (0xff740000)
#define RK3288_SGRF_SIZE SZ_4K

#define RK3288_SGRF_SOC_CON0            (0x0000)
#define RK3288_SGRF_FAST_BOOT_ADDR      (0x0120)

#endif
#endif
