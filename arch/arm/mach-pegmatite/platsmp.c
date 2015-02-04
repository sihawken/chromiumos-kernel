/*
 * Device Tree support for Pegmatite platforms.
 *
 * This file is licensed under the terms of the GNU General Public
 * License version 2.  This program is licensed "as is" without any
 * warranty of any kind, whether express or implied.
 */

#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/of_platform.h>
#include <linux/of_irq.h>
#include <linux/of_fdt.h>
#include <linux/io.h>
#include <linux/irqchip.h>
#include <linux/delay.h>
#include <asm/cacheflush.h>
#include <asm/mach/arch.h>
#include <asm/mach/map.h>
#include <asm/mach/time.h>
#include <asm/smp_plat.h>
#include "apmu.h"
#include "ciu.h"
#include "apb_config.h"

extern void pegmatite_secondary_startup(void);
extern void pegmatite_smp_jump(void);
extern void __ref pegmatite_cpu_die(unsigned int cpu);

/*
 * Write pen_release in a way that is guaranteed to be visible to all
 * observers, irrespective of whether they're taking part in coherency
 * or not.  This is necessary for the hotplug code to work reliably.
 */
static void __cpuinit write_pen_release(int val)
{
	pen_release = val;
	smp_wmb();
	__cpuc_flush_dcache_area((void *)&pen_release, sizeof(pen_release));
	outer_clean_range(__pa(&pen_release), __pa(&pen_release + 1));
}

static int booted_once = 0;
static DEFINE_SPINLOCK(boot_lock);

static int __cpuinit pegmatite_boot_secondary(unsigned int cpu, struct task_struct *idle)
{
	int *squ_addr;
	int size;
	unsigned long timeout;

	/*
	 * Set synchronisation state between this boot processor
	 * and the secondary one
	 */
	spin_lock(&boot_lock);

	write_pen_release(cpu_logical_map(cpu));

        if(!(booted_once & (1 << cpu))) {

		if(is_fpga()) {
			int *a53address_addr;
			a53address_addr = ioremap_nocache(0xfd00006c, 4);
			writel(0x00000003, a53address_addr);
			iounmap(a53address_addr);
		}

		/*
		 * pegmatite_smp_jump includes the instructions needed to get us from
		 * the A53's reset vector to pegmatite_secondary_startup.  To determine
		 * the size of pegmatite_smp_jump we subtract its address from the
		 * address of pegmatite_secondary_startup.  Since they are defined
		 * one after the other, this gives us the size of pegmatite_smp_jump.
		 *
		 * We remap 4 bytes on top of that size because pegmatite_smp_jump
		 * expects the jump address to be the 4 bytes immediately after it.
		 *
		 * pegmatite_smp_jump and the address of pegmatite_secondary_startup
		 * are copied to the cpu's reset vector at 0xd1000000.  This address
		 * is the first bank of the SQU.
		 *
		 * This all depends on pegmatite_smp_jump always being defined
		 * immediately before pegmatite_secondary_startup.  I guess thats
		 * better than just hardcoding the size, but it still doesn't
		 * feel good.
		 */
		size = &pegmatite_secondary_startup - &pegmatite_smp_jump;
		if(is_fpga()) {
			squ_addr = ioremap_nocache(0xffff0000, size + 4);
		} else {
			squ_addr = ioremap_nocache(0xd1000000, size + 4);
		}

		/* Copy the jump instructions from pegmatite_smp_jump to the SQU */
		memcpy(squ_addr, &pegmatite_smp_jump, size);

		/* Write the address of pegmatite_secondary_startup immediately after the jump instructions */
		writel(virt_to_phys(&pegmatite_secondary_startup), squ_addr + (size / sizeof(int)));
		iounmap(squ_addr);

		/* Configure the CIU so the core's reset vector is the SQU */
		setup_boot_from_squ(cpu);

		/* Bring the core out of reset */
		pegmatite_boot_cpu(cpu);

		booted_once |= (1 << cpu);
        } else {
		/*
		 * The cpu is waiting in wfi, so a wakeup is
		 * required to bring the cpu online
		 */
		arch_send_wakeup_ipi_mask(cpumask_of(cpu));
        }

	timeout = jiffies + (1 * HZ);
	while (time_before(jiffies, timeout)) {
		smp_rmb();
		if (pen_release == -1)
			break;

		udelay(10);
	}

	/*
	 * now the secondary core is starting up let it run its
	 * calibrations, then wait for it to finish
	 */
	spin_unlock(&boot_lock);

	return pen_release != -1 ? -ENOSYS : 0;
}

static void __cpuinit pegmatite_secondary_init(unsigned int cpu)
{
	/*
	 * let the primary processor know we're out of the
	 * pen, then head off into the C entry point
	 */
	write_pen_release(-1);

	/*
	 * Synchronise with the boot thread.
	 */
	spin_lock(&boot_lock);
	spin_unlock(&boot_lock);
}

struct smp_operations pegmatite_smp_ops __initdata = {
	.smp_secondary_init	= pegmatite_secondary_init,
	.smp_boot_secondary	= pegmatite_boot_secondary,
#ifdef CONFIG_HOTPLUG_CPU
	.cpu_die		= pegmatite_cpu_die,
#endif
};

