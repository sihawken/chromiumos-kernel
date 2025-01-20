// SPDX-License-Identifier: (GPL-2.0 OR MIT)
/*
 * Copyright (c) 2025 MediaTek Inc.
 * Author: Yunfei Dong <yunfei.dong@mediatek.com>
 */

#include "mtk-vmm-subsys.h"

static int mtk_vmm_main_probe(struct platform_device *pdev)
{
	struct mtk_vmm_main_drv *main_drv;
	int ret;

	main_drv = devm_kzalloc(&pdev->dev, sizeof(*main_drv), GFP_KERNEL);
	if (!main_drv)
		return -ENOMEM;

	main_drv->plat_dev = pdev;

	mutex_init(&main_drv->ctrl_mutex);
	platform_set_drvdata(pdev, main_drv);

	main_drv->hwccf_regmap =
		syscon_regmap_lookup_by_phandle(pdev->dev.of_node, "mm-hw-ccf-regmap");
	if (PTR_ERR(main_drv->hwccf_regmap) == -ENODEV) {
		dev_err(&pdev->dev, "hwccf regmap is null\n");
		return -ENODEV;
	} else if (IS_ERR(main_drv->hwccf_regmap)) {
		dev_err(&pdev->dev, "cannot find hwccf controller.\n");
		return PTR_ERR(main_drv->hwccf_regmap);
	}

	main_drv->regulator =
		platform_device_register_data(&pdev->dev, "mtk-vmm-subsys-regulator", -1, NULL, 0);
	if (IS_ERR(main_drv->regulator)) {
		dev_err(&pdev->dev, "Failed create regulator device\n");
		return PTR_ERR(main_drv->regulator);
	}

	ret = of_platform_populate(pdev->dev.of_node, NULL, NULL, &pdev->dev);
	if (ret) {
		dev_err(&pdev->dev, "main device of_platform_populate failed.");
		return ret;
	}

	return 0;
}

static const struct of_device_id of_vmm_main_match_tbl[] = {
	{
		.compatible = "mediatek,mt8196-vmm",
	},
	{}
};
MODULE_DEVICE_TABLE(of, of_vmm_main_match_tbl);

static struct platform_driver mtk_vmm_main_drv = {
	.probe = mtk_vmm_main_probe,
	.driver = {
		.name = "mtk-vmm-main",
		.of_match_table = of_vmm_main_match_tbl,
	},
};
module_platform_driver(mtk_vmm_main_drv);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Mediatek vmm main driver");
