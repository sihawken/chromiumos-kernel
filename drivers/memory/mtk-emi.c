// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2015-2016 MediaTek Inc.
 * Author: Xi Chen <xixi.chen@mediatek.com>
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
#include <linux/cdev.h>
#include <linux/clk.h>
#include <linux/component.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/fs.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/time.h>
#include <linux/timer.h>
#include <soc/mediatek/emi.h>

/* 67ms emi bw  */
#define EMI_BW_ARRAY_SIZE	67

#define MT8173_SMI_LARB_NR	6
#define MT8167_SMI_LARB_NR	3
#define MTK_SMI_LARB_NR_MAX	8
#define MT8173_MMU_EN	0xf00
#define MT8167_MMU_EN	0xfc0
#define MT8167_LARB0_OFF	0
#define MT8167_LARB1_OFF	8
#define MT8167_LARB2_OFF	21

/*****************************************************************************
 *  Type Definitions
 *****************************************************************************/
enum DDRTYPE {
	TYPE_LPDDR3 = 1,
	TYPE_LPDDR4,
	TYPE_LPDDR4X
};

enum {
	EMI_BASE_IDX_EMI = 0,
	EMI_BASE_IDX_EMI_CH0,
	EMI_BASE_IDX_EMI_CH1,

	NR_EMI_BASE_IDX,
};

struct emi_base_addr {
	unsigned int phy_addr;
	unsigned int remap_addr;
};

struct mtk_emi {
	void __iomem *cen_emi_base;
	void __iomem *chn_emi_base[MAX_CH];
	void __iomem *emi_mpu_base;

	struct emi_info_t emi_info;

	struct timer_list emi_bw_timer;
	struct timeval old_tv;

	unsigned long long emi_bw_array[EMI_BW_ARRAY_SIZE];
	int emi_bw_cur_idx;
	int emi_bw_max_idx;
};

/* because timer can't pass argument, so add the global static struct device * for timer callback usage*/
static struct device *emi_dev;

unsigned long long emi_get_max_bw_in_last_array(struct device *dev, unsigned long long arr[], unsigned int size)
{
	unsigned int i = 0;
	unsigned long long max = arr[0];

	while (i < size) {
		if (arr[i] > max)
			max = arr[i];
		++i;
	}
	return max;
}

unsigned long long mtk_emi_get_max_bw(void)
{
	struct mtk_emi *emi;

	if (!emi_dev)
		return 0;

	emi = dev_get_drvdata(emi_dev);
	return emi_get_max_bw_in_last_array(emi_dev, emi->emi_bw_array, ARRAY_SIZE(emi->emi_bw_array));
}
EXPORT_SYMBOL(mtk_emi_get_max_bw);

void emi_update_bw_array(struct device *dev, unsigned int val)
{
	struct mtk_emi *emi = dev_get_drvdata(emi_dev);

	if (emi->emi_bw_cur_idx == emi->emi_bw_max_idx) {
		/* remove the first array element */
		memmove(emi->emi_bw_array, emi->emi_bw_array + 1,
			sizeof(unsigned long long) * (emi->emi_bw_max_idx - 1));
		emi->emi_bw_array[emi->emi_bw_max_idx - 1] = val;
	} else
		emi->emi_bw_array[emi->emi_bw_cur_idx++] = val;
}

static void emi_dump_bw_array(struct device *dev)
{
	int i = 0;
	const int unit = 10;
	struct mtk_emi *emi = dev_get_drvdata(emi_dev);

	while (i < emi->emi_bw_max_idx) {
		if (i != 0 && i % unit == 0)
			pr_info("\n");
		pr_info("0x%x ", emi->emi_bw_array[i]);

		++i;
	}

	pr_info("\n");
}

static void emi_counter_reset(struct device *dev)
{
	struct mtk_emi *emi = dev_get_drvdata(dev);

	writel(EMI_BMEN_DEFAULT_VALUE, EMI_BMEN);
	writel(EMI_MSEL_DEFAULT_VALUE, EMI_MSEL);
	writel(EMI_MSEL2_DEFAULT_VALUE, EMI_MSEL2);
	writel(EMI_BMEN2_DEFAULT_VALUE, EMI_BMEN2);
	writel(EMI_BMRW0_DEFAULT_VALUE, EMI_BMRW0);
}

static void emi_counter_pause(struct device *dev)
{
	struct mtk_emi *emi = dev_get_drvdata(dev);
	const unsigned int value = readl(EMI_BMEN);

	/* BW monitor */
	writel(value | BUS_MON_PAUSE, EMI_BMEN);
}

static void emi_counter_continue(struct device *dev)
{
	struct mtk_emi *emi = dev_get_drvdata(dev);
	const unsigned int value = readl(EMI_BMEN);

	/* BW monitor */
	writel(value & (~BUS_MON_PAUSE), EMI_BMEN);
}

