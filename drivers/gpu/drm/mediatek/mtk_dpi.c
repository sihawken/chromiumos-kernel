// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/clk.h>
#include <linux/component.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/media-bus-format.h>
#include <linux/of.h>
#include <linux/of_graph.h>
#include <linux/of_device.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/pinctrl/consumer.h>
// #include <linux/soc/mediatek/mtk-mmsys.h>
#include <linux/types.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_crtc_helper.h>

#include <drm/drm_atomic_helper.h>
#include <drm/drm_bridge.h>
#include <drm/drm_bridge_connector.h>
#include <drm/drm_crtc.h>
#include <drm/drm_edid.h>
#include <drm/drm_of.h>
#include <drm/drm_simple_kms_helper.h>
// #include <drm/drm_dsc.h>
// #include <drm/display/drm_hdcp_helper.h>

// #ifndef DRM_CMDQ_DISABLE
// #include <linux/soc/mediatek/mtk-cmdq-ext.h>
// #else
// #include "mtk-cmdq-ext.h"
// #endif
#include <video/videomode.h>

// #include "mtk_drm_crtc.h"
// #include "mtk_drm_ddp_comp.h"
// #include "mtk_dump.h"
// #include "mtk_drm_mmp.h"
// #include "mtk_drm_gem.h"
// #include "mtk_drm_fb.h"
#include "mtk_dp.h"

#define DP_EN                             0x0000
#define DP_CONTROLLER_EN BIT(0)
#define CON_FLD_DP_EN		REG_FLD_MSB_LSB(0, 0)

#define DP_RST                            0x0004
#define RST				BIT(0)
#define CON_FLD_DP_RST			REG_FLD_MSB_LSB(0, 0)
#define CON_FLD_DP_RST_SEL		REG_FLD_MSB_LSB(16, 16)

#define DP_INTEN                          0x0008
#define INT_TARGET_LINE_EN BIT(3)
#define INT_UNDERFLOW_EN BIT(2)
#define INT_VDE_EN BIT(1)
#define INT_VSYNC_EN BIT(0)

#define DP_INTSTA                         0x000C
#define INTSTA_TARGET_LINE BIT(3)
#define INTSTA_UNDERFLOW BIT(2)
#define INTSTA_VDE BIT(1)
#define INTSTA_VSYNC BIT(0)

#define DP_CON                            0x0010
#define BG_ENABLE			BIT(0)
#define IN_RB_SWAP			BIT(1)
#define INTL_EN				BIT(2)
#define TDFP_EN				BIT(3)
#define CLPF_EN				BIT(4)
// #define YUV422_EN			BIT(5)
#define CSC_ENABLE			BIT(6)
#define R601_SEL			BIT(7)
#define EMBSYNC_EN			BIT(8)
#define VS_LODD_EN			BIT(16)
#define VS_LEVEN_EN			BIT(17)
#define VS_RODD_EN			BIT(18)
#define VS_REVEN			BIT(19)
#define FAKE_DE_LODD			BIT(20)
#define FAKE_DE_LEVEN			BIT(21)
#define FAKE_DE_RODD			BIT(22)
#define FAKE_DE_REVEN			BIT(23)
#define DPINTF_YUV422_EN		BIT(24)
#define DPINTF_CSC_ENABLE		BIT(26)
#define DPINTF_INPUT_2P_EN		BIT(29)
#define CON_FLD_DP_BG_EN		REG_FLD_MSB_LSB(0, 0)
#define CON_FLD_DP_INTL_EN		REG_FLD_MSB_LSB(2, 2)

#define DP_OUTPUT_SETTING                 0x0014
#define CH_SWAP				0
#define DPINTF_CH_SWAP			1
#define CH_SWAP_MASK			(0x7 << 0)
#define SWAP_RGB			0x00
#define SWAP_GBR			0x01
#define SWAP_BRG			0x02
#define SWAP_RBG			0x03
#define SWAP_GRB			0x04
#define SWAP_BGR			0x05
#define BIT_SWAP			BIT(3)
#define B_MASK				BIT(4)
#define G_MASK				BIT(5)
#define R_MASK				BIT(6)
#define DE_MASK				BIT(8)
#define HS_MASK				BIT(9)
#define VS_MASK				BIT(10)
#define DE_POL				BIT(12)
#define HSYNC_POL			BIT(13)
#define VSYNC_POL			BIT(14)
#define CK_POL				BIT(15)
#define OEN_OFF				BIT(16)
#define EDGE_SEL			BIT(17)
#define OUT_BIT				18
#define OUT_BIT_MASK			(0x3 << 18)
#define OUT_BIT_8			0x00
#define OUT_BIT_10			0x01
#define OUT_BIT_12			0x02
#define OUT_BIT_16			0x03
#define YC_MAP				20
#define YC_MAP_MASK			(0x7 << 20)
#define YC_MAP_RGB			0x00
#define YC_MAP_CYCY			0x04
#define YC_MAP_YCYC			0x05
#define YC_MAP_CY			0x06
#define YC_MAP_YC			0x07

#define DP_SIZE                           0x0018
#define HSIZE				0
#define HSIZE_MASK			(0x1FFF << 0)
#define DPINTF_HSIZE_MASK		(0xFFFF << 0)
#define VSIZE				16
#define VSIZE_MASK			(0x1FFF << 16)
#define DPINTF_VSIZE_MASK		(0xFFFF << 16)

#define DP_DDR_SETTING					0x001C
#define DDR_EN				BIT(0)
#define DDDR_SEL			BIT(1)
#define DDR_4PHASE			BIT(2)
#define DDR_WIDTH			(0x3 << 4)
#define DDR_PAD_MODE			(0x1 << 8)

#define DP_TGEN_HWIDTH                    0x0020
#define HPW				0
#define HPW_MASK			(0xFFF << 0)
#define DPINTF_HPW_MASK			(0xFFFF << 0)

#define DP_TGEN_HPORCH                    0x0024
#define HBP				0
#define HBP_MASK			(0xFFF << 0)
#define DPINTF_HBP_MASK			(0xFFFF << 0)
#define HFP				16
#define HFP_MASK			(0xFFF << 16)
#define DPINTF_HFP_MASK			(0xFFFF << 16)

#define DP_TGEN_VWIDTH                    0x0028

#define DP_TGEN_VPORCH                    0x002C
#define VSYNC_WIDTH_SHIFT		0
#define VSYNC_WIDTH_MASK		(0xFFF << 0)
#define DPINTF_VSYNC_WIDTH_MASK		(0xFFFF << 0)
#define VSYNC_HALF_LINE_SHIFT		16
#define VSYNC_HALF_LINE_MASK		BIT(16)
#define VSYNC_BACK_PORCH_SHIFT		0
#define VSYNC_BACK_PORCH_MASK		(0xFFF << 0)
#define DPINTF_VSYNC_BACK_PORCH_MASK	(0xFFFF << 0)
#define VSYNC_FRONT_PORCH_SHIFT		16
#define VSYNC_FRONT_PORCH_MASK		(0xFFF << 16)
#define DPINTF_VSYNC_FRONT_PORCH_MASK	(0xFFFF << 16)

#define DP_BG_HCNTL                       0x0030
#define DP_BG_VCNTL                       0x0034
#define DP_BG_COLOR                       0x0038
#define DP_FIFO_CTL                       0x003C

#define DP_STATUS                         0x0040
#define DP_BUSY BIT(24)

#define DP_DCM                            0x004C
#define DP_DUMMY                          0x0050

#define DP_YUV							0x0054
	#define YUV422_EN						BIT(2)
	#define YUV_EN							BIT(0)

#define DP_TGEN_VWIDTH_LEVEN              0x0068
#define DP_TGEN_VPORCH_LEVEN              0x006C
#define DP_TGEN_VWIDTH_RODD               0x0070
#define DP_TGEN_VPORCH_RODD               0x0074
#define DP_TGEN_VWIDTH_REVEN              0x0078
#define DP_TGEN_VPORCH_REVEN              0x007C

#define DP_INTF_Y_LIMIT		0x98
#define Y_LIMINT_BOT			0
#define Y_LIMINT_BOT_MASK		(0xFFF << 0)
#define Y_LIMINT_TOP			16
#define Y_LIMINT_TOP_MASK		(0xFFF << 16)

#define DP_INTF_C_LIMIT		0x9C
#define C_LIMIT_BOT			0
#define C_LIMIT_BOT_MASK		(0xFFF << 0)
#define C_LIMIT_TOP			16
#define C_LIMIT_TOP_MASK		(0xFFF << 16)

#define DP_INTF_MATRIX_SET		0xB4
#define INT_MATRIX_SEL_MASK		GENMASK(4, 0)
#define MATRIX_SEL_RGB_TO_JPEG		0
#define MATRIX_SEL_RGB_TO_BT601		2

#define DP_MUTEX_VSYNC_SETTING            0x00E0
#define DP_SHEUDO_REG_UPDATE              0x00E4
#define DP_INTERNAL_DCM_DIS               0x00E8
#define DP_TARGET_LINE                    0x00F0
#define DP_CHKSUM_EN                      0x0100
#define DP_CHKSUM0                        0x0104
#define DP_CHKSUM1                        0x0108
#define DP_CHKSUM2                        0x010C
#define DP_CHKSUM3                        0x0110
#define DP_CHKSUM4                        0x0114
#define DP_CHKSUM5                        0x0118
#define DP_CHKSUM6                        0x011C
#define DP_CHKSUM7                        0x0120

