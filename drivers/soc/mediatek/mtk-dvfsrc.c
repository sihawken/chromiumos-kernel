// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2018 MediaTek Inc.
 */
#include <linux/arm-smccc.h>
#include <linux/clk.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/module.h>
#include <linux/notifier.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <soc/mediatek/mtk_dvfsrc.h>
#include <soc/mediatek/mtk_sip.h>
#include <dt-bindings/power/mt8183-power.h>
#include <dt-bindings/soc/mtk,dvfsrc.h>
#include "mtk-scpsys.h"

#define DVFSRC_IDLE     0x00
#define DVFSRC_GET_TARGET_LEVEL(x)  (((x) >> 0) & 0x0000ffff)
#define DVFSRC_GET_CURRENT_LEVEL(x) (((x) >> 16) & 0x0000ffff)
#define kbps_to_mbps(x) (x / 1000)

#define MT8183_DVFSRC_OPP_LP4   0
#define MT8183_DVFSRC_OPP_LP4X  1
#define MT8183_DVFSRC_OPP_LP3   2

#define POLL_TIMEOUT        1000
#define STARTUP_TIME        1
#define DVFS_DEBUG

struct dvfsrc_opp {
	u32 vcore_opp;
	u32 dram_opp;
};

struct dvfsrc_domain {
	u32 id;
	u32 state;
};

struct mtk_dvfsrc;
struct dvfsrc_soc_data {
	const int *regs;
	u32 num_opp;
	u32 num_domains;
	const struct dvfsrc_opp **opps;
	struct dvfsrc_domain *domains;
	int (*get_target_level)(struct mtk_dvfsrc *dvfsrc);
	int (*get_current_level)(struct mtk_dvfsrc *dvfsrc);
	u32 (*get_vcore_level)(struct mtk_dvfsrc *dvfsrc);
	void (*set_dram_bw)(struct mtk_dvfsrc *dvfsrc, u64 bw);
	void (*set_opp_level)(struct mtk_dvfsrc *dvfsrc, u32 level);
	void (*set_vcore_level)(struct mtk_dvfsrc *dvfsrc, u32 level);
	int (*wait_for_opp_level)(struct mtk_dvfsrc *dvfsrc, u32 level);
};

struct mtk_dvfsrc {
	struct device *dev;
	struct clk *clk_dvfsrc;
	const struct dvfsrc_soc_data *dvd;
	int dram_type;
	void __iomem *regs;
	struct mutex lock;
	struct notifier_block scpsys_notifier;
};

static u32 dvfsrc_read(struct mtk_dvfsrc *dvfs, u32 offset)
{
	return readl(dvfs->regs + dvfs->dvd->regs[offset]);
}

static void dvfsrc_write(struct mtk_dvfsrc *dvfs, u32 offset, u32 val)
{
	writel(val, dvfs->regs + dvfs->dvd->regs[offset]);
}

#ifndef DVFS_DEBUG
enum dvfsrc_regs {
	DVFSRC_SW_REQ,
	DVFSRC_SW_REQ2,
	DVFSRC_LEVEL,
	DVFSRC_SW_BW,
	DVFSRC_LAST,
};

static const int mt8183_regs[] = {
	[DVFSRC_SW_REQ] =	0x4,
	[DVFSRC_SW_REQ2] =	0x8,
	[DVFSRC_LEVEL] =	0xDC,
	[DVFSRC_SW_BW] =	0x160,
	[DVFSRC_LAST] =		0x308,
};
#else
enum dvfsrc_regs {
	DVFSRC_BASIC_CONTROL,
	DVFSRC_SW_REQ,
	DVFSRC_SW_REQ2,
	DVFSRC_EMI_REQUEST,
	DVFSRC_EMI_REQUEST2,
	DVFSRC_EMI_REQUEST3,
	DVFSRC_EMI_QOS0,
	DVFSRC_EMI_QOS1,
	DVFSRC_EMI_QOS2,
	DVFSRC_EMI_MD2SPM0,
	DVFSRC_EMI_MD2SPM1,
	DVFSRC_VCORE_REQUEST,
	DVFSRC_VCORE_REQUEST2,
	DVFSRC_VCORE_MD2SPM0,
	DVFSRC_INT,
	DVFSRC_INT_EN,
	DVFSRC_INT_CLR,
	DVFSRC_TIMEOUT_NEXTREQ,
	DVFSRC_LEVEL,
	DVFSRC_SW_BW,
	DVFSRC_QOS_EN,
	DVFSRC_FORCE,
	DVFSRC_LAST,
};