static void emi_counter_enable(struct device *dev, const unsigned int enable)
{
	unsigned int value, value_set;
	struct mtk_emi *emi = dev_get_drvdata(dev);

	value = readl(EMI_BMEN);
	if (enable == 0) {	/* disable monitor circuit */
		/*  bit3 =1	bit0 = 0-> clear */
		value_set = (value) | (BUS_MON_IDLE);
		writel(value_set, EMI_BMEN);

		value_set = ((value) | (BUS_MON_IDLE)) & ~(BUS_MON_EN);
		writel(value_set, EMI_BMEN);

		value_set = ((value) & ~(BUS_MON_IDLE)) & ~(BUS_MON_EN);
		writel(value_set, EMI_BMEN);
	} else {		/* enable monitor circuit */
		/*  bit3 =0	&   bit0=1 */
		value_set = (value & ~(BUS_MON_IDLE));
		writel(value_set, EMI_BMEN);

		value_set = (value & ~(BUS_MON_IDLE)) | (BUS_MON_EN);
		writel(value_set, EMI_BMEN);
	}
}

/*****************************************************************************
 *  APIs
 *****************************************************************************/
static void mtk_emi_mon_start(struct device *dev)
{
	emi_counter_enable(dev, 0);
	emi_counter_reset(dev);
	emi_counter_enable(dev, 1);
}

static void mtk_emi_mon_restart(struct device *dev)
{
	emi_counter_continue(dev);
	emi_counter_enable(dev, 0);
	emi_counter_reset(dev);
	emi_counter_enable(dev, 1);
}

static void mtk_emi_mon_stop(struct device *dev)
{
	emi_counter_pause(dev);
}

static void __iomem *mt_cen_emi_base_get(struct device *dev)
{
	struct mtk_emi *emi = dev_get_drvdata(dev);

	return emi->cen_emi_base;
}

static void __iomem *mt_chn_emi_base_get(struct device *dev, unsigned int channel_index)
{
	struct mtk_emi *emi = dev_get_drvdata(dev);

	if (channel_index < MAX_CH)
		return emi->chn_emi_base[channel_index];

	return NULL;
}

static void __iomem *mt_emi_mpu_base_get(struct device *dev)
{
	struct mtk_emi *emi = dev_get_drvdata(dev);

	return emi->emi_mpu_base;
}

static ssize_t emi_show_max_bw(struct device *dev, struct device_attribute *attr, char *buf)
{
	unsigned long long var, bw_cpu;
	unsigned int bw_gpu;
	struct mtk_emi *emi = dev_get_drvdata(dev);

	if (!dev) {
		pr_warn("dev is null!!\n");
		return 0;
	}

	var = mtk_emi_get_max_bw();
	bw_gpu = readl(EMI_BWVL_4TH) & 0x7f;
	bw_cpu = readl(EMI_WSCT3);

	return scnprintf(buf, PAGE_SIZE, "gpu_max_bw:%llu(0x%x) EMI_BWVL_4TH:0x%x, cpu:%llu(0x%x)\n",
		var, var, bw_gpu, bw_cpu, bw_cpu);
}

DEVICE_ATTR(bw,  0440, emi_show_max_bw, NULL);

static ssize_t emi_dump_bw(struct device *dev, struct device_attribute *attr, char *buf)
{
	unsigned long long var;

	if (!dev) {
		pr_warn("dev is null!!\n");
		return 0;
	}

	emi_dump_bw_array(dev);
	var = mtk_emi_get_max_bw();

	return scnprintf(buf, PAGE_SIZE, "\temi_max_bw:%llu(0x%x)\n", var, var);
}

DEVICE_ATTR(dump_bw,  0440, emi_dump_bw, NULL);

static int emi_bw_ms = 1;
module_param_named(bw_ms, emi_bw_ms, int, 0664);

void emi_bw_timer_callback(struct timer_list *tm)
{
	struct timeval tv;
	unsigned long long val, cur_max;
	struct mtk_emi *emi = dev_get_drvdata(emi_dev);

	do_gettimeofday(&tv);

	/* pasue emi monitor for get WACT value*/
	mtk_emi_mon_stop(emi_dev);

	/* val = readl(EMI_WACT); */	/* all bw */
	val = readl(EMI_WSCT4);	/* GPU BW */
	val *= 8;

	cur_max = mtk_emi_get_max_bw();
	emi_update_bw_array(emi_dev, val);

	/* set mew timer expires and restart emi monitor */
	emi->old_tv = tv;
	emi->emi_bw_timer.expires = jiffies + msecs_to_jiffies(emi_bw_ms);

	add_timer(&(emi->emi_bw_timer));
	mtk_emi_mon_restart(emi_dev);
}

