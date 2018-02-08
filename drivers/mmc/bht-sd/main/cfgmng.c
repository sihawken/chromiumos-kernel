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
* 	File Name: CfgMng.c
* 
* 	Abstract: This Source file used to Mangage Dynamic configuration
* 
* 
* 
*/

#include "../include/basic.h"
#include "../include/debug.h"
#include "../include/util.h"

#define TRUE 1
#define FALSE 0

#define DMDN_TYPE_CNT	3

/* 0    1     2      3        4     5       6       7        8      9      10        11     12    13    14   15   16
 UHS2  UHS2M1 UHS2M2 UHS2M3 SD200 SD200M1 SD200M2 SD200M3 SD100M SD100M1 SD100M2 SD100M3 SD75M DDR50 50MZ 25MZ 400K DDR50InputTuning
*/

cfg_item_t  g_cfg[CHIP_TYPE_COUNT][2];    /* global definition about configuration structure */

u32 g_dmdn_divider_tbl[DMDN_TYPE_CNT][MAX_FREQ_SUPP] =
{
/* SDS, Fujin2 */
    {
        0x1f340002, 0x18230002, 0x181f0002, 0x181b0002, /*UHSII*/
        0x1f340000, 0x18230000, 0x181f0000, 0x181b0000, /*SDR104=208M*/
        0x18270001, 0x18230001, 0x181F0001, 0x181B0001, /*100M*/
        0x181d0001, 0x18270002, 0x18270002, 0x18270004, 0x182700FA,
        0xFFFF0001,
        0x18270000, 0x18230000, 0x181f0000, 0x181b0000, /* 200M ~ 140M */
        0x18270002, 0x18270002, 0x18270004, 0x182700fa  /*50M  25M  400K*/
    },

/* Seabird, SeaEagle */
    {
        0x2c280002, 0x27140002, 0x2B1C0002, 0x2C1A0002,/*UHSII*/
        0x2c280000, 0x27140000, 0x2B1C0000, 0x2c1A0000,/*SDR104=200M*/
        0x25100001, 0x27140001, 0x2B1C0001, 0x2C1A0001,/*100M*/
        0x250C0001, 0x25100002, 0x25100002, 0x25100004, 0x251000FA,
        0x35100001,
        0x2c280000, 0x27140000, 0x2b1c0000, 0x2c1a0000, /* 200M ~ 140M */
        0x25100002, 0x25100002, 0x25100004, 0x251000fa  /*50M  25M  400K*/
    },

/* SeaEagle2 */
    {
        0x2c280002, 0x27140002, 0x2B1C0002, 0x2c1a0002, /*UHSII*/
        0x2c280000, 0x27140000, 0x2B1C0000, 0x2c1a0000, /*SDR104=208M*/
        0x25100001, 0x27140001, 0x2b1c0001, 0x2c1a0001, /*100M*/
        0x250c0001, 0x25100002, 0x25100002, 0x25100004, 0x251000fa,
        0x35100001,
        0x25100000, 0x27140000, 0x2b1c0000, 0x2c1a0000,  /* 200M ~ 140M */
        0x25100002, 0x25100002, 0x25100004, 0x251000fa  /*50M  25M  400K*/
    }
};

/* UHS2  UHS2M1 UHS2M2 UHS2M3 SD200 SD200M1 SD200M2 SD200M3 SD100M SD100M1 SD100M2 SD100M3 SD75M DDR50 50MZ 25MZ 400K */

u32 g_dmdn_divider_tbl_fpga[MAX_FREQ_SUPP] =
{
    0x05030002/*208/4*/, 0x05030002/*187.5/4*/, 0x05030002/*16.7/4*/, 0x05030002/*145.8/4*/,  /*UHSII*/
    0x08050001/*200/2*/, 0x08050001/*180/2*/, 0x08050001/*160.7/2*/, 0x08050001/*140.6/2*/,   /*SDR104*/
    0x08050001/*100*/, 0x08050001/*90*/, 0x08050001/*80.4*/, 0x08050001/*70.3*/,   /*100M*/
    0x08050002/*75*/, 0x08050002/*50*/, 0x08050002/*50*/, 0x08050004/*25*/, 0x080500FA/*400K*/,
    0x080a0001 /* DDR50Inputtuning */
};

static void cfg_parse(cfg_item_t * cfg, e_chip_type chip_type);
static void cfg_set_default_val(cfg_item_t * cfg, e_chip_type type);

void cfgmng_init_chipcfg(e_chip_type chip_type, cfg_item_t * cfg, bool reinit)
{
    cfg_driver_item_t driver_item;
    cfg_psd_mode_t psd_mode;
    u32 bit64 = 0;

    DbgInfo(MODULE_CFG_MNG , FEATURE_CFG_TRACE , NOT_TO_RAM, "========================================\n");
    DbgInfo(MODULE_CFG_MNG , FEATURE_CFG_TRACE , NOT_TO_RAM, "ChipType=%d, boot_flag = %d\n", chip_type, cfg->boot_flag);

    if(reinit)
    {
        driver_item = cfg->driver_item;
        psd_mode = cfg->feature_item.psd_mode;
        bit64 = cfg->host_item.transfer_mode_item.dma_mode_setting.enable_dma_64bit_address;
    }
    cfg_set_default_val(cfg, chip_type);
    os_cfg_load(cfg, chip_type);
    cfg_parse(cfg, chip_type);

    if(reinit)
    {
        cfg->driver_item = driver_item;
        cfg->feature_item.psd_mode = psd_mode;
        cfg->host_item.transfer_mode_item.dma_mode_setting.enable_dma_64bit_address = bit64 ? 1 : 0;
    }
}

