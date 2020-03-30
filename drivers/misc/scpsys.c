
#include <linux/debugfs.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
struct scpsys_priv {
	void __iomem *scpsys;
};

static int scpsys_platform_probe(struct platform_device *pdev)
{
	int ret;
	struct resource *res;
	struct device *dev = &pdev->dev;
	struct scpsys_priv *priv;

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	priv->scpsys = devm_ioremap_resource(dev, res);
	if (IS_ERR(priv->scpsys)) {
		ret = PTR_ERR(priv->scpsys);
		dev_err(dev, "devm_ioremap_resource: %d\n", ret);
		goto leave;
	}

	ret = 0;
leave:
	return ret;
}

static int scpsys_platform_remove(struct platform_device *pdev)
{
	return 0;
}

#ifdef CONFIG_OF
static const struct of_device_id scpsys_of_match[] = {
	{ .compatible = "mediatek,mt8192-scpsys" },
	{},
};
MODULE_DEVICE_TABLE(of, scpsys_of_match);
#endif

static struct platform_driver scpsys_platform_driver = {
	.driver = {
		.name = "scpsys",
		.of_match_table = of_match_ptr(scpsys_of_match),
		.owner = THIS_MODULE,
	},
	.probe = scpsys_platform_probe,
	.remove = scpsys_platform_remove,
};

module_platform_driver(scpsys_platform_driver);

MODULE_VERSION("0.0.1");
MODULE_LICENSE("GPL v2");
