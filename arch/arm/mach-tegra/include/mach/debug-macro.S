/*
 * arch/arm/mach-tegra/include/mach/debug-macro.S
 *
 * Copyright (C) 2011 Google, Inc.
 *
 * Author:
 *	Colin Cross <ccross@google.com>
 *	Erik Gilling <konkers@google.com>
 *	Doug Anderson <dianders@google.com>
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */

#include <linux/serial_reg.h>

#include <asm/memory.h>

#include <mach/io.h>
#include <mach/iomap.h>

#define UART_SHIFT	2

		/*
		 * Order matters for this section; code below assumes that
		 * phys is 4 from config and virt is 8 from config.
		 *
		 * By default, we'll start the UART by looking at whatever
		 * was specified by CONFIG_TEGRA_DEBUG_UART_XXX, but on the
		 * first use of addruart we'll search all UARTs for one with
		 * a 'D' in the scratchpad register.  If we find one, we'll
		 * use it instead.
		 */
		.pushsection .data
tegra_uart_config:	.word	0
tegra_uart_phys:	.word	IO_APB_PHYS + (TEGRA_DEBUG_UART_BASE & 0xFFFF)
tegra_uart_virt:	.word	IO_APB_VIRT + (TEGRA_DEBUG_UART_BASE & 0xFFFF)
		.popsection


		/* Put address of tegra_uart_config into \ra */
		.macro	get_uart_config_addr, ra
		mrc	p15, 0, \ra, c1, c0
		tst	\ra, #1			@ MMU enabled?
		ldreq	\ra, =__virt_to_phys(tegra_uart_config)	@ ...not enabled
		ldrne	\ra, =tegra_uart_config	@ ...enabled
		.endm


		/*
		 * Get phys and virt addr of the debug UART.  Return results in
		 * registers \rp and \rv, which are the only two registers
		 * we get to work with.  Code is loosely based on OMAP
		 * version of debug-macro.S.
		 */
		.macro	addruart, rp, rv

