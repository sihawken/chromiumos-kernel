






#include <media/v4l2-common.h>
#include "regs.h"
#ifndef DIV_TRUNCATE
#define DIV_TRUNCATE(x, y) ((x) / (y))
#endif

void mp_disable_dcrop(void __iomem *base, bool async)
{
	void __iomem *dc_ctrl_addr = base + CIF_DUAL_CROP_CTRL;
	unsigned int dc_ctrl = readl(dc_ctrl_addr);

	dc_ctrl &= ~(CIF_DUAL_CROP_MP_MODE_YUV |
		     CIF_DUAL_CROP_MP_MODE_RAW);
	if (async)
		dc_ctrl |= CIF_DUAL_CROP_GEN_CFG_UPD;
	else
		dc_ctrl |= CIF_DUAL_CROP_CFG_UPD;
	dc_ctrl = readl(dc_ctrl_addr) | dc_ctrl;
	writel(dc_ctrl, dc_ctrl_addr);
}

void sp_disable_dcrop(void __iomem *base, bool async)
{
	void __iomem *dc_ctrl_addr = base + CIF_DUAL_CROP_CTRL;
	unsigned int dc_ctrl = readl(dc_ctrl_addr);

	dc_ctrl &= ~(CIF_DUAL_CROP_SP_MODE_YUV |
		     CIF_DUAL_CROP_SP_MODE_RAW);
	if (async)
		dc_ctrl |= CIF_DUAL_CROP_GEN_CFG_UPD;
	else
		dc_ctrl |= CIF_DUAL_CROP_CFG_UPD;
	dc_ctrl = readl(dc_ctrl_addr) | dc_ctrl;
	writel(dc_ctrl, dc_ctrl_addr);
}

int mp_config_dcrop(void __iomem *base, struct v4l2_rect *rect, bool async)
{
	unsigned int dc_ctrl = readl(base + CIF_DUAL_CROP_CTRL);

	writel(rect->left, base + CIF_DUAL_CROP_M_H_OFFS);
	writel(rect->top, base+ CIF_DUAL_CROP_M_V_OFFS);
	writel(rect->width, base+ CIF_DUAL_CROP_M_H_SIZE);
	writel(rect->height, base + CIF_DUAL_CROP_M_V_SIZE);
	dc_ctrl |= CIF_DUAL_CROP_MP_MODE_YUV;
	if (async)
		dc_ctrl |= CIF_DUAL_CROP_GEN_CFG_UPD;
	else
		dc_ctrl |= CIF_DUAL_CROP_CFG_UPD;
	writel(dc_ctrl, base + CIF_DUAL_CROP_CTRL);
	return 0;
}

int sp_config_dcrop(void __iomem *base, struct v4l2_rect *rect, bool async)
{
	unsigned int dc_ctrl = readl(base + CIF_DUAL_CROP_CTRL);

	writel(rect->left, base + CIF_DUAL_CROP_S_H_OFFS);
	writel(rect->top, base + CIF_DUAL_CROP_S_V_OFFS);
	writel(rect->width, base + CIF_DUAL_CROP_S_H_SIZE);
	writel(rect->height, base + CIF_DUAL_CROP_S_V_SIZE);
	dc_ctrl |= CIF_DUAL_CROP_SP_MODE_YUV;
	if (async)
		dc_ctrl |= CIF_DUAL_CROP_GEN_CFG_UPD;
	else
		dc_ctrl |= CIF_DUAL_CROP_CFG_UPD;
	writel(dc_ctrl, base + CIF_DUAL_CROP_CTRL);
	return 0;
}

void disable_rsz(void __iomem *rsz_ctrl_addr, bool async)
{
	u32 val;

	writel(0, rsz_ctrl_addr);
	if (async){
		val = readl(rsz_ctrl_addr) | CIF_RSZ_CTRL_CFG_UPD;
		writel(val, rsz_ctrl_addr);
	}
}

void mp_set_phase(void __iomem *base)
{
	/* No phase offset */
	writel(0, base + CIF_MRSZ_PHASE_HY);
	writel(0, base + CIF_MRSZ_PHASE_HC);
	writel(0, base + CIF_MRSZ_PHASE_VY);
	writel(0, base + CIF_MRSZ_PHASE_VC);
}

