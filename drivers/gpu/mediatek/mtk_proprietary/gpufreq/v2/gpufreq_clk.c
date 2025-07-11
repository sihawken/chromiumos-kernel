#include <linux/clk-provider.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/module.h>
#include <gpufreq_v2.h>

int gpufreq_clk_prepare(struct clk_hw *hw)
{
	pr_info("@%s:", __func__);
	return 0;
}

static void gpureq_clk_unprepare(struct clk_hw *hw)
{
	pr_info("@%s:", __func__);
}

static int gpufreq_clk_enable(struct clk_hw *hw)
{
	pr_info("@%s:", __func__);
	return 0;
}

static void gpufreq_clk_disable(struct clk_hw *hw)
{
	pr_info("@%s:", __func__);
}

static int gpufreq_clk_is_enabled(struct clk_hw *hw)
{
	pr_info("@%s:", __func__);
	return true;
}

static int gpufreq_clk_set_rate(struct clk_hw *hw, unsigned long rate,
				unsigned long parent_rate)
{
	unsigned long freq_khz;
	int opp_idx;

	pr_info("@%s: rate: %lu, parent_rate: %lu", __func__, rate,
		parent_rate);

	freq_khz = rate / 1000;
	opp_idx = gpufreq_get_oppidx_by_freq(TARGET_STACK, freq_khz);
	gpufreq_set_limit(TARGET_STACK, LIMIT_THERMAL_AP, freq_khz,
			  GPUPPM_KEEP_IDX);
	gpufreq_fix_target_oppidx(TARGET_STACK, opp_idx);

	return 0;
}

static unsigned long gpufreq_clk_recalc_rate(struct clk_hw *hw,
					     unsigned long parent_rate)
{
	unsigned long rate;
	int opp_idx;

	opp_idx = gpufreq_get_cur_oppidx(TARGET_STACK);
	rate = gpufreq_get_freq_by_idx(TARGET_STACK, opp_idx) * 1000;

	pr_info("@%s: rate: %lu, parent_rate: %lu", __func__, rate,
		parent_rate);

	return rate;
}

static long gpufreq_clk_round_rate(struct clk_hw *hw, unsigned long rate,
				   unsigned long *parent_rate)
{
	int opp_idx;

	opp_idx = gpufreq_get_cur_oppidx(TARGET_STACK);
	rate = gpufreq_get_freq_by_idx(TARGET_STACK, opp_idx) * 1000;

	pr_info("@%s:", __func__);

	return rate;
}

static int gpufreq_clk_determine_rate(struct clk_hw *hw,
				      struct clk_rate_request *req)
{
	pr_info("@%s: rate: %lu, min_rate: %lu, max_rate: %lu, best_parent_rate: %lu",
		__func__, req->rate, req->min_rate, req->max_rate,
		req->best_parent_rate);
	return req->rate;
}

static const struct clk_ops gpufreq_clk_ops = {
	.prepare = gpufreq_clk_prepare,
	.unprepare = gpureq_clk_unprepare,
	.enable = gpufreq_clk_enable,
	.disable = gpufreq_clk_disable,
	.is_enabled = gpufreq_clk_is_enabled,
	.set_rate = gpufreq_clk_set_rate,
	.recalc_rate = gpufreq_clk_recalc_rate,
	.round_rate = gpufreq_clk_round_rate,
	.determine_rate = gpufreq_clk_determine_rate,
};

static struct clk_hw_onecell_data *alloc_clk_data(struct platform_device *pdev,
						  unsigned int clk_num,
						  struct clk_hw *gate_hw)
{
	struct clk_hw_onecell_data *clk_data;
	int i;

	clk_data = devm_kzalloc(&pdev->dev, struct_size(clk_data, hws, clk_num),
				GFP_KERNEL);
	if (!clk_data)
		return NULL;

	clk_data->num = clk_num;

	for (i = 0; i < clk_num; i++)
		clk_data->hws[i] = gate_hw;

	return clk_data;
}

static int myclk_probe(struct platform_device *pdev)
{
	struct clk_hw_onecell_data *clk_data;
	struct clk_init_data init = {};
	int ret;

	static struct clk_hw gate_hw;
	init.name = "gpufreq_gate_clk";
	init.ops = &gpufreq_clk_ops;
	init.flags = 0;
	//init.parent_names = (const char *[]){"osc"};
	init.parent_names = NULL;
	init.num_parents = 0;

	gate_hw.init = &init;
	ret = devm_clk_hw_register(&pdev->dev, &gate_hw);
	if (ret)
		return ret;

	clk_data = alloc_clk_data(pdev, 1, &gate_hw);

	ret = devm_of_clk_add_hw_provider(&pdev->dev, of_clk_hw_onecell_get,
					  clk_data);
	if (ret)
		return ret;

	dev_info(&pdev->dev, "gpufreq clk provider registered");
	return 0;
}

static const struct of_device_id myclk_of_match[] = {
	{
		.compatible = "mediatek,gpufreq-clk",
	},
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, myclk_of_match);

static struct platform_driver myclk_driver = {
    .probe = myclk_probe,
    .driver = {
        .name = "gpufreqclk",
        .of_match_table = myclk_of_match,
    },
};
module_platform_driver(myclk_driver);

MODULE_LICENSE("GPL");
