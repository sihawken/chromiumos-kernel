/*
* Copyright (c) 2015 MediaTek Inc.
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
#include <soc/mediatek/smi.h>
#include <linux/regulator/consumer.h>
#include "mtk_vcodec_pm.h"
#include "mtk_vcodec_util.h"
#include "mtk_vpu.h"


int mtk_vcodec_init_dec_pm(struct mtk_vcodec_dev *mtkdev)
{
	struct device_node *node;
	struct platform_device *pdev;
	struct device *dev;
	struct mtk_vcodec_pm *pm;
	int ret = 0;

	pdev = mtkdev->plat_dev;
	pm = &mtkdev->pm;
	pm->mtkdev = mtkdev;
	dev = &pdev->dev;
	node = of_parse_phandle(dev->of_node, "mediatek,larb", 0);
	if (!node)
		return -1;

	pdev = of_find_device_by_node(node);
	if (WARN_ON(!pdev)) {
		of_node_put(node);
		return -1;
	}
	pm->larbvdec = &pdev->dev;

	pdev = mtkdev->plat_dev;
	pm_runtime_enable(&pdev->dev);
	pm->dev = &pdev->dev;

#if ENABLE_MMDVFS_VDEC
	/*
	  * get and enable vcore regulator 
	  */
	pm->reg_vcore_dvfs = devm_regulator_get(&pdev->dev, "reg-vcore");
	if (IS_ERR(pm->reg_vcore_dvfs)) {
		mtk_v4l2_err("Failed to request reg-vcore: %d\n", ret);
		return -1;
	}

	ret = regulator_enable(pm->reg_vcore_dvfs);
	if (ret != 0)
		mtk_v4l2_err("fail to enable regulator.\n");

	/* get current voltage settings */
	pm->curr_vcore = regulator_get_voltage(pm->reg_vcore_dvfs);
	mtk_v4l2_debug(0, "reg_vcore_dvfs voltage=%d", pm->curr_vcore);
#endif

	pm->vcodecpll = devm_clk_get(&pdev->dev, "vcodecpll");
	if (IS_ERR(pm->vcodecpll)) {
		mtk_v4l2_err("devm_clk_get vcodecpll fail");
		ret = -1;
	}

	pm->univpll_d2 = devm_clk_get(&pdev->dev, "univpll_d2");
	if (IS_ERR(pm->univpll_d2)) {
		mtk_v4l2_err("devm_clk_get univpll_d2 fail");
		ret = -1;
	}

	pm->clk_cci400_sel = devm_clk_get(&pdev->dev, "clk_cci400_sel");
	if (IS_ERR(pm->clk_cci400_sel)) {
		mtk_v4l2_err("devm_clk_get clk_cci400_sel fail");
		ret = -1;
	}

	pm->vdec_sel = devm_clk_get(&pdev->dev, "vdec_sel");
	if (IS_ERR(pm->vdec_sel)) {
		mtk_v4l2_err("devm_clk_get vdec_sel fail");
		ret = -1;
	}

	pm->vdecpll = devm_clk_get(&pdev->dev, "vdecpll");
	if (IS_ERR(pm->vdecpll)) {
		mtk_v4l2_err("devm_clk_get vdecpll fail");
		ret = -1;
	}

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

#if ENABLE_MMDVFS_VDEC
	if (pm->mtkdev->disable_mm_dvfs == 0)
		pm->vdec_mm_dvfs = MM_DVFS_FREQ_DEFAULT;
	else
		pm->vdec_mm_dvfs = MM_DVFS_FREQ_HIGH;
#endif
}

void mtk_vcodec_dec_pw_off(struct mtk_vcodec_pm *pm)
{
	int ret;

	ret = pm_runtime_put_sync(pm->dev);
	if (ret)
		mtk_v4l2_err("pm_runtime_put_sync fail %d", ret);

#if ENABLE_MMDVFS_VDEC
	pm->mtkdev->monitor_window = ktime_set(0,0);
	pm->mtkdev->decode_bs_size = 0;

	/* go back to default Vcore */
#endif
}


#if ENABLE_MMDVFS_VDEC

void mtk_vcodec_dec_vcore_update(struct mtk_vcodec_pm *pm)
{
	int vcore_curr_uv;
	unsigned int tar_vcore;
	int vcore_step;

	if (pm->vdec_mm_dvfs == MM_DVFS_FREQ_HIGH)
		tar_vcore = VCORE_1_P_125_UV;
	else 
		tar_vcore = VCORE_1_P_0_UV;

	if (tar_vcore == pm->curr_vcore)
		return;

	vcore_step = (tar_vcore >= pm->curr_vcore ? 1 : -1);
	vcore_step = vcore_step * VCORE_PRECESION_UV;
	mtk_v4l2_debug(0, "In set vcore: tar_vcore=%d, curr_vcore=%d, vcore_step=%d", tar_vcore, pm->curr_vcore, vcore_step);

	vcore_curr_uv = pm->curr_vcore;
#if SDIO_INTEGRATION
	sdio_prepare_for_vcore_change();
#endif
	while (vcore_curr_uv != tar_vcore) {
		vcore_curr_uv += vcore_step;
		regulator_set_voltage(pm->reg_vcore_dvfs, vcore_curr_uv ,
					VCORE_1_P_125_UV + VCORE_PRECESION_UV - 1);

		dummy_read_for_vcorefs(80);
	}
	pm->curr_vcore = regulator_get_voltage(pm->reg_vcore_dvfs);
#if SDIO_INTEGRATION
	sdio_notified_for_vcore_changed(pm->curr_vcore);
#endif

	mtk_v4l2_debug(0, "After dvs: curr_vcore voltage = %u", pm->curr_vcore);


}
#endif

void mtk_vcodec_dec_clock_on(struct mtk_vcodec_pm *pm)
{
	int ret;

#if ENABLE_MMDVFS_VDEC
#if DRAM_BOOST_API_SUPPORT
	dvfs_boost(1);
	mtk_vcodec_dec_vcore_update(pm);
#endif
#endif

	clk_set_rate(pm->vcodecpll, pm->vdec_mm_dvfs * 1000000);
	ret = clk_prepare_enable(pm->vcodecpll);
	if (ret)
		mtk_v4l2_err("vcodecpll fail %d", ret);

	ret = clk_prepare_enable(pm->clk_cci400_sel);
	if (ret)
		mtk_v4l2_err("clk_cci400_sel fail %d", ret);

	ret = clk_set_parent(pm->clk_cci400_sel, pm->univpll_d2);
	if (ret)
		mtk_v4l2_err("clk_set_parent fail %d", ret);

	ret = clk_prepare_enable(pm->vdec_sel);
	if (ret)
		mtk_v4l2_err("vdec_sel fail %d", ret);

	ret = clk_set_parent(pm->vdec_sel, pm->vdecpll);
	if (ret)
		mtk_v4l2_err("clk_set_parent fail %d", ret);

	ret = mtk_smi_larb_get(pm->larbvdec);
	if (ret)
		mtk_v4l2_err("mtk_smi_larb_get larbvdec fail %d", ret);

}

void mtk_vcodec_dec_clock_off(struct mtk_vcodec_pm *pm)
{
	mtk_smi_larb_put(pm->larbvdec);
	clk_disable_unprepare(pm->vdec_sel);
#if ENABLE_MMDVFS_VDEC
#if DRAM_BOOST_API_SUPPORT
	dvfs_boost(0);
#endif
#endif
}
