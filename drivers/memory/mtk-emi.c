// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 * Author: Xi Chen <xixi.chen@mediatek.com>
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
#include <linux/of_address.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/time.h>
#include <linux/ktime.h>
#include <soc/mediatek/emi.h>

/* 67ms emi bw  */
#define EMI_BW_ARRAY_SIZE	67
#define EMI_BW_TIMER_INTERVAL	1000	/* unit: us */

struct mtk_emi_bw {
	struct device *dev;
	void __iomem *emi_cen_base;

	struct timer_list emi_bw_timer;
	struct timeval old_tv;
	unsigned long long	tm_interval;	/* unit: us */

	unsigned long long emi_bw_array[EMI_BW_ARRAY_SIZE];
	int emi_bw_cur_idx;
};

static unsigned long long emi_get_max_bw_in_last_array(struct device *dev,
	unsigned long long arr[], unsigned int size)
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

unsigned long long mtk_emi_get_max_bw(struct device *dev)
{
	struct mtk_emi_bw *emi;

	if (!dev)
		return 0;

	emi = dev_get_drvdata(dev);
	return emi_get_max_bw_in_last_array(dev,
		emi->emi_bw_array, ARRAY_SIZE(emi->emi_bw_array));
}
EXPORT_SYMBOL(mtk_emi_get_max_bw);

static void emi_update_bw_array(struct device *dev, unsigned int val)
{
	struct mtk_emi_bw *emi = dev_get_drvdata(dev);

	if (emi->emi_bw_cur_idx == EMI_BW_ARRAY_SIZE) {
		/* remove the first array element */
		memmove(emi->emi_bw_array, emi->emi_bw_array + 1,
			sizeof(unsigned long long) * (EMI_BW_ARRAY_SIZE - 1));
		emi->emi_bw_array[EMI_BW_ARRAY_SIZE - 1] = val;
	} else
		emi->emi_bw_array[emi->emi_bw_cur_idx++] = val;
}

static void emi_dump_bw_array(struct device *dev)
{
	int i = 0;
	const int unit = 10;
	struct mtk_emi_bw *emi = dev_get_drvdata(dev);

	while (i < EMI_BW_ARRAY_SIZE) {
		if (i != 0 && i % unit == 0)
			pr_info("\n");
		pr_info("0x%x ", emi->emi_bw_array[i]);

		++i;
	}

	pr_info("\n");
}

static void emi_counter_reset(struct device *dev)
{
	struct mtk_emi_bw *emi = dev_get_drvdata(dev);

	writel(EMI_BMEN_DEFAULT_VALUE, EMI_BMEN);
	writel(EMI_MSEL_DEFAULT_VALUE, EMI_MSEL);
	writel(EMI_MSEL2_DEFAULT_VALUE, EMI_MSEL2);
	writel(EMI_BMEN2_DEFAULT_VALUE, EMI_BMEN2);
	writel(EMI_BMRW0_DEFAULT_VALUE, EMI_BMRW0);
}

static void emi_counter_pause(struct device *dev)
{
	struct mtk_emi_bw *emi = dev_get_drvdata(dev);
	const unsigned int value = readl(EMI_BMEN);

	/* BW monitor */
	writel(value | BUS_MON_PAUSE, EMI_BMEN);
}

static void emi_counter_continue(struct device *dev)
{
	struct mtk_emi_bw *emi = dev_get_drvdata(dev);
	const unsigned int value = readl(EMI_BMEN);

	/* BW monitor */
	writel(value & (~BUS_MON_PAUSE), EMI_BMEN);
}

static void emi_counter_enable(struct device *dev, const unsigned int enable)
{
	unsigned int value, value_set;
	struct mtk_emi_bw *emi = dev_get_drvdata(dev);

	value = readl(EMI_BMEN);
	if (!enable) {	/* disable monitor circuit */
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

static ssize_t emi_show_max_bw(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	unsigned long long var, bw_cpu;
	unsigned int bw_gpu;
	struct mtk_emi_bw *emi = dev_get_drvdata(dev);

	if (!dev) {
		pr_warn("dev is null!!\n");
		return 0;
	}

	var = mtk_emi_get_max_bw(dev);
	bw_gpu = readl(EMI_BWVL_4TH) & 0x7f;
	bw_cpu = readl(EMI_WSCT3);

	return scnprintf(buf, PAGE_SIZE,
		"gpu_max_bw:%llu(0x%x) EMI_BWVL_4TH:0x%x, cpu:%llu(0x%x)\n",
		var, var, bw_gpu, bw_cpu, bw_cpu);
}

DEVICE_ATTR(bw,  0440, emi_show_max_bw, NULL);

static ssize_t emi_dump_bw(struct device *dev, struct device_attribute *attr,
			   char *buf)
{
	unsigned long long var;

	if (!dev) {
		pr_warn("dev is null!!\n");
		return 0;
	}

	emi_dump_bw_array(dev);
	var = mtk_emi_get_max_bw(dev);

	return scnprintf(buf, PAGE_SIZE,
		"\temi_max_bw:%llu(0x%x)\n", var, var);
}

DEVICE_ATTR(dump_bw,  0440, emi_dump_bw, NULL);

static int emi_bw_ms = 1;
module_param_named(bw_ms, emi_bw_ms, int, 0664);

static void emi_bw_timer_callback(struct timer_list *tm)
{
	struct timeval tv;
	unsigned long long val, cur_max;
	struct mtk_emi_bw *emi = container_of(tm, struct mtk_emi_bw, emi_bw_timer);

	do_gettimeofday(&tv);

	/* pasue emi monitor for get WACT value*/
	mtk_emi_mon_stop(emi->dev);

	val = readl(EMI_WSCT4);	/* GPU BW */
	val *= 8;

	cur_max = mtk_emi_get_max_bw(emi->dev);
	emi_update_bw_array(emi->dev, val);

	/* set mew timer expires and restart emi monitor */
	emi->old_tv = tv;
	emi->emi_bw_timer.expires = jiffies + msecs_to_jiffies(emi_bw_ms);

	add_timer(&(emi->emi_bw_timer));
	mtk_emi_mon_restart(emi->dev);
}

static int emi_probe(struct platform_device *pdev)
{
	struct mtk_emi_bw *emi;
	struct device *dev = &pdev->dev;
	struct device_node *np = pdev->dev.of_node;
	int ret;

	emi = devm_kzalloc(dev, sizeof(*emi), GFP_KERNEL);
	if (!emi)
		return -ENOMEM;

	emi->emi_cen_base = of_iomap(np, 0);
	if (!emi->emi_cen_base) {
		pr_err("iomap emi_cenbase fail:0x%x!\n", emi->emi_cen_base);
		return -EINVAL;
	}

	platform_set_drvdata(pdev, emi);
	emi->dev = dev;
	emi->tm_interval = EMI_BW_TIMER_INTERVAL;

	/* start emi bw monitor */
	mtk_emi_mon_start(dev);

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
	struct mtk_emi_bw *emi = dev_get_drvdata(dev);

	del_timer(&(emi->emi_bw_timer));
	device_remove_file(dev, &dev_attr_dump_bw);
	device_remove_file(dev, &dev_attr_bw);

	devm_kfree(dev, emi);
	return 0;
}


#ifdef CONFIG_OF
static const struct of_device_id emi_of_ids[] = {
	{.compatible = "mediatek,mt8183-emi",},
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
		pr_err("fail to register emi_bw_driver\n");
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