void cfgmng_init()
{
    u8 i = 0;
    e_chip_type chip_type;
    for(i = 0; i < SUPPORT_CHIP_COUNT; i++)
    {
        // for non-boot cfg
        cfg_item_t * cfg = &g_cfg[i][0];
        chip_type = (e_chip_type)i;
        cfg->boot_flag = FALSE;
        cfgmng_init_chipcfg(chip_type, cfg, FALSE);

        // for boot config
        cfg = &g_cfg[i][1];
        chip_type = (e_chip_type)i;
        cfg ->boot_flag = TRUE;

        cfgmng_init_chipcfg(chip_type, cfg, FALSE);
    }
    return;
}

cfg_item_t * cfgmng_get(e_chip_type chip_type,  bool boot)
{
    int i = boot ? 1 : 0;
    cfg_item_t * cfg = &g_cfg[(u32)chip_type][i];
    u32 * tbl = NULL;
    switch((u32)chip_type)
    {
    case CHIP_SDS0:
    case CHIP_SDS1:
    case CHIP_FUJIN2:
        tbl = &g_dmdn_divider_tbl[0][0];
        break;

    case CHIP_SEABIRD:
    case CHIP_SEAEAGLE:
        tbl = &g_dmdn_divider_tbl[1][0];
        break;
    case CHIP_SEAEAGLE2:
        tbl = &g_dmdn_divider_tbl[2][0];
        break;

    }

    if(cfg->fpga_item.fpga_ctrl.is_fpga_chip)
    {
        tbl = g_dmdn_divider_tbl_fpga;
        DbgInfo(MODULE_CFG_MNG , FEATURE_DRIVER_INIT, NOT_TO_RAM, "Use Dmdn table For FPGA\n");
    }

    if(tbl != NULL)
        os_memcpy(cfg->dmdn_tbl, tbl, sizeof(g_dmdn_divider_tbl_fpga));

    DbgInfo(MODULE_CFG_MNG , FEATURE_DRIVER_INIT, NOT_TO_RAM, "chip type =%d DMDN  basetbl = %p realtbl=%p \n", chip_type, &g_dmdn_divider_tbl[0][0], cfg->dmdn_tbl);
    cfg_print_debug(cfg);
    cfg->pcr_item.cnt = 0;

    /* get pcr cfg */
    os_memset(&cfg->pcr_item, 0, sizeof(cfg_pcr_item_t)); /*  clear pcr cfg */
    os_enum_reg_cfg(cfg, chip_type, (byte*)L"\\pcr", os_load_pcr_cb);
    os_enum_reg_cfg(cfg, chip_type, (byte*)L"\\dmdn", os_load_dmdn_cb);

    return cfg;
}


