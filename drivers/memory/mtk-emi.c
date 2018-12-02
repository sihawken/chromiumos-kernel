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
#include <linux/clk.h>
#include <linux/component.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/module.h>
#include <linux/cdev.h>
#include <linux/fs.h>
#include <linux/time.h>
#include <linux/timer.h>
#include <linux/mtk-emi.h>


/* 67ms emi bw  */
#define EMI_BW_ARRAY_SIZE	67

/* #define EMI_DEBUG */
#ifdef EMI_DEBUG
#define EMI_LOG(fmt, args...)	\
{	\
	if (emi_debug_flag)	\
		pr_info(fmt, ##args);	\
}
#else
#define EMI_LOG(fmt, args...)	pr_debug(fmt, ##args)
#endif

static int emi_debug_flag;

#define ARR_SIZE(arr)	(sizeof(arr) / sizeof(arr[0]))

#define MT8173_SMI_LARB_NR	6
#define MT8167_SMI_LARB_NR	3
#define MTK_SMI_LARB_NR_MAX	8
#define MT8173_MMU_EN	0xf00
#define MT8167_MMU_EN	0xfc0
#define MT8167_LARB0_OFF	0
#define MT8167_LARB1_OFF	8
#define MT8167_LARB2_OFF	21

/*****************************************************************************
 *  Macro Definiations
 *****************************************************************************/
/* #define USE_TIMER */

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

static struct emi_info_t emi_info;

static void __iomem *CEN_EMI_BASE;
static void __iomem *CHN_EMI_BASE[MAX_CH];
static void __iomem *EMI_MPU_BASE;

static struct timer_list emi_bw_timer;
static struct timeval old_tv;

static unsigned long long emi_bw_array[EMI_BW_ARRAY_SIZE];
static int emi_bw_cur_idx;
static int emi_bw_max_idx = ARR_SIZE(emi_bw_array);

static int emi_bw_ms = 1;

/*****************************************************************************
 *  Local Variables
 *****************************************************************************/
static char emi_init_done;
#ifdef USE_TIMER
static unsigned long long last_update_time;
#endif
static emi_update_cntr_cb emi_cntr_user_cb[NR_EMI_USER];

static unsigned int cur_mbw_blk;
static unsigned int cur_mbw_period;

/*****************************************************************************
 *  Global Variables
 *****************************************************************************/
struct emi_idx *emi_idx;
unsigned char dram_ch_num;

/*****************************************************************************
 *  Static Function
 *****************************************************************************/
unsigned long long emi_get_max_bw_in_last_array(unsigned long long arr[], unsigned int size)
{
	unsigned int i = 0;
	unsigned long long max = arr[0];

	while(i < size) {
		if(arr[i] > max)
			max = arr[i];
		++i;
	}
	return max;
}

unsigned long long emi_get_max_bw()
{
	return emi_get_max_bw_in_last_array(emi_bw_array, ARR_SIZE(emi_bw_array));
}
EXPORT_SYMBOL(emi_get_max_bw);

void emi_update_bw_array(unsigned int val)
{
	if(emi_bw_cur_idx == emi_bw_max_idx) {
		/* remove the first array element */
		memmove(&emi_bw_array[0], &emi_bw_array[1], sizeof(unsigned long long) * (emi_bw_max_idx - 1));
		emi_bw_array[emi_bw_max_idx - 1] = val;
	} else
		emi_bw_array[emi_bw_cur_idx++] = val;
}

static void emi_dump_bw_array()
{
	int i = 0;
	const int unit = 10;

	while(i < emi_bw_max_idx) {
		if(i != 0 && i % unit == 0)
			pr_info("\n");
		pr_info("0x%x ", emi_bw_array[i]);

		++i;
	}

	pr_info("\n");
}

static void emi_counter_reset(void)
{
    writel(EMI_BMEN_DEFAULT_VALUE, EMI_BMEN);
    writel(EMI_MSEL_DEFAULT_VALUE, EMI_MSEL);
    writel(EMI_MSEL2_DEFAULT_VALUE, EMI_MSEL2);
    writel(EMI_BMEN2_DEFAULT_VALUE, EMI_BMEN2);
    writel(EMI_BMRW0_DEFAULT_VALUE, EMI_BMRW0);
}

static void emi_counter_pause(void)
{
    const unsigned int value = readl(EMI_BMEN);

    /* BW monitor */
    writel(value | BUS_MON_PAUSE, EMI_BMEN);
}

static void emi_counter_continue(void)
{
    const unsigned int value = readl(EMI_BMEN);

    /* BW monitor */
    writel(value & (~BUS_MON_PAUSE), EMI_BMEN);
}

static void emi_counter_enable(const unsigned int enable)
{
    volatile unsigned int value, value_set;

    value = readl(EMI_BMEN);
    if (0 == enable) {	/* disable monitor circuit */
	//  bit3 =1	bit0 = 0-> clear
	value_set = (value) | (BUS_MON_IDLE);
	writel(value_set, EMI_BMEN);

	value_set = ((value) | (BUS_MON_IDLE)) & ~(BUS_MON_EN);
	writel(value_set, EMI_BMEN);

	value_set = ((value) & ~(BUS_MON_IDLE)) & ~(BUS_MON_EN);
	writel(value_set, EMI_BMEN);
    } else {		/* enable monitor circuit */
	//  bit3 =0	&   bit0=1
	value_set = (value & ~(BUS_MON_IDLE));
	writel(value_set, EMI_BMEN);

	value_set = (value & ~(BUS_MON_IDLE)) | (BUS_MON_EN);
	writel(value_set, EMI_BMEN);
    }
}

/*****************************************************************************
 *  APIs
 *****************************************************************************/
void emi_mon_start(void)
{
    emi_counter_enable(0);
    emi_counter_reset();
    emi_counter_enable(1);
}

void emi_mon_restart(void)
{
    emi_counter_continue();
    emi_counter_enable(0);
    emi_counter_reset();
    emi_counter_enable(1);
}

void emi_mon_stop(void)
{
    emi_counter_pause();
}

/* for QoS and power meter to check whether the BW monitor is occupied by someone(ex: MET) or not. */
bool emi_is_bwmon_available(void)
{
    if (emi_cntr_user_cb[EMI_USER_MET_EMI])
	return false;
    else
	return true;
}

unsigned int emi_get_data_rate(void)
{
#ifdef CFG_QOS_SUPPORT
    return (unsigned int)(get_cur_ddr_khz() / 1000);
#else
    return 1600;
#endif
}

void emi_register_cb(enum emi_user user, emi_update_cntr_cb fn)
{
    if (user >= NR_EMI_USER)
	return;

    emi_cntr_user_cb[user] = fn;
}

void emi_unregister_cb(enum emi_user user)
{
    if (user >= NR_EMI_USER)
	return;

    emi_cntr_user_cb[user] = (void *)0;

    if (user == EMI_USER_MET_EMI) {
	/* restore to default value after MET stop */
	emi_mon_start();
    }
}

static unsigned int bwvl_cpu, bwvl_gpu;
static unsigned int wact;
static unsigned int cur_diff_us;

unsigned int get_emi_bw(unsigned int bw_type)
{
    switch (bw_type) {
    case EMIBM_TOTAL:
	return (wact * 8 / cur_diff_us);
    case EMIBM_CPU:
	return (bwvl_cpu * EMI_BWVL_UNIT);
    case EMIBM_GPU:
	return (bwvl_gpu * EMI_BWVL_UNIT);
    default:
	return 0;
    }
}

static void get_emi_mbw(struct emi_idx *emi_mbw_idx)
{
    unsigned int i;

    emi_idx->bw_raw[EMIBM_TOTAL] = readl(EMI_WSCT);  /* All */
    emi_idx->bw_raw[EMIBM_TOTAL_W] = readl(EMI_WSCT2); /* Group 1 */
    emi_idx->bw_raw[EMIBM_CPU] = readl(EMI_WSCT3); /* Group 2 */
    emi_idx->bw_raw[EMIBM_GPU] = readl(EMI_WSCT4); /* Group 3 */

    /* Get Latency Trans. */
    for (i = 0; i < EMI_TTYPE_NUM; i++) {
	emi_idx->ttype[i] = readl(((EMI_TTYPE1) + (i) * 8));
    }

    /* BACT and BCNT */
    emi_idx->bact = readl(EMI_BACT);
    if (!(BC_OVERRUN & readl(EMI_BMEN)))
	emi_idx->bcnt = readl(EMI_BCNT);
    else
	emi_idx->bcnt = 0x0FFFFFFF;

    /* TACT */
    emi_idx->tact = readl(EMI_TACT);

    /* WACT */
    emi_idx->wact = readl(EMI_WACT);

    /* read idx which is not required for power model */
    if (emi_cntr_user_cb[EMI_USER_MET_EMI]) {
	/* BSCT */
	emi_idx->bsct = readl(EMI_BSCT);
	/* TSCT */
	emi_idx->tsct[0] = readl(EMI_TSCT);
	emi_idx->tsct[1] = readl(EMI_TSCT2);
	emi_idx->tsct[2] = readl(EMI_TSCT3);
	/* MDCT */
	emi_idx->mdct[0] = (readl(EMI_MDCT) >> 16) & 0x7;
	emi_idx->mdct[1] = (readl(EMI_MDCT_2ND) & 0x7);
    }
}

void emi_counter_read(void)
{
#ifdef USE_TIMER
    unsigned long long stop_time, diff_us = 0;
#endif
    unsigned char i;

    if (!emi_init_done)
	return;

    emi_mon_stop();

#ifdef USE_TIMER
    stop_time = ostimer_get_ns();
    if (stop_time > last_update_time)
	diff_us = (stop_time - last_update_time) / 1000;
#endif

    get_emi_mbw(emi_idx);

#ifdef USE_TIMER
    last_update_time = ostimer_get_ns();
#endif
    emi_mon_restart();

    /* update data rate */
    emi_idx->data_rate = emi_get_data_rate();

    if (emi_cntr_user_cb[EMI_USER_MET_EMI]) {
	/* read BW Limit */
	for (i = 0; i < EMI_BW_LIMIT_NUM; i++) {
	    emi_idx->bw_limit[i] = readl(EMI_ARBA + (i) * 8);
	}
	/* DRS_ST */
	for (i = 0; i < EMI_DRS_ST_NUM * 2; i++) {
	    if (i >= EMI_DRS_ST_NUM)
		emi_idx->drs_st[i] =
		    readl(EMI_CH1_DRS_ST2 + (i - EMI_DRS_ST_NUM) * 4);
	    else
		emi_idx->drs_st[i] = readl(EMI_CH0_DRS_ST2 + (i) * 4);
	}

	/* notify MET */
	emi_cntr_user_cb[EMI_USER_MET_EMI](emi_idx);
    }
}

static unsigned int get_dram_type(void)
{
	return emi_info.dram_type;
}

static unsigned int get_ch_num(void)
{
	return emi_info.ch_num;
}

static unsigned int get_rk_num(void)
{
	return emi_info.rk_num;
}

static unsigned int get_rank_size(unsigned int rank_index)
{
	if ((rank_index < emi_info.rk_num) && (rank_index < MAX_RK))
		return emi_info.rank_size[rank_index];

	return 0;
}

static void __iomem *mt_cen_emi_base_get(void)
{
	return CEN_EMI_BASE;
}

/* for legacy use */
#if 0
static void __iomem *mt_emi_base_get(void)
{
	return mt_cen_emi_base_get();
}
#endif

static void __iomem *mt_chn_emi_base_get(unsigned int channel_index)
{
	if (channel_index < MAX_CH)
		return CHN_EMI_BASE[channel_index];

	return NULL;
}

static void __iomem *mt_emi_mpu_base_get(void)
{
	return EMI_MPU_BASE;
}

static ssize_t emi_show_max_bw(struct device *dev, struct device_attribute *attr, char *buf)
{
	unsigned long long var, bw_cpu;
	unsigned int bw_gpu;

	if (!dev) {
		pr_warn("dev is null!!\n");
		return 0;
	}

	var = emi_get_max_bw();
	bw_gpu = readl(EMI_BWVL_4TH) & 0x7f;
	bw_cpu = readl(EMI_WSCT3);

	return scnprintf(buf, PAGE_SIZE, "gpu_max_bw:%llu(0x%x) EMI_BWVL_4TH:0x%x, cpu:%llu(0x%x)\n",
		var, var, bw_gpu, bw_cpu, bw_cpu);
}

static ssize_t emi_store_max_bw(struct device *dev, struct device_attribute *attr,
	const char *buf, size_t count)
{
	return count;
}
DEVICE_ATTR(bw,  0440, emi_show_max_bw, emi_store_max_bw);

static ssize_t emi_dump_bw(struct device *dev, struct device_attribute *attr, char *buf)
{
	unsigned long long var;

	if (!dev) {
		pr_warn("dev is null!!\n");
		return 0;
	}

	emi_dump_bw_array();
	var = emi_get_max_bw();

	return scnprintf(buf, PAGE_SIZE, "\temi_max_bw:%llu(0x%x)\n", var, var);
}

DEVICE_ATTR(dump_bw,  0440, emi_dump_bw, NULL);


module_param_named(bw_ms, emi_bw_ms, int, 0664);
module_param_named(emi_debug, emi_debug_flag, int, 0664);


void emi_bw_timer_callback(struct timer_list *tm)
{
	struct timeval tv;
	unsigned long long val, cur_max;

	do_gettimeofday(&tv);

	/* pasue emi monitor for get WACT value*/
	emi_mon_stop();

	/* val = readl(EMI_WACT); */	/* all bw */
	val = readl(EMI_WSCT4);	/* GPU BW */
	val *= 8;

	/* EMI_LOG("after %lds:%ldus bw:%llu(0x%x)\n", tv.tv_sec - old_tv.tv_sec, tv.tv_usec - old_tv.tv_usec, val, val); */
	cur_max = emi_get_max_bw();
	emi_update_bw_array(val);

	if (val > cur_max)
		EMI_LOG("new max GPU bw value:%llu(0x%x)\n", val, val);

	/* set mew timer expires and restart emi monitor */
	old_tv = tv;
	emi_bw_timer.expires = jiffies + msecs_to_jiffies(emi_bw_ms);

	add_timer(&emi_bw_timer);
	emi_mon_restart();
}

static int emi_probe(struct platform_device *pdev)
{
	struct resource *res;
	int i, ret;

	pr_info("[upstream EMI] module probe.\n");

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	CEN_EMI_BASE = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR(CEN_EMI_BASE)) {
		pr_err("[EMI] unable to map CEN_EMI_BASE\n");
		return -EINVAL;
	}

	res = platform_get_resource(pdev, IORESOURCE_MEM, 1);
	EMI_MPU_BASE = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR(EMI_MPU_BASE)) {
		pr_err("[EMI] unable to map EMI_MPU_BASE\n");
		return -EINVAL;
	}

	for (i = 0; i < MAX_CH; i++) {
		res = platform_get_resource(pdev, IORESOURCE_MEM, 2 + i);
		CHN_EMI_BASE[i] = devm_ioremap_resource(&pdev->dev, res);
		if (IS_ERR(CHN_EMI_BASE[i])) {
			pr_err("[EMI] unable to map CH%d_EMI_BASE\n", i);
			return -EINVAL;
		}
	}

	pr_info("[EMI] get CEN_EMI_BASE @ %p\n", mt_cen_emi_base_get());
	pr_info("[EMI] get EMI_MPU_BASE @ %p\n", mt_emi_mpu_base_get());
	for (i = 0; i < MAX_CH; i++)
		pr_info("[EMI] get CH%d_EMI_BASE @ %p\n",
			i, mt_chn_emi_base_get(i));

	/* start emi bw monitor */
	emi_mon_start();

	/* setup timer */
	timer_setup(&emi_bw_timer, NULL, 0);
	do_gettimeofday(&old_tv);

	emi_bw_timer.function = emi_bw_timer_callback;
	emi_bw_timer.expires = jiffies + msecs_to_jiffies(1);
	add_timer(&emi_bw_timer);

	/* debug node */
	ret = device_create_file(&pdev->dev, &dev_attr_bw);
	ret = device_create_file(&pdev->dev, &dev_attr_dump_bw);

	return 0;
}

