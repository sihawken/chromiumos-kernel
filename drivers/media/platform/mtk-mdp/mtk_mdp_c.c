#include <linux/component.h>
#include <linux/module.h>
#include <linux/of_device.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>

static int mtk_mdp_comp_bind(struct device *dev, struct device *master,
			void *data)
{
	dev_info(dev, "%s()\n", __func__);

	return 0;
}

static void mtk_mdp_comp_unbind(struct device *dev, struct device *master,
			   void *data)
{
	dev_info(dev, "%s()\n", __func__);
}

static const struct component_ops mtk_mdp_component_ops = {
        .bind   = mtk_mdp_comp_bind,
        .unbind = mtk_mdp_comp_unbind,
};

static int mtk_mdp_comp_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *vpu_node;
	int ret;

	dev_info(dev, "%s()\n", __func__);

	vpu_node = of_parse_phandle(dev->of_node, "mediatek,vpu", 0);
	if (vpu_node) {
		dev_info(dev, "vpu node found, not probing\n");
		return -ENODEV;
	}

	pm_runtime_enable(dev);
	ret = component_add(dev, &mtk_mdp_component_ops);
	if (ret)
		dev_err(dev, "Failed to add component: %d\n", ret);
	return ret;
}

static int mtk_mdp_comp_remove(struct platform_device *pdev)
{
        struct device *dev = &pdev->dev;

	dev_info(dev, "%s()\n", __func__);
	component_del(dev, &mtk_mdp_component_ops);
	pm_runtime_disable(dev);
	return 0;
}

static const struct of_device_id mtk_mdp_comp_driver_dt_match[] = {
    { .compatible = "mediatek,mt8173-mdp-rdma"},
    { .compatible = "mediatek,mt8173-mdp-wdma"},
    { .compatible = "mediatek,mt8173-mdp-wrot"},
    { .compatible = "mediatek,mt8173-mdp-rsz"},
    {},
};
MODULE_DEVICE_TABLE(of, mtk_mdp_comp_driver_dt_match);

struct platform_driver mtk_mdp_component_driver = {
        .probe          = mtk_mdp_comp_probe,
        .remove         = mtk_mdp_comp_remove,
        .driver         = {
                .name   = "mediatek-mdp-comp",
                .owner  = THIS_MODULE,
                .of_match_table = mtk_mdp_comp_driver_dt_match,
        },
};

