/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Ping-Hsun Wu <ping-hsun.wu@mediatek.com>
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

#ifndef __MDP_PLATFORM_H__
#define __MDP_PLATFORM_H__

#include "mtk-mdp3-comp.h"

/* Invalid engine type */
#define tNone           MDP_COMP_NONE
/* CAM */
#define tWPEI           MDP_COMP_WPEI
#define tWPEO           MDP_COMP_WPEO
#define tWPEI2          MDP_COMP_WPEI2
#define tWPEO2          MDP_COMP_WPEO2
#define tIMGI           MDP_COMP_ISP_IMGI
#define tIMGO           MDP_COMP_ISP_IMGO
#define tIMG2O          MDP_COMP_ISP_IMG2O

/* IPU */
#define tIPUI           tNone
#define tIPUO           tNone

/* MDP */
#define tCAMIN          MDP_COMP_CAMIN
#define tCAMIN2         MDP_COMP_CAMIN2
#define tRDMA0          MDP_COMP_RDMA0
#define tRDMA1          tNone
#define tAAL0           MDP_COMP_AAL0
#define tCCORR0         MDP_COMP_CCORR0
#define tSCL0           MDP_COMP_RSZ0
#define tSCL1           MDP_COMP_RSZ1
#define tSCL2           tNone
#define tTDSHP0         MDP_COMP_TDSHP0
#define tCOLOR0         MDP_COMP_COLOR0
#define tWROT0          MDP_COMP_WROT0
#define tWROT1          tNone
#define tWDMA           MDP_COMP_WDMA
#define tPATH0_SOUT     MDP_COMP_PATH0_SOUT
#define tPATH1_SOUT     MDP_COMP_PATH1_SOUT

#define tTotal          (MDP_COMP_WDMA+1)

/* Platform options */
#define ESL_SETTING			(1)
#define RDMA_SUPPORT_10BIT		(1)
#define RDMA0_RSZ1_SRAM_SHARING		(1)
#define RDMA_UPSAMPLE_REPEAT_ONLY	(1)
#define RSZ_DISABLE_DCM_SMALL_TILE	(0)
#define WROT_FILTER_CONSTRAINT		(0)
#define WROT0_DISP_SRAM_SHARING		(0)

#define MM_MUTEX_MOD_OFFSET	(0x30)
#define MM_MUTEX_SOF_OFFSET	(0x2c)

#endif  /* __MDP_PLATFORM_H__ */

