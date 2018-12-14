/*
 * Copyright (c) 2016 MediaTek Inc.
 * Author: Tiffany Lin <tiffany.lin@mediatek.com>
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
#include <linux/of_address.h>
#include <linux/of_platform.h>
#include <linux/pm_runtime.h>

#include "mtk_vcodec_dec_pm.h"
#include "mtk_vcodec_util.h"
#include "mtk_vpu.h"

int mtk_vcodec_init_dec_pm(struct mtk_vcodec_dev *mtkdev)
{
	struct device_node *node;
	struct platform_device *pdev;
	struct mtk_vcodec_pm *pm;
	int i = 0, ret = 0, clk_size = 0;

	pdev = mtkdev->plat_dev;
	pm = &mtkdev->pm;
	pm->mtkdev = mtkdev;
	node = of_parse_phandle(pdev->dev.of_node, "mediatek,larb", 0);
	if (!node) {
		mtk_v4l2_err("of_parse_phandle mediatek,larb fail!");
		return -1;
	}

	pdev = of_find_device_by_node(node);
	if (WARN_ON(!pdev)) {
		of_node_put(node);
		return -1;
	}
	pm->larbvdec = &pdev->dev;
	pdev = mtkdev->plat_dev;
	pm->dev = &pdev->dev;

	pm->vdec_clk.clk_num =
		of_property_count_strings(pdev->dev.of_node, "clock-names");
	if (pm->vdec_clk.clk_num > 0) {
		clk_size = sizeof(struct mtk_vcodec_clk_info);
		pm->vdec_clk.clk_info = devm_kzalloc(&pdev->dev,
			pm->vdec_clk.clk_num * clk_size, GFP_KERNEL);
		if (!pm->vdec_clk.clk_info) {
			mtk_v4l2_err("Allocate clk info fail!");
			return -ENOMEM;
		}
	}
	for (i = 0; i < pm->vdec_clk.clk_num; i++) {
		ret = of_property_read_string_index(pdev->dev.of_node,
			"clock-names", i, &pm->vdec_clk.clk_info[i].clk_name);
		if (ret) {
			mtk_v4l2_err("Failed to get clock name id = %d", i);
			goto get_clk_err;
		}
		pm->vdec_clk.clk_info[i].vcodec_clk = devm_clk_get(&pdev->dev,
			pm->vdec_clk.clk_info[i].clk_name);
		if (IS_ERR(pm->vdec_clk.clk_info[i].vcodec_clk)) {
			mtk_v4l2_err("devm_clk_get (%d)%s fail", i,
				pm->vdec_clk.clk_info[i].clk_name);
			ret = PTR_ERR(pm->vdec_clk.clk_info[i].vcodec_clk);
			goto get_clk_err;
		}
	}

	pm_runtime_enable(&pdev->dev);
	return ret;
get_clk_err:
	return ret;
}

int mtk_vcodec_init_pre_pm(struct device_node *child_node,
		struct mtk_vcodec_dev *mtkdev)
{
	struct device_node *larb_node;
	struct platform_device *larb_pdev, *pdev = mtkdev->plat_dev;
	struct mtk_vcodec_pm *pm = &mtkdev->pm;
	int i = 0, ret = 0, clk_size = 0;

	larb_node = of_parse_phandle(pdev->dev.of_node, "mediatek,larb", 1);
	if (!larb_node) {
		mtk_v4l2_err("of_parse_phandle mediatek,larb pre fail!");
		return -1;
	}

	larb_pdev = of_find_device_by_node(larb_node);
	if (WARN_ON(!larb_pdev)) {
		of_node_put(larb_node);
		return -1;
	}
	pm->larbvdec_pre = &larb_pdev->dev;

	pm->vdec_clk.clk_pre_num =
		of_property_count_strings(child_node, "clock-names");
	if (pm->vdec_clk.clk_pre_num > 0) {
		mtk_v4l2_err("Allocate pre_clk(%d)!", pm->vdec_clk.clk_pre_num);
		clk_size = sizeof(struct mtk_vcodec_clk_info);
		pm->vdec_clk.clk_pre = devm_kzalloc(&pdev->dev,
			pm->vdec_clk.clk_pre_num * clk_size, GFP_KERNEL);
		if (!pm->vdec_clk.clk_pre) {
			mtk_v4l2_err("Allocate clk info fail!");
			return -ENOMEM;
		}
	} else
		mtk_v4l2_err("pre clk count is 0");
	for (i = 0; i < pm->vdec_clk.clk_pre_num; i++) {
		ret = of_property_read_string_index(child_node,
			"clock-names", i, &pm->vdec_clk.clk_pre[i].clk_name);
		if (ret) {
			mtk_v4l2_err("Failed to get pre clock name id = %d", i);
			goto get_clk_err;
		}

		pm->vdec_clk.clk_pre[i].vcodec_clk =
			of_clk_get_by_name(child_node,
			pm->vdec_clk.clk_pre[i].clk_name);
		if (IS_ERR(pm->vdec_clk.clk_pre[i].vcodec_clk)) {
			mtk_v4l2_err("devm_clk_get pre (%d)%s fail",
				i, pm->vdec_clk.clk_pre[i].clk_name);
			ret = PTR_ERR(pm->vdec_clk.clk_pre[i].vcodec_clk);
			goto get_clk_err;
		}
	}

	return ret;
get_clk_err:
	return ret;
}

void mtk_vcodec_release_dec_pm(struct mtk_vcodec_dev *dev)
{
	pm_runtime_disable(dev->pm.dev);
}

void mtk_vcodec_dec_pw_on(struct mtk_vcodec_pm *pm)
{
	int ret;

	ret = pm_runtime_get_sync(pm->dev);
	if (ret)
		mtk_v4l2_err("pm_runtime_get_sync fail %d", ret);
}

void mtk_vcodec_dec_pw_off(struct mtk_vcodec_pm *pm)
{
	int ret;

	ret = pm_runtime_put_sync(pm->dev);
	if (ret)
		mtk_v4l2_err("pm_runtime_put_sync fail %d", ret);
}

static void mtk_vdec_sig_clock_on(struct mtk_vcodec_pm *pm)
{
	int ret, i = 0;

	for (i = 0; i < pm->vdec_clk.clk_num; i++) {
		ret = clk_prepare_enable(pm->vdec_clk.clk_info[i].vcodec_clk);
		if (ret)
			mtk_v4l2_err("clk_prepare_enable %d %s fail %d", i,
				pm->vdec_clk.clk_info[i].clk_name, ret);
	}
}

void mtk_vcodec_dec_clock_on(struct mtk_vcodec_pm *pm)
{
	int ret = 0;
	struct mtk_vcodec_dev *mtkdev = container_of(pm,
				struct mtk_vcodec_dev, pm);

	if (mtkdev->vdec_pdata->mtk_vdec_arch & VDEC_SIG_CORE) {
		mtk_vdec_sig_clock_on(pm);
		ret = pm_runtime_get_sync(pm->larbvdec);
		if (ret)
			mtk_v4l2_err("Clock on fail %d", ret);
	} else {
		mtk_v4l2_err("Not supported architecture.");
	}
}

static void mtk_vdec_sig_clock_off(struct mtk_vcodec_pm *pm)
{
	int i = 0;

	for (i = 0; i < pm->vdec_clk.clk_num; i++)
		clk_disable_unprepare(pm->vdec_clk.clk_info[i].vcodec_clk);
}

void mtk_vcodec_dec_clock_off(struct mtk_vcodec_pm *pm)
{
	struct mtk_vcodec_dev *mtkdev = container_of(pm,
				struct mtk_vcodec_dev, pm);

	if (mtkdev->vdec_pdata->mtk_vdec_arch & VDEC_SIG_CORE) {
		pm_runtime_put_sync(pm->larbvdec);
		mtk_vdec_sig_clock_off(pm);
	} else {
		mtk_v4l2_err("Not supported architecture.");
	}
}

void mtk_vcodec_dec_irq_on(struct mtk_vcodec_dev *dev)
{
	if (dev->vdec_pdata->mtk_vdec_arch & VDEC_SIG_CORE)
		enable_irq(dev->dec_irq[VDEC_CORE_INDEX]);
	else
		enable_irq(dev->dec_irq[VDEC_PRE_INDEX]);
}

void mtk_vcodec_dec_irq_off(struct mtk_vcodec_dev *dev)
{
	if (dev->vdec_pdata->mtk_vdec_arch & VDEC_SIG_CORE)
		disable_irq(dev->dec_irq[VDEC_CORE_INDEX]);
	else
		disable_irq(dev->dec_irq[VDEC_PRE_INDEX]);
}

