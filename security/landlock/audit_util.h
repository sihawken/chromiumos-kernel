/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Landlock LSM - Audit utils
 *
 * Copyright 2023 Google LLC.
 */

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
#include <linux/lsm_hooks.h>
#include <linux/mount.h>
#include <linux/namei.h>
#include <linux/path.h>
#include <linux/rcupdate.h>
#include <linux/spinlock.h>
#include <linux/stat.h>
#include <linux/types.h>
#include <linux/wait_bit.h>
#include <linux/workqueue.h>
#include <uapi/linux/landlock.h>
#include <linux/module.h>
#include <linux/sched/mm.h>
#include <linux/security.h>


static int contains_unprintable_x(const char *source, size_t len)
{
	const unsigned char *p;
	for (p = source; p < (const unsigned char *)source + len; p++) {
		if (*p == '"' || *p < 0x20 || *p > 0x7e)
			return 1;
	}
	return 0;
}

static char *hex_printable_x(const char *source, size_t len)
{
	size_t i;
	char *dest, *ptr;
	const char *hex = "0123456789ABCDEF";

	/* Need to double the length of the string, plus a NULL. */
	if (len > (INT_MAX - 1) / 2)
		return NULL;
	dest = kmalloc((len * 2) + 1, GFP_KERNEL);
	if (!dest)
		return NULL;

	for (ptr = dest, i = 0; i < len; i++) {
		*ptr++ = hex[(source[i] & 0xF0) >> 4];
		*ptr++ = hex[source[i] & 0x0F];
	}
	*ptr = '\0';

	return dest;
}

static char *quoted_printable_x(const char *source, size_t len)
{
	char *dest;

	/* Need to add 2 double quotes and a NULL. */
	if (len > INT_MAX - 3)
		return NULL;
	dest = kmalloc(len + 3, GFP_KERNEL);
	if (!dest)
		return NULL;

	dest[0] = '"';
	strncpy(dest + 1, source, len);
	dest[len + 1] = '"';
	dest[len + 2] = '\0';
	return dest;
}

/* Return a string that has been sanitized and is safe to log. It is either
 * in double-quotes, or is a series of hex digits.
 */
char *printable_x(char *source, size_t max_len)
{
	size_t len;

	if (!source)
		return NULL;

	len = strnlen(source, max_len);
	if (contains_unprintable_x(source, len))
		return hex_printable_x(source, len);
	else
		return quoted_printable_x(source, len);
}

char *printable_x_cmdline(struct task_struct *task)
{
	char *buffer = NULL, *sanitized;
	int res;
	unsigned int len;
	struct mm_struct *mm;

	mm = get_task_mm(task);
	if (!mm)
		goto out;

	if (!mm->arg_end)
		goto out_mm;

	buffer = kmalloc(PAGE_SIZE, GFP_KERNEL);
	if (!buffer)
		goto out_mm;

	len = mm->arg_end - mm->arg_start;

	if (len > PAGE_SIZE)
		len = PAGE_SIZE;

	res = access_process_vm(task, mm->arg_start, buffer, len, 0);

	/* Make sure the buffer is always NULL-terminated. */
	buffer[PAGE_SIZE-1] = 0;

	/* Make sure result is printable. */
	sanitized = printable_x(buffer, res);
	kfree(buffer);
	buffer = sanitized;

out_mm:
	mmput(mm);
out:
	return buffer;
}

static void audit_hook(struct file *const file)
{
	char *pathname = NULL;
	char *p = NULL;

	// xx
	// char *cmd = printable_x_cmdline(current);
	// char *cmd = printable_cmdline(current);
	printable_cmdline(current);


	/* We will allow 11 spaces for ' (deleted)' to be appended */
	pathname = kmalloc(PATH_MAX+11,GFP_KERNEL);
	p = d_path( &file->f_path, pathname, PATH_MAX+11);
	// if (IS_ERR(p)) { /* Should never happen since we send PATH_MAX */
	// 	/* FIXME: can we save some information here? */
	printk("Denied file access based on Landlock policy: %s. Process:.\n", p);
	// printk("Denied file access based on Landlock policy: %s. Process: %s.\n", p, cmd);
}
