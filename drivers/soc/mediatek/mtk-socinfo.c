// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2023 MediaTek Inc.
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/pm_runtime.h>
#include <linux/nvmem-consumer.h>
#include <linux/device.h>
#include <linux/debugfs.h>
#include <linux/seq_file.h>
#include "mtk-socinfo.h"


static int mtk_socinfo_socinfo_debug_show(struct seq_file *m, void *p)
{
	struct mtk_socinfo *mtk_socinfop = (struct mtk_socinfo *)m->private;
	pr_info("%s mtk_socinfo_socinfo_debug_show\n", MODULE_NAME);
	seq_printf(m, "Name: %s %s\n", MODULE_NAME, mtk_socinfop->soc_name);
	seq_printf(m, "eFuse: %s 0x%x\n", MODULE_NAME, *(mtk_socinfop->efuse));
	// seq_printf(m, "Length: %s %d\n", MODULE_NAME, mtk_socinfop->efuse_bytes);
	return 0;
}
DEBUG_FOPS_RO(socinfo);

static int mtk_socinfo_create_debug_cmds(struct mtk_socinfo *mtk_socinfop)
{
	// struct mtk_socinfo_bank *mtk_socinfob;
	struct dentry *mtk_socinfo_dir,  *file_entry;
	const char *d = "/sys/kernel/debug/mtk-socinfo";

	struct mtk_socinfo_dentry {
		const char *name;
		const struct file_operations *fops;
	};

	struct mtk_socinfo_dentry mtk_socinfo_entries[] = {
		MTK_SOCINFO_DENTRY_DATA(socinfo),
	};

	mtk_socinfo_dir = debugfs_create_dir("mtk-socinfo", NULL);
	if (IS_ERR(mtk_socinfo_dir)) {
		pr_err("%s Cannot create %s\n", MODULE_NAME, d);
		return 0;
	}

	file_entry = debugfs_create_file(mtk_socinfo_entries[0].name, 0664,
						mtk_socinfo_dir, mtk_socinfop,
						mtk_socinfo_entries[0].fops);
	if (IS_ERR(file_entry)) {
			pr_err("%s Cannot create %s/%s\n", MODULE_NAME, d, mtk_socinfo_entries[0].name);
		return PTR_ERR(file_entry);
	}
	return 0;
}

static int mtk_socinfo_get_mt8188_socinfo_data(struct mtk_socinfo *mtk_socinfop)
{
	struct nvmem_cell *cell;

	cell = nvmem_cell_get(mtk_socinfop->dev, "socinfo-data1");
	if (IS_ERR_OR_NULL(cell)) {
		dev_err(mtk_socinfop->dev, "no socinfo cell\n");
		return true;
	}
	mtk_socinfop->efuse = nvmem_cell_read(cell, &mtk_socinfop->efuse_bytes);
	nvmem_cell_put(cell);
	mtk_socinfop->soc_name = "MT-WILLIAM";

	// dev_err(mtk_socinfop->dev, "mtk_socinfo_get_mt8188_socinfo_data mtk_socinfop->efuse = 0x%x\n", mtk_socinfop->efuse);
	// dev_err(mtk_socinfop->dev, "mtk_socinfo_get_mt8188_socinfo_data mtk_socinfop->soc_name = %s\n", mtk_socinfop->soc_name);


	return 0;
}

static const struct of_device_id mtk_socinfo_id_table[] = {
	{ .compatible = "mediatek,mt8188-socinfo", .data = &mtk_socinfo_get_mt8188_socinfo_data},
	{ },
};
MODULE_DEVICE_TABLE(of, mtk_socinfo_id_table);


static int mtk_socinfo_probe(struct platform_device *pdev)
{
	int (*mtk_socinfo_get_mtk_socinfo_data)(struct mtk_socinfo *mtk_socinfop);
	struct mtk_socinfo *mtk_socinfop;
	int ret = 0;

	mtk_socinfop = devm_kzalloc(&pdev->dev, sizeof(*mtk_socinfop), GFP_KERNEL);
	if (!mtk_socinfop)
		return -ENOMEM;

	// pr_info("%s mtk_socinfo_probe - 0x%x\n", MODULE_NAME, mtk_socinfop->efuse);
	mtk_socinfop->dev = &pdev->dev;
	mtk_socinfo_get_mtk_socinfo_data = of_device_get_match_data(mtk_socinfop->dev);
	if (!mtk_socinfo_get_mtk_socinfo_data) {
		dev_err(mtk_socinfop->dev, "no mtk-socinfo platform data? why?\n");
		return -EPERM;
	}

	ret = mtk_socinfo_get_mtk_socinfo_data(mtk_socinfop);
	if (ret) {
		dev_err_probe(mtk_socinfop->dev, ret, "fail to get mtk_socinfop data\n");
		return ret;
	}
	

	pr_info("%s mtk_socinfo_probe 2\n", MODULE_NAME);
	mtk_socinfo_create_debug_cmds(mtk_socinfop);

	return 0;
}

static int mtk_socinfo_remove(struct platform_device *pdev)
{
	pr_info("%s mtk_socinfo_remove\n", MODULE_NAME);
	return 0;
}

static struct platform_driver mtk_socinfo = {
	.probe          = mtk_socinfo_probe,
	.remove         = mtk_socinfo_remove,
	.driver         = {
		.name   = "mtk_socinfo",
		.owner  = THIS_MODULE,
		.of_match_table = mtk_socinfo_id_table,
	},
};
module_platform_driver(mtk_socinfo);
MODULE_LICENSE("GPL");
