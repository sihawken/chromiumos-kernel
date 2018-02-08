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
* 	File Name: tqadma3.c
* 
* 	Abstract:
* 
* 		handle tagqueue adma3 transfer cb ops.
* 
*/

#include "../include/basic.h"
#include "../include/tqapi.h"
#include "../include/debug.h"
#include "../include/cmdhandler.h"
#include "../include/card.h"
#include "tq_util.h"
#include "../include/util.h"
#include "tq_trans_api.h"

dma_desc_buf_t * get_one_desc_res(dma_desc_buf_t * cur, u32 max_use_size)
{
    dma_desc_buf_t * p = cur;

    if(max_use_size > p->len)
    {
        DbgErr("%s no enough buf for desc %x > (%x)\n", __FUNCTION__, max_use_size, p->len);
        return NULL;
    }
    return  cur;
}

bool put_one_desc_res(dma_desc_buf_t * cur, u32 size)
{
    return resize_dma_buf(cur, size);
}

dma_desc_buf_t * get_one_integrate_desc_res(req_queue_t * rq)
{
    return  &rq->adma3_integrate_tbl_cur;
}

bool put_one_integrate_desc(req_queue_t * rq, u32 size)
{
    return  resize_dma_buf(&rq->adma3_integrate_tbl_cur, size);
}

bool tq_adma3_reset_integrate(req_queue_t * rq)
{
    bool ret = FALSE;

    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s rq(%d)\n", __FUNCTION__, rq->id);
    rq->adma3_integrate_tbl_cur = rq->adma3_integrate_tbl;
    if(NULL == rq->adma3_integrate_tbl_cur.va)
    {
        DbgErr("%s null va\n", __FUNCTION__);
        goto exit;
        ret = FALSE;
    }
    os_memset(rq->adma3_integrate_tbl_cur.va, 0, rq->adma3_integrate_tbl.len);
    ret = TRUE;
exit:
    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return TRUE;
}

static bool tq_adma3_init_ctx(void * p)
{
    bool ret = FALSE;
    bht_dev_ext_t * pdx = (bht_dev_ext_t *)p;
    req_queue_t * rq = pdx->tag_queue.wq_build;

    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    ret = tq_adma3_reset_integrate(rq);
    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s %d\n", __FUNCTION__, ret);
    return ret;
}