static int mt8183_regs[] = {
	[DVFSRC_BASIC_CONTROL] =	0x0,
	[DVFSRC_SW_REQ] =		0x4,
	[DVFSRC_SW_REQ2] =		0x8,
	[DVFSRC_EMI_REQUEST] =		0xC,
	[DVFSRC_EMI_REQUEST2] =		0x10,
	[DVFSRC_EMI_REQUEST3] =		0x14,
	[DVFSRC_EMI_QOS0] =		0x24,
	[DVFSRC_EMI_QOS1] =		0x28,
	[DVFSRC_EMI_QOS2] =		0x2C,
	[DVFSRC_EMI_MD2SPM0] =		0x30,
	[DVFSRC_EMI_MD2SPM1] =		0x34,
	[DVFSRC_VCORE_REQUEST] =	0x48,
	[DVFSRC_VCORE_REQUEST2] =	0x4C,
	[DVFSRC_VCORE_MD2SPM0] =	0x68,
	[DVFSRC_INT] =			0x98,
	[DVFSRC_INT_EN] =		0x9C,
	[DVFSRC_INT_CLR] =		0xA0,
	[DVFSRC_TIMEOUT_NEXTREQ] =	0xD8,
	[DVFSRC_LEVEL] =		0xDC,
	[DVFSRC_SW_BW] =		0x160,
	[DVFSRC_QOS_EN] =		0x180,
	[DVFSRC_FORCE] =		0x300,
	[DVFSRC_LAST] =		0x308,
};
#endif

static const struct dvfsrc_opp *get_current_opp(struct mtk_dvfsrc *dvfsrc)
{
	int level;

	level = dvfsrc->dvd->get_current_level(dvfsrc);
	return &dvfsrc->dvd->opps[dvfsrc->dram_type][level];
}

static int dvfsrc_is_idle(struct mtk_dvfsrc *dvfsrc)
{
	if (!dvfsrc->dvd->get_target_level)
		return true;

	return dvfsrc->dvd->get_target_level(dvfsrc);
}

static int mt8183_wait_for_opp_level(struct mtk_dvfsrc *dvfsrc, u32 level)
{
	const struct dvfsrc_opp *target, *curr;
	int ret;

	target = &dvfsrc->dvd->opps[dvfsrc->dram_type][level];
	ret = readx_poll_timeout(get_current_opp, dvfsrc, curr,
				 curr->dram_opp >= target->dram_opp &&
				 curr->vcore_opp >= target->vcore_opp,
				 STARTUP_TIME, POLL_TIMEOUT);
	if (ret < 0) {
		dev_warn(dvfsrc->dev,
			"timeout, target: %u, dram: %d, vcore: %d\n",
			level, curr->dram_opp, curr->vcore_opp);
		return ret;
	}

	return 0;
}

static int mt8183_get_target_level(struct mtk_dvfsrc *dvfsrc)
{
	return DVFSRC_GET_TARGET_LEVEL(dvfsrc_read(dvfsrc, DVFSRC_LEVEL));
}

static int mt8183_get_current_level(struct mtk_dvfsrc *dvfsrc)
{
	int level;

	/* HW level 0 is begin from 0x10000 */
	level = DVFSRC_GET_CURRENT_LEVEL(dvfsrc_read(dvfsrc, DVFSRC_LEVEL));
	/* Array index start from 0 */
	return ffs(level) - 1;
}

