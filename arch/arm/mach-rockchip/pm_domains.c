/*
 * Rockchip Generic power domain support.
 *
 * Copyright (c) 2014 ROCKCHIP, Co. Ltd.
 * Author: Jack Dai <jack.dai@rock-chips.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#define DEBUG

#include <linux/module.h>
#include <linux/io.h>
#include <linux/err.h>
#include <linux/slab.h>
#include <linux/pm_clock.h>
#include <linux/pm_domain.h>
#include <linux/of_address.h>
#include <linux/of_platform.h>
#include <linux/sched.h>
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/regmap.h>
#include <linux/mfd/syscon.h>
#include <linux/spinlock.h>
#include <dt-bindings/power-domain/rk3288.h>

struct rockchip_domain_info {
	u32 id;
	int pwr_shift;
	int status_shift;
	int req_shift;
	int idle_shift;
	int ack_shift;
};

struct rockchip_pmu_info {
	u32 pwr_offset;
	u32 status_offset;
	u32 req_offset;
	u32 idle_offset;
	u32 ack_offset;

	int num_domains;
	const struct rockchip_domain_info *domain_info;
};

struct rockchip_pm_domain {
	struct generic_pm_domain genpd;
	const struct rockchip_domain_info *info;
	struct rockchip_pmu *pmu;
	int num_clks;
	struct clk *clks[];
};

struct rockchip_pmu {
	struct device *dev;
	struct regmap *regmap;
	const struct rockchip_pmu_info *info;
	struct mutex mutex;
	int num_domains;
	struct rockchip_pm_domain *domains[];
};

#define to_rockchip_pd(gpd) container_of(gpd, struct rockchip_pm_domain, genpd)

#define DOMAIN(_id, _pwr_s, _status_s, _req_s, _idle_s, _ack_s)	\
{								\
	.id = _id,						\
	.pwr_shift = _pwr_s,					\
	.status_shift = _status_s,				\
	.req_shift = _req_s,					\
	.idle_shift = _idle_s,					\
	.ack_shift = _ack_s,					\
}

#define DOMAIN_RK3288(_id, _pwr_s, _status_s, _req_s) \
	DOMAIN(_id, _pwr_s, _status_s, _req_s, _req_s, (_req_s) + 16)

static int rockchip_pmu_set_idle_request(struct rockchip_pm_domain *pd,
					 bool idle)
{
	struct rockchip_pmu *pmu = pd->pmu;
	const struct rockchip_domain_info *pd_info = pd->info;
	const struct rockchip_pmu_info *pmu_info = pmu->info;
	u32 idle_mask = BIT(pd_info->idle_shift);
	u32 idle_target = idle << (pd_info->idle_shift);
	u32 ack_mask = BIT(pd_info->ack_shift);
	u32 ack_target = idle << (pd_info->ack_shift);
	unsigned int mask = BIT(pd_info->req_shift);
	unsigned int val = (idle) ? mask : 0;

	regmap_update_bits(pmu->regmap, pmu_info->req_offset, mask, val);

	dsb();

	do {
		regmap_read(pmu->regmap, pmu_info->ack_offset, &val);
	} while ((val & ack_mask) != ack_target);

	do {
		regmap_read(pmu->regmap, pmu_info->idle_offset, &val);
	} while ((val & idle_mask) != idle_target);

	return 0;
}

static bool rockchip_pmu_power_domain_is_on(struct rockchip_pm_domain *pd)
{
	struct rockchip_pmu *pmu = pd->pmu;
	const struct rockchip_domain_info *pd_info = pd->info;
	const struct rockchip_pmu_info *pmu_info = pmu->info;
	unsigned int val;

	regmap_read(pmu->regmap, pmu_info->status_offset, &val);

	/* 1'b0: power on, 1'b1: power off */
	return !(val & BIT(pd_info->status_shift));
}

static void rockchip_pmu_set_power_domain(struct rockchip_pm_domain *pd,
					  bool on)
{
	struct rockchip_pmu *pmu = pd->pmu;
	const struct rockchip_domain_info *pd_info = pd->info;
	const struct rockchip_pmu_info *pmu_info = pmu->info;
	unsigned int mask = BIT(pd_info->pwr_shift);
	unsigned int val;

	val = (on) ? 0 : mask;
	regmap_update_bits(pmu->regmap, pmu_info->pwr_offset, mask, val);

	dsb();

	do {
		regmap_read(pmu->regmap, pmu_info->status_offset, &val);
	} while ((val & BIT(pd_info->status_shift)) == on);
}

