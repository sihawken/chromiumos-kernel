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
* 	File Name: tq_trans_api.h
* 
* 	Abstract: This File is used to define util interface for tag queue
* 
*/

#ifndef _TQ_UTIL_CBS_
#define _TQ_UTIL_CBS_

u32 pp_ofs(byte * ph, byte * pl);

srb_ext_t * node_2_srb_ext(node_t * node);
dma_desc_buf_t * get_one_desc_res(dma_desc_buf_t * cur, u32 max_use_size);
bool put_one_desc_res(dma_desc_buf_t * cur, u32 size);

#endif

