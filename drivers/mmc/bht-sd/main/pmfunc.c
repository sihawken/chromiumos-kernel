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
* 	File Name: PmFunc.c
* 
* 	Abstract: This Source file used to Implement power management functions
* 
*/

#include "../include/basic.h"
#include "../include/debug.h"
#include "../include/reqapi.h"
#include "../include/funcapi.h"
#include "../include/hostapi.h"
#include "../include/hostvenapi.h"
#include "../include/cardapi.h"

void pm_init(bht_dev_ext_t * pdx)
{

    DbgInfo(MODULE_MAIN_PM, FEATURE_DRIVER_INIT, 0, "Enter %s chip:%xh\n", __FUNCTION__, pdx->host.chip_type);

    pdx->pm_state.s3s4_entered = FALSE;
    pdx->pm_state.rtd3_en = hostven_rtd3_check(&pdx->host);
    pdx->pm_state.rtd3_entered = FALSE;
    hostven_pm_mode_cfg(&pdx->host, &(pdx->pm_state));
    os_pm_init(pdx);

    DbgInfo(MODULE_MAIN_PM, FEATURE_PM_TRACE, 0, "Exit %s\n", __FUNCTION__);
}

void SetSlowLTRNoRequire(sd_host_t * host)
{
    if(host->cfg->issue_fix_item.ltr_c10_patch.enable_ltr_patch)
    {

        if(host->chip_type == CHIP_FUJIN2 || host->chip_type == CHIP_SEABIRD)
        {
            sdhci_and32(host, 0x3e8, 0x7fff7fff);

            sdhci_and32(host, 0x3e8, 0x20000000);
            DbgErr("SetSlowLTRNoRequire\n");
        }
    }

}

static void req_enter_d0_internal(bht_dev_ext_t * pdx, bool reinit_async)
{
    DbgInfo(MODULE_MAIN_PM, FEATURE_PM_TRACE, 0, "Enter %s rtd3=%d\n", __FUNCTION__, pdx->pm_state.rtd3_en);

    host_vendor_feature_init(&(pdx->host));
    host_init(&(pdx->host));
    if(hostven_chk_card_present(&pdx->host))
    {
        pdx->card.card_present = TRUE;
        if(pdx->pm_state.s3s4_entered)
            pdx->scsi.last_present = 0;
    }
    else
    {
        SetSlowLTRNoRequire(&pdx->host);
        pdx->card.card_present = FALSE;
        card_stuct_uinit(&pdx->card);
        if(pdx->pm_state.s3s4_entered)
            pdx->scsi.last_present = 1;
    }
    thermal_uninit(pdx);
    if(reinit_async)
    {
        os_set_event(&pdx->os, EVENT_CARD_CHG);
    }
    else
    {
        thread_handle_card_event(pdx);
    }

    pdx->pm_state.s3s4_entered = FALSE;
    if(pdx->pm_state.rtd3_en)
    {
        pdx->pm_state.rtd3_entered = FALSE;
    }

    DbgInfo(MODULE_MAIN_PM, FEATURE_PM_TRACE, 0, "Exit %s\n", __FUNCTION__);
}


void req_enter_d0(bht_dev_ext_t * pdx)
{
    req_enter_d0_internal(pdx, TRUE);
}

void req_enter_d0_sync(bht_dev_ext_t * pdx)
{
    req_enter_d0_internal(pdx, FALSE);
}


void req_pre_enter_d3(bht_dev_ext_t * pdx)
{
    DbgInfo(MODULE_MAIN_PM, FEATURE_PM_TRACE, 0, "Enter %s\n", __FUNCTION__);

    if(FALSE == os_pending_thread(pdx, TRUE))  
        DbgErr("%s pending thread failed\n", __FUNCTION__);

    if(card_stop_infinite(&pdx->card, FALSE, NULL) == FALSE)
        card_power_off(&(pdx->card), TRUE);

    os_pending_thread(pdx, FALSE);

    DbgInfo(MODULE_MAIN_PM, FEATURE_PM_TRACE, 0, "Exit %s\n", __FUNCTION__);
}

void pcr_part_a_backup(bht_dev_ext_t * pdx)
{
    if(pdx->cfg->driver_item.backup_part_a)
    {
    
        pdx->pm_state.reg_0xdc = pci_readl(&pdx->host, 0xdc);

        pdx->pm_state.reg_0x3e0	= pci_readl(&pdx->host, 0x3e0);

        pdx->pm_state.reg_0x3e8 = pci_readl(&pdx->host, 0x3e8);

        pdx->pm_state.reg_0x3ec = pci_readl(&pdx->host, 0x3ec);

        pdx->pm_state.reg_0xf4 = pci_readl(&pdx->host, 0xf4);

        pdx->pm_state.reg_0x74  = pci_readl(&pdx->host, 0x74);

        pdx->pm_state.reg_0xf0 = pci_readl(&pdx->host, 0xf0);

        pdx->pm_state.reg_0x90  =  pci_readl(&pdx->host, 0x90);
    }
}

