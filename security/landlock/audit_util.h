/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Landlock LSM - Audit utils
 *
 * Copyright 2023 Google LLC.
 */

#ifndef _SECURITY_LANDLOCK_AUDIT_UTIL_H
#define _SECURITY_LANDLOCK_AUDIT_UTIL_H

#include <limits.h>
#include <linux/atomic.h>
#include <linux/bitops.h>
#include <linux/bits.h>
#include <linux/compiler_types.h>
#include <linux/dcache.h>
#include <linux/err.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/limits.h>
#include <linux/list.h>
// #include <linux/lsm_hooks.h>
// #include <linux/mount.h>
// #include <linux/namei.h>
// #include <linux/path.h>
// #include <linux/rcupdate.h>
// #include <linux/spinlock.h>
// #include <linux/stat.h>
// #include <linux/types.h>
// #include <linux/wait_bit.h>
// #include <linux/workqueue.h>
// #include <uapi/linux/landlock.h>
// #include <linux/module.h>
// #include <linux/sched/mm.h>
// #include <linux/security.h>

// #include "common.h"
// #include "cred.h"
// #include "fs.h"
// #include "limits.h"
// #include "object.h"
// #include "ruleset.h"
// #include "setup.h"

extern char *printable_cmdline(struct task_struct *task);

void audit_hook(struct file *const file, char *op);
// {
// 	char *pathname = NULL;
// 	char *p = NULL;
// 	char *cmd = printable_cmdline(current);

// 	pathname = kmalloc(PATH_MAX+11,GFP_KERNEL);
// 	p = d_path(&file->f_path, pathname, PATH_MAX+11);
// 	printk("Denied %s based on Landlock policy. Path: %s. Process: %s.\n",
// 		op, p, cmd);
// }


// static void audit_hook_dir(const struct path *const path, char *op);

void audit_hook_dir(const struct path *const path, char *op);

#endif /* _SECURITY_LANDLOCK_AUDIT_UTIL_H */