/*
 * Copyright (C) 2016 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See http://www.gnu.org/licenses/gpl-2.0.html for more details.
 */

/******************************************************************************
 * cam_regs.h - MT6758 cam registers
 *
 * DESCRIPTION:
 *     This file provide register addresses and chip dependency infos in CAMSYS.
 *
 ******************************************************************************/

/**
 *    CAM interrupt status
 */
/* normal siganl */
#define VS_INT_ST                 (1L<<0)
#define TG_INT1_ST               (1L<<1)
#define TG_INT2_ST               (1L<<2)
#define EXPDON_ST                (1L<<3)
#define HW_PASS1_DON_ST (1L<<11)
#define SOF_INT_ST              (1L<<12)
#define SW_PASS1_DON_ST (1L<<30)

/**
 *    CAMSV interrupt status
 */
/* normal signal */
#define SV_VS1_ST           (1L<<0)
#define SV_TG_ST1           (1L<<1)
#define SV_TG_ST2           (1L<<2)
#define SV_EXPDON_ST        (1L<<3)
#define SV_TG_ERR_ST        (1L<<4)
#define SV_TG_GBERR_ST      (1L<<5)
#define SV_SOF_INT_ST       (1L<<7)
#define SV_HW_PASS1_DON_ST  (1L<<10)
#define SV_HW_IMGO_ERR_ST  (1L<<16)
#define SV_HW_IMGO_OVERR_ST  (1L<<17)
#define SV_SW_PASS1_DON_ST  (1L<<20)

/* err status */
#define SV_TG_ERR           (1L<<4)
#define SV_TG_GBERR         (1L<<5)
#define SV_IMGO_ERR         (1L<<16)
#define SV_IMGO_OVERRUN     (1L<<17)

/**
 *    IRQ signal mask
 */
#define INT_ST_MASK_CAMSV       (\
				 SV_VS1_ST |\
				 SV_TG_ST1 |\
				 SV_TG_ST2 |\
				 SV_EXPDON_ST |\
				 SV_SOF_INT_ST |\
				 SV_HW_PASS1_DON_ST |\
				 SV_SW_PASS1_DON_ST)
/**
 *    IRQ Error Mask
 */
#define INT_ST_MASK_CAMSV_ERR   (\
				 SV_TG_ERR |\
				 SV_TG_GBERR |\
				 SV_IMGO_ERR |\
				 SV_IMGO_OVERRUN)

#define CAMSYS_REG_CG_CON               (ISP_CAMSYS_CONFIG_BASE + 0x0)

/* CAMSV */
#define CAMSV_REG_MODULE_EN(module)  (isp_devs[module].regs + 0x0510)
#define CAMSV_REG_INT_EN(module)    (isp_devs[module].regs + 0x0518)
#define CAMSV_REG_INT_STATUS(module)  (isp_devs[module].regs + 0x051C)
#define CAMSV_REG_SW_CTL(module)  (isp_devs[module].regs + 0x0520)
#define CAMSV_REG_FBC_IMGO_CTL1(module)  (isp_devs[module].regs + 0x0110)
#define CAMSV_REG_FBC_IMGO_CTL2(module)  (isp_devs[module].regs + 0x0114)
#define CAMSV_REG_IMGO_BASE_ADDR(module)  (isp_devs[module].regs + 0x0020)
#define CAMSV_REG_TG_SEN_MODE(module)  (isp_devs[module].regs + 0x0230)
#define CAMSV_REG_TG_VF_CON(module)  (isp_devs[module].regs + 0x0234)
#define CAMSV_REG_TG_INTER_ST(module)  (isp_devs[module].regs + 0x026C)
#define CAMSV_REG_TG_TIME_STAMP(module)  (isp_devs[module].regs + 0x02A0)
/* V4L2 CAMSV*/
#define CAMSV_REG_TG_SUB_PERIOD(module)  (isp_devs[module].regs + 0x02A4)
#define CAMSV_REG_TG_SEN_GRAB_PXL(module)  (isp_devs[module].regs + 0x0238)
#define CAMSV_REG_TG_SEN_GRAB_LIN(module)  (isp_devs[module].regs + 0x023C)
#define CAMSV_REG_TG_FRMSIZE_ST(module)  (isp_devs[module].regs + 0x0268)
#define CAMSV_REG_TG_FRMSIZE_ST_R(module)  (isp_devs[module].regs + 0x02AC)
#define CAMSV_REG_TG_DAT_NO_R(module)  (isp_devs[module].regs + 0x02A8)

