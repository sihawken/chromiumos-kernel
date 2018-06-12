/*
 * Copyright (C) 2017 Linaro Ltd.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/device.h>
#include <linux/firmware.h>
#include <linux/iommu.h>
#include <linux/delay.h>
#include <linux/kernel.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/qcom_scm.h>
#include <linux/sizes.h>
#include <linux/soc/qcom/mdt_loader.h>

#include "core.h"
#include "firmware.h"
#include "hfi_venus_io.h"

static void venus_reset_hw(struct venus_core *core)
{
	void __iomem *reg_base = core->base;

	writel(0, reg_base + WRAPPER_FW_START_ADDR);
	writel(VENUS_FW_MEM_SIZE, reg_base + WRAPPER_FW_END_ADDR);
	writel(0, reg_base + WRAPPER_CPA_START_ADDR);
	writel(VENUS_FW_MEM_SIZE, reg_base + WRAPPER_CPA_END_ADDR);
	writel(0x0, reg_base + WRAPPER_CPU_CGC_DIS);
	writel(0x0, reg_base + WRAPPER_CPU_CLOCK_CONFIG);

	/* Make sure all register writes are committed. */
	mb();

	/*
	 * Need to wait 10 cycles of internal clocks before bringing ARM9
	 * out of reset.
	 */
	udelay(1);

	/* Bring Arm9 out of reset */
	writel_relaxed(0, reg_base + WRAPPER_A9SS_SW_RESET);
}

int venus_set_hw_state(enum tzbsp_video_state state, struct venus_core *core)
{
	int ret = 0;
	struct device *dev = core->dev;
	void __iomem *reg_base = core->base;

	switch (state) {
	case TZBSP_VIDEO_SUSPEND:
		if (qcom_scm_is_available())
			ret = qcom_scm_set_remote_state(TZBSP_VIDEO_SUSPEND, 0);
		else
			writel_relaxed(1, reg_base + WRAPPER_A9SS_SW_RESET);
		break;
	case TZBSP_VIDEO_RESUME:
		if (qcom_scm_is_available())
			ret = qcom_scm_set_remote_state(TZBSP_VIDEO_RESUME, 0);
		else
			venus_reset_hw(core);
		break;
	default:
		dev_err(dev, "invalid state\n");
		break;
	}
	return ret;
}
EXPORT_SYMBOL_GPL(venus_set_hw_state);

static int venus_load_fw(struct device *dev, const char *fwname,
		phys_addr_t *mem_phys, size_t *mem_size)
{
	const struct firmware *mdt;
	struct device_node *node;
	struct resource r;
	ssize_t fw_size;
	void *mem_va;
	int ret;

	node = of_parse_phandle(dev->of_node, "memory-region", 0);
	if (!node) {
		dev_err(dev, "no memory-region specified\n");
		return -EINVAL;
	}
	ret = of_address_to_resource(node, 0, &r);
	if (ret)
		return ret;

	*mem_phys = r.start;
	*mem_size = resource_size(&r);

	if (*mem_size < VENUS_FW_MEM_SIZE)
		return -EINVAL;

	mem_va = memremap(r.start, *mem_size, MEMREMAP_WC);
	if (!mem_va) {
		dev_err(dev, "unable to map memory region: %pa+%zx\n",
			&r.start, *mem_size);
		return -ENOMEM;
	}

	ret = request_firmware(&mdt, fwname, dev);
	if (ret < 0)
		goto err_unmap;

	fw_size = qcom_mdt_get_size(mdt);
	if (fw_size < 0) {
		ret = fw_size;
		release_firmware(mdt);
		goto err_unmap;
	}
	if (qcom_scm_is_available())
		ret = qcom_mdt_load(dev, mdt, fwname, VENUS_PAS_ID, mem_va,
				*mem_phys, *mem_size, NULL);
	else
		ret = qcom_mdt_load_no_init(dev, mdt, fwname, VENUS_PAS_ID,
				mem_va, *mem_phys, *mem_size, NULL);

	release_firmware(mdt);

err_unmap:
	memunmap(mem_va);
	return ret;
}