void cfg_print_debug(PVOID cfg_item)
{
#if DBG || _DEBUG
    cfg_item_t * cfg = (cfg_item_t *) cfg_item;

    cfg_card_item_t  card_item = cfg->card_item;
    cfg_host_item_t  host_item = cfg->host_item;
    cfg_issue_fix_item_t  issue_fix_item  = cfg->issue_fix_item;
    cfg_feature_item_t  feature_item = cfg->feature_item;
    cfg_timer_item_t  timer_item = cfg->timer_item;
    cfg_timeout_item_t  timeout_item = cfg->timeout_item;
    cfg_fpga_item_t  fpga_item = cfg->fpga_item;

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, " sd_card_mode_dis is 0x%08x \n", card_item.sd_card_mode_dis);

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "max_access_mode is 0x%08x \n", card_item.card_cmd6_set.max_access_mode);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "driver_strength_sel is 0x%08x \n", card_item.card_cmd6_set.driver_strength_sel);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "max_power_limit is 0x%08x \n", card_item.card_cmd6_set.max_power_limit);

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "ms_sdio_ctrl is 0x%08x \n", card_item.ms_sdio_ctrl);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "quick_init_card is 0x%08x \n", card_item.quick_init_card);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "tuning_mode is 0x%08x \n", card_item.tuning_mode);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "mmc_mode_dis is 0x%08x \n", card_item.mmc_mode_dis);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "emmc_mode is 0x%08x \n", card_item.emmc_mode);

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "uhs2_setting is 0x%08x \n", card_item.uhs2_card_item.uhs2_setting);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "uhs2_setting2 is 0x%08x \n", card_item.uhs2_card_item.uhs2_setting2);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,	0, "init delay is 0x%08x \n", card_item.init_delay);

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "dma_mode_setting is 0x%08x \n", host_item.transfer_mode_item.dma_mode_setting);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "infinite_trans_setting is 0x%08x \n", host_item.transfer_mode_item.infinite_transfer_mode);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "sdma_boun_setting is 0x%08x \n", host_item.transfer_mode_item.sdma_boundary);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "tag_queue_capability is 0x%08x \n", host_item.transfer_mode_item.tag_queue_capability);

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "freq_uhs2 is 0x%08x \n", host_item.max_freq_item.fUHS2M);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "freq_200M is 0x%08x \n", host_item.max_freq_item.f200M);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "freq_100M is 0x%08x \n", host_item.max_freq_item.f100M);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "freq_75M is 0x%08x \n", host_item.max_freq_item.f75M);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "freq_ddr50M is 0x%08x \n", host_item.max_freq_item.fddr50M);

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "freq_ddr50MInputTuning  is 0x%08x \n", host_item.max_freq_item.fddr50MInputTuning);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "freq_50M is 0x%08x \n", host_item.max_freq_item.f50M);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "freq_25M is 0x%08x \n", host_item.max_freq_item.f25M);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "freq_400K is 0x%08x \n", host_item.max_freq_item.f400K);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "freq_emmc_200M is 0x%08x \n", host_item.max_freq_item.f_emmc_200M);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "freq_emmc_ddr50M is 0x%08x \n", host_item.max_freq_item.f_emmc_ddr50M);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "freq_emmc_50M is 0x%08x \n", host_item.max_freq_item.f_emmc_50M);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "freq_emmc_25M is 0x%08x \n", host_item.max_freq_item.f_emmc_25M);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "freq_emmc_400K is 0x%08x \n", host_item.max_freq_item.f_emmc_400K);

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "ocb_ctrl is 0x%08x \n", host_item.ocb_ctrl);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "bios_l1_substate is 0x%08x \n", host_item.bios_l1_substate);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "d3_silence is 0x%08x \n", host_item.d3_silence);

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "ltr_c10_patch is 0x%08x \n", issue_fix_item.ltr_c10_patch);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "polarity_control is 0x%08x \n", issue_fix_item.polarity_ctrl);

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "sw_reset_all_cfg is 0x%08x \n", issue_fix_item.sw_reset_all_cfg);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "delay_aft_disable_failsafe_ctrl is 0x%08x \n", issue_fix_item.disable_failsafe_delay_ctrl);

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "psd_mode is 0x%08x \n", feature_item.psd_mode);

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "thermal_control_en is 0x%08x \n", feature_item.thermal_ctrl_item.thermal_control_en);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "thermal_timer_ctrl is 0x%08x \n", feature_item.thermal_ctrl_item.thermal_control_ctrl);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "thermal_control_timer is 0x%08x \n", feature_item.thermal_ctrl_item.thermal_control_timer);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "thermal_control_ctrl is 0x%08x \n", feature_item.thermal_ctrl_item.thermal_timer_ctrl);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "thermal_control_upper_temperature is 0x%08x \n", feature_item.thermal_ctrl_item.thermal_control_upper_temperature);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "thermal_control_lower_temperature is 0x%08x \n", feature_item.thermal_ctrl_item.thermal_control_lower_temperature);

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "main_ldo_idle is 0x%08x \n", feature_item.ldo_setting_item.main_ldo_idle);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "main_ldo_uhs2 is 0x%08x \n", feature_item.ldo_setting_item.main_ldo_uhs2);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "main_ldo_uhs1 is 0x%08x \n", feature_item.ldo_setting_item.main_ldo_uhs1);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "output tuning is 0x%08x \n", feature_item.output_tuning_item);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "sw_write_protect is 0x%08x \n", feature_item.sw_write_protect);

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "auto_poweroff_time is 0x%08x \n", timer_item.auto_poweroff_time);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "auto_sleep_control is 0x%08x \n", timer_item.auto_sleep_control);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "stop_inf_timer is 0x%08x \n", timer_item.auto_stopinf_timer);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "auto_dormant_timer is 0x%08x \n", timer_item.auto_dormant_timer);

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "resume_clk_delay is 0x%08x \n", timeout_item.uhs2_delay_item.resume_delay_us);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "resume_power_on_delay is 0x%08x \n", timeout_item.uhs2_delay_item.resume_power_on_delay_ms);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "dmt_delay_bef_stop_clk is 0x%08x \n", timeout_item.uhs2_delay_item.dmt_delay_bef_stop_clk_us);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "dmt_delay_aft_stop_clk is 0x%08x \n", timeout_item.uhs2_delay_item.dmt_delay_aft_stop_clk_us);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "dmt_delay_aft_pwr_off is 0x%08x \n", timeout_item.uhs2_delay_item.dmt_delay_aft_pwroff_ms);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "dmt_delay_aft_st_refclk is 0x%08x \n", timeout_item.uhs2_delay_item.dmt_delay_aft_st_refclk_us);

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "power_wait_time is 0x%08x \n", timeout_item.power_wait_time);

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "uhs2_native_data_timeout is 0x%08x \n", timeout_item.uhs2_native_data_timeout);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "tuning_timeout is 0x%08x \n", timeout_item.tuning_timeout);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "write_data_timeout is 0x%08x \n", timeout_item.write_data_timeout);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "read_data_timeout is 0x%08x \n", timeout_item.read_data_timeout);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "non_data_timeout is 0x%08x \n", timeout_item.non_data_timeout);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "r1b_data_timeout is 0x%08x \n", timeout_item.r1b_data_timeout);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "card_init_timeout is 0x%08x \n", timeout_item.cardinit_timeout);

    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE,  0, "fpga_ctrl is 0x%08x \n", fpga_item.fpga_ctrl);
    DbgInfo(MODULE_CFG_MNG, FEATURE_CFG_TRACE, 0, "driver item is 0x%08x \n", cfg->driver_item);
