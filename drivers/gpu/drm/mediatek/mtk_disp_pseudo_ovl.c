// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <drm/drm_fourcc.h>
#include <linux/clk.h>
#include <linux/component.h>
#include <linux/of_device.h>
#include <linux/of_irq.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/soc/mediatek/mtk-cmdq.h>

#include "mtk_drm_crtc.h"
#include "mtk_drm_ddp_comp.h"
#include "mtk_drm_drv.h"
#include "mtk_mdp_rdma.h"
#include "mtk_ethdr.h"

#define DISP_MERGE_ENABLE	0x0
	#define MERGE_ENABLE BIT(0)
#define DISP_MERGE_CFG_0	0x10
#define DISP_MERGE_CFG_1	0x14
#define DISP_MERGE_CFG_4	0x20
#define DISP_MERGE_CFG_5	0x24
#define DISP_MERGE_CFG_10	0x38
	#define CFG_10_NO_SWAP 0
#define DISP_MERGE_CFG_12	0x40
	#define CFG12_10_10_1PI_2PO_BUF_MODE 6
	#define CFG12_11_10_1PI_2PO_MERGE 18
#define DISP_MERGE_CFG_24	0x70
#define DISP_MERGE_CFG_25	0x74
#define DISP_MERGE_CFG_26	0x78
#define DISP_MERGE_CFG_27	0x7c
#define DISP_MERGE_MUTE_0	0xf00

#define VDO1_CONFIG_SW0_RST_B 0x1d0
#define VDO1_CONFIG_MERGE0_ASYNC_CFG_WD 0xe30
#define VDO1_CONFIG_MERGE1_ASYNC_CFG_WD 0xe40
#define VDO1_CONFIG_MERGE2_ASYNC_CFG_WD 0xe50
#define VDO1_CONFIG_MERGE3_ASYNC_CFG_WD 0xe60
#define VDO1_CONFIG_VPP2_ASYNC_CFG_WD 0Xec0
#define VDO1_CONFIG_VPP3_ASYNC_CFG_WD 0Xed0
#define VDO1_HDR_TOP_CFG 0xd00
	#define VDO1_HDR_TOP_CFG_HDR_ALPHA_SEL_MIXER_IN1 20
	#define VDO1_HDR_TOP_CFG_HDR_ALPHA_SEL_MIXER_IN2 21
	#define VDO1_HDR_TOP_CFG_HDR_ALPHA_SEL_MIXER_IN3 22
	#define VDO1_HDR_TOP_CFG_HDR_ALPHA_SEL_MIXER_IN4 23
#define VDO1_CONFIG_MIXER_IN1_ALPHA 0xd30
#define VDO1_CONFIG_MIXER_IN2_ALPHA 0xd34
#define VDO1_CONFIG_MIXER_IN3_ALPHA 0xd38
#define VDO1_CONFIG_MIXER_IN4_ALPHA 0xd3c

#define MTK_PSEUDO_OVL_LAYER_NUM 4
#define MTK_PSEUDO_OVL_SINGLE_PIPE_MAX_WIDTH 1920
#define ALPHA_DEFAULT_VALUE 0x0100
#define MERGE_NUM (PSEUDO_OVL_MERGE3-PSEUDO_OVL_MERGE0+1)
#define RDMA_NUM (PSEUDO_OVL_MDP_RDMA7-PSEUDO_OVL_MDP_RDMA0+1)

enum mtk_pseudo_ovl_comp_type {
	PSEUDO_OVL_TYPE_RDMA = 0,
	PSEUDO_OVL_TYPE_MERGE,
	PSEUDO_OVL_TYPE_NUM,
};

enum mtk_pseudo_ovl_comp_id {
	PSEUDO_OVL_RDMA_BASE = 0,
	PSEUDO_OVL_MDP_RDMA0 = PSEUDO_OVL_RDMA_BASE,
	PSEUDO_OVL_MDP_RDMA1,
	PSEUDO_OVL_MDP_RDMA2,
	PSEUDO_OVL_MDP_RDMA3,
	PSEUDO_OVL_MDP_RDMA4,
	PSEUDO_OVL_MDP_RDMA5,
	PSEUDO_OVL_MDP_RDMA6,
	PSEUDO_OVL_MDP_RDMA7,
	PSEUDO_OVL_MERGE_BASE,
	PSEUDO_OVL_MERGE0 = PSEUDO_OVL_MERGE_BASE,
	PSEUDO_OVL_MERGE1,
	PSEUDO_OVL_MERGE2,
	PSEUDO_OVL_MERGE3,
	PSEUDO_OVL_ID_MAX
};

struct pseudo_ovl_data {
	unsigned int layer_nr;
	struct mtk_mdp_rdma_golden_setting gs;
};

struct pseudo_ovl_comp_match {
	enum mtk_pseudo_ovl_comp_type type;
	int alias_id;
};

