/*
 * Copyright (c) 2013-2014, NVIDIA CORPORATION. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <linux/delay.h>
#include <linux/clk.h>
#include <linux/host1x.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/reset.h>
#include <linux/iommu.h>
#include <linux/regulator/consumer.h>
#include <soc/tegra/pmc.h>
#include <soc/tegra/vi_ioctl.h>

#include "drm.h"

static DEFINE_MUTEX(la_lock);

#define T12_VI_CFG_CG_CTRL	0xb8
#define T12_CG_2ND_LEVEL_EN	BIT(0)

#define T12_VI_CSI_0_SW_RESET	0x100
#define T12_CSI_CSI_SW_SENSOR_A_RESET 0x858
#define T12_CSI_CSICIL_SW_SENSOR_A_RESET 0x94c
#define T12_VI_CSI_0_CSI_IMAGE_DT 0x120

#define T12_VI_CSI_1_SW_RESET	0x200
#define T12_CSI_CSI_SW_SENSOR_B_RESET 0x88c
#define T12_CSI_CSICIL_SW_SENSOR_B_RESET 0x980
#define T12_VI_CSI_1_CSI_IMAGE_DT 0x220

#define T21_CSI_CILA_PAD_CONFIG0 0x92c
#define T21_CSI1_CILA_PAD_CONFIG0 0x112c
#define T21_CSI2_CILA_PAD_CONFIG0 0x192c

#define VI_MAX_BPP 2

#define VI_NUM_SYNCPTS 5

enum {
	T12_VI_CLK_VI = 0,
	T12_VI_CLK_CSI,
	T12_VI_CLK_CSUS,
	T12_VI_CLK_SCLK,
	T12_VI_CLK_CILAB,
	T12_VI_CLK_CILCD,
	T12_VI_CLK_CILE,
	T12_VI_CLK_VI_SENSOR,
	T12_VI_CLK_VI_SENSOR2,
	T12_VI_CLK_MAX,
};

const char *vi_clock_names[] = {
	"vi",
	"csi",
	"csus",
	"sclk",
	"cilab",
	"cilcd",
	"cile",
	"vi_sensor",
	"vi_sensor2",
};

struct vi_config {
	const u32 class;
	const char *ctrl_node_name;
};

struct vi {
	void __iomem *regs;
	struct tegra_drm_client client;
	struct host1x_channel *channel;
	struct clk *clk[T12_VI_CLK_MAX];
	struct reset_control *rst;

	struct regulator *reg;

	void (*isr_fn_callback)(void *);
	void *isr_fn_callback_arg;

	dev_t devno;
	struct class *class;
	struct device *ctrl;
	struct cdev cdev;

	const struct vi_config *config;
	struct iommu_domain *domain;
};

static inline struct vi *to_vi(struct tegra_drm_client *client)
{
	return container_of(client, struct vi, client);
}

static inline u32 vi_readl(struct vi *vi, u32 r)
{
	return readl(vi->regs + r);
}

static inline void vi_writel(struct vi *vi, u32 v, u32 r)
{
	writel(v, vi->regs + r);
}

static int vi_power_off(struct device *dev)
{
	struct vi *vi = dev_get_drvdata(dev);
	int err, i;

	err = regulator_disable(vi->reg);
	if (err) {
		dev_err(dev, "disable csi regulator failed");
		return err;
	}

	for (i = 0; i < T12_VI_CLK_MAX; i++)
		clk_disable_unprepare(vi->clk[i]);

	tegra_powergate_power_off(TEGRA_POWERGATE_VENC);

	return 0;
}

static int vi_power_on(struct device *dev)
{
	struct vi *vi = dev_get_drvdata(dev);
	int err = 0, i;

	err = tegra_powergate_sequence_power_up(TEGRA_POWERGATE_VENC,
						vi->clk[T12_VI_CLK_VI],
						vi->rst);
	if (err)
		return err;

	for (i = T12_VI_CLK_VI + 1; i < T12_VI_CLK_MAX; i++) {
		err = clk_prepare_enable(vi->clk[i]);
		if (err) {
			tegra_powergate_power_off(TEGRA_POWERGATE_VENC);
			while (i--)
				clk_disable_unprepare(vi->clk[i]);
			return err;
		}
	}

	err = regulator_enable(vi->reg);
	if (err) {
		for (i = T12_VI_CLK_VI; i < T12_VI_CLK_MAX; i++)
			clk_disable_unprepare(vi->clk[i]);
		tegra_powergate_power_off(TEGRA_POWERGATE_VENC);
		dev_err(dev, "enable csi regulator failed.\n");
		return err;
	}

	vi_writel(vi, T12_CG_2ND_LEVEL_EN, T12_VI_CFG_CG_CTRL);

	return 0;
}

static long vi_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct vi *vi = file->private_data;

	switch (cmd) {
	case NVHOST_VI_IOCTL_ENABLE_TPG: {
		uint enable;
		struct clk *clk;
		/* HACK to enable clk source for TPG */
		void __iomem *mem = ioremap(0x600060d0, 4);
		uint plld = readl(mem);

		if (copy_from_user(&enable,
			(const void __user *)arg, sizeof(uint))) {
			dev_err(vi->ctrl,
				"%s: Failed to copy arg from user\n", __func__);
			return -EFAULT;
		}

		clk = clk_get(vi->ctrl, "pll_d");
		if (IS_ERR(clk))
			return -EINVAL;

		if (enable)
			writel(plld | (1 << 23), mem);
		else
			writel(plld & ~(1 << 23), mem);

		clk_put(clk);

		iounmap(mem);
		return 0;
	}
	case NVHOST_VI_IOCTL_SET_EMC_INFO: {
		uint vi_bw;
		int ret;

		if (copy_from_user(&vi_bw,
			(const void __user *)arg, sizeof(uint))) {
			dev_err(vi->ctrl,
				"%s: Failed to copy arg from user\n", __func__);
			return -EFAULT;
		}

		/* TBD
		ret = vi_set_la(vi, vi_bw);
		if (ret) {
			dev_err(vi->ctrl,
			"%s: failed to set la for vi_bw %u MBps\n",
			__func__, vi_bw/1000);
			return -ENOMEM;
		}
		*/
		ret = 0;

		return ret;
	}
	default:
		dev_err(vi->ctrl,
			"%s: Unknown vi ioctl.\n", __func__);
		return -ENOTTY;
	}
	return 0;
}

