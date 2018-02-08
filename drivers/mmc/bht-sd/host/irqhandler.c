/*
* Copyright (C) 2018 Bayhub Tech Inc.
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
*
*	File Name: irqhandler.c
*
*	Abstract:
*
*		handle IRQ.
*
*/

#include "../include/basic.h"
#include "../include/hostapi.h"
#include "../include/funcapi.h"
#include "../include/cardapi.h"
#include "hostreg.h"
#include "../include/debug.h"
#include "../include/hostvenapi.h"

void host_error_int_recovery_stage1(sd_host_t * host, u16 error_int_state, bool check);

#define SDHCI_MAX_INT_RETRY 16

bool thread_exec_high_prio_job(bht_dev_ext_t * pdx, cb_soft_intr_t func, void * data)
{
    bool result = TRUE;
#ifndef CFG_SCSIPORT_DRIVER
    if(func) func(data);
    return result;
#else
    os_init_completion(pdx, &pdx->soft_irq.completion);
    pdx->soft_irq.data = data;
    pdx->soft_irq.cb_func = func;
    pdx->soft_irq.enable = 1;
    sw_int_issue(&pdx->host);
    result = os_wait_for_completion(pdx, &pdx->soft_irq.completion, SOFT_INTR_TIMEOUT);
    pdx->soft_irq.cb_func = NULL;
    pdx->soft_irq.data = NULL;
    pdx->soft_irq.enable = 0;
    if(result == FALSE)
    {
        DbgErr("Software Intr is not ocurr\n");
    }
    return result;
#endif
}

void irq_disable_sdcmd_int(sd_host_t * host)
{
    host_int_sig_update(host, SDHCI_INT_INSERT_REMOVE_CARD_BITS);
    if(host->uhs2_flag)
        host_uhs2_err_sig_update(host, 0);
}

