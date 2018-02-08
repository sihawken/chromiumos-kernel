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
*	File Name: util.h
*
*	Abstract: This Include file used to define platform independent APIs
*
*/

#ifndef _UTIL_H
#define _UTIL_H

u32 swapu32(u32 value);

bool  resize_dma_buf(dma_desc_buf_t *p, u32 sz);
void  dump_dma_buf(char * str, const dma_desc_buf_t * pdma);
void pa_offset_pa(phy_addr_t * pa, u32 offset);

u32 fls32(u32 val);

bool random_percent_check(u32 percent);

void util_init_waitloop(void * pdx, u32 timeout_ms, u32 per_us, loop_wait_t * wait);
bool util_is_timeout(loop_wait_t * wait);

#endif /* _UTIL_H	*/

