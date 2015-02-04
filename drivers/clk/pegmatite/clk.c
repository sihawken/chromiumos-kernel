/*
 * Marvell Pegmatite SoC clock handling.
 *
 * This file is licensed under the terms of the GNU General Public
 * License version 2.  This program is licensed "as is" without any
 * warranty of any kind, whether express or implied.
 */
#include <linux/kernel.h>
#include <linux/clk.h>
#include <linux/clkdev.h>
#include <linux/clk-provider.h>
#include <linux/of_address.h>
#include <linux/clk/pegmatite.h>
#include <linux/of.h>

CLK_OF_DECLARE(pegmatite_fixed_clock, "fixed-clock", of_fixed_clk_setup);

void __init pegmatite_clocks_init(void)
{
	of_clk_init(NULL);
}
