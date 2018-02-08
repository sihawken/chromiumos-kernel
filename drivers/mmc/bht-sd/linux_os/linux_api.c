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
*	Module Name: linux_api.c
*
*	Abstract:
*
*		Include apis for Linux.
*
*/

#include <linux/sched.h>
#include <linux/version.h>
#include "../include/basic.h"
#include "../include/debug.h"
#include "../include/util.h"
#include "../include/funcapi.h"
#include "../include/hostapi.h"
#include "../include/hostvenapi.h"
#include <linux/moduleparam.h>
#include <linux/kthread.h>
#include <linux/random.h>
#include <linux/vmalloc.h>

#if BHT_LINUX_ENABLE_RTD3
#include <linux/pm_runtime.h>
#endif

extern cfg_item_t  g_cfg[SUPPORT_CHIP_COUNT][2];

struct kmem_cache * srb_ext_cachep;

/* SD Spec Standard Memory register access */

u32 sdhci_readl(sd_host_t * host, u16 offset)
{
    u32	regval = 0;

    regval = readl(host->pci_dev.membase + offset);
    DbgInfo(MODULE_SD_HOST, FEATURE_SDREG_TRACER, NOT_TO_RAM, "%s(0x%08X): 0x%08X\n", __FUNCTION__, offset, regval);

    return regval;
}

void sdhci_writel(sd_host_t * host, u16 offset, u32 value)
{
    DbgInfo(MODULE_SD_HOST, FEATURE_SDREG_TRACEW, NOT_TO_RAM, "%s(0x%08X): 0x%08X\n", __FUNCTION__, offset, value);
    writel(value, host->pci_dev.membase + offset);
}

void sdhci_or32(sd_host_t * host, u16 offset, u32 value)
{
    u32	regval = 0;
    regval = sdhci_readl(host, offset);
    regval |= value;
    sdhci_writel(host, offset, regval);
}

void sdhci_and32(sd_host_t * host, u16 offset, u32 value)
{
    u32	regval = 0;

    regval = sdhci_readl(host, offset);
    regval &= (value);
    sdhci_writel(host, offset, regval);

}

void sdhci_writew(sd_host_t * host, u16 offset, u16 value)
{
    writew(value, host->pci_dev.membase + offset);
    DbgInfo(MODULE_SD_HOST, FEATURE_SDREG_TRACEW, NOT_TO_RAM, "%s(0x%04X): 0x%08X\n", __FUNCTION__, offset, value);

}

u16 sdhci_readw(sd_host_t * host, u16 offset)
{
    u16	regval = 0;

    regval = readw(host->pci_dev.membase + offset);
    DbgInfo(MODULE_SD_HOST, FEATURE_SDREG_TRACER, NOT_TO_RAM, "%s(0x%04X): 0x%08X\n", __FUNCTION__, offset, regval);

    return regval;
}

void sdhci_or16(sd_host_t * host, u16 offset, u16 value)
{
    u16	regval = 0;

    regval = sdhci_readw(host, offset);
    regval |= value;
    sdhci_writew(host, offset, regval);
}

void sdhci_and16(sd_host_t * host, u16 offset, u16 value)
{
    u16	regval = 0;

    regval = sdhci_readw(host, offset);
    regval &= value;
    sdhci_writew(host, offset, regval);
}

/* Vendor Memory register access */

/* 16bit access */
u16 ven_readw(sd_host_t * host, u16 offset)
{
    u16	regval = 0;

    regval = readw(host->pci_dev.membase2 + offset);

    DbgInfo(MODULE_SD_HOST, FEATURE_VENREG_TRACER, NOT_TO_RAM, "[Memory Base 2]  Readw(0x%08X): 0x%08X\n", offset, regval);
    return regval;
}

void ven_writew(sd_host_t * host, u16 offset, u16 value)
{

    writew(value, host->pci_dev.membase2 + offset);
    DbgInfo(MODULE_SD_HOST, FEATURE_VENREG_TRACEW, NOT_TO_RAM, "[Memory Base 2] Writew(0x%08X): 0x%08X\n", offset, value);

}

void ven_or16(sd_host_t * host, u16 offset, u16 value)
{
    u16	regval = 0;

    regval = ven_readw(host, offset);
    regval |= value;
    ven_writew(host, offset, regval);
}

void ven_and16(sd_host_t * host, u16 offset, u16 value)
{
    u16	regval = 0;

    regval = ven_readw(host, offset);
    regval &= (value);
    ven_writew(host, offset, regval);
}

