// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#include "linux/io.h"
#include "linux/module.h"
#include "linux/of_device.h"
#include "linux/platform_device.h"
#include "mtk_qos_common.h"
#include "mtk_qos_ipi.h"

static struct mtk_qos *qos;

struct mtk_qos *qos_get_handle(void)
{
	return qos;
}

int mtk_qos_probe(struct platform_device *pdev, const struct mtk_qos_soc *soc)
{
	int ret;
	struct device_node *node = pdev->dev.of_node;
	unsigned int qos_enable = 0;

	if (!pdev)
		return -EINVAL;

	qos = devm_kzalloc(&pdev->dev, sizeof(*qos), GFP_KERNEL);
	if (!qos)
		return -ENOMEM;

	platform_set_drvdata(pdev, qos);

	qos->soc = of_device_get_match_data(&pdev->dev);
	if (!qos->soc)
		return -EINVAL;

	if (!of_property_read_u32(node, "mediatek,enable", &qos_enable))
		dev_info(&pdev->dev, "@%s: dts enable: %d", __func__,
			 qos_enable);
	else {
		if (!of_property_read_u32(node, "mediatek,qos_enable",
					  &qos_enable))
			dev_info(&pdev->dev, "@%s: dts qos enable: %d",
				 __func__, qos_enable);
		else {
			dev_info(&pdev->dev, "@%s: default enable", __func__);
			qos_enable = 1;
		}
	}

	if (!qos_enable) {
		dev_err(&pdev->dev, "@%s: gpu qos is not enable", __func__);
		return -EINVAL;
	}

	qos->soc = soc;
	qos->dev = &pdev->dev;
	mutex_init(&qos->qos_ipi_mutex);

	ret = qos_ipi_init(qos);

	dev_info(&pdev->dev, "@%s: done (qos_ipi_init: %d)", __func__, ret);
	return ret;
}

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MediaTek GPU QoS driver");