static int vi_open(struct inode *inode, struct file *file)
{
	struct vi *vi = container_of(inode->i_cdev, struct vi, cdev);

	file->private_data = vi;

	return 0;
}

static int vi_release(struct inode *inode, struct file *file)
{
	return 0;
}

const struct file_operations tegra_vi_ctrl_ops = {
	.owner = THIS_MODULE,
	.open = vi_open,
	.unlocked_ioctl = vi_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = vi_ioctl,
#endif
	.release = vi_release,
};

static void vi_reset(struct device *dev)
{
	struct vi *vi = dev_get_drvdata(dev);

	vi_power_off(dev);
	vi_power_on(dev);

	vi_writel(vi, 0x00, T12_VI_CSI_0_CSI_IMAGE_DT);
	vi_writel(vi, 0x01, T12_CSI_CSICIL_SW_SENSOR_A_RESET);
	vi_writel(vi, 0x01, T12_CSI_CSI_SW_SENSOR_A_RESET);
	vi_writel(vi, 0x1f, T12_VI_CSI_0_SW_RESET);
	vi_writel(vi, 0x00, T12_VI_CSI_1_CSI_IMAGE_DT);
	vi_writel(vi, 0x01, T12_CSI_CSICIL_SW_SENSOR_B_RESET);
	vi_writel(vi, 0x01, T12_CSI_CSI_SW_SENSOR_B_RESET);
	vi_writel(vi, 0x1f, T12_VI_CSI_1_SW_RESET);

	udelay(10);

	vi_writel(vi, 0, T12_CSI_CSI_SW_SENSOR_A_RESET);
	vi_writel(vi, 0, T12_CSI_CSICIL_SW_SENSOR_A_RESET);
	vi_writel(vi, 0, T12_CSI_CSI_SW_SENSOR_B_RESET);
	vi_writel(vi, 0, T12_CSI_CSICIL_SW_SENSOR_B_RESET);
	vi_writel(vi, 0, T12_VI_CSI_0_SW_RESET);
	vi_writel(vi, 0, T12_VI_CSI_1_SW_RESET);
}

