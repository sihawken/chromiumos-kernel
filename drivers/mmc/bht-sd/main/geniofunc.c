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
* 	File Name: IoctlFunc.c
* 
* 	Abstract: This Source file used to implement IoCtrl Request
* 
*/

#include "../include/basic.h"
#include "../include/cardapi.h"
#include "../include/reqapi.h"
#include "../include/tqapi.h"
#include "../include/hostapi.h"
#include "../include/cmdhandler.h"
#include "../include/funcapi.h"
#include "funcapi.h"
#include "../include/debug.h"


bool func_cprm(sd_card_t *card, request_t *req)
{
    bool result = FALSE;
    bool ret = FALSE;
    sd_host_t * host = card->host;
    card_info_t * card_info = &(card->info);
    byte cmd_index ;
    u32 argument = 0;
    u32 cmd_flag = CMD_FLG_R1 | CMD_FLG_RESCHK;
    sd_command_t  sd_cmd;
    u32 *pSrbData32;
	
    DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
	
    if((card->card_type != CARD_SD) && (card->card_type != CARD_UHS2))
    {
        goto exit;
    }

    result = card_stop_infinite(card, TRUE, NULL);
    if(result == FALSE)
    {
        DbgErr("Stop Infinite failed1\n");
        goto exit;
    }

    host_transfer_init(host, FALSE, TRUE);
    result = FALSE;
    switch(req->gen_req_t.arg1)
    {
    case CPRM_IO_GETCSD:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "CPRM_IO_GETCSD\n");
        os_memcpy(req->srb_buff, &(card_info->raw_csd[0]),  16);
        result = TRUE;
        break;
    case CPRM_IO_GETMID:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "CPRM_IO_GETMID\n");
        cmd_index = SD_CMD44 | SD_APPCMD;
        cmd_flag =  CMD_FLG_R1 | CMD_FLG_RESCHK;
        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, 0, cmd_flag, DATA_DIR_IN, req->srb_buff, 8);
        if(!ret)
        {
            DbgErr("Issue ACMD44 Fail.\n");
            goto exit;
        }
        result = TRUE;
        break;
    case CPRM_IO_GETWP:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "CPRM_IO_GETWP\n");
        pSrbData32 = (u32 *)req->srb_buff;
        if((sdhci_readw(host, 0x26)  & 0x08) != 0)
            *pSrbData32 = 0;
        else
            *pSrbData32 = 1;
        result = TRUE;
        break;
    case CPRM_IO_GETMKB:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "CPRM_IO_GETMKB\n");
        cmd_index = SD_CMD43 | SD_APPCMD;
        cmd_flag =  CMD_FLG_R1 | CMD_FLG_RESCHK;
        argument = *((u32 *)req->srb_buff);
        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, argument, cmd_flag, DATA_DIR_IN, req->srb_buff, 512);
        if(!ret)
        {
            DbgErr("Issue ACMD43 Fail.\n");
            goto exit;
        }
        result = TRUE;
        break;
    case CPRM_IO_SETCERRN:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "CPRM_IO_SETCERRN\n");
        cmd_index = SD_CMD45 | SD_APPCMD;
        cmd_flag =   CMD_FLG_R1 | CMD_FLG_RESCHK;
        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, 0, cmd_flag, DATA_DIR_OUT, req->srb_buff, 8);
        if(!ret)
        {
            DbgErr("Issue ACMD45 Fail.\n");
            goto exit;
        }
        result = TRUE;
        break;
    case CPRM_IO_GETCERRN:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "CPRM_IO_GETCERRN\n");
        cmd_index = SD_CMD46 | SD_APPCMD;
        cmd_flag =   CMD_FLG_R1 | CMD_FLG_RESCHK;
        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, 0, cmd_flag, DATA_DIR_IN, req->srb_buff, 8);
        if(!ret)
        {
            DbgErr("Issue ACMD46 Fail.\n");
            goto exit;
        }
        result = TRUE;
        break;
    case CPRM_IO_SETCERRES:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "CPRM_IO_SETCERRES\n");
        cmd_index = SD_CMD47 | SD_APPCMD;
        cmd_flag =   CMD_FLG_R1 | CMD_FLG_RESCHK;
        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, 0, cmd_flag, DATA_DIR_OUT, req->srb_buff, 8);
        if(!ret)
        {
            DbgErr("Issue ACMD47 Fail.\n");
            goto exit;
        }
        result = TRUE;
        break;
    case CPRM_IO_GETCERRES:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "CPRM_IO_GETCERRES\n");
        cmd_index = SD_CMD48 | SD_APPCMD;
        cmd_flag =   CMD_FLG_R1 | CMD_FLG_RESCHK;
        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, 0, cmd_flag, DATA_DIR_IN, req->srb_buff, 8);
        if(!ret)
        {
            DbgErr("Issue ACMD48 Fail.\n");
            goto exit;
        }
        result = TRUE;
        break;
    case CPRM_IO_CHANGE_SA:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "CPRM_IO_CHANGE_SA\n");
        cmd_index = SD_CMD49 | SD_APPCMD;
        cmd_flag = CMD_FLG_R1 | CMD_FLG_RESCHK;
        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, 0, cmd_flag, DATA_DIR_NONE, NULL, 0);
        if(!ret)
        {
            DbgErr("Issue ACMD49 Fail.\n");
            goto exit;
        }
        result = TRUE;
        break;
    case CPRM_IO_READ:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "CPRM_IO_READ\n");
        if(req->gen_req_t.data_len == 512)
        {
            cmd_index = SD_CMD17;
            cmd_flag =    CMD_FLG_ADMA_SDMA | CMD_FLG_R1 | CMD_FLG_RESCHK;
        }
        else
        {
            cmd_index = SD_CMD18;
            cmd_flag = CMD_FLG_MULDATA | CMD_FLG_ADMA_SDMA | CMD_FLG_R1 | CMD_FLG_RESCHK;
            cmd_set_auto_cmd_flag(card, &cmd_flag);
        }
        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, req->gen_req_t.arg2, cmd_flag, DATA_DIR_IN, req->srb_buff, req->gen_req_t.data_len);
        if(!ret)
        {
            DbgErr("Issue CMD18 Fail.\n");
            goto exit;
        }
        result = TRUE;
        break;
    case CPRM_IO_WRITE:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "CPRM_IO_WRITE\n");
        if(req->gen_req_t.data_len == 512)
        {
            cmd_index = SD_CMD24;
            cmd_flag =    CMD_FLG_ADMA_SDMA | CMD_FLG_R1 | CMD_FLG_RESCHK;
        }
        else
        {
            cmd_index = SD_CMD25;
            cmd_flag = CMD_FLG_MULDATA | CMD_FLG_ADMA_SDMA | CMD_FLG_R1 | CMD_FLG_RESCHK;
            cmd_set_auto_cmd_flag(card, &cmd_flag);
        }
        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, req->gen_req_t.arg2, cmd_flag, DATA_DIR_OUT, req->srb_buff, req->gen_req_t.data_len);
        if(!ret)
        {
            DbgErr("Issue CMD25 Fail.\n");
            goto exit;
        }
        result = TRUE;
        break;
    case CPRM_IO_SECURE_READ:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "CPRM_IO_SECURE_READ\n");
        cmd_index = SD_CMD18 | SD_APPCMD;
        cmd_flag  = CMD_FLG_ADMA_SDMA | CMD_FLG_R1 | CMD_FLG_RESCHK;
        if(card->card_type == CARD_SD)
            cmd_flag |= CMD_FLG_MULDATA;
        argument = req->gen_req_t.data_len >> 9;
        argument = ((argument << 24) | req->gen_req_t.arg2);
        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, argument, cmd_flag, DATA_DIR_IN, req->srb_buff, req->gen_req_t.data_len);
        if(!ret)
        {
            DbgErr("Issue ACMD18 Fail.\n");
            goto exit;
        }
        result = TRUE;
        break;
    case CPRM_IO_SECURE_WRITE:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "CPRM_IO_SECURE_WRITE\n");
        cmd_index = SD_CMD25 | SD_APPCMD;
        cmd_flag = CMD_FLG_ADMA_SDMA | CMD_FLG_R1 | CMD_FLG_RESCHK;
        if(card->card_type == CARD_SD)
            cmd_flag |= CMD_FLG_MULDATA;
        argument = req->gen_req_t.data_len >> 9;
        argument = ((argument << 24) | req->gen_req_t.arg2);

        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, argument, cmd_flag, DATA_DIR_OUT, req->srb_buff, req->gen_req_t.data_len);
        if(!ret)
        {
            DbgErr("Issue CMD25 Fail.\n");
            goto exit;
        }
        result = TRUE;
        break;
    case CPRM_IO_GETSDHC:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "CPRM_IO_GETSDHC\n");
        pSrbData32 = (u32 *)req->srb_buff;
        *pSrbData32 = card_info->card_ccs;
        result = TRUE;
        break;
    default:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "IOCTL Unknown\n");
        break;
    }
    host_transfer_init(host, card->inf_trans_enable, FALSE);
