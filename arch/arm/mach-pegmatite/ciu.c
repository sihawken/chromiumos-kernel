/*
 * CIU support for Pegmatite platforms.
 *
 * This file is licensed under the terms of the GNU General Public
 * License version 2.  This program is licensed "as is" without any
 * warranty of any kind, whether express or implied.
 *
 * The CPU interface controller provides various registers to configure
 * the various compute cores in the system
 */
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/of_address.h>
#include <linux/io.h>
#include <linux/smp.h>
#include <asm/smp_plat.h>
#include "apb_config.h"

static void __iomem *ciu_base;

#define A53_CORE_0_CFG_CTRL 0x8
#define A53_CORE_1_CFG_CTRL 0x88
#define A53_CORE_2_CFG_CTRL 0xe4
#define A53_CORE_3_CFG_CTRL 0xe8

#define A53_CORE_X_CFG_CTRL_ARCH_MODE_MASK 0x8000000
#define A53_CORE_X_CFG_CTRL_VINITHI_MASK 0x1

#define BOOT_CTRL 0xc4
#define BOOT_FROM_D1000000 (1 << 3)
#define BOOT_FROM_D1010000 (1 << 4)
#define BOOT_FROM_D1020000 (1 << 5)
#define BOOT_FROM_D1030000 (1 << 7)

static struct of_device_id of_ciu_table[] = {
	{.compatible = "marvell,pegmatite-ciu"},
	{ /* end of list */ },
};

#ifdef CONFIG_SMP
int setup_boot_from_squ(unsigned int cpu)
{
	int *core_cfg_addr;
	int val;

	if (!ciu_base) {
		pr_warn("Can't boot CPU. CIU is uninitialized\n");
		return 1;
	}

	/* Select the correct CIU configuration control register for the requested cpu */
	switch(cpu) {
		case 0:
			core_cfg_addr = ciu_base + A53_CORE_0_CFG_CTRL;
			break;
		case 1:
			core_cfg_addr = ciu_base + A53_CORE_1_CFG_CTRL;
			break;
		case 2:
			core_cfg_addr = ciu_base + A53_CORE_2_CFG_CTRL;
			break;
		case 3:
			core_cfg_addr = ciu_base + A53_CORE_3_CFG_CTRL;
			break;
		default:
			printk(KERN_ERR "%s: invalid cpu for secondary boot %d\n", __func__, cpu);
			return -ENODEV;
	}

	val = readl(core_cfg_addr);

	/* Set VINITHI, this makes the reset vector in the SQU */
	val |= A53_CORE_X_CFG_CTRL_VINITHI_MASK;

	/* Make sure arch mode is not set so the core boots in aarch32 */
	val &= ~A53_CORE_X_CFG_CTRL_ARCH_MODE_MASK;

	writel(val, core_cfg_addr);

	/* Set the boot control register to SQU bank 0, 0xd1000000 */
	if(!is_fpga()) {
		writel(BOOT_FROM_D1000000, ciu_base + BOOT_CTRL);
	}

	return 0;
}
#endif

int __init pegmatite_ciu_init(void)
{
	struct device_node *np;

	np = of_find_matching_node(NULL, of_ciu_table);
	if (np) {
		pr_info("Initializing Pegmatite CIU\n");
		ciu_base = of_iomap(np, 0);
	}

	return 0;
}

early_initcall(pegmatite_ciu_init);
