#include <linux/device.h>
#include <linux/io.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/soc/mediatek/mtk-mmsys.h>

#define MT8192_MMSYS_OVL_MOUT_EN		0xf04
#define DISP_OVL0_GO_BLEND				BIT(0)
#define DISP_OVL0_GO_BG					BIT(1)
#define DISP_OVL0_2L_GO_BLEND				BIT(2)
#define DISP_OVL0_2L_GO_BG				BIT(3)
#define MT8192_DISP_OVL0_2L_MOUT_EN		0xf18
#define MT8192_DISP_OVL0_MOUT_EN		0xf1c
#define OVL0_MOUT_EN_DISP_RDMA0				BIT(0)
#define MT8192_DISP_RDMA0_SEL_IN		0xf2c
#define MT8192_RDMA0_SEL_IN_OVL0_2L			0x3
#define MT8192_DISP_RDMA0_SOUT_SEL		0xf30
#define MT8192_RDMA0_SOUT_COLOR0			0x1
#define MT8192_DISP_CCORR0_SOUT_SEL		0xf34
#define MT8192_CCORR0_SOUT_AAL0				0x1
#define MT8192_DISP_AAL0_SEL_IN			0xf38
#define MT8192_AAL0_SEL_IN_CCORR0			0x1
#define MT8192_DISP_DITHER0_MOUT_EN		0xf3c
#define MT8192_DITHER0_MOUT_DSI0			BIT(0)
#define MT8192_DISP_DSI0_SEL_IN			0xf40
#define MT8192_DSI0_SEL_IN_DITHER0			0x1
#define MT8192_DISP_OVL2_2L_MOUT_EN		0xf4c
#define MT8192_OVL2_2L_MOUT_RDMA4			BIT(0)

static int mtk_mmsys_ovl_mout_en(enum mtk_ddp_comp_id cur,
				 enum mtk_ddp_comp_id next,
				 unsigned int *addr)
{
	int value = -1;

	*addr = MT8192_MMSYS_OVL_MOUT_EN;

	if (cur == DDP_COMPONENT_OVL0 && next == DDP_COMPONENT_OVL_2L0)
		value = DISP_OVL0_GO_BG;
	else if (cur == DDP_COMPONENT_OVL_2L0 && next == DDP_COMPONENT_OVL0)
		value = DISP_OVL0_2L_GO_BG;
	else if (cur == DDP_COMPONENT_OVL0)
		value = DISP_OVL0_GO_BLEND;
	else if (cur == DDP_COMPONENT_OVL_2L0)
		value = DISP_OVL0_2L_GO_BLEND;
	else
		value = -1;

	return value;
}

static struct mtk_mmsys_conn_funcs mmsys_funcs = {
	.ovl_mout_en = mtk_mmsys_ovl_mout_en,
};

static int mmsys_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;

	mtk_mmsys_register_conn_funcs(dev->parent, &mmsys_funcs);

	return 0;
}

static struct platform_driver mmsys_drv = {
	.probe = mmsys_probe,
	.driver = {
		.name = "mt8192-mmsys",
	},
};

builtin_platform_driver(mmsys_drv);