#define DP_PATTERN_CTRL0                  0x0F00
#define DP_PATTERN_EN                 BIT(0)
#define DP_PATTERN_COLOR_BAR          BIT(6)

#define DP_PATTERN_CTRL1                  0x0F04

static const struct of_device_id mtk_dp_intf_driver_dt_match[];

struct mutex dp_intf_lock;

enum mtk_dp_intf_polarity {
	MTK_DP_INTF_POLARITY_RISING,
	MTK_DP_INTF_POLARITY_FALLING,
};

struct mtk_dp_intf_polarities {
	enum mtk_dp_intf_polarity de_pol;
	enum mtk_dp_intf_polarity ck_pol;
	enum mtk_dp_intf_polarity hsync_pol;
	enum mtk_dp_intf_polarity vsync_pol;
};

struct mtk_dp_intf_sync_param {
	u32 sync_width;
	u32 front_porch;
	u32 back_porch;
	bool shift_half_line;
};

struct mtk_dp_intf_yc_limit {
	u16 y_top;
	u16 y_bottom;
	u16 c_top;
	u16 c_bottom;
};

enum mtk_dp_intf_out_bit_num {
	MTK_DP_INTF_OUT_BIT_NUM_8BITS,
	MTK_DP_INTF_OUT_BIT_NUM_10BITS,
	MTK_DP_INTF_OUT_BIT_NUM_12BITS,
	MTK_DP_INTF_OUT_BIT_NUM_16BITS
};

enum mtk_dp_intf_out_yc_map {
	MTK_DP_INTF_OUT_YC_MAP_RGB,
	MTK_DP_INTF_OUT_YC_MAP_CYCY,
	MTK_DP_INTF_OUT_YC_MAP_YCYC,
	MTK_DP_INTF_OUT_YC_MAP_CY,
	MTK_DP_INTF_OUT_YC_MAP_YC
};

enum mtk_dp_intf_out_channel_swap {
	MTK_DP_INTF_OUT_CHANNEL_SWAP_RGB,
	MTK_DP_INTF_OUT_CHANNEL_SWAP_GBR,
	MTK_DP_INTF_OUT_CHANNEL_SWAP_BRG,
	MTK_DP_INTF_OUT_CHANNEL_SWAP_RBG,
	MTK_DP_INTF_OUT_CHANNEL_SWAP_GRB,
	MTK_DP_INTF_OUT_CHANNEL_SWAP_BGR
};

enum mtk_dp_intf_out_color_format {
	MTK_DP_INTF_COLOR_FORMAT_RGB,
	MTK_DP_INTF_COLOR_FORMAT_YCBCR_422
};

enum TVDPLL_CLK {
	TVDPLL_PLL = 0,
	TVDPLL_D2 = 1,
	TVDPLL_D4 = 2,
	TVDPLL_D8 = 3,
	TVDPLL_D16 = 4,
};

/**
 * struct mtk_dp_intf - DP_INTF driver structure
 * @ddp_comp - structure containing type enum and hardware resources
 */
struct mtk_dp_intf {
	// struct mtk_ddp_comp	 ddp_comp;
	struct device *dev;
	// struct device *mmsys_dev;
	struct mtk_dp_intf_driver_data *driver_data;
	struct drm_encoder encoder;
	struct drm_connector conn;
	struct drm_bridge bridge;
	struct drm_bridge *next_bridge;
	void __iomem *regs;
	struct clk *hf_fmm_ck;
	struct clk *hf_fdp_ck;
	struct clk *pclk;
	struct clk *pclk_src[5];
	int irq;
	struct drm_display_mode mode;
	int enable;
	int res;

	// const struct mtk_dp_intf_conf *conf;
	enum mtk_dp_intf_out_color_format color_format;
	enum mtk_dp_intf_out_yc_map yc_map;
	enum mtk_dp_intf_out_bit_num bit_num;
	enum mtk_dp_intf_out_channel_swap channel_swap;
	// struct pinctrl *pinctrl;
	// struct pinctrl_state *pins_gpio;
	// struct pinctrl_state *pins_dpi;
	u32 output_fmt;
	int refcount;
	bool dsc_enable;
	// struct drm_dsc_config dsc_config;
};

/**
 * struct mtk_DP_INTF_conf - Configuration of mediatek DP_INTF.
 * @cal_factor: Callback function to calculate factor value.
 * @reg_h_fre_con: Register address of frequency control.
 * @max_clock_khz: Max clock frequency supported for this SoCs in khz units.
 * @edge_sel_en: Enable of edge selection.
 * @output_fmts: Array of supported output formats.
 * @num_output_fmts: Quantity of supported output formats.
 * @is_ck_de_pol: Support CK/DE polarity.
 * @swap_input_support: Support input swap function.
 * @support_direct_pin: IP supports direct connection to DP_INTF panels.
 * @input_2pixel: Input pixel of dp_intf is 2 pixel per round, so enable this
 *		  config to enable this feature.
 * @dimension_mask: Mask used for HWIDTH, HPORCH, VSYNC_WIDTH and VSYNC_PORCH
 *		    (no shift).
 * @hvsize_mask: Mask of HSIZE and VSIZE mask (no shift).
 * @channel_swap_shift: Shift value of channel swap.
 * @yuv422_en_bit: Enable bit of yuv422.
 * @csc_enable_bit: Enable bit of CSC.
 * @pixels_per_iter: Quantity of transferred pixels per iteration.
 * @edge_cfg_in_mmsys: If the edge configuration for DP_INTF's output needs to be set in MMSYS.
 */
struct mtk_dp_intf_driver_data {
	const u32 reg_cmdq_ofs;
	// s32 (*poll_for_idle)(struct mtk_dp_intf *dp_intf,
	// 	struct cmdq_pkt *handle);
	// irqreturn_t (*irq_handler)(int irq, void *dev_id);
	// unsigned int (*cal_factor)(int clock);
	u32 reg_h_fre_con;
	u32 max_clock_khz;
	bool edge_sel_en;
	const u32 *output_fmts;
	u32 num_output_fmts;
	bool is_ck_de_pol;
	bool swap_input_support;
	bool support_direct_pin;
	bool input_2pixel;
	u32 dimension_mask;
	u32 hvsize_mask;
	u32 channel_swap_shift;
	u32 yuv422_en_bit;
	u32 csc_enable_bit;
	u32 pixels_per_iter;
	bool edge_cfg_in_mmsys;
	bool no_next_bridge;
	bool dsc_support;
};

// #define mt_reg_sync_writel(v, a) \
// 	do {    \
// 		__raw_writel((v), (void __force __iomem *)((a)));   \
// 		mb();  /*make sure register access in order */ \
// 	} while (0)

// #define DISP_REG_SET(handle, reg32, val) \
// 	do { \
// 		if (handle == NULL) { \
// 			mt_reg_sync_writel(val, (unsigned long *)(reg32));\
// 		} \
// 	} while (0)

// #ifdef IF_ZERO
// #define DISP_REG_SET_FIELD(handle, field, reg32, val)  \
// 	do {  \
// 		if (handle == NULL) { \
// 			unsigned int regval; \
// 			regval = __raw_readl((unsigned long *)(reg32)); \
// 			regval  = (regval & ~REG_FLD_MASK(field)) | \
// 				(REG_FLD_VAL((field), (val))); \
// 			mt_reg_sync_writel(regval, (reg32));  \
// 		} \
// 	} while (0)
// #else
// #define DISP_REG_SET_FIELD(handle, field, reg32, val)  \
// 	do {  \
// 		if (handle == NULL) { \
// 			unsigned int regval; \
// 			regval = readl((unsigned long *)(reg32)); \
// 			regval  = (regval & ~REG_FLD_MASK(field)) | \
// 				(REG_FLD_VAL((field), (val))); \
// 			writel(regval, (reg32));  \
// 		} \
// 	} while (0)

// #endif

// static int irq_intsa;
// static int irq_vdesa;
// static int irq_underflowsa;
// static int irq_tl;
static struct mtk_dp_intf *g_dp_intf;
// static unsigned int dp_prepare_cnt;

// void mhal_DPTx_ModeCopy(struct drm_display_mode *mode)
// {
// 	drm_mode_copy(&g_dp_intf->mode, mode);
// 	DDPMSG("[DPTX] %s Htt=%d Vtt=%d Ha=%d Va=%d\n", __func__, g_dp_intf->mode.htotal,
// 		g_dp_intf->mode.vtotal, g_dp_intf->mode.hdisplay, g_dp_intf->mode.vdisplay);
// }

static inline struct mtk_dp_intf *bridge_to_dp_intf(struct drm_bridge *b)
{
	return container_of(b, struct mtk_dp_intf, bridge);
}

// static inline struct mtk_dp_intf *comp_to_dp_intf(struct mtk_ddp_comp *comp)
// {
// 	return container_of(comp, struct mtk_dp_intf, ddp_comp);
// }

/* static void mtk_dp_intf_read(struct mtk_dp_intf *dp_intf, u32 offset)
{
	u32 tmp = readl(dp_intf->regs + offset);
	DPTXFUNC("offset 0x%X value 0x%x\n", offset, tmp);
} */