/* 32bit access */
u32 ven_readl(sd_host_t * host, u16 offset)
{
    u32	regval = 0;

    regval = readl(host->pci_dev.membase2 + offset);
    DbgInfo(MODULE_SD_HOST, FEATURE_VENREG_TRACER, NOT_TO_RAM, "[Memory Base 2]  Readl(0x%08X): 0x%08X\n", offset, regval);
    return regval;
}

void ven_writel(sd_host_t * host, u16 offset, u32 value)
{
	writel(value, host->pci_dev.membase2 + offset);
    DbgInfo(MODULE_SD_HOST, FEATURE_VENREG_TRACEW, NOT_TO_RAM, "[Memory Base 2] Writel(0x%08X): 0x%08X\n", offset, value);
}

void ven_or32(sd_host_t * host, u16 offset, u32 value)
{
    u32	regval = 0;
    regval = ven_readl(host, offset);
    regval |= value;
    ven_writel(host, offset, regval);
}

void ven_and32(sd_host_t * host, u16 offset, u32 value)
{
    u32	regval = 0;

    regval = ven_readl(host, offset);
    regval &= (value);
    ven_writel(host, offset, regval);
}

/* PCI config register accessing */

void pci_port_writel(sd_host_t * host, u32 port, u32 data)
{
    pci_write_config_dword(host->pci_dev.pci_dev, port, data);
    DbgInfo(MODULE_SD_HOST, FEATURE_PCIREG_TRACEW, NOT_TO_RAM, "%s(0x%08X): 0x%08X\n", __FUNCTION__, port, data);
}

u32	pci_port_readl(sd_host_t * host, u32 port)
{
    u32	regval = 0;

    pci_read_config_dword(host->pci_dev.pci_dev, port, &regval);
    DbgInfo(MODULE_SD_HOST, FEATURE_PCIREG_TRACER, NOT_TO_RAM, "%s(0x%08X): 0x%08X\n", __FUNCTION__, port, regval);
    return regval;
}


/* PCI config register accessing by configuration IO method */

void pci_cfgio_writel(sd_host_t * host, u16 offset, u32 value)
{
    pci_write_config_dword(host->pci_dev.pci_dev, offset, value);
}

/*
*
* Fuction Name: timer_auto_cb
* 
* Abstract:
* 
* 		  for windows timer callback
* 
* Input:
* 
* 		PVOID	pctx [in]: Pointer to  pdx
* 
* Return value:
* 
* 		none
* 
* Notes:
* 
*           Caller: OS
*/

void timer_auto_cb2(PVOID pdx)
{
    func_timer_callback(pdx);
}


/*
*
* Fuction Name: os_start_timer
*
* Abstract:
*
*	This Function is used to start a timer
*
* Input:
*
*	os_struct * os,
*	e_timer_t t timer id
*	u32 time_ms
*	
*/

void os_start_timer(void * p, os_struct * os, e_timer_t t, u32 time_ms)
{
    bht_dev_ext_t * pdx = p;

    if(t >= MAX_TIMER_NUM) return;

    if((u32)t != 0)
    {
        DbgErr("Timer %d not support now\n", t);
        return;
    }

    if(pdx->cfg->driver_item.hw_timer == FALSE)
    {
        mod_timer(&os->timer, jiffies + msecs_to_jiffies(time_ms));
    }
    else
    {
        hostven_hw_timer_start(&pdx->host, time_ms);
    }
}


/*
*
* Fuction Name: os_cancel_timer
*
* Abstract: 
*
*	This Function is used to start a timer
*
* Input:
*
*	os_struct * os,
*	e_timer_t t timer id
*	u32 time_ms
*
*/

void os_cancel_timer(void * p, os_struct * os, e_timer_t t)
{
    bht_dev_ext_t * pdx = p;
    if(t >= MAX_TIMER_NUM) return;

    if(pdx->cfg->driver_item.hw_timer == FALSE)
    {
        del_timer(&os->timer);
    }
    else
    {
        hostven_hw_timer_stop(&pdx->host);
    }
}

void os_stop_timer(void * p, os_struct * os, e_timer_t t)
{
    bht_dev_ext_t * pdx = p;
    if(t >= MAX_TIMER_NUM) return;

    if(pdx->cfg->driver_item.hw_timer == TRUE)
    {
        hostven_hw_timer_stop(&pdx->host);
    }
}


/*
*
* Fuction Name:  os_set_event
* 
* Abstract:
* 
* 		 1. set event to thread
* 
* Input:
* 
* 		os_struct * os [in]: pointer to the OS structure
* 		e_event_t event [in]: the event need set
* 
* Return value:
* 
* 		None
* 
*/

void os_set_event(os_struct * os, e_event_t event)
{
    spin_lock(&os->event.lock);

    set_bit((int)event, &os->event.evt_flag);

    atomic_set(&os->event.evt_comming, 1);

    spin_unlock(&os->event.lock);

    wake_up_interruptible(&os->event.evt_control);
}


