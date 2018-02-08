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
*	File Name: Cfgmng.h
*
*	Abstract: This File is used to define interface for Dynamic configuration
*
*/

#ifndef _CFGMNG_H
#define _CFGMNG_H

#define REGISTRY_KEY_NUM  (73)      /* not contain the subitem "Parameters" */

#define MAX_FREQ_SUPP  26

#define CFG_TRANS_MODE_SDMA    0
#define CFG_TRANS_MODE_ADMA2  1
#define CFG_TRANS_MODE_ADMA3  2
#define CFG_TRANS_MODE_ADMA2_SDMA_LIKE  3
#define CFG_TRANS_MODE_ADMA3_SDMA_LIKE  4
#define CFG_TRANS_MODE_ADMA_MIX  5
#define CFG_TRANS_MODE_ADMA_MIX_SDMA_LIKE	6
#define CFG_TRANS_MODE_ADMA2_ONLY  7
#define CFG_TRANS_MODE_ADMA2_ONLY_SDMA_LIKE	8

#define CFG_TRANS_MODE_PIO        0xF

typedef struct
{
    u32 fixed_value_sdr104 : 4; /* output tuning SDR104 mode fixed value */
    u32 fixed_value_sdr50 : 4; /* output tuning SDR50 mode fixed value. */
    u32 fixed_value_ddr50 : 4; /* output tuning DDR50 mode fixed value. */
    u32 fixed_value_sd2 : 4; /* output tuning SD2 mode fixed value. */
    u32 enable_sdr104 : 1; /* output tuning SDR104 mode enable flag: 1 means enable, 0 means disable(default) . */
    u32 enable_sdr50 : 1; /* output tuning SDR50 mode enable flag: 1 means enable, 0 means disable(default) */
    u32 enable_ddr50 : 1; /* output tuning DDR50 mode enable flag: 1 means enable, 0 means disable(default) . */
    u32 enable_sd2 : 1; /* output tuning SD2 mode enable flag: 1 means enable, 0 means disable(default) . */
    u32 auto_or_fixed : 1; /* select output tuning Auto mode or fixed mode: 1 means Auto mode, 0 means fixed mode(default) . */
    u32 enable_dll_divider: 1; /* select output tuning Auto mode or fixed mode: 1 means Auto mode, 0 means fixed mode(default) . */
    u32 enable_emmc_hs400 : 1; /* output tuning eMMC HS400 mode enable flag: 1 means enable, 0 means disable(default) . */
    u32 fixed_value_emmc_hs400 : 4; /*  output tuning eMMC HS400 mode fixed value. */
    u32 reserved_1 : 4;
    u32 enable : 1; /* output tuning function Global enable flag: 1 means enable, 0 means disable(default) */
} cfg_output_tuning_item_t;

typedef struct
{
    u32 dma_mode: 4;
    /* 0: SDMA, 1: ADMA2, 2: ADMA3, 3: ADMA2_SDMA_Like, 4: ADMA3_SDMA_Like, 0xF: PIO, other: Reserved */
    u32 enable_dma_26bit_len: 1;      /* Enable dma 26bit data length,  0: Disable, 1: Enable */
    u32 enable_dma_64bit_address: 1;  /* Enable dma 64bit address  0: Disable, 1: Enable */
    u32 enable_dma_32bit_blkcount: 1;  /* enable 32bit block count   0: Disable, 1: Enable */
    u32 reserved_1: 24;
    u32 reserve: 1;					/* dma transfer mode setting valid,  0: invalid  1: valid */
} cfg_dma_mode_setting_t;

typedef struct
{
    u32 enable_legacy_inf: 1;  /* enable SD3.0 card infinite transfer mode    0: disable, 1: enable */
    u32 enable_sd40_inf: 1;  /* enable SD4.0 card infinite transfer mode    0: disable, 1: enable */
    u32 enable_mmc_inf: 1;  /* enable MMC card infinite transfer mode    0: disable, 1: enable */
    u32 enable_emmc_inf: 1;  /* enable eMMC card infinite transfer mode    0: disable, 1: enable */
    u32 reserved_1: 27;
    u32 enable_inf: 1;  /* infinite transfer mode main switch  0: disable, 1: enable */
} cfg_infinite_transfer_mode_t;

typedef struct
{
    u32 enable_cmdio_packet_test: 1;  /* 0: disable  1: enable */
    u32 enable_adma_descitem_test: 1;  /* ADMA descriptor item length test    0: Disable, 1: Enable */
    u32 reserved_1: 29;
    u32 enable_adma_test: 1;  /*  enable ADMA transfer test, 0: disable  1: enable */
} cfg_adma_test_setting_t;

typedef struct
{
    u32 value: 16;  /* unit: Kb, 0x4 = 4KB, 0x400 = 1MB */
    u32 reserved_1: 15;
    u32 reserve: 1;  /*  nable SDMA boundary length Setting 0: use the default boundary length  1: enable SDMA boundary length Setting */
} cfg_sdma_boundary_t;