void send_req_complete_evt(sd_host_t * host, void * pdx)
{
    host_cmd_req_t * req = host->cmd_req;
    sd_command_t * sd_cmd = req->private;
    DbgInfo(MODULE_SD_HOST, FEATURE_INTR_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    if(0 == sd_cmd->err.error_code)
    {
        if(req->cb_req_complete)
            req->cb_req_complete(pdx, &sd_cmd->err);
    }
    irq_disable_sdcmd_int(host);
    os_finish_completion(pdx, &req->done);
    DbgInfo(MODULE_SD_HOST, FEATURE_INTR_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}

void insert_card_handle(bht_dev_ext_t * pdx)
{
    pdx->card.card_present = TRUE;
    pdx->card.card_chg = TRUE;
    pdx->scsi.scsi_eject = FALSE;

    /* Keep chip power on. */

    hostven_main_power_ctrl(&pdx->host, TRUE);

    DbgInfo(MODULE_SD_HOST, FEATURE_CARD_INIT | FEATURE_INTR_TRACE, TO_RAM, "insert_card_handle\n");
    os_set_event(&pdx->os, EVENT_CARD_CHG);
}

void remove_card_handle(bht_dev_ext_t * pdx)
{
    DbgInfo(MODULE_SD_HOST, FEATURE_CARD_INIT | FEATURE_INTR_TRACE, TO_RAM, "remove_card_handle\n");
    pdx->card.card_present = FALSE;

    card_stuct_uinit(&pdx->card);
    os_set_event(&pdx->os, EVENT_CARD_CHG);
}

void sw_int_clear(sd_host_t * host)
{
    u32 reg = sdhci_readl(host, SDHCI_DRIVER_CTRL_REG);
    reg  = reg & (~SDHCI_VENDOR_SW_INT_BIT);
    sdhci_writel(host, SDHCI_DRIVER_CTRL_REG, reg);
}

bool sw_int_occur(sd_host_t * host)
{
    u32 reg = sdhci_readl(host, SDHCI_DRIVER_CTRL_REG);
    if(reg & SDHCI_VENDOR_SW_INT_BIT)
        return TRUE;
    else
        return FALSE;
}

void host_chk_ocb_occur(sd_host_t * host)
{
    u32 ocb_status = 0;
    bht_dev_ext_t * pdx = (bht_dev_ext_t *)(host->pdx);

    ocb_status = sdhci_readl(host, SDHCI_DRIVER_CTRL_REG);
    DbgInfo(MODULE_SD_HOST, FEATURE_FUNC_TRACE, NOT_TO_RAM, "Enter %s, ocb status =0x%08x\n", __FUNCTION__, ocb_status);
    if(ocb_status & SDHCI_OCB_FET_INT_ACTIVE)
    {
        DbgErr("OCB FET is active!\n");

        host_cmddat_line_reset(host);
        host_int_dis_sig_all(host, FALSE);
        host_poweroff(host, CARD_ERROR);

        pdx->card.card_present = FALSE;
        card_stuct_uinit(&pdx->card);

        /* host 0x1c0 [22] */
        if((ocb_status & SDHCI_OCB_FET_INT_DENOUNCE) != SDHCI_OCB_FET_INT_DENOUNCE)
        {
            ocb_status &= ~SDHCI_OCB_FET_INT_ACTIVE;
            ocb_status |= SDHCI_OCB_FET_INT_DENOUNCE;
            sdhci_writel(host, SDHCI_DRIVER_CTRL_REG, ocb_status);
        }

        if(host->cfg->host_item.ocb_ctrl.int_check_en == 0)    /* clear 0x1c0 [5] */
        {
            ocb_status &= ~SDHCI_OCB_FET_INT_ACTIVE;
            ocb_status &= ~SDHCI_OCB_INT_MASK;
            sdhci_writel(host, SDHCI_DRIVER_CTRL_REG, ocb_status);
        }
        else
        {
            ocb_status &= ~SDHCI_OCB_FET_INT_ACTIVE;
            ocb_status |= SDHCI_OCB_INT_MASK;
            sdhci_writel(host, SDHCI_DRIVER_CTRL_REG, ocb_status);
        }
    }

    DbgInfo(MODULE_SD_HOST, FEATURE_FUNC_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return;
}

void sw_int_handle(bht_dev_ext_t * pdx)
{
    cb_soft_intr_t func = pdx->soft_irq.cb_func;
    void * data = pdx->soft_irq.data;

    if(pdx->soft_irq.enable)
    {
        if(func) func(data);
    }
}

void cb_handle(u16 * wait_flag, u16 clr_bit, s32 cb_ret, bool * hascmd, bht_dev_ext_t * pdx)
{
    sd_host_t * host = &pdx->host;
    DbgInfo(MODULE_SD_HOST, FEATURE_INTR_TRACE, NOT_TO_RAM, "Enter %s wait_flag=%xh,clr_bit=%xh,cb_ret=%xh,hascmd=%x\n", __FUNCTION__,
            wait_flag, clr_bit, cb_ret, *hascmd);
    switch(cb_ret)
    {
    case INTR_CB_ERR :
        /* callback must set error condition flag */
        *wait_flag = 0;
        break;
    case INTR_CB_OK :
        (*wait_flag) &= clr_bit;
        break;
    case INTR_CB_NOEND:
    default:
        break;
    }
    if(*wait_flag == 0)
    {
        send_req_complete_evt(host, pdx);
        *hascmd = FALSE;
    }
    DbgInfo(MODULE_SD_HOST, FEATURE_INTR_TRACE, NOT_TO_RAM, "Exit %s hascmd=%x\n", __FUNCTION__, *hascmd);
}

bool sdhci_irq(void * param)
{
    bht_dev_ext_t * pdx = (bht_dev_ext_t *)param;
    u32 int_status = 0;
    bool ret = TRUE;
    sd_host_t * host = &pdx->host;
    sd_card_t * card = &pdx->card;
    host_cmd_req_t * req = host->cmd_req;
    sd_command_t * sd_cmd = NULL;
    bool	hascmd = TRUE;
    s32 cb_ret = 0;
    u16 max_loops = SDHCI_MAX_INT_RETRY;
    u32 hw_timer_intr = 0;

    DbgInfo(MODULE_SD_HOST, FEATURE_INTR_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(host->cfg->driver_item.hw_timer == TRUE)
    {
        hw_timer_intr = pci_readl(host, 0x51c) & BIT7;
        if(hw_timer_intr & BIT7)
        {
            ven_writel(host, 0x51c, BIT7);
        }
    }
    int_status = sdhci_readl(host, SDHCI_INT_STATUS);
    sdhci_writel(host, SDHCI_INT_STATUS, int_status);
	
    if(((!int_status) || (int_status == 0xffffffff)) && (hw_timer_intr == 0))
    {
        if(int_status == 0xFFFFFFFF)
            DbgErr("%s !!!int %x\n", __FUNCTION__, int_status);
        ret = FALSE;
        goto out;
    }

    if(req == NULL) sd_cmd = NULL;
    else sd_cmd = (sd_command_t *)req->private;

    if(req == NULL || sd_cmd == NULL)
        hascmd = FALSE;
int_again:

    DbgInfo(MODULE_SD_HOST, FEATURE_INTR_TRACE, NOT_TO_RAM, "%s int_status=0x%08X\n", __FUNCTION__, int_status);
    /* error int handle */
    if(int_status & SDHCI_INT_ERROR)
    {
        if(TRUE == host->uhs2_flag)
        {
            u32 uhs2_err_int_status = 0;
            uhs2_err_int_status = sdhci_readl(host, SDHCI_UHS2_ERRINT_STS);
            sdhci_writel(host, SDHCI_UHS2_ERRINT_STS , uhs2_err_int_status);
            DbgErr("error=0x%08x,UHS2 Error intr occur=0x%08X hascmd=%d\n", int_status, uhs2_err_int_status, hascmd);
            if(hascmd)
            {
                if(uhs2_err_int_status & req->int_flag_uhs2_err)
                {
                    sd_cmd->err.uhs2_err_reg = uhs2_err_int_status & req->int_flag_uhs2_err;
                    sd_cmd->err.error_code |= ERR_CODE_INTR_ERR;
                    if((uhs2_err_int_status & SDHCI_UHS2_ERR_RESP) && sd_cmd->hw_resp_chk && req->cb_response)
                    {
                        req->cb_response(card, req);
                    }
                    cb_handle(&(req->int_flag_wait), 0, INTR_CB_ERR, &hascmd, pdx);
                }
            }
        }
        else
        {
            u16 err_status = (u16)(int_status >> 16);
            DbgErr("error intr=0x%04X hascmd=%d\n", err_status, hascmd);
            if(hascmd)
            {
                if(err_status & req->int_flag_err)
                {
                    sd_cmd->err.legacy_err_reg = err_status & req->int_flag_err;
                    sd_cmd->err.error_code |= ERR_CODE_INTR_ERR;
                    if((err_status & SDHCI_INT_RESP_ERROR) && req->cb_response && sd_cmd->hw_resp_chk)
                    {
                        req->cb_response(card, req);
                    }
                    cb_handle(&(req->int_flag_wait), 0, INTR_CB_ERR, &hascmd, pdx);
                }
            }
            host_error_int_recovery_stage1(host, err_status, FALSE);
        }
    }

    /* If not in a SD command execute context, don't call sd cmd call back */
    if(hascmd == FALSE)
        goto next;

    /* normal interrupt handle */
    if(int_status & SDHCI_INT_NORMAL_BITS)
    {
        if(int_status & req->int_flag_wait)
        {
            u16 irq_wait = (u16)(int_status & req->int_flag_wait);
            if(irq_wait & SDHCI_INT_CMD_COMP)
            {
                if(req->cb_response)
                {
                    cb_ret = req->cb_response(card, req);
                }
                else
                    cb_ret = INTR_CB_OK;
                sd_cmd->cmd_done = 1;
                cb_handle(&(req->int_flag_wait), ~SDHCI_INT_CMD_COMP, cb_ret, &hascmd, pdx);
            }
            if(irq_wait & SDHCI_INT_TRANSFER_COMP)
            {
                if(req->cb_trans_complete)
                {
                    cb_ret = req->cb_trans_complete(card, req);
                }
                else
                    cb_ret = INTR_CB_OK;
                cb_handle(&(req->int_flag_wait), ~SDHCI_INT_TRANSFER_COMP, cb_ret, &hascmd, pdx);
            }
            if(irq_wait & SDHCI_INT_BUFFER_READY_BITS)
            {
                if(req->cb_buffer_ready)
                {
                    cb_ret = req->cb_buffer_ready(card, req);
                }
                else
                    cb_ret = INTR_CB_OK;
                cb_handle(&(req->int_flag_wait), ~SDHCI_INT_BUFFER_READY_BITS, cb_ret, &hascmd, pdx);
            }
            if(irq_wait & SDHCI_INT_DMA_END)
            {
                if(req->cb_boundary)
                {
                    cb_ret = req->cb_boundary(card, req);
                }
                else
                    cb_ret = INTR_CB_OK;
                cb_handle(&(req->int_flag_wait), ~SDHCI_INT_DMA_END, cb_ret, &hascmd, pdx);
            }
        }		
    }
next:
    /* insert or remove card handle */
    if(int_status & SDHCI_INT_CARD_INSERT)
        insert_card_handle(pdx);
    if(int_status & SDHCI_INT_CARD_REMOVE)
    {
        if(hascmd)
        {
            if(req->int_flag_wait)
            {
                sd_cmd->err.error_code |= ERR_CODE_NO_CARD;
                cb_handle(&(req->int_flag_wait), 0, INTR_CB_ERR, &hascmd, pdx);
            }
        }
        remove_card_handle(pdx);
    }

    int_status = sdhci_readl(host, SDHCI_INT_STATUS);
    int_status &= ~(SDHCI_INT_ROC_BITS);
    if(host->cfg->driver_item.hw_timer == TRUE)
    {
        if(hw_timer_intr & BIT7)
            func_timer_callback(pdx);

        hw_timer_intr = pci_readl(host, 0x51c) & BIT7;

        if(hw_timer_intr & BIT7)
            ven_writel(host, 0x51c, BIT7);
    }

    if(host->dump_mode)
        goto out;

    if((int_status || hw_timer_intr) && --max_loops)
    {
        sdhci_writel(host, SDHCI_INT_STATUS, int_status);
        goto int_again;
    }

out:
    if(host->cfg->host_item.ocb_ctrl.int_check_en)
        host_chk_ocb_occur(host);
    DbgInfo(MODULE_SD_HOST, FEATURE_INTR_TRACE, NOT_TO_RAM, "Exit %s ret=%x\n", __FUNCTION__, ret);
    return ret;
}

bool irq_poll_cmd_done(bht_dev_ext_t * pdx, completion_t * p, s32 timeout_ms)
{
    bool ret = FALSE;
    sd_host_t * host = &pdx->host;
    sd_card_t * card = &pdx->card;
    host_cmd_req_t * req = host->cmd_req;
    sd_command_t * sd_cmd = NULL;
    u32 timeout = timeout_ms * 400; /* in order sdhci_irq need some time so just mutiple 400 */
    DbgInfo(MODULE_SD_HOST, FEATURE_INTR_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(req == NULL) sd_cmd = NULL;
    else sd_cmd = (sd_command_t *)req->private;

    if(req == NULL || sd_cmd == NULL)
    {
        DbgErr("no command need do poll wait\n");
        goto exit;
    }

    while(timeout > 0)
    {
        ret = sdhci_irq(pdx);
        if(ret == FALSE || card->card_present == FALSE)
            goto exit;

        if(req->int_flag_wait == 0)
        {
            ret = TRUE;
            break;
        }
        timeout--;
        os_udelay(1);
    }

exit:
    DbgInfo(MODULE_SD_HOST, FEATURE_INTR_TRACE, NOT_TO_RAM, "Exit %s ret=%x\n", __FUNCTION__, ret);
    return ret;
}