/*
* 
* Fuction Name:  os_clear_event
* 
* Abstract:
* 
* 		 1. clear event to thread
* 
* Input:
* 
* 		os_struct * os [in]: pointer to the OS structure
* 		e_event_t event [in]: the event need send
* 
* Return value:
* 
* 		None
* 
*/ 

void os_clear_event(os_struct * os, e_event_t event)
{
    /* nothing to do as event is auto cleared  by os_wait_event */
}

/*
* 
* Fuction Name:  os_wait_event
* 
* Abstract:
* 
* 		 1. wait any one signaled event of  multiple events
* 
* Input:
* 
* 		os_struct * os [in]: pointer to the OS structure
* 		s32 timeout [in]: timeout value
* 
* Return value:
* 
* 		None
* 
*/ 

e_event_t os_wait_event(os_struct * os)
{
    e_event_t event = EVENT_NONE;
    int i;

    if(atomic_read(&os->event.evt_comming))
        goto next;

    wait_event_interruptible(os->event.evt_control,
                             ((atomic_read(&os->event.evt_comming) != 0) || (kthread_should_stop())));

next:
    if(kthread_should_stop())
    {
        event = EVENT_TERMINATE;
        clear_bit(event, &os->event.evt_flag);
        atomic_set(&os->event.evt_comming, 0);
        goto exit;
    }

    if(atomic_read(&os->event.evt_comming) == 0)
        goto exit;

    spin_lock(&(os->event.lock));

    for(i = 0; i < EVENT_NONE; i++)
    {
        if(test_bit(i, &os->event.evt_flag))
        {
            event =  i;
            clear_bit(i, &os->event.evt_flag);
            break;
        }
    }

    if(os->event.evt_flag == 0)
        atomic_set(&os->event.evt_comming, 0);

    spin_unlock(&(os->event.lock));

exit:
    return event;
}

/*
* 
* Fuction Name:  os_create_thread
* 
* Abstract:
* 
* 		 1. create thread
* 
* Input:
* 
* 		thread_t * [in]: pointer to the thread entry
* 		void * param, [in]:  the parameter which pass to thread entity
* 		thread_cb_t func [in]: the entry of thread enity
* 
* Return value:
* 
* 		TRUE: create ok
* 		FALSE: create failed
* 
*/

bool os_create_thread(thread_t * thr, void * param, thread_cb_t func)
{

    thr->pthread  = kthread_run((void*)func, (PVOID)param, "bhtsd_scsi_thread");
    if(thr->pthread == NULL)
        return FALSE;
    return TRUE;
}

/*
* 
* Fuction Name:  os_stop_thread
* 
* Abstract:
* 
* 		 1. stop the thread
* 
* Input:
* 
* 		thread_t * [in]: pointer to the thread entry
* 
* Return value:
* 
* 		TRUE: stop ok
* 		FALSE:stop failed
* 
*/

