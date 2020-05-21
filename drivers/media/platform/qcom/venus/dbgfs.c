// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2020 Linaro Ltd.
 */

#include <linux/debugfs.h>

#include "core.h"

extern int venus_fw_debug;

int venus_dbgfs_init(struct venus_core *core)
{
	core->root = debugfs_create_dir("venus", NULL);
	if (IS_ERR(core->root))
		return IS_ERR(core->root);

	debugfs_create_x32("fw_level", 0644, core->root, &venus_fw_debug);

	return 0;
}

void venus_dbgfs_deinit(struct venus_core *core)
{
	debugfs_remove_recursive(core->root);
}