typedef struct
{
    u32 enable_sdma_4bit_test: 1; /* Enable SDMA 4-bytes test mode  0: disable, 1: enable */
    u32 dis_sdma_buffer_alignment: 1; /* disable boundary alignment buffer for SDMA  0: enable, 1: disable */
    u32 reserved_1: 29;
    u32 enable_sdma_test: 1;  /*  enable sdma transfer test, 0: disable  1: enable */
} cfg_sdma_test_setting_t;

typedef struct
{
    u32 dma_buffer_size: 16;  /* DMA buffer size ,(unit: 64kb) */
    u32 dma_buffer_align: 4;   /* (unit: KB) */
    u32 reserved_1: 11;
    u32 reserve: 1; /* enable set DMA buffer size  0: use the default buffer size (1MB)  1: enable set new buffer size */
} cfg_dma_buffer_size_t;

typedef struct
{
    u32 value: 16;  /* max transfer length value (unit: 512byte) */
    u32 reserved_1: 15;
    u32 reserve: 1; /* enable set max transfer length  0: use the default max transfer length (1MB)  1: enable set */
} cfg_max_trans_len_t;

typedef struct
{
    u32 max_srb: 16; /* max number of SRB  ADMA2: set 1 SRBs  0: means 16 SRBs(default) */
    u32 enable_srb_merge: 1;  /* 0: disable  1: enable */
    u32 reserved_1: 14;  /* 0: disable  1: enable */
    u32 reserve: 1;  /*  tag queue settings valid 0: invalid  1: valid */
} cfg_tag_queue_capability_t;

typedef struct
{
    u32 dis_lighting_mode: 1; /*  disable lighting mode, 0: enable  1: disable */
    u32 dis_sd40_card: 1; /*  disable SD 4.0 card mode, 0: enable   1: disable */
    u32 dis_sd30_card: 1; /*  disable SD 3.0 card mode, 0: enable   1: disable */
    u32 reserved_1: 28;
    u32 reserve: 1;		 /* SD card mode disable settings valid, 0: invalid  1: valid */
} cfg_sd_card_mode_dis_t;

#define CFG_ACCESS_MODE_SDR12  0
#define CFG_ACCESS_MODE_SDR25  1
#define CFG_ACCESS_MODE_SDR50  2
#define CFG_ACCESS_MODE_SDR104 3
#define CFG_ACCESS_MODE_DDR50  4

typedef struct
{
    u32 value: 8; /*  Maximum Access mode select, 0h: SDR12, 1h: SDR25, 2h: SDR50, 3h: SDR104, 4h: DDR50 Default is 3h. */
    u32 reserved_1: 23;
    u32 reserve: 1; /*  Maximum access mode valid, 0: invalid   1: valid */
} cfg_cmd6_t;

#define CFG_DRIVER_TYPE_A  1
#define CFG_DRIVER_TYPE_B  0
#define CFG_DRIVER_TYPE_C  2
#define CFG_DRIVER_TYPE_D  3

typedef struct
{
    u32 value : 8; /*  Driver strength select, 0h: Type B, 1h: Type A, 2h: Type C, 3h: Type D. Default is 0h. */
    u32 reserved_1 : 23;
    u32 enable_set : 1; /*  enable driver strength select, 0: disable  1: enable */
} cfg_driver_strength_sel_t;

#define CFG_POWER_LIMIT_72   0
#define CFG_POWER_LIMIT_144   1
#define CFG_POWER_LIMIT_180   2
#define CFG_POWER_LIMIT_216   3
#define CFG_POWER_LIMIT_288   4

typedef struct
{
    u32 reserved_1: 31;
    u32 enable_ms_driver_sdio: 1; /*  Host support MS driver for SDIO card, 0: disable  1: enables */
} cfg_ms_sdio_ctrl_t;

typedef struct
{
    u32 reserved_1: 31;
    u32 enable_quick_init: 1; /*  Host support MS driver for SDIO card, 0: disable  1: enables */
} cfg_quick_init_ctrl_t;

#define CFG_TUNING_MODE_SW   0
#define CFG_TUNING_MODE_HW   1

typedef struct
{
    u32 value: 1;  /* tuning mode select,  0: software   1: hardware */
    u32 reserved_1: 30;
    u32 reserve: 1; /*  tuning mode select   valid 0: invalid 1: valid */
} cfg_tuning_mode_t;


typedef struct
{
    u32 reserved_1: 31;
    u32 dis_mmc_func: 1; /* Disable MMC function.    0: enable      1: disable */
} cfg_mmc_mode_dis_t;


