// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2024 MediaTek Inc.
 */
#include <linux/delay.h>
#include <linux/clk.h>
#include <linux/of.h>
#include <linux/pm_opp.h>
#include <linux/regulator/consumer.h>
#include <soc/mediatek/mmdvfs_v3.h>

#include "mtk-interconnect.h"
#include "mtk_vcodec_enc_drv.h"
#include "mtk_vcodec_enc_dvfs.h"

#define VENC_BW_MON_CTRL		0x2C
#define VENC_BW_SET_DONE		0x74
#define VENC_HFRP_HW_BW_0		0xA74
#define VENC_HFRP_HW_BW_SRT		0xAD8
#define VENC_HFRP_HW_BW_NUM		8

#ifndef MIN
#define MIN(a, b)  ({ \
	typeof(a) _a = (a); \
	typeof(b) _b = (b); \
	 _a < _b ? _a : _b; })
#endif

static void mtk_venc_set_opp(struct mtk_vcodec_enc_dev *dev, unsigned long freq)
{
	int ret = 0;
	struct dev_pm_opp *opp = 0;
	unsigned long freq_64 = freq;
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;

	opp = dev_pm_opp_find_freq_ceil(&dev->plat_dev->dev, &freq_64);
	dev_pm_opp_put(opp);
	mtk_venc_dvfs_debug(dev, 1, "freq %lu, find_freq %lu", freq, freq_64);
	ret = clk_set_rate(venc_dvfs->venc_mmdvfs_clk, freq_64);
	if (ret)
		mtk_venc_dvfs_err(dev, "failed to set rate %lu", freq_64);
}

void mtk_venc_prepare_dvfs(struct mtk_vcodec_enc_dev *dev)
{
	int ret;
	unsigned long freq = 0;
	int i = 0;
	struct dev_pm_opp *opp = 0;
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;

	INIT_LIST_HEAD(&venc_dvfs->venc_dvfs_inst_list);

	ret = dev_pm_opp_of_add_table(&dev->plat_dev->dev);
	if (ret < 0) {
		mtk_venc_dvfs_err(dev, "no venc opp table found");
		return;
	}

	venc_dvfs->venc_mmdvfs_clk =
		devm_clk_get(&dev->plat_dev->dev, "mmdvfs_clk");
	if (IS_ERR_OR_NULL(venc_dvfs->venc_mmdvfs_clk)) {
		mtk_venc_dvfs_err(dev, "no venc_mmdvfs_clk found");
		venc_dvfs->venc_mmdvfs_clk = NULL;
		return;
	}
	mtk_venc_dvfs_err(dev, "get venc_mmdvfs_clk successfully");

	venc_dvfs->venc_freq_cnt =
		dev_pm_opp_get_opp_count(&dev->plat_dev->dev);
	while (!IS_ERR(opp =
		dev_pm_opp_find_freq_ceil(&dev->plat_dev->dev, &freq))) {
		venc_dvfs->venc_freqs[i] = freq;
		mtk_venc_dvfs_err(dev, "get venc_freqs: %lu MHz",
				  venc_dvfs->venc_freqs[i]);
		freq++;
		i++;
		dev_pm_opp_put(opp);
	}

	mtk_venc_dvfs_tbl_init(dev);
}

void mtk_venc_unprepare_dvfs(struct mtk_vcodec_enc_dev *dev)
{
	mtk_venc_dvfs_tbl_deinit(dev);
}

void mtk_venc_prepare_emi_bw(struct mtk_vcodec_enc_dev *dev)
{
	int i, ret;
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;
	const char *path_strs[MTK_VENC_LARB_NUM];

	if (!venc_dvfs->venc_larb_cnt)
		return;

	for (i = 0; i < MTK_VENC_LARB_NUM; i++)
		venc_dvfs->venc_qos_req[i] = NULL;

	ret = of_property_read_string_array(dev->plat_dev->dev.of_node,
					    "interconnect-names",
					    path_strs,
					    venc_dvfs->venc_larb_cnt);
	if (ret < 0) {
		mtk_venc_dvfs_err(dev, "cannot get interconnect names, skip");
		return;
	} else if (ret != venc_dvfs->venc_larb_cnt) {
		mtk_venc_dvfs_err(dev, "interconnect count not match %u %d",
				  venc_dvfs->venc_larb_cnt, ret);
	}

	for (i = 0; i < venc_dvfs->venc_larb_cnt; i++) {
		venc_dvfs->venc_qos_req[i] =
			of_mtk_icc_get(&dev->plat_dev->dev, path_strs[i]);
		mtk_venc_dvfs_err(dev, "venc_qos_req %p",
				  venc_dvfs->venc_qos_req[i]);
	}
}

