/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2014 MediaTek Inc.
 * Author: Jie Qiu <jie.qiu@mediatek.com>
 */
#ifndef _MTK_HDMI_CTRL_H
#define _MTK_HDMI_CTRL_H

#define HPD_DDC_STATUS 0xC60
#define HPD_PIN_STA BIT(4)
#define PORD_PIN_STA BIT(5)
#define HDMITX_SW_HPD_SHIFT (29)
#define HDMITX_SW_HPD BIT(29)
#define PORD_F_INT_STA BIT(3)
#define PORD_R_INT_STA BIT(2)

#define HTPLG_F_INT_STA BIT(1)
#define HTPLG_R_INT_STA BIT(0)

#define MT8195_HDMI_SPD_BUFFER_SIZE (31)
#define MT8195_HDMI_AVI_BUFFER_SIZE (17)

#define RGB444_8bit BIT(0)
#define RGB444_10bit BIT(1)
#define RGB444_12bit BIT(2)
#define RGB444_16bit BIT(3)

#define YCBCR444_8bit BIT(4)
#define YCBCR444_10bit BIT(5)
#define YCBCR444_12bit BIT(6)
#define YCBCR444_16bit BIT(7)

#define YCBCR422_8bit_NO_SUPPORT BIT(8)
#define YCBCR422_10bit_NO_SUPPORT BIT(9)
#define YCBCR422_12bit BIT(10)
#define YCBCR422_16bit_NO_SUPPORT BIT(11)

#define YCBCR420_8bit BIT(12)
#define YCBCR420_10bit BIT(13)
#define YCBCR420_12bit BIT(14)
#define YCBCR420_16bit BIT(15)

#define BYTES_TO_UINT32(msb, b1, b2, lsb)                                      \
	(((msb & 0xff) << 24) + ((b1 & 0xff) << 16) + ((b2 & 0xff) << 8) +     \
	 ((lsb & 0xff)))

struct platform_driver;

extern struct platform_driver mtk_cec_driver;
extern struct platform_driver mtk_hdmi_ddc_driver;
extern struct platform_driver mtk_hdmi_mt8195_ddc_driver;

/*struct mtk_hdmi_ddc {
	struct i2c_adapter adap;
	struct clk *clk;
	void __iomem *regs;
};*/

enum hdmi_color_depth { HDMI_8_BIT, HDMI_10_BIT, HDMI_12_BIT, HDMI_16_BIT };

#endif /* _MTK_HDMI_CTRL_H */