typedef struct
{
    u32 enable_ddr_mode : 1;  /* eMMC enable DDR mode, 0: disable, 1: enable (Default: 0) */
    u32 enable_18_vccq : 1;  /* eMMC card use 1.8V Vccq   0: no use   1: use */
    u32 dis_hs : 1;   /* eMMC disable high speed, 0: Don't disable, 1: Disable (Default: 0) */
    u32 dis_4bit_bus_width : 1; /* eMMC disable 4-bit bus, 0: Don't disable, 1: Disable (Default: 0) */
    u32 dis_8bit_bus_width : 1;  /* eMMC disable 8-bit bus, 0: Don't disable, 1: Disable (Default: 0) */
    u32 enable_force_hs200 : 1; /* switch eMMC to hs200 mode force or automatically   0: automatically switch    1: force switch */
    u32 enable_force_hs400 : 1; /* switch eMMC to hs400 mode force or automatically   0: automatically switch    1: force switch */
    u32 enable_12_vccq : 1; /* eMMC card use 1.2V Vccq   0: no use   1: use */
    u32 enable_18_vcc : 1; /* eMMC card use 1.8V Vcc   0: use 3.3v Vcc   1: use 1.8v Vcc */
    u32 drv_strength : 4;  /*  Set the driver strength for emmc hs400/hs200 mode (0: Type0,1: Type1,2: Type2,3: Type3,4: Type4) */
    u32 enable_force_hs : 1;   /*  force switch HS timing no matter whether the card support HS200/HS400   0: disable   1: enable */
    u32 reserved_1 : 17;
    u32 emmc_enable : 1; /*  force eMMC work flow     0: auto init work flow     1: force eMMC work flow */
} cfg_emmc_mode_t;

#define CFG_UHS2_FULL_MODE  0
#define CFG_UHS2_HALF_MODE  1
#define CFG_UHS2_FAST_MODE  0
#define CFG_UHS2_LOW_POWER  1
#define CFG_UHS2_RANGE_A  0
#define CFG_UHS2_RANGE_B  1

typedef struct
{
    u32 min_lss_syn: 4; /* Min N_LSS_SYN select. 0h: 4*16 LSS, 1h...Fh: 4*(1...15) LSS */
    u32 min_lss_dir: 4; /* Min N_LSS_DIR select. 0h: 8*16 LSS, 1h...Fh: 8*(1...15) LSS */
    u32 min_data_gap_sel: 8; /* Min N_DATA_GAP select. 00h: Reserved 01h: 1 LSS, FFh: 255 LSS */
    u32 max_nfcn_sel: 8; /*  Max N_FCU select. 00h: 256 blocks, FFh: 255 blocks */
    u32 reserve_nfcu: 1;
/* Use the registry value or use the driver to decide the host capability of the NFCU value. 0 means to use the driver, 1 means to use the registry value */
    u32 reserve_syn_dir_gap: 1; /* N_LSS_SYN/N_LSS_DIR/N_DATA_GAP setting mode, 0: Spec mode, 1: Registry priority mode */
    u32 half_full_sel: 1; /*  0x9ch[15]:Half/Full Selection For DCMD: 0: Full/ 1:Half */
    u32 fast_low_pwr_sel: 1; /* 0x140h[0]:Power Mode:  0: Fast Mode/ 1: Low Power Mode */
    u32 max_speed_range_sel: 1; /* 0x144h[7:6]: Max Speed Range:  0:Rang A/ 1:Rang B */
    u32 reserved_1: 2;
    u32 reserve: 1; /*  uhs2 setting valid, 0: invalid   1:valid */
} cfg_uhs2_setting_t;


typedef struct
{
    u32 enable_power_off_vdd1: 1; /*  power off vdd1 from UHSII to UHSI switch. 1 means enable this function, 0 means disable this function. */
    u32 enable_full_reset_reinit: 1; /* The driver will use fullreset reinit instead power cycle reinit when Init UHS2 first time failed. 1:enable, 0:disable */
    u32 enable_internal_clk_dormant: 1; /* Enable disable internal clock when go dormant  0:Disable 1:Enable */
    u32 disable_scramb_mode: 1; /*  1: Disable, 0: Enable */
    u32 reserved_1: 27;
    u32 reserve: 1; /*  UHS2 setting valid, 0: invalid   1:valid */
} cfg_uhs2_setting2_t;

#define CFG_UHS2_TEST_BLOCK  0
#define CFG_UHS2_TEST_BYTE    1

typedef struct
{
    u32 data_dcmd_test_option: 1; /* PIO & DMA DCMD test option */
    u32 byte_block_sel: 1; /* Byte or block mode, 0h: Block mode, 1h: Byte mode */
    u32 enable_uhs2_init_loop: 1; /* UHS2 initialize loop test, 0h: Disable, 1h: Enable */
    u32 enable_uhs2_auto_test: 1; /* UHS2 mode auto test, 0h: Disable, 1h: Enable */
    u32 enable_dormant_test: 1; /* Dormant stress test, 0: Disable, 1: Enable */
    u32 enable_gpio_test: 1; /* enable GPIO test for UHS2 (PCR 0xd0 0xd4)   0: disable   1: enable */
    u32 reserved_1: 25;
    u32 enable_uhs2_card_test: 1; /*  enable UHS2 card test, 0: disable   1: enable */
} cfg_uhs2_card_test_item_t;

#define CFG_DCM_LOW_MODE 0
#define CFG_DCM_HIGH_MODE 1

