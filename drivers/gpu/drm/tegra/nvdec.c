/*
 * Copyright (c) 2015, NVIDIA CORPORATION.  All rights reserved.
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
#include <linux/firmware.h>
#include <linux/platform_device.h>
#include <linux/reset.h>
#include <soc/tegra/pmc.h>
#include <linux/iommu.h>
#include <linux/ioctl.h>
#include <linux/types.h>
#include <linux/delay.h>

#include "drm.h"
#include "nvdec.h"
#include "hw_nvdec.h"

#define NVDEC_IDLE_TIMEOUT_DEFAULT	10000	/* 10 milliseconds */
#define NVDEC_IDLE_CHECK_PERIOD		10	/* 10 usec */

#define NVHOST_NVDEC_IOCTL_MAGIC 'N'
#define NVHOST_NVDEC_IOCTL_POWERON _IOW(NVHOST_NVDEC_IOCTL_MAGIC, 1, uint)
#define NVHOST_NVDEC_IOCTL_POWEROFF _IOW(NVHOST_NVDEC_IOCTL_MAGIC, 2, uint)

struct nvdec_config {
	char *ucode_name;
	char *clock;
	u32 class_id;
	int powergate_id;
	const char *ctrl_node_name;
};

struct nvdec {
	struct {
		u32 bin_data_offset;
		u32 data_offset;
		u32 data_size;
		u32 code_offset;
		u32 size;
	} os;

	dma_addr_t ucode_paddr;
	u32 *ucode_vaddr;
	bool ucode_valid;
	size_t ucode_size;

	bool booted;

	void __iomem *regs;
	struct tegra_drm_client client;
	struct host1x_channel *channel;
	struct device *dev;
	struct device *ctrl;
	struct clk *clk;
	struct reset_control *rst;

	struct iommu_domain *domain;

	struct cdev cdev;
	dev_t devno;
	struct class *class;

	/* Platform configuration */
	struct nvdec_config *config;
};

static inline struct nvdec *to_nvdec(struct tegra_drm_client *client)
{
	return container_of(client, struct nvdec, client);
}

static int nvdec_power_off(struct device *dev)
{
	struct nvdec *nvdec = dev_get_drvdata(dev);

	nvdec->booted = false;

	clk_disable_unprepare(nvdec->clk);
	tegra_powergate_power_off(nvdec->config->powergate_id);

	return 0;
}

static int nvdec_power_on(struct device *dev)
{
	struct nvdec *nvdec = dev_get_drvdata(dev);

	return tegra_powergate_sequence_power_up(nvdec->config->powergate_id,
						 nvdec->clk, nvdec->rst);
}

void nvdec_writel(struct nvdec *nvdec, u32 v, u32 r)
{
	writel(v, nvdec->regs + r);
}

u32 nvdec_readl(struct nvdec *nvdec, u32 r)
{
	return readl(nvdec->regs + r);
}

static int nvdec_wait_idle(struct nvdec *nvdec)
{
	u32 timeout = NVDEC_IDLE_TIMEOUT_DEFAULT;

	do {
		u32 check = min_t(u32, NVDEC_IDLE_CHECK_PERIOD, timeout);
		u32 w = nvdec_readl(nvdec, nvdec_idlestate_r());

		if (!w)
			return 0;

		udelay(NVDEC_IDLE_CHECK_PERIOD);
		timeout -= check;
	} while (timeout);

	dev_err(nvdec->dev, "nvdec idle timeout");

	return -ETIMEDOUT;
}

static int nvdec_dma_wait_idle(struct nvdec *nvdec)
{
	u32 timeout = NVDEC_IDLE_TIMEOUT_DEFAULT;

	do {
		u32 check = min_t(u32, NVDEC_IDLE_CHECK_PERIOD, timeout);
		u32 dmatrfcmd = nvdec_readl(nvdec, nvdec_dmatrfcmd_r());
		u32 idle_v = nvdec_dmatrfcmd_idle_v(dmatrfcmd);

		if (nvdec_dmatrfcmd_idle_true_v() == idle_v)
			return 0;

		udelay(NVDEC_IDLE_CHECK_PERIOD);
		timeout -= check;
	} while (timeout);

	dev_err(nvdec->dev, "dma idle timeout");

	return -ETIMEDOUT;
}

