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
#include <linux/string.h>
#include <linux/sys_soc.h>
#include "mtk-socinfo.h"



static int get_soc_data (int socdata_index, struct efuse_data **efuse_data_infop, 			\
			struct name_data **name_data_infop, unsigned int *efuse_segment_countp, unsigned int *efuse_data_countp)
{
	int status = 0;
	if (socdata_index >= (sizeof(socinfo_data_table)/sizeof(struct socinfo_data))) {
		status = -1;
	}
	else {
		*efuse_data_infop = (socinfo_data_table + socdata_index)->efuse_data;
		*name_data_infop = (socinfo_data_table + socdata_index)->name_data;
		*efuse_segment_countp = (socinfo_data_table + socdata_index)->efuse_segment_count;
		*efuse_data_countp = (socinfo_data_table + socdata_index)->efuse_data_count;
	}
	return status;
}

#if IS_ENABLED(MTK_SOCINFO_DEBUG)
static int mtk_socinfo_socinfo_debug_show(struct seq_file *m, void *p)
{
// mtk_socinfop related
	struct mtk_socinfo *mtk_socinfop = (struct mtk_socinfo *)m->private;

	seq_printf(m, "SOC Manufacturer:   %s\n", soc_manufacturer);
	seq_printf(m, "SOC Name:           %s\n", mtk_socinfop->name_data->soc_name);
	seq_printf(m, "SOC segment Name:   %s\n", mtk_socinfop->name_data->soc_segment_name);
	seq_printf(m, "Marketing Name:     %s\n", mtk_socinfop->name_data->marketing_name);

	return 0;
}
DEBUG_FOPS_RO(socinfo);


static int mtk_socinfo_create_debug_cmds(struct mtk_socinfo *mtk_socinfop)
{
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
		dev_err(mtk_socinfop->dev, "Cannot create %s\n", d);
		return 0;
	}

	file_entry = debugfs_create_file(mtk_socinfo_entries[0].name, 0664,
					mtk_socinfo_dir, mtk_socinfop,
					mtk_socinfo_entries[0].fops);
	if (IS_ERR(file_entry)) {
		dev_err(mtk_socinfop->dev, "Cannot create %s/%s\n", d, mtk_socinfo_entries[0].name);
		return PTR_ERR(file_entry);
	}
	return 0;
}
#endif

static int mtk_socinfo_create_socinfo_node(struct mtk_socinfo *mtk_socinfop)
{
	struct soc_device_attribute *attrs;
	static char machine[30] = {0};

	attrs = devm_kzalloc(mtk_socinfop->dev, sizeof(*attrs), GFP_KERNEL);
	if (!attrs) {
		dev_err(mtk_socinfop->dev, "Cannot create soc node, soc_device_attribute failed\n");
		return -ENODEV;
	}

	sprintf(machine, "%s (%s)", mtk_socinfop->name_data->marketing_name, mtk_socinfop->name_data->soc_name);
	attrs->family = soc_manufacturer;
	attrs->machine = machine;

	soc_dev = soc_device_register(attrs);
	if (IS_ERR(soc_dev)) {
		dev_err(mtk_socinfop->dev, "Cannot create soc node, soc_device_register failed\n");
		return PTR_ERR(soc_dev);
	}

	pr_info("%s %s SoC detected.\n", MODULE_NAME, attrs->machine);
	return 0;
}