static u32 mt8183_get_vcore_level(struct mtk_dvfsrc *dvfsrc)
{
	return (dvfsrc_read(dvfsrc, DVFSRC_SW_REQ2) >> 2) & 0x3;
}

static void mt8183_set_dram_bw(struct mtk_dvfsrc *dvfsrc, u64 bw)
{
	dvfsrc_write(dvfsrc, DVFSRC_SW_BW, kbps_to_mbps(bw) / 100);
}

static void mt8183_set_opp_level(struct mtk_dvfsrc *dvfsrc, u32 level)
{
	int vcore_opp, dram_opp;
	const struct dvfsrc_opp *opp;

	/* translate pstate to dvfsrc level, and set it to DVFSRC HW */
	opp = &dvfsrc->dvd->opps[dvfsrc->dram_type][level];
	vcore_opp = opp->vcore_opp;
	dram_opp = opp->dram_opp;

	dev_dbg(dvfsrc->dev, "vcore_opp: %d, dram_opp: %d\n",
		vcore_opp, dram_opp);
	dvfsrc_write(dvfsrc, DVFSRC_SW_REQ, dram_opp | vcore_opp << 2);
}

static void mt8183_set_vcore_level(struct mtk_dvfsrc *dvfsrc, u32 level)
{
	dvfsrc_write(dvfsrc, DVFSRC_SW_REQ2, level << 2);
}

#ifdef DVFS_DEBUG
static void get_dvfsrc_reg(struct mtk_dvfsrc *dvfsrc, char *p)
{
	char *buff_end = p + PAGE_SIZE;
	int level;
	const struct dvfsrc_opp *opp;

	p += snprintf(p, buff_end - p, "%-24s: 0x%x\n",
			"DVFSRC_SW_REQ2",
			dvfsrc_read(dvfsrc, DVFSRC_SW_REQ2));
	p += snprintf(p, buff_end - p, "%-24s: 0x%x\n",
			"DVFSRC_FORCE",
			dvfsrc_read(dvfsrc, DVFSRC_FORCE));
	p += snprintf(p, buff_end - p, "%-24s: 0x%x\n",
			"DVFSRC_VCORE_REQUEST",
			dvfsrc_read(dvfsrc, DVFSRC_VCORE_REQUEST));
	p += snprintf(p, buff_end - p, "%-24s: 0x%x\n",
			"DVFSRC_VCORE_REQUEST2",
			dvfsrc_read(dvfsrc, DVFSRC_VCORE_REQUEST2));
	p += snprintf(p, buff_end - p, "%-24s: 0x%x\n",
			"DVFSRC_EMI_REQUEST",
			dvfsrc_read(dvfsrc, DVFSRC_EMI_REQUEST));
	p += snprintf(p, buff_end - p, "%-24s: 0x%x\n",
			"DVFSRC_EMI_REQUEST2",
			dvfsrc_read(dvfsrc, DVFSRC_EMI_REQUEST2));
	p += snprintf(p, buff_end - p, "%-24s: 0x%x\n",
			"DVFSRC_EMI_REQUEST3",
			dvfsrc_read(dvfsrc, DVFSRC_EMI_REQUEST3));
	p += snprintf(p, buff_end - p, "%-24s: %3d (100MB/s)\n",
			"DVFSRC_EMI_QOS0 THRES",
			dvfsrc_read(dvfsrc, DVFSRC_EMI_QOS0));
	p += snprintf(p, buff_end - p, "%-24s: %3d (100MB/s)\n",
			"DVFSRC_EMI_QOS1 THRES",
			dvfsrc_read(dvfsrc, DVFSRC_EMI_QOS1));
	p += snprintf(p, buff_end - p, "%-24s: %3d (100MB/s)\n",
			"DVFSRC_SW_BW (Test)",
			dvfsrc_read(dvfsrc, DVFSRC_SW_BW));
	level = dvfsrc->dvd->get_current_level(dvfsrc);
	p += snprintf(p, buff_end - p, "%-24s: 0x%x\n",
			"DVFSRC_LEVEL",
			dvfsrc_read(dvfsrc, DVFSRC_LEVEL));
	p += snprintf(p, buff_end - p, "%-24s: 0x%x\n",
			"DVFSRC_SW_REQ",
			dvfsrc_read(dvfsrc, DVFSRC_SW_REQ));
	p += snprintf(p, buff_end - p, "get_current_level: %d,\t", level);
	opp = &dvfsrc->dvd->opps[dvfsrc->dram_type][level];
	p += snprintf(p, buff_end - p, "vcore_opp: %d, dram_opp: %d\n",
		      opp->vcore_opp, opp->dram_opp);
}

