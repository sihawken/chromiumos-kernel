// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2022, MediaTek Inc.
 * Copyright (c) 2022, Intel Corporation.
 */

#include <linux/debugfs.h>
#include <linux/wwan.h>

#include "t7xx_debugfs.h"
#include "t7xx_port_devlink.h"

void t7xx_debugfs_init(struct t7xx_pci_dev *t7xx_dev)
{
	t7xx_dev->debugfs_wwan_dir = wwan_get_debugfs_dir(&t7xx_dev->pdev->dev);
	t7xx_dev->debugfs_dir = debugfs_create_dir(KBUILD_MODNAME, t7xx_dev->debugfs_wwan_dir);
	t7xx_devlink_flash_debugfs_create(t7xx_dev);
}

void t7xx_debugfs_deinit(struct t7xx_pci_dev *t7xx_dev)
{
	debugfs_remove_recursive(t7xx_dev->debugfs_dir);

	if (t7xx_dev->debugfs_wwan_dir)
		wwan_put_debugfs_dir(t7xx_dev->debugfs_wwan_dir);
}
