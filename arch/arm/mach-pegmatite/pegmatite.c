/*
 * Device Tree support for Armada 370 and XP platforms.
 *
 * Copyright (C) 2012 Marvell
 *
 * Lior Amsalem <alior@marvell.com>
 * Gregory CLEMENT <gregory.clement@free-electrons.com>
 * Thomas Petazzoni <thomas.petazzoni@free-electrons.com>
 *
 * This file is licensed under the terms of the GNU General Public
 * License version 2.  This program is licensed "as is" without any
 * warranty of any kind, whether express or implied.
 */

#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/of_address.h>
#include <linux/of_platform.h>
#include <linux/of_irq.h>
#include <linux/time-pegmatite.h>
#include <linux/clk/pegmatite.h>
#include <linux/io.h>
#include <linux/irqchip.h>
#include <linux/dma-mapping.h>
#include <asm/mach/arch.h>
#include <asm/mach/map.h>
#include <asm/mach/time.h>
#include "pegmatite.h"

#include <linux/platform_data/gpio_backlight.h>
#include <linux/input.h>
#include <linux/gpio.h>
#include <linux/gpio_keys.h>


static struct of_device_id of_wdt_table[] = {
	{.compatible = "marvell,pegmatite-wdt"},
	{ /* end of list */ },
};

/* Create a dummy gpio acklight device and add it in C. This should
 * be added using device tree, but device tree support for gpio-backlight
 * driver was added only in kernel 3.15 */
static struct gpio_backlight_platform_data dummy_gpio_backlight_data = {
		.fbdev = NULL,
		.gpio = 197,
		.def_value = 1,
		.active_low = true,
		.name = "dummy-backlight",
};

static struct platform_device dummy_gpio_backlight_device = {
     .name = "gpio-backlight",
     .dev = {
         .platform_data = &dummy_gpio_backlight_data,
	},
};

static struct platform_device *platform_devices[] __initdata = {
		&dummy_gpio_backlight_device,
};

#define TWR 0x0
#define TTCR 0x4
#define TCR 0x8

#define WDT_ENABLE		0x80000000
#define WDT_CONTINUOUS_MODE	0x2
#define WDT_TIMER_ENABLE	0x1

void pegmatite_restart(enum reboot_mode mode, const char *cmd)
{
        static void __iomem *wdt_reg;
	struct device_node *np;

	np = of_find_matching_node(NULL, of_wdt_table);
	if (np) {
		wdt_reg = of_iomap(np, 0);
	} else {
		pr_err("%s: Couldn't get watchdog address!! Can't reboot!!!!\n", __func__);
		while (1)
			;
	}

	/* Set the count register to something small */
	writel(0x00000055, wdt_reg + TTCR);

	/* Set timer enable, continuous mode, 1us timebase */
	writel(WDT_TIMER_ENABLE | WDT_CONTINUOUS_MODE, wdt_reg + TCR);

	/* Enable watchdog */
	writel(WDT_ENABLE, wdt_reg + TWR);

	while (1)
		;
}

static struct map_desc pegmatite_io_desc[] __initdata = {
	{
		.virtual	= (unsigned long) PEGMATITE_REGS_VIRT_BASE,
		.pfn		= __phys_to_pfn(PEGMATITE_REGS_PHYS_BASE),
		.length		= PEGMATITE_REGS_SIZE,
		.type		= MT_DEVICE,
	},
	{
		.virtual  	= (unsigned long) PEGMATITE_UPC_VIRT_BASE,
		.pfn      	= __phys_to_pfn(PEGMATITE_UPC_PHYS_BASE),
		.length 	= 0x000C0000,
		.type 		= MT_DEVICE
	},
};

void __init pegmatite_map_io(void)
{
	iotable_init(pegmatite_io_desc, ARRAY_SIZE(pegmatite_io_desc));
}

void __init pegmatite_timer_and_clk_init(void)
{
	pegmatite_clocks_init();
	pegmatite_timer_init();
}

void __init pegmatite_init_early(void)
{
}

static void __init pegmatite_init_irq(void)
{
	irqchip_init();
}

static void __init pegmatite_dt_init(void)
{
	/* Add devices not supported by device tree */
	platform_add_devices(platform_devices, ARRAY_SIZE(platform_devices));

	of_platform_populate(NULL, of_default_bus_match_table, NULL, NULL);

}

static const char * const pegmatite_dt_compat[] = {
	"marvell,pegmatite",
	NULL,
};

DT_MACHINE_START(PEGMATITE_DT, "Marvell Pegmatite (Device Tree)")
#ifdef CONFIG_SMP
	.smp		= smp_ops(pegmatite_smp_ops),
#endif
	.init_machine	= pegmatite_dt_init,
	.map_io		= pegmatite_map_io,
	.init_early	= pegmatite_init_early,
	.init_irq	= pegmatite_init_irq,
	.init_time	= pegmatite_timer_and_clk_init,
	.restart	= pegmatite_restart,
	.dt_compat	= pegmatite_dt_compat,
MACHINE_END