typedef struct
{
    u32 value: 1; /* DM/DN/Divider settings in registry 0: Low mode, >0: High mode */
    u32 reserved_1: 30;
    u32 reserve: 1; /* set DM/DN for FPGA chip valid, 0: invalid  1: valid */
} cfg_fpga_dcm_mode_t;

typedef struct
{
    u32 value: 31;
    u32 enable_set: 1;
} cfg_clk_driver_strength_33v_t;

typedef struct
{
    u32 value: 31;
    u32 enable_set: 1;
} cfg_data_driver_strength_33v_t;

typedef struct
{
    u32 value: 31;
    u32 enable_set: 1;
} cfg_data_driver_strength_18v_t;

typedef struct
{
    u32 value: 31;
    u32 enable_set: 1;
} cfg_clk_driver_strength_18v_t;

typedef struct
{
    u32 time_s: 31; /*  auto power off time. unit second (Default: 10) */
    u32 enable: 1; /*  Enable <Auto Power OFF> function, 0: Disable, 1: Enable (Default: 1) */
} cfg_auto_poweroff_time_t;

typedef struct
{
    u32 time_ms: 8; /* The time to enter sleep after the card power off */
    u32 reserved_1: 23;
    u32 enable_sleep_func: 1;  /* 0: Disable 1: Enable */
} cfg_auto_sleep_t;

typedef struct
{
    u32 time_ms: 31; /*  The time interval from read/write request complete to stop the infinite transfer. Unit: ms */
    u32 enable: 1; /*  enable/disable stop infinite transfer timer 0: disable 1: enable */
} cfg_stop_inf_timer_t;

typedef struct
{
    u32 time_ms: 30; /* The time to send the go dormant command after R/W SRB finished, The unit is millisecond. */
    u32 enable_hbr: 1; /*  1: means to use hibernate command, 0 means to use the dormant command. */
    u32 enable_dmt_func: 1; /* 0: Disable 1: Enable */
} cfg_auto_uhs2dmt_timer_t;

typedef struct
{
    u32 delay_us: 8; /*  the delay time before check data[0] line state after inserting card in the card initialization (unit: 100us) */
    u32 reserved_1: 23;
    u32 enable_set: 1; /*  enable check data[0] line state at the beginning of inserting card      0: disable   1: enable */
} cfg_check_data0_line_t;

typedef struct
{
    u32 reserved_1: 31;
    u32 enable_save_pci_register: 1; /* enable/disable the function to backup/restore PCI bug fix register values. 1: enable, 0: disable */
} cfg_pci_bus_driver_bug_fix_t;

typedef struct
{
    u32 enable_bak_parta: 1; /*  part A registers values backup and restore enable bit at D3/resume. 1:enable the function,  0 : disable */
    u32 enable_bak_partb: 1; /*  part B registers values backup and restore enable bit at D3/resume. 1:enable the function  0 : disable */
    u32 enable_registry_bak_setting: 1;  /* Enable/disable the registry to backup/restore for PCI bug fix/PartA/PartB. 1: enable, 0: disable */
    u32 reserved_1: 28;
    u32 reserve: 1; /* part a part b recover setting valid, 0: invalid  1: valid */
} cfg_pci_register_backup_t;

typedef struct
{
    u32 max_snoop_val: 10; /*  max snoop latency value equals PCR 0x234[9:0] */
    u32 max_snoop_scale: 3; /*  max snoop latency scale value equals PCR 0x234[12:10] */
    u32 reserved_1: 3;
    u32 max_no_snoop_val: 10; /*  max no-snoop latency value equals PCR 0x234[25:16] */
    u32 max_no_snoop_scale: 3; /*  max no-snoop latency scale value equals PCR 0x234[28:26] */
    u32 reserved_2: 3;
} cfg_bios_snoop_t;

#define CFG_ENABLE_PCI_L12    1
#define CFG_ENABLE_PCI_L11    2
#define CFG_ENABLE_ASPM_L12 4
#define CFG_ENABLE_ASPM_L11 8

typedef struct
{
    u32 pm_mode_sel: 4; /* The value equals PCR 0x248[3:0] (ASPM L1.1:0x248[3]  ASPM L1.2: 0x248[2]  PCI-PM L1.1:0x248[1]  PCI-PM L1.2: 0x248[0]) */
    u32 l12_threshold_val: 10;  /* The value equals the PCR 0x248[25:16]. The LTR L1.2 threshold value */
    u32 l12_threshold_scale: 3;  /* The value equals the PCR 0x248[31:29]. The LTR L1.2 threshold scale */
    u32 enable_req_slow_ltr: 1; /* value equals PCR 0x3E8[31]: nonsnoop latency requirement bit for slow LTR(1. requirement 0: no requirement) */
    u32 enable_req_fast_ltr: 1; /* value equals PCR 0x3Ec[31]:  nonsnoop latency requirement bit for fast LTR(1. requirement 0: no requirement) */
    u32 enable_pm_mode_sel: 1; /*  Enable/disable the function to set the pm_mode_sel value to PCR 0x248. (0 means disable, 1 means enable) */
    u32 reversed_1: 11;
    u32 dis_l1_substate: 1; /* value equals bit[28] of PCR 0x3E0,disable or enable L1 substate */
} cfg_bios_l1_substate_t;