#endif
}

static void fill_registry_struct(PVOID cfg_item, u32 cfg_def_val, u32 data_len)
{
    u32 fill_registry_val = cfg_def_val;
    os_memcpy(cfg_item, &fill_registry_val, data_len);
    return;
}

static void cfg_set_default_val(cfg_item_t * cfg, e_chip_type type)
{
    u32 dma_mode, uhs2_setting, tag_queue_capability;
    if(type == CHIP_SEAEAGLE2)
    {
        dma_mode = 0x80000075;
        tag_queue_capability = 0x80010020;
    }
    else
    {
#if GLOBAL_ENABLE_BOOT
        tag_queue_capability = 0x80010010;
#else
        tag_queue_capability = 0x80010010;
#endif
#ifdef CFG_OS_LINUX
        dma_mode = 0x80000006;
#else
        dma_mode = 0x80000006;
#endif
    }

    if(type == CHIP_SEAEAGLE)
        uhs2_setting = 0x97080112;
    else if(type == CHIP_SEAEAGLE2)
        uhs2_setting = 0x97400012;
    else
        uhs2_setting = 0x97100112;

    fill_registry_struct(&(cfg->driver_item), 0x0, 4);

    fill_registry_struct(&(cfg->card_item.sd_card_mode_dis), 0, 4);
    fill_registry_struct(&cfg->card_item.card_cmd6_set.max_access_mode , 0x80000003, 4);
    fill_registry_struct(&cfg->card_item.card_cmd6_set.driver_strength_sel , 0, 4);
    fill_registry_struct(&cfg->card_item.card_cmd6_set.max_power_limit , 0x80000003, 4);

    fill_registry_struct(&cfg->card_item.ms_sdio_ctrl , 0, 4);
    fill_registry_struct(&cfg->card_item.quick_init_card, 0x80000000, 4);
    fill_registry_struct(&cfg->card_item.tuning_mode , 0x80000001, 4);
    fill_registry_struct(&cfg->card_item.mmc_mode_dis , 0, 4);
#if GLOBAL_ENABLE_BOOT
    fill_registry_struct(&cfg->card_item.emmc_mode, GLOBAL_EMMC_BOOT_CFG, 4);
#else
    fill_registry_struct(&cfg->card_item.emmc_mode , 0, 4);
#endif
    fill_registry_struct(&cfg->card_item.uhs2_card_item.uhs2_setting , uhs2_setting, 4);

    fill_registry_struct(&cfg->card_item.uhs2_card_item.uhs2_setting2 , 0x80000006, 4);
    fill_registry_struct(&cfg->card_item.init_delay, 0x0, 4);
    
    fill_registry_struct(&cfg->host_item.transfer_mode_item.dma_mode_setting , dma_mode, 4);

    if(type == CHIP_SDS0 || type == CHIP_SDS1)
        fill_registry_struct(&cfg->host_item.transfer_mode_item.infinite_transfer_mode , 0x00000000, 4);
    else
        fill_registry_struct(&cfg->host_item.transfer_mode_item.infinite_transfer_mode , 0x8000000F, 4);
    fill_registry_struct(&cfg->host_item.transfer_mode_item.sdma_boundary, 0x20, 4);

    fill_registry_struct(&cfg->host_item.transfer_mode_item.tag_queue_capability , tag_queue_capability, 4);

    fill_registry_struct(&cfg->host_item.max_freq_item.fUHS2M , 0x00030000 , 4);
    fill_registry_struct(&cfg->host_item.max_freq_item.f200M ,  0x00070004, 4);
    fill_registry_struct(&cfg->host_item.max_freq_item.f100M ,  0x000B0008, 4);
    fill_registry_struct(&cfg->host_item.max_freq_item.f75M, 0x000C000C, 4);
    fill_registry_struct(&cfg->host_item.max_freq_item.fddr50M , 0x000D000D, 4);
    fill_registry_struct(&cfg->host_item.max_freq_item.fddr50MInputTuning, 0x00110011, 4);
    fill_registry_struct(&cfg->host_item.max_freq_item.f50M ,   0x000E000E, 4);
    fill_registry_struct(&cfg->host_item.max_freq_item.f25M ,   0x000F000F, 4);
    fill_registry_struct(&cfg->host_item.max_freq_item.f400K ,  0x00100010, 4);
    fill_registry_struct(&cfg->host_item.max_freq_item.f_emmc_200M, 0x00150012, 4);
    fill_registry_struct(&cfg->host_item.max_freq_item.f_emmc_ddr50M, 0x00160016, 4);
    fill_registry_struct(&cfg->host_item.max_freq_item.f_emmc_50M, 0x00170017, 4);
    fill_registry_struct(&cfg->host_item.max_freq_item.f_emmc_25M, 0x00180018, 4);
    fill_registry_struct(&cfg->host_item.max_freq_item.f_emmc_400K, 0x00190019, 4);

    fill_registry_struct(&cfg->host_item.ocb_ctrl , 0, 4);
    fill_registry_struct(&cfg->host_item.bios_l1_substate, 0x8000000f, 4);
#ifdef CFG_OS_LINUX
    fill_registry_struct(&cfg->host_item.d3_silence, 0x80000000, 4);
#else
    fill_registry_struct(&cfg->host_item.d3_silence, 0x0, 4);
#endif
    
    fill_registry_struct(&cfg->issue_fix_item.ltr_c10_patch , 0, 4);
    fill_registry_struct(&cfg->issue_fix_item.polarity_ctrl, 0, 4);
    fill_registry_struct(&cfg->issue_fix_item.sw_reset_all_cfg , 0x80000000, 4);
    fill_registry_struct(&cfg->issue_fix_item.disable_failsafe_delay_ctrl , 0x8000000a, 4);
    
#ifdef CFG_OS_LINUX
    fill_registry_struct(&cfg->feature_item.psd_mode, 0x80000000, 4);
#else
    fill_registry_struct(&cfg->feature_item.psd_mode, 0x0a0a, 4);
#endif
    fill_registry_struct(&cfg->feature_item.thermal_ctrl_item.thermal_control_en , 0, 4);
    fill_registry_struct(&cfg->feature_item.thermal_ctrl_item.thermal_timer_ctrl , 0, 4);
    fill_registry_struct(&cfg->feature_item.thermal_ctrl_item.thermal_control_timer , 0x1000, 4);
    fill_registry_struct(&cfg->feature_item.thermal_ctrl_item.thermal_control_ctrl , 0, 4);
    fill_registry_struct(&cfg->feature_item.thermal_ctrl_item.thermal_control_upper_temperature , 0, 4);
    fill_registry_struct(&cfg->feature_item.thermal_ctrl_item.thermal_control_lower_temperature , 0, 4);

    fill_registry_struct(&cfg->feature_item.ldo_setting_item.main_ldo_idle, 0x3, 4);
    fill_registry_struct(&cfg->feature_item.ldo_setting_item.main_ldo_uhs2, 0x3, 4);
    fill_registry_struct(&cfg->feature_item.ldo_setting_item.main_ldo_uhs1, 0, 4);
    fill_registry_struct(&cfg->feature_item.output_tuning_item, 0x80110000, 4);
    fill_registry_struct(&cfg->feature_item.sw_write_protect, 0x0, 4);
  
    fill_registry_struct(&cfg->timer_item.auto_poweroff_time , 0x0, 4);
    fill_registry_struct(&cfg->timer_item.auto_sleep_control , 0, 4);
    fill_registry_struct(&cfg->timer_item.auto_stopinf_timer , 0x800001f4, 4);
    fill_registry_struct(&cfg->timer_item.auto_dormant_timer , 0x80000025, 4);
    
    fill_registry_struct(&cfg->timeout_item.uhs2_delay_item.resume_delay_us, 0x0, 4);
    fill_registry_struct(&cfg->timeout_item.uhs2_delay_item.resume_power_on_delay_ms, 0x24, 4);
    fill_registry_struct(&cfg->timeout_item.uhs2_delay_item.dmt_delay_bef_stop_clk_us, 0x0, 4);
    fill_registry_struct(&cfg->timeout_item.uhs2_delay_item.dmt_delay_aft_stop_clk_us , 0x14, 4);
    fill_registry_struct(&cfg->timeout_item.uhs2_delay_item.dmt_delay_aft_pwroff_ms, 0x5, 4);
    fill_registry_struct(&cfg->timeout_item.uhs2_delay_item.dmt_delay_aft_st_refclk_us, 0x0, 4);

    fill_registry_struct(&cfg->timeout_item.power_wait_time , 0x0024000a, 4);

    fill_registry_struct(&cfg->timeout_item.uhs2_native_data_timeout , 0x800007d0, 4);
    fill_registry_struct(&cfg->timeout_item.tuning_timeout , 0x80000096, 4);
    fill_registry_struct(&cfg->timeout_item.write_data_timeout , 0x800001f4, 4);
    fill_registry_struct(&cfg->timeout_item.read_data_timeout , 0x800001f4, 4);
    fill_registry_struct(&cfg->timeout_item.non_data_timeout , 0x800003e8, 4);
    fill_registry_struct(&cfg->timeout_item.r1b_data_timeout , 0x80001194, 4);
    fill_registry_struct(&cfg->timeout_item.cardinit_timeout, 0x800005dc, 4);
    
    fill_registry_struct(&cfg->fpga_item.fpga_ctrl, 0, 4);
    
    fill_registry_struct(&(cfg->driver_item), 0, 4);

    os_memset(&cfg->test_item, 0, sizeof(cfg->test_item));
    return ;
}