#define CAMSV_REG_DMA_FRAME_HEADER_EN(module)  (isp_devs[module].regs + 0x0400)
#define CAMSV_REG_DMA_RSV1(module)  (isp_devs[module].regs + 0x03B0)
#define CAMSV_REG_DMA_RSV6(module)  (isp_devs[module].regs + 0x03C4)

#define CAMSV_REG_IMGO_BASE_ADDR(module)  (isp_devs[module].regs + 0x0020)
#define CAMSV_REG_IMGO_OFST_ADDR(module)  (isp_devs[module].regs + 0x0028)
#define CAMSV_REG_IMGO_XSIZE(module)  (isp_devs[module].regs + 0x0030)
#define CAMSV_REG_IMGO_YSIZE(module)  (isp_devs[module].regs + 0x0034)
#define CAMSV_REG_IMGO_STRIDE(module)  (isp_devs[module].regs + 0x0038)
#define CAMSV_REG_IMGO_CON(module)  (isp_devs[module].regs + 0x003C)
#define CAMSV_REG_IMGO_CON2(module)  (isp_devs[module].regs + 0x0040)
#define CAMSV_REG_IMGO_CON3(module)  (isp_devs[module].regs + 0x0044)
#define CAMSV_REG_IMGO_CROP(module)  (isp_devs[module].regs + 0x0048)
#define CAMSV_REG_IMGO_FH_BASE_ADDR(module)  (isp_devs[module].regs + 0x0404)

#define CAMSV_REG_CLK_EN(module)  (isp_devs[module].regs + 0x0530)
#define CAMSV_REG_SPECIAL_FUN_EN(module)  (isp_devs[module].regs + 0x0018)
#define CAMSV_REG_FBC_IMGO_ENQ_ADDR(module)  (isp_devs[module].regs + 0x0118)
#define CAMSV_REG_FMT_SEL(module)  (isp_devs[module].regs + 0x0514)
#define CAMSV_REG_PAK(module)  (isp_devs[module].regs + 0x054C)
#define CAMSV_REG_TIME_STAMP_CTL(module)  (isp_devs[module].regs + 0x02B0)
#define CAMSV_REG_IMGO_FBC(module)  (isp_devs[module].regs + 0x052C)


union FBC_CTRL_1 {
	struct { /* 0x18004110 */
		unsigned int  FBC_NUM                               :  6;      /*  0.. 5, 0x0000003F */
		unsigned int  rsv_6                                 :  9;      /*  6..14, 0x00007FC0 */
		unsigned int  FBC_EN                                :  1;      /* 15..15, 0x00008000 */
		unsigned int  FBC_MODE                              :  1;      /* 16..16, 0x00010000 */
		unsigned int  LOCK_EN                               :  1;      /* 17..17, 0x00020000 */
		unsigned int  rsv_18                                :  2;      /* 18..19, 0x000C0000 */
		unsigned int  DROP_TIMING                           :  1;      /* 20..20, 0x00100000 */
		unsigned int  rsv_21                                :  3;      /* 21..23, 0x00E00000 */
		unsigned int  SUB_RATIO                             :  8;      /* 24..31, 0xFF000000 */
	} Bits;
	unsigned int Raw;
};  /* CAM_A_FBC_IMGO_CTL1 */

union FBC_CTRL_2 {
	struct { /* 0x18004114 */
		unsigned int  FBC_CNT                               :  7;      /*  0.. 6, 0x0000007F */
		unsigned int  rsv_7                                 :  1;      /*  7.. 7, 0x00000080 */
		unsigned int  RCNT                                  :  6;      /*  8..13, 0x00003F00 */
		unsigned int  rsv_14                                :  2;      /* 14..15, 0x0000C000 */
		unsigned int  WCNT                                  :  6;      /* 16..21, 0x003F0000 */
		unsigned int  rsv_22                                :  2;      /* 22..23, 0x00C00000 */
		unsigned int  DROP_CNT                              :  8;      /* 24..31, 0xFF000000 */
	} Bits;
	unsigned int Raw;
};  /* CAM_A_FBC_IMGO_CTL2 */