exit:

    DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return result;
}

bool func_io_reg(sd_card_t *card, request_t *req)
{
    bool result = FALSE;
    sd_host_t * host = card->host;
    u32 *pSrbData32;

	DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    switch(req->gen_req_t.arg1)
    {
    case IO_READ_PCI_REG:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "IO_READ_PCI_REG\n");
        pSrbData32 = (u32 *)req->srb_buff;
        *pSrbData32 = pci_readl(host, (u16)req->gen_req_t.arg2);
        result = TRUE;
        break;
    case IO_WRITE_PCI_REG:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "IO_WRITE_PCI_REG\n");
        pSrbData32 = (u32 *)req->srb_buff;
        pci_writel(host, (u16)req->gen_req_t.arg2,  *(pSrbData32 + 1)) ;
        result = TRUE;
        break;
    case IO_READ_MEM_REG:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "IO_READ_MEM_REG\n");
        pSrbData32 = (u32 *)req->srb_buff;
        *pSrbData32 = sdhci_readl(host, (u16)req->gen_req_t.arg2);
        result = TRUE;
        break;
    case IO_WRITE_MEM_REG:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "IO_WRITE_MEM_REG\n");
        pSrbData32 = (u32 *)req->srb_buff;
        sdhci_writel(host, (u16)req->gen_req_t.arg2, *(pSrbData32 + 1)) ;
        result = TRUE;
        break;
    default:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "IOCTL Unknown\n");
        break;
    }
    DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return result;
}

