// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) 2017-2018, The Linux Foundation. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/io.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/platform_device.h>
#include <linux/dma-buf.h>
#include <media/cam_defs.h>
#include <media/cam_jpeg.h>
#include <linux/pm_runtime.h>
#include <linux/pm_domain.h>

#include "jpeg_enc_soc.h"
#include "cam_debug_util.h"

static int cam_jpeg_get_dt_power_domain_info(struct cam_hw_soc_info *soc)
{
	if (!soc->dev) {
		CAM_ERR(CAM_JPEG, "invalid parameters");
		return -EINVAL;
	}

	pm_runtime_enable(soc->dev);

	return 0;
}

static int cam_jpeg_get_dt_clk_info(struct cam_hw_soc_info *soc)
{
	struct device_node *of_node = NULL;
	int count;
	int i, rc;

	if (!soc->dev)
		return -EINVAL;

	of_node = soc->dev->of_node;
	count = of_property_count_strings(of_node, "clock-names");
	if (count <= 0 || count > CAM_SOC_MAX_CLK) {
		CAM_ERR(CAM_JPEG, "invalid count of clocks, count=%d", count);
		rc = -EINVAL;
		return rc;
	}

	soc->num_clk = count;
	for (i = 0; i < count; i++) {
		rc = of_property_read_string_index(of_node, "clock-names", i,
						   &soc->clk_name[i]);
		if (rc) {
			CAM_ERR(CAM_JPEG, "reading clock-names failed");
			return rc;
		}
	}

	return rc;
}

static int cam_jpeg_get_dt_properties(struct cam_hw_soc_info *soc)
{
	struct device_node *of_node = NULL;
	int count = 0, i = 0, rc = 0;

	if (!soc->dev)
		return -EINVAL;

	of_node = soc->dev->of_node;

	rc = of_property_read_u32(of_node, "cell-index", &soc->index);
	if (rc) {
		CAM_ERR(CAM_JPEG, "device %s failed to read cell-index",
			soc->dev_name);
		return rc;
	}

	count = of_property_count_strings(of_node, "reg-names");
	if (count <= 0) {
		CAM_DBG(CAM_JPEG, "no reg-names found for: %s",
			soc->dev_name);
		count = 0;
	}
	soc->num_mem_block = count;

	for (i = 0; i < soc->num_mem_block; i++) {
		rc = of_property_read_string_index(of_node, "reg-names", i,
						   &soc->mem_block_name[i]);
		if (rc) {
			CAM_ERR(CAM_JPEG, "failed to read reg-names at %d", i);
			return rc;
		}
		soc->mem_block[i] =
			platform_get_resource_byname(soc->pdev,
						     IORESOURCE_MEM,
						     soc->mem_block_name[i]);

		if (!soc->mem_block[i]) {
			CAM_ERR(CAM_JPEG, "no mem resource by name %s",
				soc->mem_block_name[i]);
			rc = -ENODEV;
			return rc;
		}
	}

	if (soc->num_mem_block > 0) {
		rc = of_property_read_u32_array(of_node, "reg-cam-base",
						soc->mem_block_cam_base,
						soc->num_mem_block);
		if (rc) {
			CAM_ERR(CAM_JPEG, "Error reading register offsets");
			return rc;
		}
	}

	rc = of_property_read_string_index(of_node, "interrupt-names", 0,
					   &soc->irq_name);
	if (rc) {
		CAM_DBG(CAM_JPEG, "No interrupt line preset for: %s",
			soc->dev_name);
		rc = 0;
	} else {
		soc->irq_line =
			platform_get_resource_byname(soc->pdev,
						     IORESOURCE_IRQ,
						     soc->irq_name);
		if (!soc->irq_line) {
			CAM_ERR(CAM_JPEG, "no irq resource");
			rc = -ENODEV;
			return rc;
		}
	}

	rc = cam_jpeg_get_dt_power_domain_info(soc);
	if (rc)
		return rc;

	rc = cam_jpeg_get_dt_clk_info(soc);
	if (rc)
		return rc;

	return rc;
}

static int cam_jpeg_clk_enable(struct cam_hw_soc_info *soc)
{
	int i, rc = 0;

	if (soc->num_clk == 0 || soc->num_clk >= CAM_SOC_MAX_CLK) {
		CAM_ERR(CAM_UTIL, "Invalid number of clock %d", soc->num_clk);
		return -EINVAL;
	}

	for (i = 0; i < soc->num_clk; i++) {
		rc = clk_prepare_enable(soc->clk[i]);
		if (rc)
			break;
	}

	return rc;
}

static void cam_jpeg_clk_disable(struct cam_hw_soc_info *soc)
{
	int i;

	if (soc->num_clk == 0)
		return;

	for (i = soc->num_clk - 1; i >= 0; i--)
		clk_disable_unprepare(soc->clk[i]);
}

static int cam_jpeg_power_domain_enable(struct cam_hw_soc_info *soc)
{
	int rc = 0;

	if (soc->dev) {
		dev_pm_genpd_set_performance_state(soc->dev, INT_MAX);
		rc = pm_runtime_get_sync(soc->dev);
		if (rc) {
			CAM_ERR(CAM_UTIL, "pd enable failed");
			pm_runtime_put(soc->dev);
			dev_pm_genpd_set_performance_state(soc->dev, 0);
			return rc;
		}
	}

	return 0;
}