typedef struct
{
    u32 pcr_ctx_en : 1;
    u32 new_flow_en : 1;
    u32 reversed: 28;
    u32 sw_en: 1;
    u32 hw_sw_control_sel: 1;
} cfg_d3silence_t;

typedef struct
{
    u32 ep_nfts_value: 8; /* The value equals the PCR 0x74[7:0]: EP_NFTS_Value, NFTS value, default: 8'h10 */
    u32 aspm_l0s_exit_latency: 3; /* The value equals PCR 0xf4[21:19], the ASPM L0s Exit Latency. The default value is 3. */
    u32 enable_ltr_mechanism: 1; /* The value equals PCR A8h[10],enable or disable LTR mechanism. */
    u32 dis_mmi_led_pwroff: 1; /* The value equals PCR 0xdc[13], enable or disable LED output or not. 1: Turn off MMI LED  0: Turn on */
    u32 dis_rtd3: 1; /*  disable RTD3 function, the value equals PCR 0x3e0[29] (1'b1: disable   1'b0: enable) */
    u32 aspml1_mode_hpab: 1; /*  value equals PCR 0xf0[0]. Insert card and power on, it is HPA mode, pull out card, it is LPB mode, default 1'b1 */
    u32 aspml1_mode_lpb: 1; /*  The value will be set to the PCR 0xf0[5] in FJ2/Seabird and PCR 0xf0[1] in SeaEagle A0/A1. */
    u32 enable_clock_power_mng: 1; /* value equals PCR 0x90[8], enable clock power management. */
    u32 enable_aspm_mode: 2; /* The value equals PCR 0x90[1:0], enable or disable ASPM L0s&L1. */
    u32 reserved_1: 12;
    u32 enable_bios_part_a: 1; /*  Enable Use the driver to set the class A of the BIOS setting registers. 1 means use the driver, 0 means don't use. */
    cfg_bios_snoop_t  bios_snoop;
} cfg_bios_part_a_t;

typedef struct
{
    u32 enter_pcil1_delay_us: 4; /* The value equals the PCR 0xe0[31:28]: PCI-PM L1 Entrance Timer  (0: 2us    1: 4us    2: 8us) */
    u32 enter_aspml1_delay_us: 4; /*  The value equals the PCR 0xfc[19:16]: ASPM L1 Entrance Timer   (0: 2us    1: 4us    2: 8us) */
    u32 dis_default_payload: 1; /* disable use the default max payload size   0: use default max payload size (128bytes)       1: use the function to get the max payload size */
    u32 reserved_1: 22;
    u32 enable_set_part_b: 1; /*  Use the driver to set the class B of the BIOS setting registers. 1 means use the driver, 0 means don't use. */
} cfg_bios_part_b_t;

typedef struct
{
    u32 aspm_int_timer_s: 2; /*  equals PCR 0xf0[9:8] (2'b00: 1s; 2'b01: 5s; 2'b10: 10s; 2'b11: 60s) */
    u32 enable_int_active: 1; /* enable or disable the interrupt timer for the scsiport driver. (PCR 0xf0[13] 1:enable the function, 0: disable the function) */
    u32 reserved_1: 28;
    u32 enable_set: 1; /* enable or disable to set interrupt active function */
} cfg_interrupt_timer_t;


typedef struct
{
    u32 reserved_1: 31;
    u32 is_fpga_chip: 1; /*  Whether the device is FPGA. 1 means FPGA, 0 means ASIC. */
} cfg_device_type_ctrl_t;

typedef struct
{
    u32 int_check_en : 1; /*  check OCB status in the interrupt work flow 0: disable check ocb in the interrupt work flow     1: enable in the interrupt check */
    u32 reserved_1: 30;
    u32 sw_pwroff_en: 1; /*  Enable software power off FET/LDO for OCB */
    /* 0: Hardware power off FET/LDO  1: Software power off FET/LDO */
} cfg_ocb_ctrl_t;

#define CFG_POLARITY_PIN_LOW   0
#define CFG_POLARITY_PIN_HIGH  1
typedef struct
{
    u32 polarity_ctrl_pin: 1; /*  polarity control pin, 1: high   0: low */
    u32 reserved_1: 30;
    u32 enable_ctrl_polarity_pin: 1; /* enable control polarity control pin, It is only valid with the FJ2 chip. 0: disable     1: enable */
} cfg_polarity_ctrl_t;

typedef struct
{
    u32 reversed_1: 31;
    u32 enable_ltr_patch: 1; /*  1: enable LTR patch. 0:disable LTR patch.  if LTR patch enable, it only affect  FJ2 & SeaBird chip. */
} cfg_ltr_c10_patch_t;