static void mtk_dp_intf_mask(struct mtk_dp_intf *dp_intf, u32 offset, u32 val, u32 mask)
{
	u32 tmp = readl(dp_intf->regs + offset) & ~mask;

	tmp |= (val & mask);
	writel(tmp, dp_intf->regs + offset);
}

// int mtk_dp_intf_dump(struct mtk_ddp_comp *comp)
// {
// 	void __iomem *baddr = comp->regs;
// 	// int i;

// 	// for (i = 0; i < 1000; i += 0xf)
// 	// 	DPTXFUNC("offset 0x%x \n", readl(baddr + i));

// 	DDPDUMP("== %s REGS ==\n", mtk_dump_comp_str(comp));
// 	DDPDUMP("(0x0000) DP_EN                 =0x%x\n",
// 			readl(baddr + DP_EN));
// 	DDPDUMP("(0x0004) DP_RST                =0x%x\n",
// 			readl(baddr + DP_RST));
// 	DDPDUMP("(0x0008) DP_INTEN              =0x%x\n",
// 			readl(baddr + DP_INTEN));
// 	DDPDUMP("(0x000C) DP_INTSTA             =0x%x\n",
// 			readl(baddr + DP_INTSTA));
// 	DDPDUMP("(0x0010) DP_CON                =0x%x\n",
// 			readl(baddr + DP_CON));
// 	DDPDUMP("(0x0014) DP_OUTPUT_SETTING     =0x%x\n",
// 			readl(baddr + DP_OUTPUT_SETTING));
// 	DDPDUMP("(0x0018) DP_SIZE               =0x%x\n",
// 			readl(baddr + DP_SIZE));
// 	DDPDUMP("(0x0020) DP_TGEN_HWIDTH        =0x%x\n",
// 			readl(baddr + DP_TGEN_HWIDTH));
// 	DDPDUMP("(0x0024) DP_TGEN_HPORCH        =0x%x\n",
// 			readl(baddr + DP_TGEN_HPORCH));
// 	DDPDUMP("(0x0028) DP_TGEN_VWIDTH        =0x%x\n",
// 			readl(baddr + DP_TGEN_VWIDTH));
// 	DDPDUMP("(0x002C) DP_TGEN_VPORCH        =0x%x\n",
// 			readl(baddr + DP_TGEN_VPORCH));
// 	DDPDUMP("(0x0030) DP_BG_HCNTL           =0x%x\n",
// 			readl(baddr + DP_BG_HCNTL));
// 	DDPDUMP("(0x0034) DP_BG_VCNTL           =0x%x\n",
// 			readl(baddr + DP_BG_VCNTL));
// 	DDPDUMP("(0x0038) DP_BG_COLOR           =0x%x\n",
// 			readl(baddr + DP_BG_COLOR));
// 	DDPDUMP("(0x003C) DP_FIFO_CTL           =0x%x\n",
// 			readl(baddr + DP_FIFO_CTL));
// 	DDPDUMP("(0x0040) DP_STATUS             =0x%x\n",
// 			readl(baddr + DP_STATUS));
// 	DDPDUMP("(0x004C) DP_DCM                =0x%x\n",
// 			readl(baddr + DP_DCM));
// 	DDPDUMP("(0x0050) DP_DUMMY              =0x%x\n",
// 			readl(baddr + DP_DUMMY));
// 	DDPDUMP("(0x0068) DP_TGEN_VWIDTH_LEVEN  =0x%x\n",
// 			readl(baddr + DP_TGEN_VWIDTH_LEVEN));
// 	DDPDUMP("(0x006C) DP_TGEN_VPORCH_LEVEN  =0x%x\n",
// 			readl(baddr + DP_TGEN_VPORCH_LEVEN));
// 	DDPDUMP("(0x0070) DP_TGEN_VWIDTH_RODD   =0x%x\n",
// 			readl(baddr + DP_TGEN_VWIDTH_RODD));
// 	DDPDUMP("(0x0074) DP_TGEN_VPORCH_RODD   =0x%x\n",
// 			readl(baddr + DP_TGEN_VPORCH_RODD));
// 	DDPDUMP("(0x0078) DP_TGEN_VWIDTH_REVEN  =0x%x\n",
// 			readl(baddr + DP_TGEN_VWIDTH_REVEN));
// 	DDPDUMP("(0x007C) DP_TGEN_VPORCH_REVEN  =0x%x\n",
// 			readl(baddr + DP_TGEN_VPORCH_REVEN));
// 	DDPDUMP("(0x00E0) DP_MUTEX_VSYNC_SETTING=0x%x\n",
// 			readl(baddr + DP_MUTEX_VSYNC_SETTING));
// 	DDPDUMP("(0x00E4) DP_SHEUDO_REG_UPDATE  =0x%x\n",
// 			readl(baddr + DP_SHEUDO_REG_UPDATE));
// 	DDPDUMP("(0x00E8) DP_INTERNAL_DCM_DIS   =0x%x\n",
// 			readl(baddr + DP_INTERNAL_DCM_DIS));
// 	DDPDUMP("(0x00F0) DP_TARGET_LINE        =0x%x\n",
// 			readl(baddr + DP_TARGET_LINE));
// 	DDPDUMP("(0x0100) DP_CHKSUM_EN          =0x%x\n",
// 			readl(baddr + DP_CHKSUM_EN));
// 	DDPDUMP("(0x0104) DP_CHKSUM0            =0x%x\n",
// 			readl(baddr + DP_CHKSUM0));
// 	DDPDUMP("(0x0108) DP_CHKSUM1            =0x%x\n",
// 			readl(baddr + DP_CHKSUM1));
// 	DDPDUMP("(0x010C) DP_CHKSUM2            =0x%x\n",
// 			readl(baddr + DP_CHKSUM2));
// 	DDPDUMP("(0x0110) DP_CHKSUM3            =0x%x\n",
// 			readl(baddr + DP_CHKSUM3));
// 	DDPDUMP("(0x0114) DP_CHKSUM4            =0x%x\n",
// 			readl(baddr + DP_CHKSUM4));
// 	DDPDUMP("(0x0118) DP_CHKSUM5            =0x%x\n",
// 			readl(baddr + DP_CHKSUM5));
// 	DDPDUMP("(0x011C) DP_CHKSUM6            =0x%x\n",
// 			readl(baddr + DP_CHKSUM6));
// 	DDPDUMP("(0x0120) DP_CHKSUM7            =0x%x\n",
// 			readl(baddr + DP_CHKSUM7));
// 	DDPDUMP("(0x0F00) DP_PATTERN_CTRL0      =0x%x\n",
// 			readl(baddr + DP_PATTERN_CTRL0));
// 	DDPDUMP("(0x0F04) DP_PATTERN_CTRL1      =0x%x\n",
// 			readl(baddr + DP_PATTERN_CTRL1));

// 	return 0;
// }

static void mtk_dp_intf_destroy_conn_enc(struct mtk_dp_intf *dp_intf)
{
	// DDPFUNC();
}

static void mtk_dp_intf_enable(struct mtk_dp_intf *dp_intf)
{
	dev_info(dp_intf->dev, "enable dp_intf");
	mtk_dp_intf_mask(dp_intf, DP_EN, DP_CONTROLLER_EN, DP_CONTROLLER_EN);
	//mtk_dp_intf_mask(dp_intf, DP_PATTERN_CTRL0, DP_PATTERN_EN, DP_PATTERN_EN);
	//mtk_dp_intf_mask(dp_intf, DP_PATTERN_CTRL0, DP_PATTERN_COLOR_BAR, DP_PATTERN_COLOR_BAR);
}

static void mtk_dp_intf_disable(struct mtk_dp_intf *dp_intf)
{
	mtk_dp_intf_mask(dp_intf, DP_EN, 0, DP_CONTROLLER_EN);
}

static void mtk_dp_intf_sw_reset(struct mtk_dp_intf *dp_intf, bool reset)
{
	mtk_dp_intf_mask(dp_intf, DP_RST, reset ? RST : 0, RST);
}

static void mtk_dp_intf_config_pol(struct mtk_dp_intf *dp_intf,
			       struct mtk_dp_intf_polarities *dp_intf_pol)
{
	unsigned int pol;
	unsigned int mask;

	mask = HSYNC_POL | VSYNC_POL;
	pol = (dp_intf_pol->hsync_pol == MTK_DP_INTF_POLARITY_RISING ? 0 : HSYNC_POL) |
	      (dp_intf_pol->vsync_pol == MTK_DP_INTF_POLARITY_RISING ? 0 : VSYNC_POL);
	if (dp_intf->driver_data->is_ck_de_pol) {
		mask |= CK_POL | DE_POL;
		pol |= (dp_intf_pol->ck_pol == MTK_DP_INTF_POLARITY_RISING ?
			0 : CK_POL) |
		       (dp_intf_pol->de_pol == MTK_DP_INTF_POLARITY_RISING ?
			0 : DE_POL);
	}

	mtk_dp_intf_mask(dp_intf, DP_OUTPUT_SETTING, pol, mask);
}