struct pseudo_ovl_config_struct {
	unsigned int fmt;
	unsigned int merge_mode;
	unsigned int in_w[2];
	unsigned int out_w[2];
	unsigned int in_h;
	unsigned int out_swap;
	unsigned int spilt_ofs[2];
};

struct mtk_pseudo_ovl_comp {
	struct clk *clks[2];
	void __iomem *regs;
	resource_size_t regs_pa;
	int irq;
	struct device *dev;
	enum mtk_pseudo_ovl_comp_id id;
	struct cmdq_client_reg cmdq_base;
};

struct mtk_disp_pseudo_ovl {
	struct platform_device	*pdev;
	enum mtk_ddp_comp_id comp_id;
	struct cmdq_client_reg top_cmdq_base;
	void __iomem *top_regs;
	resource_size_t top_regs_pa;
	struct mtk_pseudo_ovl_comp pseudo_ovl_comp[PSEUDO_OVL_ID_MAX];
	struct clk *async_clk[MERGE_NUM];
	const struct pseudo_ovl_data *data;
	struct device *next_dev;
};

static const char * const pseudo_ovl_comp_str[] = {
	"PSEUDO_OVL_MDP_RDMA0",
	"PSEUDO_OVL_MDP_RDMA1",
	"PSEUDO_OVL_MDP_RDMA2",
	"PSEUDO_OVL_MDP_RDMA3",
	"PSEUDO_OVL_MDP_RDMA4",
	"PSEUDO_OVL_MDP_RDMA5",
	"PSEUDO_OVL_MDP_RDMA6",
	"PSEUDO_OVL_MDP_RDMA7",
	"PSEUDO_OVL_MERGE0",
	"PSEUDO_OVL_MERGE1",
	"PSEUDO_OVL_MERGE2",
	"PSEUDO_OVL_MERGE3",
	"PSEUDO_OVL_ID_MAX"
};

static const char * const private_comp_stem[PSEUDO_OVL_TYPE_NUM] = {
	[PSEUDO_OVL_TYPE_RDMA] = "vdo1_rdma",
	[PSEUDO_OVL_TYPE_MERGE] = "merge",
};

static const struct pseudo_ovl_comp_match comp_matches[PSEUDO_OVL_ID_MAX] = {
	[PSEUDO_OVL_MDP_RDMA0] =	{ PSEUDO_OVL_TYPE_RDMA, 0 },
	[PSEUDO_OVL_MDP_RDMA1] =	{ PSEUDO_OVL_TYPE_RDMA, 1 },
	[PSEUDO_OVL_MDP_RDMA2] =	{ PSEUDO_OVL_TYPE_RDMA, 2 },
	[PSEUDO_OVL_MDP_RDMA3] =	{ PSEUDO_OVL_TYPE_RDMA, 3 },
	[PSEUDO_OVL_MDP_RDMA4] =	{ PSEUDO_OVL_TYPE_RDMA, 4 },
	[PSEUDO_OVL_MDP_RDMA5] =	{ PSEUDO_OVL_TYPE_RDMA, 5 },
	[PSEUDO_OVL_MDP_RDMA6] =	{ PSEUDO_OVL_TYPE_RDMA, 6 },
	[PSEUDO_OVL_MDP_RDMA7] =	{ PSEUDO_OVL_TYPE_RDMA, 7 },
	[PSEUDO_OVL_MERGE0] =	{ PSEUDO_OVL_TYPE_MERGE, 1 },
	[PSEUDO_OVL_MERGE1] =	{ PSEUDO_OVL_TYPE_MERGE, 2 },
	[PSEUDO_OVL_MERGE2] =	{ PSEUDO_OVL_TYPE_MERGE, 3 },
	[PSEUDO_OVL_MERGE3] =	{ PSEUDO_OVL_TYPE_MERGE, 4 },
};

static const unsigned int merge_async_offset[MERGE_NUM] = {
	VDO1_CONFIG_MERGE0_ASYNC_CFG_WD,
	VDO1_CONFIG_MERGE1_ASYNC_CFG_WD,
	VDO1_CONFIG_MERGE2_ASYNC_CFG_WD,
	VDO1_CONFIG_MERGE3_ASYNC_CFG_WD,
};

static const unsigned int merge_async_reset_bit[MERGE_NUM] = {25, 26, 27, 28};

static const unsigned int alpha_source_sel_from_prev_reg[MERGE_NUM] = {
	VDO1_HDR_TOP_CFG_HDR_ALPHA_SEL_MIXER_IN1,
	VDO1_HDR_TOP_CFG_HDR_ALPHA_SEL_MIXER_IN2,
	VDO1_HDR_TOP_CFG_HDR_ALPHA_SEL_MIXER_IN3,
	VDO1_HDR_TOP_CFG_HDR_ALPHA_SEL_MIXER_IN4,
};

