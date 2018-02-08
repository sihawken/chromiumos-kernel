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
* File Name: card.h
* 
* Abstract: This Include file define card structure
* 
*/

#ifndef _CARD_H

#define _CARD_H

#include "host.h"

typedef struct
{
    u32		manfid;
    byte	prod_name[8];
    u32		serial;
    u16		oemid;
} cid_t ;

typedef struct
{
    byte  csd_structure;           /* CSD structure                 */
    byte  mmc_spec_vers;           /* MMC spec version              */
    byte read_bl_len;              /* read data block length        */
    u32  c_size;                   /* device size                   */
    u32  c_size_mult;              /* c_size_mult                   */
    u16 sector_size;               /* erase sector size             */
    byte  tran_speed;              /* max.data transfer rate        */
    byte  taac;                    /* taac                          */
    byte  nsac;                    /* nsac                          */
    byte  parm_protect;            /* permanent write protection    */
    byte  temp_protect;            /* temporary write protection    */
} csd_t;

typedef struct
{
    u8          card_type;      /* 196*/
    u8          driver_strength_type;    /* 197*/
    u8			pwr_cl_52_195;	/* 200 */
    u8			pwr_cl_26_195;	/* 201 */
    u8			pwr_cl_52_360;	/* 202 */
    u8			pwr_cl_26_360;	/* 203 */
    u8			pwr_cl_ddr_52_195;	/* 238 */
    u8			pwr_cl_ddr_52_360;	/* 239 */
    u32   		sec_cnt;		/* 212 ~ 215 */
} extcsd_t;

#define CID_LEN	(16)

#define SD_SCR_BUS_WIDTH_1	(1<<0)
#define SD_SCR_BUS_WIDTH_4	(1<<2)
#define SD_SCR_CMD20_SUPPORT   (1<<0)
#define SD_SCR_CMD23_SUPPORT   (1<<1)

typedef struct
{
    byte sd_spec;                 /* SD Spec Version               */
    unsigned char  sd_spec3;      /* SD Spec Version3              */
    byte  cmd_support;            /* CMD Support                   */
    u16 reserved;                 /* reserved                      */
} sd_scr_t;

typedef struct
{
    u32		au_size;			/* Size of AU */
    u32          speed_class;   /* Speed Class of the card */
    u32		erase_timeout;		/* In second */
    u32		erase_offset;		/* In second */
} sd_ssr_t;

/* Access mode*/
#define UHS_SDR12_BUS_SPEED	(0)
#define HIGH_SPEED_BUS_SPEED	(1)
#define UHS_SDR25_BUS_SPEED	(1)
#define UHS_SDR50_BUS_SPEED	(2)
#define UHS_SDR104_BUS_SPEED	(3)
#define UHS_DDR50_BUS_SPEED	(4)

/* Drive Strength */
#define SD_DRIVER_TYPE_B	(1 << 0)
#define SD_DRIVER_TYPE_A	(1 << 1)
#define SD_DRIVER_TYPE_C	(1 << 2)
#define SD_DRIVER_TYPE_D	(1 << 3)

/* Power Limit */
#define SD_POWER_LIMIT_200	(1 << 0)
#define SD_POWER_LIMIT_400	(1 << 1)
#define SD_POWER_LIMIT_600	(1 << 2)
#define SD_POWER_LIMIT_800	(1 << 3)
#define	SD_POWER_LIMIT_180W	(1 << 4)

#define	SD_FNC_CHK				0x00000000UL
#define	SD_FNC_SW				0x80000000UL
#define	SD_FNC_GET				0x0000000FUL
#define	SD_FNC_NOINFL			0x00FFFFFFUL
#define	SD_FNC_G1_INFL			0x00FFFFF0UL
#define	SD_FNC_G2_INFL			0x00FFFF0FUL
#define	SD_FNC_G3_INFL			0x00FFF0FFUL
#define	SD_FNC_G4_INFL			0x00FF0FFFUL
#define	SD_FNC_G5_INFL			0x00F0FFFFUL
#define	SD_FNC_G6_INFL			0x000FFFFFUL
#define   SD_FNC_G2_VEN         0x000FFFEFUL
#define	SD_FNC_GRP1			1U
#define	SD_FNC_GRP2			2U
#define	SD_FNC_GRP3			3U
#define	SD_FNC_GRP4			4U
#define	SD_FNC_GRP5			5U
#define	SD_FNC_GRP6			6U