static int mtk_socinfo_get_socinfo_data(struct mtk_socinfo *mtk_socinfop)
{
	struct efuse_data *soc_efuse_data_infop = NULL;
	struct name_data *soc_name_data_infop = NULL;
	unsigned int soc_efuse_data_count = 0;
	unsigned int soc_segment_count = 0;
	int get_soc_status = 0;
	unsigned int i = 0, j = 0;
	struct efuse_data *soc_temp_efuse_datap;
	struct nvmem_cell *cell;
	size_t efuse_bytes;
	char *nvmem_cell_name = "";
	u32 *efuse_temp_bufp;
	bool match_segment = true;
	int match_segment_index = -1;

	get_soc_status = get_soc_data(*(mtk_socinfop->socinfo_indexp), &soc_efuse_data_infop,	\
					&soc_name_data_infop, &soc_segment_count, &soc_efuse_data_count);
	if (get_soc_status < 0) {
		dev_err(mtk_socinfop->dev, "socinfo does not exist. Failed to get corresponding SOC info.\n");
		goto out;
	}

	for (i = 0; i < soc_segment_count; i++) {
		match_segment = true;
		for (j = 0; j < soc_efuse_data_count; j++) {
			soc_temp_efuse_datap = soc_efuse_data_infop + (i * soc_efuse_data_count + j);
			nvmem_cell_name = soc_temp_efuse_datap->nvmem_cell_name;
			cell = nvmem_cell_get(mtk_socinfop->dev, nvmem_cell_name);
			if (IS_ERR_OR_NULL(cell)) {
				dev_err(mtk_socinfop->dev, "%s cell not found\n", nvmem_cell_name);
				goto out;
			}
			efuse_temp_bufp = nvmem_cell_read(cell, &efuse_bytes);
			nvmem_cell_put(cell);
			if (*efuse_temp_bufp != soc_temp_efuse_datap->efuse_data) {
				match_segment = false;
				break;
			}
		}
		if (match_segment == true) {
			match_segment_index = i;
			mtk_socinfop->name_data = soc_name_data_infop + i;
		}
	}

out:
	return match_segment_index;
}


static const struct of_device_id mtk_socinfo_id_table[] = {
	{ .compatible = "mediatek,mt8186-socinfo", .data = &mtk_mt8186_socinfo_index},
	{ .compatible = "mediatek,mt8188-socinfo", .data = &mtk_mt8188_socinfo_index},
	{ .compatible = "mediatek,mt8195-socinfo", .data = &mtk_mt8195_socinfo_index},
	{ .compatible = "mediatek,mt8192-socinfo", .data = &mtk_mt8192_socinfo_index},
	{ .compatible = "mediatek,mt8183-socinfo", .data = &mtk_mt8183_socinfo_index},
	{ .compatible = "mediatek,mt8173-socinfo", .data = &mtk_mt8173_socinfo_index},
	{ },
};
MODULE_DEVICE_TABLE(of, mtk_socinfo_id_table);


static int mtk_socinfo_probe(struct platform_device *pdev)
{
	struct mtk_socinfo *mtk_socinfop;
	int ret = 0;


	mtk_socinfop = devm_kzalloc(&pdev->dev, sizeof(*mtk_socinfop), GFP_KERNEL);
	if (!mtk_socinfop)
		return -ENOMEM;

	mtk_socinfop->dev = &pdev->dev;
	mtk_socinfop->name_data = &dummy_name_info;
	mtk_socinfop->socinfo_indexp = (int *)of_device_get_match_data(mtk_socinfop->dev);
	if (!mtk_socinfop->socinfo_indexp) {
		dev_err(mtk_socinfop->dev, "No mtk-socinfo platform data found\n");
		return -EPERM;
	}

	ret = mtk_socinfo_get_socinfo_data(mtk_socinfop);
	if (ret < 0) {
		dev_err(mtk_socinfop->dev, "Failed to get socinfo data (ret = %d)\n", ret);
		return -EINVAL;
	}

	ret = mtk_socinfo_create_socinfo_node(mtk_socinfop);
	if (ret != 0) {
		dev_err(mtk_socinfop->dev, "Failed to create socinfo node (ret = %d)\n", ret);
		return ret;
	}


#if IS_ENABLED(MTK_SOCINFO_DEBUG)
	ret = mtk_socinfo_create_debug_cmds(mtk_socinfop);
	if (ret != 0) {
		dev_err(mtk_socinfop->dev, "Failed to create socinfo debug node (ret = %d)\n", ret);
		return ret;
	}
#endif

	return 0;
}

static int mtk_socinfo_remove(struct platform_device *pdev)
{
	pr_info("%s mtk_socinfo_remove\n", MODULE_NAME);
	soc_device_unregister(soc_dev);
	debugfs_remove(file_entry);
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
MODULE_AUTHOR("William-TW LIN <william-tw.lin@mediatek.com>");
MODULE_DESCRIPTION("Mediatek socinfo driver");
MODULE_LICENSE("GPL");