static void mtk_dp_intf_config_hsync(struct mtk_dp_intf *dp_intf,
				 struct mtk_dp_intf_sync_param *sync)
{
	mtk_dp_intf_mask(dp_intf, DP_TGEN_HWIDTH, sync->sync_width << HPW,
		     dp_intf->driver_data->dimension_mask << HPW);
	mtk_dp_intf_mask(dp_intf, DP_TGEN_HPORCH, sync->back_porch << HBP,
		     dp_intf->driver_data->dimension_mask << HBP);
	mtk_dp_intf_mask(dp_intf, DP_TGEN_VPORCH, sync->front_porch << HFP,
		     dp_intf->driver_data->dimension_mask << HFP);
}

static void mtk_dp_intf_config_vsync(struct mtk_dp_intf *dp_intf,
				 struct mtk_dp_intf_sync_param *sync,
				 u32 width_addr, u32 porch_addr)
{
	mtk_dp_intf_mask(dp_intf, width_addr,
		     sync->shift_half_line << VSYNC_HALF_LINE_SHIFT,
		     VSYNC_HALF_LINE_MASK);
	mtk_dp_intf_mask(dp_intf, width_addr,
		     sync->sync_width << VSYNC_WIDTH_SHIFT,
		     dp_intf->driver_data->dimension_mask << VSYNC_WIDTH_SHIFT);
	mtk_dp_intf_mask(dp_intf, porch_addr,
		     sync->back_porch << VSYNC_BACK_PORCH_SHIFT,
		     dp_intf->driver_data->dimension_mask << VSYNC_BACK_PORCH_SHIFT);
	mtk_dp_intf_mask(dp_intf, porch_addr,
		     sync->front_porch << VSYNC_FRONT_PORCH_SHIFT,
		     dp_intf->driver_data->dimension_mask << VSYNC_FRONT_PORCH_SHIFT);
}

static void mtk_dp_intf_config_vsync_lodd(struct mtk_dp_intf *dp_intf,
				      struct mtk_dp_intf_sync_param *sync)
{
	mtk_dp_intf_config_vsync(dp_intf, sync, DP_TGEN_VWIDTH, DP_TGEN_VPORCH);
}

static void mtk_dp_intf_config_vsync_leven(struct mtk_dp_intf *dp_intf,
				       struct mtk_dp_intf_sync_param *sync)
{
	mtk_dp_intf_config_vsync(dp_intf, sync, DP_TGEN_VWIDTH_LEVEN,
			     DP_TGEN_VPORCH_LEVEN);
}

static void mtk_dp_intf_config_vsync_rodd(struct mtk_dp_intf *dp_intf,
				      struct mtk_dp_intf_sync_param *sync)
{
	mtk_dp_intf_config_vsync(dp_intf, sync, DP_TGEN_VWIDTH_RODD,
			     DP_TGEN_VPORCH_RODD);
}

static void mtk_dp_intf_config_vsync_reven(struct mtk_dp_intf *dp_intf,
				       struct mtk_dp_intf_sync_param *sync)
{
	mtk_dp_intf_config_vsync(dp_intf, sync, DP_TGEN_VWIDTH_REVEN,
			     DP_TGEN_VPORCH_REVEN);
}

static void mtk_dp_intf_config_3d(struct mtk_dp_intf *dp_intf, bool en_3d)
{
	mtk_dp_intf_mask(dp_intf, DP_CON, en_3d ? TDFP_EN : 0, TDFP_EN);
}

static void mtk_dp_intf_config_interface(struct mtk_dp_intf *dp_intf, bool inter)
{
	mtk_dp_intf_mask(dp_intf, DP_CON, inter ? INTL_EN : 0, INTL_EN);
}

static void mtk_dp_intf_config_fb_size(struct mtk_dp_intf *dp_intf, u32 width, u32 height)
{
	mtk_dp_intf_mask(dp_intf, DP_SIZE, width << HSIZE,
		     dp_intf->driver_data->hvsize_mask << HSIZE);
	mtk_dp_intf_mask(dp_intf, DP_SIZE, height << VSIZE,
		     dp_intf->driver_data->hvsize_mask << VSIZE);
}

static void mtk_dp_intf_config_channel_limit(struct mtk_dp_intf *dp_intf)
{
	struct mtk_dp_intf_yc_limit limit;

	if (drm_default_rgb_quant_range(&dp_intf->mode) ==
	    HDMI_QUANTIZATION_RANGE_LIMITED) {
		limit.y_bottom = 0x10;
		limit.y_top = 0xfe0;
		limit.c_bottom = 0x10;
		limit.c_top = 0xfe0;
	} else {
		limit.y_bottom = 0;
		limit.y_top = 0xfff;
		limit.c_bottom = 0;
		limit.c_top = 0xfff;
	}

	mtk_dp_intf_mask(dp_intf, DP_INTF_Y_LIMIT, limit.y_bottom << Y_LIMINT_BOT,
		     Y_LIMINT_BOT_MASK);
	mtk_dp_intf_mask(dp_intf, DP_INTF_Y_LIMIT, limit.y_top << Y_LIMINT_TOP,
		     Y_LIMINT_TOP_MASK);
	mtk_dp_intf_mask(dp_intf, DP_INTF_C_LIMIT, limit.c_bottom << C_LIMIT_BOT,
		     C_LIMIT_BOT_MASK);
	mtk_dp_intf_mask(dp_intf, DP_INTF_C_LIMIT, limit.c_top << C_LIMIT_TOP,
		     C_LIMIT_TOP_MASK);
}

static void mtk_dp_intf_config_bit_num(struct mtk_dp_intf *dp_intf,
				   enum mtk_dp_intf_out_bit_num num)
{
	u32 val;

	switch (num) {
	case MTK_DP_INTF_OUT_BIT_NUM_8BITS:
		val = OUT_BIT_8;
		break;
	case MTK_DP_INTF_OUT_BIT_NUM_10BITS:
		val = OUT_BIT_10;
		break;
	case MTK_DP_INTF_OUT_BIT_NUM_12BITS:
		val = OUT_BIT_12;
		break;
	case MTK_DP_INTF_OUT_BIT_NUM_16BITS:
		val = OUT_BIT_16;
		break;
	default:
		val = OUT_BIT_8;
		break;
	}
	mtk_dp_intf_mask(dp_intf, DP_OUTPUT_SETTING, val << OUT_BIT,
		     OUT_BIT_MASK);
}

static void mtk_dp_intf_config_channel_swap(struct mtk_dp_intf *dp_intf,
					enum mtk_dp_intf_out_channel_swap swap)
{
	u32 val;

	switch (swap) {
	case MTK_DP_INTF_OUT_CHANNEL_SWAP_RGB:
		val = SWAP_RGB;
		break;
	case MTK_DP_INTF_OUT_CHANNEL_SWAP_GBR:
		val = SWAP_GBR;
		break;
	case MTK_DP_INTF_OUT_CHANNEL_SWAP_BRG:
		val = SWAP_BRG;
		break;
	case MTK_DP_INTF_OUT_CHANNEL_SWAP_RBG:
		val = SWAP_RBG;
		break;
	case MTK_DP_INTF_OUT_CHANNEL_SWAP_GRB:
		val = SWAP_GRB;
		break;
	case MTK_DP_INTF_OUT_CHANNEL_SWAP_BGR:
		val = SWAP_BGR;
		break;
	default:
		val = SWAP_RGB;
		break;
	}

	mtk_dp_intf_mask(dp_intf, DP_OUTPUT_SETTING,
		     val << dp_intf->driver_data->channel_swap_shift,
		     CH_SWAP_MASK << dp_intf->driver_data->channel_swap_shift);
}

static void mtk_dp_intf_config_yuv422_enable(struct mtk_dp_intf *dp_intf, bool enable)
{
	mtk_dp_intf_mask(dp_intf, DP_CON, enable ? dp_intf->driver_data->yuv422_en_bit : 0,
		     dp_intf->driver_data->yuv422_en_bit);
}

static void mtk_dp_intf_config_swap_input(struct mtk_dp_intf *dp_intf, bool enable)
{
	mtk_dp_intf_mask(dp_intf, DP_CON, enable ? IN_RB_SWAP : 0, IN_RB_SWAP);
}

static void mtk_dp_intf_config_color_format(struct mtk_dp_intf *dp_intf,
					enum mtk_dp_intf_out_color_format format)
{
	mtk_dp_intf_config_channel_swap(dp_intf, MTK_DP_INTF_OUT_CHANNEL_SWAP_RGB);

	dev_info(dp_intf->dev, "format:%d", format);

	if (format == MTK_DP_INTF_COLOR_FORMAT_YCBCR_422) {
		mtk_dp_intf_config_yuv422_enable(dp_intf, true);

		/*
		 * If height is smaller than 720, we need to use RGB_TO_BT601
		 * to transfer to yuv422. Otherwise, we use RGB_TO_JPEG.
		 */
		mtk_dp_intf_mask(dp_intf, DP_INTF_MATRIX_SET, dp_intf->mode.hdisplay <= 720 ?
			     MATRIX_SEL_RGB_TO_BT601 : MATRIX_SEL_RGB_TO_JPEG,
			     INT_MATRIX_SEL_MASK);
	} else {
		mtk_dp_intf_config_yuv422_enable(dp_intf, false);
		if (dp_intf->driver_data->swap_input_support)
			mtk_dp_intf_config_swap_input(dp_intf, false);
	}
}

// int mtk_dp_intf_analysis(struct mtk_ddp_comp *comp)
// {
// 	void __iomem *baddr = comp->regs;

