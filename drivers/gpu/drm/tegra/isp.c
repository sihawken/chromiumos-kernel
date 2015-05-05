/*
 * Copyright (c) 2012-2013, NVIDIA Corporation.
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

#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/of_platform.h>
#include <linux/clk.h>
#include <linux/host1x.h>
#include <linux/module.h>
#include <linux/irq.h>
#include <linux/firmware.h>
#include <linux/platform_device.h>
#include <linux/reset.h>
#include <linux/iommu.h>
#include <soc/tegra/pmc.h>
#include <soc/tegra/isp_ioctl.h>

#include "drm.h"
#include "gem.h"

#define T12_ISP_CG_CTRL			0x74
#define T12_CG_2ND_LEVEL_EN		BIT(0)

#define T12_ISP_INTERRUPT_MASK		0xfc
#define T12_ISP_WARNINGS		0xf8
#define T12_ISP_WARNINGS_WATCHDOG	BIT(5)

#define T12_ISP_WATCHDOG_CTRL		0x14c
#define T12_ISP_WATCHDOG_CTRL_EN	BIT(0)

#define ISP_NUM_SYNCPTS 4

static void (*mfi_callback)(void *);
static void *mfi_callback_arg;
static DEFINE_MUTEX(isp_isr_lock);

struct isp_config {
	const u32 class;
	const char *ctrl_node_name;
};

struct isp {
	void __iomem *regs;
	struct tegra_drm_client client;
	struct host1x_channel *channel;
	unsigned int irq;
	struct clk *clk;
	struct reset_control *rst;

	void (*isr_fn_callback)(void *);
	void *isr_fn_callback_arg;

	dev_t devno;
	struct class *class;
	struct device *ctrl;
	struct cdev cdev;

	const struct isp_config *config;
	struct iommu_domain *domain;
};

static inline struct isp *to_isp(struct tegra_drm_client *client)
{
	return container_of(client, struct isp, client);
}

static inline u32 isp_readl(struct isp *isp, u32 r)
{
	return readl(isp->regs + r);
}

static inline void isp_writel(struct isp *isp, u32 v, u32 r)
{
	writel(v, isp->regs + r);
}

static int isp_power_off(struct device *dev)
{
	struct isp *isp = dev_get_drvdata(dev);

	disable_irq(isp->irq);

	clk_disable_unprepare(isp->clk);

	return tegra_powergate_power_off(TEGRA_POWERGATE_VENC);
}

static int isp_power_on(struct device *dev)
{
	struct isp *isp = dev_get_drvdata(dev);
	int err;

	err = tegra_powergate_sequence_power_up(TEGRA_POWERGATE_VENC,
						isp->clk, isp->rst);

	if (err)
		return err;

	clk_prepare_enable(isp->clk);

	enable_irq(isp->irq);

	return 0;
}

static irqreturn_t isp_isr(int irq, void *dev_id)
{
	struct isp *isp = dev_id;
	u32 reg;

	reg = isp_readl(isp, T12_ISP_WARNINGS);

	/* Only watchdog IRQ is supported */
	if (!(reg & T12_ISP_WARNINGS_WATCHDOG)) {
		pr_err("Unknown int - ISR status %x. Disabling interrupts\n",
		       reg);
		isp_writel(isp, 0, T12_ISP_INTERRUPT_MASK);

		return IRQ_HANDLED;
	}

	/* Disable watchdog interrupt */
	isp_writel(isp, 0, T12_ISP_WATCHDOG_CTRL);

	return IRQ_WAKE_THREAD;
}

static irqreturn_t isp_isr_fn(int irq, void *dev_id)
{
	mutex_lock(&isp_isr_lock);
	if (mfi_callback)
		mfi_callback(mfi_callback_arg);
	mutex_unlock(&isp_isr_lock);

	return IRQ_HANDLED;
}

int tegra_isp_register_mfi_cb(void (*cb)(void *), void *cb_arg)
{
	if (mfi_callback || mfi_callback_arg) {
		pr_err("cb already registered\n");
		return -1;
	}

	mutex_lock(&isp_isr_lock);
	mfi_callback = cb;
	mfi_callback_arg = cb_arg;
	mutex_unlock(&isp_isr_lock);

	return 0;
}
EXPORT_SYMBOL(tegra_isp_register_mfi_cb);

int tegra_isp_unregister_mfi_cb(void)
{
	mutex_lock(&isp_isr_lock);
	mfi_callback = NULL;
	mfi_callback_arg = NULL;
	mutex_unlock(&isp_isr_lock);

	return 0;
}
EXPORT_SYMBOL(tegra_isp_unregister_mfi_cb);

static long isp_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	int err = 0;

	if (_IOC_TYPE(cmd) != NVHOST_ISP_IOCTL_MAGIC)
		return -EFAULT;

	switch (cmd) {
	case NVHOST_ISP_IOCTL_SET_EMC:
		err = 0;
		break;
	default:
		err = -EINVAL;
		break;
	}

	return err;
}