void mtk_venc_dvfs_begin_inst(struct mtk_vcodec_enc_ctx *ctx)
{
	struct mtk_vcodec_enc_dev *dev = ctx->dev;
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;

	if (!venc_dvfs->venc_mmdvfs_clk)
		return;

	if (mtk_venc_need_update(ctx)) {
		mtk_venc_update_freq(dev);
		mtk_venc_dvfs_err(dev, "freq %u",
				  venc_dvfs->venc_dvfs_params.target_freq);
		mtk_venc_set_opp(dev, venc_dvfs->venc_dvfs_params.target_freq);
	}
}

void mtk_venc_dvfs_end_inst(struct mtk_vcodec_enc_ctx *ctx)
{
	struct mtk_vcodec_enc_dev *dev = ctx->dev;
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;

	if (!venc_dvfs->venc_mmdvfs_clk)
		return;

	if (mtk_venc_remove_update(ctx)) {
		mtk_venc_update_freq(dev);
		mtk_venc_dvfs_err(dev, "freq %u",
				  venc_dvfs->venc_dvfs_params.target_freq);
		mtk_venc_set_opp(dev, venc_dvfs->venc_dvfs_params.target_freq);
	}
}

void mtk_venc_pmqos_begin_inst(struct mtk_vcodec_enc_ctx *ctx)
{
	int i;
	struct mtk_vcodec_enc_dev *dev = ctx->dev;
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;
	unsigned int bw_factor = venc_dvfs->venc_dvfs_params.target_bw_factor;
	unsigned int r_bw = 0, w_bw = 0, total_r = 0, total_w = 0;
	unsigned int larb_bw_r, larb_bw_w;

	if (!venc_dvfs->venc_mmdvfs_clk)
		return;

	for (i = 0; i < venc_dvfs->venc_larb_cnt; i++) {
		larb_bw_r = venc_dvfs->venc_larb_bw[i].larb_base_bw_r;
		larb_bw_w = venc_dvfs->venc_larb_bw[i].larb_base_bw_w;
		r_bw = larb_bw_r * bw_factor / BW_FACTOR_DENOMINATOR;
		w_bw = larb_bw_w * bw_factor / BW_FACTOR_DENOMINATOR;

		venc_dvfs->venc_larb_bw[i].target_bw = r_bw + w_bw;

		venc_dvfs->venc_pc_bw[i].target_bw_r =
			MIN((r_bw * 10 / 7) >> 4, 1023);
		venc_dvfs->venc_pc_bw[i].target_bw_w =
			MIN((w_bw * 10 / 7) >> 4, 1023);
		total_r += r_bw;
		total_w += w_bw;
	}
	venc_dvfs->venc_pc_bw[i].target_bw_r =
		MIN((total_r * 137 / 100) >> 6, 1023);
	venc_dvfs->venc_pc_bw[i].target_bw_w =
		MIN((total_w * 137 / 100) >> 6, 1023);
}

void mtk_venc_pmqos_end_inst(struct mtk_vcodec_enc_ctx *ctx)
{
	int i;
	struct mtk_vcodec_enc_dev *dev = ctx->dev;
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;
	unsigned int bw_factor = venc_dvfs->venc_dvfs_params.target_bw_factor;
	unsigned int target_bw = 0;
	unsigned int r_bw = 0, w_bw = 0;
	unsigned int larb_bw_r, larb_bw_w;

	if (!venc_dvfs->venc_mmdvfs_clk)
		return;

	for (i = 0; i < venc_dvfs->venc_larb_cnt; i++) {
		larb_bw_r = venc_dvfs->venc_larb_bw[i].larb_base_bw_r;
		larb_bw_w = venc_dvfs->venc_larb_bw[i].larb_base_bw_w;
		r_bw = larb_bw_r * bw_factor / BW_FACTOR_DENOMINATOR;
		w_bw = larb_bw_w * bw_factor / BW_FACTOR_DENOMINATOR;

		venc_dvfs->venc_larb_bw[i].target_bw = r_bw + w_bw;

		/* check no more instances */
		if (list_empty(&venc_dvfs->venc_dvfs_inst_list))
			venc_dvfs->venc_larb_bw[i].target_bw = 0;

		target_bw = venc_dvfs->venc_larb_bw[i].target_bw;
		mtk_icc_set_bw(venc_dvfs->venc_qos_req[i],
			       MBps_to_icc(target_bw), 0);
	}
}