#define	SD_FNC_NO_DS		0x100	// SD 2.0 default speed 25M
#define	SD_FNC_NO_HS		0x101	// SD 2.0 default speed 50M
#define	SD_FNC_NO_0			0x0
#define	SD_FNC_NO_1			0x1
#define	SD_FNC_NO_2			0x2
#define	SD_FNC_NO_3			0x3
#define	SD_FNC_NO_4			0x4
#define	SD_FNC_NO_5			0x5
#define	SD_FNC_NO_6			0x6
#define	SD_FNC_NO_7			0x7
#define	SD_FNC_NO_8			0x8
#define	SD_FNC_NO_9			0x9
#define	SD_FNC_NO_A			0xA
#define	SD_FNC_NO_B			0xB
#define	SD_FNC_NO_C			0xC
#define	SD_FNC_NO_D			0xD
#define	SD_FNC_NO_E			0xE
#define	SD_FNC_NO_F			0xF

#define	SD_FNC_AM_SDR12		0x0
#define	SD_FNC_AM_SDR25		0x1
#define	SD_FNC_AM_HS		0x1
#define	SD_FNC_AM_DS		0x0

#define	SD_FNC_AM_SDR50		0x2
#define	SD_FNC_AM_SDR104	0x3
#define	SD_FNC_AM_DDR50		0x4

#define GROUP_FN4_POWERLIMIT_288W_CAP    (4)
#define GROUP_FN4_POWERLIMIT_216W_CAP    (3)
#define GROUP_FN4_POWERLIMIT_180W_CAP    (2)
#define GROUP_FN4_POWERLIMIT_144W_CAP    (1)
#define GROUP_FN4_POWERLIMIT_072W_CAP    (0)

#define SD_FNC_PL_288W       (3)
#define SD_FNC_PL_216W       (2)
#define SD_FNC_PL_180W       (4)
#define SD_FNC_PL_144W       (1)
#define SD_FNC_PL_072W       (0)

typedef struct
{
    byte		sd_access_mode;
    byte		sd_drv_type;
    byte		sd_power_limit;
} sd_sw_func_t;

typedef struct
{
    byte	n_lss_dir: 4,	/* device-specify number of DIR LSS	*/
            n_lss_syn: 4;	/* device-specify number of DIR SYN	*/
    byte	n_fcu;			/* max block number in a flow control unit */
    byte	n_data_gap;		/* number of DIDL between DATA packets	*/
    byte	speed_range: 2, /* Device Range support	*/
            hibernate: 1,	/* device support hibernate or not	*/
            lanes: 4,		/* number of lanes	*/
            pwr_mode: 1;	/* device support power mode	*/
    u16	max_blk_len: 12,	/* card max block length	*/
        retry_cnt: 2,		/* card retry cnt setting	*/
        half_supp: 1,
        reserved: 1;
} uhs2_info_t;

#define MID_SANDISK   (0x3)

typedef struct
{
    u16 rca;
    byte	raw_cid[16];
    byte raw_csd[16];
    csd_t  csd;
    cid_t  cid;

    byte raw_scr[8];	/* for SD only */
    byte raw_ssr[64];	/* for SD only */
    sd_scr_t scr;

    byte card_ccs;		/* Card Capacity Status (ACMD41 response). 0: SDSC; 1: SDHC or SDXC.  This flag also can be used for MMC (OCR Access mode is sector mode or not) */
    byte card_s18a;		/* S18A (ACMD41 response) Switching to 1.8v Accepted */

    byte ddr_flag;		/* work at DDR mode */

    byte  io_signal_vol; /* Indicate which Io signal the card work ok */

#define CARD_IO_VDD_33V	0
#define CARD_IO_VDD_18V	1
#define CARD_IO_VDD_12V	2

    sd_sw_func_t  sw_func_cap;
    sd_sw_func_t sw_cur_setting;  /* current settings, especially access mode should not > target_access_mode  and sw_func_cap. */
} card_info_t;

/*
 * SCR field definitions
 */
#define SCR_SPEC_VER_0		0	/* Version 1.0 and 1.01 */
#define SCR_SPEC_VER_1		1	/* Version 1.10 */
#define SCR_SPEC_VER_2		2	/* Version 2.00 or Version 3.00 */

typedef struct
{
    byte   dev_id;		/* UHS2 Device Id; */
    uhs2_info_t uhs2_cap;
    uhs2_info_t uhs2_setting;
} uhs2_card_info_t;

typedef struct
{
    u32 part_capacity;
    u32 part_idx;
    bool write_protected;
} mmc_part_info_t;

#define EMMC_MODE_NONE  0
#define EMMC_MODE_HS200	1
#define EMMC_MODE_HS400 2