static int vi_init(struct host1x_client *client)
{
	struct tegra_drm_client *drm = host1x_to_drm_client(client);
	struct drm_device *dev = dev_get_drvdata(client->parent);
	struct tegra_drm *tegra = dev->dev_private;
	unsigned long flags = HOST1X_SYNCPT_HAS_BASE;
	struct vi *vi = to_vi(drm);
	unsigned int i;
	int err;

	vi->channel = host1x_channel_request(client->dev);
	if (!vi->channel) {
		err = -ENOMEM;
		goto err_alloc_channel;
	}

	for (i = 0; i < VI_NUM_SYNCPTS; i++) {
		client->syncpts[i] = host1x_syncpt_request(client->dev, flags);
		if (!client->syncpts[i]) {
			host1x_channel_free(vi->channel);
			err = -ENOMEM;
			goto err_alloc_syncpt;
		}
	}

	err = tegra_drm_register_client(dev->dev_private, drm);
	if (err)
		goto err_alloc_syncpt;

	cdev_init(&vi->cdev, &tegra_vi_ctrl_ops);
	vi->cdev.owner = THIS_MODULE;

	vi->class = class_create(THIS_MODULE, vi->config->ctrl_node_name);
	if (IS_ERR(vi->class)) {
		err = PTR_ERR(vi->class);
		goto err_create_class;
	}

	err = alloc_chrdev_region(&vi->devno, 0, 1,
				  vi->config->ctrl_node_name);
	if (err < 0)
		goto err_alloc_chrdev_region;

	err = cdev_add(&vi->cdev, vi->devno, 1);
	if (err < 0)
		goto err_add_cdev;

	vi->ctrl = device_create(vi->class, NULL, vi->devno, NULL,
				 vi->config->ctrl_node_name);
	if (IS_ERR(vi->ctrl)) {
		err = PTR_ERR(vi->ctrl);
		goto err_create_device;
	}

	if (tegra->domain) {
		err = iommu_attach_device(tegra->domain, vi->client.base.dev);
		if (err < 0) {
			dev_err(vi->client.base.dev, "failed to attach to domain: %d\n",
				err);
			goto err_iommu_attach;
		}

		vi->domain = tegra->domain;
	}

	return 0;

err_iommu_attach:
	device_destroy(vi->class, vi->devno);
err_create_device:
	cdev_del(&vi->cdev);
err_add_cdev:
	unregister_chrdev_region(vi->devno, 1);
err_alloc_chrdev_region:
	class_destroy(vi->class);
err_create_class:
	tegra_drm_unregister_client(dev->dev_private, drm);
err_alloc_syncpt:
	for (i = 0; i < VI_NUM_SYNCPTS; i++)
		if (client->syncpts[i])
			host1x_syncpt_free(client->syncpts[i]);
err_alloc_channel:
	return err;
}

static int vi_exit(struct host1x_client *client)
{
	struct tegra_drm_client *drm = host1x_to_drm_client(client);
	struct drm_device *dev = dev_get_drvdata(client->parent);
	struct vi *vi = to_vi(drm);
	unsigned int i;
	int err;

	if (vi->domain) {
		iommu_detach_device(vi->domain, vi->client.base.dev);
		vi->domain = NULL;
	}

	device_destroy(vi->class, vi->devno);
	cdev_del(&vi->cdev);
	unregister_chrdev_region(vi->devno, 1);
	class_destroy(vi->class);

	err = tegra_drm_unregister_client(dev->dev_private, drm);
	if (err < 0)
		return err;

	for (i = 0; i < VI_NUM_SYNCPTS; i++)
		if (client->syncpts[i])
			host1x_syncpt_free(client->syncpts[i]);

	host1x_channel_free(vi->channel);

	return 0;
}

static const struct host1x_client_ops vi_client_ops = {
	.init = vi_init,
	.exit = vi_exit,
};

static int vi_open_channel(struct tegra_drm_client *client,
			   struct tegra_drm_context *context)
{
	struct vi *vi = to_vi(client);

	context->channel = host1x_channel_get(vi->channel);
	if (!context->channel)
		return -ENOMEM;

	return 0;
}

static void vi_close_channel(struct tegra_drm_context *context)
{
	host1x_channel_put(context->channel);
}

static int validate_reg(struct device *dev, u32 offset, int count)
{
	int err = 0;
	struct resource *r;

	r = platform_get_resource(to_platform_device(dev), IORESOURCE_MEM, 0);
	if (!r) {
		dev_err(dev, "failed to get memory resource\n");
		return -ENODEV;
	}

	if ((offset + 4 * count > resource_size(r)) ||
	    (offset + 4 * count < offset))
		err = -EPERM;

	return err;
}

static int vi_read_module_regs(struct device *dev, u32 offset, int count,
			       u32 *values)
{
	struct vi *vi = dev_get_drvdata(dev);
	int err;

	/* verify offset */
	err = validate_reg(dev, offset, count);
	if (err)
		return err;

	while (count--) {
		*(values++) = vi_readl(vi, offset);
		offset += 4;
	}
	rmb();

	return 0;
}

