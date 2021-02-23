// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/mfd/syscon.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_clk.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/pm_domain.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>

#include <dt-bindings/apusys/mt8192-apusys-power.h>
#include "apusys-pm-domains.h"

#define MTK_POLL_DELAY_US		10
#define MTK_POLL_TIMEOUT		USEC_PER_SEC

/*infra register */
#define SPM_BUCK_ISOLATION      (0x39C)
#define SPM_CROSS_WAKE_M01_REQ  (0x670)
#define SPM_OTHER_PWR_STATUS    (0x178)
#define APMCU_WAKEUP_APU        (0x1 << 0)

/* apu rpc register */
#define APUSYS_RPC_TOP_CON      (0x000)
#define APUSYS_RPC_TOP_SEL      (0x004)
#define APUSYS_RPC_INTF_PWR_RDY (0x044)

#define APUSYS_RPC_SW_TYPE0     (0x200)
#define APUSYS_RPC_SW_TYPE1     (0x210)
#define APUSYS_RPC_SW_TYPE2     (0x220)
#define APUSYS_RPC_SW_TYPE3     (0x230)
#define APUSYS_RPC_SW_TYPE4     (0x240)
#define APUSYS_RPC_SW_TYPE6     (0x260)
#define APUSYS_RPC_SW_TYPE7     (0x270)

/* apu vcore */
#define APUSYS_VCORE_CG_CLR		(0x008)

/* apu conn */
#define APUSYS_CONN_CG_CLR		(0x008)

struct apusys {
	struct device *dev;

	void __iomem *rpc;
	void __iomem *acc;
	void __iomem *vcore;
	void __iomem *conn;
	void __iomem *conn1;
	void __iomem *ao_ctrl;
	void __iomem *infracfg;

	struct regulator *vsram_supply;
	struct regulator *vvpu_supply;
	const struct apusys_data *data;
	struct genpd_onecell_data pd_data;
	struct generic_pm_domain *domains[];
};

struct apusys_domain {
	struct generic_pm_domain genpd;
	const struct apusys_domain_data *data;
	struct apusys *apusys;
	int num_clks;
	struct clk_bulk_data *clks;
	struct clk *clk_top_conn;
	struct clk *clk_top_ipu_if;
	struct clk *clk_off;
	struct clk *clk_on_def;
	struct regulator *supply;
};

#define to_apusys_domain(gpd) container_of(gpd, struct apusys_domain, genpd)

static const struct apusys_domain_data apusys_domain_data_mt8192[] = {
	[MT8192_POWER_DOMAIN_APUSYS_TOP] = {
		.domain_idx = 0,
		.caps = APUSYS_PD_IPUIF_HW_CG,
	}
};

static const struct apusys_data mt8192_apusys_data = {
	.domains_data = apusys_domain_data_mt8192,
	.num_domains = ARRAY_SIZE(apusys_domain_data_mt8192),
};