typedef struct
{
    u32 power_off_wait_ms: 16;  /* The delay for the power off. The unit is ms. */
    u32 power_on_wait_ms: 16;  /* The delay for the power on. The unit is ms. */
} cfg_power_wait_time_t;

#define CFG_HW_CTRL_RTD3	0
#define CFG_SFT_CTRL_RTD3	1

typedef struct
{
    u32 adapter_idle_time_s: 8; /* system enter D3 time, the unit is 1 second. */
    u32 disk_idle_time_s: 8;       /*  driver enter request D3 function time, the unit is second */
    u32 d3_work_mode_sel: 2; /*  D3 work mode select (PCR0x3f0[29:28]) */
    u32 enable_rtd3: 1;         /* enable/disable RTD3 function (software). 0:disable, 1:Enable. */
    u32 enable_d3silence: 1;  /* enable D3Silence function  0:disable    1: enable */
    u32 d3silence_submode_sel: 1;  /* select D3 silence sub mode   0:sub mode 1    1: sub mode 2 */
    u32 reserved_1: 10;
    u32 rtd3_ctrl_mode: 1; /* hardware/software select bit. */
    /*   1: use the registry to control RTD3 disable/enable, PSD_MODE[18]. */
    /*   0: use the hardware register to control RTD3 disable/enable,  PCR 0x3e0[29] */
} cfg_psd_mode_t;

#define CFG_THERMAL_SENSOR_HOT    0
#define CFG_THERMAL_SENSOR_COOL  1
#define CFG_THERMAL_USE_I2C           1
#define CFG_THERMAL_USE_GPIO         0

typedef struct
{
    u32 gpio_level: 1; /* 0: GPIO High means Thermal Sensor Hot state, GPIO Low means Thermal Sensor Cool state. 1: GPIO High means Thermal Sensor Cool state, GPIO Low means Thermal Sensor Hot state */
    u32 gpio_i2c_sel: 1; /* The GPIO/I2C selection for thermal control function. 1 means to use I2C, 0 means to use GPIO. */
    u32 reserved_1: 29;
    u32 enable_thermal_func: 1; /* Enable the thermal control function. 1 means enable, 0 means disable. */
} cfg_thermal_control_en_t;

typedef struct
{
    u32 reserved_1: 31;
    u32 enable_check_timer: 1; /* enable/disable timer for thermal check  0: disable 1: enable */
} cfg_thermal_timer_ctrl_t;

typedef struct
{
    u32 timer_ms; /*  the timer value for the Thermal Check (GPIO check), unit: ms */
} cfg_thermal_control_timer_t;

typedef struct
{
    u32 enable_uhs2_range_mode: 1; /* Enable UHS2 Range Mode when Do thermal control. 0:disable(default) 1:enable */
    u32 enable_uhs2_duplex_mode: 1; /* Enable UHS2 Duplex Mode switch when do thermal control. 0:disable(default) 1:enable */
    u32 enable_uhs2_power_mode: 1; /* Enable UHS2 Power Mode switch when do thermal control. 0:disable(default) 1:enable */
    u32 reserved_1: 28;
    u32 enable_legacy_access_mode: 1; /*   Enable Legacy SD card Access Mode switch when do thermal control 0:disable(default) 1:enable */
} cfg_thermal_control_ctrl_t;

typedef struct
{
    u32 value: 16; /*  the upper limitation temperature for I2C thermal control function */
    u32 reserved_1: 15;
    u32 reserve: 1; /*  set the upper limitation temperature for I2C thermal control function  valid */
    /*  0: use the default mode      1: set the upper limitation temperature */
} cfg_thermal_temperature_t;

typedef struct
{
    u32 value: 2; /*  main ldo setting for uhs2,if enable then wirte [1:0] to 0x68[11:10] for uhs2 when power on */
    u32 reserved_1: 29;
    u32 enable: 1; /*  enable bit */
} cfg_ldo_t;

typedef struct
{
    u32 soft_reset_delay_ms: 30; /* if failsafe patch enable,it control Delay time before software-reset-all in failsafe patch function. Unit ms. */
    u32 enable_soft_reset_delay: 1; /* enable delay time before software-reset-all in failsafe patch  0:disable  1:enable */
    u32 enable_failsafe_func: 1; /*  1: means enable software reset all & fail safe patch. it only affect SeaEagle chip.0:mean disable this patch */
} cfg_sw_reset_all_cfg_t;

typedef struct
{
    u32 dis_failsafe_delay_ms: 4; /* if fails safe patch enable, it control delay time after do disable failsafe action(ms). */
    u32 reserved_1: 27;
    u32 enable_aft_disable_failsafe_delay: 1; /* if fail safe patch enable, enable delay time after disable failsafe action . 0: disable  1:enable */
} cfg_disable_failsafe_delay_ctrl_t;

typedef struct
{
    u32 value: 16;
    u32 reserved_1: 15;
    u32 reserve: 1; /*  enable set the card initialize (ACMD41) ready timeout. Default: 1500ms */
} cfg_timeout_t;