static int nvdec_dma_pa_to_internal_256b(struct nvdec *nvdec,
		phys_addr_t pa, u32 internal_offset, bool imem)
{
	u32 cmd = nvdec_dmatrfcmd_size_256b_f();
	u32 pa_offset =  nvdec_dmatrffboffs_offs_f(pa);
	u32 i_offset = nvdec_dmatrfmoffs_offs_f(internal_offset);

	if (imem)
		cmd |= nvdec_dmatrfcmd_imem_true_f();

	nvdec_writel(nvdec, i_offset, nvdec_dmatrfmoffs_r());
	nvdec_writel(nvdec, pa_offset, nvdec_dmatrffboffs_r());
	nvdec_writel(nvdec, cmd, nvdec_dmatrfcmd_r());

	return nvdec_dma_wait_idle(nvdec);

}

static int nvdec_setup_ucode_image(struct nvdec *nvdec,
				   const struct firmware *ucode_fw)
{
	/* image data is little endian. */
	u32 *ucode_vaddr = nvdec->ucode_vaddr;
	struct nvdec_ucode_v1 ucode;
	int w;

	/* copy the whole thing taking into account endianness */
	for (w = 0; w < ucode_fw->size / sizeof(u32); w++)
		ucode_vaddr[w] = le32_to_cpu(((u32 *)ucode_fw->data)[w]);

	ucode.bin_header = (struct nvdec_ucode_bin_header_v1 *)ucode_vaddr;
	/* endian problems would show up right here */
	if (ucode.bin_header->bin_magic != 0x10de) {
		dev_err(nvdec->dev, "failed to get firmware magic");
		return -EINVAL;
	}
	if (ucode.bin_header->bin_ver != 1) {
		dev_err(nvdec->dev, "unsupported firmware version");
		return -ENOENT;
	}
	/* shouldn't be bigger than what firmware thinks */
	if (ucode.bin_header->bin_size > ucode_fw->size) {
		dev_err(nvdec->dev, "ucode image size inconsistency");
		return -EINVAL;
	}

	ucode.os_header = (struct nvdec_ucode_os_header_v1 *)
		(((void *)ucode_vaddr) +
		 ucode.bin_header->os_bin_header_offset);

	nvdec->os.size = ucode.bin_header->os_bin_size;
	nvdec->os.bin_data_offset = ucode.bin_header->os_bin_data_offset;
	nvdec->os.code_offset = ucode.os_header->os_code_offset;
	nvdec->os.data_offset = ucode.os_header->os_data_offset;
	nvdec->os.data_size   = ucode.os_header->os_data_size;

	return 0;
}

static int nvdec_read_ucode(struct nvdec *nvdec)
{
	const struct firmware *ucode_fw;
	DEFINE_DMA_ATTRS(attrs);
	int err;
	struct tegra_drm_client *drm = &nvdec->client;
	struct drm_device *dev = dev_get_drvdata(drm->base.parent);
	struct tegra_bo *bo;

	nvdec->ucode_paddr = 0;
	nvdec->ucode_vaddr = NULL;

	err = request_firmware(&ucode_fw, nvdec->config->ucode_name,
				nvdec->dev);
	if (err) {
		dev_err(nvdec->dev, "failed to get nvdec firmware\n");
		return err;
	}

	nvdec->ucode_size = ucode_fw->size;

	bo = tegra_bo_create(dev, ucode_fw->size, 0);
	bo->vaddr = vmap(bo->pages, bo->num_pages, VM_MAP,
			 pgprot_writecombine(PAGE_KERNEL));
	nvdec->ucode_paddr = bo->paddr;
	nvdec->ucode_vaddr = bo->vaddr;

	if (!nvdec->ucode_vaddr) {
		dev_err(nvdec->dev, "dma memory allocation failed");
		err = -ENOMEM;
		goto clean_up;
	}

	err = nvdec_setup_ucode_image(nvdec, ucode_fw);
	if (err) {
		dev_err(nvdec->dev, "failed to parse firmware image\n");
		goto clean_up;
	}

	nvdec->ucode_valid = true;

	release_firmware(ucode_fw);

	return 0;

clean_up:
	if (nvdec->ucode_vaddr) {
		dma_free_attrs(nvdec->dev, nvdec->ucode_size,
				nvdec->ucode_vaddr, nvdec->ucode_paddr, &attrs);
		nvdec->ucode_vaddr = NULL;
		nvdec->ucode_paddr = 0;
	}
	release_firmware(ucode_fw);
	return err;
}