static int emi_remove(struct platform_device *dev)
{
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
	char i;
	int ret;

	struct device_node *node;

	/* register EMI ctrl interface */
	ret = platform_driver_register(&emi_bw_driver);
	if (ret)
		pr_err("[EMI/BWL] fail to register emi_bw_driver\n");

	/* get EMI info from boot tags */
	node = of_find_compatible_node(NULL, NULL, "mediatek,emi");
	if (node) {
		ret = of_property_read_u32(node, "emi_info,dram_type", &(emi_info.dram_type));
		if (ret)
			pr_err("[EMI] fail to get dram_type\n");
		ret = of_property_read_u32(node, "emi_info,ch_num", &(emi_info.ch_num));
		if (ret)
			pr_err("[EMI] fail to get ch_num\n");
		ret = of_property_read_u32(node, "emi_info,rk_num", &(emi_info.rk_num));
		if (ret)
			pr_err("[EMI] fail to get rk_num\n");
		ret = of_property_read_u32_array(node, "emi_info,rank_size",
			emi_info.rank_size, MAX_RK);
		if (ret)
			pr_err("[EMI] fail to get rank_size\n");
	}

	pr_info("[upstream EMI] dram_type(%d)\n", get_dram_type());
	pr_info("[upstream EMI] ch_num(%d)\n", get_ch_num());
	pr_info("[upstream EMI] rk_num(%d)\n", get_rk_num());
	for (i = 0; i < get_rk_num(); i++)
		pr_info("[EMI] rank%d_size(0x%x)", i, get_rank_size(i));

	cur_mbw_blk = 0;
	cur_mbw_period = 0;

	emi_init_done = 1;

	return 0;
}

static void __exit emi_bw_exit(void)
{
}

postcore_initcall(emi_bw_init);
module_exit(emi_bw_exit);

