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
* 	Module Name: linux_api.h
* 
* 	Abstract:
* 
* 		Linux Api definition
* 
*/

#include <linux/module.h>
#include <linux/init.h>
#include <linux/pm.h>
#include <linux/sched.h>

#include "../include/basic.h"

typedef struct completion linux_completion_t;

typedef struct
{
    spinlock_t  lock;
    struct list_head  list_hd;
    atomic_t  cnt;
} linux_list_t;

typedef struct
{
    struct task_struct * 	pthread;
    bool pending_lock;
    bool freeze;
    linux_completion_t break_pending;
}  thread_t;

typedef void (*timer_cb_t)(PVOID, PVOID);

typedef struct
{
    void *  timer;
    timer_cb_t timer_callback;
} linux_timer_t;


typedef struct
{
    wait_queue_head_t       evt_control;
    atomic_t		    evt_comming;  /* Command control thread - command in flag */
    unsigned long	    evt_flag;
    spinlock_t  lock;
} t_linux_event;

typedef struct
{
    struct timer_list	timer;
    thread_t	thread;
    t_linux_event event;
    spinlock_t  lock;
    dma_desc_buf_t	      dma_info;
    struct Scsi_Host        * scsi_host;
    byte * 	virt_buff;
    bool	dma_mapped; /*If os_get_sg_list called successful, set this flag to 1. and need call dma_unmap_sg when transfer done */
    int		rt_pm_cnt;
} t_linux_os_struct;

void os_free_sg_list(void * p, scsi_srb * Srb);