static ssize_t dvfsrc_opp_show(struct device *dev,
			       struct device_attribute *attr,
			       char *buf)
{
	struct mtk_dvfsrc *dvfsrc = dev_get_drvdata(dev);
	char *p = buf;

	if (!dvfsrc)
		return sprintf(buf, "Failed to access dvfsrc\n");

	get_dvfsrc_reg(dvfsrc, p);

	return p - buf;
}

static ssize_t dvfsrc_opp_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)
{
	unsigned int level;
	int err;

	err = kstrtou32(buf, 10, &level);
	if (err < 0) {
		dev_err(dev, "Error reading user input %s %d\n", buf, err);
		return err;
	}

	if (level > 3) {
		dev_err(dev, "Inpute outside of valid range %d\n", level);
		return -EINVAL;
	}

	mtk_dvfsrc_send_request(dev, MTK_DVFSRC_CMD_OPP_REQUEST, level);
	return count;
}

static DEVICE_ATTR(dvfsrc_opp, S_IWUSR | S_IRUGO | S_IROTH, dvfsrc_opp_show,
		   dvfsrc_opp_store);
#endif

void mtk_dvfsrc_send_request(const struct device *dev, u32 cmd, u64 data)
{
	int ret, state;
	struct mtk_dvfsrc *dvfsrc = dev_get_drvdata(dev);
#ifdef DVFS_DEBUG
	char buf[1024];
#endif
	dev_dbg(dvfsrc->dev, "cmd: %d, data: %llu\n", cmd, data);

	mutex_lock(&dvfsrc->lock);

	switch (cmd) {
	case MTK_DVFSRC_CMD_BW_REQUEST:
		dvfsrc->dvd->set_dram_bw(dvfsrc, data);
		goto out;
	case MTK_DVFSRC_CMD_OPP_REQUEST:
		dvfsrc->dvd->set_opp_level(dvfsrc, data);
		break;
	case MTK_DVFSRC_CMD_VCORE_REQUEST:
		dvfsrc->dvd->set_vcore_level(dvfsrc, data);
		break;
	default:
		dev_err(dvfsrc->dev, "unknown command: %d\n", cmd);
		break;
	}

	/* DVFSRC need to wait at least 2T(~196ns) to handle request
	 * after recieving command
	 */
	udelay(STARTUP_TIME);

	ret = readx_poll_timeout(dvfsrc_is_idle, dvfsrc,
				 state, state == DVFSRC_IDLE,
				 STARTUP_TIME, POLL_TIMEOUT);

	if (ret < 0) {
		dev_warn(dvfsrc->dev,
			"%d: idle timeout, data: %llu, last: %d -> %d\n",
			cmd, data,
			dvfsrc->dvd->get_current_level(dvfsrc),
			dvfsrc->dvd->get_target_level(dvfsrc));
		goto out;
	}

	dvfsrc->dvd->wait_for_opp_level(dvfsrc, data);
#ifdef DVFS_DEBUG
	dev_err(dvfsrc->dev, "cmd: %d, data: %llu\n", cmd, data);
	memset(buf, '\0', sizeof(buf));
	get_dvfsrc_reg(dvfsrc, buf);
	dev_err(dvfsrc->dev, "%s\n", buf);
#endif
out:
	mutex_unlock(&dvfsrc->lock);
}
EXPORT_SYMBOL(mtk_dvfsrc_send_request);