static int emi_probe(struct platform_device *pdev)
{
	struct mtk_emi *emi;
	struct resource *res;
	struct device *dev = &pdev->dev;
	struct device_node *node;
	int i, ret;

	pr_info("[upstream EMI] probe.\n");

	emi = devm_kzalloc(dev, sizeof(*emi), GFP_KERNEL);
	if (!emi)
		return -ENOMEM;

	/* get EMI info from boot tags */
	node = of_find_compatible_node(NULL, NULL, "mediatek,emi");
	if (node) {
		ret = of_property_read_u32(node, "emi_info,dram_type", &(emi->emi_info.dram_type));
		if (ret)
			pr_err("[EMI] fail to get dram_type\n");
		ret = of_property_read_u32(node, "emi_info,ch_num", &(emi->emi_info.ch_num));
		if (ret)
			pr_err("[EMI] fail to get ch_num\n");
		ret = of_property_read_u32(node, "emi_info,rk_num", &(emi->emi_info.rk_num));
		if (ret)
			pr_err("[EMI] fail to get rk_num\n");
		ret = of_property_read_u32_array(node, "emi_info,rank_size",
			emi->emi_info.rank_size, MAX_RK);
		if (ret)
			pr_err("[EMI] fail to get rank_size\n");
	}

	pr_info("[upstream EMI] dram_type(%d), ch_num(%d), rk_num(%d)\n",
		emi->emi_info.dram_type, emi->emi_info.ch_num, emi->emi_info.rk_num);

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	emi->cen_emi_base = devm_ioremap_resource(dev, res);
	if (IS_ERR(emi->cen_emi_base)) {
		pr_err("[EMI] unable to map cen_emi_base\n");
		devm_kfree(dev, emi);
		return -EINVAL;
	}

	res = platform_get_resource(pdev, IORESOURCE_MEM, 1);
	emi->emi_mpu_base = devm_ioremap_resource(dev, res);
	if (IS_ERR(emi->emi_mpu_base)) {
		pr_err("[EMI] unable to map emi_mpu_base\n");
		devm_kfree(dev, emi);
		return -EINVAL;
	}

	for (i = 0; i < MAX_CH; i++) {
		res = platform_get_resource(pdev, IORESOURCE_MEM, 2 + i);
		emi->chn_emi_base[i] = devm_ioremap_resource(dev, res);
		if (IS_ERR(emi->chn_emi_base[i])) {
			pr_err("[EMI] unable to map ch%d_emi_base\n", i);
			devm_kfree(dev, emi);
			return -EINVAL;
		}
	}

	pr_info("[EMI] get cen_emi_base @ %p\n", mt_cen_emi_base_get(dev));
	pr_info("[EMI] get emi_mpu_base @ %p\n", mt_emi_mpu_base_get(dev));
	for (i = 0; i < MAX_CH; i++)
		pr_info("[EMI] get ch%d_emi_base @ %p\n",
			i, mt_chn_emi_base_get(dev, i));
	platform_set_drvdata(pdev, emi);

	emi_dev = dev;
	/* start emi bw monitor */
	mtk_emi_mon_start(dev);

	emi->emi_bw_max_idx = ARRAY_SIZE(emi->emi_bw_array);
	/* setup timer */
	timer_setup(&(emi->emi_bw_timer), NULL, 0);
	do_gettimeofday(&(emi->old_tv));

	emi->emi_bw_timer.function = emi_bw_timer_callback;
	emi->emi_bw_timer.expires = jiffies + msecs_to_jiffies(1);
	add_timer(&(emi->emi_bw_timer));

	/* debug node */
	ret = device_create_file(dev, &dev_attr_bw);
	if (ret) {
		dev_err(dev, "create bw file failed!\n");
		goto err_create_attr_bw;
	}
	ret = device_create_file(dev, &dev_attr_dump_bw);
	if (ret) {
		dev_err(dev, "create dump_bw file failed!\n");
		goto err_create_attr_dump_bw;
	}

	return 0;

err_create_attr_dump_bw:
	del_timer(&(emi->emi_bw_timer));
	device_remove_file(dev, &dev_attr_bw);
err_create_attr_bw:
	devm_kfree(dev, emi);
	return -ENOMEM;
}

static int emi_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mtk_emi *emi = dev_get_drvdata(dev);

	del_timer(&(emi->emi_bw_timer));
	device_remove_file(dev, &dev_attr_dump_bw);
	device_remove_file(dev, &dev_attr_bw);

	devm_kfree(dev, emi);
	return 0;
}


#ifdef CONFIG_OF
static const struct of_device_id emi_of_ids[] = {
	{.compatible = "mediatek,emi",},
	{}
};
#endif

static struct platform_driver emi_bw_driver = {
	.probe = emi_probe,
	.remove = emi_remove,
	.driver = {
		.name = "emi_bw",
		.owner = THIS_MODULE,
		.pm = NULL,
#ifdef CONFIG_OF
		.of_match_table = emi_of_ids,
#endif
	},
};


static int __init emi_bw_init(void)
{
	int ret;

	/* register EMI ctrl interface */
	ret = platform_driver_register(&emi_bw_driver);
	if (ret) {
		pr_err("[EMI/BWL] fail to register emi_bw_driver\n");
		return -ENODEV;
	}

	return 0;
}

static void __exit emi_bw_exit(void)
{
	platform_driver_unregister(&emi_bw_driver);
}

postcore_initcall(emi_bw_init);
module_exit(emi_bw_exit);