static int vi_write_module_regs(struct device *dev, u32 offset, int count,
				const u32 *values)
{
	struct vi *vi = dev_get_drvdata(dev);
	int err;

	/* verify offset */
	err = validate_reg(dev, offset, count);
	if (err)
		return err;

	while (count--) {
		vi_writel(vi, *(values++), offset);
		offset += 4;
	}
	wmb();

	return 0;
}

static int vi_is_addr_reg(struct device *dev, u32 class, u32 offset)
{
	return 0;
}

static const struct tegra_drm_client_ops vi_ops = {
	.open_channel = vi_open_channel,
	.close_channel = vi_close_channel,
	.is_addr_reg = vi_is_addr_reg,
	.submit = tegra_drm_submit,
	.reset = vi_reset,
	.read_regs = vi_read_module_regs,
	.write_regs = vi_write_module_regs,
};

static const struct vi_config vi_t210_config = {
	.class = HOST1X_CLASS_VI,
	.ctrl_node_name = "nvhost-ctrl-vi",
};

static const struct of_device_id vi_match[] = {
	{ .compatible = "nvidia,tegra210-vi", .data = &vi_t210_config },
	{ },
};

static int vi_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	const struct of_device_id *match;
	struct host1x_syncpt **syncpts;
	struct resource *regs;
	struct vi *vi;
	const struct vi_config *vi_config = NULL;
	unsigned int i;
	int err;

	match = of_match_node(vi_match, pdev->dev.of_node);
	vi_config = match->data;

	vi = devm_kzalloc(dev, sizeof(*vi), GFP_KERNEL);
	if (!vi)
		return -ENOMEM;

	syncpts = devm_kzalloc(dev, VI_NUM_SYNCPTS * sizeof(*syncpts),
			       GFP_KERNEL);
	if (!syncpts)
		return -ENOMEM;

	regs = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	vi->regs = devm_ioremap_resource(&pdev->dev, regs);
	if (IS_ERR(vi->regs))
		return PTR_ERR(vi->regs);

	vi->rst = devm_reset_control_get(&pdev->dev, "vi");
	if (IS_ERR(vi->rst)) {
		dev_err(&pdev->dev, "cannot get reset\n");
		return PTR_ERR(vi->rst);
	}

	for (i = 0; i < T12_VI_CLK_MAX; i++) {
		vi->clk[i] = devm_clk_get(dev, vi_clock_names[i]);
		if (IS_ERR(vi->clk[i]))
			return PTR_ERR(vi->clk);
	}

	vi->reg = devm_regulator_get(dev, "avdd-dsi-csi");
	if (IS_ERR(vi->reg)) {
		err = PTR_ERR(vi->reg);
		if (err == -ENODEV)
			dev_info(dev, "no regulator device");
		else
			dev_err(dev, "couldn't get regulator");
		return err;
	}

	INIT_LIST_HEAD(&vi->client.base.list);
	vi->client.base.ops = &vi_client_ops;
	vi->client.base.dev = dev;
	vi->client.base.class = vi_config->class;
	vi->client.base.syncpts = syncpts;
	vi->client.base.num_syncpts = VI_NUM_SYNCPTS;
	vi->config = vi_config;

	INIT_LIST_HEAD(&vi->client.list);
	vi->client.ops = &vi_ops;

	platform_set_drvdata(pdev, vi);

	err = vi_power_on(&pdev->dev);
	if (err) {
		dev_err(dev, "cannot power on device\n");
		return err;
	}

	err = host1x_client_register(&vi->client.base);
	if (err < 0) {
		dev_err(dev, "failed to register host1x client: %d\n", err);
		vi_power_off(&pdev->dev);
		platform_set_drvdata(pdev, NULL);
		return err;
	}

	dev_info(&pdev->dev, "initialized");

	return 0;
}

static int vi_remove(struct platform_device *pdev)
{
	struct vi *vi = platform_get_drvdata(pdev);
	int err;

	err = host1x_client_unregister(&vi->client.base);
	if (err < 0) {
		dev_err(&pdev->dev, "failed to unregister host1x client: %d\n",
			err);
		return err;
	}

	vi_power_off(&pdev->dev);

	return 0;
}

struct platform_driver tegra_vi_driver = {
	.driver = {
		.name = "tegra-vi",
		.of_match_table = vi_match,
	},
	.probe = vi_probe,
	.remove = vi_remove,
};