static int rockchip_pd_power(struct rockchip_pm_domain *pd, bool power_on)
{
	struct rockchip_pmu *pmu = pd->pmu;
	int i;

	dev_dbg(pmu->dev, "requesting transition for PM domain %s: %s\n",
		pd->genpd.name, power_on ? "on" : "off");

	mutex_lock(&pmu->mutex);

	if (rockchip_pmu_power_domain_is_on(pd) != power_on) {

		for (i = 0; i < pd->num_clks; i++)
			clk_enable(pd->clks[i]);

		if (!power_on) {
			/* FIXME: add code to save AXI_QOS */
			/* if power down, idle request to NIU first */
			rockchip_pmu_set_idle_request(pd, true);
		}

		rockchip_pmu_set_power_domain(pd, power_on);

		if (power_on) {
			/* if power up, idle request release to NIU */
			rockchip_pmu_set_idle_request(pd, false);
			/* FIXME: add code to restore AXI_QOS */
		}

		for (i = pd->num_clks; i >= 0; i--)
			clk_disable(pd->clks[i]);

	}

	mutex_unlock(&pmu->mutex);

	return 0;
}

static int rockchip_pd_power_on(struct generic_pm_domain *domain)
{
	struct rockchip_pm_domain *pd = to_rockchip_pd(domain);

	return rockchip_pd_power(pd, true);
}

static int rockchip_pd_power_off(struct generic_pm_domain *domain)
{
	struct rockchip_pm_domain *pd = to_rockchip_pd(domain);

	return rockchip_pd_power(pd, false);
}

static void rockchip_pd_attach_dev(struct device *dev)
{
	struct generic_pm_domain *genpd = pd_to_genpd(dev->pm_domain);
	struct clk *clk;
	int i;
	int error;

	dev_dbg(dev, "attaching to power domain '%s'\n", genpd->name);

	error = pm_clk_create(dev);
	if (error) {
		dev_err(dev, "pm_clk_create failed %d\n", error);
		return;
	}

	while ((clk = of_clk_get(dev->of_node, i++)) && !IS_ERR(clk)) {
		error = pm_clk_add_clk(dev, clk);
		clk_put(clk);
		if (error) {
			dev_err(dev, "pm_clk_add_clk failed %d\n", error);
			pm_clk_destroy(dev);
			return;
		}
		dev_dbg(dev, "added clock '%s' to list of PM clocks\n",
			__clk_get_name(clk));
	}
}

static void rockchip_pd_detach_dev(struct device *dev)
{
	struct generic_pm_domain *genpd = pd_to_genpd(dev->pm_domain);

	dev_dbg(dev, "detaching from power domain %s\n", genpd->name);

	pm_clk_destroy(dev);
}

static int rockchip_pd_start_dev(struct device *dev)
{
	struct generic_pm_domain *genpd = pd_to_genpd(dev->pm_domain);

	dev_dbg(dev, "starting device in power domain '%s'\n", genpd->name);

	return pm_clk_resume(dev);
}

static int rockchip_pd_stop_dev(struct device *dev)
{
	struct generic_pm_domain *genpd = pd_to_genpd(dev->pm_domain);

	dev_dbg(dev, "stopping device in power domain '%s'\n", genpd->name);

	return pm_clk_suspend(dev);
}

struct generic_pm_domain *
of_rockchip_pd_xlate(struct of_phandle_args *spec, void *data)
{
	struct  rockchip_pmu *pmu = data;
	struct rockchip_pm_domain *pd;
	int i;

	if (spec->args_count != 1)
		return ERR_PTR(-EINVAL);

	for (i = 0; i < pmu->num_domains; i++) {
		pd = pmu->domains[i];
		if (pd->info->id == spec->args[0])
			return &pd->genpd;
	}

	return ERR_PTR(-EINVAL);
}

static const struct rockchip_domain_info *
rockchip_find_domain_info(const struct rockchip_pmu_info *pmu_info, u32 id)
{
	int i;

	for (i = 0; i < pmu_info->num_domains; i++) {
		if (pmu_info->domain_info[i].id == id)
			return &pmu_info->domain_info[i];
	}

	return NULL;
}

static int rockchip_pm_add_one_domain(struct rockchip_pmu *pmu,
				      struct device_node *node)
{
	const struct rockchip_domain_info *pd_info;
	struct rockchip_pm_domain *pd;
	struct clk *clk;
	int clk_cnt;
	int i;
	u32 id;
	int error;

	error = of_property_read_u32(node, "reg", &id);
	if (error) {
		dev_err(pmu->dev, "failed to retrieve domain id (reg): %d\n",
			error);
		return -EINVAL;
	}

	pd_info = rockchip_find_domain_info(pmu->info, id);
	if (!pd_info) {
		dev_err(pmu->dev, "invalid domain id %d\n", id);
		return -EINVAL;
	}

	clk_cnt = of_count_phandle_with_args(node, "clocks", "#clock-cells");
	pd = devm_kzalloc(pmu->dev,
			  sizeof(*pd) + clk_cnt * sizeof(pd->clks[0]),
			  GFP_KERNEL);
	if (!pd)
		return -ENOMEM;

	pd->genpd.name = node->name;
	pd->genpd.power_off = rockchip_pd_power_off;
	pd->genpd.power_on = rockchip_pd_power_on;
	pd->genpd.attach_dev = rockchip_pd_attach_dev;
	pd->genpd.detach_dev = rockchip_pd_detach_dev;
	pd->genpd.dev_ops.start = rockchip_pd_start_dev;
	pd->genpd.dev_ops.stop = rockchip_pd_stop_dev;
	pm_genpd_init(&pd->genpd, NULL, false);

