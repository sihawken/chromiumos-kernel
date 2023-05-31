/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Landlock LSM - Audit utils
 *
 * Copyright 2023 Google LLC.
 */

#include "audit_util.h"

void audit_hook(struct file *const file, char *op)
{
	char *pathname = NULL;
	char *p = NULL;
	char *cmd = printable_cmdline(current);

	pathname = kmalloc(PATH_MAX+11,GFP_KERNEL);
	p = d_path(&file->f_path, pathname, PATH_MAX+11);
	printk("Denied %s based on Landlock policy. Path: %s. Process: %s.\n",
		op, p, cmd);
}

// void audit_hook_dir(const struct path *const path, char *op)
void audit_hook_dir(const struct path *const path, char *op)
{
	char *pathname = NULL;
	char *p = NULL;
	char *cmd = printable_cmdline(current);

	pathname = kmalloc(PATH_MAX+11,GFP_KERNEL);
	p = d_path(path, pathname, PATH_MAX+11);
	printk("Denied %s based on Landlock policy. Directory: %s. Process: %s.\n",
		op, p, cmd);
}