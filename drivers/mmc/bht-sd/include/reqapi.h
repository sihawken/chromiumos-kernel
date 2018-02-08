/*
* Copyright(C) 2018 BayHub Tech Inc.
*
* This program is free software; you can redistribute it and / or
* modify it under the terms of the GNU General Public License as
* published by the Free Software Foundation; either version 2 of
* the License, or(at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
*but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.See the
* GNU General Public License for more details.
*
*/

/*
*	File Name: ReqApi.c
*
*	Abstract: This File is used to define interface for OSEntry layer
*
*/

/*
	uninit os related structure: thread, timer, buffer, tagqueue
*/
s32 req_global_uninit(bht_dev_ext_t * pdx);

/*
*        init thread, timer, buffer, tagqueue
*   	 host cap init, and vendor reg setting
*   	 host interrupt and init to workable status
*   	 card and host software structure init
*        caller init pci_dev_t and global cfg
*/
s32 req_global_init(bht_dev_ext_t * pdx);
void req_global_reinit(bht_dev_ext_t * pdx);

/*
	pm related function

*/
void failsafe_fct(bht_dev_ext_t * pdx);
void req_enter_d3(bht_dev_ext_t * pdx);
void req_enter_d0(bht_dev_ext_t * pdx);
void req_enter_d0_sync(bht_dev_ext_t * pdx);
void req_pre_enter_d3(bht_dev_ext_t * pdx);
void pcr_part_a_restore(bht_dev_ext_t * pdx);
void pcr_part_b_restore(bht_dev_ext_t * pdx);
void SetSlowLTRNoRequire(sd_host_t * host);

void thread_handle_card_event(bht_dev_ext_t * pdx);
e_req_result thread_wakeup_card(bht_dev_ext_t * pdx);
/*
	Handle
*/
s32 req_os_shutdown(bht_dev_ext_t * pdx);

e_req_result req_tag_io_add(bht_dev_ext_t * pdx, srb_ext_t * srb_ext);
e_req_result req_gen_io_add(bht_dev_ext_t * pdx, srb_ext_t * srb_ext);

void req_bus_reset(bht_dev_ext_t * pdx);

bool req_card_ready(bht_dev_ext_t * pdx);

e_req_result  req_eject(bht_dev_ext_t * pdx, srb_ext_t * srb_ext);

e_req_result req_chk_card_info(bht_dev_ext_t * pdx,  srb_ext_t * srb_ext);

void req_cancel_all_io(bht_dev_ext_t * pdx);

void thread_main(void * param);

#define GEN_IO_CODE_INIT_CARD	0
#define GEN_IO_CODE_EJECT	1
#define GEN_IO_CODE_PIORW	2
#define GEN_IO_CODE_CPRM	3
#define GEN_IO_CODE_IO		4
#define GEN_IO_CODE_NSM		5
#define GEN_IO_CODE_RECFG	6
#define GEN_IO_CODE_CSD		7