static int nvdec_wait_mem_scrubbing(struct nvdec *nvdec)
{
	int retries = NVDEC_IDLE_TIMEOUT_DEFAULT / NVDEC_IDLE_CHECK_PERIOD;

	do {
		u32 w = nvdec_readl(nvdec, nvdec_dmactl_r()) &
			(nvdec_dmactl_dmem_scrubbing_m() |
			 nvdec_dmactl_imem_scrubbing_m());

		if (!w)
			return 0;

		udelay(NVDEC_IDLE_CHECK_PERIOD);
	} while (--retries);

	dev_err(nvdec->dev, "Falcon mem scrubbing timeout");

	return -ETIMEDOUT;
}

static int nvdec_boot(struct device *dev)
{
	struct nvdec *nvdec = dev_get_drvdata(dev);
	u32 offset;
	int err = 0;

	if (nvdec->booted)
		return 0;


	if (!nvdec->ucode_valid) {
		err = nvdec_read_ucode(nvdec);
		if (err)
			return err;
	}

	err = nvdec_wait_mem_scrubbing(nvdec);
	if (err)
		return err;

	nvdec_writel(nvdec, 0, nvdec_dmactl_r());
	nvdec_writel(nvdec,
		     (nvdec->ucode_paddr + nvdec->os.bin_data_offset) >> 8,
		     nvdec_dmatrfbase_r());

	dev_dbg(dev, "nvdec_boot: load dmem\n");
	for (offset = 0; offset < nvdec->os.data_size; offset += 256)
		nvdec_dma_pa_to_internal_256b(nvdec,
					   nvdec->os.data_offset + offset,
					   offset, false);

	dev_dbg(dev, "nvdec_boot: load imem\n");
	nvdec_dma_pa_to_internal_256b(nvdec, nvdec->os.code_offset, 0, true);

	/* setup nvdec interrupts and enable interface */
	nvdec_writel(nvdec, nvdec_irqmset_ext_f(0xff) |
			    nvdec_irqmset_swgen1_set_f() |
			    nvdec_irqmset_swgen0_set_f() |
			    nvdec_irqmset_exterr_set_f() |
			    nvdec_irqmset_halt_set_f()   |
			    nvdec_irqmset_wdtmr_set_f(),
			nvdec_irqmset_r());
	nvdec_writel(nvdec, nvdec_irqdest_host_ext_f(0xff) |
			    nvdec_irqdest_host_swgen1_host_f() |
			    nvdec_irqdest_host_swgen0_host_f() |
			    nvdec_irqdest_host_exterr_host_f() |
			    nvdec_irqdest_host_halt_host_f(),
			nvdec_irqdest_r());
	nvdec_writel(nvdec, nvdec_itfen_mthden_enable_f() |
			    nvdec_itfen_ctxen_enable_f(),
			nvdec_itfen_r());

	/* boot nvdec */
	dev_dbg(dev, "nvdec_boot: start falcon\n");
	nvdec_writel(nvdec, nvdec_bootvec_vec_f(0), nvdec_bootvec_r());
	nvdec_writel(nvdec, nvdec_cpuctl_startcpu_true_f(), nvdec_cpuctl_r());

	err = nvdec_wait_idle(nvdec);
	if (err != 0) {
		dev_err(dev, "boot failed due to timeout");
		return err;
	}

	nvdec->booted = true;

	dev_info(dev, "nvdec_boot: success\n");

	return 0;
}

#if 1
static int nvdec_open(struct inode *inode, struct file *file)
{
	struct nvdec *nvdec = container_of(inode->i_cdev, struct nvdec, cdev);

	file->private_data = nvdec;

	return 0;
}

static long nvdec_ioctl(struct file *file,
	unsigned int cmd, unsigned long arg)
{
        struct nvdec *nvdec = file->private_data;

	if (_IOC_TYPE(cmd) != NVHOST_NVDEC_IOCTL_MAGIC)
		return -EFAULT;

	switch (cmd) {
            case NVHOST_NVDEC_IOCTL_POWERON:
                nvdec_power_on(nvdec->dev);
                break;
            case NVHOST_NVDEC_IOCTL_POWEROFF:
                    nvdec_power_off(nvdec->dev);
                break;
            default:
                dev_err(nvdec->dev,
                        "%s: Unknown nvdec ioctl.\n", __func__);
                return -EINVAL;
        }
	return 0;
}

