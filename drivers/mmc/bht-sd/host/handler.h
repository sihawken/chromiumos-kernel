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

/*	Module Name: handler.h */

u32 cmd_legacy_response(void * card,  void * host_request);

u32 cmd_uhs2_response(void * card,  void * host_request);

u32 cmd_piobuff_ready(void * card,  void * host_request);

u32 cmd_sdma_boundary(void * card,  void * host_request);

u32 cmd_adma2_inf_boundary(void * card,  void * host_request);

u32 cmd_adma2_sdma_like_trans_done(void * card,  void * host_request);

u32 cmd_adma3_trans_done(void * card,  void * host_request);

u32 cmd_sdma_trans_done(void * card,  void * host_request);

bool irq_poll_cmd_done(bht_dev_ext_t * pdx, completion_t * p, s32 timeout_ms);