bool os_stop_thread(os_struct * os , thread_t * thr)
{
    bool ret = FALSE;
    int	i = 0;
    DbgInfo(MODULE_OS_API, FEATURE_THREAD_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(NULL != thr && thr->pthread  != NULL)
    {
        os->thread.freeze = TRUE;
        os_set_event(os, EVENT_TERMINATE);
        kthread_stop(os->thread.pthread);
        while(test_bit(EVENT_TERMINATE, &os->event.evt_flag))
        {
            os_mdelay(20);
            i++;
            if(i > 150)
                goto exit;
        }

        ret = TRUE;
    }
exit:
    DbgInfo(MODULE_OS_API, FEATURE_THREAD_TRACE, NOT_TO_RAM, "Exit %s  ret=%xh\n", __FUNCTION__, ret);
    return ret;
}

void os_kill_thread(os_struct * os , thread_t * thr)
{
}

bool os_thread_is_freeze(void * pdx)
{
    os_struct * os = &((bht_dev_ext_t *)pdx)->os;
    if(os->thread.freeze || os->thread.pthread == NULL)
        return TRUE;
    else
        return FALSE;
}

/*
* 
* Fuction Name:  os_pending_thread
* 
* Abstract:
* 
* 		 pending thread or resume thread
* 
* 
* Input:
* 
* 		thread_t * [in]: pointer to the thread entry
* 		bool pending [in]: TRUE means pending thread
* 
* Return value:
* 
* 		TRUE: operate ok
* 		FALSE:operate failed
* 
* IRQL:ANY
* 
*/

bool os_pending_thread(void * pdx, bool pending)
{
    os_struct * os = &((bht_dev_ext_t *)pdx)->os;
    u32 i = 600;
    bool ret = TRUE;

    DbgInfo(MODULE_OS_API, FEATURE_THREAD_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    if(NULL == os->thread.pthread)
    {
        DbgErr("thread obj null\n");
        return FALSE;
    }

    os->thread.pending_lock = FALSE;
    if(TRUE == pending)
    {
        ret = FALSE;
        os_init_completion(pdx, &os->thread.break_pending);
        os->thread.freeze = TRUE;
        os_set_event(os, EVENT_PENDING);
        while(i--)
        {
            if(TRUE == os->thread.pending_lock)
            {
                ret = TRUE;
                break;
            }
            os_mdelay(20);
        }
    }
    else
    {
        os_finish_completion(pdx, &os->thread.break_pending);
        os->thread.freeze = FALSE;
    }

    if(FALSE == ret)
    {
        DbgErr("%s timout\n", __FUNCTION__);
    }
    DbgInfo(MODULE_OS_API, FEATURE_THREAD_TRACE, NOT_TO_RAM, "Exit %s  ret=%xh\n", __FUNCTION__, ret);
    return ret;
}

/*
* 
* Fuction Name:  os_init_completion
* 
* Abstract:
* 
* 		 1.init the completion.
* 
* Input:
* 
* 		completion_t * p[in]: pointer to completion
* 
* Return value:
* 
*		none
*
*/


void os_init_completion(void * pdx, completion_t * p)
{
    init_completion(p);
}

/*
* 
* Fuction Name: os_finish_completion
* 
* Abstract:
* 
* 		 1.wake the thread which wait for this completion.
* 
* Input:
* 
* 		completion_t * p[in]: pointer to completion
* 
* Return value:
* 
*		none
* 
*/

void os_finish_completion(void * pdx, completion_t * p)
{
    complete(p);
}

/*
* 
* Fuction Name: os_finish_completion
* 
* Abstract:
* 
* 		 1.wake the thread which wait for this completion.
* 
* Input:
* 
* 		completion_t * p[in]: pointer to completion
* 		s32 timeout [in]: unit ms .if timeout =0,mean wait for signal until it completed
* 
* Return value:
* 
*		none
* 
*/

bool os_wait_for_completion(void * pdx, completion_t * p, s32 timeout)
{
    s32 ret = wait_for_completion_timeout(p, msecs_to_jiffies(timeout));
    if(ret == 0)
        return FALSE;
    else
        return TRUE;
}

/*
* 
* Fuction Name:os_list_locked_remove_head
* 
* Abstract:
* 
*     remove the list_entry to list head node
* 
* Input:
* 
*   list_t * p [in]: pointer to list
* 
* Return value:
* 
*	list_entry
*/ 

list_entry * os_list_locked_remove_head(list_t * p)
{
    unsigned long flags;
    list_entry * entry = NULL;

    spin_lock_irqsave(&p->lock, flags);

    if(list_empty(&p->list_hd))
        goto exit;

    entry = 	p->list_hd.next;
    list_del_init(entry);

exit:
    spin_unlock_irqrestore(&p->lock, flags);
    return entry; 
}


/*
* 
* Fuction Name: os_list_locked_insert_tail
* 
* Abstract:
* 
*     insert the list etry to list tail
* 
* Input:
* 
*   list_t * p [in]: pointer to list
* 
* Return value:
* 
*	none
* 
*/ 

void os_list_locked_insert_tail(list_t * p, list_entry * entry)
{
    unsigned long flags;

    spin_lock_irqsave(&p->lock, flags);

    list_add_tail(entry, &p->list_hd);

    spin_unlock_irqrestore(&p->lock, flags);
}

/*
* 
* Fuction Name: os_list_locked_insert_head
* 
* Abstract:
* 
*     insert the node to list head
* 
* Input:
* 
*   list_t * p [in]: pointer to list
* 
* Return value:
* 
*	none
* 
*/

void os_list_locked_insert_head(list_t * p, list_entry * entry)
{
    unsigned long flags;

    spin_lock_irqsave(&p->lock, flags);

    list_add(entry, &p->list_hd);

    spin_unlock_irqrestore(&p->lock, flags);

}

/*
* 
* Fuction Name: os_list_init
* 
* Abstract:
* 
*  	  init the list with lock
* 
* Input:
* 
*  	list_t * p [in]: pointer to list
* 
* Return value:
* 
*	none
* 
*/ 

void os_list_init(list_t * p)
{
    p->lock =  __SPIN_LOCK_UNLOCKED(p->lock);
    INIT_LIST_HEAD(&p->list_hd);
    os_atomic_set(&p->cnt , 0);

}

/*
* 
* Fuction Name:  os_layer_init
* 
* Abstract:
* 
* 		 1.init the os layer.
* 
* Input:
* 
* 		os_struct * os [in]: pointer to os structure
* 
* Return value:
* 
*	none 
*/ 

typedef void (*func_timer)(unsigned long);

bool os_layer_init(void * p, os_struct * os)
{
    bht_dev_ext_t * pdx = p;
    DbgInfo(MODULE_OS_API, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Enter %s hw_timer=%d\n", __FUNCTION__, pdx->cfg->driver_item.hw_timer);

    init_timer(&os->timer);
    os->timer.data = (unsigned long)pdx;
    os->timer.function = (func_timer)timer_auto_cb2;
    os->lock =  __SPIN_LOCK_UNLOCKED(os->lock);

    atomic_set(&os->event.evt_comming, 0);
    init_waitqueue_head(&os->event.evt_control);
    os->rt_pm_cnt = 0;
    os->event.evt_flag = 0;
    os->dma_mapped = 0;
    os->virt_buff = vmalloc(CFG_MAX_TRANSFER_LENGTH);

    if(os->virt_buff == NULL)
    {
        DbgErr("Vmalloc failed for %d length\n", CFG_MAX_TRANSFER_LENGTH);
    }

    DbgInfo(MODULE_OS_API, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return TRUE;
}

/*
* 
* Fuction Name:  os_layer_uinit
* 
* Abstract:
* 
* 		 1.uninit the os layer
* 
* Input:
* 
* 		os_struct * os [in]: pointer to os structure
* 
* Output:
* 
* 		None
* 
* Return value:
* 
*	TRUE
* 
*/ 

bool os_layer_uinit(void * pdx, os_struct * os)
{
    DbgInfo(MODULE_OS_API, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    os_cancel_timer(pdx, os, (e_timer_t)0);
    if(os->virt_buff != NULL)
        vfree(os->virt_buff);

    return TRUE;
}

/*
* 
* Fuction Name:  os_alloc_dma_buffer
* 
* Abstract:
* 
* 		 1. allocate DMA buffer resource
* 
* Input:
* 
* 		bht_dev_ext_t * pdx [in]: pointer to device extension
* 		PPORT_CONFIGURATION_INFORMATION ConfigInfo [in]: pointer to config information
* 		u32 nbytes [in]: the size allocate
* 		dma_desc_buf_t * pdma [in]: pointer to the DMA information, include physical address & virtual address
* 
* Output:
* 
* 		dma_desc_buf_t * pdma [out]: pointer to the DMA information, include physical address & virtual address
* 
* Return value:
* 
*	TRUE
*
*/ 

bool os_alloc_dma_buffer(void * p, void * ctx, u32 nbytes, dma_desc_buf_t * pdma)
{
#define DMA_BUF_ALIGN_SIZE (1<<12)
    u32 retry = 0;
    bht_dev_ext_t * pdx = p;

    if(pdma->len < DMA_BUF_ALIGN_SIZE)
        pdma->len = DMA_BUF_ALIGN_SIZE;

    pdma->len = nbytes;
    DbgInfo(MODULE_OS_API, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Enter %s size=%xh\n", __FUNCTION__, nbytes);

    for(retry = 1; retry < 10; retry++)
    {
        pdma->pa = 0;
        pdma->va  = (void *)dmam_alloc_coherent(&pdx->host.pci_dev.pci_dev->dev, pdma->len, (dma_addr_t*)(&pdma->pa) , GFP_KERNEL);

        if(pdma->va == NULL)
        {
            DbgInfo(MODULE_OS_API, FEATURE_DRIVER_INIT, 0, "os_alloc_dma_buffer() failed!!!,retry %d\n", retry);
        }
        else
        {
            pdx->os.dma_info = *pdma;
            break;
        }
    }
    if(pdma->va == NULL)
    {
        memset(&pdx->os.dma_info, 0, sizeof(dma_desc_buf_t));
        DbgErr("dmam_alloc_coherent(%xh) failed!!!\n", pdma->len);
        return FALSE;
    }
    else
    {
        DbgInfo(MODULE_OS_API, FEATURE_DRIVER_INIT, 0, "GetUncachedExtension return OK with length 0x%x\n", pdma->len);
        DbgInfo(MODULE_OS_API, FEATURE_DRIVER_INIT, 0, " - Before alignment, DMA buffer physical address =h[%x] l[%X]\n", os_get_phy_addr32h(pdma->pa), os_get_phy_addr32l(pdma->pa));
        DbgInfo(MODULE_OS_API, FEATURE_DRIVER_INIT, 0, " - Before alignment, DMA buffer virtual address = 0x%Xh\n", pdma->va);
    }
    DbgInfo(MODULE_OS_API, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return TRUE;
}

/*
* 
* Fuction Name: os_free_dma_buffer
* 
* Abstract:
* 
* 		 1. free DMA buffer resource
* 
* Input:
* 
* 		bht_dev_ext_t * pdx [in]: pointer to device extension
* 		dma_desc_buf_t * pdma [in]: pointer to the DMA information, include physical address & virtual address
* 
* Return value:
* 
*	TRUE
*
*/

bool os_free_dma_buffer(void * p, dma_desc_buf_t * dma)
{
    bht_dev_ext_t * pdx = p;
    dma_desc_buf_t * pdma = &pdx->os.dma_info;

    DbgInfo(MODULE_OS_API, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(pdma->len == 0)
        goto exit;

    dmam_free_coherent(&pdx->host.pci_dev.pci_dev->dev, pdma->len, pdma->va , (dma_addr_t)pdma->pa);
    pdma->pa = 0;
    pdma->va = 0;
    pdma->len = 0;
exit:
    DbgInfo(MODULE_OS_API, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return TRUE;
}

/*
* 
* Fuction Name: _os_sleep
* 
* Abstract:
* 
* 		 1. sleep current thread
* 
* Input:
* 
* 		u32 time_ms [in]:  sleep times
* 
* Return value:
* 	FALSE : means can't sleep, reture immediately
* 	TRUE: sleep ok
* 
*/

void os_sleep(u32 time_ms)
{
    u32 tick = os_get_cur_tick();

    while(os_is_timeout(tick, time_ms) == FALSE)
        schedule();
}

/*
* 
* Fuction Name: os_udelay
* 
* Abstract:
* 
* 		 1. CPU busy delay
* 
* Input:
* 
* 		u32 time_us [in]:  busy delay times
* 
* Return value:
* 
*	none
*
*/

void os_udelay(u32 time_us)
{
    udelay(time_us);
}

/*
* 
* Fuction Name: os_mdelay
* 
* Abstract:
* 
* 		 1. CPU busy delay
* 
* Input:
* 
* 		u32 time_ms [in]:  busy delay times, unit ms
* 
* Return value:
* 
*	none
*
*/

void os_mdelay(u32 time_ms)
{
    mdelay(time_ms);
}

/*
* 
* Fuction Name: os_print
* 
* Abstract:
* 
* 		 1. print string to debugview
* 
* Input:
* 
* 		byte * s [in]:  pointer to string
* 
* Return value:
* 
*	none
* 
*/

void os_print(byte * s)
{
    printk(s);
}

/*
* 
* Fuction Name: os_alloc_vbuff
* 
* Abstract:
* 
* 		 1. allocate virtual buffer
* 
* Input:
* 
* 		u32 length [in]:  buffer length to allocate
* 
* Return value:
* 
* 		the buffer address which allocate
* 
*/

void * os_alloc_vbuff(u32 length)
{
    return kmalloc(length, GFP_KERNEL);
}

/*
*
* Fuction Name: os_free_vbuff
* 
* Abstract:
* 
* 		 1. free the virtual buffer
* 
* Input:
* 
* 		u32 length [in]:  buffer length to free
* 
* Return value:
* 
* 		none
* 
*/

void os_free_vbuff(void * vbuff)
{
    kfree(vbuff);
}

u32 os_get_phy_addr32l(phy_addr_t phy_addr)
{
    return (phy_addr & 0x000000FFFFFFFF);
}

u64 os_get_phy_addr64(phy_addr_t phy_addr)
{
    return phy_addr;
}

u32 os_get_phy_addr32h(phy_addr_t phy_addr)
{
    return ((phy_addr & 0xFFFFFFFF00000000) >> 32);
}

void os_set_phy_addr32l(phy_addr_t * phy_addr, u32 addr)
{
    u32 * haddr = (u32 *) phy_addr;
    *haddr = addr;

}

void os_set_phy_addr32h(phy_addr_t * phy_addr, u32 addr)
{
    u32 * haddr = (u32 *) phy_addr;
    haddr++;
    *haddr = addr;
}

void os_set_phy_add64(phy_addr_t * phy_addr, u64 addr)
{

    *phy_addr = addr;
}

/*
* 
* Fuction Name: srb_parse_sgl
* 
* Abstract:
* 
* 		 1.  get the SG list information for the SRB
* 
*/

u32 os_get_sg_list(void * p, scsi_srb * pSrb, sg_list_t * sg)
{
    bht_dev_ext_t * pdx = p;
    u32 		sg_count = 0;
    u32			i = 0;
    u32			k = 0;
    struct scatterlist  *	pAddList = NULL;
    u32 dma_64bit = pdx->cfg->host_item.transfer_mode_item.dma_mode_setting.enable_dma_64bit_address;

    sg_count = dma_map_sg(&pdx->host.pci_dev.pci_dev->dev, scsi_sglist(pSrb), scsi_sg_count(pSrb), pSrb->sc_data_direction);
    if(sg_count > 0)
        pdx->os.dma_mapped = TRUE;

    scsi_for_each_sg(pSrb, pAddList, sg_count, k)
    {
        if(dma_64bit)
            sg[i].Address = os_get_phy_addr64(sg_dma_address(pAddList));
        else
            sg[i].Address = os_get_phy_addr32l(sg_dma_address(pAddList));

        sg[i].Length = sg_dma_len(pAddList);
        if(sg[i].Length % 4)
        {
            DbgErr("PortGetPhysicalAddress() return unaligned length: 0x%x!\n", sg[i].Length);
            return 0;
        }
        i++;
    }
    return i;
}

void os_free_sg_list(void * p, scsi_srb * Srb)
{
    bht_dev_ext_t * pdx = p;

    if(pdx->os.dma_mapped)
    {
        pdx->os.dma_mapped = FALSE;
        dma_unmap_sg(&pdx->host.pci_dev.pci_dev->dev, scsi_sglist(Srb), scsi_sg_count(Srb), Srb->sc_data_direction);
    }
}

/*
* 
* Fuction Name: os_set_dev_busy
* 
* Abstract:
* 
* 		 1. notify Power manager device is busy state
* 
* Input:
* 
* 		void * p [in]: pointer to device extension
* 
* Return value:
* 
* 		none
* 
* Notes:
* 
*/


#if BHT_LINUX_ENABLE_RTD3
void os_set_dev_busy(void * p)
{
    bht_dev_ext_t * pdx = p;
    if(pdx->pm_state.rtd3_en == FALSE)
        return;
    pdx->os.rt_pm_cnt++;
    if(pdx->os.rt_pm_cnt == 1)
    {
        pm_runtime_get_sync(&pdx->host.pci_dev.pci_dev->dev);
    }
}

void os_set_dev_idle(void * p)
{
    bht_dev_ext_t * pdx = p;
    if(pdx->pm_state.rtd3_en == FALSE)
        return;
    if(pdx->os.rt_pm_cnt == 0)
    {
        DbgErr("rt pm set idle cnt not right\n");
    }
    else
    {

        pdx->os.rt_pm_cnt--;
        if(pdx->os.rt_pm_cnt == 0)
        {
            pm_runtime_mark_last_busy(&pdx->host.pci_dev.pci_dev->dev);
            pm_runtime_put_autosuspend(&pdx->host.pci_dev.pci_dev->dev);
        }
    }
}
#else

void os_set_dev_busy(void * p)
{
}

void os_set_dev_idle(void * pdx)
{
}

#endif

void os_bus_change(void * p)
{
    /* no implement for linux */
}

u32 os_get_cur_tick(void)
{
    return jiffies_to_msecs(jiffies);
}

bool os_is_timeout(u32 start_tck, u32 time_ms)
{
    if((start_tck + time_ms) <= os_get_cur_tick())
        return TRUE;
    else
        return FALSE;
}

void os_memset(void * buffer, byte fill, s32 len)
{
    memset(buffer, fill, len);
}

void os_memcpy(void * dbuf, void * sbuf, s32 len)
{
    memcpy(dbuf, sbuf, len);
}

s32 os_memcpr(void * sbuf1, void * sbuf2, s32 len)
{
    return (s32)memcmp(sbuf1, sbuf2, len);
}

void os_enum_reg_cfg(void * cfg_item, e_chip_type chip_type, byte * ustr, cb_enum_reg_t  func)
{
    /* no implement for linux */
}

//RTD3 function
void os_pm_init(void * dev_evt)
{
   
    DbgInfo(MODULE_OS_API, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    DbgInfo(MODULE_OS_API, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}

bool os_pcr_pesistent_restore(u16 * addr_tb, u32 * val_tb, u32 tb_len)
{
    return FALSE;
}

bool os_pcr_pesistent_save(u16 * addr_tb, u32 * val_tb, u32 tb_len)
{
    return FALSE;
}

void os_random_init(void)
{
    /* no implement for linux */
}

u32 os_random_get(u32 max_value)
{
#if LINUX_VERSION_CODE > KERNEL_VERSION(3,9,0)
    return (get_random_int() % max_value);
#else
    return random32();
#endif
}

void os_bak_reg_hibernate(void)
{
    /* no implement for linux */
}

u64 os_get_performance_tick(u64 * cpu_freq)
{
    /* no implement for linux */
    return 0;
}

/* linux Module param management */
static ulong m_emmc_mode = 0; /* This Flag is used to control emmc */
module_param(m_emmc_mode, ulong, S_IRUGO);

static ulong m_dma_mode = 0; /* Use to select dma mode, adma2 adma3 */
module_param(m_dma_mode, ulong, S_IRUGO);

static ulong m_infinite_ctrl = 0; /* use to enable or disable infinite transfer */
module_param(m_infinite_ctrl, ulong, S_IRUGO);

static ulong m_tag_cap = 0;  /* use for tag queue capability */
module_param(m_tag_cap, ulong, S_IRUGO);

static ulong m_sdmode_dis =  0; /* use for sdmode disable */
module_param(m_sdmode_dis, ulong, S_IRUGO);

static ulong m_mmc_dis =  0;  /* use to disable mmc support */
module_param(m_mmc_dis, ulong, S_IRUGO);

static ulong m_uhs2_ctrl =  0; /* uhs2 range/half/low select */
module_param(m_uhs2_ctrl, ulong, S_IRUGO);

static ulong m_output_tuning =  0; /* output tunning control */
module_param(m_output_tuning, ulong, S_IRUGO);

static ulong m_auto_stopinf =  0; /* auto stop infinite control */
module_param(m_auto_stopinf, ulong, S_IRUGO);

static ulong m_auto_poweroff =  0; /* auto poweroff card function */
module_param(m_auto_poweroff, ulong, S_IRUGO);

static ulong m_auto_dmt =  0; /* uhs2 auto go dormant/hbr function */
module_param(m_auto_dmt, ulong, S_IRUGO);

static ulong m_psd_mode = 0x80000000;/* Enable need set to 0x8004_0100 */
module_param(m_psd_mode, ulong, S_IRUGO);

/*
* 
* Fuction Name: os_cfg_load
* 
* Abstract:
* 		 1. Read total reigstry information
* 
* Input:
*            cfg_item_t * cfg: Pointer to the registry config structure
*            e_chip_type chip_type;
*
* Return value:
*           None
* 
* Notes:
*           Caller: cfgmng_init
*/

void os_cfg_load(void * cfg_item, e_chip_type chip_type)
{
    cfg_item_t * cfg = cfg_item;
    if(m_emmc_mode & BIT31)
    {
        os_memcpy(&cfg->card_item.emmc_mode, &m_emmc_mode, 4);
    }

    if(m_dma_mode & BIT31)
    {
        os_memcpy(&cfg->host_item.transfer_mode_item.dma_mode_setting, &m_dma_mode, 4);
    }

    if(m_infinite_ctrl & BIT31)
    {
        os_memcpy(&cfg->host_item.transfer_mode_item.infinite_transfer_mode, &m_infinite_ctrl, 4);
    }

    if(m_tag_cap & BIT31)
    {
        os_memcpy(&cfg->host_item.transfer_mode_item.tag_queue_capability, &m_tag_cap, 4);
    }

    if(m_sdmode_dis & BIT31)
    {
        os_memcpy(&cfg->card_item.sd_card_mode_dis, &m_sdmode_dis, 4);
    }

    if(m_mmc_dis & BIT31)
    {
        os_memcpy(&cfg->card_item.mmc_mode_dis, &m_mmc_dis, 4);
    }

    if(m_uhs2_ctrl & BIT31)
    {
        os_memcpy(&cfg->card_item.uhs2_card_item.uhs2_setting, &m_uhs2_ctrl, 4);
    }

    if(m_output_tuning & BIT31)
    {
        os_memcpy(&cfg->feature_item.output_tuning_item, &m_output_tuning, 4);
    }

    if(m_auto_dmt & BIT31)
    {
        os_memcpy(&cfg->timer_item.auto_dormant_timer, &m_auto_dmt, 4);
    }

    if(m_auto_stopinf & BIT31)
    {
        os_memcpy(&cfg->timer_item.auto_stopinf_timer, &m_auto_stopinf, 4);
    }

    if(m_auto_poweroff & BIT31)
    {
        os_memcpy(&cfg->timer_item.auto_poweroff_time, &m_auto_poweroff, 4);
    }

#if BHT_LINUX_ENABLE_RTD3
    os_memcpy(&cfg->feature_item.psd_mode, &m_psd_mode, 4);
#else
    cfg->feature_item.psd_mode.enable_rtd3 = 0;
    cfg->feature_item.psd_mode.enable_d3silence = 0;
    cfg->feature_item.psd_mode.rtd3_ctrl_mode = 1;//software control
#endif
}

/* currently don't implement */
void os_set_sdio_val(void * p, u8 val, bool need_set_did)
{
}

void os_rtd3_req_wait_wake(void * pdx)
{

}


