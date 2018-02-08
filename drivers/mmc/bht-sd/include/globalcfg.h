/*
* Copyright (C) 2018 BayHub Tech Inc.
*
* This program is free software; you can redistribute it and/or
* modify it under the terms of the GNU General Public License as
* published by the Free Software Foundation; either version 2 of
* the License, or (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
*/

/*
*	File Name: globalcfg.h
*
*	Abstract: This Include file is used for Global Configuration Macros
*
*/

#ifndef _GLOBALCFG_H
#define _GLOBALCFG_H

#ifdef __linux__
#define CFG_OS_LINUX	1	
#endif

#define SD_BLOCK_LEN	512
#define GLOBAL_ENABLE_BOOT	1
/* Below Item is for EMMC boot Setting only when GLOBAL_ENABLE_BOOT is 1 */
#define EMMC_BOOT_NONE	0x00000000
#define EMMC_BOOT_HS200 0x80000022
#define EMMC_BOOT_HS400 0x80000042
#define EMMC_BOOT_DDR50_33V 0x80002001
#define EMMC_BOOT_DDR50_18V 0x80002003
#define EMMC_BOOT_HS_33V 0x80002000
#define EMMC_BOOT_HS_18V 0x80002002

#define GLOBAL_EMMC_BOOT_CFG EMMC_BOOT_HS200

#define CFG_MAX_TRANSFER_LENGTH	(1024 * 1024)  /* Max Transfer Size */
#define MAX_SGL_RANGE             (258)		/* 256 + 1 */
#define DBG	0
#define _DEBUG  0
#define BHT_LINUX_ENABLE_RTD3	1

#define MAX_WORK_QUEUE_SIZE	(64)
#define TQ_WORK_QUEUE_SIZE 2
#define ADMA2_MAX_DESC_LINE_SIZE   (256)
#define GBL_ASYNC_PERFEATCH_IO 1

#define MAX_EMMC_PARTION	3

#define SUPPORT_CHIP_COUNT	6

#define SOFT_INTR_TIMEOUT	(10 * 1000) /*  10S */

#define AUTO_TIMER_TICK	20

#define BHT_PDX_SIGNATURE	0xAA5555AA

#define CARD_FIRST_INIT_RETRY	25
#define CARD_REINIT_RETRY		3
#define CARD_INIT_DEGARDE_TIME		5

#define CARD_DEGRADE_FREQ_TIMES		3

#endif	/*	end _GLOBALCFG_H	*/
