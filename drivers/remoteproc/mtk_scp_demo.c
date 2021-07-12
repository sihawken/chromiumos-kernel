// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2021 MediaTek Inc.
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/of_platform.h>
#include <linux/module.h>
#include <linux/debugfs.h>
#include <linux/remoteproc/mtk_scp.h>

static struct dentry *dir;
static struct mtk_scp *scp;

static int ipi_read_op(void *data, u64 *value)
{
	pr_err("%s", __func__);

	*value = 0x1000FFFF;

	return 0;
}

static int ipi_write_op(void *data, u64 value)
{
	pr_err("%s value %llu", __func__, value);

	if (value == 1) {
		static uint32_t v = 100000;

		pr_err("ipi send %d\n", v);
		scp_ipi_send(scp, 16, &v, sizeof(v), 1000);
		v++;
	}

	return 0;
}

DEFINE_SIMPLE_ATTRIBUTE(ipi_fops, ipi_read_op, ipi_write_op, "%llu\n");


void mtk_scp_demo_ipi_handler (void *data, unsigned int len, void *priv)
{
	uint32_t echo = *(uint32_t *)data;
	pr_err("ipi recv len %d data %d\n", len, echo);
}

/* probe platform driver */
static int mtk_scp_demo_probe(struct platform_device *pdev)
{
	struct dentry *junk;

	pr_err("[TINGHAN] %s\n", __func__);

	dir = debugfs_create_dir("mtk_scp_demo", 0);
	if (!dir) {
		// Abort module load.
		printk(KERN_ALERT "scp_demo_probe: failed to create /sys/kernel/debug/mtk_scp_demo\n");
		return -1;
	}

	junk = debugfs_create_file( "ipi", 0666, dir, NULL, &ipi_fops);
	if (!junk) {
		// Abort module load.
		printk(KERN_ALERT "scp_demo_probe: failed to create /sys/kernel/debug/mtk_scp_demo/ipi\n");
		return -1;
	}

	scp = scp_get(pdev);
	if (scp == NULL) {
		pr_err("scp_demo_probe: failed to get scp node\n");
		return -1;
	}

	scp_ipi_register(scp, 16, mtk_scp_demo_ipi_handler, NULL);

	return 0;
}

/* remove platform driver */
static int mtk_scp_demo_remove(struct platform_device *pdev)
{
	debugfs_remove_recursive(dir);
	return 0;
}

static const struct of_device_id mtk_scp_demo_of_match[] = {
	{ .compatible = "mtk_scp_demo",  },
	{ },
};
MODULE_DEVICE_TABLE(of, mtk_scp_demo_of_match);

/* platform driver information */
static struct platform_driver mtk_scp_demo_driver = {
	.probe  = mtk_scp_demo_probe,
	.remove = mtk_scp_demo_remove,
	.driver = {
		.owner = THIS_MODULE,
		.name = "mtk_scp_demo",
		.of_match_table = mtk_scp_demo_of_match,
	},
};
module_platform_driver(mtk_scp_demo_driver);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("MediaTek SCP demo driver");
