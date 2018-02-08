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
*	Module Name: hostven.h
*
*	Abstract:
*
*		Delcare for the host vendor APIs.
*
*/

void hostven_transfer_init(sd_host_t * host, bool enable);
void hostven_update_dmdn(sd_host_t * host, u32 dmdn);

bool hostven_hs400_host_chk(sd_host_t * host);

bool host_chk_ocb_occur(sd_host_t * host);
void hostven_ocb_cfg(sd_host_t * host);