static void cam_jpeg_power_domain_disable(struct cam_hw_soc_info *soc)
{
	if (soc->dev) {
		dev_pm_genpd_set_performance_state(soc->dev, 0);
		pm_runtime_put(soc->dev);
	}
}

static int cam_jpeg_enable_platform_resource(struct cam_hw_soc_info *soc)
{
	int rc = 0;

	rc = cam_jpeg_power_domain_enable(soc);
	if (rc) {
		CAM_ERR(CAM_JPEG, "Power domains enable failed");
		return rc;
	}

	rc = cam_jpeg_clk_enable(soc);
	if (rc)
		goto disable_power_domain;

	enable_irq(soc->irq_line->start);

	return rc;

disable_power_domain:
	cam_jpeg_power_domain_disable(soc);

	return rc;
}

static int cam_jpeg_disable_platform_resource(struct cam_hw_soc_info *soc)
{
	disable_irq(soc->irq_line->start);

	cam_jpeg_clk_disable(soc);

	cam_jpeg_power_domain_disable(soc);

	return 0;
}

static int cam_jpeg_request_platform_resource(struct cam_hw_soc_info *soc,
					      irq_handler_t handler,
					      void *irq_data)
{
	int i = 0, rc = 0;
	resource_size_t res_size;

	if (!soc || !soc->dev) {
		CAM_ERR(CAM_JPEG, "Invalid parameters");
		return -EINVAL;
	}

	for (i = 0; i < soc->num_mem_block; i++) {
		if (soc->reserve_mem) {
			res_size = resource_size(soc->mem_block[i]);
			if (!request_mem_region(soc->mem_block[i]->start,
						res_size,
						soc->mem_block_name[i])){
				CAM_ERR(CAM_JPEG, "Mem region request failed");
				rc = -ENOMEM;
				goto unmap_base;
			}
		}
		res_size = resource_size(soc->mem_block[i]);
		soc->reg_map[i].mem_base = ioremap(soc->mem_block[i]->start,
						   res_size);
		if (!soc->reg_map[i].mem_base) {
			CAM_ERR(CAM_JPEG, "i= %d base NULL", i);
			rc = -ENOMEM;
			goto unmap_base;
		}
		soc->reg_map[i].mem_cam_base = soc->mem_block_cam_base[i];
		soc->reg_map[i].size = res_size;
		soc->num_reg_map++;
	}

	if (soc->irq_line) {
		rc = devm_request_irq(soc->dev, soc->irq_line->start,
				      handler, IRQF_TRIGGER_RISING,
				      soc->irq_name, irq_data);
		if (rc) {
			CAM_ERR(CAM_JPEG, "irq request fail");
			rc = -EBUSY;
			goto unmap_base;
		}
		disable_irq(soc->irq_line->start);
		soc->irq_data = irq_data;
	}

	/* Get Clock */
	for (i = 0; i < soc->num_clk; i++) {
		soc->clk[i] = clk_get(soc->dev, soc->clk_name[i]);
		if (!soc->clk[i]) {
			CAM_ERR(CAM_JPEG, "get failed for %s",
				soc->clk_name[i]);
			rc = -ENOENT;
			goto put_clk;
		}
	}

	return rc;

put_clk:
	if (i == -1)
		i = soc->num_clk;
	for (i = i - 1; i >= 0; i--) {
		if (soc->clk[i]) {
			clk_put(soc->clk[i]);
			soc->clk[i] = NULL;
		}
	}

	if (soc->irq_line) {
		disable_irq(soc->irq_line->start);
		devm_free_irq(soc->dev, soc->irq_line->start,
			      irq_data);
	}

unmap_base:
	if (i == -1)
		i = soc->num_reg_map;
	for (i = i - 1; i >= 0; i--) {
		if (soc->reserve_mem)
			release_mem_region(soc->mem_block[i]->start,
					   resource_size(soc->mem_block[i]));
		iounmap(soc->reg_map[i].mem_base);
		soc->reg_map[i].mem_base = NULL;
		soc->reg_map[i].size = 0;
	}

	return rc;
}

int cam_jpeg_enc_init_soc_resources(struct cam_hw_soc_info *soc,
				    irq_handler_t jpeg_enc_irq_handler,
				    void *irq_data)
{
	int rc;

	rc = cam_jpeg_get_dt_properties(soc);
	if (rc)
		return rc;

	rc = cam_jpeg_request_platform_resource(soc, jpeg_enc_irq_handler,
						irq_data);
	if (rc)
		CAM_ERR(CAM_JPEG, "init soc failed %d", rc);

	return rc;
}

int cam_jpeg_enc_enable_soc_resources(struct cam_hw_soc_info *soc)
{
	int rc;

	if (!soc)
		return -EINVAL;

	rc = cam_jpeg_enable_platform_resource(soc);
	if (rc)
		CAM_ERR(CAM_JPEG, "enable platform failed %d", rc);

	return rc;
}

int cam_jpeg_enc_disable_soc_resources(struct cam_hw_soc_info *soc)
{
	int rc;

	if (!soc)
		return -EINVAL;

	rc = cam_jpeg_disable_platform_resource(soc);
	if (rc)
		CAM_ERR(CAM_JPEG, "disable platform failed %d", rc);

	return rc;
}
