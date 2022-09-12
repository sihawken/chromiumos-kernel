// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2021 MediaTek Inc.
 *
 */

#define pr_fmt(fmt) "[dbg-util] " fmt

#include <linux/debugfs.h>
#include <linux/proc_fs.h>
#include <linux/uaccess.h>

#include "dbg-util.h"

#define FAIL_ON_LONG_CMD	1

/*
 * command porcessing
 */

int parse_strs_from_cmd(struct seq_file *s, char *pstr[], size_t n)
{
	struct dbg *dd = dbg_from_seq_file(s);
	char cmd[sizeof(dd->cmd)];
	char *c = cmd;
	char *ign;
	char *str;
	int r;

	if (pstr == NULL)
		return 0;

	strncpy(cmd, dd->cmd, sizeof(cmd));
	cmd[sizeof(cmd) - 1UL] = '\0';

	ign = strsep(&c, " ");

	for (r = 0; r < n && pstr[r] != NULL; r++) {
		str = strsep(&c, " ");

		if (str == NULL)
			break;

		strcpy(pstr[r], str);
	}

	return r;
}

#define parse_vals_from_cmd(r, s, vals, n, s2v) do {			\
	struct dbg *dd = dbg_from_seq_file(s);				\
	char cmd[sizeof(dd->cmd)];					\
	char *c = cmd;							\
	char *ign;							\
	char *val_str;							\
									\
	r = 0;								\
									\
	if (vals) {							\
		strncpy(cmd, dd->cmd, sizeof(cmd));			\
		cmd[sizeof(cmd) - 1UL] = '\0';				\
									\
		ign = strsep(&c, " ");					\
									\
		for (val_str = strsep(&c, " ");				\
			r < n && val_str && !s2v(val_str, 0, vals + r);	\
			r++, val_str = strsep(&c, " "))			\
			;						\
	}								\
} while (0)

int parse_uls_from_cmd(struct seq_file *s, unsigned long vals[], size_t n)
{
	int r;

	parse_vals_from_cmd(r, s, vals, n, kstrtoul);
	return r;
}

int parse_ls_from_cmd(struct seq_file *s, long vals[], size_t n)
{
	int r;

	parse_vals_from_cmd(r, s, vals, n, kstrtol);
	return r;
}

int parse_str_ul_from_cmd(struct seq_file *s, char *pstr, unsigned long *pval)
{
	struct dbg *dd = dbg_from_seq_file(s);
	char cmd[sizeof(dd->cmd)];
	char *c = cmd;
	char *ign;
	char *str;
	char *val_str;
	int r = 0;

	strncpy(cmd, dd->cmd, sizeof(cmd));
	cmd[sizeof(cmd) - 1UL] = '\0';

	ign = strsep(&c, " ");
	str = strsep(&c, " ");
	val_str = strsep(&c, " ");

	if (pstr != NULL && str != NULL) {
		strcpy(pstr, str);
		r++;
	}

	if (pval != NULL && val_str != NULL && kstrtoul(val_str, 0, pval) == 0)
		r++;

	return r;
}

static bool match_cmd(const struct cmd_fn *cf, const char *token, int *ret,
			struct seq_file *s, void *v)
{
	for (; cf != NULL && cf->cmd != NULL; cf++) {
		if (strcmp(cf->cmd, token) == 0) {
			*ret = cf->fn(s, v);
			return true;
		}
	}

	return false;
}

static ssize_t dbg_write(
		struct dbg *dd,
		const char __user *buffer,
		size_t count,
		loff_t *offp)
{
	char *cmd = dd->cmd;

	size_t len = min(count, sizeof(dd->cmd) - 1);

	if (FAIL_ON_LONG_CMD && len != count)
		return -EOVERFLOW;

	if (*offp == 0) {
		if (copy_from_user(cmd, buffer, len) != 0)
			return 0;

		cmd[len] = '\0';

		if (len > 0 && cmd[len - 1] == '\n')
			cmd[len - 1] = '\0';
	}

	*offp += len;

	return (ssize_t)len;
}