int venus_boot_noTZ(struct venus_core *core, phys_addr_t mem_phys,
							size_t mem_size)
{
	struct iommu_domain *iommu;
	struct device *dev;
	int ret;

	if (!core->fw.dev)
		return -EPROBE_DEFER;

	dev = core->fw.dev;

	iommu = iommu_domain_alloc(&platform_bus_type);
	if (!iommu) {
		dev_err(dev, "Failed to allocate iommu domain\n");
		return -ENOMEM;
	}

	ret = iommu_attach_device(iommu, dev);
	if (ret) {
		dev_err(dev, "could not attach device\n");
		goto err_attach;
	}

	ret = iommu_map(iommu, VENUS_FW_START_ADDR, mem_phys, mem_size,
			IOMMU_READ|IOMMU_WRITE|IOMMU_PRIV);
	if (ret) {
		dev_err(dev, "could not map video firmware region\n");
		goto err_map;
	}
	core->fw.iommu_domain = iommu;
	venus_reset_hw(core);

	return 0;

err_map:
	iommu_detach_device(iommu, dev);
err_attach:
	iommu_domain_free(iommu);
	return ret;
}

int venus_shutdown_noTZ(struct venus_core *core)
{
	struct iommu_domain *iommu;
	size_t unmapped = 0;
	u32 reg;
	struct device *dev = core->fw.dev;
	void __iomem *reg_base = core->base;

	/* Assert the reset to ARM9 */
	reg = readl_relaxed(reg_base + WRAPPER_A9SS_SW_RESET);
	reg |= BIT(4);
	writel_relaxed(reg, reg_base + WRAPPER_A9SS_SW_RESET);

	/* Make sure reset is asserted before the mapping is removed */
	mb();

	iommu = core->fw.iommu_domain;

	unmapped = iommu_unmap(iommu, VENUS_FW_START_ADDR, VENUS_FW_MEM_SIZE);
	if (unmapped != VENUS_FW_MEM_SIZE)
		dev_err(dev, "failed to unmap firmware\n");

	iommu_detach_device(iommu, dev);
	iommu_domain_free(iommu);

	return 0;
}

int venus_boot(struct venus_core *core)
{
	phys_addr_t mem_phys;
	size_t mem_size;
	int ret;
	struct device *dev;

	if (!IS_ENABLED(CONFIG_QCOM_MDT_LOADER))
		return -EPROBE_DEFER;

	dev = core->dev;

	ret = venus_load_fw(dev, core->res->fwname, &mem_phys, &mem_size);
	if (ret) {
		dev_err(dev, "fail to load video firmware\n");
		return -EINVAL;
	}

	if (qcom_scm_is_available())
		ret = qcom_scm_pas_auth_and_reset(VENUS_PAS_ID);
	else
		ret = venus_boot_noTZ(core, mem_phys, mem_size);

	return ret;
}

int venus_shutdown(struct venus_core *core)
{
	int ret = 0;

	if (qcom_scm_is_available())
		ret = qcom_scm_pas_shutdown(VENUS_PAS_ID);
	else
		ret = venus_shutdown_noTZ(core);

	return ret;
}

static const struct of_device_id firmware_dt_match[] = {
	{ .compatible = "qcom,venus-firmware-no-tz" },
	{ }
};
MODULE_DEVICE_TABLE(of, firmware_dt_match);

struct platform_driver qcom_video_firmware_driver = {
	.driver = {
			.name = "qcom-video-firmware",
			.of_match_table = firmware_dt_match,
	},
};

MODULE_ALIAS("platform:qcom-video-firmware");
MODULE_DESCRIPTION("Qualcomm Venus firmware driver");
MODULE_LICENSE("GPL v2");