static const unsigned int mixer_alpha_value[MERGE_NUM] = {
	VDO1_CONFIG_MIXER_IN1_ALPHA,
	VDO1_CONFIG_MIXER_IN2_ALPHA,
	VDO1_CONFIG_MIXER_IN3_ALPHA,
	VDO1_CONFIG_MIXER_IN4_ALPHA,
};

static bool is_yuv(uint32_t format)
{
	switch (format) {
	case DRM_FORMAT_YUV420:
	case DRM_FORMAT_YVU420:
	case DRM_FORMAT_NV12:
	case DRM_FORMAT_NV21:
	case DRM_FORMAT_YUYV:
	case DRM_FORMAT_YVYU:
	case DRM_FORMAT_UYVY:
	case DRM_FORMAT_VYUY:
		return true;
	default:
		return false;
	}
}

static int mtk_pseudo_ovl_golden_setting(struct mtk_disp_pseudo_ovl *pseudo_ovl,
			struct cmdq_pkt *handle)
{
	struct mtk_pseudo_ovl_comp *priv_comp = NULL;
	const struct pseudo_ovl_data *data = pseudo_ovl->data;
	const struct mtk_mdp_rdma_golden_setting *gs = &data->gs;
	int i;

	for (i = PSEUDO_OVL_MDP_RDMA0; i <= PSEUDO_OVL_MDP_RDMA7; i++) {
		priv_comp =
		&(pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_RDMA_BASE+i]);
		mtk_mdp_rdma_golden_setting(priv_comp->regs, handle,
			&priv_comp->cmdq_base, gs);
	}

	return 0;
}

static void mtk_pseudo_ovl_merge_config(struct mtk_pseudo_ovl_comp *comp,
		struct pseudo_ovl_config_struct *pseudo_ovl_cfg,
		struct cmdq_pkt *cmdq_pkt)
{
	switch (pseudo_ovl_cfg->merge_mode) {
	case 6:
		mtk_ddp_write_mask(cmdq_pkt,
			(pseudo_ovl_cfg->in_h << 16 | pseudo_ovl_cfg->in_w[0]),
			&comp->cmdq_base, comp->regs, DISP_MERGE_CFG_0, ~0);

		mtk_ddp_write_mask(cmdq_pkt,
			(pseudo_ovl_cfg->in_h << 16 | pseudo_ovl_cfg->out_w[0]),
			&comp->cmdq_base, comp->regs, DISP_MERGE_CFG_4, ~0);

		mtk_ddp_write_mask(cmdq_pkt,
			(pseudo_ovl_cfg->in_h << 16 | pseudo_ovl_cfg->in_w[0]),
			&comp->cmdq_base, comp->regs, DISP_MERGE_CFG_24, ~0);

		mtk_ddp_write_mask(cmdq_pkt,
			(pseudo_ovl_cfg->in_h << 16 | pseudo_ovl_cfg->in_w[0]),
			&comp->cmdq_base, comp->regs, DISP_MERGE_CFG_25, ~0);

		break;
	case 18:
		mtk_ddp_write_mask(cmdq_pkt,
			(pseudo_ovl_cfg->in_h << 16 | pseudo_ovl_cfg->in_w[0]),
			&comp->cmdq_base, comp->regs, DISP_MERGE_CFG_0, ~0);

		mtk_ddp_write_mask(cmdq_pkt,
			(pseudo_ovl_cfg->in_h << 16 | pseudo_ovl_cfg->in_w[1]),
			&comp->cmdq_base, comp->regs, DISP_MERGE_CFG_1, ~0);

		mtk_ddp_write_mask(cmdq_pkt,
			(pseudo_ovl_cfg->in_h << 16 | pseudo_ovl_cfg->out_w[0]),
			&comp->cmdq_base, comp->regs, DISP_MERGE_CFG_4, ~0);

		mtk_ddp_write_mask(cmdq_pkt,
			(pseudo_ovl_cfg->in_h << 16 | pseudo_ovl_cfg->in_w[0]),
			&comp->cmdq_base, comp->regs, DISP_MERGE_CFG_24, ~0);

		mtk_ddp_write_mask(cmdq_pkt,
			(pseudo_ovl_cfg->in_h << 16 | pseudo_ovl_cfg->in_w[1]),
			&comp->cmdq_base, comp->regs, DISP_MERGE_CFG_25, ~0);

		mtk_ddp_write_mask(cmdq_pkt,
			(pseudo_ovl_cfg->in_h << 16 | pseudo_ovl_cfg->in_w[0]),
			&comp->cmdq_base, comp->regs, DISP_MERGE_CFG_26, ~0);

		mtk_ddp_write_mask(cmdq_pkt,
			(pseudo_ovl_cfg->in_h << 16 | pseudo_ovl_cfg->in_w[1]),
			&comp->cmdq_base, comp->regs, DISP_MERGE_CFG_27, ~0);

		break;
	default:
		mtk_ddp_write_mask(cmdq_pkt,
			(pseudo_ovl_cfg->in_h << 16 | pseudo_ovl_cfg->in_w[0]),
			&comp->cmdq_base, comp->regs, DISP_MERGE_CFG_0, ~0);

		mtk_ddp_write_mask(cmdq_pkt,
			(pseudo_ovl_cfg->in_h << 16 | pseudo_ovl_cfg->in_w[1]),
			&comp->cmdq_base, comp->regs, DISP_MERGE_CFG_1, ~0);

		mtk_ddp_write_mask(cmdq_pkt,
			(pseudo_ovl_cfg->in_h << 16 | pseudo_ovl_cfg->out_w[0]),
			&comp->cmdq_base, comp->regs, DISP_MERGE_CFG_4, ~0);

		mtk_ddp_write_mask(cmdq_pkt,
			(pseudo_ovl_cfg->in_h << 16 | pseudo_ovl_cfg->out_w[1]),
			&comp->cmdq_base, comp->regs, DISP_MERGE_CFG_5, ~0);

		break;
	}