void sp_set_phase(void __iomem *base)
{
	/* No phase offset */
	writel(0, base + CIF_SRSZ_PHASE_HY);
	writel(0, base + CIF_SRSZ_PHASE_HC);
	writel(0, base + CIF_SRSZ_PHASE_VY);
	writel(0, base + CIF_SRSZ_PHASE_VC);
}

void mp_set_lut(void __iomem *base)
{
	int i = 0;
	
	/* Linear interpolation */
	for (i = 0; i < 64; i++) {
		writel(i, base + CIF_MRSZ_SCALE_LUT_ADDR);
		writel(i, base + CIF_MRSZ_SCALE_LUT);
	}
}

void sp_set_lut(void __iomem *base)
{
	int i = 0;

	/* Linear interpolation */
	for (i = 0; i < 64; i++) {
		writel(i, base + CIF_SRSZ_SCALE_LUT_ADDR);
		writel(i, base + CIF_SRSZ_SCALE_LUT);
	}
}

void mp_dump_rsz_regs(void __iomem *base)
{
	pr_info("MRSZ_CTRL 0x%08x/0x%08x\n"
			"MRSZ_SCALE_HY %d/%d\n"
			"MRSZ_SCALE_HCB %d/%d\n"
			"MRSZ_SCALE_HCR %d/%d\n"
			"MRSZ_SCALE_VY %d/%d\n"
			"MRSZ_SCALE_VC %d/%d\n"
			"MRSZ_PHASE_HY %d/%d\n"
			"MRSZ_PHASE_HC %d/%d\n"
			"MRSZ_PHASE_VY %d/%d\n"
			"MRSZ_PHASE_VC %d/%d\n",
			readl(base + CIF_MRSZ_CTRL),
			readl(base + CIF_MRSZ_CTRL_SHD),
			readl(base + CIF_MRSZ_SCALE_HY),
			readl(base + CIF_MRSZ_SCALE_HY_SHD),
			readl(base + CIF_MRSZ_SCALE_HCB),
			readl(base + CIF_MRSZ_SCALE_HCB_SHD),
			readl(base + CIF_MRSZ_SCALE_HCR),
			readl(base + CIF_MRSZ_SCALE_HCR_SHD),
			readl(base + CIF_MRSZ_SCALE_VY),
			readl(base + CIF_MRSZ_SCALE_VY_SHD),
			readl(base + CIF_MRSZ_SCALE_VC),
			readl(base + CIF_MRSZ_SCALE_VC_SHD),
			readl(base + CIF_MRSZ_PHASE_HY),
			readl(base + CIF_MRSZ_PHASE_HY_SHD),
			readl(base + CIF_MRSZ_PHASE_HC),
			readl(base + CIF_MRSZ_PHASE_HC_SHD),
			readl(base + CIF_MRSZ_PHASE_VY),
			readl(base + CIF_MRSZ_PHASE_VY_SHD),
			readl(base + CIF_MRSZ_PHASE_VC),
			readl(base + CIF_MRSZ_PHASE_VC_SHD));
}