int mtk_dvfsrc_query_info(const struct device *dev, u32 cmd, int *data)
{
	struct mtk_dvfsrc *dvfsrc = dev_get_drvdata(dev);

	switch (cmd) {
	case MTK_DVFSRC_CMD_VCORE_QUERY:
		*data = dvfsrc->dvd->get_vcore_level(dvfsrc);
		break;
	default:
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL(mtk_dvfsrc_query_info);

static int dvfsrc_set_performance(struct notifier_block *b,
				  unsigned long pstate, void *v)
{
	bool match = false;
	int i;
	struct mtk_dvfsrc *dvfsrc;
	struct scp_event_data *sc = v;
	struct dvfsrc_domain *d;
	u32 highest;

	if (sc->event_type != MTK_SCPSYS_PSTATE)
		return 0;

	dvfsrc = container_of(b, struct mtk_dvfsrc, scpsys_notifier);

	d = dvfsrc->dvd->domains;

	if (pstate > dvfsrc->dvd->num_opp) {
		dev_err(dvfsrc->dev, "pstate out of range = %ld\n", pstate);
		return 0;
	}

	for (i = 0, highest = 0; i < dvfsrc->dvd->num_domains; i++, d++) {
		if (sc->domain_id == d->id) {
			d->state = pstate;
			match = true;
		}
		highest = max(highest, d->state);
	}

	if (!match)
		return 0;

	/* pstat start from level 1, array index start from 0 */
	mtk_dvfsrc_send_request(dvfsrc->dev, MTK_DVFSRC_CMD_OPP_REQUEST,
				highest - 1);

	return 0;
}

static void pstate_notifier_register(struct mtk_dvfsrc *dvfsrc)
{
	dvfsrc->scpsys_notifier.notifier_call = dvfsrc_set_performance;
	register_scpsys_notifier(&dvfsrc->scpsys_notifier);
}

static int mtk_dvfsrc_probe(struct platform_device *pdev)
{
	struct arm_smccc_res ares;
	struct resource *res;
	struct mtk_dvfsrc *dvfsrc;
	int ret;

	dvfsrc = devm_kzalloc(&pdev->dev, sizeof(*dvfsrc), GFP_KERNEL);
	if (!dvfsrc)
		return -ENOMEM;

	dvfsrc->dvd = of_device_get_match_data(&pdev->dev);
	dvfsrc->dev = &pdev->dev;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	dvfsrc->regs = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR(dvfsrc->regs))
		return PTR_ERR(dvfsrc->regs);

	dvfsrc->clk_dvfsrc = devm_clk_get(dvfsrc->dev, "dvfsrc");
	if (IS_ERR(dvfsrc->clk_dvfsrc)) {
		dev_err(dvfsrc->dev, "failed to get clock: %ld\n",
			PTR_ERR(dvfsrc->clk_dvfsrc));
		return PTR_ERR(dvfsrc->clk_dvfsrc);
	}

	ret = clk_prepare_enable(dvfsrc->clk_dvfsrc);
	if (ret)
		return ret;

	mutex_init(&dvfsrc->lock);

	arm_smccc_smc(MTK_SIP_SPM, MTK_SIP_SPM_DVFSRC_INIT, 0, 0, 0, 0, 0, 0,
		      &ares);

	if (!ares.a0) {
		dvfsrc->dram_type = ares.a1;
		dev_info(dvfsrc->dev, "dram_type: %d\n", dvfsrc->dram_type);
	} else {
		dev_err(dvfsrc->dev, "init fails: %lu\n", ares.a0);
		clk_disable_unprepare(dvfsrc->clk_dvfsrc);
		return ares.a0;
	}

	platform_set_drvdata(pdev, dvfsrc);
	pstate_notifier_register(dvfsrc);
#ifdef DVFS_DEBUG
	ret = device_create_file(dvfsrc->dev, &dev_attr_dvfsrc_opp);
	if (ret < 0)
		return ret;
#endif
	return devm_of_platform_populate(&pdev->dev);
}

static const struct dvfsrc_opp dvfsrc_opp_mt8183_lp4[] = {
	{0, 0}, {0, 1}, {0, 2}, {1, 2},
};

static const struct dvfsrc_opp dvfsrc_opp_mt8183_lp3[] = {
	{0, 0}, {0, 1}, {1, 1}, {1, 2},
};

static const struct dvfsrc_opp *dvfsrc_opp_mt8183[] = {
	[MT8183_DVFSRC_OPP_LP4] = dvfsrc_opp_mt8183_lp4,
	[MT8183_DVFSRC_OPP_LP4X] = dvfsrc_opp_mt8183_lp3,
	[MT8183_DVFSRC_OPP_LP3] = dvfsrc_opp_mt8183_lp3,
};

static struct dvfsrc_domain dvfsrc_domains_mt8183[] = {
	{ MT8183_POWER_DOMAIN_MFG_ASYNC, 0 },
	{ MT8183_POWER_DOMAIN_MFG, 0 },
	{ MT8183_POWER_DOMAIN_CAM, 0 },
	{ MT8183_POWER_DOMAIN_DISP, 0 },
	{ MT8183_POWER_DOMAIN_ISP, 0 },
	{ MT8183_POWER_DOMAIN_VDEC, 0 },
	{ MT8183_POWER_DOMAIN_VENC, 0 },
};

static const struct dvfsrc_soc_data mt8183_data = {
	.opps = dvfsrc_opp_mt8183,
	.num_opp = ARRAY_SIZE(dvfsrc_opp_mt8183_lp4),
	.regs = mt8183_regs,
	.domains = dvfsrc_domains_mt8183,
	.num_domains = ARRAY_SIZE(dvfsrc_domains_mt8183),
	.get_target_level = mt8183_get_target_level,
	.get_current_level = mt8183_get_current_level,
	.get_vcore_level = mt8183_get_vcore_level,
	.set_dram_bw = mt8183_set_dram_bw,
	.set_opp_level = mt8183_set_opp_level,
	.set_vcore_level = mt8183_set_vcore_level,
	.wait_for_opp_level = mt8183_wait_for_opp_level,
};

static int mtk_dvfsrc_remove(struct platform_device *pdev)
{
	struct mtk_dvfsrc *dvfsrc = platform_get_drvdata(pdev);

	clk_disable_unprepare(dvfsrc->clk_dvfsrc);

	return 0;
}

static const struct of_device_id mtk_dvfsrc_of_match[] = {
	{
		.compatible = "mediatek,mt8183-dvfsrc",
		.data = &mt8183_data,
	}, {
		/* sentinel */
	},
};

static struct platform_driver mtk_dvfsrc_driver = {
	.probe	= mtk_dvfsrc_probe,
	.remove	= mtk_dvfsrc_remove,
	.driver = {
		.name = "mtk-dvfsrc",
		.of_match_table = of_match_ptr(mtk_dvfsrc_of_match),
	},
};

static int __init mtk_dvfsrc_init(void)
{
	return platform_driver_register(&mtk_dvfsrc_driver);
}
subsys_initcall(mtk_dvfsrc_init);

static void __exit mtk_dvfsrc_exit(void)
{
	platform_driver_unregister(&mtk_dvfsrc_driver);
}
module_exit(mtk_dvfsrc_exit);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("MTK DVFSRC driver");