	mtk_ddp_write_mask(cmdq_pkt,
		pseudo_ovl_cfg->merge_mode,
		&comp->cmdq_base, comp->regs, DISP_MERGE_CFG_12, ~0);

	mtk_ddp_write_mask(cmdq_pkt,
		pseudo_ovl_cfg->out_swap,
		&comp->cmdq_base, comp->regs, DISP_MERGE_CFG_10, ~0);

	mtk_ddp_write_mask(cmdq_pkt, 1, &comp->cmdq_base, comp->regs,
		DISP_MERGE_ENABLE, ~0);
}

void mtk_pseudo_ovl_layer_on(struct device *dev, unsigned int idx,
		      struct cmdq_pkt *cmdq_pkt)
{
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(dev);

	dev_dbg(dev, "%s-%d\n", __func__, idx);

	mtk_ethdr_layer_on(pseudo_ovl->next_dev, idx, cmdq_pkt);
}

void mtk_pseudo_ovl_layer_off(struct device *dev, unsigned int idx,
		       struct cmdq_pkt *cmdq_pkt)
{
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(dev);
	struct mtk_pseudo_ovl_comp *priv_comp = NULL;

	dev_dbg(dev, "%s-%d\n", __func__, idx);

	mtk_ethdr_layer_off(pseudo_ovl->next_dev, idx, cmdq_pkt);

	priv_comp =
		&(pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_MERGE_BASE+idx]);
	mtk_ddp_write_mask(cmdq_pkt, 0x0, &priv_comp->cmdq_base,
		priv_comp->regs, DISP_MERGE_ENABLE, 0x1);

	priv_comp =
		&(pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_RDMA_BASE+2*idx]);
	mtk_mdp_rdma_stop(priv_comp->regs, cmdq_pkt, &priv_comp->cmdq_base);

	priv_comp =
	&(pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_RDMA_BASE+2*idx+1]);
	mtk_mdp_rdma_stop(priv_comp->regs, cmdq_pkt, &priv_comp->cmdq_base);

}

unsigned int mtk_pseudo_ovl_layer_nr(struct device *dev)
{
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(dev);

	return pseudo_ovl->data->layer_nr;
}


void mtk_pseudo_ovl_layer_config(struct device *dev, unsigned int idx,
			   struct mtk_plane_state *state,
			   struct cmdq_pkt *cmdq_pkt)
{
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(dev);
	struct mtk_plane_pending_state *pending = &state->pending;
	struct pseudo_ovl_config_struct pseudo_ovl_cfg = {0};
	struct mtk_pseudo_ovl_comp *priv_comp = NULL;
	struct mtk_mdp_rdma_cfg rdma_config = {0};
	const struct drm_format_info *fmt_info =
					drm_format_info(pending->format);
	bool force_output_rgb = true;
	bool use_dual_pipe = false;

	dev_dbg(dev, "%s+ idx:%d, enable:%d, fmt:0x%x\n", __func__, idx,
		pending->enable, pending->format);
	dev_dbg(dev, "addr 0x%lx, fb w:%d, {%d,%d,%d,%d}\n",
		pending->addr, pending->pitch/fmt_info->cpp[0],
		pending->x, pending->y, pending->width, pending->height);

	if (!pending->enable) {
		mtk_ethdr_layer_off(pseudo_ovl->next_dev, idx, cmdq_pkt);

		priv_comp =
		&(pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_MERGE_BASE+idx]);
		mtk_ddp_write_mask(cmdq_pkt, 0x0, &priv_comp->cmdq_base,
			priv_comp->regs, DISP_MERGE_ENABLE, 0x1);

