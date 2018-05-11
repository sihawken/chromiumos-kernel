/*
 * Copyright 2018 Google Inc. All Rights Reserved
 *
 * Author:
 *      Micah Morton       <mortonm@chromium.org>
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef _SECURITY_PROCESS_MANAGEMENT_H
#define _SECURITY_PROCESS_MANAGEMENT_H

#include <linux/types.h>

void chromiumos_add_process_management_entry(uid_t parent, uid_t child);

#endif /* _SECURITY_PROCESS_MANAGEMENT_H */
