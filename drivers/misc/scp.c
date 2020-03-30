#include <linux/debugfs.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

struct scp_priv {
	void __iomem *sram;
	unsigned int sram_size;
	void __iomem *clk;
	void __iomem *cfg;
	void __iomem *cfg_core0;
};

static void power_on_sram(void *addr)
{
	uint32_t mask = 0xffffffff;

	while (mask) {
		writel(mask, addr);
		mask >>= 1;
	}

	writel(0, addr);
}

static int scp_reset(struct scp_priv *priv)
{
	/* clear SPM interrupt, SCP2SPM_IPC_CLR */
	writel(0xff, priv->cfg + 0x0094);

	/* set reserved memory physical address and size to GPR1/2
	 * (CORE0_R_GPR1, CORE0_R_GPR2)
	 */
	writel((unsigned int)0x50000000, priv->cfg_core0 + 0x0044);
	writel((unsigned int)0x300000, priv->cfg_core0 + 0x0048);

	/* R_CORE0_SW_RSTN_SET */
	writel(1, priv->cfg_core0 + 0x0004);
	/* dsb(SY) */

	readl(priv->cfg_core0 + 0x0004);

	/* enable SRAM clock */
	/* L2TCM_SRAM_PD_0 */
	power_on_sram(priv->clk + 0x00C0);
	/* L2TCM_SRAM_PD_1 */
	power_on_sram(priv->clk + 0x00C4);
	/* L2TCM_SRAM_PD_2 */
	power_on_sram(priv->clk + 0x00C8);
	/* L1TCM_SRAM_PDN */
	power_on_sram(priv->clk + 0x002C);
	/* CPU0_SRAM_PD */
	power_on_sram(priv->clk + 0x0080);

	/* clear whole TCM */
	//memset_io(SCP_TCM, 0, SCP_TCM_SIZE);
	/*copy loader to scp sram*/

	/* release reset (CORE0_SW_RSTN_CLR) */
	writel(1, priv->cfg_core0 + 0x0000);
	/* dsb(SY) */

	return 0;
}

static int scp_platform_probe(struct platform_device *pdev)
{
	int ret;
	struct resource *res;
	struct device *dev = &pdev->dev;
	struct scp_priv *priv;

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	priv->sram = devm_ioremap_resource(dev, res);
	if (IS_ERR(priv->sram)) {
		ret = PTR_ERR(priv->sram);
		dev_err(dev, "devm_ioremap_resource: %d\n", ret);
		goto leave;
	}
	priv->sram_size = (unsigned int)resource_size(res);
	dev_info(dev, "sram base = 0x%px %x\n", priv->sram, priv->sram_size);

	res = platform_get_resource(pdev, IORESOURCE_MEM, 1);
	priv->clk = devm_ioremap_resource(dev, res);
	if (IS_ERR(priv->clk)) {
		ret = PTR_ERR(priv->clk);
		dev_err(dev, "devm_ioremap_resource: %d\n", ret);
		goto leave;
	}

	res = platform_get_resource(pdev, IORESOURCE_MEM, 2);
	priv->cfg = devm_ioremap_resource(dev, res);
	if (IS_ERR(priv->cfg)) {
		ret = PTR_ERR(priv->cfg);
		dev_err(dev, "devm_ioremap_resource: %d\n", ret);
		goto leave;
	}

	res = platform_get_resource(pdev, IORESOURCE_MEM, 3);
	priv->cfg_core0 = devm_ioremap_resource(dev, res);
	if (IS_ERR(priv->cfg_core0)) {
		ret = PTR_ERR(priv->cfg_core0);
		dev_err(dev, "devm_ioremap_resource: %d\n", ret);
		goto leave;
	}

	scp_reset(priv);

	ret = 0;
leave:
	return ret;
}

static int scp_platform_remove(struct platform_device *pdev)
{
	return 0;
}

#ifdef CONFIG_OF
static const struct of_device_id scp_of_match[] = {
	{ .compatible = "mediatek,mt8192-scp" },
	{},
};
MODULE_DEVICE_TABLE(of, scp_of_match);
#endif

static struct platform_driver scp_platform_driver = {
	.driver = {
		.name = "scp",
		.of_match_table = of_match_ptr(scp_of_match),
		.owner = THIS_MODULE,
	},
	.probe = scp_platform_probe,
	.remove = scp_platform_remove,
};

module_platform_driver(scp_platform_driver);

MODULE_VERSION("0.0.1");
MODULE_LICENSE("GPL v2");
