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
* 	File Name: ReqMng.c
* 
* 	Abstract: This File is used to manage interface for OSEntry layer
* 
* 
* 
*/

#include "../include/basic.h"
#include "../include/reqapi.h"
#include "../include/tqapi.h"
#include "../include/transhapi.h"
#include "../include/debug.h"
#include "../include/hostapi.h"
#include "../include/cardapi.h"
#include "../include/funcapi.h"
#include "funcapi.h"
#include "../include/cmdhandler.h"
#include "../include/hostvenapi.h"

s32 req_global_init(bht_dev_ext_t * pdx)
{

    DbgInfo(MODULE_REQ_MNG, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    pdx->card.host = &(pdx->host);

    host_vendor_feature_init(&(pdx->host));

    host_init_capbility(&(pdx->host));

    os_layer_init(pdx, &pdx->os);

    card_stuct_init(pdx);

    os_memset(&pdx->pre_card, 0, sizeof(pre_card_info_t));

    pdx->pre_card.s3s4_resume_for_card_init = FALSE;

    pdx->auto_timer.s3reusme_cardchg_issuefix_en = FALSE;
    pdx->auto_timer.s3reusme_timer_expect_cnt = 0;
    pdx->auto_timer.s3reusme_timer_actual_cnt = 0;

    func_autotimer_init(pdx);


    dma_api_io_init(pdx, &pdx->dma_buff);

    if(pdx->dump_mode == FALSE)  
        tag_queue_init(pdx);

    os_memset(&pdx->scsi, 0, sizeof(scsi_mng_t));

    pdx->soft_irq.enable = 0;
    pdx->p_srb_ext = NULL;

    if(pdx->dump_mode == FALSE)  
        os_create_thread(&pdx->os.thread, pdx, thread_main);

    host_init(&(pdx->host));
    thermal_init(pdx);
    pdx->signature = BHT_PDX_SIGNATURE;

    pm_init(pdx);

    if(hostven_chk_card_present(&pdx->host))
    {
        hostven_main_power_ctrl(&pdx->host, TRUE);
        pdx->card.card_present = TRUE;
    }
    else
    {
        SetSlowLTRNoRequire(&pdx->host);
        hostven_main_power_ctrl(&pdx->host, FALSE);
    }

    testcase_init(pdx);

    DbgInfo(MODULE_REQ_MNG, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);

    return 0;
}


/*
*	This function is used context:
*	(1) In Thread
*	(2) (Card and Tagqueue is not working)
*	(3) No other SRB will coming down
*/
void req_global_reinit(bht_dev_ext_t * pdx)
{

    DbgInfo(MODULE_REQ_MNG, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    host_vendor_feature_init(&(pdx->host));

    host_init_capbility(&(pdx->host));

    card_stuct_uinit(&pdx->card);

    func_autotimer_init(pdx);

    tag_queue_init(pdx);

    thermal_init(pdx);

    if(hostven_chk_card_present(&pdx->host))
    {
        hostven_main_power_ctrl(&pdx->host, TRUE);
        pdx->card.card_present = TRUE;
    }

    DbgInfo(MODULE_REQ_MNG, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}


/*
* Fuction Name: req_cancel_all_io
* Abstract: This Function is used to cancel all not handled io
*
* Input:
*	bht_dev_ext_t * pdx
*
*/

void req_cancel_all_io(bht_dev_ext_t * pdx)
{
    DbgInfo(MODULE_REQ_MNG, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(pdx->dump_mode)
        goto exit;
    if(pdx->p_srb_ext != NULL)  
    {
        if(pdx->p_srb_ext->req.srb_done_cb)
            pdx->p_srb_ext->req.srb_done_cb(pdx, pdx->p_srb_ext);
    }
    else
    {
        tag_queue_abort(pdx, REQ_RESULT_ABORT); 
    }
exit:
    DbgInfo(MODULE_REQ_MNG, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);

}

s32 req_global_uninit(bht_dev_ext_t * pdx)
{
    DbgInfo(MODULE_REQ_MNG, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    func_autotimer_cancel(pdx);
    thermal_uninit(pdx);
    host_uninit(&pdx->host, TRUE);

    req_cancel_all_io(pdx);

    os_layer_uinit(pdx, &pdx->os);
    DbgInfo(MODULE_REQ_MNG, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return 0;
}


static bool scsi_check_card_ready(bht_dev_ext_t * pdx,  sd_card_t * card)
{
    bool result = FALSE;

    if(pdx->scsi.scsi_eject)
        goto exit;

    /* if card not preset, return failed	    */
    if(card->card_type == CARD_ERROR || card->card_type == CARD_NONE)
        goto exit;

    if(card->card_present == FALSE || card->initialized_once == FALSE || card->card_chg)
        goto exit;

    if(card->locked)
        goto exit;

    result = TRUE;
exit:
    return result;
}

/*
* Fuction Name: req_gen_io_add
* Abstract: This Function is used to add srb request to General IO
*
* Input:
*	bht_dev_ext_t * pdx
*	srb_ext_t * srb_ext: caller need to fill request_t req;
*
* Return value:
*
*	e_req_result: the result of this command, scsi layer use this value to determine scsi cmd status
*/

e_req_result req_gen_io_add(bht_dev_ext_t * pdx, srb_ext_t * srb_ext)
{
    e_req_result result = REQ_RESULT_QUEUE_BUSY;
    DbgInfo(MODULE_REQ_MNG, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);


    /* If currently working at general IO, we can't start tag queue io*/
    if(pdx->p_srb_ext != NULL)
        if(pdx->p_srb_ext->req.type == REQ_TYPE_GEN_IO)
            goto exit;

    /* check whether the taq queue is empty	*/
    if(tq_is_empty(pdx) == FALSE)
    {
        result = REQ_RESULT_PENDING;
        srb_ext->req.type = REQ_TYPE_GEN_IO;
        srb_ext->req.result = REQ_RESULT_PENDING;
        pdx->p_srb_ext_bak = srb_ext;
        goto exit;
    }

    result = REQ_RESULT_PENDING;
    srb_ext->req.type = REQ_TYPE_GEN_IO;
    srb_ext->req.result = REQ_RESULT_PENDING;
    pdx->p_srb_ext = srb_ext;
    func_autotimer_stop(pdx);
    os_set_event(&pdx->os,  EVENT_GEN_IO);

exit:
    DbgInfo(MODULE_REQ_MNG, FEATURE_IOCTL_TRACE, NOT_TO_RAM, "Exit %s ret=%d\n", __FUNCTION__, result);
    return result;
}

/*
* Fuction Name: req_tag_io_add
* Abstract: This Function is used to add srb request to tag queue
*
* Input:
* 	bht_dev_ext_t * pdx
*	srb_ext_t * srb_ext: caller need to fill request_t req;
*
* Return value:
*
*	e_req_result: the result of this command, scsi layer use this value to determine scsi cmd status
*/

e_req_result req_tag_io_add(bht_dev_ext_t * pdx, srb_ext_t * srb_ext)
{
    e_req_result result = REQ_RESULT_QUEUE_BUSY;
    sd_card_t * card  = &pdx->card;
    u32 sec_cnt;
    u32 sec_addr;
    DbgInfo(MODULE_REQ_MNG, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);


    /* If currently working at general IO, we can't start tag queue io*/
    if(pdx->p_srb_ext != NULL)
        if(pdx->p_srb_ext->req.type == REQ_TYPE_GEN_IO)
            goto exit;

    if(scsi_check_card_ready(pdx, card) == FALSE)
    {
        result =  REQ_RESULT_NO_CARD;
        goto exit;
    }

    /* check write protected	*/
    if(card->write_protected && srb_ext->req.data_dir == DATA_DIR_OUT)
    {
        result =  REQ_RESULT_PROTECTED;
        goto exit;
    }

    sec_addr = srb_ext->req.tag_req_t.sec_addr;
    sec_cnt = srb_ext->req.tag_req_t.sec_cnt;
    /*
       check request oversize
       todo: emmc boot partion case
    */
    if((card->sec_count < sec_addr)
            || (card->sec_count <  sec_cnt)
            || ((card->sec_count - sec_addr) < sec_cnt))
    {
        result =  REQ_RESULT_OVERSIZE;
        goto exit;
    }

    /* recaculate 1.0 card sector addr	*/

    if(card_is_low_capacity(card))
    {
        sec_addr *= SD_BLOCK_LEN;
        srb_ext->req.tag_req_t.sec_addr  = sec_addr;
    }

    /* for PIO case , forware the request to gen io */
    if(pdx->cfg->host_item.transfer_mode_item.dma_mode_setting.dma_mode == 0xF)
    {
        srb_ext->req.gen_req_t.code = GEN_IO_CODE_PIORW;
        srb_ext->req.gen_req_t.arg1 = sec_addr;
        srb_ext->req.gen_req_t.arg2 = sec_cnt;
        result = req_gen_io_add(pdx, srb_ext);
    }
    else
    {
        /* update the request accroing to card type	*/
        srb_ext->req.type = REQ_TYPE_TAG_IO;
        srb_ext->req.result = REQ_RESULT_PENDING;
        result = tq_add_request(pdx, srb_ext, card);
        if(result == REQ_RESULT_PENDING)
            func_autotimer_stop(pdx);
    }
exit:
    DbgInfo(MODULE_REQ_MNG, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s ret=%d\n", __FUNCTION__, result);
    return result;
}

bool req_card_ready(bht_dev_ext_t * pdx)
{
    return scsi_check_card_ready(pdx, &pdx->card);
}

/*
* Fuction Name: scsi_check_card_ready
* Abstract: This Function is used to by scsi cmd to check whether UNIT IS READY OR NOT
*
* Input:
*	bht_dev_ext_t * pdx,
*
* Output:
*	e_req_result * result
*
* Return value:
*	reutrn card if card is initialized
*/
e_req_result req_chk_card_info(bht_dev_ext_t * pdx,  srb_ext_t * srb_ext)
{
    sd_card_t * card = &pdx->card;
    e_req_result result = REQ_RESULT_NO_CARD;

    if(pdx->scsi.scsi_eject)
        goto exit;

    if(card->card_present == FALSE)
        goto exit;

    if(card->initialized_once == FALSE) /* check whether card has initailaze once */
    {
        if(pdx->dump_mode == FALSE)
            result = req_gen_io_add(pdx, srb_ext);
        else
            goto exit;

        if(REQ_RESULT_PENDING !=  result)
        {
            DbgErr("req_chk_card_info add gen io failed\n");
        }
    }
    else
    {
        result = REQ_RESULT_OK;
    }

exit:
    return result;
}

e_req_result   req_eject(bht_dev_ext_t * pdx, srb_ext_t * srb_ext)
{
    sd_card_t * card  = &pdx->card;
    e_req_result  result = REQ_RESULT_NO_CARD;
    DbgInfo(MODULE_REQ_MNG, FEATURE_SCSICMD_TRACE, NOT_TO_RAM, "Enter %s ret=%d\n", __FUNCTION__, result);
	
    if(card->card_present == FALSE)
        goto exit;

    if(card->state != CARD_STATE_POWEROFF) /* If card not power off, send request to thread to do poweroff */
    {
        result = req_gen_io_add(pdx, srb_ext);
        if(REQ_RESULT_PENDING != result)
        {
            DbgErr("eject add gen io failed\n");
        }
        goto exit;
    }

    result = REQ_RESULT_OK ;

exit:
    DbgInfo(MODULE_REQ_MNG, FEATURE_SCSICMD_TRACE, NOT_TO_RAM, "Exit %s ret=%d\n", __FUNCTION__, result);
    return result;
}

