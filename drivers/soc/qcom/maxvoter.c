/* SPDX-License-Identifier: GPL-2.0 */
/* Copyright (c) 2018, The Linux Foundation. All rights reserved. */

#include <linux/kernel.h>
#include <linux/of.h>
#include <linux/pm_runtime.h>
#include <linux/pm_domain.h>
#include <linux/platform_device.h>

struct maxvoter_pd {
	const char *name;
	bool active_only;
	struct device *dev;
};

struct maxvoter_pd maxvoter_pds[] = {
	{
		.name = "mx",
	},
	{
		.name = "cx",
	},
	{
		.name = "mx_ao",
		.active_only = true,
	},
	{
		.name = "cx_ao",
		.active_only = true,

	},
};

#define NUM_PDS		ARRAY_SIZE(maxvoter_pds)

static int maxvoter_probe(struct platform_device *pdev)
{
	int i;
	int ret;

	for (i = 0; i < NUM_PDS; i++) {
		struct maxvoter_pd *pd = maxvoter_pds + i;

		pd->dev = dev_pm_domain_attach_by_name(&pdev->dev, pd->name);
		if (IS_ERR(pd->dev))
			return PTR_ERR(pd->dev);
		dev_pm_genpd_set_performance_state(pd->dev, INT_MAX);

		ret = pm_runtime_get_sync(pd->dev);
		WARN_ON(ret);
	}

	return 0;
}

static int maxvoter_suspend(struct device *dev)
{
	int i;

	return 0;


	for (i = 0; i < NUM_PDS; i++) {
		struct maxvoter_pd *pd = maxvoter_pds + i;

		/*
		 * We leave the "active only" vote at suspend and only disable
		 * the other vote.  This means that the vote will automatically
		 * be removed when the CPU goes down.
		 *
		 * NOTE that the only reason we even need to vote for the
		 * non-active only domains to begin with is so that we handle
		 * the case when we go into a low enough idle state that CPUs
		 * go offline.  Said another way: we want to keep our
		 * "max vote" enabled for deep CPU idle, just not suspend.
		 */
		if (pd->active_only)
			continue;

		/* TODO: do this, or call pm_runtime_put??? */
		dev_pm_genpd_set_performance_state(pd->dev, 0);
	}

	return 0;
}

static int maxvoter_resume(struct device *dev)
{
	int i;

	return 0;

	for (i = 0; i < NUM_PDS; i++) {
		struct maxvoter_pd *pd = maxvoter_pds + i;

		if (pd->active_only)
			continue;

		dev_pm_genpd_set_performance_state(pd->dev, INT_MAX);
	}

	return 0;
}

static const struct of_device_id maxvoter_match_table[] = {
	{ .compatible = "qcom,maxvoter" },
	{ },
};

static const struct dev_pm_ops maxvoter_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(maxvoter_suspend, maxvoter_resume)
};

static struct platform_driver maxvoter_driver = {
	.probe  = maxvoter_probe,
	.driver = {
		   .name = "maxvoter",
		   .of_match_table = maxvoter_match_table,
		   .pm = &maxvoter_pm_ops,
	},
};

static int __init maxvoter_init(void)
{
	return platform_driver_register(&maxvoter_driver);
}
arch_initcall(maxvoter_init);
