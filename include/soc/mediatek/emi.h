/* SPDX-License-Identifier: GPL-2.0  */
/*
 * Copyright (c) 2015-2016 MediaTek Inc.
 * Author: Xi Chen <xixi.chen@mediatek.com>
 */

#ifndef _MTK_EMI_H_
#define _MTK_EMI_H_

#define EMI_REG_BASE_MAPPED         (emi->emi_cen_base)

#define EMI_MDCT                    (EMI_REG_BASE_MAPPED + 0x078)
#define EMI_MDCT_2ND                (EMI_REG_BASE_MAPPED + 0x07C)

#define EMI_ARBA                    (EMI_REG_BASE_MAPPED + 0x100)
#define EMI_ARBB                    (EMI_REG_BASE_MAPPED + 0x108)
#define EMI_ARBC                    (EMI_REG_BASE_MAPPED + 0x110)
#define EMI_ARBD                    (EMI_REG_BASE_MAPPED + 0x118)
#define EMI_ARBE                    (EMI_REG_BASE_MAPPED + 0x120)
#define EMI_ARBF                    (EMI_REG_BASE_MAPPED + 0x128)
#define EMI_ARBG                    (EMI_REG_BASE_MAPPED + 0x130)
#define EMI_ARBH                    (EMI_REG_BASE_MAPPED + 0x138)

#define EMI_BMEN                    (EMI_REG_BASE_MAPPED + 0x400)
#define EMI_BCNT                    (EMI_REG_BASE_MAPPED + 0x408)
#define EMI_TACT                    (EMI_REG_BASE_MAPPED + 0x410)
#define EMI_TSCT                    (EMI_REG_BASE_MAPPED + 0x418)
#define EMI_WACT                    (EMI_REG_BASE_MAPPED + 0x420)
#define EMI_WSCT                    (EMI_REG_BASE_MAPPED + 0x428)
#define EMI_BACT                    (EMI_REG_BASE_MAPPED + 0x430)
#define EMI_BSCT                    (EMI_REG_BASE_MAPPED + 0x438)
#define EMI_MSEL                    (EMI_REG_BASE_MAPPED + 0x440)
#define EMI_TSCT2                   (EMI_REG_BASE_MAPPED + 0x448)
#define EMI_TSCT3                   (EMI_REG_BASE_MAPPED + 0x450)
#define EMI_WSCT2                   (EMI_REG_BASE_MAPPED + 0x458)
#define EMI_WSCT3                   (EMI_REG_BASE_MAPPED + 0x460)
#define EMI_WSCT4                   (EMI_REG_BASE_MAPPED + 0x464)
#define EMI_MSEL2                   (EMI_REG_BASE_MAPPED + 0x468)

#define EMI_BMEN2                   (EMI_REG_BASE_MAPPED + 0x4E8)

#define EMI_BMRW0                   (EMI_REG_BASE_MAPPED + 0x4F8)

#define EMI_TTYPE1                  (EMI_REG_BASE_MAPPED + 0x500)
#define EMI_TTYPE17                 (EMI_REG_BASE_MAPPED + 0x580)

#define EMI_BWVL                    (EMI_REG_BASE_MAPPED + 0x7D0)
#define EMI_BWVL_2ND                (EMI_REG_BASE_MAPPED + 0x7D4)
#define EMI_BWVL_3RD                (EMI_REG_BASE_MAPPED + 0x7D8)
#define EMI_BWVL_4TH                (EMI_REG_BASE_MAPPED + 0x7DC)
#define EMI_BWVL_5TH                (EMI_REG_BASE_MAPPED + 0x7E0)

/*
 * DEFAULT_VALUE
 */
#define EMI_BMEN_DEFAULT_VALUE    (0x00FF0000)
#define EMI_BMEN2_DEFAULT_VALUE   (0x02000000)
#define EMI_BMRW0_DEFAULT_VALUE   (0xFFFFFFFF)
#define EMI_MSEL_DEFAULT_VALUE    (0x00030024)
#define EMI_MSEL2_DEFAULT_VALUE   (0x000000C0)

/* EMI_BMEN */
#define BUS_MON_EN          BIT(0)
#define BUS_MON_PAUSE       BIT(1)
#define BUS_MON_IDLE        BIT(3)

/* public apis */
unsigned long long mtk_emi_get_max_bw(struct device *dev);

#endif
