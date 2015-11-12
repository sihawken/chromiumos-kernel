/*
 * Copyright (c) 2015 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/io.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>

#include "cmdq_core.h"
#include "cmdq_device.h"

static long of_get_pa(struct device_node *node, int index)
{
	struct resource res;

	if (of_address_to_resource(node, index, &res))
		return 0;

	return res.start;
}

int cmdq_dev_init(struct cmdq_context *cqctx)
{
	struct device *dev = &cqctx->pdev->dev;
	struct device_node *node = dev->of_node;
	struct cmdq_device *cqdev = &cqctx->cqdev;
	int ret = 0;

	cqdev->base_va = of_iomap(node, 0);
	if (!cqdev->base_va) {
		dev_err(dev, "failed to ioremap gce\n");
		ret = -ENOMEM;
		goto fail_va;
	}

	cqdev->base_pa = of_get_pa(node, 0);
	if (!cqdev->base_pa) {
		dev_err(dev, "failed to get gce pa\n");
		ret = -EINVAL;
		goto fail_pa;
	}

	cqdev->irq = irq_of_parse_and_map(node, 0);
	if (!cqdev->irq) {
		dev_err(dev, "failed to get irq\n");
		ret = -EINVAL;
		goto fail_irq;
	}

	dev_info(dev, "cmdq device: addr:0x%p, pa:0x%lx, va:0x%p, irq:%d\n",
		 dev, cqdev->base_pa, cqdev->base_va, cqdev->irq);
	return ret;

fail_irq:
	cqdev->base_pa = 0;
fail_pa:
	iounmap(cqdev->base_va);
	cqdev->base_va = NULL;
fail_va:
	return ret;
}

void cmdq_dev_deinit(struct cmdq_context *cqctx)
{
	iounmap(cqctx->cqdev.base_va);
	cqctx->cqdev.base_va = NULL;
}
