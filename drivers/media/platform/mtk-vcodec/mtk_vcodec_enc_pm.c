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

#include "mtk_vcodec_enc_pm.h"
#include "mtk_vcodec_util.h"
#include "mtk_vpu.h"

int mtk_vcodec_get_clk_index(struct mtk_vcodec_dev *mtkdev, const char *clk_name)
{
	int i = 0;
	struct mtk_vcodec_pm *pm;
	pm = &mtkdev->pm;

	for (i = 0; i < pm->venc_clk.clk_num; i++) {
		if (strcmp(pm->venc_clk.clk_info[i].clk_name, clk_name) == 0)
			return i;
	}

	mtk_v4l2_err("venc get_clk_index (%s) fail", clk_name);
	return -1;
}

int mtk_vcodec_init_enc_pm(struct mtk_vcodec_dev *mtkdev)
{
	struct device_node *node;
	struct platform_device *pdev;
	struct device *dev;
	struct mtk_vcodec_pm *pm;
	const char *clk_name;
	int ret = 0, i = 0, larb_nr = 0;
	mtk_v4l2_err("venc mtk_vcodec_init_enc_pm +");

	pdev = mtkdev->plat_dev;
	pm = &mtkdev->pm;
	memset(pm, 0, sizeof(struct mtk_vcodec_pm));
	pm->mtkdev = mtkdev;
	pm->dev = &pdev->dev;
	dev = &pdev->dev;

	larb_nr = of_count_phandle_with_args(dev->of_node, "mediatek,larb", NULL);
	if (larb_nr > 0) {
		pm->larbvenc = devm_kzalloc(&pdev->dev, larb_nr * sizeof(struct mtk_vcodec_larb), GFP_KERNEL);
		if (!pm->larbvenc) {
			mtk_v4l2_err("venc allocate larb info fail!");
			return -ENOMEM;
		}
	}else{
		mtk_v4l2_err("venc larb_nr is error %d!",larb_nr);
	}

	for (i = 0; i < larb_nr; i++) {
		node = of_parse_phandle(dev->of_node, "mediatek,larb", i);
		if (!node) {
			mtk_v4l2_err("venc no mediatek,larb found");
			return -1;
		}
		pdev = of_find_device_by_node(node);
		if (!pdev) {
			mtk_v4l2_err("venc no mediatek,larb device found");
			return -1;
		}
		pm->larbvenc[i].larb_idx = i;
		pm->larbvenc[i].codec_larb = &pdev->dev;
    }
	pdev = mtkdev->plat_dev;
	pm->dev = &pdev->dev;

	pm->venc_clk.clk_num = of_property_count_strings(pdev->dev.of_node, "clock-names");
	if (pm->venc_clk.clk_num > 0) {
		pm->venc_clk.clk_info = devm_kzalloc(&pdev->dev,
			pm->venc_clk.clk_num * sizeof(struct mtk_vcodec_clk_info), GFP_KERNEL);
		if (!pm->venc_clk.clk_info) {
			mtk_v4l2_err("venc allocate clk info fail!");
			return -ENOMEM;
		}
	}

	for (i = 0; i < pm->venc_clk.clk_num; i++) {
		ret = of_property_read_string_index(pdev->dev.of_node, "clock-names", i,
					&pm->venc_clk.clk_info[i].clk_name);
		if (ret) {
			mtk_v4l2_err("venc failed to get clock name id = %d", i);
		}
		pm->venc_clk.clk_info[i].codec_clk = devm_clk_get(&pdev->dev,
			pm->venc_clk.clk_info[i].clk_name);
		if (IS_ERR(pm->venc_clk.clk_info[i].codec_clk)) {
			mtk_v4l2_err("venc devm_clk_get (%d)%s fail", i, pm->venc_clk.clk_info[i].clk_name);
		}
	}

	pm->venc_clk.parent_len = of_property_count_strings(pdev->dev.of_node, "clock-parent-names");
	if (pm->venc_clk.parent_len > 0) {
		pm->venc_clk.parent_clk = devm_kzalloc(&pdev->dev,
			pm->venc_clk.parent_len * sizeof(struct mtk_vcodec_parent_clk), GFP_KERNEL);
		if (!pm->venc_clk.parent_clk) {
			mtk_v4l2_err("venc allocate parent clk info fail!");
			return -ENOMEM;
		}
	}

	for (i = 0; i < pm->venc_clk.parent_len / 2; i++) {
		ret = of_property_read_string_index(pdev->dev.of_node, "clock-parent-names", i,
					&clk_name);
		if (ret) {
			mtk_v4l2_err("venc failed to get clock name id = %d", i);
		}
		pm->venc_clk.parent_clk[i].parent = mtk_vcodec_get_clk_index(mtkdev, clk_name);

		ret = of_property_read_string_index(pdev->dev.of_node, "clock-parent-names", i + 1,
					&clk_name);
		if (ret) {
			mtk_v4l2_err("venc failed to get clock name id = %d", i + 1);
		}
		pm->venc_clk.parent_clk[i].children = mtk_vcodec_get_clk_index(mtkdev, clk_name);
		if (pm->venc_clk.parent_clk[i].parent < 0 || pm->venc_clk.parent_clk[i].children < 0)
			mtk_v4l2_err("venc get clock parent fail %d (%d %d)", i,
				pm->venc_clk.parent_clk[i].parent, pm->venc_clk.parent_clk[i].children);
	}

	pm->venc_clk.clk_rate_len = of_property_count_strings(pdev->dev.of_node, "clock-rate-names");
	if (pm->venc_clk.clk_rate_len > 0) {
		pm->venc_clk.clk_rate = devm_kzalloc(&pdev->dev,
			pm->venc_clk.clk_rate_len * sizeof(struct mtk_vcodec_clk_setrate), GFP_KERNEL);
		if (!pm->venc_clk.clk_rate) {
			mtk_v4l2_err("venc allocate clk rate info fail!");
			return -ENOMEM;
		}
	}
	for (i = 0; i < pm->venc_clk.clk_rate_len; i++) {
		ret = of_property_read_string_index(pdev->dev.of_node, "clock-rate-names", i,
					&clk_name);
		if (ret) {
			mtk_v4l2_err("venc failed to get clock name id = %d", i);
		}
		pm->venc_clk.clk_rate[i].clk_id = mtk_vcodec_get_clk_index(mtkdev, clk_name);

		ret = of_property_read_u32_index(pdev->dev.of_node, "clock-rate-values", i,
			&pm->venc_clk.clk_rate[i].clk_rate);
		if (ret) {
			mtk_v4l2_err("venc failed to get rate value id = %d", i);
		}
	}

	mtk_v4l2_err("venc mtk_vcodec_init_enc_pm -");
	return ret;
}

