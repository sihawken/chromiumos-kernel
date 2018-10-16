/*
 * Copyright (c) 2014 MundoReader S.L.
 * Author: Heiko Stuebner <heiko@sntech.de>
 *
 * based on clk/samsung/clk-cpu.c
 * Copyright (c) 2014 Samsung Electronics Co., Ltd.
 * Author: Thomas Abraham <thomas.ab@samsung.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * A CPU clock is defined as a clock supplied to a CPU or a group of CPUs.
 * The CPU clock is typically derived from a hierarchy of clock
 * blocks which includes mux and divider blocks. There are a number of other
 * auxiliary clocks supplied to the CPU domain such as the debug blocks and AXI
 * clock for CPU domain. The rates of these auxiliary clocks are related to the
 * CPU clock rate and this relation is usually specified in the hardware manual
 * of the SoC or supplied after the SoC characterization.
 *
 * The below implementation of the CPU clock allows the rate changes of the CPU
 * clock and the corresponding rate changes of the auxillary clocks of the CPU
 * domain. The platform clock driver provides a clock register configuration
 * for each configurable rate which is then used to program the clock hardware
 * registers to acheive a fast co-oridinated rate change for all the CPU domain
 * clocks.
 *
 * On a rate change request for the CPU clock, the rate change is propagated
 * upto the PLL supplying the clock to the CPU domain clock blocks. While the
 * CPU domain PLL is reconfigured, the CPU domain clocks are driven using an
 * alternate clock source. If required, the alternate clock source is divided
 * down in order to keep the output clock rate within the previous OPP limits.
 */

#include <linux/of.h>
#include <linux/slab.h>
#include <linux/io.h>
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include "clk.h"

/**
 * struct rockchip_cpuclk: information about clock supplied to a CPU core.
 * @hw:		handle between ccf and cpu clock.
 * @alt_parent:	alternate parent clock to use when switching the speed
 *		of the primary parent clock.
 * @reg_base:	base register for cpu-clock values.
 * @rate_count:	number of rates in the rate_table
 * @rate_table:	pll-rates and their associated dividers
 * @reg_data:	cpu-specific register settings
 * @lock:	clock lock
 */
struct rockchip_cpuclk {
	struct clk_hw				hw;

	struct clk_mux				cpu_mux;
	const struct clk_ops			*cpu_mux_ops;

	struct clk				*alt_parent;
	void __iomem				*reg_base;
	unsigned int				rate_count;
	struct rockchip_cpuclk_rate_table	*rate_table;
	const struct rockchip_cpuclk_reg_data	*reg_data;
	spinlock_t				*lock;
};

#define to_rockchip_cpuclk_hw(hw) container_of(hw, struct rockchip_cpuclk, hw)
#define to_rockchip_cpuclk_nb(nb) \
			container_of(nb, struct rockchip_cpuclk, clk_nb)

static const struct rockchip_cpuclk_rate_table *rockchip_get_cpuclk_settings(
			    struct rockchip_cpuclk *cpuclk, unsigned long rate)
{
	const struct rockchip_cpuclk_rate_table *rate_table =
							cpuclk->rate_table;
	int i;

	/*
	 * Find the lowest rate settings for which the prate is greater than or
	 * equal to the rate. Final rates should match exactly, but some
	 * intermediate rates from pre_rate_req will not exactly match, but the
	 * settings for a higher prate will work.
	 */
	for (i = 0; i < cpuclk->rate_count; i++) {
		if (rate > rate_table[i].prate)
			break;
	}

	if (i == 0 || i == cpuclk->rate_count)
		return NULL;

	return &rate_table[i - 1];
}

static unsigned long rockchip_cpuclk_recalc_rate(struct clk_hw *hw,
					unsigned long parent_rate)
{
	struct rockchip_cpuclk *cpuclk = to_rockchip_cpuclk_hw(hw);
	const struct rockchip_cpuclk_reg_data *reg_data = cpuclk->reg_data;
	u32 clksel0 = readl_relaxed(cpuclk->reg_base + reg_data->core_reg);

	clksel0 >>= reg_data->div_core_shift;
	clksel0 &= reg_data->div_core_mask;
	return parent_rate / (clksel0 + 1);
}

static int rockchip_cpuclk_pre_rate_req(struct clk_hw *hw,
					const struct clk_rate_request *next,
					struct clk_rate_request *pre)
{
	struct rockchip_cpuclk *cpuclk = container_of(hw,
			struct rockchip_cpuclk, hw);
	const struct rockchip_cpuclk_reg_data *reg_data = cpuclk->reg_data;
	unsigned long alt_prate, alt_div, hi_rate;