static int apusys_top_power_on(struct generic_pm_domain *genpd)
{
	struct apusys_domain *pd = to_apusys_domain(genpd);
	struct apusys *apusys = pd->apusys;
	int ret, tmp;

	if (apusys->vsram_supply) {
		ret = regulator_enable(apusys->vsram_supply);
		if (ret < 0)
			goto err_regulator;
	}

	if (apusys->vvpu_supply) {
		ret = regulator_enable(apusys->vvpu_supply);
		if (ret < 0)
			return ret;
	}

	writel(readl(apusys->infracfg + SPM_BUCK_ISOLATION) & ~(0x00000021),
		apusys->infracfg + SPM_BUCK_ISOLATION);

	if (APUSYS_PD_CAPS(pd, APUSYS_PD_IPUIF_HW_CG)) {
		ret = clk_prepare_enable(pd->clk_top_conn);
		if (ret) {
			dev_err(apusys->dev, "unable to enable clk_top_conn clock\n");
			goto err_clk;
		}

		ret = clk_set_parent(pd->clk_top_ipu_if, pd->clk_on_def);
		if (ret) {
			dev_err(apusys->dev, "unable to set mux of clk_top_ipu_if clock\n");
			goto err_clk;
		}

		/* the ipuif may only swich mux and gatting by HW. Only enable once. */
		if (!__clk_is_enabled (pd->clk_top_ipu_if)) {		
			ret = clk_prepare_enable(pd->clk_top_ipu_if);
			if (ret) {
				dev_err(apusys->dev, "unable to enable clk_top_ipu_if clock\n");
				goto err_clk;
			}
		}		
	} else {
		ret = clk_bulk_enable(pd->num_clks, pd->clks);
		if (ret)
			goto err_clk;
	}

	writel(readl(apusys->infracfg + SPM_CROSS_WAKE_M01_REQ) | APMCU_WAKEUP_APU,
		apusys->infracfg + SPM_CROSS_WAKE_M01_REQ);

	ret = readl_poll_timeout(apusys->infracfg + SPM_OTHER_PWR_STATUS, tmp,
		(tmp & (0x1UL << 5)) == (0x1UL << 5),
		MTK_POLL_DELAY_US, MTK_POLL_TIMEOUT);
	if (ret < 0)
		goto err_pwr_ack;

	ret = readl_poll_timeout(apusys->rpc + APUSYS_RPC_INTF_PWR_RDY, tmp,
		(tmp & (0x1UL << 0)) == (0x1UL << 0),
		MTK_POLL_DELAY_US, MTK_POLL_TIMEOUT);
	if (ret < 0)
		goto err_pwr_ack;

	writel(0xFFFFFFFF, apusys->vcore + APUSYS_VCORE_CG_CLR);
	writel(0xFFFFFFFF, apusys->conn + APUSYS_CONN_CG_CLR);

	dev_info(apusys->dev, "%s spm_wake_bit: 0x%x, rpcValue: 0x%x\n",
		__func__,
		readl(apusys->infracfg + SPM_CROSS_WAKE_M01_REQ),
		readl(apusys->rpc + APUSYS_RPC_INTF_PWR_RDY));

	return 0;

err_pwr_ack:
	clk_bulk_disable(pd->num_clks, pd->clks);
err_clk:
	clk_disable_unprepare(pd->clk_top_conn);
	clk_disable_unprepare(pd->clk_top_ipu_if);
	if (apusys->vvpu_supply)
		ret = regulator_disable(apusys->vvpu_supply);
err_regulator:
	if (apusys->vsram_supply)
		ret = regulator_disable(apusys->vsram_supply);

	dev_err(apusys->dev, "Failed to power on apusys top\n");

	return ret;
}

static int apusys_top_power_off(struct generic_pm_domain *genpd)
{
	struct apusys_domain *pd = to_apusys_domain(genpd);
	struct apusys *apusys = pd->apusys;
	int ret, tmp;

	writel(0xFFFFFFFF, apusys->vcore + APUSYS_VCORE_CG_CLR);
	writel(0xFFFFFFFF, apusys->conn + APUSYS_CONN_CG_CLR);

	writel(readl(apusys->infracfg + SPM_CROSS_WAKE_M01_REQ) &
		~APMCU_WAKEUP_APU, apusys->infracfg + SPM_CROSS_WAKE_M01_REQ);

	writel(readl(apusys->rpc + APUSYS_RPC_TOP_CON) | 0x1,
		apusys->rpc + APUSYS_RPC_TOP_CON);

	ret = readl_poll_timeout(apusys->rpc + APUSYS_RPC_INTF_PWR_RDY, tmp,
		(tmp & (0x1UL << 0)) == 0x0,
		MTK_POLL_DELAY_US, MTK_POLL_TIMEOUT);
	if (ret < 0) {
		dev_err(apusys->dev, "%s APU RPC: wait until PWR down complete != 0\n", __func__);
		return ret;
	}

	ret = readl_poll_timeout(apusys->infracfg + SPM_OTHER_PWR_STATUS, tmp,
		(tmp & (0x1UL << 5)) == 0x0,
		MTK_POLL_DELAY_US, MTK_POLL_TIMEOUT);
	if (ret < 0) {
		dev_err(apusys->dev, "%s SPM: wait until PWR_ACK != 0\n", __func__);
		return ret;
	}

	dev_info(apusys->dev, "%s spm_wake_bit: 0x%x, rpcValue: 0x%x!\n",
		__func__,
		readl(apusys->infracfg + SPM_CROSS_WAKE_M01_REQ),
		readl(apusys->rpc + APUSYS_RPC_INTF_PWR_RDY));

	if (APUSYS_PD_CAPS(pd, APUSYS_PD_IPUIF_HW_CG)) {
		/* disable conn clk */
		clk_disable_unprepare(pd->clk_top_conn);
		
		/*ipu_if clk is set to 26M */
		ret = clk_set_parent(pd->clk_top_ipu_if, pd->clk_off);
		if (ret) {
			dev_err(apusys->dev, "unable to enable clk_top_ipu_if clock\n");
			return ret;
		}
	} else {
		clk_bulk_disable(pd->num_clks, pd->clks);
	}

	writel(readl(apusys->infracfg + SPM_BUCK_ISOLATION) & 0x00000021,
		apusys->infracfg + SPM_BUCK_ISOLATION);

	if (apusys->vsram_supply) {
		ret = regulator_disable(apusys->vsram_supply);
		if (ret < 0)
			return ret;
	}

	if (apusys->vvpu_supply) {
		ret = regulator_disable(apusys->vvpu_supply);
		if (ret < 0)
			return ret;
	}

	return 0;
}

