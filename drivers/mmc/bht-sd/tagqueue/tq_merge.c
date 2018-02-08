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
* 	File Name: tqadma_sdma_like.c
* 
* 	Abstract:
* 
* 		handle tagqueue sdma_like transfer cb ops.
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

static u32 queue_2_tb(req_queue_t * rq, pnode_t * tb)
{
    u32 len = 0;
    u32 i = 0;
    node_t * node = 0;

    len = node_list_get_cnt(&rq->list);

    if(len > MAX_WORK_QUEUE_SIZE)
    {
        len = MAX_WORK_QUEUE_SIZE;
        DbgErr("%s overflow\n", __FUNCTION__);
    }
    //convert to array
    for(i = 0; i < len; i++)
    {
        node = node_list_get_one(&rq->list);
        if(NULL == node)
            break;
        tb[i] = node;
        node_list_put_one(&rq->list, node); 
    }

    return len;
}

bool tq_judge_request_continuous(bool low_capacity_card, e_data_dir req_dir, u32  req_sec_addr, u32 req_sec_cnt, e_data_dir next_req_dir, u32 next_req_sec_addr)
{
    bool ret = FALSE;
    DbgInfo(MODULE_TQ_POLICY, FEATURE_RW_TRACE, NOT_TO_RAM, "req dir%x next dir%x\n", req_dir, next_req_dir);
    DbgInfo(MODULE_TQ_POLICY, FEATURE_RW_TRACE, NOT_TO_RAM, "req sec%x cnt%x, next %x\n", req_sec_addr, req_sec_cnt, next_req_sec_addr);
    if(req_dir == next_req_dir)   
    {
        u32 factor = 1;

        if(low_capacity_card)//)
            factor = SD_BLOCK_LEN;
        else
            factor = 1;
 
        if((req_sec_addr + req_sec_cnt * factor) == next_req_sec_addr)
        {
            ret = TRUE;
            DbgInfo(MODULE_TQ_POLICY, FEATURE_RW_TRACE, NOT_TO_RAM, "can merge\n");
        }
    }
    return ret;
}


static bool mark_continuous_flag(sd_card_t * card,  pnode_t * tb, u32 len)
{
    u32 i = 0;
    srb_ext_t * pext = 0;
    request_t * req = 0;
    request_t * next_req = 0;

    DbgInfo(MODULE_TQ_POLICY, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    for(i = 0; i < (len - 1); i++) /* len-1 :make sure no over flow for mark */
    {
        pext = node_2_srb_ext(tb[i]);
        req = &pext->req;
        pext = node_2_srb_ext(tb[i+1]);
        next_req = &pext->req;

        tb[i]->flag = tq_judge_request_continuous(card_is_low_capacity(card),
                      req->data_dir, req->tag_req_t.sec_addr, req->tag_req_t.sec_cnt,
                      next_req->data_dir, next_req->tag_req_t.sec_addr);
    }
    DbgInfo(MODULE_TQ_POLICY, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return TRUE;
}

int update_adma3_blk_cnt(sd_card_t * card, const dma_desc_buf_t * pdma, u32 cnt)
{
    u32 *	ptb = (u32*)pdma->va;
    if(CARD_UHS2 == card->card_type)
    {
        *(ptb + 3) = cnt;
        *(ptb + 9) = swapu32(cnt);
    }
    else
    {
        *(ptb + 1) = cnt;
    }
    return 0;
}

static int merge_continous_io(req_queue_t * rq, sd_card_t * card, pnode_t * tb, int len, bool dma_64bit)
{
    int i = 0;
    dma_desc_buf_t * pdma = 0;
    int merge_cnt = 0;

    srb_ext_t * pext = 0;
    request_t * req = 0;
    request_t * next_req = 0;
    byte * pdesc = 0;
    u32 size = 0;
    DbgInfo(MODULE_TQ_POLICY, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s len:%d dma_64b:%d\n", __FUNCTION__, len, dma_64bit);
    merge_cnt = 0;

    pdma = get_one_integrate_desc_res(rq);
    //
    pext = node_2_srb_ext(tb[i]);
    req = &pext->req;
	
    merge_cnt = req->tag_req_t.sec_cnt ;

    for(i = 0; i < len - 1; i++)
    {
        pext = node_2_srb_ext(tb[i]);
        req = &pext->req;
        pext = node_2_srb_ext(tb[i+1]);
        next_req = &pext->req;

        if(TRUE == tb[i]->flag)
        {
            phy_addr_t m_pa;
            u32 cmd_desc_len = 0;
            merge_cnt += next_req->tag_req_t.sec_cnt;
            m_pa = tb[i+1]->phy_node_buffer.head.pa;
            if(CARD_UHS2 == card->card_type)
            {
                cmd_desc_len = ADMA3_CMDDESC_ITEM_LENGTH * ADMA3_CMDDESC_ITEM_NUM_UHSII;
            }
            else
            {
                cmd_desc_len = ADMA3_CMDDESC_ITEM_LENGTH * ADMA3_CMDDESC_ITEM_NUM_UHSI;
            }
            pa_offset_pa(&m_pa, cmd_desc_len);
            link_adma2_desc(tb[i]->phy_node_buffer.end.va, &m_pa, dma_64bit);
        }
        else
        {
            DbgInfo(MODULE_TQ_POLICY, FEATURE_RW_TRACE, NOT_TO_RAM, "no continues (%x)\n", i);
            break;
        }
    }

    pdesc = build_integrated_desc(pdma->va, &(tb[0]->phy_node_buffer.head.pa), dma_64bit);
    size = pp_ofs(pdesc , pdma->va);
    put_one_integrate_desc(rq, size);
    update_adma3_blk_cnt(card, &tb[0]->phy_node_buffer.head, merge_cnt);
    DbgInfo(MODULE_TQ_POLICY, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit%s ret:%d\n", __FUNCTION__, i + 1);
    return (i + 1);
}

static int _update_io_descriptor(req_queue_t * rq  , sd_card_t * card , pnode_t * tb , int len, bool dma_64bit)
{
    int sz = 0, left = 0;
    int i = 0;
	
    left = len;
    for(i = 0; i < len;)
    {
        sz = merge_continous_io(rq, card, &tb[i], left, dma_64bit);
        DbgInfo(MODULE_TQ_POLICY, FEATURE_RW_TRACE, NOT_TO_RAM, "merge sz=%x,len=%x\n", sz , len);
        left -= sz;
        i += sz;
    }
    return 0;
}

static bool update_io_descriptor(sd_card_t * card, req_queue_t * rq, pnode_t * tb, u32 len, bool dma_64bit)
{

    tq_adma3_reset_integrate(rq);

    _update_io_descriptor(rq, card , &tb[0], len, dma_64bit);

    adma3_end_integrated_tb(rq->adma3_integrate_tbl_cur.va, dma_64bit);

    return 0;
}

bool adma3_merge_io_descriptor(req_queue_t * rq, sd_card_t * card, bool dma_64bit)
{
    u32 len = 0;
    node_t * tb[MAX_WORK_QUEUE_SIZE];
    bool ret = 0;

    len = node_list_get_cnt(&rq->list);
    DbgInfo(MODULE_TQ_POLICY, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s len:%d dma_64b:%d\n", __FUNCTION__, len, dma_64bit);

    if(len < 2)
    {
        return TRUE; 
    }

    len = queue_2_tb(rq, tb);
    mark_continuous_flag(card, tb, len);
    ret = update_io_descriptor(card, rq, tb, len, dma_64bit);
    DbgInfo(MODULE_TQ_POLICY, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s ret:%d\n", __FUNCTION__, ret);
    return ret;
}