	pre->best_parent_hw = __clk_get_hw(cpuclk->alt_parent);
	alt_prate = clk_get_rate(cpuclk->alt_parent);
	pre->best_parent_rate = alt_prate;
	hi_rate = max_t(unsigned long, next->rate, clk_hw_get_rate(hw));

	/* Set dividers if we would go above the current or next rate. */
	if (alt_prate > hi_rate) {
		alt_div =  DIV_ROUND_UP(alt_prate, hi_rate);
		if (alt_div > reg_data->div_core_mask) {
			pr_warn("%s: limiting alt-divider %lu to %d\n",
				__func__, alt_div, reg_data->div_core_mask);
			alt_div = reg_data->div_core_mask;
		}

		pre->rate = alt_prate / alt_div;
	} else {
		pre->rate = alt_prate;
	}

	return 0;
}

static int rockchip_cpuclk_set_parent(struct clk_hw *hw, u8 index)
{
	struct rockchip_cpuclk *cpuclk = container_of(hw,
			struct rockchip_cpuclk, hw);
	const struct rockchip_cpuclk_reg_data *reg_data = cpuclk->reg_data;
	unsigned long flags;

	spin_lock_irqsave(cpuclk->lock, flags);
	writel(HIWORD_UPDATE(index,
			     reg_data->mux_core_mask,
			     reg_data->mux_core_shift),
	       cpuclk->reg_base + reg_data->core_reg);
	spin_unlock_irqrestore(cpuclk->lock, flags);

	return 0;
}

static u8 rockchip_cpuclk_get_parent(struct clk_hw *hw)
{
	struct rockchip_cpuclk *cpuclk = container_of(hw,
			struct rockchip_cpuclk, hw);
	const struct rockchip_cpuclk_reg_data *reg_data = cpuclk->reg_data;
	unsigned long flags;
	u32 val;

	spin_lock_irqsave(cpuclk->lock, flags);
	val = readl_relaxed(cpuclk->reg_base + reg_data->core_reg);
	val >>= reg_data->mux_core_shift;
	val &= reg_data->mux_core_mask;
	spin_unlock_irqrestore(cpuclk->lock, flags);

	return val;
}

static void rockchip_cpuclk_set_dividers(struct rockchip_cpuclk *cpuclk,
				const struct rockchip_cpuclk_rate_table *rate)
{
	int i;

	/* alternate parent is active now. set the dividers */
	for (i = 0; i < ARRAY_SIZE(rate->divs); i++) {
		const struct rockchip_cpuclk_clksel *clksel = &rate->divs[i];

		if (!clksel->reg)
			continue;

		pr_debug("%s: setting reg 0x%x to 0x%x\n",
			 __func__, clksel->reg, clksel->val);
		writel(clksel->val, cpuclk->reg_base + clksel->reg);
	}
}

static int rockchip_cpuclk_set_rate(struct clk_hw *hw, unsigned long rate,
					unsigned long parent_rate)
{
	struct rockchip_cpuclk *cpuclk = container_of(hw,
			struct rockchip_cpuclk, hw);
	const struct rockchip_cpuclk_reg_data *reg_data = cpuclk->reg_data;
	const struct rockchip_cpuclk_rate_table *rate_divs;
	unsigned long div = (parent_rate / rate) - 1;
	unsigned long old_rate, flags;

	if (div > reg_data->div_core_mask || rate > parent_rate) {
		pr_err("%s: Invalid rate : %lu %lu for cpuclk\n", __func__,
				rate, parent_rate);
		return -EINVAL;
	}

	old_rate = clk_hw_get_rate(hw);
	rate_divs = rockchip_get_cpuclk_settings(cpuclk, rate);
	spin_lock_irqsave(cpuclk->lock, flags);
	if (old_rate < rate)
		rockchip_cpuclk_set_dividers(cpuclk, rate_divs);

	writel(HIWORD_UPDATE(div,
			     reg_data->div_core_mask,
			     reg_data->div_core_shift),
	       cpuclk->reg_base + reg_data->core_reg);
	if (old_rate > rate)
		rockchip_cpuclk_set_dividers(cpuclk, rate_divs);

	spin_unlock_irqrestore(cpuclk->lock, flags);

	return 0;
}