static struct generic_pm_domain *apusys_add_one_domain(struct apusys *apusys,
		struct device_node *node)
{
	const struct apusys_domain_data *domain_data;
	struct apusys_domain *pd;
	int i, ret;
	struct clk *clk;
	u32 id;

	ret = of_property_read_u32(node, "reg", &id);
	if (ret) {
		dev_dbg(apusys->dev, "%pOF: failed to retrieve domain id from reg: %d\n",
			node, ret);
		return ERR_PTR(-EINVAL);
	}

	if (id >= apusys->data->num_domains) {
		dev_dbg(apusys->dev, "%pOF: invalid domain id %d\n", node, id);
		return ERR_PTR(-EINVAL);
	}

	domain_data = &apusys->data->domains_data[id];

	pd = devm_kzalloc(apusys->dev, sizeof(*pd), GFP_KERNEL);
	if (!pd)
		return ERR_PTR(-ENOMEM);

	pd->data   = domain_data;
	pd->apusys = apusys;

	if (APUSYS_PD_CAPS(pd, APUSYS_PD_IPUIF_HW_CG)) {
		pd->clk_top_conn = of_clk_get_by_name(node, "clk_top_conn");
		if (IS_ERR(pd->clk_top_conn)) {
			dev_err(apusys->dev, "Fail to get clk_top_conn clock\n");
			ret = PTR_ERR(pd->clk_top_conn);
			goto err_put_clocks;
		}

		pd->clk_top_ipu_if = of_clk_get_by_name(node, "clk_top_ipu_if");
		if (IS_ERR(pd->clk_top_ipu_if)) {
			dev_err(apusys->dev, "Fail to get clk_top_ipu_if clock\n");
			ret = PTR_ERR(pd->clk_top_ipu_if);
			goto err_put_clocks;
		}

		pd->clk_off = of_clk_get_by_name(node, "clk_off");
		if (IS_ERR(pd->clk_off)) {
			dev_err(apusys->dev, "Fail to get clk_off clock\n");
			ret = PTR_ERR(pd->clk_off);
			goto err_put_clocks;
		}

		pd->clk_on_def = of_clk_get_by_name(node, "clk_on_default");
		if (IS_ERR(pd->clk_on_def)) {
			dev_err(apusys->dev, "Fail to get clk_on_default clock\n");
			ret = PTR_ERR(pd->clk_on_def);
			goto err_put_clocks;
		}
	} else {
		pd->num_clks = of_clk_get_parent_count(node);
		if (pd->num_clks > 0) {
			pd->clks = devm_kcalloc(apusys->dev, pd->num_clks,
						sizeof(*pd->clks), GFP_KERNEL);
			if (!pd->clks)
				return ERR_PTR(-ENOMEM);
		}

		for (i = 0; i < pd->num_clks; i++) {
			clk = of_clk_get(node, i);
			if (IS_ERR(clk)) {
				ret = PTR_ERR(clk);
				dev_dbg(apusys->dev,
					"%pOF: failed to get clk at index %d: %d\n",
					node, i, ret);
				goto err_put_clocks;
			}
			pd->clks[i].clk = clk;
		}

		ret = clk_bulk_prepare(pd->num_clks, pd->clks);
		if (ret)
			goto err_put_clocks;
	}