void mtk_vcodec_release_enc_pm(struct mtk_vcodec_dev *mtkdev)
{
}


void mtk_vcodec_enc_clock_on(struct mtk_vcodec_pm *pm)
{
	int ret, i = 0, clk_id = 0, parent_id = 0, children_id = 0, clk_rate = 0;

	for (i = 0; i < pm->venc_clk.clk_rate_len; i++) {
		clk_id = pm->venc_clk.clk_rate[i].clk_id;
		clk_rate = pm->venc_clk.clk_rate[i].clk_rate;
		ret = clk_set_rate(pm->venc_clk.clk_info[clk_id].codec_clk, clk_rate);
		if (ret)
			mtk_v4l2_err("venc clk_set_rate %s fail %d",
				pm->venc_clk.clk_info[clk_id].clk_name, ret);
	}
	for (i = 0; i < pm->venc_clk.clk_num; i++) {
		ret = clk_prepare_enable(pm->venc_clk.clk_info[i].codec_clk);
		if (ret)
			mtk_v4l2_err("venc clk_prepare_enable %d %s fail %d", i,
				pm->venc_clk.clk_info[i].clk_name, ret);
	}

	for (i = 0; i < pm->venc_clk.parent_len / 2; i++) {
		parent_id = pm->venc_clk.parent_clk[i].parent;
		children_id = pm->venc_clk.parent_clk[i].children;
		ret = clk_set_parent(pm->venc_clk.clk_info[children_id].codec_clk,
			pm->venc_clk.clk_info[parent_id].codec_clk);
		if (ret)
			mtk_v4l2_err("venc clk_set_parent (%s %s) fail %d",
				pm->venc_clk.clk_info[parent_id].clk_name,
				pm->venc_clk.clk_info[children_id].clk_name, ret);
	}
	for(i = 0; i < pm->larb_num; i++)
	{
		ret = pm_runtime_get_sync(pm->larbvenc[i].codec_larb);
		if (ret)
			mtk_v4l2_err("venc pm_runtime_get_sync larb idx %d fail %d",pm->larbvenc[i].larb_idx ,ret);
    }
}

void mtk_vcodec_enc_clock_off(struct mtk_vcodec_pm *pm)
{
	int i = 0;

	for (i = 0; i < pm->venc_clk.clk_num; i++) {
		clk_disable_unprepare(pm->venc_clk.clk_info[i].codec_clk);
	}

	for(i = 0; i < pm->larb_num; i++)
	{
	    pm_runtime_put_sync(pm->larbvenc[i].codec_larb);
    }
}
