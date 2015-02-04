/*
 * AP PMU support for Pegmatite platforms.
 *
 * This file is licensed under the terms of the GNU General Public
 * License version 2.  This program is licensed "as is" without any
 * warranty of any kind, whether express or implied.
 *
 * The APMU provides various registers to control Power Management
 * functions related to the Application Processing Subsystem of the SoC
 */
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/of_address.h>
#include <linux/io.h>
#include <linux/smp.h>
#include <linux/delay.h>
#include <asm/smp_plat.h>
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include "apb_config.h"

static void __iomem *apmu_base;

#define APMU_CLKRSTGEN_APCPUMISCCONTROL 0x338
#define APMU_CLKRSTGEN_APCPUMISCCONTROL_NRSTCPUL2_MASK 0x10000
#define APMU_CLKRSTGEN_APCPUMISCCONTROL_NRSTCPUAT_MASK 0x40000
#define APMU_CLKRSTGEN_APCPUMISCCONTROL_NRSTCPU_MASK(x) (1 << (x + 4))
#define APMU_CLKRSTGEN_APCPUMISCCONTROL_NRSTCPUPOR_MASK(x) (1 << x)

#define APMU_MISC_A53COREPWRISLAND_PICR(x) (0x8 * x)
#define APMU_MISC_A53COREPWRISLAND_PISR(x) (0x8*x + 0x4)

#define APMU_MISC_GPUPWRISLAND_PICR 0x30
#define APMU_MISC_GPUPWRISLAND_PISR 0x34

#define APMU_ISOLATION 0
#define APMU_ISOLATION_MASK(x) (x << APMU_ISOLATION)
#define ISOLATION_ENABLE 0
#define ISOLATION_DISABLE 1

#define APMU_BULKPWRUP 4
#define APMU_BULKPWRUP_MASK(x) (x << APMU_BULKPWRUP)
#define POWER_RAMP_UP 1
#define SWITCH_FULL_ON 3

#define APMU_DISTPWRUP 8
#define APMU_DISTPWRUP_MASK(x) (x << APMU_DISTPWRUP)
#define SWITCH_OFF 0
#define SWITCH_ON 1

#define TIMEOUT 10

static struct of_device_id of_apmu_table[] = {
	{.compatible = "marvell,pegmatite-apmu"},
	{ /* end of list */ },
};