static int isp_open(struct inode *inode, struct file *file)
{
	struct isp *isp = container_of(inode->i_cdev, struct isp, cdev);

	file->private_data = isp;

	return 0;
}

static int isp_release(struct inode *inode, struct file *file)
{
	return 0;
}

static const struct file_operations tegra_isp_ctrl_ops = {
	.owner = THIS_MODULE,
	.open = isp_open,
	.unlocked_ioctl = isp_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = isp_ioctl,
#endif
	.release = isp_release,
};

static void isp_reset(struct device *dev)
{
	isp_power_off(dev);
	isp_power_on(dev);
}

static int isp_init(struct host1x_client *client)
{
	struct tegra_drm_client *drm = host1x_to_drm_client(client);
	struct drm_device *dev = dev_get_drvdata(client->parent);
	struct tegra_drm *tegra = dev->dev_private;
	unsigned long flags = HOST1X_SYNCPT_HAS_BASE;
	struct isp *isp = to_isp(drm);
	unsigned int i;
	int err;

	isp->channel = host1x_channel_request(client->dev);
	if (!isp->channel) {
		err = -ENOMEM;
		goto err_alloc_channel;
	}

	for (i = 0; i < ISP_NUM_SYNCPTS; i++) {
		client->syncpts[i] = host1x_syncpt_request(client->dev, flags);
		if (!client->syncpts[i]) {
			host1x_channel_free(isp->channel);
			err = -ENOMEM;
			goto err_alloc_syncpt;
		}
	}

	err = tegra_drm_register_client(dev->dev_private, drm);
	if (err)
		goto err_alloc_syncpt;

	cdev_init(&isp->cdev, &tegra_isp_ctrl_ops);
	isp->cdev.owner = THIS_MODULE;

	isp->class = class_create(THIS_MODULE, isp->config->ctrl_node_name);
	if (IS_ERR(isp->class)) {
		err = PTR_ERR(isp->class);
		goto err_create_class;
	}

	err = alloc_chrdev_region(&isp->devno, 0, 1,
				  isp->config->ctrl_node_name);
	if (err < 0)
		goto err_alloc_chrdev_region;

	err = cdev_add(&isp->cdev, isp->devno, 1);
	if (err < 0)
		goto err_add_cdev;

	isp->ctrl = device_create(isp->class, NULL, isp->devno, NULL,
				  isp->config->ctrl_node_name);
	if (IS_ERR(isp->ctrl)) {
		err = PTR_ERR(isp->ctrl);
		goto err_create_device;
	}

	if (tegra->domain) {
		err = iommu_attach_device(tegra->domain, isp->client.base.dev);
		if (err < 0) {
			dev_err(isp->client.base.dev, "failed to attach to domain: %d\n",
				err);
			goto err_iommu_attach;
		}

		isp->domain = tegra->domain;
	}

	return 0;

err_iommu_attach:
	device_destroy(isp->class, isp->devno);
err_create_device:
	cdev_del(&isp->cdev);
err_add_cdev:
	unregister_chrdev_region(isp->devno, 1);
err_alloc_chrdev_region:
	class_destroy(isp->class);
err_create_class:
	tegra_drm_unregister_client(dev->dev_private, drm);
err_alloc_syncpt:
	for (i = 0; i < ISP_NUM_SYNCPTS; i++)
		if (client->syncpts[i])
			host1x_syncpt_free(client->syncpts[i]);
err_alloc_channel:
	return err;
}

static int isp_exit(struct host1x_client *client)
{
	struct tegra_drm_client *drm = host1x_to_drm_client(client);
	struct drm_device *dev = dev_get_drvdata(client->parent);
	struct isp *isp = to_isp(drm);
	unsigned int i;
	int err;

	if (isp->domain) {
		iommu_detach_device(isp->domain, isp->client.base.dev);
		isp->domain = NULL;
	}

	device_destroy(isp->class, isp->devno);
	cdev_del(&isp->cdev);
	unregister_chrdev_region(isp->devno, 1);
	class_destroy(isp->class);

	err = tegra_drm_unregister_client(dev->dev_private, drm);
	if (err < 0)
		return err;

	for (i = 0; i < ISP_NUM_SYNCPTS; i++)
		if (client->syncpts[i])
			host1x_syncpt_free(client->syncpts[i]);

	host1x_channel_free(isp->channel);

	return 0;
}

static const struct host1x_client_ops isp_client_ops = {
	.init = isp_init,
	.exit = isp_exit,
};

static int isp_open_channel(struct tegra_drm_client *client,
			     struct tegra_drm_context *context)
{
	struct isp *isp = to_isp(client);

	context->channel = host1x_channel_get(isp->channel);
	if (!context->channel)
		return -ENOMEM;

	return 0;
}

static void isp_close_channel(struct tegra_drm_context *context)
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

static int isp_read_module_regs(struct device *dev, u32 offset, int count,
				u32 *values)
{
	struct isp *isp = dev_get_drvdata(dev);
	int err;

	/* verify offset */
	err = validate_reg(dev, offset, count);
	if (err)
		return err;

	while (count--) {
		*(values++) = isp_readl(isp, offset);
		offset += 4;
	}
	rmb();

	return 0;
}