static int nvdec_release(struct inode *inode, struct file *file)
{
	return 0;
}

const struct file_operations tegra_nvdec_ctrl_ops = {
	.owner = THIS_MODULE,
	.open = nvdec_open,
	.unlocked_ioctl = nvdec_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = nvdec_ioctl,
#endif
	.release = nvdec_release,
};
#endif

static void nvdec_reset(struct device *dev)
{
	nvdec_power_off(dev);
	nvdec_power_on(dev);
	nvdec_boot(dev);
}

static int nvdec_init(struct host1x_client *client)
{
	struct tegra_drm_client *drm = host1x_to_drm_client(client);
	struct drm_device *dev = dev_get_drvdata(client->parent);
	struct tegra_drm *tegra = dev->dev_private;
	struct nvdec *nvdec = to_nvdec(drm);
	int err;

	if (tegra->domain) {
		err = iommu_attach_device(tegra->domain, client->dev);
		if (err < 0) {
			dev_err(client->dev, "failed to attach to domain: %d\n",
				err);
			return err;
		}

		nvdec->domain = tegra->domain;
	}

	nvdec->channel = host1x_channel_request(client->dev);
	if (!nvdec->channel)
		return -ENOMEM;

	client->syncpts[0] = host1x_syncpt_request(client->dev, 0);
	if (!client->syncpts[0]) {
		host1x_channel_free(nvdec->channel);
		return -ENOMEM;
	}

	tegra_drm_register_client(dev->dev_private, drm);

	cdev_init(&nvdec->cdev, &tegra_nvdec_ctrl_ops);
	nvdec->cdev.owner = THIS_MODULE;

	nvdec->class = class_create(THIS_MODULE, nvdec->config->ctrl_node_name);
	if (IS_ERR(nvdec->class)) {
		err = PTR_ERR(nvdec->class);
                return err;
	}

        err = alloc_chrdev_region(&nvdec->devno, 0, 1,
				nvdec->config->ctrl_node_name);
	if (err < 0)
            return err;

        err = cdev_add(&nvdec->cdev, nvdec->devno, 1);
	if (err < 0)
		return err;

        nvdec->ctrl = device_create(nvdec->class, NULL, nvdec->devno, NULL,
				nvdec->config->ctrl_node_name);
	if (IS_ERR(nvdec->ctrl)) {
		err = PTR_ERR(nvdec->ctrl);
		return err;
	}

        return 0;
}

static int nvdec_exit(struct host1x_client *client)
{
	struct tegra_drm_client *drm = host1x_to_drm_client(client);
	struct drm_device *dev = dev_get_drvdata(client->parent);
	struct nvdec *nvdec = to_nvdec(drm);
	int err;

	err = tegra_drm_unregister_client(dev->dev_private, drm);
	if (err < 0)
		return err;

	host1x_syncpt_free(client->syncpts[0]);
	host1x_channel_free(nvdec->channel);

	if (nvdec->domain) {
		iommu_detach_device(nvdec->domain, nvdec->dev);
		nvdec->domain = NULL;
	}

	return 0;
}

static const struct host1x_client_ops nvdec_client_ops = {
	.init = nvdec_init,
	.exit = nvdec_exit,
};

static int nvdec_open_channel(struct tegra_drm_client *client,
			      struct tegra_drm_context *context)
{
	struct nvdec *nvdec = to_nvdec(client);
	int err;

	err = nvdec_boot(nvdec->dev);
	if (err)
		return err;

	context->channel = host1x_channel_get(nvdec->channel);
	if (!context->channel)
		return -ENOMEM;

	return 0;
}

static void nvdec_close_channel(struct tegra_drm_context *context)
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

static int nvdec_read_module_regs(struct device *dev, u32 offset, int count,
				  u32 *values)
{
	struct nvdec *nvdec = dev_get_drvdata(dev);
	int err;

	/* verify offset */
	err = validate_reg(dev, offset, count);
	if (err)
		return err;

	while (count--) {
		*(values++) = nvdec_readl(nvdec, offset);
		offset += 4;
	}
	rmb();

	return 0;
}

static int nvdec_write_module_regs(struct device *dev, u32 offset, int count,
				   const u32 *values)
{
	struct nvdec *nvdec = dev_get_drvdata(dev);
	int err;

	/* verify offset */
	err = validate_reg(dev, offset, count);
	if (err)
		return err;

	while (count--) {
		nvdec_writel(nvdec, *(values++), offset);
		offset += 4;
	}
	wmb();

	return 0;
}