static void cfg_parse_card_item(cfg_item_t * cfg , e_chip_type chip_type)
{
    cfg_card_item_t  * card_item = &cfg->card_item;

    if(card_item->sd_card_mode_dis.reserve == 0)
    {
        card_item->sd_card_mode_dis.dis_lighting_mode = 0;
        card_item->sd_card_mode_dis.dis_sd30_card = 0;
        card_item->sd_card_mode_dis.dis_sd40_card = 0;
    }

    if(card_item->card_cmd6_set.max_access_mode.reserve == 0)
    {
        card_item->card_cmd6_set.max_access_mode.value = 3;
    }

    if(card_item->card_cmd6_set.max_power_limit.reserve == 0)
    {
        card_item->card_cmd6_set.max_power_limit.value = 3;
    }

    if(card_item->tuning_mode.reserve == 0)
    {
        card_item->tuning_mode.value = 1;    /* default:hardware tuning */
    }

    if(card_item->emmc_mode.emmc_enable)
    {
        if(chip_type != CHIP_SEAEAGLE2)
        {
            card_item->emmc_mode.enable_12_vccq = 0;
            card_item->emmc_mode.enable_18_vcc = 0;
            card_item->emmc_mode.enable_force_hs400 = 0;
        }

        if(
            (card_item->emmc_mode.dis_4bit_bus_width == 1) &&
            (card_item->emmc_mode.dis_8bit_bus_width == 1)
        )
        {
            card_item->emmc_mode.enable_ddr_mode = 0;
        }
    }
    else
    {
        card_item->emmc_mode.dis_hs = 0;
        card_item->emmc_mode.dis_4bit_bus_width = 0;
        card_item->emmc_mode.dis_8bit_bus_width = 0;
        card_item->emmc_mode.enable_ddr_mode = 0;
        card_item->emmc_mode.enable_18_vccq = 0;
        card_item->emmc_mode.enable_force_hs200 = 0;
        card_item->emmc_mode.enable_12_vccq = 0;
        card_item->emmc_mode.enable_18_vcc = 0;
        card_item->emmc_mode.enable_force_hs400 = 0;
    }

    if(card_item->uhs2_card_item.uhs2_setting.reserve == 0)
    {
        if(card_item->uhs2_card_item.uhs2_setting.reserve_syn_dir_gap == 0)
        {
            card_item->uhs2_card_item.uhs2_setting.min_lss_syn = 2;
            card_item->uhs2_card_item.uhs2_setting.min_lss_dir = 1;
            if(chip_type == CHIP_SEAEAGLE2)
                card_item->uhs2_card_item.uhs2_setting.min_data_gap_sel = 0;
            else
                card_item->uhs2_card_item.uhs2_setting.min_data_gap_sel = 1;
        }

        if(card_item->uhs2_card_item.uhs2_setting.reserve_nfcu == 0)
        {
            if(chip_type == CHIP_SEAEAGLE)
                card_item->uhs2_card_item.uhs2_setting.max_nfcn_sel = 0x8;
            else  if(chip_type == CHIP_SEAEAGLE2)
                card_item->uhs2_card_item.uhs2_setting.max_nfcn_sel = 0x40;
            else
                card_item->uhs2_card_item.uhs2_setting.max_nfcn_sel = 0x10;
        }

        card_item->uhs2_card_item.uhs2_setting.half_full_sel = 1;   /* half */
        card_item->uhs2_card_item.uhs2_setting.fast_low_pwr_sel = 0;   /* fast mode */
        card_item->uhs2_card_item.uhs2_setting.max_speed_range_sel = 1;    /* range-B */
    }
	
    if(card_item->uhs2_card_item.uhs2_setting2.reserve == 0)
    {
        card_item->uhs2_card_item.uhs2_setting2.enable_power_off_vdd1 = 0;
        card_item->uhs2_card_item.uhs2_setting2.enable_full_reset_reinit = 1;
        card_item->uhs2_card_item.uhs2_setting2.enable_internal_clk_dormant = 1;
        card_item->uhs2_card_item.uhs2_setting2.disable_scramb_mode = 0;
    }
    return;
}