static int dbg_show(struct seq_file *s, void *v)
{
	struct dbg *dd = dbg_from_seq_file(s);
	char cmd[sizeof(dd->cmd)];
	char *c = cmd;
	char *token;
	int ret;

	strncpy(cmd, dd->cmd, sizeof(cmd));
	cmd[sizeof(cmd) - 1UL] = '\0';

	token = strsep(&c, " ");

	if (!match_cmd(dd->cmd_fns, token, &ret, s, v))
		ret = 0;

	dd->show_cnt++;

	return ret;
}

/*
 * debugfs
 */

static int debug_open(struct inode *inode, struct file *file)
{
	struct dbg *dd = inode->i_private;

	dd->show_cnt = 0;

	return single_open(file, dbg_show, inode->i_private);
}

static ssize_t debug_write(
		struct file *file,
		const char __user *buffer,
		size_t count,
		loff_t *offp)
{
	struct seq_file *s = file->private_data;
	struct dbg *dd = dbg_from_seq_file(s);

	return dbg_write(dd, buffer, count, offp);
}


static const struct file_operations dbg_fops = {
	.owner		= THIS_MODULE,
	.open		= debug_open,
	.read		= seq_read,
	.write		= debug_write,
	.llseek		= seq_lseek,
	.release	= single_release,
};

int create_debugfs_node(const char *dir, const char *name, struct dbg *dd)
{
	struct dentry *mod = NULL;
	struct dentry *cmd;

	if (name == NULL)
		return -EINVAL;

	if (dir != NULL) {
		mod = debugfs_create_dir(dir, NULL);
		if (IS_ERR(mod))
			return PTR_ERR(mod);
	}

	cmd = debugfs_create_file(name, 0444, mod, dd, &dbg_fops);
	if (IS_ERR(cmd))
		return PTR_ERR(cmd);

	return 0;
}

/*
 * procfs
 */

/* LINUX_VERSION_CODE / KERNEL_VERSION are not able to use, so you need to set
 * PROCFS_VER for different prototype hrtimer_nanosleep().
 * 1: <= 5.16 (such as 5.4, 5,10, 5,15, ...)
 * 2: >= 5.17
 */
#define PROCFS_VER	2

static int proc_open(struct inode *inode, struct file *file)
{
#if PROCFS_VER == 1
	struct dbg *dd = PDE_DATA(file_inode(file));
#else
	struct dbg *dd = pde_data(file_inode(file));
#endif

	dd->show_cnt = 0;

#if PROCFS_VER == 1
	return single_open(file, dbg_show, PDE_DATA(inode));
#else
	return single_open(file, dbg_show, pde_data(inode));
#endif
}

static ssize_t proc_write(
		struct file *file,
		const char __user *buffer,
		size_t count,
		loff_t *offp)
{
#if PROCFS_VER == 1
	struct dbg *dd = PDE_DATA(file_inode(file));
#else
	struct dbg *dd = pde_data(file_inode(file));
#endif

	return dbg_write(dd, buffer, count, offp);
}

static const struct proc_ops proc_fops = {
	.proc_open		= proc_open,
	.proc_read		= seq_read,
	.proc_write		= proc_write,
	.proc_lseek		= seq_lseek,
	.proc_release	= single_release,
};

int create_procfs_node(const char *dir, const char *name, struct dbg *dd)
{
	struct proc_dir_entry *mod = NULL;
	struct proc_dir_entry *cmd;

	if (name == NULL)
		return -EINVAL;

	if (dir != NULL) {
		mod = proc_mkdir(dir, NULL);
		if (mod == NULL)
			return -ENOMEM;
	}

	cmd = proc_create_data(name, 0644, mod, &proc_fops, dd);
	if (cmd == 0)
		return -ENOMEM;

	return 0;
}