void sp_dump_rsz_regs(void __iomem *base)
{
	pr_info("SRSZ_CTRL 0x%08x/0x%08x\n"
			"SRSZ_SCALE_HY %d/%d\n"
			"SRSZ_SCALE_HCB %d/%d\n"
			"SRSZ_SCALE_HCR %d/%d\n"
			"SRSZ_SCALE_VY %d/%d\n"
			"SRSZ_SCALE_VC %d/%d\n"
			"SRSZ_PHASE_HY %d/%d\n"
			"SRSZ_PHASE_HC %d/%d\n"
			"SRSZ_PHASE_VY %d/%d\n"
			"SRSZ_PHASE_VC %d/%d\n",
			readl(base + CIF_SRSZ_CTRL),
			readl(base + CIF_SRSZ_CTRL_SHD),
			readl(base + CIF_SRSZ_SCALE_HY),
			readl(base + CIF_SRSZ_SCALE_HY_SHD),
			readl(base + CIF_SRSZ_SCALE_HCB),
			readl(base + CIF_SRSZ_SCALE_HCB_SHD),
			readl(base + CIF_SRSZ_SCALE_HCR),
			readl(base + CIF_SRSZ_SCALE_HCR_SHD),
			readl(base + CIF_SRSZ_SCALE_VY),
			readl(base + CIF_SRSZ_SCALE_VY_SHD),
			readl(base + CIF_SRSZ_SCALE_VC),
			readl(base + CIF_SRSZ_SCALE_VC_SHD),
			readl(base + CIF_SRSZ_PHASE_HY),
			readl(base + CIF_SRSZ_PHASE_HY_SHD),
			readl(base + CIF_SRSZ_PHASE_HC),
			readl(base + CIF_SRSZ_PHASE_HC_SHD),
			readl(base + CIF_SRSZ_PHASE_VY),
			readl(base + CIF_SRSZ_PHASE_VY_SHD),
			readl(base + CIF_SRSZ_PHASE_VC),
			readl(base + CIF_SRSZ_PHASE_VC_SHD));
}

static void set_scale(	void __iomem *scale_hy_addr, void __iomem *scale_hcr_addr, void __iomem *scale_hcb_addr,
	void __iomem *scale_vy_addr, void __iomem *scale_vc_addr, void __iomem *rsz_ctrl_addr,
	struct rkisp1_win *in_y, struct rkisp1_win *in_c, struct rkisp1_win *out_y, struct rkisp1_win *out_c)
{
	u32 scale_hy, scale_hc, scale_vy, scale_vc, rsz_ctrl = 0;

	if (in_y->w < out_y->w) {
		rsz_ctrl |= CIF_RSZ_CTRL_SCALE_HY_ENABLE |CIF_RSZ_CTRL_SCALE_HY_UP;
		scale_hy = DIV_TRUNCATE((in_y->w - 1) * CIF_RSZ_SCALER_BYPASS, out_y->w - 1);
		writel(scale_hy, scale_hy_addr);
	} else if (in_y->w > out_y->w) {
		rsz_ctrl |= CIF_RSZ_CTRL_SCALE_HY_ENABLE;
		scale_hy = DIV_TRUNCATE((out_y->w - 1) * CIF_RSZ_SCALER_BYPASS, in_y->w - 1) + 1;
		writel(scale_hy, scale_hy_addr);
	}
	if (in_c->w < out_c->w) {
		rsz_ctrl |= CIF_RSZ_CTRL_SCALE_HC_ENABLE |CIF_RSZ_CTRL_SCALE_HC_UP;
		scale_hc = DIV_TRUNCATE((in_c->w - 1) * CIF_RSZ_SCALER_BYPASS, out_c->w - 1);
		writel(scale_hc, scale_hcb_addr);
		writel(scale_hc, scale_hcr_addr);
	} else if (in_c->w > out_c->w) {
		rsz_ctrl |= CIF_RSZ_CTRL_SCALE_HC_ENABLE;
		scale_hc = DIV_TRUNCATE((out_c->w - 1) * CIF_RSZ_SCALER_BYPASS, in_c->w - 1) + 1;
		writel(scale_hc, scale_hcb_addr);
		writel(scale_hc, scale_hcr_addr);
	}

	if (in_y->h < out_y->h) {
		rsz_ctrl |= CIF_RSZ_CTRL_SCALE_VY_ENABLE |CIF_RSZ_CTRL_SCALE_VY_UP;
		scale_vy = DIV_TRUNCATE((in_y->h - 1) * CIF_RSZ_SCALER_BYPASS, out_y->h - 1);
		writel(scale_vy, scale_vy_addr);
	} else if (in_y->h > out_y->h) {
		rsz_ctrl |= CIF_RSZ_CTRL_SCALE_VY_ENABLE;
		scale_vy = DIV_TRUNCATE((out_y->h - 1) * CIF_RSZ_SCALER_BYPASS, in_y->h - 1) + 1;
		writel(scale_vy, scale_vy_addr);
	}

