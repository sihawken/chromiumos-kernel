// SPDX-License-Identifier: GPL-2.0
/*
 * Dummy CPU idle governor
 *
 * Copyright (C) 2020 Google, Inc.
 * Author: Ikjoon Jang <ikjn@chromium.org>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 */

#include <linux/cpuidle.h>
#include <linux/kernel.h>

static int deeptest_select(struct cpuidle_driver *drv, struct cpuidle_device *dev,
		      bool *stop_tick)
{
	int i;

	for (i = (drv->state_count - 1); i > 0; i--) {
		struct cpuidle_state *s = &drv->states[i];
		struct cpuidle_state_usage *su = &dev->states_usage[i];

		if (s->disabled || su->disable)
			continue;
		else
			break;
	}
	return i;
}

static void deeptest_reflect(struct cpuidle_device *dev, int state)
{
}

static int deeptest_enable_device(struct cpuidle_driver *drv,
			     struct cpuidle_device *dev)
{
	return 0;
}

static struct cpuidle_governor deeptest = {
	.name		= "deeptest",
	.rating		= 10,
	.enable		= deeptest_enable_device,
	.select		= deeptest_select,
	.reflect	= deeptest_reflect,
};

static int __init deeptest_init(void)
{
	return cpuidle_register_governor(&deeptest);
}

postcore_initcall(deeptest_init);