void mtk_venc_pmqos_begin_frame(struct mtk_vcodec_enc_ctx *ctx)
{
	int i, ret, timeout = 0;
	struct mtk_vcodec_enc_dev *dev = ctx->dev;
	struct mtk_vcodec_enc_dvfs *venc_dvfs = &dev->venc_dvfs;
	void __iomem *venc_pc_ctrl = dev->venc_gcon + VENC_BW_MON_CTRL;
	void __iomem *venc_pc_state = dev->venc_gcon + VENC_BW_SET_DONE;
	void __iomem *venc_pc_init;
	unsigned int tartget_bw;

#if VENC_BW_DEBUG
	unsigned int mmpc_value;
	unsigned int mmpc_reg_begin = VENC_HFRP_HW_BW_0;
#endif

	if (!venc_dvfs->venc_mmdvfs_clk)
		return;

	for (i = 0; i < venc_dvfs->venc_larb_cnt; i++) {
		tartget_bw = venc_dvfs->venc_larb_bw[i].target_bw;
		mtk_icc_set_bw(venc_dvfs->venc_qos_req[i],
			       MBps_to_icc(tartget_bw), 0);

		venc_pc_init = dev->venc_gcon +
			venc_dvfs->venc_pc_bw[i].reg_offset;
		mtk_venc_dvfs_debug(dev, 1,
				    "pc target bw: w: %d, r: %d, state: %x",
				    venc_dvfs->venc_pc_bw[i].target_bw_w,
				    venc_dvfs->venc_pc_bw[i].target_bw_r,
				    readl(venc_pc_state));

		writel(((venc_dvfs->venc_pc_bw[i].target_bw_w << 16) +
			venc_dvfs->venc_pc_bw[i].target_bw_r),
			venc_pc_init);
	}

	venc_pc_init = dev->venc_gcon + venc_dvfs->venc_pc_bw[i].reg_offset;
	mtk_venc_dvfs_debug(dev, 1, "pc total bw: w: %d, r: %d",
			    venc_dvfs->venc_pc_bw[i].target_bw_w,
			    venc_dvfs->venc_pc_bw[i].target_bw_r);
	writel(venc_dvfs->venc_pc_bw[i].target_bw_w +
	       venc_dvfs->venc_pc_bw[i].target_bw_r, venc_pc_init);
	writel(0x1, venc_pc_ctrl);
	writel(0xB, venc_pc_ctrl);
	udelay(5);
	ret = readl(venc_pc_state);
	while ((ret & 0xf) <= 1) {
		udelay(5);
		timeout++;
		if (timeout > 10) {
			mtk_venc_dvfs_err(dev, "polling HW BW timeout");
			mtk_venc_dvfs_err(dev, "state: %d, ctrl: %d, init: %x",
					  ret & 0xf,
					  readl(venc_pc_ctrl),
					  readl(venc_pc_init));
			break;
		}
		ret = readl(venc_pc_state);
	}
	if (timeout > 10) {
		mtk_venc_dvfs_err(dev, "mmpc state failed");
	} else {
		mtk_venc_dvfs_debug(dev, 1, "state: %d, ctrl: %d, init: %d",
				    ret & 0xf,
				    readl(venc_pc_ctrl), readl(venc_pc_init));
	}

#if VENC_BW_DEBUG
	mtk_venc_dvfs_err(dev, "++++ dump venc mmpc state++++");
	for (i = 0; i < VENC_HFRP_HW_BW_NUM; i++) {
		mmpc_value = readl(dev->venc_mmpc + (mmpc_reg_begin + 4 * i));
		mtk_venc_dvfs_err(dev, "[VENC]: BW%d: %d BW%d: %d BW%d: %d",
				  i * 3 + 2, ((mmpc_value & 0x3ff00000) >> 20),
				  i * 3 + 1, ((mmpc_value & 0xffc00) >> 10),
				  i * 3, (mmpc_value & 0x3ff));
	}
	mmpc_value = readl(dev->venc_mmpc + VENC_HFRP_HW_BW_SRT);
	mtk_venc_dvfs_err(dev, "[VENC]: VENC_SRT_TOTAL: %d", mmpc_value);
	mtk_venc_dvfs_err(dev, "---- dump venc mmpc state----\n");
#endif
}