	if (apusys->domains[id]) {
		ret = -EINVAL;
		dev_dbg(apusys->dev,
			"power domain with id %d already exists\n", id);
		goto err_unprepare_clocks;
	}

	pd->genpd.name = node->name;
	pd->genpd.power_off = apusys_top_power_off;
	pd->genpd.power_on = apusys_top_power_on;

	/*
	 * Initially turn on all domains to make the domains usable
	 * with !CONFIG_PM and to get the hardware in sync with the
	 * software.  The unused domains will be switched off during
	 * late_init time.
	 */
	ret = pd->genpd.power_on(&pd->genpd);
	if (ret < 0) {
		dev_dbg(apusys->dev, "%pOF: failed to power on domain: %d\n", node, ret);
		goto err_unprepare_clocks;
	}

	pm_genpd_init(&pd->genpd, NULL, false);

	apusys->domains[id] = &pd->genpd;

	return apusys->pd_data.domains[id];

err_unprepare_clocks:
	clk_bulk_unprepare(pd->num_clks, pd->clks);
err_put_clocks:
	clk_bulk_put(pd->num_clks, pd->clks);
	clk_put(pd->clk_top_conn);
	clk_put(pd->clk_top_ipu_if);
	clk_put(pd->clk_off);
	clk_put(pd->clk_on_def);
	return ERR_PTR(ret);
}

static void apusys_remove_one_domain(struct apusys_domain *pd)
{
	int ret;

	if (pd->genpd.power_off)
		pd->genpd.power_off(&pd->genpd);

	/*
	 * We're in the error cleanup already, so we only complain,
	 * but won't emit another error on top of the original one.
	 */
	ret = pm_genpd_remove(&pd->genpd);
	if (ret < 0)
		dev_dbg(pd->apusys->dev,
			"failed to remove domain '%s' : %d - state may be inconsistent\n",
			pd->genpd.name, ret);

	clk_bulk_unprepare(pd->num_clks, pd->clks);
	clk_bulk_put(pd->num_clks, pd->clks);
	clk_disable_unprepare(pd->clk_top_conn);
	clk_disable_unprepare(pd->clk_top_ipu_if);
	clk_put(pd->clk_top_conn);
	clk_put(pd->clk_top_ipu_if);
	clk_put(pd->clk_off);
	clk_put(pd->clk_on_def);
}

static void apusys_domain_cleanup(struct apusys *apusys)
{
	struct generic_pm_domain *genpd;
	struct apusys_domain *pd;
	int i;

	for (i = apusys->pd_data.num_domains - 1; i >= 0; i--) {
		genpd = apusys->pd_data.domains[i];
		if (genpd) {
			pd = to_apusys_domain(genpd);
			apusys_remove_one_domain(pd);
		}
	}
}

static const struct of_device_id apusys_of_match[] = {
	{
		.compatible = "mediatek,apusys-power-controller",
		.data = &mt8192_apusys_data,
	},
	{ }
};