10:		get_uart_config_addr \rp
		ldr	\rv, [\rp, #0]
		cmp	\rv, #1			@ is port configured?
		beq	99f			@ ...yes? jump to end

		mov	\rv, #1 		@ store so next time we are
		str	\rv, [\rp, #0]		@ consider oursevles configured

		/* Use \rp to hold IO base address while we search for 'D' */
		mrc	p15, 0, \rp, c1, c0
		tst	\rp, #1			@ MMU enabled?
		ldreq	\rp, =IO_APB_PHYS	@ MMU not enabled
		ldrne	\rp, =IO_APB_VIRT	@ MMU enabled

		/* Check for UARTA */
		orr	\rv, \rp, #(TEGRA_UARTA_BASE & 0xFF)
		orr	\rv, \rv, #(TEGRA_UARTA_BASE & 0xFF00)
		ldrb	\rv, [\rv, #(UART_SCR << UART_SHIFT)]
		cmp	\rv, #'D'
		bne	21f			@ not UARTA

		/* Store UARTA */
		get_uart_config_addr \rp
		ldr	\rv, =(IO_APB_PHYS + (TEGRA_UARTA_BASE & 0xFFFF))
		str	\rv, [\rp, #4]
		ldr	\rv, =(IO_APB_VIRT + (TEGRA_UARTA_BASE & 0xFFFF))
		str	\rv, [\rp, #8]
		b	10b

		/* Check for UARTB */
21:		orr	\rv, \rp, #(TEGRA_UARTB_BASE & 0xFF)
		orr	\rv, \rv, #(TEGRA_UARTB_BASE & 0xFF00)
		ldrb	\rv, [\rv, #(UART_SCR << UART_SHIFT)]
		cmp	\rv, #'D'
		bne	22f			@ not UARTB

		/* Store UARTB */
		get_uart_config_addr \rp
		ldr	\rv, =(IO_APB_PHYS + (TEGRA_UARTB_BASE & 0xFFFF))
		str	\rv, [\rp, #4]
		ldr	\rv, =(IO_APB_VIRT + (TEGRA_UARTB_BASE & 0xFFFF))
		str	\rv, [\rp, #8]
		b	10b

		/* Check for UARTC */
22:		orr	\rv, \rp, #(TEGRA_UARTC_BASE & 0xFF)
		orr	\rv, \rv, #(TEGRA_UARTC_BASE & 0xFF00)
		ldrb	\rv, [\rv, #(UART_SCR << UART_SHIFT)]
		cmp	\rv, #'D'
		bne	23f			@ not UARTC

		/* Store UARTC */
		get_uart_config_addr \rp
		ldr	\rv, =(IO_APB_PHYS + (TEGRA_UARTC_BASE & 0xFFFF))
		str	\rv, [\rp, #4]
		ldr	\rv, =(IO_APB_VIRT + (TEGRA_UARTC_BASE & 0xFFFF))
		str	\rv, [\rp, #8]
		b	10b

		/* Check for UARTD */
23:		orr	\rv, \rp, #(TEGRA_UARTD_BASE & 0xFF)
		orr	\rv, \rv, #(TEGRA_UARTD_BASE & 0xFF00)
		ldrb	\rv, [\rv, #(UART_SCR << UART_SHIFT)]
		cmp	\rv, #'D'
		bne	24f			@ not UARTD

		/* Store UARTD */
		get_uart_config_addr \rp
		ldr	\rv, =(IO_APB_PHYS + (TEGRA_UARTD_BASE & 0xFFFF))
		str	\rv, [\rp, #4]
		ldr	\rv, =(IO_APB_VIRT + (TEGRA_UARTD_BASE & 0xFFFF))
		str	\rv, [\rp, #8]
		b	10b

		/* Check for UARTE */
24:		orr	\rv, \rp, #(TEGRA_UARTE_BASE & 0xFF)
		orr	\rv, \rv, #(TEGRA_UARTE_BASE & 0xFF00)
		ldrb	\rv, [\rv, #(UART_SCR << UART_SHIFT)]
		cmp	\rv, #'D'
		bne	10b			@ not UARTE; give up

		/* Store UARTE */
		get_uart_config_addr \rp
		ldr	\rv, =(IO_APB_PHYS + (TEGRA_UARTE_BASE & 0xFFFF))
		str	\rv, [\rp, #4]
		ldr	\rv, =(IO_APB_VIRT + (TEGRA_UARTE_BASE & 0xFFFF))
		str	\rv, [\rp, #8]
		b	10b

		/* When you jump to here \rp has addr of tegra_uart_config */
99:		ldr	\rv, [\rp, #8]		@ virt is 8 bytes after config
		ldr	\rp, [\rp, #4]		@ phys is 4 bytes after config
		.endm

/*
 * Code below is swiped from <asm/hardware/debug-8250.S>, but add an extra
 * check to make sure that we aren't in the CONFIG_TEGRA_DEBUG_UART_NONE case.
 * We use the fact that all 5 valid UARTS addresses all have something in the
 * 2nd-to-lowest byte.
 */
		.macro	senduart,rd,rx
		tst	\rx, #0x0000ff00
		beq	1001f
		strb	\rd, [\rx, #UART_TX << UART_SHIFT]
1001:
		.endm

		.macro	busyuart,rd,rx
		tst	\rx, #0x0000ff00
		beq	1003f
1002:		ldrb	\rd, [\rx, #UART_LSR << UART_SHIFT]
		and	\rd, \rd, #UART_LSR_TEMT | UART_LSR_THRE
		teq	\rd, #UART_LSR_TEMT | UART_LSR_THRE
		bne	1002b
1003:
		.endm

		.macro	waituart,rd,rx
#ifdef FLOW_CONTROL
		tst	\rx, #0x0000ff00
		beq	1005f
1004:		ldrb	\rd, [\rx, #UART_MSR << UART_SHIFT]
		tst	\rd, #UART_MSR_CTS
		beq	1004b
1005:
#endif
		.endm

