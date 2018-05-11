/*
 * Linux Security Module for Chromium OS
 *
 * Copyright 2018 Google LLC. All Rights Reserved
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

#ifndef _SECURITY_TASK_TRACKING_H
#define _SECURITY_TASK_TRACKING_H

/* Add |task| to list of tasks that are currently in the setuid syscall */
void chromiumos_task_start_setuid(struct task_struct *task);
/* Remove |task| from list of tasks that are currently in the setuid syscall */
void chromiumos_task_end_setuid(struct task_struct *task);
/* Return true if |task| is currently in the setuid syscall, false otherwise */
bool chromiumos_task_in_setuid(struct task_struct *task);

#endif /* _SECURITY_TASK_TRACKING_H */