		priv_comp =
		&(pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_RDMA_BASE+2*idx]);
		mtk_mdp_rdma_stop(priv_comp->regs, cmdq_pkt,
			&priv_comp->cmdq_base);

		priv_comp =
		&(pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_RDMA_BASE+2*idx+1]);
		mtk_mdp_rdma_stop(priv_comp->regs, cmdq_pkt,
			&priv_comp->cmdq_base);

		return;
	}

	if (pending->width > MTK_PSEUDO_OVL_SINGLE_PIPE_MAX_WIDTH)
		use_dual_pipe = true;

	pseudo_ovl_cfg.fmt = pending->format;
	pseudo_ovl_cfg.out_w[0] = pending->width;
	pseudo_ovl_cfg.in_h = pending->height;
	pseudo_ovl_cfg.out_swap = CFG_10_NO_SWAP;
	if (use_dual_pipe) {
		pseudo_ovl_cfg.merge_mode = CFG12_11_10_1PI_2PO_MERGE;
		pseudo_ovl_cfg.in_w[0] = pending->width/2 +
			((pending->width/2) % 2);
		pseudo_ovl_cfg.in_w[1] = pending->width/2 -
			((pending->width/2) % 2);
	} else {
		pseudo_ovl_cfg.merge_mode = CFG12_10_10_1PI_2PO_BUF_MODE;
		pseudo_ovl_cfg.in_w[0] = pending->width;
	}
	priv_comp =
		&(pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_MERGE_BASE+idx]);
	mtk_pseudo_ovl_merge_config(priv_comp, &pseudo_ovl_cfg, cmdq_pkt);

	mtk_ddp_write_mask(cmdq_pkt,
		(pending->height << 16 | (pending->width/2)),
		&pseudo_ovl->top_cmdq_base, pseudo_ovl->top_regs,
		merge_async_offset[idx], ~0);

	rdma_config.addr0 = pending->addr;
	rdma_config.addr1 = 0;
	rdma_config.addr2 = 0;
	rdma_config.x_left = 0;
	rdma_config.y_top = 0;

	if (is_yuv(pending->format) && force_output_rgb)
		rdma_config.csc_enable = true;
	else
		rdma_config.csc_enable = false;
	rdma_config.profile = RDMA_CSC_FULL709_TO_RGB;
	rdma_config.fmt = pending->format;
	rdma_config.source_width =
				pending->pitch/fmt_info->cpp[0];
	rdma_config.width = pseudo_ovl_cfg.in_w[0];
	rdma_config.height = pending->height;
	rdma_config.encode_type = RDMA_ENCODE_NONE;
	rdma_config.block_size = RDMA_BLOCK_NONE;

	priv_comp =
		&(pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_RDMA_BASE+2*idx]);
	mtk_mdp_rdma_config(priv_comp->regs, &rdma_config, cmdq_pkt,
		&priv_comp->cmdq_base, false);

	rdma_config.x_left = pseudo_ovl_cfg.in_w[0];
	rdma_config.width = pseudo_ovl_cfg.in_w[1];
	priv_comp =
		&(pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_RDMA_BASE+2*idx+1]);
	mtk_mdp_rdma_config(priv_comp->regs, &rdma_config, cmdq_pkt,
		&priv_comp->cmdq_base, false);

	if (!fmt_info->has_alpha)
		mtk_ddp_write_mask(cmdq_pkt,
			1<<alpha_source_sel_from_prev_reg[idx],
			&pseudo_ovl->top_cmdq_base, pseudo_ovl->top_regs,
			VDO1_HDR_TOP_CFG,
			1<<alpha_source_sel_from_prev_reg[idx]);
	else
		mtk_ddp_write_mask(cmdq_pkt, 0, &pseudo_ovl->top_cmdq_base,
			pseudo_ovl->top_regs, VDO1_HDR_TOP_CFG,
			1<<alpha_source_sel_from_prev_reg[idx]);

	mtk_ddp_write_mask(cmdq_pkt,
		ALPHA_DEFAULT_VALUE<<16|ALPHA_DEFAULT_VALUE,
		&pseudo_ovl->top_cmdq_base, pseudo_ovl->top_regs,
		mixer_alpha_value[idx], ~0);

	priv_comp =
		&(pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_MERGE_BASE+idx]);
	if (pending->enable) {
		mtk_ddp_write_mask(cmdq_pkt, 0x1, &priv_comp->cmdq_base,
			priv_comp->regs, DISP_MERGE_ENABLE, 0x1);

		mtk_ddp_write_mask(cmdq_pkt, 0x0, &priv_comp->cmdq_base,
			priv_comp->regs, DISP_MERGE_MUTE_0, 0x1);
	} else {
		mtk_ddp_write_mask(cmdq_pkt, 0x1, &priv_comp->cmdq_base,
			priv_comp->regs, DISP_MERGE_MUTE_0, 0x1);
		mtk_ddp_write_mask(cmdq_pkt, 0x0, &priv_comp->cmdq_base,
			priv_comp->regs, DISP_MERGE_ENABLE, 0x1);
	}

	priv_comp =
		&(pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_RDMA_BASE+2*idx]);
	if (pending->enable)
		mtk_mdp_rdma_start(priv_comp->regs, cmdq_pkt,
			&priv_comp->cmdq_base);
	else
		mtk_mdp_rdma_stop(priv_comp->regs, cmdq_pkt,
			&priv_comp->cmdq_base);

	priv_comp =
		&(pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_RDMA_BASE+2*idx+1]);
	if (pending->enable && use_dual_pipe)
		mtk_mdp_rdma_start(priv_comp->regs, cmdq_pkt,
			&priv_comp->cmdq_base);
	else
		mtk_mdp_rdma_stop(priv_comp->regs, cmdq_pkt,
			&priv_comp->cmdq_base);

	mtk_ethdr_layer_config(pseudo_ovl->next_dev, idx, state, cmdq_pkt);
	if (pending->enable)
		mtk_pseudo_ovl_layer_on(dev, idx, cmdq_pkt);
}