// 	DDPDUMP("== %s ANALYSIS ==\n", mtk_dump_comp_str(comp));
// 	DDPDUMP("en=%d, rst_sel=%d, rst=%d, bg_en=%d, intl_en=%d\n",
// 		 DISP_REG_GET_FIELD(CON_FLD_DP_EN,
// 				baddr + DP_EN),
// 		 DISP_REG_GET_FIELD(CON_FLD_DP_RST_SEL,
// 				baddr + DP_RST),
// 		 DISP_REG_GET_FIELD(CON_FLD_DP_RST,
// 				baddr + DP_RST),
// 		 DISP_REG_GET_FIELD(CON_FLD_DP_BG_EN,
// 				baddr + DP_CON),
// 		 DISP_REG_GET_FIELD(CON_FLD_DP_INTL_EN,
// 				baddr + DP_CON));
// 	DDPDUMP("== End %s ANALYSIS ==\n", mtk_dump_comp_str(comp));

// 	return 0;
// }

static int mtk_dp_intf_set_display_mode(struct mtk_dp_intf *dp_intf,
				    struct drm_display_mode *mode)
{
	struct mtk_dp_intf_polarities dp_intf_pol;
	struct mtk_dp_intf_sync_param hsync;
	struct mtk_dp_intf_sync_param vsync_lodd = { 0 };
	struct mtk_dp_intf_sync_param vsync_leven = { 0 };
	struct mtk_dp_intf_sync_param vsync_rodd = { 0 };
	struct mtk_dp_intf_sync_param vsync_reven = { 0 };
	struct videomode vm = { 0 };
	unsigned long pll_rate;
	unsigned int clksrc = TVDPLL_PLL;
	u16 hblank;
	u64 htotal;
	u64 mode_htotal;
	int ret = 0;

	drm_display_mode_to_videomode(mode, &vm);
	if (dp_intf->dsc_enable) {
		hblank = mode->htotal - mode->hdisplay;
		vm.hactive = ((vm.hactive * 8 + (12 * 8 - 1)) / (12 * 8)) * 4;
		htotal = hblank + vm.hactive;
		mode_htotal =  mode->htotal;
		vm.pixelclock = ((mode->clock * 1000) * htotal) / mode_htotal;

		dev_info(dp_intf->dev, "DSC compress mode, hactive:%d, pixelclock:%lu\n",
			 vm.hactive, vm.pixelclock);
		dp_intf->color_format = MTK_DP_INTF_COLOR_FORMAT_RGB;
	} else {
		vm.pixelclock = mode->clock * 1000;
	}

	/* let pll_rate can fix the valid range of tvdpll (1G~2GHz) */
	if (vm.pixelclock < 70000000)
		clksrc = TVDPLL_D16;
	else if (vm.pixelclock < 200000000)
		clksrc = TVDPLL_D8;
	else
		clksrc = TVDPLL_D4;

	pll_rate = vm.pixelclock * (1 << clksrc);

	dev_info(dp_intf->dev, "pixel:%lu, clksrc:%d, pll_rate/4:%lu\n",
		 vm.pixelclock, clksrc, pll_rate / 4);

	ret = clk_set_rate(dp_intf->pclk_src[TVDPLL_PLL], pll_rate / 4);
	if (ret) {
		dev_info(dp_intf->dev, "cannot set pclk_src[TVDPLL_PLL]: err=%d\n",
			 ret);
	}

	ret = clk_set_parent(dp_intf->pclk, dp_intf->pclk_src[clksrc]);
	if (ret) {
		dev_info(dp_intf->dev, "clk_set_parent dp_intf->pclk: err=%d\n",
			 ret);
	}

	dev_info(dp_intf->dev, "pclk_src[TVDPLL_PLL]:%ld\n",
		 clk_get_rate(dp_intf->pclk_src[TVDPLL_PLL]));
	dev_info(dp_intf->dev, "pclk_src[clksrc]:%ld\n",
		 clk_get_rate(dp_intf->pclk_src[clksrc]));
	dev_info(dp_intf->dev, "pclk:%ld\n",
		 clk_get_rate(dp_intf->pclk));
	dev_info(dp_intf->dev, "hf_fmm_ck:%ld\n",
		 clk_get_rate(dp_intf->hf_fmm_ck));
	dev_info(dp_intf->dev, "hf_fdp_ck:%ld\n",
		 clk_get_rate(dp_intf->hf_fdp_ck));

	dp_intf_pol.ck_pol = MTK_DP_INTF_POLARITY_FALLING;
	dp_intf_pol.de_pol = MTK_DP_INTF_POLARITY_RISING;
	dp_intf_pol.hsync_pol = vm.flags & DISPLAY_FLAGS_HSYNC_HIGH ?
			    MTK_DP_INTF_POLARITY_FALLING : MTK_DP_INTF_POLARITY_RISING;
	dp_intf_pol.vsync_pol = vm.flags & DISPLAY_FLAGS_VSYNC_HIGH ?
			    MTK_DP_INTF_POLARITY_FALLING : MTK_DP_INTF_POLARITY_RISING;

	/*
	 * Depending on the IP version, we may output a different amount of
	 * pixels for each iteration: divide the clock by this number and
	 * adjust the display porches accordingly.
	 */
	hsync.sync_width = (vm.hsync_len / dp_intf->driver_data->pixels_per_iter == 0) ? 1 : vm.hsync_len / dp_intf->driver_data->pixels_per_iter;
	hsync.back_porch = (vm.hback_porch / dp_intf->driver_data->pixels_per_iter == 0) ? 1 : vm.hback_porch / dp_intf->driver_data->pixels_per_iter;
	hsync.front_porch = (vm.hfront_porch / dp_intf->driver_data->pixels_per_iter == 0) ? 1 : vm.hfront_porch / dp_intf->driver_data->pixels_per_iter;
	hsync.shift_half_line = false;

	vsync_lodd.sync_width = vm.vsync_len;
	vsync_lodd.back_porch = vm.vback_porch;
	vsync_lodd.front_porch = vm.vfront_porch;
	vsync_lodd.shift_half_line = false;

	if (vm.flags & DISPLAY_FLAGS_INTERLACED &&
	    mode->flags & DRM_MODE_FLAG_3D_MASK) {
		vsync_leven = vsync_lodd;
		vsync_rodd = vsync_lodd;
		vsync_reven = vsync_lodd;
		vsync_leven.shift_half_line = true;
		vsync_reven.shift_half_line = true;
	} else if (vm.flags & DISPLAY_FLAGS_INTERLACED &&
		   !(mode->flags & DRM_MODE_FLAG_3D_MASK)) {
		vsync_leven = vsync_lodd;
		vsync_leven.shift_half_line = true;
	} else if (!(vm.flags & DISPLAY_FLAGS_INTERLACED) &&
		   mode->flags & DRM_MODE_FLAG_3D_MASK) {
		vsync_rodd = vsync_lodd;
	}
	mtk_dp_intf_sw_reset(dp_intf, true);
	mtk_dp_intf_config_pol(dp_intf, &dp_intf_pol);

	// mtk_dp_intf_set_golden_setting(dp_intf, vm.hactive, vm.vactive);

	mtk_dp_intf_config_hsync(dp_intf, &hsync);
	mtk_dp_intf_config_vsync_lodd(dp_intf, &vsync_lodd);
	mtk_dp_intf_config_vsync_rodd(dp_intf, &vsync_rodd);
	mtk_dp_intf_config_vsync_leven(dp_intf, &vsync_leven);
	mtk_dp_intf_config_vsync_reven(dp_intf, &vsync_reven);

	mtk_dp_intf_config_3d(dp_intf, !!(mode->flags & DRM_MODE_FLAG_3D_MASK));
	mtk_dp_intf_config_interface(dp_intf, !!(vm.flags &
					 DISPLAY_FLAGS_INTERLACED));
	if (vm.flags & DISPLAY_FLAGS_INTERLACED)
		mtk_dp_intf_config_fb_size(dp_intf, vm.hactive, vm.vactive >> 1);
	else
		mtk_dp_intf_config_fb_size(dp_intf, vm.hactive, vm.vactive);

	mtk_dp_intf_config_channel_limit(dp_intf);
	mtk_dp_intf_config_bit_num(dp_intf, dp_intf->bit_num);
	mtk_dp_intf_config_channel_swap(dp_intf, dp_intf->channel_swap);
	mtk_dp_intf_config_color_format(dp_intf, dp_intf->color_format);

	if (dp_intf->driver_data->input_2pixel) {
		mtk_dp_intf_mask(dp_intf, DP_CON, DPINTF_INPUT_2P_EN,
			     DPINTF_INPUT_2P_EN);
	}
	mtk_dp_intf_sw_reset(dp_intf, false);

	return 0;
}

static void mtk_dp_intf_power_off(struct mtk_dp_intf *dp_intf)
{
	// if (WARN_ON(dp_intf->refcount == 0))
	// 	return;

	if (--dp_intf->refcount != 0)
		return;

	dev_info(dp_intf->dev, "power off\n");

	mtk_dp_intf_disable(dp_intf);

	clk_disable_unprepare(dp_intf->pclk_src[TVDPLL_PLL]);
	clk_disable_unprepare(dp_intf->hf_fdp_ck);
	clk_disable_unprepare(dp_intf->hf_fmm_ck);
}