	if (in_c->h < out_c->h) {
		rsz_ctrl |= CIF_RSZ_CTRL_SCALE_VC_ENABLE |CIF_RSZ_CTRL_SCALE_VC_UP;
		scale_vc = DIV_TRUNCATE((in_c->h - 1) * CIF_RSZ_SCALER_BYPASS, out_c->h - 1);
		writel(scale_vc, scale_vc_addr);
	} else if (in_c->h > out_c->h) {
		rsz_ctrl |= CIF_RSZ_CTRL_SCALE_VC_ENABLE;
		scale_vc = DIV_TRUNCATE((out_c->h - 1) * CIF_RSZ_SCALER_BYPASS, in_c->h - 1) + 1;
		writel(scale_vc, scale_vc_addr);
	}

	writel(rsz_ctrl, rsz_ctrl_addr);

}

void mp_set_scale(void __iomem *base, struct rkisp1_win *in_y, struct rkisp1_win *in_c, struct rkisp1_win *out_y, struct rkisp1_win *out_c)
{
	void __iomem *scale_hy_addr = base + CIF_MRSZ_SCALE_HY;
	void __iomem *scale_hcr_addr = base + CIF_MRSZ_SCALE_HCR;
	void __iomem *scale_hcb_addr = base + CIF_MRSZ_SCALE_HCB;
	void __iomem *scale_vy_addr = base + CIF_MRSZ_SCALE_VY;
	void __iomem *scale_vc_addr = base + CIF_MRSZ_SCALE_VC;
	void __iomem *rsz_ctrl_addr = base + CIF_MRSZ_CTRL;

	set_scale(scale_hy_addr, scale_hcr_addr, scale_hcb_addr,
		scale_vy_addr, scale_vc_addr, rsz_ctrl_addr, in_y, in_c, out_y, out_c);

}

void sp_set_scale(void __iomem *base, struct rkisp1_win *in_y, struct rkisp1_win *in_c, struct rkisp1_win *out_y, struct rkisp1_win *out_c)
{
	void __iomem *scale_hy_addr = base + CIF_SRSZ_SCALE_HY;
	void __iomem *scale_hcr_addr = base + CIF_SRSZ_SCALE_HCR;
	void __iomem *scale_hcb_addr = base + CIF_SRSZ_SCALE_HCB;
	void __iomem *scale_vy_addr = base + CIF_SRSZ_SCALE_VY;
	void __iomem *scale_vc_addr = base + CIF_SRSZ_SCALE_VC;
	void __iomem *rsz_ctrl_addr = base + CIF_SRSZ_CTRL;

	set_scale(scale_hy_addr, scale_hcr_addr, scale_hcb_addr,
		scale_vy_addr, scale_vc_addr, rsz_ctrl_addr, in_y, in_c, out_y, out_c);
}

void mp_update_reg(void __iomem *base)
{
	void *addr = base + CIF_MRSZ_CTRL;
	u32 val = readl(addr)  | CIF_RSZ_CTRL_CFG_UPD;
	writel(val, addr);
}

void sp_update_reg(void __iomem *base)
{
	void *addr = base + CIF_SRSZ_CTRL;
	u32 val = readl(addr)  | CIF_RSZ_CTRL_CFG_UPD;
	writel(val, addr);
}

void mp_set_chain_mode(void __iomem *base)
{
	u32 dpcl = readl(base + CIF_VI_DPCL);

	dpcl |= CIF_VI_DPCL_CHAN_MODE_MP;
	writel(dpcl, base + CIF_VI_DPCL);
}

void sp_set_chain_mode(void __iomem *base)
{
	u32 dpcl = readl(base + CIF_VI_DPCL);

	dpcl |= CIF_VI_DPCL_CHAN_MODE_SP;
	writel(dpcl, base + CIF_VI_DPCL);
}

void mp_mux_set_mi(void __iomem *base)
{
	u32 dpcl = readl(base + CIF_VI_DPCL);

	dpcl |= CIF_VI_DPCL_MP_MUX_MRSZ_MI;
	writel(dpcl, base + CIF_VI_DPCL);
}