bool tq_adma3_prebuild_io(void * p, node_t * node)
{
    bht_dev_ext_t * pdx = (bht_dev_ext_t *)p;
    dma_desc_buf_t * pdma = 0 , dma_buf;
    srb_ext_t * pext = node_2_srb_ext(node);
    request_t * req = &pext->req;
    sd_command_t * cmd = &pext->cmd;
    sd_card_t * card = node->card;
    bool ret = FALSE;
    sd_data_t  mdata;
    u32 size = 0;
    bool dma_64bit = card->host->bit64_enable ? TRUE : FALSE;
    bool data_26bit_len = pdx->cfg->host_item.transfer_mode_item.dma_mode_setting.enable_dma_26bit_len ? TRUE : FALSE;

    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(0 == req->srb_sg_len || NULL == req->srb_sg_list)
    {
        DbgErr("%s null sglist\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }

    os_memset(cmd, 0, sizeof(sd_command_t));
    req_build_cmd(card, cmd, req);
    cmd_set_auto_cmd_flag(&pdx->card, &cmd->cmd_flag);
    cmd->cmd_flag |= CMD_FLG_ADMA3;

    cmd->data = &mdata;
    mdata.dir = req->data_dir;
    mdata.data_mng.total_bytess = req->tag_req_t.sec_cnt * SD_BLOCK_LEN;

    cmd->sd_cmd = 1;
    cmd_generate_reg(card, cmd);

    pdma = node_get_desc_res(node, MAX_ADMA2_TABLE_LEN);//TODO max size

    if(NULL == pdma)
    {
        DbgErr("Adma3 Get desc res failed\n");
        ret = FALSE;
        goto exit;
    }
    dma_buf = *pdma;
    pdma = &dma_buf;
    node->phy_node_buffer.head = *pdma;

    size = build_card_cmd_desc(card, pdma->va, cmd);
    resize_dma_buf(pdma, size);

    node->phy_node_buffer.end = build_adma2_desc(req->srb_sg_list,
                                req->srb_sg_len, (byte *)pdma->va,
                                pdma->len, dma_64bit, data_26bit_len);
    if(NULL == node->phy_node_buffer.end.va)
    {
        DbgErr("%s build adm2 desc failed\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }
    else
        ret = TRUE;   
exit:
    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s ret=%d\n", __FUNCTION__, ret);
    return ret;
}

bool tq_adma3_build_io(void * p, node_t * node)
{
    bht_dev_ext_t * pdx = (bht_dev_ext_t *)p;
    dma_desc_buf_t * pdma = 0;
    req_queue_t * rq = pdx->tag_queue.wq_build;
    request_t * req = &node_2_srb_ext(node)->req;
    sd_command_t * cmd = &node_2_srb_ext(node)->cmd;
    sd_data_t * data = &rq->sd_data;
    bool ret = FALSE;
    byte * pdesc = 0;
    u32 size = 0;
    bool dma_64bit = node->card->host->bit64_enable ? TRUE : FALSE;

    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    //
    if(FALSE == tq_adma3_prebuild_io(p, node))
        goto exit;

    pdma = get_one_integrate_desc_res(rq);
    pdesc = build_integrated_desc(pdma->va, &(node->phy_node_buffer.head.pa), dma_64bit);
    size = pp_ofs(pdesc , pdma->va);
    put_one_integrate_desc(rq, size);

    rq->priv = cmd;

    cmd->data = &rq->sd_data;
    data->dir = req->data_dir;
    data->data_mng.total_bytess = req->tag_req_t.sec_cnt * SD_BLOCK_LEN;

    data->data_mng.sys_addr = rq->adma3_integrate_tbl.pa;
    ret = TRUE;
exit:
    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s ret=%d\n", __FUNCTION__, ret);
    return ret;
}

void dump_adma3_integrate_desc(u8 * desc, bool dma_64bit, u32 cnt)
{
    u32 size = 0;
    if(TRUE == dma_64bit)
    {
        size = cnt * ADMA3_INTEGRATEDDESC_128BIT_ITEM_LEN;
    }
    else
    {
        size = cnt * ADMA3_INTEGRATEDDESC_ITEM_LEN;
    }
    DbgErr("%s integrate cnt=%d\n", __FUNCTION__, cnt);
    dbg_dump_general_desc_tb(desc, size);
}

bool tq_adma3_send_command(void * p)
{
    bht_dev_ext_t * pdx = (bht_dev_ext_t *)p;
    sd_card_t * card = &(pdx->card);
    tag_queue_t * ptq = &pdx->tag_queue;
    req_queue_t * rq = pdx->tag_queue.wq_cur;
    host_cmd_req_t * cmd_irq_req = &ptq->cmd_req;
    sd_command_t * pcmd = (sd_command_t *)rq->priv;
    bool ret = FALSE;
    bool dma_64bit = card->host->bit64_enable ? TRUE : FALSE;
    u32 merge_enable = pdx->cfg->host_item.transfer_mode_item.tag_queue_capability.enable_srb_merge;

    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    adma3_end_integrated_tb(rq->adma3_integrate_tbl_cur.va, dma_64bit);

    cmd_irq_req->card = card;

    if(merge_enable)
    {
        adma3_merge_io_descriptor(rq, card, dma_64bit);
    }

    ret = cmd_execute_sync3(card, pcmd, cmd_irq_req, tag_queue_isr, tq_issue_post_cb);
    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s ret=%d\n", __FUNCTION__, ret);
#if DBG || _DEBUG
    if(FALSE == ret)
    {
        if(g_dbg_ctrl & DBG_CTRL_DUMP_DESC)
        {
            u32 cnt = 0;
            cnt = node_list_get_cnt(&ptq->wq_cur->list);
            DbgErr("ADMA3 sys addrl %x addrh %x\n", os_get_phy_addr32l(rq->adma3_integrate_tbl.pa), os_get_phy_addr32h(rq->adma3_integrate_tbl.pa));
            dump_adma3_integrate_desc(rq->adma3_integrate_tbl.va, dma_64bit, cnt);
            req_queue_loop_ctx_ops(ptq->wq_cur, dump_node_adma3_desc, NULL);
        }
    }
#endif
    return ret;
}

bool tq_adma3_poweroff_need_rebuild(void * p)
{
     return TRUE;
}

bool tq_adma3_mode_init(transfer_cb_t * ops)
{
    DbgInfo(MODULE_TQ_DMA, FEATURE_DRIVER_INIT	, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    os_memset(ops, 0, sizeof(transfer_cb_t));
    ops->init_io = tq_adma3_init_ctx;
    ops->prebuild_io = NULL;// for amda3 auto poweroff case, adma3 can't get card type(uhs2 or legacy)
    ops->build_io = tq_adma3_build_io;
    ops->issue_transfer = tq_adma3_send_command;
    ops->poweroff_need_rebuild = tq_adma3_poweroff_need_rebuild;
    DbgInfo(MODULE_TQ_DMA, FEATURE_DRIVER_INIT	, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return TRUE;
}