typedef struct
{
    u32 value: 31; /* The debounce count value, it will be set to the PCR 0x324[30:0]. */
    u32 enable_deb_count: 1; /*  enable/disable the function to modify the debounce count. 0 means disable, 1 means enable. */
} cfg_cd_debounce_count_t;

/* ----------------------- Registry classify --------------------*/

typedef struct
{
    cfg_cmd6_t  max_access_mode;
    cfg_driver_strength_sel_t  driver_strength_sel;
    cfg_cmd6_t  max_power_limit;
} cfg_card_cmd6_set_t;

typedef struct
{
    cfg_uhs2_setting_t  uhs2_setting;
    cfg_uhs2_setting2_t  uhs2_setting2;
} cfg_uhs2_card_item_t;

typedef struct
{
    u32 delay_ms: 31;
    u32 en: 1; //
} cfg_card_retry_delay_t;

typedef struct
{
    cfg_sd_card_mode_dis_t  sd_card_mode_dis;
    cfg_card_cmd6_set_t  card_cmd6_set;
    cfg_ms_sdio_ctrl_t  ms_sdio_ctrl;
    cfg_quick_init_ctrl_t quick_init_card;
    cfg_tuning_mode_t  tuning_mode;
    cfg_mmc_mode_dis_t  mmc_mode_dis;
    cfg_emmc_mode_t  emmc_mode;
    cfg_uhs2_card_item_t  uhs2_card_item;
    cfg_card_retry_delay_t init_delay;
} cfg_card_item_t;

/* -------------------- card item end ----------------------*/

typedef struct
{
    cfg_dma_mode_setting_t  dma_mode_setting;
    cfg_infinite_transfer_mode_t  infinite_transfer_mode;
    cfg_sdma_boundary_t  sdma_boundary;
    cfg_tag_queue_capability_t  tag_queue_capability;
} cfg_transfer_mode_item_t;

typedef struct
{
    u32 start: 16,
        end: 16;
} cfg_freq_item_t;

typedef struct
{
    cfg_freq_item_t fUHS2M;
    cfg_freq_item_t f200M;
    cfg_freq_item_t f100M;
    cfg_freq_item_t fddr50M;
    cfg_freq_item_t fddr50MInputTuning;
    cfg_freq_item_t f75M;
    cfg_freq_item_t f50M;
    cfg_freq_item_t f25M;
    cfg_freq_item_t f400K;
    cfg_freq_item_t f_emmc_200M;
    cfg_freq_item_t f_emmc_ddr50M;
    cfg_freq_item_t f_emmc_50M;
    cfg_freq_item_t f_emmc_25M;
    cfg_freq_item_t f_emmc_400K;
} cfg_max_freq_item_t;

typedef struct
{
    cfg_transfer_mode_item_t transfer_mode_item;
    cfg_max_freq_item_t  max_freq_item;
    cfg_ocb_ctrl_t  ocb_ctrl;
    cfg_bios_l1_substate_t  bios_l1_substate;
    cfg_d3silence_t d3_silence;
} cfg_host_item_t;
/* -------------------- host item end ---------------------- */

typedef struct
{
    cfg_ltr_c10_patch_t  ltr_c10_patch;
    cfg_sw_reset_all_cfg_t  sw_reset_all_cfg;
    cfg_polarity_ctrl_t  polarity_ctrl;
    cfg_disable_failsafe_delay_ctrl_t  disable_failsafe_delay_ctrl;
} cfg_issue_fix_item_t;
/* -------------------- issue fix item end ---------------------- */

typedef struct
{
    cfg_ldo_t  main_ldo_idle;
    cfg_ldo_t  main_ldo_uhs2;
    cfg_ldo_t  main_ldo_uhs1;
} cfg_ldo_setting_item_t;

typedef struct
{
    cfg_thermal_control_en_t  thermal_control_en;
    cfg_thermal_timer_ctrl_t  thermal_timer_ctrl;
    cfg_thermal_control_timer_t  thermal_control_timer;
    cfg_thermal_control_ctrl_t  thermal_control_ctrl;
    cfg_thermal_temperature_t  thermal_control_upper_temperature;
    cfg_thermal_temperature_t  thermal_control_lower_temperature;
} cfg_thermal_ctrl_item_t;

typedef struct
{
    u32 value: 1; /*  SW cfg */
    u32 reserved_1: 30;
    u32 enable: 1; /*  SW enable bit, or vendor PCR control */
} cfg_sw_write_protect_item_t;

typedef struct
{
    cfg_psd_mode_t         psd_mode;
    cfg_thermal_ctrl_item_t  thermal_ctrl_item;
    cfg_ldo_setting_item_t  ldo_setting_item;
    cfg_output_tuning_item_t	 output_tuning_item;
    cfg_sw_write_protect_item_t  sw_write_protect;
} cfg_feature_item_t;
/* -------------------- feature item end ---------------------- */