static void cfg_parse_host_item(cfg_item_t * cfg , e_chip_type chip_type)
{
    cfg_host_item_t * host_item = &cfg->host_item;

    if(host_item->transfer_mode_item.dma_mode_setting.reserve == 0)
    {
        host_item->transfer_mode_item.dma_mode_setting.dma_mode = 1;  //adma2
        host_item->transfer_mode_item.dma_mode_setting.enable_dma_26bit_len = 0;
        host_item->transfer_mode_item.dma_mode_setting.enable_dma_64bit_address = 0;
        host_item->transfer_mode_item.dma_mode_setting.enable_dma_32bit_blkcount = 0;
    }
    //
    if(CHIP_SEAEAGLE2 != chip_type)
    {
        host_item->transfer_mode_item.tag_queue_capability.enable_srb_merge = 0;//only SE2 support merge
    }

    if(host_item->transfer_mode_item.infinite_transfer_mode.enable_inf == 0)
    {
        host_item->transfer_mode_item.infinite_transfer_mode.enable_legacy_inf = 0;
        host_item->transfer_mode_item.infinite_transfer_mode.enable_sd40_inf = 0;
        host_item->transfer_mode_item.infinite_transfer_mode.enable_mmc_inf = 0;
        host_item->transfer_mode_item.infinite_transfer_mode.enable_emmc_inf = 0;
    }

    if(host_item->transfer_mode_item.sdma_boundary.reserve)
    {
        if(host_item->transfer_mode_item.dma_mode_setting.dma_mode == 0)   //SDMA
        {
            if(host_item->transfer_mode_item.sdma_boundary.value < 4)
            {
                host_item->transfer_mode_item.sdma_boundary.value = 4;
            }
        }
    }
    else
    {
        host_item->transfer_mode_item.sdma_boundary.value = 32;
    }

    if(host_item->transfer_mode_item.tag_queue_capability.reserve == 0)
    {
        host_item->transfer_mode_item.tag_queue_capability.max_srb = 0x10;   // 16 SRBs
        host_item->transfer_mode_item.tag_queue_capability.enable_srb_merge = 0;
    }
    else
    {
        if(host_item->transfer_mode_item.tag_queue_capability.max_srb == 0)
        {
            host_item->transfer_mode_item.tag_queue_capability.max_srb = 0x10;
        }
    }

    if(host_item->ocb_ctrl.sw_pwroff_en)
        host_item->ocb_ctrl.int_check_en = 1;

    return;
}


