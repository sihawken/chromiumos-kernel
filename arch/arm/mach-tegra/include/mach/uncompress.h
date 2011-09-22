/*
 * arch/arm/mach-tegra/include/mach/uncompress.h
 *
 * Copyright (C) 2010 Google, Inc.
 *
 * Author:
 *	Colin Cross <ccross@google.com>
 *	Erik Gilling <konkers@google.com>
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

#ifndef __MACH_TEGRA_UNCOMPRESS_H
#define __MACH_TEGRA_UNCOMPRESS_H

#include <linux/kernel.h>
#include <linux/types.h>
#include <linux/serial_reg.h>

#include <mach/io.h>
#include <mach/iomap.h>

/* References:
 *
 * omap: also... (uart_base))
 * See also set_tegra_uart_info() and OMAP_UART_INFO
 *
 * sa1110
 */

u32 uart_base;

const int debug_uart_shift = 2;
/*static u32 debug_uart_base;*/

static void putc(int c)
{
	volatile u8 *uart = (volatile u8 *)uart_base;

	if (uart == NULL)
		return;

	while (!(uart[UART_LSR << debug_uart_shift] & UART_LSR_THRE))
		barrier();
	uart[UART_TX << debug_uart_shift] = c;
}

static inline void flush(void)
{
}

/*
 * Setup before decompression.  This is where we do UART selection for
 * earlyprintk and init the uart_base register.
 */
static inline void arch_decomp_setup(void)
{
	static const u32 uarts[] = {
		TEGRA_UARTA_BASE,
		TEGRA_UARTB_BASE,
		TEGRA_UARTC_BASE,
		TEGRA_UARTD_BASE,
		TEGRA_UARTE_BASE,
	};
	const u32 num_uarts = ARRAY_SIZE(uarts);
	u32 i;


	/*
	 * Look for the first UART that has a 'D' in the scratchpad register,
	 * which should be set by the bootloader to tell us which UART to use
	 * for debugging.  If nothing found, we'll fall back to what's
	 * specified in TEGRA_DEBUG_UART_BASE.
	 */
	uart_base = TEGRA_DEBUG_UART_BASE;
	for (i = 0; i < num_uarts; i++) {
		volatile u8 *uart = (volatile u8 *)uarts[i];
		if (uart[UART_SCR << debug_uart_shift] == 'D') {
			uart_base = IO_APB_PHYS | (uarts[i] & 0xffff);
			break;
		}
	}
}

static inline void arch_decomp_wdog(void)
{
}

#endif