static int isp_write_module_regs(struct device *dev, u32 offset, int count,
				 const u32 *values)
{
	struct isp *isp = dev_get_drvdata(dev);
	int err;

	/* verify offset */
	err = validate_reg(dev, offset, count);
	if (err)
		return err;

	while (count--) {
		isp_writel(isp, *(values++), offset);
		offset += 4;
	}
	wmb();

	return 0;
}

static int isp_is_addr_reg(struct device *dev, u32 class, u32 offset)
{
	return 0;
}

static const struct tegra_drm_client_ops isp_ops = {
	.open_channel = isp_open_channel,
	.close_channel = isp_close_channel,
	.is_addr_reg = isp_is_addr_reg,
	.submit = tegra_drm_submit,
	.reset = isp_reset,
	.read_regs = isp_read_module_regs,
	.write_regs = isp_write_module_regs,
};

static const struct isp_config ispa_t210_config = {
	.class = HOST1X_CLASS_ISPA,
	.ctrl_node_name = "nvhost-ctrl-isp",
};

static const struct isp_config ispb_t210_config = {
	.class = HOST1X_CLASS_ISPB,
	.ctrl_node_name = "nvhost-ctrl-isp.1",
};

static const struct of_device_id isp_match[] = {
	{ .compatible = "nvidia,tegra210-isp" },
	{ },
};

static int isp_probe(struct platform_device *pdev)
{
	const struct isp_config *isp_config = NULL;
	struct device *dev = &pdev->dev;
	struct host1x_syncpt **syncpts;
	struct resource *regs;
	struct isp *isp;
	int alias_id;
	int err;

	alias_id = of_alias_get_id(pdev->dev.of_node, "isp");
	if (alias_id == 0)
		isp_config = &ispa_t210_config;
	else if (alias_id == 1)
		isp_config = &ispb_t210_config;
	else {
		dev_err(&pdev->dev, "bad isp alias id %d\n", alias_id);
		return -EINVAL;
	}

	isp = devm_kzalloc(dev, sizeof(*isp), GFP_KERNEL);
	if (!isp)
		return -ENOMEM;

	syncpts = devm_kzalloc(dev, ISP_NUM_SYNCPTS * sizeof(*syncpts),
			       GFP_KERNEL);
	if (!syncpts)
		return -ENOMEM;

	regs = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	isp->regs = devm_ioremap_resource(&pdev->dev, regs);
	if (IS_ERR(isp->regs))
		return PTR_ERR(isp->regs);

	isp->clk = devm_clk_get(dev, NULL);
	if (IS_ERR(isp->clk))
		return PTR_ERR(isp->clk);

	isp->rst = devm_reset_control_get(&pdev->dev, "isp");
	if (IS_ERR(isp->rst)) {
		dev_err(&pdev->dev, "cannot get reset\n");
		return PTR_ERR(isp->rst);
	}

	isp->irq = platform_get_irq(pdev, 0);
	if (isp->irq <= 0) {
		dev_err(&pdev->dev, "no irq available\n");
		return -ENOENT;
	}

	err = devm_request_threaded_irq(dev, isp->irq, isp_isr, isp_isr_fn,
					0, dev_name(dev), isp);
	if (err) {
		dev_err(&pdev->dev, "request irq failed\n");
		return err;
	}

	/* isp_power_on() will turn the irq back on */
	disable_irq(isp->irq);

	INIT_LIST_HEAD(&isp->client.base.list);
	isp->client.base.ops = &isp_client_ops;
	isp->client.base.dev = dev;
	isp->client.base.class = isp_config->class;
	isp->client.base.syncpts = syncpts;
	isp->client.base.num_syncpts = ISP_NUM_SYNCPTS;
	isp->config = isp_config;

	INIT_LIST_HEAD(&isp->client.list);
	isp->client.ops = &isp_ops;

	platform_set_drvdata(pdev, isp);

	err = isp_power_on(&pdev->dev);
	if (err) {
		dev_err(dev, "cannot power on device\n");
		return err;
	}

	err = host1x_client_register(&isp->client.base);
	if (err < 0) {
		dev_err(dev, "failed to register host1x client: %d\n", err);
		isp_power_off(&pdev->dev);
		platform_set_drvdata(pdev, NULL);
		return err;
	}

	dev_info(&pdev->dev, "initialized");

	return 0;
}

static int isp_remove(struct platform_device *pdev)
{
	struct isp *isp = platform_get_drvdata(pdev);
	int err;

	err = host1x_client_unregister(&isp->client.base);
	if (err < 0) {
		dev_err(&pdev->dev, "failed to unregister host1x client: %d\n",
			err);
		return err;
	}

	isp_power_off(&pdev->dev);

	return 0;
}

struct platform_driver tegra_isp_driver = {
	.driver = {
		.name = "tegra-isp",
		.of_match_table = isp_match,
	},
	.probe = isp_probe,
	.remove = isp_remove,
};
