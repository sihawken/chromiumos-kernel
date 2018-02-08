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
* 
* 	File Name: tagqueue.c
* 
* 	Abstract:
* 
* 		handle tagqueue work flow.
*/

#include "../include/basic.h"
#include "../include/host.h"
#include "../include/tqapi.h"
#include "../include/cardapi.h"
#include "../include/funcapi.h"
#include "../include/reqapi.h"
#include "../include/debug.h"
#include "tq_trans_api.h"
#include "../include/util.h"
#include "../include/cmdhandler.h"
#include "tq_util.h"
#include "../include/hostapi.h"

static node_t * node_malloc(tag_queue_t *tq)
{
    if(NULL == tq)
    {
        DbgErr("%s tq NULL\n", __FUNCTION__);
        return NULL;
    }
    return node_list_get_one(&tq->node_pool_list);
}

static void node_mfree(tag_queue_t *tq, node_t * node)
{
    if(node)
        node_list_put_one(&tq->node_pool_list, node);
    else
    {
        DbgErr("%s node NULL\n", __FUNCTION__);
    }
}

static bool node_pool_init(tag_queue_t *tq , dma_desc_buf_t * dma_res, bool sdma_like)
{
    u32 i = 0;
    dma_desc_buf_t	dma;
    node_t * node = 0;
    bool ret = FALSE;
    DbgInfo(MODULE_TQ_FLOW, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Enter %s sdma_like:%d\n", __FUNCTION__, sdma_like);
    // check input
    if(NULL == tq || NULL == dma_res)
    {
        ret = FALSE;
        DbgErr("%s tq or dma NULL\n", __FUNCTION__);
        goto exit;
    }

    if((0 == dma_res->va) || (0 == dma_res->len))
    {
        ret = FALSE;
        DbgErr("%s dma va:%p len:%xh\n", __FUNCTION__, dma_res->va, dma_res->len);
        goto exit;
    }

    if(dma_res->len <= (tq->max_wq_req_size * MAX_GENERAL_DESC_TABLE_LEN))
    {
        ret = FALSE;
        DbgErr("dma buf too small 0x%x <=(%x)\n", dma_res->len, tq->max_wq_req_size * MAX_GENERAL_DESC_TABLE_LEN);
        goto exit;
    }
    /* init each node general desc buf */
    dma = *dma_res;
    os_list_init(&tq->node_pool_list);
    for(i = 0; i < tq->max_wq_req_size; i++)
    {
        node = &tq->node[i];
        node->general_desc_tbl = dma;
        node->general_desc_tbl.len = MAX_GENERAL_DESC_TABLE_LEN;
        node->general_desc_tbl_img = node->general_desc_tbl;
        resize_dma_buf(&dma, MAX_GENERAL_DESC_TABLE_LEN);
        node_list_put_one(&tq->node_pool_list, node);
        DbgInfo(MODULE_TQ_FLOW, FEATURE_DRIVER_INIT, NOT_TO_RAM, "general desc tbl len %x\n", node->general_desc_tbl.len);
    }
    ret = TRUE;
    /* update dma_res for usage */
    resize_dma_buf(dma_res, tq->max_wq_req_size * MAX_GENERAL_DESC_TABLE_LEN); /* update DMA buf */

    // if sdma like mode enable, init each node SDMA like buf
    if(TRUE == sdma_like)
    {
        /* dma buf align */
        if(FALSE == dma_align(dma_res, DMA_BUF_ALIGN_SIZE))
        {
            DbgErr("%s sdma-like dma align failed\n", __FUNCTION__);
            ret = FALSE;
            goto exit;
        }
        /* check buf enough */
        if(dma_res->len <= tq->max_wq_req_size * MAX_SDMA_LIKE_DATA_SIZE)
        {
            ret = FALSE;
            DbgErr("dma resource too small 0x%x <(%x)\n", dma_res->len, tq->max_wq_req_size * MAX_SDMA_LIKE_DATA_SIZE);
            goto exit;
        }
        /* init each node for sdma-like mode */
        dma = *dma_res;
        for(i = 0; i < tq->max_wq_req_size; i++)
        {
            node = &tq->node[i];
            node->data_tbl = dma;
            node->data_tbl.len = MAX_SDMA_LIKE_DATA_SIZE;
            node->data_tbl_img = node->data_tbl;
            DbgInfo(MODULE_TQ_FLOW, FEATURE_DRIVER_INIT, NOT_TO_RAM, "data tbl len %x\n", node->data_tbl.len);
            if(FALSE == resize_dma_buf(&dma, MAX_SDMA_LIKE_DATA_SIZE))
            {
                DbgErr("node sdma-like data buf resize failed\n");
                ret = FALSE;
                goto exit;
            }
        }
        /* update dma_res for usage */
        resize_dma_buf(dma_res, tq->max_wq_req_size * MAX_SDMA_LIKE_DATA_SIZE); //update DMA buf
    }
exit:
    DbgInfo(MODULE_TQ_FLOW, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Exit %s ret:%d\n", __FUNCTION__, ret);
    return ret;
}

static int node_notify_complete(bht_dev_ext_t * pdx, node_t * pnode)
{
    srb_ext_t * psrb_ext = 0;
    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(pnode && pdx)
    {
        psrb_ext = (srb_ext_t *)pnode->psrb_ext;
        if(psrb_ext && psrb_ext->req.srb_done_cb)
        {
            if(REQ_RESULT_OK == psrb_ext->req.result)
            {
                if(pnode->sdma_like)
                {
                    if(DATA_DIR_IN == psrb_ext->req.data_dir)
                        os_memcpy(psrb_ext->req.srb_buff, pnode->data_tbl.va, psrb_ext->req.tag_req_t.sec_cnt * SD_BLOCK_LEN);
                }
            }

            psrb_ext->req.srb_done_cb(pdx, psrb_ext);
        }
        else
        {
            DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "%s ext%p cb%p\n", __FUNCTION__, psrb_ext, psrb_ext->req.srb_done_cb);
        }
    }
    else
    {
        DbgErr("%s NULL %p %p\n", __FUNCTION__, pnode, pdx);
    }
    return 0;
}

static bool node_mark_node_status(node_t * pnode , void * ctx)
{
    bool ret = TRUE;
    srb_ext_t * psrb_ext = 0;
    e_req_result result = REQ_RESULT_ACCESS_ERR;

    if(NULL == ctx)
    {
        DbgErr("%s ctx null\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }
    //
    if(pnode)
    {
        psrb_ext = (srb_ext_t *)pnode->psrb_ext;
        result = *((e_req_result*)ctx);
        if(psrb_ext)
            psrb_ext->req.result = result;
        DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "%s mark sta:%x\n", __FUNCTION__, result);
    }
exit:
    return ret;
}


node_t *  node_list_get_one(list_t * p)
{
    node_t * node = 0;
    list_entry * plist = 0;

    DbgInfo(MODULE_TQ_FLOW	, FEATURE_FUNC_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    /* check input */
    if(NULL == p)
    {
        DbgErr("%s:p NULL\n", __FUNCTION__);
        node = NULL;
        goto exit;
    }

    plist = os_list_locked_remove_head(p);
    if(NULL == plist)
    {
        node = NULL;
        goto exit;
    }

    if(os_atomic_read(&p->cnt))   /* sometime caller try to get empty queue, the counter no need sub if emtpy */
        os_atomic_sub(&p->cnt, 1);
    node = os_container_of(plist, node_t , list);
exit:
    DbgInfo(MODULE_TQ_FLOW	, FEATURE_FUNC_TRACE, NOT_TO_RAM, "Exit %s ret:%x\n", __FUNCTION__, node);
    return node;
}

void node_list_head_put_one(list_t * p, node_t * pnode)
{
    if(NULL == p)
    {
        DbgErr("%s:p NULL\n", __FUNCTION__);
        return ;
    }
    os_atomic_add(&p->cnt, 1);
    os_list_locked_insert_head(p, &pnode->list);
}

void node_list_put_one(list_t * p, node_t * pnode)
{
    if(NULL == p)
    {
        DbgErr("%s:p NULL\n", __FUNCTION__);
        return ;
    }
    os_atomic_add(&p->cnt, 1);
    os_list_locked_insert_tail(p, &pnode->list);
}

u32  node_list_get_cnt(list_t * p)
{
    if(NULL == p)
    {
        DbgErr("%s:p NULL\n", __FUNCTION__);
        return 0;
    }
    return 	 os_atomic_read(&p->cnt);
}

bool req_queue_loop_ctx_ops(req_queue_t * p, req_queue_node_ops_ctx_cb cb, void * ctx)
{
    bool ret = TRUE;
    node_t * pnode = 0;
    u32 i = 0, qsize = 0;
    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if((NULL == cb) || (NULL == p))
    {
        DbgErr("% NULL\n", __FUNCTION__);
        ret = FALSE;
        goto exit ;
    }

    if(0 == node_list_get_cnt(&p->list))
    {
        DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "%s nobody in queue\n", __FUNCTION__);
        goto exit;
    }

    qsize = node_list_get_cnt(&p->list);
    for(i = 0; i < qsize; i++)
    {
        pnode = node_list_get_one(&p->list);
        if(NULL == pnode)
            break;
        if(FALSE == (*cb)(pnode, ctx))
        {
            ret = FALSE;
        }
        node_list_put_one(&p->list, pnode); 
    }

    if(i != qsize)
    {
        DbgErr("%s:size no equal(%d-%d)\n", __FUNCTION__, i, qsize);
    }
exit:
    DbgInfo(MODULE_TQ_FLOW	, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s %d\n", __FUNCTION__, ret);
    return ret;
}


static bool req_queue_init(req_queue_t * p, u32 id)
{
    if(NULL == p)
    {
        DbgErr("%s:p NULL\n", __FUNCTION__);
        return FALSE;
    }
    os_list_init(&p->list);
    p->id = id;
    return TRUE;
}

static void req_queue_mark_node_status(req_queue_t * p, e_req_result result)
{
    req_queue_loop_ctx_ops(p, node_mark_node_status, &result);
}

static bool req_queue_move_node(req_queue_t * dq, req_queue_t * sq)
{
    bool ret = FALSE;
    node_t *pnode = 0;

    if((NULL == dq) || (NULL == sq))
    {
        DbgErr("%s null\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }

    for(;;) 
    {
        pnode = node_list_get_one(&sq->list);
        if(NULL == pnode)
            break;
        node_list_head_put_one(&dq->list, pnode);
    }

exit:
    return ret;
}

bool req_queue_reverse_queue(req_queue_t * q)
{
    list_t tlist;
    bool ret = TRUE;
    u32 qsize = 0;
    node_t *pnode = 0;

    if(NULL == q)
    {
        DbgErr("%s null\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }

    os_list_init(&tlist);

    qsize = node_list_get_cnt(&q->list);

    for(;;)
    {
        pnode = node_list_get_one(&q->list);
        if(NULL == pnode)
            break;
        node_list_head_put_one(&tlist, pnode);
    }

    for(;;)
    {
        pnode = node_list_get_one(&tlist);
        if(NULL == pnode)
            break;
        node_list_put_one(&q->list, pnode);
    }

    if(qsize != node_list_get_cnt(&q->list))
    {
        DbgErr("%s:size no equal(%d-%d)\n", __FUNCTION__, qsize);
        ret = FALSE;
    }
exit:
    return ret;
}

static bool req_queue_move_order_node_at_head(req_queue_t * dq, req_queue_t * sq)
{
    bool ret = FALSE;
    node_t *pnode = 0;

    if((NULL == dq) || (NULL == sq))
    {
        DbgErr("%s null\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }

    ret = req_queue_reverse_queue(sq);
    if(FALSE == ret)
    {
        DbgErr("%s: reverse failed)\n", __FUNCTION__);
    }

    for(;;) 
    {
        pnode = node_list_get_one(&sq->list);
        if(NULL == pnode)
            break;
        node_list_head_put_one(&dq->list, pnode);
    }

exit:
    return ret;
}

static e_tq_state work_queue_get_state(req_queue_t * rq)
{
    return rq->state;
}

/*
1. only state machine API can change states, other only can get
*/
static bool work_queue_state_machine(req_queue_t * rq, e_tq_state_evt evt)
{
    bool ret = TRUE;
    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s (%d)%x %x\n", __FUNCTION__, rq->id, rq->state, evt);

    switch(evt)
    {
    case QUEUE_EVT_GET:
    {
        if(QUEUE_STATE_IDLE == rq->state) 
        {
            rq->state = QUEUE_STATE_BUILD;
        }
        else
        {
            DbgErr("queue state not idle\n");
            ret = FALSE;
            goto exit;
        }
    }
    break;
    case QUEUE_EVT_BUILD_OK:
    {
        if(QUEUE_STATE_BUILD == rq->state) 
        {
            rq->state = QUEUE_STATE_READY;
        }
        else
        {
            DbgErr("queue state not build\n");
            ret = FALSE;
            goto exit;
        }
    }
    break;
    case QUEUE_EVT_BUILD_FAILED:
    {
        if(QUEUE_STATE_BUILD == rq->state)
        {
            rq->state = QUEUE_STATE_IDLE;
        }
        else
        {
            DbgErr("queue state not build\n");
            ret = FALSE;
            goto exit;
        }
    }
    break;
    case QUEUE_EVT_ISSUE:
    {

        if(QUEUE_STATE_READY == rq->state) 
        {
            rq->state = QUEUE_STATE_WAIT_CPL;
        }
        else
        {
            DbgErr("queue state not ready\n");
            ret = FALSE;
            goto exit;
        }
    }
    break;
    case QUEUE_EVT_DONE:
    {

        if(QUEUE_STATE_WAIT_CPL == rq->state) 
        {
            rq->state = QUEUE_STATE_IDLE;
        }
        else
        {
            DbgErr("queue state not wait complete\n");
            ret = FALSE;
            goto exit;
        }
    }
    break;
    case QUEUE_EVT_FORCE_FAILED:
    {
        rq->state = QUEUE_STATE_WAIT_CPL;
    }
    break;
    case QUEUE_EVT_INIT:
    {
        rq->state = QUEUE_STATE_IDLE;
    }
    break;
    case QUEUE_EVT_ABORT:
    {
        if(QUEUE_STATE_READY == rq->state || QUEUE_STATE_WAIT_CPL == rq->state) 
        {
            rq->state = QUEUE_STATE_IDLE;
        }
        else
        {
            DbgErr("queue state not ready or wait complete\n");
            ret = FALSE;
            goto exit;
        }
    }
    break;
    default:
        DbgErr("%s state error %d\n", __FUNCTION__, rq->state);
    }
exit:

    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s (%d)%x %x\n", __FUNCTION__, rq->id, rq->state, evt);
    return ret;
}

/*

side effect: dma will change size by use length
*/
static bool work_queue_init_adma3_dma_res(req_queue_t * rq , dma_desc_buf_t* dma, u32 len)
{
    bool ret = FALSE;

    if(dma->len < len)
    {
        DbgErr("%s dma res len too small %x\n", __FUNCTION__, dma->len);
        ret = FALSE;
        goto exit;
    }

    rq->adma3_integrate_tbl = *dma;
    rq->adma3_integrate_tbl.len = len;
    resize_dma_buf(dma, len);
    DbgInfo(MODULE_TQ_DMA, FEATURE_DRIVER_INIT, NOT_TO_RAM, "adma3 integrate tb len %x pa(%x)\n", len, os_get_phy_addr32l(rq->adma3_integrate_tbl.pa));

exit:
    return ret;
}

typedef struct
{
    dma_desc_buf_t * desc_buf;
    u32 len;
} work_queue_init_adma3_arg;


static bool work_queue_init_adma3_res_cb(req_queue_t * rq, void * ctx)
{
    bool ret = FALSE;
    work_queue_init_adma3_arg * arg = ctx;
    dma_desc_buf_t* dma = arg->desc_buf;

    ret = work_queue_init_adma3_dma_res(rq, dma, arg->len);
    if(FALSE == ret)
        return FALSE;
    else
        return TRUE;
}

static bool work_queue_init_cb(req_queue_t * rq, void * ctx)
{
    tag_queue_t *tq = ctx;
    req_queue_init(rq, tq->queue_id_seed++);
    work_queue_state_machine(rq, QUEUE_EVT_INIT);
    return FALSE;
}

static bool work_queue_find_spec_state_queue_cb(req_queue_t * rq, void * ctx)
{
    e_tq_state * pstate = (e_tq_state *)ctx;
    if(NULL == ctx)
    {
        DbgErr("%s null ctx\n", ctx);
        return FALSE;
    }
    if(*pstate == work_queue_get_state(rq))
        return TRUE;
    else
        return FALSE;
}

static bool work_queue_reset_state_cb(req_queue_t * rq, void * ctx)
{
    work_queue_state_machine(rq, QUEUE_EVT_INIT);
    return FALSE;
}

typedef bool(*work_queue_ops_cb)(req_queue_t * rq, void * ctx);

static req_queue_t * tq_work_queue_find_ops(tag_queue_t * ptq, work_queue_ops_cb pred, void * ctx)
{
    req_queue_t * rq = NULL, *retq = NULL;
    u32 i = 0;
    for(i = 0; i < TQ_WORK_QUEUE_SIZE; i++)
    {
        rq = &ptq->work_queues[i];
        if(TRUE == pred(rq, ctx))
        {
            retq = rq;
            break;
        }
    }
    return retq;
}

static bool tq_work_queue_init_adma3_res(tag_queue_t * ptq, dma_desc_buf_t * desc_buf)
{
    bool ret = FALSE;

    work_queue_init_adma3_arg arg;

    DbgInfo(MODULE_TQ_FLOW, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if((NULL == ptq) || (NULL == desc_buf))
    {
        ret = FALSE;
        DbgErr("%s tq or dma NULL\n", __FUNCTION__);
        goto exit;
    }
    if((0 == desc_buf->va) || (0 == desc_buf->len))
    {
        ret = FALSE;
        DbgErr("%s dma va:%p len:%xh\n", __FUNCTION__, desc_buf->va, desc_buf->len);
        goto exit;
    }

    arg.desc_buf = desc_buf;
    arg.len = MAX_ADMA3_INTERGATE_TABLE_LEN_PER_QUEUE_PER_NODE * ptq->max_wq_req_size;
    if(NULL != tq_work_queue_find_ops(ptq, work_queue_init_adma3_res_cb, &arg))
    {
        DbgErr("%s amd3 wq init res failed\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }

    ret = TRUE;
exit:
    DbgInfo(MODULE_TQ_FLOW, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Exit %s ret:%d\n", __FUNCTION__, ret);
    return ret;
}


static bool dma_need_integrate_desc_buffer(u32 dma_mode)
{
    if((CFG_TRANS_MODE_ADMA3_SDMA_LIKE == dma_mode)	||
            (CFG_TRANS_MODE_ADMA3 == dma_mode)				||
            (CFG_TRANS_MODE_ADMA_MIX_SDMA_LIKE == dma_mode) ||
            (CFG_TRANS_MODE_ADMA_MIX == dma_mode))
        return TRUE;
    else
        return FALSE;
}

static bool tq_work_queue_init(tag_queue_t *tq, dma_desc_buf_t * desc_buf, u32 dma_mode)
{
    bool ret = TRUE;

    tq_work_queue_find_ops(tq, work_queue_init_cb, tq);

    if(TRUE  == dma_need_integrate_desc_buffer(dma_mode))
    {
        ret = tq_work_queue_init_adma3_res(tq, desc_buf);
        if(FALSE == ret)
            DbgErr("%s dma setup failed\n", __FUNCTION__);
    }
    return ret;
}

static bool tq_work_queue_reset_state(tag_queue_t *tq)
{
    bool ret = TRUE;

    tq_work_queue_find_ops(tq, work_queue_reset_state_cb, 0);

    return ret;
}

static void tq_work_queue_complete_cur_wq(bht_dev_ext_t * pdx)
{
    tag_queue_t * ptq = &pdx->tag_queue;
    req_queue_t * pwq = ptq->wq_cur;
    node_t *  pnode = 0;

    if(NULL == pwq)
    {
        DbgErr("%s wq cur is NULL\n", __FUNCTION__);
        goto exit;
    }

    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s tq have(%d)\n", __FUNCTION__, os_atomic_read(&ptq->req_cnt));

    if(QUEUE_STATE_WAIT_CPL != pwq->state)
    {
        DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "try to complete non-wait-cpl queue\n");
    }

    if(0 == os_atomic_read(& ptq->req_cnt))
    {
        DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "try to complete empty queue\n");
    }

    for(;;)
    {
        pnode = node_list_get_one(&pwq->list);

        if(NULL == pnode)
        {
            DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s tq have(%d)\n", __FUNCTION__, os_atomic_read(&ptq->req_cnt));
            goto exit;
        }

        if(os_atomic_read(&ptq->req_cnt))
            os_atomic_sub(&(ptq->req_cnt), 1);
        else
        {
            DbgErr("tq complete req but cnt 0\n");
        }
        node_notify_complete(pdx, pnode);

        node_mfree(ptq, pnode);
    }
exit:

    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s tq have(%d)\n", __FUNCTION__, os_atomic_read(&ptq->req_cnt));
}


static bool tq_work_queue_move_node_to_cur_wq_cb(req_queue_t * rq, void * ctx)
{
    tag_queue_t * tq = (tag_queue_t *)ctx;
    if(NULL == tq->wq_cur)
    {
        DbgErr("%s cur wq null\n", __FUNCTION__);
        goto exit;
    }
    if(tq->wq_cur != rq)
    {
        if(QUEUE_STATE_READY == work_queue_get_state(rq))
        {
            req_queue_move_node(tq->wq_cur, rq);
            work_queue_state_machine(rq, QUEUE_EVT_ABORT);
        }
    }
exit:
    return FALSE;
}

static void tq_work_queue_thread_io_done(void * p)
{
    tq_work_queue_complete_cur_wq(p);
}

static bool tq_work_queue_rollback_node_cb(req_queue_t * rq, void * ctx)
{
    tag_queue_t * tq = (tag_queue_t *)ctx;
    req_queue_move_node(&tq->req_queue, rq);
    return FALSE;//loop all
}

static void tq_work_queue_rollback_all_node(tag_queue_t * tq)
{
    tq_work_queue_find_ops(tq, tq_work_queue_rollback_node_cb, tq);

}

static void tq_all_queue_move_node_to_cur_wq(bht_dev_ext_t * pdx)
{
    tag_queue_t *ptq = &pdx->tag_queue;

    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(NULL == ptq->wq_cur)
    {
        DbgErr("%s wq cur is NULL\n", __FUNCTION__);
        goto exit;
    }

    req_queue_move_node(ptq->wq_cur, &ptq->req_queue);

    tq_work_queue_find_ops(ptq, tq_work_queue_move_node_to_cur_wq_cb, ptq);

exit:
    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}


static void tq_thread_failed_queue(bht_dev_ext_t * pdx, e_req_result req_status, bool queue_select_all)
{
    tag_queue_t *ptq = &pdx->tag_queue;

    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s sta:%d select:%d\n", __FUNCTION__, req_status, queue_select_all);
    //check cur wq
    if(NULL == ptq->wq_cur)
    {
        DbgErr("%s wq cur is NULL, so force assign a cur wq\n", __FUNCTION__);
        ptq->wq_cur = &ptq->work_queues[0];
    }
    if(TRUE == queue_select_all)
        tq_all_queue_move_node_to_cur_wq(pdx);

    req_queue_mark_node_status(ptq->wq_cur, req_status);

    work_queue_state_machine(ptq->wq_cur, QUEUE_EVT_FORCE_FAILED);

    if(0 != node_list_get_cnt(&ptq->wq_cur->list))
    {
        DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "%s %d\n", __FUNCTION__, ptq->req_cnt);

        thread_exec_high_prio_job(pdx, tq_work_queue_thread_io_done, pdx);
    }
    else
    {
        DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "%s empty %d\n", __FUNCTION__, ptq->req_cnt);
    }

    work_queue_state_machine(ptq->wq_cur, QUEUE_EVT_DONE);

    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}

bool tq_get_hardware_idle_state(tag_queue_t * ptq)
{
    return	(TRUE == ptq->hw_idle) ? TRUE : FALSE;
}

void tq_set_hardware_idle_state(tag_queue_t * ptq, bool idle)
{
    ptq->hw_idle = idle;
}

bool tq_wait_stratege(req_queue_t * q)
{
    return TRUE;
}


/*get a idle trans ctx for next build*/

static req_queue_t * tq_trans_ctx_get_spec_one(tag_queue_t * ptq, e_tq_state sta)
{
    req_queue_t * rq = NULL;
    rq = tq_work_queue_find_ops(ptq, work_queue_find_spec_state_queue_cb, &sta);

    return rq;
}

static req_queue_t * tq_trans_ctx_get_idle_one(tag_queue_t * ptq)
{
    req_queue_t * rq = NULL;
    rq = tq_trans_ctx_get_spec_one(ptq, QUEUE_STATE_IDLE);
    if(NULL != rq)
        work_queue_state_machine(rq, QUEUE_EVT_GET);
    return rq;
}

static req_queue_t * tq_trans_ctx_get_ready_one(tag_queue_t * ptq)
{
    req_queue_t * rq = NULL;
    rq = tq_trans_ctx_get_spec_one(ptq, QUEUE_STATE_READY);
    return rq;
}

static e_build_ctx_result tq_trans_ctx_build_only(bht_dev_ext_t * pdx, tag_queue_t * ptq, req_queue_t * build_queue)
{
    node_t * pnode = 0;
    u32 i = 0;
    e_build_ctx_result ret = TQ_BUILD_IO_ERROR;
    ptq->wq_build = build_queue; /* when build ctx maybe host transfer data for current queue */

    if(QUEUE_STATE_BUILD != work_queue_get_state(build_queue))
    {
        DbgErr("TQ queue state error\n");
        ret = TQ_BUILD_IO_ERROR;
        goto exit;
    }

    /* 1. init context one transfer. */
    if(ptq->ops.init_io)
    {
        if(FALSE == ptq->ops.init_io(pdx))
        {
            DbgErr("Tag Queue InitIo failed\n");
            ret = TQ_BUILD_IO_ERROR;
            goto exit;
        }
    }
    /* 2. build IOs context stage */


    for(i = 0; i < ptq->max_build_limit; i++)
    {
        /* 2.1 get one node from request queue list */
        pnode = node_list_get_one(&ptq->req_queue.list);
        if(NULL == pnode)
        {
            if(0 == i)
            {
                DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "no request in request queue\n");
                ret = TQ_BUILD_IO_EMPTY;//can't got any node, so exit.
                goto exit;
            }
            break;/* can't fetch anything more node, so goto issue stage. */
        }
        /* 2.2 build one IO context for the node
         *prebuild io
		 */
        if(ptq->ops.prebuild_io)
        {
            if(FALSE == ptq->ops.prebuild_io(pdx, pnode))
            {
                goto build_error_handle;
            }
        }
 
        if(ptq->ops.build_io)
        {

            if(FALSE == ptq->ops.build_io(pdx, pnode))
            {
                /*
                *   put	this node backto request queue.
                *   1.for ADMA2 merge case:no the continous SRB
                *   2.for ADMA3 maybe no enough buf resource,so must put it back
                */
build_error_handle:
                node_list_head_put_one(&ptq->req_queue.list, pnode);

                if(0 == node_list_get_cnt(&build_queue->list))
                {
                    DbgErr("Tag Queue transfer queue empty\n");
                    ret = TQ_BUILD_IO_ERROR;
                    goto exit;
                }
                break;
            }
        }
        node_list_put_one(&build_queue->list, pnode);

        /* 2.3 TQ policy need break.*/
        if(TRUE == tag_queue_policy_break(pdx))
        {
            DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "%s TQ policy break\n", __FUNCTION__);
            break;
        }
        /* hardware idle ? */
        if(TRUE == tq_get_hardware_idle_state(ptq))
        {
            DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "%s HW idle break\n", __FUNCTION__);
            break;
        }
    }
    ret = TQ_BUILD_IO_OK;
exit:
    return ret;
}

static e_build_ctx_result  tq_trans_ctx_build(bht_dev_ext_t * pdx, tag_queue_t * ptq, req_queue_t * build_queue)
{
    e_build_ctx_result  ret = TQ_BUILD_IO_ERROR;
    ret = tq_trans_ctx_build_only(pdx, ptq, build_queue);
    if(TQ_BUILD_IO_OK == ret)
        work_queue_state_machine(build_queue, QUEUE_EVT_BUILD_OK);
    else
    {
        work_queue_state_machine(build_queue, QUEUE_EVT_BUILD_FAILED);
    }
    return ret;
}

static bool tq_trans_ctx_rebuild(bht_dev_ext_t * pdx , tag_queue_t * tq)
{
    bool ret = FALSE;

    req_queue_move_order_node_at_head(&tq->req_queue, tq->wq_cur);
    work_queue_state_machine(tq->wq_cur, QUEUE_EVT_ABORT);

    tq->wq_cur = tq_trans_ctx_get_idle_one(tq);
    if(NULL == tq->wq_cur)
    {
        ret = FALSE;
        DbgErr("%s null wq_cur\n", __FUNCTION__);
        goto exit;
    }

    if(TQ_BUILD_IO_OK != tq_trans_ctx_build(pdx, tq, tq->wq_cur))
    {
        ret = FALSE; 
        DbgErr("%s build failed\n", __FUNCTION__);
        goto exit;
    }
    work_queue_state_machine(tq->wq_cur, QUEUE_EVT_ISSUE);
    ret = TRUE;
exit:
    return ret;
}

static bool tq_trans_ctx_rebuild_node_cb(node_t * pnode , void * ctx)
{
    bool ret = TRUE;
    bht_dev_ext_t * pdx = ctx;
    tag_queue_t * ptq = &pdx->tag_queue;

    if(ptq->ops.prebuild_io)
    {
        if(FALSE == ptq->ops.prebuild_io(pdx, pnode))
        {
            ret = FALSE;
            goto exit;
        }
    }

    if(ptq->ops.build_io)
    {

        if(FALSE == ptq->ops.build_io(pdx, pnode))
        {
            ret = FALSE;
            goto exit;
        }
    }
exit:
    DbgInfo(MODULE_TQ_FLOW	, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s %d\n", __FUNCTION__, ret);
    return ret;
}

static bool tq_trans_ctx_rebuild_each_node(bht_dev_ext_t * pdx , tag_queue_t * ptq, req_queue_t * build_queue)
{
    bool ret = TRUE;
    ptq->wq_build = build_queue;//

    if(ptq->ops.init_io)
    {
        if(FALSE == ptq->ops.init_io(pdx))
        {
            DbgErr("Tag Queue InitIo failed\n");
            ret = FALSE;
            goto exit;
        }
    }

    ret = req_queue_loop_ctx_ops(ptq->wq_cur, tq_trans_ctx_rebuild_node_cb, pdx);

    DbgInfo(MODULE_TQ_FLOW	, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s %d\n", __FUNCTION__, ret);

exit:
    return ret;
}

bool tq_dma_mode_switch(bht_dev_ext_t * pdx , tag_queue_t * tq)
{
    bool ret = FALSE;
    u32 target_dma_mode = os_atomic_read(&tq->target_dma_mode);

    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(target_dma_mode == tq->cur_dma_mode)
    {
        ret = TRUE;
        goto exit;
    }

    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, " %s switch(%d,%d)\n", __FUNCTION__, target_dma_mode, tq->cur_dma_mode);

    if(tq->ops.unload)
    {
        ret = tq->ops.unload(pdx);
        if(FALSE == ret)
        {
            DbgErr("%s unload failed\n", __FUNCTION__);
            ret = FALSE;
            goto exit;
        }
    }

    os_memset(&tq->ops, 0, sizeof(transfer_cb_t));
    switch(target_dma_mode)
    {
    case CFG_TRANS_MODE_ADMA3:
        tq_adma3_mode_init(&tq->ops);
        break;
    case CFG_TRANS_MODE_ADMA2:
        tq_adma2_inf_mode_init(&tq->ops);
        break;
    case CFG_TRANS_MODE_ADMA2_SDMA_LIKE:
        tq_adma2_inf_sdmalike_mode_init(&tq->ops);
        break;
    case CFG_TRANS_MODE_ADMA3_SDMA_LIKE:
        tq_adma3_sdmalike_mode_init(&tq->ops);
        break;
    case CFG_TRANS_MODE_ADMA2_ONLY:
        host_transfer_init(&pdx->host, FALSE, TRUE);
        tq_adma2_mode_init(&tq->ops);
        break;
    case CFG_TRANS_MODE_ADMA2_ONLY_SDMA_LIKE:
        tq_adma2_sdmalike_mode_init(&tq->ops);
        break;
    default:
        DbgErr("error dma mode\n");
    }
    tq->cur_dma_mode = target_dma_mode;
    tq_trans_ctx_rebuild(pdx, tq);

    ret = TRUE;
exit:
    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return ret;
}

static bool tq_dma_support_mix_mode(u32 dma_mode)
{

    if((CFG_TRANS_MODE_ADMA_MIX ==  dma_mode)	||
            (CFG_TRANS_MODE_ADMA_MIX_SDMA_LIKE == dma_mode))
        return TRUE;
    else
        return FALSE;
}

u32 tq_issue_post_cb(void * p)
{
    bht_dev_ext_t * pdx = p;
    tag_queue_t * ptq = &pdx->tag_queue;
    req_queue_t *  build_queue = NULL;
    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    //
    tq_wait_stratege(ptq->wq_cur);

    if(NULL == tq_trans_ctx_get_ready_one(ptq))
    {
        build_queue = tq_trans_ctx_get_idle_one(ptq);
        if(NULL != build_queue)
        {
            if(ptq->wq_cur == build_queue)
            {
                DbgErr("%s wq_cur == build_queue\n", __FUNCTION__);
                goto exit;

            }
            if(TQ_BUILD_IO_OK != tq_trans_ctx_build(pdx, ptq, build_queue))
            {
                DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "not build trans ctx\n");
            }
            else
            {
                DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "build trans ctx ok\n");
            }
        }
    }
exit:
    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return 0;
}

e_req_result	tag_queue_rw_data_issue_stage(bht_dev_ext_t * pdx, tag_queue_t * ptq , sd_card_t * card, host_cmd_req_t *irq)
{
    int retry = TQ_MAX_RECOVERY_ERROR_RETRY_TIMES;
    sd_command_t * sd_cmd = 0;
    e_req_result ret = REQ_RESULT_OK;
    bool card_poweroff_flg = TRUE;

    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(NULL == ptq->wq_cur)
    {
        ret = REQ_RESULT_ABORT;
        DbgErr("%s wq cur is NULL, so exit\n", __FUNCTION__);
        goto exit;
    }

    work_queue_state_machine(ptq->wq_cur, QUEUE_EVT_ISSUE);

    os_set_dev_busy(pdx);
    card_poweroff_flg = card_is_poweroff(&pdx->card);
    ret = thread_wakeup_card(pdx);
    if(ret != REQ_RESULT_OK)
    {
        DbgErr("Tag Queue wakeup card failed\n");
        tq_thread_failed_queue(pdx, REQ_RESULT_ACCESS_ERR, TRUE);
        ret = REQ_RESULT_ACCESS_ERR;
        goto exit;
    }

    if(TRUE == card_poweroff_flg)
    {
        /*for ADMA3 case, if card poweroff, adma3 dma ctx may invalid,
        a) card init may degrade from uhs2 to uhs1.
        b) card power, the cmd descriptor may also build wrong.
        */
        if(ptq->ops.poweroff_need_rebuild)
        {
            if(TRUE == ptq->ops.poweroff_need_rebuild(pdx))
            {
                if(FALSE == tq_trans_ctx_rebuild_each_node(pdx, ptq, ptq->wq_cur)) 
                {
                    DbgErr("Tag Queue rebuild failed\n");
                    ret = REQ_RESULT_ACCESS_ERR;
                    tq_thread_failed_queue(pdx, REQ_RESULT_ACCESS_ERR, TRUE);
                    goto exit;
                }
            }
        }
    }

    if(func_thermal_control(card) == FALSE)
    {
        if(card_recovery_flow(card,  NULL) == FALSE)
        {
            DbgErr("%s thremal control recover failed\n", __FUNCTION__);
            tq_thread_failed_queue(pdx, REQ_RESULT_ACCESS_ERR, TRUE); // can't handle anything
            ret = REQ_RESULT_ACCESS_ERR;
            goto exit;
        }
    }

    if(TRUE == tq_dma_support_mix_mode(pdx->cfg->host_item.transfer_mode_item.dma_mode_setting.dma_mode))
    {
        ret = tq_dma_mode_switch(pdx, ptq);
        if(FALSE == ret)
        {
            goto error_handle;
        }
    }
tq_trans_again:
    if(os_thread_is_freeze(pdx) || card->card_type == CARD_ERROR)
    {
        tq_thread_failed_queue(pdx, REQ_RESULT_ABORT, TRUE);
        ret = REQ_RESULT_ABORT;
        DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "%s card err or thread freeze\n", __FUNCTION__);
        goto final;
    }

    if(card->info.scr.sd_spec <= SCR_SPEC_VER_1)
    {
        /* For SD1.1/SD1.0 card, need add delay between two read/write command when using infinite transfer mode */
        os_udelay(100);
    }
	
    tq_set_hardware_idle_state(&pdx->tag_queue, FALSE);//hardware idle not sync with queue status
    retry--;
    if(FALSE == ptq->ops.issue_transfer(pdx))
    {        
error_handle:
        DbgErr("Error Recovery for ReadWrite\n");
        sd_cmd = irq->private;
        ret = card_recovery_flow(card, sd_cmd);
        if(REQ_RESULT_OK == ret)
        {
            if(retry > 0)
            {
                DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "%s TQ retry %d\n", __FUNCTION__, retry);
                if(FALSE == tq_trans_ctx_rebuild_each_node(pdx, ptq, ptq->wq_cur)) 
                {
                    DbgErr("Tag Queue rebuild failed\n");
                    ret = REQ_RESULT_ACCESS_ERR;
                    tq_thread_failed_queue(pdx, REQ_RESULT_ACCESS_ERR, TRUE);
                    goto exit;
                }
                else
                    goto tq_trans_again;
            }
            else
            {
                DbgErr("Tag Queue Error Recovery retry exceed\n");
                tq_thread_failed_queue(pdx, REQ_RESULT_ACCESS_ERR, FALSE);
                ret = REQ_RESULT_ACCESS_ERR;
                goto exit;
            }
        }
        else
        {
            DbgErr("Tag Queue Error card Recovery failed\n");
            tq_thread_failed_queue(pdx, ret, TRUE);
            goto exit;
        }
    }
    tq_set_hardware_idle_state(&pdx->tag_queue, TRUE);
    work_queue_state_machine(ptq->wq_cur, QUEUE_EVT_DONE);

exit:
    os_set_dev_idle(pdx);
final:

    if(QUEUE_STATE_IDLE != ptq->wq_cur->state)
    {
        DbgErr("%s cur_wq state is not idle\n", __FUNCTION__);
    }
    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s ret=%x\n", __FUNCTION__, ret);
    return ret;
}

bool tq_work_queue_state_recovery(tag_queue_t * tq)
{
    bool ret = FALSE;
    /* roll back all IOs to request queue, then reset TQ wq,
    * 1. rollback all IOs to request queue
	*/
    tq_work_queue_rollback_all_node(tq);
    tq_work_queue_reset_state(tq);
    return ret;
}

e_req_result tag_queue_rw_data(bht_dev_ext_t * pdx)
{
    tag_queue_t * ptq = 0;
    host_cmd_req_t *irq = 0;
    e_req_result ret = REQ_RESULT_OK;
    sd_card_t * card = 0;

    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(NULL == pdx)
    {
        DbgErr("%s:pdx NULL\n", __FUNCTION__);
        ret = REQ_RESULT_ABORT;
        goto exit;
    }

    ptq = &pdx->tag_queue;
    irq = &ptq->cmd_req;
    card = &pdx->card;

    if(TAG_QUEUE_INIT_MAGIC_NUMBER != ptq->init_magic_number)
    {
        DbgErr("%s TQ no init ok\n", __FUNCTION__);
        tq_thread_failed_queue(pdx, REQ_RESULT_ABORT, TRUE); // can't handle anything
        ret = REQ_RESULT_ABORT;
        goto exit;
    }

    if(NULL == ptq->ops.issue_transfer)
    {
        DbgErr("%s TQ no issue cb\n", __FUNCTION__);
        tq_thread_failed_queue(pdx, REQ_RESULT_ABORT, TRUE);
        ret = REQ_RESULT_ABORT;
        goto exit;
    }

    while(1)
    {
        if(card->card_chg || card->card_present == FALSE)
        {
            DbgErr("Tag Queue card not ready failed\n");
            tq_thread_failed_queue(pdx, REQ_RESULT_NO_CARD, TRUE); // can't handle anything
            ret = REQ_RESULT_NO_CARD;
            goto exit;
        }
        
        ptq->wq_cur = tq_trans_ctx_get_ready_one(ptq);
        if(NULL == ptq->wq_cur)
        {
            ptq->wq_cur = tq_trans_ctx_get_idle_one(ptq);
            if(NULL == ptq->wq_cur)
            {
                DbgErr("%s fatal error,failed to get free trans ctx\n", __FUNCTION__); 
                tq_work_queue_state_recovery(ptq);
                ptq->wq_cur = tq_trans_ctx_get_idle_one(ptq);

                if(NULL == ptq->wq_cur)
                {
                    DbgErr("%s recovery but still get null cur wq\n", __FUNCTION__);
                    tq_thread_failed_queue(pdx, REQ_RESULT_ACCESS_ERR, TRUE);
                    ret = REQ_RESULT_ACCESS_ERR;
                    goto exit;
                }
            }

            {
                e_build_ctx_result build_ret = tq_trans_ctx_build(pdx, ptq, ptq->wq_cur);
                switch(build_ret)
                {
                case TQ_BUILD_IO_ERROR:
                {
                    tq_thread_failed_queue(pdx, REQ_RESULT_ACCESS_ERR, TRUE); /* can't handle anything */
                    ret = REQ_RESULT_ACCESS_ERR; /* empty request queue or build failed */
                    goto exit;
                }
                break;
                case TQ_BUILD_IO_OK:
                    break;
                case TQ_BUILD_IO_EMPTY:
                    ret = REQ_RESULT_OK;
                    goto exit;
                    break;
                default:
                    DbgErr("%s build state error\n");
                }
            }

        }

        ret = tag_queue_rw_data_issue_stage(pdx, ptq, card, irq);
        if(REQ_RESULT_OK != ret)
        {
            DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s ret=%x\n", __FUNCTION__, ret);
            goto exit;
        }
    }
    ret = REQ_RESULT_OK;
exit:
    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s %d\n", __FUNCTION__, ret);
    return ret;
}

e_req_result tq_add_request(bht_dev_ext_t * pdx, srb_ext_t * srb_ext, sd_card_t * card)
{
    tag_queue_t *tq = 0;
    node_t * pnode = 0;
    e_req_result ret = 0;

    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(NULL == pdx)
    {
        ret = REQ_RESULT_ABORT;
        DbgErr("%s null pdx\n", __FUNCTION__);
        goto exit;
    }

    tq = &pdx->tag_queue;

    if(TAG_QUEUE_INIT_MAGIC_NUMBER != tq->init_magic_number)
    {
        DbgErr("%s TQ no init\n", __FUNCTION__);
        ret = REQ_RESULT_ABORT;
        goto exit;
    }

    if((int)os_atomic_read(&tq->req_cnt) < ((int)tq->max_wq_req_size))
    {
        pnode = node_malloc(tq);
        if(NULL == pnode)
        {
            DbgErr("%s node malloc failed\n", __FUNCTION__);
            ret = REQ_RESULT_QUEUE_BUSY;
            goto exit;
        }

        pnode->psrb_ext = srb_ext;

        pnode->card = card;

        os_atomic_add(&(tq->req_cnt), 1);
        DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "%s,tq cnt:%x\n", __FUNCTION__, os_atomic_read(&tq->req_cnt));
        node_list_put_one(&(tq->req_queue.list), pnode);

        os_set_event(&pdx->os, EVENT_TAG_IO);
        //
        if(TRUE == tq_dma_support_mix_mode(pdx->cfg->host_item.transfer_mode_item.dma_mode_setting.dma_mode))
        {
            tq_dma_decision_policy(tq, card, &srb_ext->req);
        }
        //
        ret = REQ_RESULT_PENDING;
        goto exit;
    }
    else
    {
        ret = REQ_RESULT_QUEUE_BUSY; 
        goto exit;
    }
exit:
    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s,ret=%x\n", __FUNCTION__, ret);
    return ret;
}

bool tq_is_empty(bht_dev_ext_t * pdx)
{
    tag_queue_t *tq = 0;
    bool ret = TRUE;
    if(NULL == pdx)
    {
        DbgErr("%s pdx null\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }
    //
    tq = &pdx->tag_queue;

    if(TAG_QUEUE_INIT_MAGIC_NUMBER != tq->init_magic_number)
    {
        DbgErr("%s TQ no init\n", __FUNCTION__);
        ret = TRUE;
        goto exit;
    }

    if(os_atomic_read(&tq->req_cnt))
    {
        ret = FALSE;
    }
exit:
    return ret;
}

bool tag_queue_dma_size_init(bht_dev_ext_t * pdx , u32 buf_size)
{
    u32 max_req_numb = 0;
    tag_queue_t *tq = &pdx->tag_queue;
    u32 dma_mode = 0;
    u32 cnt = 0;
    u32 infinite_mode_enable = 0;
    bool sdma_like_mode = FALSE;
    u32 node_size = 0;
    bool ret = FALSE;

    DbgInfo(MODULE_TQ_FLOW, FEATURE_DRIVER_INIT	, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    max_req_numb = pdx->cfg->host_item.transfer_mode_item.tag_queue_capability.max_srb;
    dma_mode = pdx->cfg->host_item.transfer_mode_item.dma_mode_setting.dma_mode;
    infinite_mode_enable = pdx->cfg->host_item.transfer_mode_item.infinite_transfer_mode.enable_inf;

    max_req_numb += TQ_RESERVED_NODE_SIZE;

    if(0 == max_req_numb)
    {
        tq->max_wq_req_size = 1;
    }
    else
    {
        if(max_req_numb > MAX_WORK_QUEUE_SIZE)
            max_req_numb = MAX_WORK_QUEUE_SIZE;
        tq->max_wq_req_size = max_req_numb;
    }

    if(TRUE == cfg_dma_need_sdma_like_buffer(dma_mode))
    {
        /* try get max for sdma-like mode first, if can't support at least two for sdma-like mode , then degrade to non-sdma-like mode */
        if(buf_size >= (2 * MAX_SDMA_LIKE_MODE_NODE_BUF_SIZE))
            sdma_like_mode = TRUE;
        else
        {
            sdma_like_mode = FALSE;
            DbgErr("TQ degrade sdma-like mode to non-sdma-like mode\n");
            if(CFG_TRANS_MODE_ADMA2_SDMA_LIKE == dma_mode)
                cfg_dma_mode_dec(pdx->cfg, CFG_TRANS_MODE_ADMA2);
            if(CFG_TRANS_MODE_ADMA3_SDMA_LIKE == dma_mode)
                cfg_dma_mode_dec(pdx->cfg, CFG_TRANS_MODE_ADMA3);
            if(CFG_TRANS_MODE_ADMA_MIX_SDMA_LIKE == dma_mode)
                cfg_dma_mode_dec(pdx->cfg, CFG_TRANS_MODE_ADMA_MIX);
            if(dma_mode == CFG_TRANS_MODE_SDMA)
            {
                DbgErr("SDMA mode degrade adma2 mode\n");
                cfg_dma_mode_dec(pdx->cfg, CFG_TRANS_MODE_ADMA2);
            }
        }
    }

    if(TRUE == sdma_like_mode)
        node_size = MAX_SDMA_LIKE_MODE_NODE_BUF_SIZE;
    else
        node_size = MAX_NODE_BUF_SIZE;

    cnt = buf_size  / (node_size);

    if(tq->max_wq_req_size >= cnt)
    {
        tq->max_wq_req_size = cnt;
    }

    /* if infinite mode enable, however only cfg one node.  it can't work for link table. */
    if(infinite_mode_enable)
    {
        if(1 >= tq->max_wq_req_size)
        {
            DbgErr("infinite mode can't work when only one node.force TQ stall\n");
            tq->max_wq_req_size = 0;
        }
    }

    if(0 == tq->max_wq_req_size)
    {
        DbgErr("TQ failed to get any dma buffer for only one desc\n");
        ret = FALSE;
    }
    else
        ret = TRUE;

    DbgInfo(MODULE_TQ_FLOW, FEATURE_DRIVER_INIT	, NOT_TO_RAM, "Exit %s max_req:%d dma_mode:%d\n", __FUNCTION__,
            tq->max_wq_req_size, dma_mode);
    return ret;

}

u32 tag_queue_isr(void * p, cmd_err_t * err)
{
    bht_dev_ext_t * pdx = p;
    tag_queue_t * tq = &pdx->tag_queue;
    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s (%s)\n", __FUNCTION__, err->error_code ? "err" : "ok");

    tq_set_hardware_idle_state(&pdx->tag_queue, TRUE);
    if(err->error_code)
    {
        /* just update transfer queue requests to ERROR, wait for thread handle later.(retry or other) */
        req_queue_mark_node_status(tq->wq_cur, REQ_RESULT_ACCESS_ERR);
    }
    else
    {
        /* complete these request now, mark ok first(for error recovery successful case) */
        req_queue_mark_node_status(tq->wq_cur, REQ_RESULT_OK);
        tq_work_queue_complete_cur_wq(pdx);
    }
    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return TRUE;
}

void tag_queue_abort(bht_dev_ext_t * pdx, e_req_result result)
{
    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s req_result:%x\n", __FUNCTION__, result);

    if(NULL == pdx)
    {
        DbgErr("%s pdx null\n", __FUNCTION__);
        goto exit;
    }
	
    if(TAG_QUEUE_INIT_MAGIC_NUMBER != pdx->tag_queue.init_magic_number)
    {
        DbgErr("TQ no init\n");
        goto exit;
    }

    tq_thread_failed_queue(pdx, result, TRUE);
exit:
    DbgInfo(MODULE_TQ_FLOW, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}

bool tag_queue_init(bht_dev_ext_t * pdx)
{
    tag_queue_t *tq = 0;
    dma_desc_buf_t dma_res = {0};
    bool ret = FALSE, sdma_mode = FALSE;
    u32 dma_mode = 0;
    u32 merge_enable = 0;

    DbgInfo(MODULE_TQ_FLOW, FEATURE_DRIVER_INIT	, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(NULL == pdx)
    {
        DbgErr("%s pdx null\n", __FUNCTION__);
        goto exit;
    }

    os_memset(&(pdx->tag_queue), 0, sizeof(tag_queue_t));

    tag_queue_dma_size_init(pdx, pdx->dma_buff.len);

    dma_mode = pdx->cfg->host_item.transfer_mode_item.dma_mode_setting.dma_mode;
    merge_enable = pdx->cfg->host_item.transfer_mode_item.tag_queue_capability.enable_srb_merge;
    tq = &pdx->tag_queue;

    dma_res = pdx->dma_buff;
    if(0 == dma_res.len || NULL == dma_res.va)
    {
        DbgErr("%s dma_res null\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }

    if(0 == tq->max_wq_req_size)
    {
        DbgErr("%s req size =0\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }
   
    os_atomic_set(&tq->req_cnt, 0);
    req_queue_init(&tq->req_queue, tq->queue_id_seed++);
    tq->wq_cur = NULL;
    tq->tran_cpl = &tq->cmd_req.done; /* bind completion */
    /* init node memory pool , this call must call befor tq_setup_dma_res() for use DMA resource */
    if(TRUE == cfg_dma_need_sdma_like_buffer(dma_mode))
        sdma_mode = TRUE;
    else
        sdma_mode = FALSE;
    if(FALSE == node_pool_init(tq, &dma_res, sdma_mode))
    {
        DbgErr("%s node pool failed\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }

    if(FALSE == tq_work_queue_init(tq, &dma_res, dma_mode))
    {
        ret = FALSE;
        goto exit;
    }

    /* transfer cbs
    * 0: SDMA, 1: ADMA2, 2: ADMA3, 3: ADMA2_SDMA_Like, 4: ADMA3_SDMA_Like, 0xF: PIO, other: Reserved
	*/
    switch(dma_mode)
    {
    case CFG_TRANS_MODE_SDMA:
        tq_sdma_mode_init(&tq->ops);
        break;
    case CFG_TRANS_MODE_ADMA2:
        tq_adma2_inf_mode_init(&tq->ops);
        break;
    case CFG_TRANS_MODE_ADMA3:
        tq_adma3_mode_init(&tq->ops);
        break;
    case CFG_TRANS_MODE_ADMA2_SDMA_LIKE:
        tq_adma2_inf_sdmalike_mode_init(&tq->ops);
        break;
    case CFG_TRANS_MODE_ADMA3_SDMA_LIKE:
        tq_adma3_sdmalike_mode_init(&tq->ops);
        break;
    case CFG_TRANS_MODE_ADMA_MIX:
        tq_adma2_inf_mode_init(&tq->ops);
        break;
    case CFG_TRANS_MODE_ADMA_MIX_SDMA_LIKE:
        tq_adma2_inf_sdmalike_mode_init(&tq->ops);
        break;
    case CFG_TRANS_MODE_ADMA2_ONLY:
        tq_adma2_mode_init(&tq->ops);
        break;
    case CFG_TRANS_MODE_ADMA2_ONLY_SDMA_LIKE:
        tq_adma2_sdmalike_mode_init(&tq->ops);
        break;
    default:
        /* ADMA2,no support PIO mode in tag queue now. */
        DbgErr("%s dma_mode(%d) invliad,so use default mode\n", __FUNCTION__, dma_mode);
        tq_adma2_mode_init(&tq->ops);
        break;
    }
    tq->cur_dma_mode = dma_mode;
    os_atomic_set(&(tq->target_dma_mode), dma_mode);
    tq->cfg_dma_mode = dma_mode;
    tq_dma_decision_init(&tq->decision, pdx->host.chip_type, 4, 2, 0);
    /* signature code for init done (TQ internal use) */
    tq->init_magic_number = TAG_QUEUE_INIT_MAGIC_NUMBER;

    DbgInfo(MODULE_TQ_FLOW, FEATURE_DRIVER_INIT, NOT_TO_RAM, "%s max req total support:%d\n", __FUNCTION__, tq->max_wq_req_size);
    if(tq->max_wq_req_size > 0)
        tq->max_wq_req_size -= TQ_RESERVED_NODE_SIZE;
    DbgInfo(MODULE_TQ_FLOW, FEATURE_DRIVER_INIT, NOT_TO_RAM, "%s max req use:%d\n", __FUNCTION__, tq->max_wq_req_size);
    //
#if (TQ_WORK_QUEUE_SIZE>=2)

#define MIN_PINGPONG_BUILD_FUNCTION_SIZE 4
#define MAX_PINGPONG_BUILD_FUNCTION_SIZE 16

    if(tq->max_wq_req_size >= MIN_PINGPONG_BUILD_FUNCTION_SIZE)
    {
        tq->max_build_limit = tq->max_wq_req_size;
        tq->max_build_limit =  tq->max_build_limit / 2;
        if(tq->max_build_limit >= MAX_PINGPONG_BUILD_FUNCTION_SIZE)
        {
            tq->max_build_limit = MAX_PINGPONG_BUILD_FUNCTION_SIZE;
        }
        DbgInfo(MODULE_TQ_FLOW, FEATURE_DRIVER_INIT, NOT_TO_RAM, "max build limit=%d\n", tq->max_build_limit);
    }
    else
        tq->max_build_limit = tq->max_wq_req_size;
#else
    tq->max_build_limit = tq->max_wq_req_size;
#endif

     ret = TRUE;
exit:
    DbgInfo(MODULE_TQ_FLOW, FEATURE_DRIVER_INIT	, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return ret;
}





