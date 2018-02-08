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

#ifndef _TRANS_HD_API_H_
#define _TRANS_HD_API_H_

bool dma_api_io_init(bht_dev_ext_t * pdx , dma_desc_buf_t * desc_buf);

bool build_dma_ctx(void * pdx, sd_data_t * sd_data ,
                   u32 cmdflag,
                   e_data_dir dir,
                   byte * data,
                   u32 datalen,
                   sg_list_t * sglist, u32 sg_len);

#endif