#ifdef CONFIG_SMP
static void pegmatite_core_powerup(unsigned int cpu)
{
	u32 val;
	int i;

	/* Read the AP CPU Misc Control register */
	val = readl(apmu_base + APMU_CLKRSTGEN_APCPUMISCCONTROL);

	/* Make sure resets are asserted */
	val &= ~APMU_CLKRSTGEN_APCPUMISCCONTROL_NRSTCPU_MASK(cpu);
	val &= ~APMU_CLKRSTGEN_APCPUMISCCONTROL_NRSTCPUPOR_MASK(cpu);
	writel(val, apmu_base + APMU_CLKRSTGEN_APCPUMISCCONTROL);

	udelay(100);

	/* Read the Power Island Control register */
	val = readl(apmu_base + APMU_MISC_A53COREPWRISLAND_PICR(cpu));

	/* Clear the bulk power up field */
	val &= ~APMU_BULKPWRUP_MASK(SWITCH_FULL_ON);

	/* Set bulk power for power ramp up */
	val |= APMU_BULKPWRUP_MASK(POWER_RAMP_UP);
	writel(val, apmu_base + APMU_MISC_A53COREPWRISLAND_PICR(cpu));

	udelay(20);

	/* Poll the power ramp up bit in the Power Island Status register */
	i = 0;
	while((readl(apmu_base + APMU_MISC_A53COREPWRISLAND_PISR(cpu)) & APMU_BULKPWRUP_MASK(POWER_RAMP_UP)) != APMU_BULKPWRUP_MASK(POWER_RAMP_UP)) {
		i++;
		if(i == TIMEOUT) {
			pr_warn("%s: Timeout reached waiting on CPU%u ramp up\n",
				__func__, cpu);
			break;
		}
	}

	/* Set bulk power for switch full on */
	val = readl(apmu_base + APMU_MISC_A53COREPWRISLAND_PICR(cpu));
	val |= APMU_BULKPWRUP_MASK(SWITCH_FULL_ON);
	writel(val, apmu_base + APMU_MISC_A53COREPWRISLAND_PICR(cpu));

	/* Set distributed power switch on */
	val = readl(apmu_base + APMU_MISC_A53COREPWRISLAND_PICR(cpu));
	val &= ~(APMU_DISTPWRUP_MASK(SWITCH_ON));
	writel(val, apmu_base + APMU_MISC_A53COREPWRISLAND_PICR(cpu));

	udelay(20);

	/* Poll the switch full on bits in the Power Island Status register */
	i = 0;
	while((readl(apmu_base + APMU_MISC_A53COREPWRISLAND_PISR(cpu)) & APMU_BULKPWRUP_MASK(SWITCH_FULL_ON)) != APMU_BULKPWRUP_MASK(SWITCH_FULL_ON)) {
		i++;
		if(i == TIMEOUT) {
			pr_warn("%s: Timeout reached waiting on CPU%u switch full on\n",
				__func__, cpu);
			break;
		}
	}

	/* Disable the isolation buffer */
	val = readl(apmu_base + APMU_MISC_A53COREPWRISLAND_PICR(cpu));
	val |= APMU_ISOLATION_MASK(ISOLATION_DISABLE);
	writel(val, apmu_base + APMU_MISC_A53COREPWRISLAND_PICR(cpu));

	/* Poll isolation bit in the Power Island Status register */
	i = 0;
	while((readl(apmu_base + APMU_MISC_A53COREPWRISLAND_PISR(cpu)) & APMU_ISOLATION_MASK(ISOLATION_DISABLE)) != APMU_ISOLATION_MASK(ISOLATION_DISABLE)) {
		i++;
		if(i == TIMEOUT) {
			pr_warn("%s: Timeout reached waiting on CPU%u de-isolation\n",
				__func__, cpu);
			break;
		}
	}
}

int pegmatite_boot_cpu(unsigned int cpu)
{
	u32 val;

	if (!apmu_base) {
		pr_warn("Can't boot CPU. APMU is uninitialized\n");
		return 1;
	}

	/*
	 * Power up the core
	 */
	if(!is_fpga()) {
		pegmatite_core_powerup(cpu);
	}

	/*
	 * Read the AP CPU Misc Control register
	 */
	val = readl(apmu_base + APMU_CLKRSTGEN_APCPUMISCCONTROL);

	/* L2 reset */
	val |= APMU_CLKRSTGEN_APCPUMISCCONTROL_NRSTCPUAT_MASK;
	writel(val, apmu_base + APMU_CLKRSTGEN_APCPUMISCCONTROL);

	/*
	 * The L2 reset needs to be deasserted 25 clock cycles before any other
	 * resets in this register.  We'll do 250us.
	 */
	udelay(250);

	/* Debug reset */
	val |= APMU_CLKRSTGEN_APCPUMISCCONTROL_NRSTCPUL2_MASK;
	writel(val, apmu_base + APMU_CLKRSTGEN_APCPUMISCCONTROL);

	/* cpuX power on reset */
	val |= APMU_CLKRSTGEN_APCPUMISCCONTROL_NRSTCPUPOR_MASK(cpu);
	writel(val, apmu_base + APMU_CLKRSTGEN_APCPUMISCCONTROL);

	/* cpuX reset */
	val |= APMU_CLKRSTGEN_APCPUMISCCONTROL_NRSTCPU_MASK(cpu);
	writel(val, apmu_base + APMU_CLKRSTGEN_APCPUMISCCONTROL);

	return 0;
}
#endif