static int apusys_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;
	struct genpd_onecell_data *pd_data;
	const struct apusys_data *data;
	struct device_node *node;
	struct apusys *apusys;
	int i;
	int ret;
	unsigned int regValue = 0;

	data = of_device_get_match_data(&pdev->dev);
	if (!data) {
		dev_dbg(&pdev->dev, "no power controller data\n");
		return -EINVAL;
	}

	apusys = devm_kzalloc(dev, struct_size(apusys, domains, data->num_domains),
						GFP_KERNEL);
	if (!apusys)
		return -ENOMEM;

	apusys->dev = dev;
	apusys->data = data;
	apusys->pd_data.domains = apusys->domains;
	apusys->pd_data.num_domains = data->num_domains;

	/* Vsram */
	apusys->vsram_supply = devm_regulator_get_optional(dev, "vsram_apu");
	if (IS_ERR(apusys->vsram_supply)) {
		ret = PTR_ERR(apusys->vsram_supply);
		if (ret != -EPROBE_DEFER) {
			dev_err(dev, "vsram_supply fail, ret=%d", ret);
			apusys->vsram_supply = NULL;
		}
		return ret;
	}

	/* Vvpu */
	apusys->vvpu_supply = devm_regulator_get_optional(dev, "vvpu");
	if (IS_ERR(apusys->vvpu_supply)) {
		ret = PTR_ERR(apusys->vvpu_supply);
		if (ret != -EPROBE_DEFER) {
			dev_err(dev, "vvpu_supply fail, ret=%d", ret);
			apusys->vsram_supply = NULL;
		}
		return ret;
	}

	/*  apusys rpc */
	if (!np) {
		dev_err(dev, "get apusys top device node err\n");
		return -ENODEV;
	}
	apusys->rpc = of_iomap(np, 0);
	if (IS_ERR(apusys->rpc)) {
		dev_err(dev, "Unable to iomap rpc\n");
		return PTR_ERR(apusys->rpc);
	}

	/* infra */
	node = of_parse_phandle(np, "mediatek,scpsys", 0);
	if (!node) {
		dev_err(dev, "No scpsys specified\n");
		return -ENODEV;;
	}

	if (node) {
		apusys->infracfg = of_iomap(node, 0);
		if (IS_ERR(apusys->infracfg)) {
			of_node_put(node);
			dev_err(dev, "Unable to iomap infracfg\n");
			return PTR_ERR(apusys->infracfg);
		}
	}
	of_node_put(node);

	/* apusys conn */
	node = of_parse_phandle(np, "mediatek,apu_conn", 0);
	if (node) {
		apusys->conn = of_iomap(node, 0);
		if (IS_ERR(apusys->conn)) {
			of_node_put(node);
			dev_dbg(dev, "Unable to iomap apu_conn_base_addr\n");
			return PTR_ERR(apusys->conn);
		}
	}
	of_node_put(node);

	/* apusys vcore */
	node = of_parse_phandle(np, "mediatek,apu_vcore", 0);
	if (node) {
		apusys->vcore = of_iomap(node, 0);
		if (IS_ERR(apusys->vcore)) {
			of_node_put(node);
			dev_dbg(dev, "Unable to iomap apu_vcore\n");
			return PTR_ERR(apusys->vcore);
		}
	}
	/*
	 * set memory type to PD or sleep group
	 * sw_type register for each memory group, set to PD mode default
	 */
	writel(0xFF, apusys->rpc+APUSYS_RPC_SW_TYPE0); // APUTOP
	writel(0x7, apusys->rpc+APUSYS_RPC_SW_TYPE2);	// VPU0
	writel(0x7, apusys->rpc+APUSYS_RPC_SW_TYPE3);	// VPU1
	writel(0x3, apusys->rpc+APUSYS_RPC_SW_TYPE6);	// MDLA0

	/* mask RPC IRQ and bypass WFI */
	regValue = readl(apusys->rpc+APUSYS_RPC_TOP_SEL);
	regValue |= 0x9E;
	regValue |= BIT(10);
	writel(regValue, apusys->rpc+APUSYS_RPC_TOP_SEL);

	for_each_available_child_of_node(np, node) {
		struct generic_pm_domain *domain;

		domain = apusys_add_one_domain(apusys, node);
		if (IS_ERR(domain)) {
			ret = PTR_ERR(domain);
			of_node_put(node);
			goto err_cleanup_domains;
		}
	}

	ret = of_genpd_add_provider_onecell(np, &apusys->pd_data);
	if (ret) {
		dev_dbg(dev, "failed to add provider: %d\n", ret);
		goto err_cleanup_domains;
	}

	pd_data = &apusys->pd_data;
	for (i = 0; i < data->num_subdomains; i++) {
		const struct apusys_subdomain *sd = &data->subdomains[i];

		ret = pm_genpd_add_subdomain(pd_data->domains[sd->origin],
					     pd_data->domains[sd->subdomain]);
		if (ret && IS_ENABLED(CONFIG_PM))
			dev_dbg(&pdev->dev, "Failed to add subdomain: %d\n",
				ret);
	}

	return 0;

err_cleanup_domains:
	dev_dbg(dev, "err_cleanup_domains: %d\n", ret);
	apusys_domain_cleanup(apusys);
	return ret;

}

static struct platform_driver apusys_pm_domain_driver = {
	.probe = apusys_probe,
	.driver = {
		.name = "apusys-power-controller",
		.suppress_bind_attrs = true,
		.of_match_table = apusys_of_match,
	},
};
builtin_platform_driver(apusys_pm_domain_driver);
