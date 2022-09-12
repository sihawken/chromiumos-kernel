// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2021 MediaTek Inc.
 *
 */

#define pr_fmt(fmt) "[spmdbg] " fmt

#include <linux/device.h>
#include <linux/module.h>

#include "dbg-util.h"

/*
 * spmdbg wake_lock / wake_unlock
 */

static void wake_lock(bool lock)
{
	static struct wakeup_source *ws;
	static bool locked;

	if (ws == NULL)
		ws = wakeup_source_register(NULL, "spmdbg_wake_lock");

	if (lock && !locked) {
		locked = true;
		__pm_stay_awake(ws);
	} else if (!lock && locked) {
		locked = false;
		__pm_relax(ws);
	}
}

static int spmdbg_wake_lock(struct seq_file *s, void *v)
{
	wake_lock(true);
	seq_printf(s, "%s\n", __func__);

	return 0;
}

static int spmdbg_wake_unlock(struct seq_file *s, void *v)
{
	wake_lock(false);
	seq_printf(s, "%s\n", __func__);

	return 0;
}

/*
 * spmdbg cmds
 */

static int spmdbg_cmds(struct seq_file *s, void *v);

static const struct cmd_fn cmd_fns[] = {
	CMDFN("wake_lock", spmdbg_wake_lock),
	CMDFN("wake_unlock", spmdbg_wake_unlock),
	CMDFN("cmds", spmdbg_cmds),
	{}
};

static int spmdbg_cmds(struct seq_file *s, void *v)
{
	const struct cmd_fn *cf;

	for (cf = cmd_fns; cf->cmd != NULL; cf++)
		seq_printf(s, "%s\n", cf->cmd);

	return 0;
}

/*
 * init functions
 */

static struct dbg idd = {
	.cmd_fns = cmd_fns,
	.cmd = "null",
};

static int __init spmdbg_debug_init(void)
{
	wake_lock(true);

	return create_debugfs_node(NULL, "spmdbg", &idd);
}
module_init(spmdbg_debug_init);