static void power_up_gpu(void) {
	int i;
	u32 val;
	u32 apgpuclk_enb, gpubusclk_enb, gpuclk_enb;

	struct clk *apgpuclk  = __clk_lookup("apbusgpuclkgate");
	struct clk *gpubusclk = __clk_lookup("gpubusclkgate");
	struct clk *gpuclk    = __clk_lookup("gpuclkgate");

	if (!apgpuclk || !gpubusclk || !gpuclk) {
		pr_emerg("Unable to get all clocks to power on GPU island\n");
		return;
	}

	if (!apmu_base) {
		pr_emerg("apmu_base not initialized\n");
		return;
	}

	apgpuclk_enb = __clk_is_enabled(apgpuclk);
	gpubusclk_enb = __clk_is_enabled(gpubusclk);
	gpuclk_enb = __clk_is_enabled(gpuclk);

	if (apgpuclk_enb)
		clk_disable_unprepare(apgpuclk);
	if (gpubusclk_enb)
		clk_disable_unprepare(gpubusclk);
	if (gpuclk)
		clk_disable_unprepare(gpuclk);

	val = readl(apmu_base + APMU_MISC_GPUPWRISLAND_PICR);
	val |= APMU_BULKPWRUP_MASK(POWER_RAMP_UP);
	writel(val, apmu_base + APMU_MISC_GPUPWRISLAND_PICR);

	udelay(20);

	val = readl(apmu_base + APMU_MISC_GPUPWRISLAND_PICR);
	val |= APMU_BULKPWRUP_MASK(SWITCH_FULL_ON);
	writel(val, apmu_base + APMU_MISC_GPUPWRISLAND_PICR);

	/* Poll until the status bit changed */
	i = 0;
	while((readl(apmu_base + APMU_MISC_GPUPWRISLAND_PISR) & APMU_BULKPWRUP_MASK(SWITCH_FULL_ON))
		!= APMU_BULKPWRUP_MASK(SWITCH_FULL_ON)) {
		i++;
		if(i == TIMEOUT) {
			pr_debug("%s: GPU Timeout reached\n", __func__);
			break;
		}
	}

	clk_prepare_enable(apgpuclk);
	clk_prepare_enable(gpubusclk);
	clk_prepare_enable(gpuclk);

	udelay(10);

	clk_disable_unprepare(apgpuclk);
	clk_disable_unprepare(gpubusclk);
	clk_disable_unprepare(gpuclk);

	/* Mike's code does not has this delay */
	udelay(100);

	val = readl(apmu_base + APMU_MISC_GPUPWRISLAND_PICR);
	val |= APMU_ISOLATION_MASK(ISOLATION_DISABLE);
	writel(val, apmu_base + APMU_MISC_GPUPWRISLAND_PICR);

	/* Poll until the status bit updated */
	i = 0;
	while((readl(apmu_base + APMU_MISC_GPUPWRISLAND_PISR) & APMU_ISOLATION_MASK(ISOLATION_DISABLE))
		!= APMU_ISOLATION_MASK(ISOLATION_DISABLE)) {
		i++;
		if(i == TIMEOUT) {
			pr_debug("%s: GPU Timeout reached\n", __func__);
			break;
		}
	}

	if (apgpuclk_enb)
		clk_prepare_enable(apgpuclk);
	if (gpubusclk_enb)
		clk_prepare_enable(gpubusclk);
	if (gpuclk)
		clk_prepare_enable(gpuclk);

}

int __init pegmatite_apmu_init(void)
{
	struct device_node *np;

	np = of_find_matching_node(NULL, of_apmu_table);
	if (np) {
		pr_info("Initializing Pegmatite APMU\n");
		apmu_base = of_iomap(np, 0);
	}

	power_up_gpu( );

	return 0;
}

early_initcall(pegmatite_apmu_init);