static void cfg_parse_issue_fix_item(cfg_item_t * cfg)
{
    
    return;
}

static void cfg_parse_feature_item(cfg_item_t * cfg, e_chip_type chip_type)
{
    cfg_feature_item_t * feature_item = &cfg->feature_item;

    if(feature_item->thermal_ctrl_item.thermal_control_en.enable_thermal_func == 1)
    {
        if(feature_item->thermal_ctrl_item.thermal_control_upper_temperature.reserve == 0)
            feature_item->thermal_ctrl_item.thermal_control_upper_temperature.value = 0;

        if(feature_item->thermal_ctrl_item.thermal_control_lower_temperature.reserve == 0)
            feature_item->thermal_ctrl_item.thermal_control_lower_temperature.value = 0;
    }

    if(chip_type != CHIP_SEAEAGLE && chip_type != CHIP_SEAEAGLE2)
    {
        cfg->feature_item.output_tuning_item.enable_dll_divider = 0;
    }

    return;
}

static void cfg_parse_timeout_item(cfg_item_t * cfg)
{
    cfg_timeout_item_t * timeout_item = &cfg->timeout_item;

    //timeout setting
    if(timeout_item->uhs2_native_data_timeout.reserve == 0)
        timeout_item->uhs2_native_data_timeout.value = 2000;     /* 2000ms */

    if(timeout_item->tuning_timeout.reserve == 0)
        timeout_item->tuning_timeout.value = 150;     /* 150ms */

    if(timeout_item->write_data_timeout.reserve == 0)
        timeout_item->write_data_timeout.value = 6000;     /* default:6s */

    if(timeout_item->read_data_timeout.reserve == 0)
        timeout_item->read_data_timeout.value = 6000;    /* default:6s */

    if(timeout_item->non_data_timeout.reserve == 0)
        timeout_item->non_data_timeout.value = 1000;

    if(timeout_item->r1b_data_timeout.reserve == 0)
        timeout_item->r1b_data_timeout.value = 4500;

    if(timeout_item->cardinit_timeout.reserve == 0)
        timeout_item->cardinit_timeout.value = 1500;     /* delay ACMD41/CMD1 return ready 1.5s (max) */

    return;
}

static void cfg_parse_fpga_item(cfg_item_t * cfg)
{

    return;
}


static void cfg_parse_driver_item(cfg_item_t * cfg, e_chip_type chip_type)
{
    cfg_driver_item_t * driver_item = &cfg->driver_item;

    //driver item
    if(driver_item->reserve == 0)
    {
        driver_item->removable = TRUE;
        driver_item->card_reader = FALSE;    //default: non-cardReader mode
        driver_item->hw_timer = FALSE;
        driver_item->removable_pnp = TRUE;
        driver_item->backup_part_a = FALSE;
        driver_item->backup_part_b = FALSE;
        driver_item->dis_patch_ntfs_verify_rtd3 = FALSE;
        driver_item->dis_patch_rtd3_idle_ref_cnt = FALSE;
        driver_item->delay_for_failsafe_s3resume = 3;
        driver_item->failsafe_en = 0;
    }

    if(chip_type != CHIP_SEAEAGLE2)
        driver_item->hw_timer = FALSE;

#if GLOBAL_ENABLE_BOOT
    driver_item->removable = FALSE;
    driver_item->removable_pnp = FALSE;
#endif
    return;
}

static void cfg_parse(cfg_item_t * cfg, e_chip_type chip_type)
{
    cfg_parse_card_item(cfg, chip_type);
    cfg_parse_host_item(cfg, chip_type);
    cfg_parse_issue_fix_item(cfg);
    cfg_parse_feature_item(cfg, chip_type);
    cfg_parse_timeout_item(cfg);
    cfg_parse_fpga_item(cfg);
    cfg_parse_driver_item(cfg, chip_type);
    return;
}