bool func_nsm(sd_card_t *card, request_t *req, bht_dev_ext_t * pdx)
{
    bool result = FALSE;
    bool ret = FALSE;
    sd_host_t * host = card->host;
    card_info_t * card_info = &(card->info);
    byte cmd_index ;
    u32 cmd_flag = CMD_FLG_R1 | CMD_FLG_RESCHK;
    sd_command_t  sd_cmd;
    u8 *p8;

    DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if((card->card_type != CARD_SD) && (card->card_type != CARD_UHS2))
    {
        goto exit;
    }

    result = card_stop_infinite(card, TRUE, NULL);
    if(result == FALSE)
    {
        DbgErr("Stop Infinite failed1\n");
        goto exit;
    }

    host_transfer_init(host, FALSE, TRUE);
    result = FALSE;
    switch(req->gen_req_t.arg1)
    {

    case IO_NSM_CMD48:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "IO_NSM_CMD48\n");
        cmd_index = SD_CMD48;
        cmd_flag =     CMD_FLG_R1 | CMD_FLG_RESCHK;
        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, req->gen_req_t.arg2, cmd_flag, DATA_DIR_IN, req->srb_buff, req->gen_req_t.data_len);
        if(!ret)
        {
            DbgErr("IO_NSM_CMD48 Fail.\n");
            goto exit;
        }
        result = TRUE;
        break;
    case IO_NSM_CMD49:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "IO_NSM_CMD49\n");
        cmd_index = SD_CMD49;
        cmd_flag =     CMD_FLG_R1 | CMD_FLG_RESCHK;
        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, req->gen_req_t.arg2, cmd_flag, DATA_DIR_OUT, req->srb_buff, req->gen_req_t.data_len);
        if(!ret)
        {
            DbgErr("IO_NSM_CMD49 Fail.\n");
            goto exit;
        }
        result = TRUE;
        break;
    case IO_NSM_CMD58:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "IO_NSM_CMD58\n");
        cmd_index = SD_CMD58;
        cmd_flag =   CMD_FLG_AUTO12 |  CMD_FLG_MULDATA | CMD_FLG_R1 | CMD_FLG_RESCHK;
        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, req->gen_req_t.arg2, cmd_flag, DATA_DIR_IN, req->srb_buff, req->gen_req_t.data_len);
        if(!ret)
        {
            DbgErr("IO_NSM_CMD58 Fail.\n");
            goto exit;
        }
        result = TRUE;
        break;
    case IO_NSM_CMD59:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "IO_NSM_CMD59\n");
        cmd_index = SD_CMD59;
        cmd_flag =   CMD_FLG_AUTO12 |  CMD_FLG_MULDATA |  CMD_FLG_R1 | CMD_FLG_RESCHK ;
        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, req->gen_req_t.arg2, cmd_flag, DATA_DIR_OUT, req->srb_buff, req->gen_req_t.data_len);
        if(!ret)
        {
            DbgErr("IO_NSM_CMD59 Fail.\n");
            goto exit;
        }
        result = TRUE;
        break;
    case IO_NSM_CMD42:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "IO_NSM_CMD42\n");

        result = TRUE;
        cmd_index = SD_CMD42;
        cmd_flag =     CMD_FLG_R1 | CMD_FLG_RESCHK;
        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, req->gen_req_t.arg2, cmd_flag, DATA_DIR_OUT, req->srb_buff, req->gen_req_t.data_len);
        if(!ret)
        {
            DbgErr("IO_NSM_CMD42 Fail.\n");
            goto exit;
        }
        p8 =	(u8 *)(req->srb_buff);
        if(((*p8) & 0x4) == 0)   
        {
            card->locked = FALSE;
            result = card_init_stage2(card);

            if(result == TRUE && pdx->scsi.last_present == 0)
            {

                DbgInfo(MODULE_MAIN_THR, FEATURE_THREAD_TRACE, NOT_TO_RAM, "Exec Bus Change for Unlock ok\n");
                if(thread_exec_high_prio_job(pdx, os_bus_change, pdx)) //callback execute successfully
                    pdx->scsi.last_present = 1;
            }
        }
        break;
    case IO_NSM_CMD9:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "IO_NSM_CMD9\n");
        os_memcpy(req->srb_buff, &(card_info->raw_csd[0]),  16);
        result = TRUE;
        break;
    case IO_NSM_CMD10:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "IO_NSM_CMD10\n");
        os_memcpy(req->srb_buff, &(card_info->raw_cid[0]),  16);

        result = TRUE;
        break;

    case IO_NSM_ACMD51:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "IO_NSM_ACMD51\n");

        result = TRUE;
        cmd_index = SD_CMD51 | SD_APPCMD;
        cmd_flag = CMD_FLG_R1 | CMD_FLG_RESCHK;
        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, card_info->rca << 16, cmd_flag, DATA_DIR_IN, req->srb_buff, 8);
        if(!ret)
        {
            DbgErr("IO_NSM_ACMD51 Fail.\n");
            goto exit;
        }
        break;

    case IO_NSM_ACMD13:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "IO_NSM_ACMD13\n");

        result = TRUE;
        cmd_index = SD_CMD13 | SD_APPCMD;
        cmd_flag = CMD_FLG_R1 | CMD_FLG_RESCHK;
        ret = card_send_sdcmd(card, &sd_cmd, cmd_index, 0, cmd_flag, DATA_DIR_IN, req->srb_buff, 64);
        if(!ret)
        {
            DbgErr("IO_NSM_ACMD13 Fail.\n");
            goto exit;
        }
        break;

    default:
        DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "IOCTL Unknown\n");
        break;

    }
    host_transfer_init(host, card->inf_trans_enable, FALSE);
exit:

    DbgInfo(MODULE_MAIN_GENIO, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return result;
}