static int rockchip_cpuclk_set_rate_and_parent(struct clk_hw *hw,
					unsigned long rate,
					unsigned long parent_rate,
					u8 index)
{
	struct rockchip_cpuclk *cpuclk = container_of(hw,
			struct rockchip_cpuclk, hw);
	const struct rockchip_cpuclk_reg_data *reg_data = cpuclk->reg_data;
	const struct rockchip_cpuclk_rate_table *rate_divs;
	unsigned long div = (parent_rate / rate) - 1;
	unsigned long old_rate, flags;

	if (div > reg_data->div_core_mask || rate > parent_rate) {
		pr_err("%s: Invalid rate : %lu %lu for cpuclk\n", __func__,
				rate, parent_rate);
		return -EINVAL;
	}

	old_rate = clk_hw_get_rate(hw);
	rate_divs = rockchip_get_cpuclk_settings(cpuclk, rate);
	spin_lock_irqsave(cpuclk->lock, flags);
	/*
	 * TODO: This ain't great... Should change the get_cpuclk_settings code
	 * to work with inexact matches to work with alt parent rates.
	 */
	if (old_rate < rate)
		rockchip_cpuclk_set_dividers(cpuclk, rate_divs);

	writel(HIWORD_UPDATE(div,
			     reg_data->div_core_mask,
			     reg_data->div_core_shift) |
	       HIWORD_UPDATE(index,
			     reg_data->mux_core_mask,
			     reg_data->mux_core_shift),
	       cpuclk->reg_base + reg_data->core_reg);
	/* Not technically correct */
	if (old_rate > rate)
		rockchip_cpuclk_set_dividers(cpuclk, rate_divs);

	spin_unlock_irqrestore(cpuclk->lock, flags);

	return 0;
}

static const struct clk_ops rockchip_cpuclk_ops = {
	.recalc_rate = rockchip_cpuclk_recalc_rate,
	.pre_rate_req = rockchip_cpuclk_pre_rate_req,
	.set_parent = rockchip_cpuclk_set_parent,
	.get_parent = rockchip_cpuclk_get_parent,
	.set_rate = rockchip_cpuclk_set_rate,
	.set_rate_and_parent = rockchip_cpuclk_set_rate_and_parent,
};

struct clk *rockchip_clk_register_cpuclk(const char *name,
			const char *const *parent_names, u8 num_parents,
			const struct rockchip_cpuclk_reg_data *reg_data,
			const struct rockchip_cpuclk_rate_table *rates,
			int nrates, void __iomem *reg_base, spinlock_t *lock)
{
	struct rockchip_cpuclk *cpuclk;
	struct clk_init_data init;
	struct clk *clk, *cclk;
	int ret;

	if (num_parents < 2) {
		pr_err("%s: needs at least two parent clocks\n", __func__);
		return ERR_PTR(-EINVAL);
	}

	cpuclk = kzalloc(sizeof(*cpuclk), GFP_KERNEL);
	if (!cpuclk)
		return ERR_PTR(-ENOMEM);

	init.name = name;
	init.parent_names = parent_names;
	init.num_parents = num_parents;
	init.ops = &rockchip_cpuclk_ops;

	/* only allow rate changes when we have a rate table */
	init.flags = (nrates > 0) ? CLK_SET_RATE_PARENT : 0;

	/* disallow automatic parent changes by ccf */
	init.flags |= CLK_SET_RATE_NO_REPARENT;

	init.flags |= CLK_GET_RATE_NOCACHE;

	cpuclk->reg_base = reg_base;
	cpuclk->lock = lock;
	cpuclk->reg_data = reg_data;
	cpuclk->hw.init = &init;

	cpuclk->alt_parent = __clk_lookup(parent_names[reg_data->mux_core_alt]);
	if (!cpuclk->alt_parent) {
		pr_err("%s: could not lookup alternate parent: (%d)\n",
		       __func__, reg_data->mux_core_alt);
		ret = -EINVAL;
		goto free_cpuclk;
	}

	ret = clk_prepare_enable(cpuclk->alt_parent);
	if (ret) {
		pr_err("%s: could not enable alternate parent\n",
		       __func__);
		goto free_cpuclk;
	}

	clk = __clk_lookup(parent_names[reg_data->mux_core_main]);
	if (!clk) {
		pr_err("%s: could not lookup parent clock: (%d) %s\n",
		       __func__, reg_data->mux_core_main,
		       parent_names[reg_data->mux_core_main]);
		ret = -EINVAL;
		goto free_alt_parent;
	}

	if (nrates > 0) {
		cpuclk->rate_count = nrates;
		cpuclk->rate_table = kmemdup(rates,
					     sizeof(*rates) * nrates,
					     GFP_KERNEL);
		if (!cpuclk->rate_table) {
			pr_err("%s: could not allocate memory for cpuclk rates\n",
			       __func__);
			ret = -ENOMEM;
			goto free_alt_parent;
		}
	}

	cclk = clk_register(NULL, &cpuclk->hw);
	if (IS_ERR(cclk)) {
		pr_err("%s: could not register cpuclk %s\n", __func__,	name);
		ret = PTR_ERR(cclk);
		goto free_rate_table;
	}

	return cclk;

free_rate_table:
	kfree(cpuclk->rate_table);
free_alt_parent:
	clk_disable_unprepare(cpuclk->alt_parent);
free_cpuclk:
	kfree(cpuclk);
	return ERR_PTR(ret);
}