void cfg_dma_mode_dec(cfg_item_t * cfg, u32 dec_dma_mode)
{
    cfg->host_item.transfer_mode_item.dma_mode_setting.dma_mode = dec_dma_mode;
    DbgInfo(MODULE_CFG_MNG , FEATURE_DRIVER_INIT , NOT_TO_RAM, "Change DMA mode to 0x%08x\n", dec_dma_mode);
}

void cfg_dma_addr_range_dec(cfg_item_t * cfg, u32 dma_range)
{
    cfg->host_item.transfer_mode_item.dma_mode_setting.enable_dma_64bit_address = dma_range;
    DbgInfo(MODULE_CFG_MNG , FEATURE_DRIVER_INIT , NOT_TO_RAM, "Change DMA addr(64bit Address) to %d\n", dma_range);
}

void cfgmng_update_dumpmode(cfg_item_t * cfg, e_chip_type chip_type)
{

    cfg->host_item.transfer_mode_item.dma_mode_setting.dma_mode = CFG_TRANS_MODE_ADMA2;
    
    cfg->feature_item.thermal_ctrl_item.thermal_control_en.enable_thermal_func = 0;
    cfg->timer_item.auto_poweroff_time.enable = 0;
    cfg->timer_item.auto_stopinf_timer.enable = 0;
    cfg->timer_item.auto_dormant_timer.enable_dmt_func = 0;

    cfg->feature_item.psd_mode.enable_rtd3 = FALSE;
    cfg->feature_item.psd_mode.enable_d3silence = FALSE;

    cfg->feature_item.output_tuning_item.enable = 0;
    cfg->host_item.transfer_mode_item.tag_queue_capability.max_srb = 1;

    cfg->driver_item.removable = FALSE;
    cfg->driver_item.removable_pnp = FALSE;
    cfg->driver_item.hw_timer = FALSE;
    cfg->boot_flag = TRUE;
    cfg->card_item.ms_sdio_ctrl.enable_ms_driver_sdio = 0;
    DbgInfo(MODULE_CFG_MNG , FEATURE_DRIVER_INIT , NOT_TO_RAM, "update cfg for dump_mode setting\n");
}

void cfg_emmc_busw_supp(cfg_emmc_mode_t * emmc_mode, u8 bus_width)    /* 0: 1bit   1: 4bit     2: 8bit */
{
    emmc_mode->dis_8bit_bus_width = 1;
    emmc_mode->dis_4bit_bus_width = 1;

    if(bus_width == 1)
    {
        emmc_mode->dis_8bit_bus_width = 1;
        emmc_mode->dis_4bit_bus_width = 0;
    }
    else if(bus_width == 2)
    {
        emmc_mode->dis_8bit_bus_width = 0;
        emmc_mode->dis_4bit_bus_width = 0;
    }

    DbgInfo(MODULE_CFG_MNG , FEATURE_CARD_INIT , NOT_TO_RAM, "Change MMC bus width to %d\n", bus_width);
}

void os_load_pcr_cb(void * cfgp, u32 type, u32 idx, u32 addr, u32 value)
{
    cfg_item_t * cfg = cfgp;
    if(idx >= MAX_PCR_SETTING_SIZE)
    {
        DbgErr("%s idx(%d) ovf(%d)\n", __FUNCTION__, idx, MAX_PCR_SETTING_SIZE);
        goto exit;
    }
    if(cfg->pcr_item.cnt < MAX_PCR_SETTING_SIZE)
    {
        cfg_pcr_t * pcr = &cfg->pcr_item.pcr_tb[idx];
        pcr->valid_flg = 1;
        pcr->type = type;
        pcr->addr = (u16)addr;
        pcr->mask = (u16)(value >> 16);
        pcr->val = (u16)(value & 0xffff);
        cfg->pcr_item.cnt++;
        DbgInfo(MODULE_CFG_MNG , FEATURE_CFG_TRACE , NOT_TO_RAM, "[%d] PCR Addr: 0x%04X vlaue=0x%8X\n", idx, addr, value);
    }
    else
    {
        DbgErr("%s cnt(%d) ovf(%d)\n", __FUNCTION__, cfg->pcr_item.cnt, MAX_PCR_SETTING_SIZE);
        goto exit;
    }
exit:
    ;
}

void os_load_dmdn_cb(void * cfgp, u32 type, u32 idx, u32 addr, u32 value)
{
    cfg_item_t * cfg = cfgp;
    if(addr < MAX_FREQ_SUPP)
    {
        cfg->dmdn_tbl[addr] = value;
        DbgInfo(MODULE_CFG_MNG , FEATURE_CFG_TRACE , NOT_TO_RAM, "DMDN Table idx: 0x%x, Value: 0x%08x\n", addr, value);
    }
}

bool cfg_dma_need_sdma_like_buffer(u32 dma_mode)
{
    if((CFG_TRANS_MODE_ADMA2_SDMA_LIKE == dma_mode)	||
            (CFG_TRANS_MODE_ADMA3_SDMA_LIKE == dma_mode)	||
            (CFG_TRANS_MODE_SDMA == dma_mode)				||
            (CFG_TRANS_MODE_ADMA_MIX_SDMA_LIKE == dma_mode))
        return TRUE;
    else
        return FALSE;

}


