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

struct platform_driver;

extern struct platform_driver mtk_cec_driver;
extern struct platform_driver mtk_hdmi_ddc_driver;

#endif /* _MTK_HDMI_CTRL_H */
