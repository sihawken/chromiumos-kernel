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

static bool tq_adma2_sdmalike_prebuild_io(void * p, node_t * node)
{
    srb_ext_t * pext = node_2_srb_ext(node);
    request_t * req = &pext->req;
    dma_desc_buf_t *pdma = 0;
    bool ret = TRUE;

    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    pdma = &node->data_tbl;

    node->sdma_like = 1;

    if(FALSE == gen_sdma_like_sgl(req, pdma))
    {
        DbgErr("%s sdma like sgl failed\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }

    ret = tq_adma2_prebuild_io(p, node);
exit:
    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return ret;
}

static bool tq_adma2_sdmalike_copy(void * p, node_t * node)
{
    srb_ext_t * pext = node_2_srb_ext(node);
    request_t * req = &pext->req;

    if(DATA_DIR_OUT == req->data_dir)
    {
        os_memcpy(node->data_tbl.va, req->srb_buff, req->tag_req_t.sec_cnt * SD_BLOCK_LEN);
    }
    return TRUE;
}

static bool tq_adma2_sdmalike_build_io(void * p, node_t * node)
{
    tq_adma2_sdmalike_copy(p, node);
    return tq_adma2_build_io(p, node);
}

bool tq_adma2_sdmalike_mode_init(transfer_cb_t * ops)
{
    DbgInfo(MODULE_TQ_DMA, FEATURE_DRIVER_INIT	, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    os_memset(ops, 0, sizeof(transfer_cb_t));
    tq_adma2_mode_init(ops);
    ops->build_io = tq_adma2_sdmalike_build_io;
    ops->prebuild_io = tq_adma2_sdmalike_prebuild_io;
    DbgInfo(MODULE_TQ_DMA, FEATURE_DRIVER_INIT	, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return TRUE;
}

static bool tq_adma2_inf_sdmalike_build_io(void * p, node_t * node)
{
    tq_adma2_sdmalike_copy(p, node);

    return tq_adma2_inf_build_io(p, node);
}

bool tq_adma2_inf_sdmalike_mode_init(transfer_cb_t * ops)
{
    DbgInfo(MODULE_TQ_DMA, FEATURE_DRIVER_INIT	, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    os_memset(ops, 0, sizeof(transfer_cb_t));
    tq_adma2_sdmalike_mode_init(ops);
    ops->build_io = tq_adma2_inf_sdmalike_build_io;
    ops->issue_transfer = tq_adma2_inf_send_command;
    ops->unload = tq_adma2_inf_unload;
    DbgInfo(MODULE_TQ_DMA, FEATURE_DRIVER_INIT	, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return TRUE;
}

static bool tq_adma3_sdmalike_prebuild_io(void * p, node_t * node)
{
    srb_ext_t * pext = node_2_srb_ext(node);
    request_t * req = &pext->req;
    dma_desc_buf_t *pdma = 0;
    bool ret = TRUE;

    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    pdma = &node->data_tbl;

    node->sdma_like = 1;

    if(FALSE == gen_sdma_like_sgl(req, pdma))
    {
        DbgErr("%s sdma like sgl failed\n", __FUNCTION__);
        ret = FALSE;
        goto exit;
    }

    ret = tq_adma3_prebuild_io(p, node);
exit:
    DbgInfo(MODULE_TQ_DMA, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s ret=%x\n", __FUNCTION__, ret);
    return ret;
}

static bool tq_adma3_sdmalike_build_io(void * p, node_t * node)
{
    if(FALSE == tq_adma3_sdmalike_prebuild_io(p, node))
        return FALSE;
    tq_adma2_sdmalike_copy(p, node);
    return tq_adma3_build_io(p, node);
}

bool tq_adma3_sdmalike_mode_init(transfer_cb_t * ops)
{
    DbgInfo(MODULE_TQ_DMA, FEATURE_DRIVER_INIT	, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    os_memset(ops, 0, sizeof(transfer_cb_t));
    tq_adma3_mode_init(ops);
    ops->build_io = tq_adma3_sdmalike_build_io;
    ops->prebuild_io = NULL;
    DbgInfo(MODULE_TQ_DMA, FEATURE_DRIVER_INIT	, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return TRUE;
}