	pd->info = pd_info;
	pd->pmu = pmu;
	pd->num_clks = clk_cnt;

	for (i = 0; i < clk_cnt; i++) {
		clk = of_clk_get(node, i);
		if (IS_ERR(clk)) {
			error = PTR_ERR(clk);
			dev_err(pmu->dev,
				"failed to get clk (index %d): %d\n",
				i, error);
			goto err_out;
		}

		error = clk_prepare(clk);
		if (error) {
			dev_err(pmu->dev,
				"failed to prepare clk (index %d): %d\n",
				i, error);
			clk_put(clk);
			goto err_out;
		}

		pd->clks[i] = clk;
	}

	pmu->domains[pmu->num_domains++] = pd;
	return 0;

err_out:
	while (--i >= 0) {
		clk_unprepare(pd->clks[i]);
		clk_put(pd->clks[i]);
	}
	return error;
}

static void rockchip_pm_remove_one_domain(struct rockchip_pm_domain *pd)
{
	int i;

	for (i = 0; i < pd->num_clks; i++) {
		clk_unprepare(pd->clks[i]);
		clk_put(pd->clks[i]);
	}

	/* devm will free our memory */
}

static const struct of_device_id rockchip_pm_domain_dt_match[];

static int rockchip_pm_domain_probe(struct platform_device *pdev)
{
	struct device_node *np = pdev->dev.of_node, *node;
	struct rockchip_pmu *pmu;
	const struct of_device_id *match;
	int num_domains;
	int error;

	if (!np) {
		dev_err(&pdev->dev, "device tree node not found\n");
		return -ENXIO;
	}

	num_domains = of_get_available_child_count(np);

	pmu = devm_kzalloc(&pdev->dev,
			   sizeof(*pmu) +
				num_domains * sizeof(pmu->domains[0]),
			   GFP_KERNEL);
	if (!pmu)
		return -ENOMEM;

	pmu->dev = &pdev->dev;
	mutex_init(&pmu->mutex);

	match = of_match_node(rockchip_pm_domain_dt_match, np);
	pmu->info = (const struct rockchip_pmu_info *)match->data;

	node = of_parse_phandle(np, "rockchip,pmu", 0);
	pmu->regmap = syscon_node_to_regmap(node);
	of_node_put(node);
	if (IS_ERR(pmu->regmap)) {
		error = PTR_ERR(pmu->regmap);
		dev_err(&pdev->dev, "failed to get PMU regmap: %d\n", error);
		return error;
	}

	for_each_available_child_of_node(np, node) {
		error = rockchip_pm_add_one_domain(pmu, node);
		if (error) {
			dev_err(&pdev->dev, "failed to handle node %s: %d\n",
				node->name, error);
			goto err_out;
		}
	}

	BUG_ON(pmu->num_domains != num_domains);

	__of_genpd_add_provider(np, of_rockchip_pd_xlate, pmu);

	return 0;

err_out:
	while (--pmu->num_domains >= 0)
		rockchip_pm_remove_one_domain(pmu->domains[pmu->num_domains]);

	return error;
}

static const struct rockchip_domain_info rk3288_pm_domains[] = {
	DOMAIN_RK3288(RK3288_PD_GPU, 9, 9, 2),
	DOMAIN_RK3288(RK3288_PD_VIO, 7, 7, 4),
	DOMAIN_RK3288(RK3288_PD_VIDEO, 8, 8, 3),
	DOMAIN_RK3288(RK3288_PD_HEVC, 14, 10, 9),
};

static const struct rockchip_pmu_info rk3288_pmu = {
	.pwr_offset = 0x08,
	.status_offset = 0x0c,
	.req_offset = 0x10,
	.idle_offset = 0x14,
	.ack_offset = 0x14,
	.num_domains = ARRAY_SIZE(rk3288_pm_domains),
	.domain_info = rk3288_pm_domains,
};

static const struct of_device_id rockchip_pm_domain_dt_match[] = {
	{
		.compatible = "rockchip,rk3288-power-controller",
		.data = (void *)&rk3288_pmu,
	},
	{ /* sentinel */ },
};
MODULE_DEVICE_TABLE(of, rockchip_pm_domain_dt_match);

static struct platform_driver rockchip_pm_domain_driver = {
	.probe = rockchip_pm_domain_probe,
	.driver = {
		.name   = "rockchip-pm-domain",
		.owner  = THIS_MODULE,
		.of_match_table = rockchip_pm_domain_dt_match,
		/*
		 * We can't forcibly eject devices form power domain,
		 * so we can't really remove power domains once they
		 * were added.
		 */
		.suppress_bind_attrs = true,
	},
};

static int __init rockchip_pm_domain_drv_register(void)
{
	return platform_driver_register(&rockchip_pm_domain_driver);
}
postcore_initcall(rockchip_pm_domain_drv_register);