void pcr_part_b_backup(bht_dev_ext_t * pdx)
{
    if(pdx->cfg->driver_item.backup_part_b)
    {
        pdx->pm_state.reg_0x64 = pci_readl(&pdx->host, 0x64);
        pdx->pm_state.reg_0xec = pci_readl(&pdx->host, 0xec);
        pdx->pm_state.reg_0xd4 = pci_readl(&pdx->host, 0xd4);
        pdx->pm_state.reg_0x3e4 = pci_readl(&pdx->host, 0x3e4);

        pdx->pm_state.reg_0x304 = pci_readl(&pdx->host, 0x304);

        pdx->pm_state.reg_0x328 = pci_readl(&pdx->host, 0x328);

        pdx->pm_state.reg_0x300 = pci_readl(&pdx->host, 0x300);

        pdx->pm_state.reg_0x68 = pci_readl(&pdx->host, 0x68);

        pdx->pm_state.reg_0x350 = pci_readl(&pdx->host, 0x350);

        pdx->pm_state.reg_0x35c = pci_readl(&pdx->host, 0x35c);
        pdx->pm_state.reg_0x3e0 = pci_readl(&pdx->host, 0x3e0);
        pdx->pm_state.reg_0x334	= pci_readl(&pdx->host, 0x334);
        pdx->pm_state.reg_0xd8 = pci_readl(&pdx->host, 0xd8);
        pdx->pm_state.reg_0x3f0 = pci_readl(&pdx->host, 0x3f0);

        pdx->pm_state.reg_0x88 =  pci_readl(&pdx->host, 0x88);

        pdx->pm_state.reg_0x33c = pci_readl(&pdx->host, 0x33c);

        pdx->pm_state.reg_0xe0 = pci_readl(&pdx->host, 0xe0);

        pdx->pm_state.reg_0xfc = pci_readl(&pdx->host, 0xfc);
    }
}

void pcr_part_a_restore(bht_dev_ext_t * pdx)
{
    if(pdx->cfg->driver_item.backup_part_a)
    {
        pci_writel(&pdx->host, 0xdc, pdx->pm_state.reg_0xdc);
        pci_writel(&pdx->host, 0x3e0, pdx->pm_state.reg_0x3e0);
        pci_writel(&pdx->host, 0x3e8, pdx->pm_state.reg_0x3e8);
        pci_writel(&pdx->host, 0x3ec, pdx->pm_state.reg_0x3ec);
        pci_writel(&pdx->host, 0xf4, pdx->pm_state.reg_0xf4);
        pci_writel(&pdx->host, 0x74, pdx->pm_state.reg_0x74);
        pci_writel(&pdx->host, 0xf0, pdx->pm_state.reg_0xf0);
        pci_cfgio_writel(&pdx->host, 0x90, pdx->pm_state.reg_0x90);
    }
}


void pcr_part_b_restore(bht_dev_ext_t * pdx)
{
    if(pdx->cfg->driver_item.backup_part_b)
    {
        pci_writel(&pdx->host, 0x64, pdx->pm_state.reg_0x64);
        pci_writel(&pdx->host, 0xec, pdx->pm_state.reg_0xec);
        pci_writel(&pdx->host, 0xd4, pdx->pm_state.reg_0xd4);
        pci_writel(&pdx->host, 0x304, pdx->pm_state.reg_0x304);
        pci_writel(&pdx->host, 0x328, pdx->pm_state.reg_0x328);
        pci_writel(&pdx->host, 0x300, pdx->pm_state.reg_0x300);
        pci_writel(&pdx->host, 0x3e4, pdx->pm_state.reg_0x3e4);
        pci_writel(&pdx->host, 0x68, pdx->pm_state.reg_0x68);

        pci_writel(&pdx->host, 0x350, pdx->pm_state.reg_0x350);
        pci_writel(&pdx->host, 0x35c, pdx->pm_state.reg_0x35c);
        pci_writel(&pdx->host, 0x3e0, pdx->pm_state.reg_0x3e0);
        pci_writel(&pdx->host, 0x334, pdx->pm_state.reg_0x334);
        pci_writel(&pdx->host, 0xd8, pdx->pm_state.reg_0xd8);
        pci_writel(&pdx->host, 0x3f0, pdx->pm_state.reg_0x3f0);
        pci_cfgio_writel(&pdx->host, 0x88, pdx->pm_state.reg_0x88);
        pci_writel(&pdx->host, 0x33c, pdx->pm_state.reg_0x33c);
        pci_writel(&pdx->host, 0xe0, pdx->pm_state.reg_0xe0);
        pci_writel(&pdx->host, 0xfc, pdx->pm_state.reg_0xfc);
    }
}

void failsafe_fct(bht_dev_ext_t * pdx)
{
    if(pdx->pm_state.s3s4_entered)
    {
        if(1 == pdx->cfg->driver_item.failsafe_en)
            pci_orl(&(pdx->host), 0x3E0, BIT6);
    }
}

void req_enter_d3(bht_dev_ext_t * pdx)
{
    DbgInfo(MODULE_MAIN_PM, FEATURE_PM_TRACE, 0, "Enter %s\n", __FUNCTION__);

    func_autotimer_stop(pdx);
    card_power_off(&(pdx->card), FALSE);
    thermal_uninit(pdx);
    host_int_sig_dis(&(pdx->host), 0xffffffff);

    if(pdx->pm_state.s3s4_entered && pdx->cfg->driver_item.removable == TRUE)
    {
        pdx->card.initialized_once = FALSE;
        card_stuct_init(pdx);
    }
    
    failsafe_fct(pdx);
    pcr_part_a_backup(pdx);
    pcr_part_b_backup(pdx);
    DbgInfo(MODULE_MAIN_PM, FEATURE_PM_TRACE, 0, "Exit %s\n", __FUNCTION__);

}