#define EMMC_1Bit_BUSWIDTH   0
#define EMMC_4Bit_BUSWIDTH   1
#define EMMC_8Bit_BUSWIDTH   2

typedef struct
{
    byte raw_extcsd[512];
    extcsd_t ext_csd;
    byte cur_hs_type;
    byte cur_buswidth;     /* 0: 1-bit    1: 4-bit     2: 8-bit */
    byte drv_strength;
} mmc_card_info_t;

typedef enum
{
    CARD_STATE_POWEROFF = 0, /* Card not present, or card initialize not start/finished, or card init failed */
    CARD_STATE_SLEEP,
    CARD_STATE_DEEP_SLEEP,
    CARD_STATE_WORKING,		/* set to this state when card can read write */
} card_pm_state_t;

typedef struct
{
    card_info_t info;
    mmc_card_info_t mmc;
    uhs2_card_info_t	uhs2_info;
    e_card_type card_type;
    sd_host_t * host;		/* pointer to sd_host structure */
    byte   has_built_inf;	/* Infinite transfer built or not */
    e_data_dir   last_dir;
    u32   last_sect;
    byte   inf_trans_enable;
    u32	quirk;				/* This is used for case which set accroding to card CID */
    bool initialized_once;  /* Indicate card was initialized successfully once. */
    bool quick_init;
    bool card_present;		/* this flag indicate whether card exist or not */
    card_pm_state_t state;
    bool locked;			/* this flag indicated whether card is locked or not */
    u64 sec_count;			/* Card Capacity */
    bool write_protected;
    bool card_chg;			/* to indicate whether card is changed */
    sd_sw_func_t sw_target_setting; /* This flag is used to store card last taraget setting according to register and capability(not include thermal) */
    /* below 2 field is used for degrade and error recovery it is set by degrade policy	*/
    u8   degrade_uhs2_range : 1, /* 0 means not degrade */
    degrade_uhs2_half : 1,		 /* 0 means not degrade */
    degrade_uhs2_legacy : 1,	/* 1 means degrade to legacy */
    degrade_final : 1; 			/* 1 means degrade to last mode, if init still failed set error flag of card */
    u16	degrade_freq_level;		/* the level is a index add to card start of  base freqncy table */
    /* below item is used for thremal control, it is set by thermal control function and used by card init and apis	*/
    u16 thermal_enable: 1,		/* 1 means card_init need to set card last mode according to this info */
    thermal_uhs2_range: 1,		/* 1 means RangeB, 0 means RangeA */
    thermal_uhs2_half_dis: 1,	/* 0 means use Half, 1 means not use Half */
    thermal_uhs2_lpm: 1,		/* 1 means low power, 0 means normal */
    thermal_heat: 1,			/* 1 means change to higher work mode, 0 means change to lower work mode */
    thermal_access_mode: 5,
    thermal_power_limit: 5;
    /* Error recover counter */
    u32 continue_init_fail_cnt;
    u32 adma_err_cnt;
    u32 continue_rw_err_cnt;
} sd_card_t;

typedef struct
{
    byte  *  driver_buff;
    virt_buffer_t    srb_buffer[MAX_WORK_QUEUE_SIZE]; /* this is used for dma case, for pio it is not used */
    u32 total_bytess;
    u32 offset;
    u32 srb_cnt;
    phy_addr_t  sys_addr;
} data_dma_mng_t;			/* this is used for sdma(like) & pio */

typedef struct
{
    e_data_dir	dir;
    u32		block_size;
    u32		block_cnt;
    data_dma_mng_t data_mng;
} sd_data_t;

typedef struct
{
    u32 argument;
    int	payload_cnt;
    u32 uhs2_header;
    byte cmd_index;
    host_trans_reg_t trans_reg[2];	/* set array to 2 for legacy acmd */
    byte trans_reg_cnt;
    u32 response[4];     /* for R2 Resp the byte order is byte[0]:127:120 byte[1]:119:112 ... ; for other is byte[0] is 15:8 ,byte[1]: 23:16... */
    sd_data_t * 	data;
    byte app_cmd: 1,
         uhs2_cmd: 1,
         muldat_cmd: 1,
         sd_cmd: 1,
         uhs2_set_pld: 1,
         hw_resp_chk: 1;
    u32  cmd_flag;
    byte  cmd_done: 1,	/* this flag is uesd to return whether command complete is occur */
       uhs2_nack: 1;	/* this flag is used to indicate whether uhs2 command is nack */
    cmd_err_t err;
    u32 timeout;
} sd_command_t;

#endif  /* end _CARD_H	*/