static int nvdec_is_addr_reg(struct device *dev, u32 class, u32 offset)
{
	/* Falcon communicates addresses and commands through the same
	 * method/data registers */

	return 0;
}

static const struct tegra_drm_client_ops nvdec_ops = {
	.open_channel = nvdec_open_channel,
	.close_channel = nvdec_close_channel,
	.is_addr_reg = nvdec_is_addr_reg,
	.reset = nvdec_reset,
	.submit = tegra_drm_submit,
	.read_regs = nvdec_read_module_regs,
	.write_regs = nvdec_write_module_regs,
};

static const struct nvdec_config nvdec_t210_config = {
	.ucode_name = "nvhost_nvdec020_ns.fw",
	.clock = "nvdec",
	.class_id = HOST1X_CLASS_NVDEC,
	.powergate_id = TEGRA_POWERGATE_NVDEC,
	.ctrl_node_name = "nvhost-nvdec"
};

static struct of_device_id nvdec_match[] = {
	{ .compatible = "nvidia,tegra210-nvdec",
		.data = &nvdec_t210_config },
	{ },
};

static int nvdec_probe(struct platform_device *pdev)
{
	struct nvdec_config *nvdec_config = NULL;
	struct device *dev = &pdev->dev;
	struct host1x_syncpt **syncpts;
	struct resource *regs;
	struct nvdec *nvdec;
	int err;

	if (dev->of_node) {
		const struct of_device_id *match;

		match = of_match_device(nvdec_match, dev);
		if (match)
			nvdec_config = (struct nvdec_config *)match->data;
		else
			return -ENXIO;
	}

	nvdec = devm_kzalloc(dev, sizeof(*nvdec), GFP_KERNEL);
	if (!nvdec)
		return -ENOMEM;

	syncpts = devm_kzalloc(dev, sizeof(*syncpts), GFP_KERNEL);
	if (!syncpts)
		return -ENOMEM;

	regs = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	nvdec->regs = devm_ioremap_resource(&pdev->dev, regs);
	if (IS_ERR(nvdec->regs))
		return PTR_ERR(nvdec->regs);

	nvdec->clk = devm_clk_get(dev, NULL);
	if (IS_ERR(nvdec->clk)) {
		dev_err(dev, "cannot get clock\n");
		return PTR_ERR(nvdec->clk);
	}
	nvdec->rst = devm_reset_control_get(&pdev->dev, nvdec_config->clock);
	if (IS_ERR(nvdec->rst)) {
		dev_err(dev, "cannot get reset\n");
		return PTR_ERR(nvdec->rst);
	}

	platform_set_drvdata(pdev, nvdec);

	INIT_LIST_HEAD(&nvdec->client.base.list);
	nvdec->client.base.ops = &nvdec_client_ops;
	nvdec->client.base.dev = dev;
	nvdec->client.base.class = nvdec_config->class_id;
	nvdec->client.base.syncpts = syncpts;
	nvdec->client.base.num_syncpts = 1;
	nvdec->dev = dev;
	nvdec->config = nvdec_config;

	INIT_LIST_HEAD(&nvdec->client.list);
	nvdec->client.ops = &nvdec_ops;

	err = nvdec_power_on(&pdev->dev);
	if (err) {
		dev_err(dev, "cannot turn on the device\n");
		return err;
	}

	err = host1x_client_register(&nvdec->client.base);
	if (err < 0) {
		dev_err(dev, "failed to register host1x client: %d\n", err);
			nvdec_power_off(&pdev->dev);
		platform_set_drvdata(pdev, NULL);
		return err;
	}

	dev_info(&pdev->dev, "initialized");

	return 0;
}

static int nvdec_remove(struct platform_device *pdev)
{
	struct nvdec *nvdec = platform_get_drvdata(pdev);
	int err;

	err = host1x_client_unregister(&nvdec->client.base);
	if (err < 0) {
		dev_err(&pdev->dev, "failed to unregister host1x client: %d\n",
			err);
		return err;
	}

	nvdec_power_off(&pdev->dev);

	return 0;
}

struct platform_driver tegra_nvdec_driver = {
	.driver = {
		.owner = THIS_MODULE,
		.name = "tegra-nvdec",
		.of_match_table = nvdec_match,
	},
	.probe = nvdec_probe,
	.remove = nvdec_remove,
};
