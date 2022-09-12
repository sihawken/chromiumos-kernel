/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (C) 2021 MediaTek Inc.
 *
 */

#include <linux/seq_file.h>

struct cmd_fn {
	const char	*cmd;
	int (*fn)(struct seq_file *s, void *v);
};

#define CMDFN(_cmd, _fn) {	\
	.cmd = _cmd,		\
	.fn = _fn,		\
}

struct dbg {
	const struct cmd_fn *cmd_fns;	/* null terminated array */
	char cmd[128];
	u32 show_cnt;
};

static inline struct dbg *dbg_from_seq_file(struct seq_file *s)
{
	return s->private;
}

int parse_strs_from_cmd(struct seq_file *s, char *pstr[], size_t n);
int parse_uls_from_cmd(struct seq_file *s, unsigned long vals[], size_t n);
int parse_ls_from_cmd(struct seq_file *s, long vals[], size_t n);
int parse_str_ul_from_cmd(struct seq_file *s, char *pstr, unsigned long *pval);

int create_debugfs_node(const char *dir, const char *name, struct dbg *dd);
int create_procfs_node(const char *dir, const char *name, struct dbg *dd);
