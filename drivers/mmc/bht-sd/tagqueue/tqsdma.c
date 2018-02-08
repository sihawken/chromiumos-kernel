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
*	File Name: tqsdma.c
* 
* 	Abstract:
* 
* 		handle tagqueue sdma transfer cb ops.
* 
*/

#include "../include/basic.h"
#include "../include/tqapi.h"
#include "../include/debug.h"
#include "../include/cmdhandler.h"
#include "../include/card.h"
#include "tq_util.h"
#include "tq_trans_api.h"
#include "../include/util.h"
#include "../include/cardapi.h"

bool tq_sdma_prebuild_io(void * p, node_t * node)
{
    bht_dev_ext_t * pdx = (bht_dev_ext_t *)p;
    srb_ext_t * pext = node_2_srb_ext(node);
    request_t * req = &pext->req;
    sd_command_t * cmd = &pext->cmd;
    bool ret = FALSE;


    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(0 == req->srb_buff)
    {
        DbgErr("%s null srb buf\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }

    os_memset(cmd, 0, sizeof(sd_command_t));
    req_build_cmd(node->card, cmd, req);
    cmd->cmd_flag |= CMD_FLG_SDMA;
    cmd_set_auto_cmd_flag(&pdx->card, &cmd->cmd_flag);

    ret = TRUE;
exit:
    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return ret;
}

bool tq_sdma_build_io(void * p, node_t * node)
{
    bht_dev_ext_t * pdx = (bht_dev_ext_t *)p;
    req_queue_t * rq = pdx->tag_queue.wq_build;
    srb_ext_t * pext = node_2_srb_ext(node);
    request_t * req = &pext->req;
    sd_command_t * cmd = &pext->cmd;
    sd_data_t * data = &rq->sd_data;
    bool ret = FALSE;
    u32 sdma_bd_len = get_sdma_boudary_size(pdx->cfg);
    u32  min_size = 0;
    data_dma_mng_t * mgr = &data->data_mng;
    dma_desc_buf_t dma;

    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    if(FALSE == tq_sdma_prebuild_io(p, node))
    {
        DbgErr("%s prebuild io failed\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }

    rq->priv = cmd;

    cmd->data = &rq->sd_data;
    data->dir = req->data_dir;
    mgr->total_bytess = req->tag_req_t.sec_cnt * SD_BLOCK_LEN;
    mgr->srb_buffer[0].buff = req->srb_buff;
    mgr->offset = 0;
    mgr->srb_cnt = 1; 
    
#define SDMA_BOUNDARY_MAX_SIZE (512*1024)
    if(sdma_bd_len > SDMA_BOUNDARY_MAX_SIZE)
    {
        DbgErr("%s boundary over max %x\n", __FUNCTION__, sdma_bd_len);
        ret = FALSE;
        goto exit;
    }
    else
    {
        dma = node->data_tbl;
        if(FALSE == dma_align(&dma, sdma_bd_len))
        {
            DbgErr("%s align failed\n", __FUNCTION__);
            ret = FALSE;
            goto exit;
        }
    }
    data->data_mng.sys_addr = dma.pa;

    data->data_mng.driver_buff = (byte *)dma.va;
   
    if(DATA_DIR_OUT == cmd->data->dir)
    {
        min_size = os_min(sdma_bd_len, mgr->total_bytess);
        os_memcpy(mgr->driver_buff, mgr->srb_buffer[0].buff + mgr->offset, min_size);
        mgr->offset += min_size;
    }
    ret = TRUE;
exit:
    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s ret=%d\n", __FUNCTION__, ret);
    return ret;
}

bool tq_sdma_send_command(void * p)
{

    bht_dev_ext_t * pdx = (bht_dev_ext_t *)p;
    sd_card_t * card = &(pdx->card);
    tag_queue_t * ptq = &pdx->tag_queue;
    req_queue_t * rq = pdx->tag_queue.wq_cur;
    host_cmd_req_t * cmd_irq_req = &ptq->cmd_req;
    sd_command_t * pcmd = (sd_command_t *)rq->priv;
    bool ret = FALSE;
    sd_command_t cmd23;

    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    cmd_irq_req->card = card;

    pcmd->sd_cmd = 1;

    if((card->card_type != CARD_UHS2) &&
            (pcmd->cmd_flag & CMD_FLG_AUTO23))
    {
        pcmd->cmd_flag &= ~ CMD_FLG_AUTO23;
        ret = card_set_blkcnt(card, &cmd23, pcmd->data->data_mng.total_bytess / SD_BLOCK_LEN);
        if(FALSE == ret)
        {
            DbgErr("%s issue cmd23 failed\n", __FUNCTION__);
            goto exit;
        }
    }

    if(FALSE == cmd_generate_reg(card, pcmd))
    {
        DbgErr("%s cmd generate reg error\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }

    ret = cmd_execute_sync2(card, pcmd, cmd_irq_req, tag_queue_isr);
exit:
    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s ret=%d\n", __FUNCTION__, ret);
    return ret;
}

bool tq_sdma_mode_init(transfer_cb_t * ops)
{
    DbgInfo(MODULE_TQ_DMA, FEATURE_DRIVER_INIT , NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    os_memset(ops, 0, sizeof(transfer_cb_t));
    ops->build_io = tq_sdma_build_io;
    ops->issue_transfer = tq_sdma_send_command;
    DbgInfo(MODULE_TQ_DMA, FEATURE_DRIVER_INIT	, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return TRUE;
}