static int mtk_dp_intf_power_on(struct mtk_dp_intf *dp_intf)
{
	int ret;

	if (++dp_intf->refcount != 1)
		return 0;

	ret = clk_prepare_enable(dp_intf->hf_fmm_ck);
	if (ret) {
		dev_info(dp_intf->dev, "Failed to enable hf_fmm_ck clock: %d\n", ret);
		goto err_refcount;
	}

	ret = clk_prepare_enable(dp_intf->hf_fdp_ck);
	if (ret) {
		dev_info(dp_intf->dev, "Failed to enable hf_fdp_ck clock: %d\n", ret);
		goto err_pixel;
	}

	ret = clk_prepare_enable(dp_intf->pclk_src[TVDPLL_PLL]);
	if (ret) {
		dev_info(dp_intf->dev, "Failed to enable pclk_src: %d\n", ret);
		goto err_pixel;
	}

	ret = clk_prepare_enable(dp_intf->pclk);
	// if (ret) {
	// 	DDPMSG("%s clk_prepare_enable dp_intf->pclk: err=%d\n",
	// 		__func__, ret);
	// }

	// DPTXFUNC("%s dp_intfntf->pclk_src[TVDPLL_PLL] =  %ld\n",
	// 	__func__, clk_get_rate(dp_intf->pclk_src[TVDPLL_PLL]));
	// DPTXFUNC("%s dp_intfntf->pclk =  %ld\n",
	// 	__func__, clk_get_rate(dp_intf->pclk));
	// DPTXFUNC("%s dp_intfntf->hf_fmm_ck =	%ld\n",
	// 	__func__, clk_get_rate(dp_intf->hf_fmm_ck));
	// DPTXFUNC("%s dp_intfntf->hf_fdp_ck =	%ld\n",
	// 	__func__, clk_get_rate(dp_intf->hf_fdp_ck));

	return 0;

err_pixel:
	clk_disable_unprepare(dp_intf->hf_fmm_ck);
err_refcount:
	dp_intf->refcount--;
	return ret;
}

// static struct drm_property *mtk_dp_intf_find_property(struct mtk_dp_intf *dp_intf, u8 *name, int size)
// {
// 	struct drm_property *property, *pt;

// 	list_for_each_entry_safe(property, pt, &dp_intf->encoder.dev->mode_config.property_list, head) {
// 		if (property && !strncmp(property->name, name, size))
// 			return property;
// 	}

// 	return NULL;
// }

// static void mtk_dp_intf_get_dsc_info_from_prop(struct mtk_dp_intf *dp_intf)
// {
// 	struct drm_property *prope;

// 	dp_intf->dsc_enable = false;
// 	memset(&dp_intf->dsc_config, 0x0, sizeof(struct drm_dsc_config));

// 	prope = mtk_dp_intf_find_property(dp_intf, "dp_dsc_enable", strlen("dp_dsc_enable"));
// 	if (prope) {
// 		dev_info(dp_intf->dev, "name:%s\n", prope->name);
// 		dp_intf->dsc_enable = prope->values[0];
// 	}

// 	prope = mtk_dp_intf_find_property(dp_intf, "dp_dsc_cfg", strlen("dp_dsc_cfg"));
// 	if (prope) {
// 		dev_info(dp_intf->dev, "name:%s\n", prope->name);
// 		memcpy(&dp_intf->dsc_config, prope->values, sizeof(struct drm_dsc_config));
// 	}
// }


static u32 *mtk_dp_intf_bridge_atomic_get_output_bus_fmts(struct drm_bridge *bridge,
						      struct drm_bridge_state *bridge_state,
						      struct drm_crtc_state *crtc_state,
						      struct drm_connector_state *conn_state,
						      unsigned int *num_output_fmts)
{
	struct mtk_dp_intf *dp_intf = bridge_to_dp_intf(bridge);
	u32 *output_fmts;

	*num_output_fmts = 0;

	if (!dp_intf->driver_data->output_fmts) {
		dev_err(dp_intf->dev, "output_fmts should not be null\n");
		return NULL;
	}

	output_fmts = kcalloc(dp_intf->driver_data->num_output_fmts, sizeof(*output_fmts),
			     GFP_KERNEL);
	if (!output_fmts)
		return NULL;

	*num_output_fmts = dp_intf->driver_data->num_output_fmts;

	// memcpy(output_fmts, dp_intf->driver_data->output_fmts,
	//        sizeof(*output_fmts) * dp_intf->driver_data->num_output_fmts);

	return output_fmts;
}

static u32 *mtk_dp_intf_bridge_atomic_get_input_bus_fmts(struct drm_bridge *bridge,
						     struct drm_bridge_state *bridge_state,
						     struct drm_crtc_state *crtc_state,
						     struct drm_connector_state *conn_state,
						     u32 output_fmt,
						     unsigned int *num_input_fmts)
{
	u32 *input_fmts;

	*num_input_fmts = 0;

	input_fmts = kcalloc(1, sizeof(*input_fmts),
			     GFP_KERNEL);
	if (!input_fmts)
		return NULL;

	*num_input_fmts = 1;
	input_fmts[0] = MEDIA_BUS_FMT_RGB888_1X24;

	return input_fmts;
}

static int mtk_dp_intf_bridge_attach(struct drm_bridge *bridge,
				 enum drm_bridge_attach_flags flags)
{
	struct mtk_dp_intf *dp_intf = bridge_to_dp_intf(bridge);

	return drm_bridge_attach(bridge->encoder, dp_intf->next_bridge,
				 &dp_intf->bridge, flags);
}

static void mtk_dp_intf_bridge_mode_set(struct drm_bridge *bridge,
				const struct drm_display_mode *mode,
				const struct drm_display_mode *adjusted_mode)
{
	struct mtk_dp_intf *dp_intf = bridge_to_dp_intf(bridge);
	// struct drm_bridge_state *bridge_state;
	// unsigned int out_bus_format;

	drm_mode_copy(&dp_intf->mode, adjusted_mode);
	dev_info(dp_intf->dev, "mode set, Htt:%d, Vtt:%d, Hact:%d, Vact:%d, fps:%d\n",
		 dp_intf->mode.htotal, dp_intf->mode.vtotal,
			dp_intf->mode.hdisplay, dp_intf->mode.vdisplay, drm_mode_vrefresh(mode));

	dp_intf->bit_num = MTK_DP_INTF_OUT_BIT_NUM_8BITS;
	dp_intf->channel_swap = MTK_DP_INTF_OUT_CHANNEL_SWAP_RGB;
	dp_intf->yc_map = MTK_DP_INTF_OUT_YC_MAP_RGB;

	// mtk_dp_intf_get_dsc_info_from_prop(dp_intf);

	// bridge_state = drm_priv_to_bridge_state(bridge->base.state);

	// out_bus_format = bridge_state->output_bus_cfg.format;

	// if (out_bus_format == MEDIA_BUS_FMT_FIXED)
	// 	if (dp_intf->driver_data->num_output_fmts)
	// 		out_bus_format = dp_intf->driver_data->output_fmts[0];

	// dev_info(dp_intf->dev, "input format 0x%04x, output format 0x%04x\n",
	// 	 bridge_state->input_bus_cfg.format,
	// 	bridge_state->output_bus_cfg.format);

	// dp_intf->output_fmt = out_bus_format;
	// if (out_bus_format == MEDIA_BUS_FMT_YUYV8_1X16)
	// 	dp_intf->color_format = MTK_DP_INTF_COLOR_FORMAT_YCBCR_422;
	// else
	// 	dp_intf->color_format = MTK_DP_INTF_COLOR_FORMAT_RGB;
}

static void mtk_dp_intf_bridge_disable(struct drm_bridge *bridge)
{
	struct mtk_dp_intf *dp_intf = bridge_to_dp_intf(bridge);

	mtk_dp_intf_power_off(dp_intf);

	// if (dp_intf->pinctrl && dp_intf->pins_gpio)
		// pinctrl_select_state(dp_intf->pinctrl, dp_intf->pins_gpio);
}

static void mtk_dp_intf_bridge_pre_enable(struct drm_bridge *bridge)
{
	struct mtk_dp_intf *dp_intf = bridge_to_dp_intf(bridge);

	// if (dp_intf->pinctrl && dp_intf->pins_dpi)
		// pinctrl_select_state(dp_intf->pinctrl, dp_intf->pins_dpi);

	if (dp_intf->dsc_enable) {
		dp_intf->color_format = MTK_DP_INTF_COLOR_FORMAT_RGB;
		dev_info(dp_intf->dev, "dsc enable with the output format as RGB\n");
	}

	mtk_dp_intf_power_on(dp_intf);
	mtk_dp_intf_set_display_mode(dp_intf, &dp_intf->mode);
}

static void mtk_dp_intf_bridge_enable(struct drm_bridge *bridge)
{
	struct mtk_dp_intf *dp_intf = bridge_to_dp_intf(bridge);

	// if (dp_intf->pinctrl && dp_intf->pins_dpi)
		// pinctrl_select_state(dp_intf->pinctrl, dp_intf->pins_dpi);

	mtk_dp_intf_enable(dp_intf);
}