void mtk_pseudo_ovl_config(struct device *dev, unsigned int w,
		    unsigned int h, unsigned int vrefresh,
		    unsigned int bpc, struct cmdq_pkt *cmdq_pkt)
{
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(dev);

	dev_info(dev, "%s w:%d, h:%d\n", __func__, w, h);

	mtk_ddp_write_mask(cmdq_pkt, (h<<16 | w/2), &pseudo_ovl->top_cmdq_base,
		pseudo_ovl->top_regs, VDO1_CONFIG_VPP2_ASYNC_CFG_WD, ~0);
	mtk_ddp_write_mask(cmdq_pkt, (h<<16 | w/2), &pseudo_ovl->top_cmdq_base,
		pseudo_ovl->top_regs, VDO1_CONFIG_VPP3_ASYNC_CFG_WD, ~0);
	mtk_ddp_write_mask(cmdq_pkt, (h<<16 | w/2), &pseudo_ovl->top_cmdq_base,
		pseudo_ovl->top_regs, VDO1_CONFIG_MERGE0_ASYNC_CFG_WD, ~0);
	mtk_ddp_write_mask(cmdq_pkt, (h<<16 | w/2), &pseudo_ovl->top_cmdq_base,
		pseudo_ovl->top_regs, VDO1_CONFIG_MERGE1_ASYNC_CFG_WD, ~0);
	mtk_ddp_write_mask(cmdq_pkt, (h<<16 | w/2), &pseudo_ovl->top_cmdq_base,
		pseudo_ovl->top_regs, VDO1_CONFIG_MERGE2_ASYNC_CFG_WD, ~0);
	mtk_ddp_write_mask(cmdq_pkt, (h<<16 | w/2), &pseudo_ovl->top_cmdq_base,
		pseudo_ovl->top_regs, VDO1_CONFIG_MERGE3_ASYNC_CFG_WD, ~0);

	mtk_pseudo_ovl_golden_setting(pseudo_ovl, cmdq_pkt);
}

void mtk_pseudo_ovl_start(struct device *dev)
{
}

void mtk_pseudo_ovl_stop(struct device *dev)
{
	u32 i;
	struct mtk_pseudo_ovl_comp *priv_comp = NULL;
	unsigned int reg;
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(dev);

	for (i = 0; i < MTK_PSEUDO_OVL_LAYER_NUM; i++) {
		priv_comp =
		&(pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_RDMA_BASE+2*i]);
		mtk_mdp_rdma_stop(priv_comp->regs, NULL, &priv_comp->cmdq_base);

		priv_comp =
		&(pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_RDMA_BASE+2*i+1]);
		mtk_mdp_rdma_stop(priv_comp->regs, NULL, &priv_comp->cmdq_base);

		priv_comp =
			&(pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_MERGE_BASE+i]);
		reg = readl(priv_comp->regs + DISP_MERGE_ENABLE);
		reg = reg & ~MERGE_ENABLE;
		writel_relaxed(reg, priv_comp->regs + DISP_MERGE_ENABLE);

		/* Need to reset async */
		mtk_ddp_write_mask(NULL, 0, &pseudo_ovl->top_cmdq_base,
				pseudo_ovl->top_regs, VDO1_CONFIG_SW0_RST_B,
				BIT(merge_async_reset_bit[i]));
		mtk_ddp_write_mask(NULL, BIT(merge_async_reset_bit[i]),
				&pseudo_ovl->top_cmdq_base,
				pseudo_ovl->top_regs, VDO1_CONFIG_SW0_RST_B,
				BIT(merge_async_reset_bit[i]));
	}
}

int mtk_pseudo_ovl_clk_enable(struct device *dev)
{
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(dev);
	struct mtk_pseudo_ovl_comp *comp;
	int ret;
	int i;
	int j;

	for (i = PSEUDO_OVL_MDP_RDMA0; i < PSEUDO_OVL_ID_MAX; i++) {
		comp = &pseudo_ovl->pseudo_ovl_comp[i];
		if (!comp->dev)
			continue;

		ret = pm_runtime_get_sync(comp->dev);
		if (ret < 0)
			dev_err(dev,
				"Failed to power on, err %d-%s\n",
				ret, pseudo_ovl_comp_str[comp->id]);

		for (j = 0; j < ARRAY_SIZE(comp->clks); j++) {
			if (IS_ERR(comp->clks[j]))
				break;

			ret = clk_prepare_enable(comp->clks[j]);
			if (ret)
				dev_err(dev,
					"Failed to enable clock %d, err %d-%s\n",
					i, ret, pseudo_ovl_comp_str[comp->id]);
		}
	}

	return ret;
}

