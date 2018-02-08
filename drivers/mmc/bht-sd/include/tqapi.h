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
*	File Name: TqApi.h
*
*	Abstract: This File is used to define interface for TagQueue
*
*/

#ifndef _TQ_API_H_
#define _TQ_API_H_

/* Start IO */
e_req_result tq_add_request(bht_dev_ext_t * pdx, srb_ext_t * srb_ext, sd_card_t * card);
bool tq_is_empty(bht_dev_ext_t * pdx);

/*
	This function is called req_global_init
*/
bool tag_queue_init(bht_dev_ext_t * pdx);

e_req_result tag_queue_rw_data(bht_dev_ext_t * pdx);
void tag_queue_abort(bht_dev_ext_t * pdx, e_req_result result);

#endif