static enum drm_mode_status
mtk_dp_intf_bridge_mode_valid(struct drm_bridge *bridge,
			  const struct drm_display_info *info,
			  const struct drm_display_mode *mode)
{
	struct mtk_dp_intf *dp_intf = bridge_to_dp_intf(bridge);

	if (mode->clock > dp_intf->driver_data->max_clock_khz)
		return MODE_CLOCK_HIGH;

	return MODE_OK;
}

static const struct drm_bridge_funcs mtk_dp_intf_bridge_funcs = {
	.attach = mtk_dp_intf_bridge_attach,
	.mode_set = mtk_dp_intf_bridge_mode_set,
	.mode_valid = mtk_dp_intf_bridge_mode_valid,
	.disable = mtk_dp_intf_bridge_disable,
	.enable = mtk_dp_intf_bridge_enable,
	.pre_enable = mtk_dp_intf_bridge_pre_enable,
	.atomic_get_output_bus_fmts = mtk_dp_intf_bridge_atomic_get_output_bus_fmts,
	.atomic_get_input_bus_fmts = mtk_dp_intf_bridge_atomic_get_input_bus_fmts,
	.atomic_duplicate_state = drm_atomic_helper_bridge_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_bridge_destroy_state,
	.atomic_reset = drm_atomic_helper_bridge_reset,
};


// static void mtk_dpi_start(struct mtk_ddp_comp *comp,
// 	struct cmdq_pkt *handle)
// {
// 	void __iomem *baddr = comp->regs;
// 	struct mtk_dp_intf *dp_intf = comp_to_dp_intf(comp);

// 	irq_intsa = 0;
// 	irq_vdesa = 0;
// 	irq_underflowsa = 0;
// 	irq_tl = 0;

// 	mtk_dp_intf_mask(dp_intf, DP_INTSTA, 0, 0xf);
// 	mtk_ddp_write_mask(comp, 1,
// 		DP_RST, CON_FLD_DP_RST, handle);
// 	mtk_ddp_write_mask(comp, 0,
// 		DP_RST, CON_FLD_DP_RST, handle);
// #ifdef IF_ZERO
// 	mtk_ddp_write_mask(comp,
// 			(INT_UNDERFLOW_EN |
// 			 INT_VDE_EN | INT_VSYNC_EN),
// 			DP_INTEN,
// 			(INT_UNDERFLOW_EN |
// 			 INT_VDE_EN | INT_VSYNC_EN), handle);
// #else
// 	mtk_ddp_write_mask(comp,
// 			INT_VSYNC_EN,
// 			DP_INTEN,
// 			(INT_UNDERFLOW_EN |
// 			 INT_VDE_EN | INT_VSYNC_EN), handle);

// #endif
// 	mtk_ddp_write_mask(comp, DP_CONTROLLER_EN,
// 		DP_EN, DP_CONTROLLER_EN, handle);

// 	dp_intf->enable = 1;
// 	DDPMSG("%s, dp_intf_start:0x%x!\n",
// 		mtk_dump_comp_str(comp), readl(baddr + DP_EN));
// }

// static void mtk_dpi_stop(struct mtk_ddp_comp *comp, struct cmdq_pkt *handle)
// {
// 	mtk_ddp_write_mask(comp, 0x0, DP_EN, DP_CONTROLLER_EN, handle);

// 	irq_intsa = 0;
// 	irq_vdesa = 0;
// 	irq_underflowsa = 0;
// 	irq_tl = 0;

// 	DDPMSG("%s, stop\n", mtk_dump_comp_str(comp));
// }

// static void mtk_dp_intf_prepare(struct mtk_ddp_comp *comp)
// {
// 	struct mtk_dp_intf *dp_intf = NULL;

// 	mutex_lock(&dp_intf_lock);
// 	if (dp_prepare_cnt > 0) {
// 		DDPINFO("%s skip\n", __func__);
// 		dp_prepare_cnt++;
// 		return;
// 	}
// 	DDPFUNC();

// 	mtk_dp_pm_get_sync();
// 	// mtk_dp_poweron();

// 	dp_intf = comp_to_dp_intf(comp);
// 	dp_prepare_cnt++;
// 	mutex_unlock(&dp_intf_lock);
// }

void mtk_dpi_start(struct device *dev)
{
	// struct mtk_dpi *dpi = dev_get_drvdata(dev);

	// mtk_dpi_power_on(dpi);
}

void mtk_dpi_stop(struct device *dev)
{
	// struct mtk_dpi *dpi = dev_get_drvdata(dev);

	// mtk_dpi_power_off(dpi);
}

unsigned int mtk_dpi_encoder_index(struct device *dev)
{
	struct mtk_dp_intf *dpi = dev_get_drvdata(dev);
	unsigned int encoder_index = drm_encoder_index(&dpi->encoder);

	dev_dbg(dev, "encoder index:%d\n", encoder_index);
	return encoder_index;
}

// static void mtk_dp_intf_unprepare(struct mtk_ddp_comp *comp)
// {
// 	struct mtk_dp_intf *dp_intf = NULL;

// 	mutex_lock(&dp_intf_lock);
// 	if (dp_prepare_cnt > 0)
// 		dp_prepare_cnt--;

// 	if (dp_prepare_cnt > 0) {
// 		DDPINFO("%s skip\n", __func__);
// 		return;
// 	}

// 	DDPFUNC();
// 	mtk_dp_poweroff();

// 	dp_intf = comp_to_dp_intf(comp);

// 	/* disable dp intf clk */
// 	if (dp_intf != NULL) {
// 		clk_disable_unprepare(dp_intf->hf_fmm_ck);
// 		clk_disable_unprepare(dp_intf->hf_fdp_ck);
// 		clk_disable_unprepare(dp_intf->pclk);
// 		clk_disable_unprepare(dp_intf->pclk_src[TVDPLL_PLL]);
// 		DDPMSG("%s:succesed disable dp_intf clock\n", __func__);
// 	} else
// 		DDPPR_ERR("Failed to disable dp_intf clock\n");
// 	mutex_unlock(&dp_intf_lock);
// }

// static int mtk_dp_intf_io_cmd(struct mtk_ddp_comp *comp, struct cmdq_pkt *handle,
// 			  enum mtk_ddp_io_cmd cmd, void *params)
// {
// 	switch (cmd) {
// 	case SET_MMCLK_BY_DATARATE:
// 	{
// 		struct drm_crtc *crtc = &comp->mtk_crtc->base;
// 		unsigned int pixclk = *(unsigned int *)params;
// 		struct mtk_drm_private *priv = crtc->dev->dev_private;
// 		unsigned int w = crtc->state->adjusted_mode.hdisplay;
// 		unsigned int h = crtc->state->adjusted_mode.vdisplay;

// 		if (mtk_drm_helper_get_opt(priv->helper_opt,
// 				MTK_DRM_OPT_MMDVFS_SUPPORT)) {

// 			if (pixclk > 0) {
// 				pixclk = w * h * 60 / 1000000;
// 				pixclk = pixclk * 125 / 100;
// 			}

// 			DDPINFO("%s w%d h%d pixclk %d\n", __func__, w, h, pixclk);

// 			mtk_drm_set_mmclk_by_pixclk(crtc, pixclk, __func__);
// 		}
// 	}
// 		break;
// 	default:
// 		break;
// 	}

// 	return 0;
// }

// static const struct mtk_ddp_comp_funcs mtk_dp_intf_funcs = {
// 	// .config = mtk_dp_intf_config,
// 	.start = mtk_dp_intf_start,
// 	.stop = mtk_dp_intf_stop,
// 	.prepare = mtk_dp_intf_prepare,
// 	.unprepare = mtk_dp_intf_unprepare,
// 	.io_cmd = mtk_dp_intf_io_cmd,
// };

static int mtk_dp_intf_bind(struct device *dev, struct device *master,
				  void *data)
{
	// struct mtk_dp_intf *dp_intf = dev_get_drvdata(dev);
	// struct drm_device *drm_dev = data;
	// int ret;

	// DDPINFO("%s\n", __func__);
	// ret = mtk_ddp_comp_register(drm_dev, &dp_intf->ddp_comp);
	// if (ret < 0) {
	// 	dev_err(dev, "Failed to register component %s: %d\n",
	// 		dev->of_node->full_name, ret);
	// 	return ret;
	// }

	// DDPINFO("%s-\n", __func__);
	return 0;
}

static void mtk_dp_intf_unbind(struct device *dev, struct device *master,
				 void *data)
{
	struct mtk_dp_intf *dp_intf = dev_get_drvdata(dev);
	// struct drm_device *drm_dev = data;

	mtk_dp_intf_destroy_conn_enc(dp_intf);
	// mtk_ddp_comp_unregister(drm_dev, &dp_intf->ddp_comp);
}

static const struct component_ops mtk_dp_intf_component_ops = {
	.bind = mtk_dp_intf_bind,
	.unbind = mtk_dp_intf_unbind,
};