typedef struct
{
    cfg_auto_poweroff_time_t  auto_poweroff_time;
    cfg_auto_sleep_t  auto_sleep_control;
    cfg_stop_inf_timer_t  auto_stopinf_timer;
    cfg_auto_uhs2dmt_timer_t  auto_dormant_timer;
} cfg_timer_item_t;

/* -------------------- timer item end ---------------------- */

typedef struct
{
    u32  resume_delay_us;
    u32  resume_power_on_delay_ms;
    u32  dmt_delay_bef_stop_clk_us;
    u32  dmt_delay_aft_stop_clk_us;
    u32  dmt_delay_aft_pwroff_ms;
    u32  dmt_delay_aft_st_refclk_us;
} cfg_uhs2_delay_item_t;

typedef struct
{
    cfg_uhs2_delay_item_t  uhs2_delay_item;
    cfg_power_wait_time_t  power_wait_time;
    cfg_timeout_t  uhs2_native_data_timeout;
    cfg_timeout_t  tuning_timeout;
    cfg_timeout_t  write_data_timeout;
    cfg_timeout_t read_data_timeout;
    cfg_timeout_t  non_data_timeout;
    cfg_timeout_t r1b_data_timeout;
    cfg_timeout_t  cardinit_timeout;
} cfg_timeout_item_t;

/* -------------------- time item end ---------------------- */

typedef struct
{
    cfg_device_type_ctrl_t  fpga_ctrl;
} cfg_fpga_item_t;

/* -------------------- fpga item end ---------------------- */

typedef struct
{
    u32 card_reader: 1; /*   1: means card_reader mode: for card reader mode event not insert card, windows disk manager will have empyt disk */
    u32  removable : 1; /* 1:means removable 0 means:non-removable */
    u32  hw_timer: 1;
    u32 removable_pnp: 1;
    u32 backup_part_b: 1; /*  back up/restore partB */
    u32 backup_part_a: 1; /*  back up/restore partA */
    u32 dis_patch_ntfs_verify_rtd3: 1;
    u32 dis_patch_rtd3_idle_ref_cnt: 1;
    u32 dis_patch_s3s4_capacity: 1; /*  fix OS s3s4 bug by bus change for same card type. */
    u32 delay_for_failsafe_s3resume: 4; /*  fix SeaEagle s3 resume no card stress test issue */
    u32 failsafe_en: 1; /*  fix SeaEagle s3 resume no card stress test issue */
    u32 reserved_1: 17;
    u32 reserve: 1;
} cfg_driver_item_t;

/* -------------------- driver item end ---------------------- */


/* -------------------- error recovery item end ---------------------- */

#define MAX_PCR_SETTING_SIZE 256

typedef struct
{
    u16 addr;	/*  PCR address */
    u16 mask;	/*  PCR mask */
    u16 val;	/*  PCR value */
    u16 valid_flg;
    u32 type;/* 0 : PCR; 1: bar0; */
} cfg_pcr_t;

typedef struct
{
    cfg_pcr_t  pcr_tb[MAX_PCR_SETTING_SIZE];
    u32 cnt; 	/*  valid counter for pcr settings */
} cfg_pcr_item_t;

typedef struct
{
    u32 test_id;
    u32 test_loop;/*  0 means infinite */
    u32 test_param1;
    u32 test_param2;
} cfg_testcase_t;

typedef struct
{
	cfg_card_item_t  card_item;
	cfg_host_item_t  host_item;
	cfg_issue_fix_item_t  issue_fix_item;
	cfg_feature_item_t  feature_item;
	cfg_timer_item_t  timer_item;
	cfg_timeout_item_t  timeout_item;
	cfg_fpga_item_t  fpga_item;
	cfg_driver_item_t driver_item;
	cfg_testcase_t test_item;
	/*		mem variable	*/
	cfg_pcr_item_t	 pcr_item;
	/* Directly values: */
	u32		dmdn_tbl[MAX_FREQ_SUPP];
	bool	boot_flag;
} cfg_item_t;

void cfgmng_init(void);
void cfg_print_debug(PVOID cfg_item);
cfg_item_t * cfgmng_get(e_chip_type chip_type,  bool boot);

void cfg_dma_mode_dec(cfg_item_t * cfg, u32 dec_dma_mode);
void cfg_dma_addr_range_dec(cfg_item_t * cfg, u32 dma_range);
void cfg_emmc_busw_supp(cfg_emmc_mode_t * emmc_mode, u8 bus_width);    /*  0: 1bit   1: 4bit     2: 8bit */
bool cfg_dma_need_sdma_like_buffer(u32 dma_mode);

void os_load_pcr_cb(void * cfgp, u32 type, u32 idx, u32 addr, u32 value);
void os_load_dmdn_cb(void * cfgp, u32 type, u32 idx, u32 addr, u32 value);

void cfgmng_init_chipcfg(e_chip_type chip_type, cfg_item_t * cfg, bool reinit);
void cfgmng_update_dumpmode(cfg_item_t * cfg, e_chip_type chip_type);

#endif          /*   end _CFGMNG_H */