void mtk_pseudo_ovl_clk_disable(struct device *dev)
{
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(dev);
	struct mtk_pseudo_ovl_comp *comp;
	int ret;
	int i;
	int j;

	for (i = PSEUDO_OVL_MDP_RDMA0; i < PSEUDO_OVL_ID_MAX; i++) {
		comp = &pseudo_ovl->pseudo_ovl_comp[i];
		if (!comp->dev)
			continue;

		for (j = 0; i < ARRAY_SIZE(comp->clks); j++) {
			if (IS_ERR(comp->clks[j]))
				break;
			clk_disable_unprepare(comp->clks[j]);
		}

		ret = pm_runtime_put(comp->dev);
		if (ret < 0)
			dev_err(dev,
				"Failed to power off, err-%s\n",
				ret, pseudo_ovl_comp_str[comp->id]);
	}
}

static int mtk_disp_pseudo_ovl_bind(struct device *dev, struct device *master,
	void *data)
{
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(dev);
	struct drm_device *drm_dev = data;
	struct mtk_drm_private *drm_private = drm_dev->dev_private;
	struct device *mmsys_dev = drm_private->mmsys_dev;
	struct resource res;

	pseudo_ovl->next_dev = mtk_drm_find_next_comp(drm_dev, dev);

	if (of_address_to_resource(mmsys_dev->of_node, 0, &res) != 0) {
		dev_notice(dev, "No Top resource\n");
		return 0;
	}
	pseudo_ovl->top_regs_pa = res.start;
	pseudo_ovl->top_regs = of_iomap(dev->of_node, 0);

#if IS_REACHABLE(CONFIG_MTK_CMDQ)
	if (cmdq_dev_get_client_reg(mmsys_dev, &pseudo_ovl->top_cmdq_base, 0))
		dev_dbg(dev, "get mediatek,gce-client-reg fail!\n");
#endif

	return 0;
}

static void mtk_disp_pseudo_ovl_unbind(struct device *dev,
	struct device *master,
	void *data)
{
}

static const struct component_ops mtk_disp_pseudo_ovl_component_ops = {
	.bind	= mtk_disp_pseudo_ovl_bind,
	.unbind = mtk_disp_pseudo_ovl_unbind,
};

static const struct of_device_id mtk_pseudo_ovl_dt_ids[] = {
	{
		.compatible = "mediatek,mt8195-vdo1-rdma",
		.data = (void *)PSEUDO_OVL_TYPE_RDMA,
	}, {
		.compatible = "mediatek,mt8195-vdo1-merge",
		.data = (void *)PSEUDO_OVL_TYPE_MERGE,
	},
	{},
};

static int pseudo_ovl_comp_get_id(struct device *dev, struct device_node *node,
			   enum mtk_pseudo_ovl_comp_type type)
{
	int alias_id = of_alias_get_id(node, private_comp_stem[type]);
	int ret;
	int i;

	for (i = 0; i < ARRAY_SIZE(comp_matches); i++)
		if (comp_matches[i].type == type &&
		    comp_matches[i].alias_id == alias_id)
			return i;

	dev_err(dev, "Failed to get id. type: %d, alias: %d\n", type, alias_id);
	return -EINVAL;
}

static int private_comp_init(struct device *dev, struct device_node *node,
	struct mtk_pseudo_ovl_comp *comp, enum mtk_pseudo_ovl_comp_id id)
{
	struct platform_device *comp_pdev;
	struct resource res;
	phys_addr_t base;
	int ret;
	int i;

	if (id < 0 || id >= PSEUDO_OVL_ID_MAX) {
		dev_err(dev, "Invalid component id %d\n", id);
		return -EINVAL;
	}

	comp_pdev = of_find_device_by_node(node);
	if (!comp_pdev) {
		dev_warn(dev, "can't find platform device of node:%s\n",
			 node->name);
		return -ENODEV;
	}
	comp->dev = &comp_pdev->dev;

	if (of_address_to_resource(node, 0, &res) != 0) {
		dev_notice(dev, "Missing reg in for component %s\n",
			pseudo_ovl_comp_str[id]);
		return -EINVAL;
	}
	comp->regs_pa = res.start;
	comp->regs = of_iomap(node, 0);
	comp->irq = of_irq_get(node, 0);
	comp->id = id;