static int mtk_dp_intf_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mtk_dp_intf *dp_intf;
	// enum mtk_ddp_comp_id comp_id;
	const struct of_device_id *of_id;
	struct resource *mem;
	int ret;

	// DDPMSG("%s+\n", __func__);
	dp_intf = devm_kzalloc(dev, sizeof(*dp_intf), GFP_KERNEL);
	if (!dp_intf)
		return -ENOMEM;
	dp_intf->dev = dev;

	of_id = of_match_device(mtk_dp_intf_driver_dt_match, &pdev->dev);
	if (!of_id) {
		dev_err(dev, "DP_intf device match failed\n");
		return -EPROBE_DEFER;
	}

	dp_intf->driver_data = (struct mtk_dp_intf_driver_data *)of_id->data;
	// DDPMSG("%s:%d\n", __func__, __LINE__);

	mem = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	dp_intf->regs = devm_ioremap_resource(dev, mem);
	if (IS_ERR(dp_intf->regs)) {
		ret = PTR_ERR(dp_intf->regs);
		dev_err(dev, "Failed to ioremap mem resource: %d\n", ret);
		return ret;
	}

	/* Get dp intf clk
	 * Input pixel clock(hf_fmm_ck) frequency needs to be > hf_fdp_ck * 4
	 * Otherwise FIFO will underflow
	 */
	dp_intf->hf_fmm_ck = devm_clk_get(dev, "hf_fmm_ck");
	if (IS_ERR(dp_intf->hf_fmm_ck)) {
		ret = PTR_ERR(dp_intf->hf_fmm_ck);
		dev_err(dev, "Failed to get hf_fmm_ck clock: %d\n", ret);
		return ret;
	}
	dp_intf->hf_fdp_ck = devm_clk_get(dev, "hf_fdp_ck");
	if (IS_ERR(dp_intf->hf_fdp_ck)) {
		ret = PTR_ERR(dp_intf->hf_fdp_ck);
		dev_err(dev, "Failed to get hf_fdp_ck clock: %d\n", ret);
		return ret;
	}

	dp_intf->pclk = devm_clk_get(dev, "MUX_DP");
	dp_intf->pclk_src[0] = devm_clk_get(dev, "DPI_CK");
	dp_intf->pclk_src[1] = devm_clk_get(dev, "TVDPLL_D2");
	dp_intf->pclk_src[2] = devm_clk_get(dev, "TVDPLL_D4");
	dp_intf->pclk_src[3] = devm_clk_get(dev, "TVDPLL_D8");
	dp_intf->pclk_src[4] = devm_clk_get(dev, "TVDPLL_D16");

	if (IS_ERR(dp_intf->pclk)
		|| IS_ERR(dp_intf->pclk_src[0])
		|| IS_ERR(dp_intf->pclk_src[1])
		|| IS_ERR(dp_intf->pclk_src[2])
		|| IS_ERR(dp_intf->pclk_src[3]))
		dev_err(dev, "Failed to get pclk andr src clock !!!\n");

	// comp_id = mtk_ddp_comp_get_id(dev->of_node, MTK_DP_INTF);
	// if ((int)comp_id < 0) {
	// 	dev_err(dev, "Failed to identify by alias: %d\n", comp_id);
	// 	return comp_id;
	// }

	// DDPMSG("%s:%d\n", __func__, __LINE__);
	// ret = mtk_ddp_comp_init(dev, dev->of_node, &dp_intf->ddp_comp, comp_id,
	// 			&mtk_dp_intf_funcs);
	// if (ret) {
	// 	dev_err(dev, "Failed to initialize component: %d\n", ret);
	// 	return ret;
	// }

	// DDPMSG("%s:%d\n", __func__, __LINE__);
	/* Get dp intf irq num and request irq */
	dp_intf->irq = platform_get_irq(pdev, 0);
	// dp_intf->res = SINK_MAX;
	if (dp_intf->irq <= 0) {
		dev_err(dev, "Failed to get irq: %d\n", dp_intf->irq);
		return -EINVAL;
	}

	irq_set_status_flags(dp_intf->irq, IRQ_TYPE_LEVEL_HIGH);
	// ret = devm_request_irq(
	// 	&pdev->dev, dp_intf->irq, dp_intf->driver_data->irq_handler,
	// 	IRQF_TRIGGER_NONE | IRQF_SHARED, dev_name(&pdev->dev), dp_intf);
	// if (ret) {
	// 	dev_err(&pdev->dev, "failed to request mediatek dp intf irq\n");
	// 	ret = -EPROBE_DEFER;
	// 	return ret;
	// }
	mutex_init(&dp_intf_lock);

	// DDPMSG("%s:%d\n", __func__, __LINE__);

	dp_intf->bridge.funcs = &mtk_dp_intf_bridge_funcs;
	dp_intf->bridge.of_node = dev->of_node;
	dp_intf->bridge.type = DRM_MODE_CONNECTOR_DPI;

	drm_bridge_add(&dp_intf->bridge);

	ret = drm_of_find_panel_or_bridge(dev->of_node, 1, 0, NULL, &dp_intf->next_bridge);
	if (!dp_intf->next_bridge) {
		dev_err(&pdev->dev, "Can not find next_bridge %d\n", ret);
		return -EPROBE_DEFER;
	}
/* 	dp_intf->next_bridge = devm_drm_of_get_bridge(dev, dev->of_node, 0, 0);
	if (IS_ERR(dp_intf->next_bridge))
		return dev_err_probe(dev, PTR_ERR(dp_intf->next_bridge),
				     "Failed to get bridge\n"); */

	platform_set_drvdata(pdev, dp_intf);
	pm_runtime_enable(dev);

	ret = component_add(dev, &mtk_dp_intf_component_ops);
	if (ret != 0) {
		dev_err(dev, "Failed to add component: %d\n", ret);
		pm_runtime_disable(dev);
	}

	g_dp_intf = dp_intf;
	// DDPMSG("%s-\n", __func__);
	return ret;
}

static int mtk_dp_intf_remove(struct platform_device *pdev)
{
	component_del(&pdev->dev, &mtk_dp_intf_component_ops);
	mutex_destroy(&dp_intf_lock);

	pm_runtime_disable(&pdev->dev);
	return 0;
}

// static s32 mtk_dp_intf_poll_for_idle(struct mtk_dp_intf *dp_intf,
// 	struct cmdq_pkt *handle)
// {
// 	return 0;
// }

// static irqreturn_t mtk_dp_intf_irq_status(int irq, void *dev_id)
// {
// 	struct mtk_dp_intf *dp_intf = dev_id;
// 	u32 status = 0;
// 	// struct mtk_drm_crtc *mtk_crtc;

// 	status = readl(dp_intf->regs + DP_INTSTA);

// 	// DRM_MMP_MARK(dp_intf, status, 0);

// 	status &= 0xf;
// 	if (status) {
// 		mtk_dp_intf_mask(dp_intf, DP_INTSTA, 0, status);
// 		if (status & INTSTA_VSYNC) {
// 			// mtk_crtc = dp_intf->ddp_comp.mtk_crtc;
// 			// mtk_crtc_vblank_irq(&mtk_crtc->base);
// 			irq_intsa++;

// 		}

// 		if (status & INTSTA_VDE)
// 			irq_vdesa++;

// 		if (status & INTSTA_UNDERFLOW)
// 			irq_underflowsa++;

// 		if (status & INTSTA_TARGET_LINE)
// 			irq_tl++;
// 	}

// 	if (irq_intsa == 3)
// 		// mtk_dp_video_trigger(video_unmute<<16 | dp_intf->res);

// 	if (((irq_intsa+1)%200 == 0)
// 		|| ((irq_vdesa+1)%200 == 0)
// 		|| ((irq_underflowsa+1)%200 == 0)
// 		|| ((irq_tl+1)%200 == 0))
// 		// DDPMSG("dp_intf irq %d - %d - %d - %d! 0x%x\n", irq_intsa,
// 		// 		irq_vdesa, irq_underflowsa, irq_tl, status);

// 	// return IRQ_HANDLED;
// 	return 0;
// }

static const u32 mt8676_output_fmts[] = {
	MEDIA_BUS_FMT_RGB888_2X12_LE,
	MEDIA_BUS_FMT_RGB888_2X12_BE,
};

static const struct mtk_dp_intf_driver_data mt6885_dp_intf_driver_data = {
	.reg_cmdq_ofs = 0x200,
	// .poll_for_idle = mtk_dp_intf_poll_for_idle,
	// .irq_handler = mtk_dp_intf_irq_status,
	// .cal_factor = mt8196_dpintf_calculate_factor,
	.max_clock_khz = 600000,
	.output_fmts = mt8676_output_fmts,
	.num_output_fmts = ARRAY_SIZE(mt8676_output_fmts),
	.pixels_per_iter = 4,
	.input_2pixel = true,
	.dimension_mask = DPINTF_HPW_MASK,
	.hvsize_mask = DPINTF_HSIZE_MASK,
	.channel_swap_shift = DPINTF_CH_SWAP,
	.yuv422_en_bit = DPINTF_YUV422_EN,
	.csc_enable_bit = DPINTF_CSC_ENABLE,
	.no_next_bridge = true,
	.dsc_support = true,
};


static const struct of_device_id mtk_dp_intf_driver_dt_match[] = {
	{ .compatible = "mediatek,mt6885-dp-intf",
	.data = &mt6885_dp_intf_driver_data},
	{},
};
MODULE_DEVICE_TABLE(of, mtk_dp_intf_driver_dt_match);

struct platform_driver mtk_dpi_driver  = {
	.probe = mtk_dp_intf_probe,
	.remove = mtk_dp_intf_remove,
	.driver = {
		.name = "mediatek-dp-intf",
		.owner = THIS_MODULE,
		.of_match_table = mtk_dp_intf_driver_dt_match,
	},
};
