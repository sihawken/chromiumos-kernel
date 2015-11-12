/*
 * Copyright (c) 2015 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef __CMDQ_SUBSYS_H__
#define __CMDQ_SUBSYS_H__

/* get lsb for subsys encoding in arg_a (range: 0 - 31) */
#define CMDQ_SUBSYS_LSB	16

int cmdq_subsys_base_addr_to_id(u32 base_addr);
u32 cmdq_subsys_id_to_base_addr(int id);
const char *cmdq_subsys_base_addr_to_grp_name(u32 base_addr);

#endif /* __CMDQ_SUBSYS_H__ */