	for (i = 0; i < ARRAY_SIZE(comp->clks); i++) {
		comp->clks[i] = of_clk_get(node, i);
		if (IS_ERR(comp->clks[i]))
			break;
	}

#if IS_REACHABLE(CONFIG_MTK_CMDQ)
	ret = cmdq_dev_get_client_reg(comp->dev,
				&comp->cmdq_base,
				0);
	if (ret)
		dev_info(dev, "get mediatek,gce-client-reg fail!\n");
#endif

	pm_runtime_enable(comp->dev);

	dev_info(dev, "[DRM]regs_pa:0x%lx, regs:0x%p, node:%s\n", comp->regs_pa,
			comp->regs, pseudo_ovl_comp_str[id]);

	return 0;
}


static int pseudo_ovl_comp_init(struct mtk_disp_pseudo_ovl *priv)
{
	struct device *dev = &priv->pdev->dev;
	struct device_node *node, *parent;
	int i, ret;

	parent = dev->of_node->parent;

	for_each_child_of_node(parent, node) {
		const struct of_device_id *of_id;
		enum mtk_pseudo_ovl_comp_type type;
		struct mtk_pseudo_ovl_comp *comp;
		int id;

		of_id = of_match_node(mtk_pseudo_ovl_dt_ids, node);
		if (!of_id)
			continue;

		if (!of_device_is_available(node)) {
			dev_info(dev, "Skipping disabled component %pOF\n",
				 node);
			continue;
		}

		type = (enum mtk_pseudo_ovl_comp_type)of_id->data;
		id = pseudo_ovl_comp_get_id(dev, node, type);
		if (id < 0) {
			dev_warn(dev, "Skipping unknown component %pOF\n",
				 node);
			continue;
		}

		ret = private_comp_init(dev, node, &priv->pseudo_ovl_comp[id],
				id);
		if (ret)
			return ret;
	}

	return 0;
}

static int mtk_disp_pseudo_ovl_probe(struct platform_device *pdev)
{
	struct mtk_disp_pseudo_ovl *priv;
	struct device *dev = &pdev->dev;
	struct resource res;
	int ret;
	int i;

	dev_info(dev, "%s+\n", __func__);

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (priv == NULL)
		return -ENOMEM;

	priv->pdev = pdev;

	priv->comp_id = mtk_ddp_comp_get_id(dev->of_node, MTK_DISP_PSEUDO_OVL);
	if ((int)priv->comp_id < 0) {
		dev_dbg(dev, "Failed to identify by alias: %d\n", priv->comp_id);
		return priv->comp_id;
	}

	ret = pseudo_ovl_comp_init(priv);
	if (ret) {
		dev_notice(dev, "pseudo_ovl comp init fail\n");
		return ret;
	}

	priv->data = of_device_get_match_data(dev);

	platform_set_drvdata(pdev, priv);

	ret = component_add(dev, &mtk_disp_pseudo_ovl_component_ops);
	if (ret != 0) {
		dev_notice(dev, "Failed to add component: %d\n", ret);

		for (i = PSEUDO_OVL_MDP_RDMA0; i < PSEUDO_OVL_ID_MAX; i++)
			pm_runtime_disable(priv->pseudo_ovl_comp[i].dev);
	}
	dev_info(dev, "%s-\n", __func__);
	return ret;
}

static int mtk_disp_pseudo_ovl_remove(struct platform_device *pdev)
{
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(&pdev->dev);
	int i;

	component_del(&pdev->dev, &mtk_disp_pseudo_ovl_component_ops);

	for (i = PSEUDO_OVL_MDP_RDMA0; i < PSEUDO_OVL_ID_MAX; i++)
		pm_runtime_disable(pseudo_ovl->pseudo_ovl_comp[i].dev);

	return 0;
}

static const struct pseudo_ovl_data mt8195_pseudo_ovl_driver_data = {
	.layer_nr = 4,
	.gs.read_request_type = 7,
	.gs.command_div = 1,
	.gs.ext_preutra_en = 1,
	.gs.ultra_en = 0,
	.gs.pre_ultra_en = 1,
	.gs.ext_ultra_en = 1,
	.gs.extrd_arb_max_0 = 3,
	.gs.buf_resv_size_0 = 0,
	.gs.issue_req_th_0 = 0,
	.gs.utra_h_con_0 = 156,
	.gs.ultra_l_con_0 = 104,
};

static const struct of_device_id mtk_disp_pseudo_ovl_driver_dt_match[] = {
	{ .compatible = "mediatek,mt8195-disp-pseudo-ovl",
	  .data = &mt8195_pseudo_ovl_driver_data},
	{},
};

MODULE_DEVICE_TABLE(of, mtk_disp_pseudo_ovl_driver_dt_match);

struct platform_driver mtk_disp_pseudo_ovl_driver = {
	.probe = mtk_disp_pseudo_ovl_probe,
	.remove = mtk_disp_pseudo_ovl_remove,
	.driver = {

			.name = "mediatek-disp-pseudo-ovl",
			.owner = THIS_MODULE,
			.of_match_table = mtk_disp_pseudo_ovl_driver_dt_match,
		},
};
